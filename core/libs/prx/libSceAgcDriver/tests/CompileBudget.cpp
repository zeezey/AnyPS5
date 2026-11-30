#include "prx/libSceAgcDriver/Execution/include/CompileBudget.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;
using AgcDriver::BackgroundCompileLimitFor;
using AgcDriver::BackgroundCompileMemoryFor;
using AgcDriver::CompileBudget;
using AgcDriver::CompileMemory;
using AgcDriver::CompileMemoryAdmission;

constexpr std::uint64_t GiB = std::uint64_t{1} << 30u;

void Require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void CheckLimitPolicy() {
    Require(BackgroundCompileLimitFor(nullptr) == 8192u * 1024u, "an unset APS5_BACKGROUND_COMPILE_KIB is not 8 MiB");
    Require(BackgroundCompileLimitFor("16") == 16u * 1024u, "APS5_BACKGROUND_COMPILE_KIB=16 is not 16 KiB");
    Require(BackgroundCompileLimitFor("0") == 0u, "APS5_BACKGROUND_COMPILE_KIB=0 leaves room");
}

std::uint64_t MostHeldAtOnce(CompileBudget& budget, const std::vector<std::uint64_t>& sizes) {
    std::atomic<std::uint64_t> held{0};
    std::atomic<std::uint64_t> most{0};
    std::vector<std::thread> threads;
    for (const auto bytes : sizes) {
        threads.emplace_back([&, bytes] {
            const CompileBudget::Hold hold(budget, bytes);
            const auto now = held.fetch_add(bytes) + bytes;
            auto seen = most.load();
            while (seen < now && !most.compare_exchange_weak(seen, now)) {}
            std::this_thread::sleep_for(20ms);
            held.fetch_sub(bytes);
        });
    }
    for (auto& thread : threads) thread.join();
    return most.load();
}

void CheckSharedLimit(const CompileMemoryAdmission& memory) {
    CompileBudget budget(100, memory);
    const auto most = MostHeldAtOnce(budget, std::vector<std::uint64_t>(8, 40));
    Require(most <= 80, "eight 40-byte holds under a 100-byte budget held " + std::to_string(most) + " bytes at once");
    Require(budget.Peak() >= 40 && budget.Peak() <= 80, "eight 40-byte holds under a 100-byte budget peaked at " + std::to_string(budget.Peak()) + " bytes");
}

void CheckZeroLimitRunsOneAtATime(const CompileMemoryAdmission& memory) {
    CompileBudget budget(0, memory);
    const auto most = MostHeldAtOnce(budget, std::vector<std::uint64_t>(6, 1));
    Require(most == 1 && budget.Peak() == 1, "a zero budget let " + std::to_string(most) + " one-byte holds run at once");
}

void CheckLargerHoldRunsAlone(const CompileMemoryAdmission& memory) {
    CompileBudget budget(100, memory);
    const auto most = MostHeldAtOnce(budget, {500, 10, 10, 10});
    Require(most == 500 && budget.Peak() == 500, "a 500-byte hold under a 100-byte budget did not run alone: " + std::to_string(most) + " bytes were held at once");
}

void CheckWaitingLargerHoldKeepsNewHoldsOut(const CompileMemoryAdmission& memory) {
    CompileBudget budget(100, memory);
    std::atomic<bool> firstHeld{false};
    std::atomic<bool> releaseFirst{false};
    std::atomic<int> entries{0};
    std::atomic<int> largeEntry{-1};
    std::atomic<int> smallEntry{-1};
    std::thread first([&] {
        const CompileBudget::Hold hold(budget, 40);
        firstHeld = true;
        while (!releaseFirst) std::this_thread::sleep_for(1ms);
    });
    while (!firstHeld) std::this_thread::sleep_for(1ms);
    std::thread large([&] {
        const CompileBudget::Hold hold(budget, 500);
        largeEntry = entries++;
        std::this_thread::sleep_for(10ms);
    });
    while (budget.WaitingAlone() == 0) std::this_thread::sleep_for(1ms);
    std::thread small([&] {
        const CompileBudget::Hold hold(budget, 40);
        smallEntry = entries++;
    });
    std::this_thread::sleep_for(20ms);
    const bool enteredEarly = smallEntry != -1;
    releaseFirst = true;
    first.join();
    large.join();
    small.join();
    Require(!enteredEarly, "a 40-byte hold that fits entered while a 500-byte hold was waiting to run alone");
    Require(largeEntry == 0 && smallEntry == 1, "the waiting 500-byte hold did not run before the 40-byte hold that came after it");
}

CompileMemoryAdmission Admission(std::uint64_t bytesPerWord, std::optional<std::uint64_t> floor, std::function<std::optional<CompileMemory>()> read) {
    CompileMemoryAdmission memory;
    memory.bytesPerWord = bytesPerWord;
    memory.floorBytes = floor;
    memory.read = std::move(read);
    memory.recheck = 5ms;
    return memory;
}

std::function<std::optional<CompileMemory>()> Reading(std::uint64_t available) {
    return [available] { return std::optional<CompileMemory>(CompileMemory{available, 64 * GiB}); };
}

bool WaitFor(const std::function<bool()>& condition) {
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) return true;
        std::this_thread::sleep_for(1ms);
    }
    return condition();
}

void CheckMemoryPolicy() {
    const auto unset = BackgroundCompileMemoryFor(nullptr, nullptr);
    Require(unset.bytesPerWord == 2048 && !unset.floorBytes, "unset memory switches are not 2048 bytes per word and the automatic floor");
    const auto off = BackgroundCompileMemoryFor("0", "512");
    Require(off.bytesPerWord == 0 && off.floorBytes == std::uint64_t{512} << 20u, "APS5_BACKGROUND_COMPILE_BYTES_PER_WORD=0 and APS5_BACKGROUND_COMPILE_FREE_FLOOR_MIB=512 were not read");
    const auto malformed = BackgroundCompileMemoryFor("1k", "");
    Require(malformed.bytesPerWord == 2048 && !malformed.floorBytes, "malformed memory switches did not fall back to the defaults");
    Require(AgcDriver::DefaultCompileFreeFloor(32 * GiB) == 2 * GiB && AgcDriver::DefaultCompileFreeFloor(128 * GiB) == 4 * GiB, "the automatic floor is not a sixteenth of memory up to 4 GiB");
}

void CheckMemoryReading() {
    const auto parsed = AgcDriver::ParseMemInfo("MemTotal:       65536000 kB\nMemFree:         1000000 kB\nMemAvailable:   30000000 kB\n");
    Require(parsed && parsed->total == 65536000ull * 1024 && parsed->available == 30000000ull * 1024, "MemTotal and MemAvailable are not read from /proc/meminfo's text");
    Require(!AgcDriver::ParseMemInfo("MemTotal:       65536000 kB\nMemFree:         1000000 kB\n"), "a /proc/meminfo without MemAvailable gives a reading");
    Require(AgcDriver::ParseCgroupPath("0::/user.slice/run.scope\n") == "/user.slice/run.scope", "the cgroup v2 path is not read from /proc/self/cgroup");
    Require(AgcDriver::ParseCgroupPath("0::/\n") == "", "the root cgroup is not read as the empty path");
    Require(!AgcDriver::ParseCgroupPath("4:memory:/user.slice\n"), "a cgroup v1 line was read as a cgroup v2 path");
    const CompileMemory host{30 * GiB, 64 * GiB};
    const auto capped = AgcDriver::LimitByCgroup(host, "23622320128\n", "21474836480\n");
    Require(capped.available == 2 * GiB && capped.total == 22 * GiB, "a 22 GiB cgroup limit with 20 GiB used did not leave 2 GiB available");
    const auto unlimited = AgcDriver::LimitByCgroup(host, "max\n", "21474836480\n");
    Require(unlimited.available == host.available && unlimited.total == host.total, "memory.max=max limited the reading");
    Require(AgcDriver::LimitByCgroup(host, "1000\n", "2000\n").available == 0, "a cgroup over its limit left memory available");
    Require(AgcDriver::LimitByCgroup(host, "", "").available == host.available, "a missing cgroup file limited the reading");
}

void CheckCgroupLimitKeepsBuildWaiting() {
    const auto read = [] { return std::optional<CompileMemory>(AgcDriver::LimitByCgroup(CompileMemory{30 * GiB, 64 * GiB}, "23622320128\n", "22548578304\n")); };
    CompileBudget budget(1u << 20u, Admission(GiB, 0, read));
    auto first = std::make_unique<CompileBudget::Hold>(budget, 4);
    std::atomic<bool> admitted{false};
    std::thread second([&] {
        const CompileBudget::Hold hold(budget, 4);
        admitted = true;
    });
    std::this_thread::sleep_for(50ms);
    const bool early = admitted.load();
    first.reset();
    second.join();
    Require(!early, "a 1 GiB build was admitted with 30 GiB MemAvailable but 1 GiB left under the cgroup limit and 1 GiB reserved");
}

void CheckShortMemoryKeepsBuildWaiting() {
    CompileBudget budget(1u << 20u, Admission(1, 100, Reading(1500)));
    auto first = std::make_unique<CompileBudget::Hold>(budget, 4000);
    std::atomic<bool> admitted{false};
    std::thread second([&] {
        const CompileBudget::Hold hold(budget, 4000);
        admitted = true;
    });
    std::this_thread::sleep_for(50ms);
    const bool early = admitted.load();
    first.reset();
    const bool afterRelease = WaitFor([&] { return admitted.load(); });
    second.join();
    Require(!early, "a 1000-word build was admitted with 1500 bytes free, 1000 reserved and a 100-byte floor");
    Require(afterRelease, "a build waiting for memory was not admitted when the only build in flight ended");
}

void CheckEnoughMemoryAdmits() {
    CompileBudget budget(1u << 20u, Admission(1, 100, Reading(2100)));
    const CompileBudget::Hold first(budget, 4000);
    std::atomic<bool> admitted{false};
    std::thread second([&] {
        const CompileBudget::Hold hold(budget, 4000);
        admitted = true;
    });
    const bool admittedInTime = WaitFor([&] { return admitted.load(); });
    second.join();
    Require(admittedInTime, "a 1000-word build was not admitted with 2100 bytes free, 1000 reserved and a 100-byte floor");
}

void CheckRisingMemoryAdmits() {
    std::atomic<std::uint64_t> free{0};
    CompileBudget budget(1u << 20u, Admission(1, 0, [&] { return std::optional<CompileMemory>(CompileMemory{free.load(), 64 * GiB}); }));
    const CompileBudget::Hold first(budget, 4000);
    std::atomic<bool> admitted{false};
    std::thread second([&] {
        const CompileBudget::Hold hold(budget, 4000);
        admitted = true;
    });
    std::this_thread::sleep_for(30ms);
    const bool early = admitted.load();
    free = 2000;
    const bool admittedInTime = WaitFor([&] { return admitted.load(); });
    second.join();
    Require(!early, "a build was admitted with no memory free while another build was in flight");
    Require(admittedInTime, "a build waiting for memory was not admitted when free memory rose without a build ending");
}

void CheckFirstBuildIgnoresMemory() {
    CompileBudget budget(1u << 20u, Admission(2048, 4 * GiB, Reading(0)));
    const CompileBudget::Hold hold(budget, 4000);
    Require(budget.Reserved() == 1000u * 2048u, "a build with nothing in flight did not reserve its estimate with no memory free");
}

void CheckUnreadableMemoryAdmits() {
    CompileBudget budget(1u << 20u, Admission(1, 0, [] { return std::optional<CompileMemory>(); }));
    const CompileBudget::Hold first(budget, 4000);
    std::atomic<bool> admitted{false};
    std::thread second([&] {
        const CompileBudget::Hold hold(budget, 4000);
        admitted = true;
    });
    const bool admittedInTime = WaitFor([&] { return admitted.load(); });
    second.join();
    Require(admittedInTime, "a build waited for memory while free memory could not be read");
}

void CheckReleaseReturnsReservation() {
    CompileBudget budget(1u << 20u, Admission(3, 0, Reading(GiB)));
    {
        const CompileBudget::Hold first(budget, 400);
        const CompileBudget::Hold second(budget, 40);
        Require(budget.Reserved() == 330, "builds of 100 and 10 words at 3 bytes per word did not reserve 330 bytes");
    }
    Require(budget.Reserved() == 0, "released builds left " + std::to_string(budget.Reserved()) + " bytes reserved");
}

void CheckLargerHoldRunsAloneWhenMemoryIsShort() {
    CompileBudget budget(100, Admission(1, 0, Reading(0)));
    const auto most = MostHeldAtOnce(budget, {500, 10, 10, 10});
    Require(most == 500 && budget.Peak() == 500, "a 500-byte hold with no memory free did not run alone: " + std::to_string(most) + " bytes were held at once");
}

}

int main() {
    try {
        CheckLimitPolicy();
        CheckMemoryPolicy();
        CheckMemoryReading();
        for (const auto& memory : {CompileMemoryAdmission{}, Admission(0, 0, Reading(0)), Admission(2048, std::nullopt, Reading(64 * GiB))}) {
            CheckSharedLimit(memory);
            CheckZeroLimitRunsOneAtATime(memory);
            CheckLargerHoldRunsAlone(memory);
            CheckWaitingLargerHoldKeepsNewHoldsOut(memory);
        }
        CheckShortMemoryKeepsBuildWaiting();
        CheckEnoughMemoryAdmits();
        CheckRisingMemoryAdmits();
        CheckCgroupLimitKeepsBuildWaiting();
        CheckFirstBuildIgnoresMemory();
        CheckUnreadableMemoryAdmits();
        CheckReleaseReturnsReservation();
        CheckLargerHoldRunsAloneWhenMemoryIsShort();
        std::cout << "compile budget tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
