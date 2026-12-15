#include "Optimization/ResourceProgram.hpp"
#include "prx/libSceAgcDriver/Execution/include/Driver.hpp"
#include "prx/libSceAgcDriver/Execution/include/Driver/Diagnostics.hpp"
#include "prx/libSceAgcDriver/Execution/include/Driver/Shaders/ShaderRegistry.hpp"
#include "prx/libSceAgcDriver/Execution/include/GuestMemory.hpp"
#include "prx/libSceAgcDriver/Execution/include/VulkanDevice.hpp"
#include "prx/libSceAgcDriver/Graphics/include/Draw.hpp"
#include "prx/libc/include/Shutdown.hpp"
#include "RuntimeAbi.hpp"
#include "SceShaders.hpp"
#include "VulkanTestDevice.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using AgcDriver::Graphics::Require;

alignas(256) constexpr std::array<std::uint32_t, 7> Code{0xd7460000u, 0x04010c04u, 0x7e0202ffu, 0x12345678u, 0xe0702000u, 0x80000100u, 0xbf810000u};
constexpr std::uint32_t StoredFormat = 0x00014204u;
constexpr std::uint32_t Untouched = 0xcafebabeu;
constexpr std::uint32_t Stored = 0x12345678u;
alignas(256) std::array<std::uint32_t, 64> Output{};

void Dispatch() {
    const auto address = reinterpret_cast<std::uintptr_t>(Output.data());
    const std::array<std::uint32_t, 4> data{static_cast<std::uint32_t>(address), static_cast<std::uint32_t>((address >> 32u) & 0xffffu) | (4u << 16u), static_cast<std::uint32_t>(Output.size()), StoredFormat};
    const auto program = reinterpret_cast<std::uintptr_t>(Code.data());
    std::vector<std::uint32_t> words{
        0xc0037600u, 0x207, 64, 1, 1,
        0xc0027600u, 0x20c, static_cast<std::uint32_t>(program >> 8u), static_cast<std::uint32_t>(program >> 40u),
        0xc0017600u, 0x213, (4u << 1u) | (1u << 7u),
        0xc0047600u, 0x240, data[0], data[1], data[2], data[3],
        0xc0031500u, 1, 1, 1, 0x41u,
    };
    Packet packet{words.data(), static_cast<std::uint32_t>(words.size()), 0, {}};
    AgcDriver::Submit(&packet, 0);
    AgcDriverWaitIdle_nid_postfix();
    AgcDriver::GuestMemory::FlushGpuWrites(address, sizeof(Output));
}

bool Done() {
    for (const auto word : Output) {
        if (word != Stored) return false;
    }
    return true;
}

}

std::string Ms(std::chrono::steady_clock::duration duration) {
    return std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(duration).count() / 1000.0) + " ms";
}

void CheckSlidingWaitBudget() {
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    using Budget = AgcDriver::DriverDetail::SlidingWaitBudget;
    const auto start = Clock::time_point{} + 100s;
    {
        Budget budget(2000ms, 10s, 4000ms);
        const auto first = budget.Take(start);
        Require(first.allowed == 2000ms, "an unused compute pipeline wait budget did not allow a full wait (" + Ms(first.allowed) + ")");
        budget.Finish(first, start + 2s);
        const auto second = budget.Take(start + 2s);
        Require(second.allowed == 2000ms, "a compute pipeline wait budget with 2 of 4 s spent did not allow a full wait (" + Ms(second.allowed) + ")");
        budget.Finish(second, start + 4s);
        Require(budget.Take(start + 4s).allowed == Clock::duration{}, "a compute pipeline wait budget allowed more than its total in 10 s");
        const auto overlap = budget.Take(start + 11s);
        Require(overlap.allowed == 1000ms, "a compute pipeline wait budget did not count the waits that overlap the last 10 s (" + Ms(overlap.allowed) + " allowed)");
        budget.Finish(overlap, start + 11s);
        const auto later = budget.Take(start + 14s);
        Require(later.allowed == 2000ms, "a compute pipeline wait budget kept waits older than 10 s or counted an empty wait (" + Ms(later.allowed) + ")");
    }
    {
        Budget budget(500ms, 10s, 1000ms);
        const auto first = budget.Take(start);
        budget.Finish(first, start + 500ms);
        const auto second = budget.Take(start + 500ms);
        const auto third = budget.Take(start + 999ms);
        Require(second.allowed == 500ms, "a compute pipeline wait budget with 500 of 1000 ms spent did not allow the rest (" + Ms(second.allowed) + ")");
        Require(third.allowed == Clock::duration{}, "two compute pipeline waits outstanding at once were both given the same remaining budget (" + Ms(third.allowed) + " for the second)");
        budget.Finish(second, start + 600ms);
        const auto fourth = budget.Take(start + 600ms);
        Require(fourth.allowed == 400ms, "a wait that ended early did not return the rest of its reservation to the compute pipeline wait budget (" + Ms(fourth.allowed) + ")");
        budget.Finish(third, start + 999ms);
        budget.Finish(fourth, start + 600ms);
    }
    {
        Budget budget(600ms, 10s, 1000ms);
        const auto longer = budget.Take(start);
        const auto shorter = budget.Take(start + 1ms);
        Require(longer.allowed == 600ms && shorter.allowed == 400ms, "two outstanding compute pipeline waits did not split the budget (" + Ms(longer.allowed) + ", " + Ms(shorter.allowed) + ")");
        budget.Finish(longer, start + 600ms);
        budget.Finish(shorter, start + 2ms);
        const auto after = budget.Take(start + 10s + 50ms);
        Require(after.allowed == 450ms, "a compute pipeline wait that finished first but ended out of the window was not dropped from the budget (" + Ms(after.allowed) + " allowed, 450 ms expected)");
    }
}

void CheckFailedBuildAhead() {
    using Ahead = AgcDriver::VulkanDevice::PipelineAhead;
    auto device = OpenVulkanTestDevice();
    if (!device) return;
    ShaderRecompiler::RecompileResult failing;
    failing.spirv = std::vector<std::uint32_t>{0x07230203u, 0x00010300u, 0u, 16u, 0u};
    failing.runtimeAbiVersion = ShaderRecompiler::RuntimeAbi::Version + 1u;
    const auto first = device->ComputePipelineAhead(failing);
    if (first == Ahead::Unavailable) return;
    Require(first == Ahead::Start, "a compute pipeline that is not built yet was not handed out for a build ahead");
    Require(device->ComputePipelineAhead(failing) == Ahead::Building, "a compute pipeline queued for a build ahead was not reported as building");
    Require(!device->AwaitComputePipelineAhead(failing, std::chrono::steady_clock::now() + std::chrono::milliseconds(20)), "a dispatch waiting for a compute pipeline still queued for a build ahead went ahead before the build");
    bool threw = false;
    try {
        device->PrebuildComputePipeline(failing);
    } catch (const std::exception&) {
        threw = true;
    }
    Require(threw, "a build ahead with an incompatible runtime ABI did not fail");
    Require(device->ComputePipelineAhead(failing) == Ahead::Unavailable, "a build ahead that failed left its compute pipeline queued, so every dispatch of it would be skipped");
    Require(device->AwaitComputePipelineAhead(failing, std::chrono::steady_clock::now()), "a dispatch waiting for a build ahead that failed was skipped instead of building the pipeline itself");
    ShaderRecompiler::RecompileResult abandoned;
    abandoned.spirv = std::vector<std::uint32_t>{0x07230203u, 0x00010300u, 0u, 17u, 0u};
    Require(device->ComputePipelineAhead(abandoned) == Ahead::Start, "a second compute pipeline was not handed out for a build ahead");
    device->AbandonComputePipelineAhead(abandoned);
    Require(device->ComputePipelineAhead(abandoned) == Ahead::Unavailable, "an abandoned build ahead left its compute pipeline queued");
}

void CheckNonBlockingInvocationPreparation() {
    auto device = OpenVulkanTestDevice();
    if (!device) return;
    const auto program = reinterpret_cast<std::uintptr_t>(Code.data());
    AgcDriver::DriverDetail::ShaderSnapshot pendingSnapshot{program, 0, 0, {Code.begin(), Code.end()}, {}};
    ShaderRecompiler::ShaderComputeStageInfo computeInfo{};
    computeInfo.numThreads = {1, 1, 1};
    computeInfo.partialThreads = {1, 1, 1};
    ShaderRecompiler::RecompileRequest request{
        {ShaderRecompiler::ShaderStage::Compute, program, pendingSnapshot.code, 0, {}},
        {64, 0, {}, computeInfo, std::nullopt, std::nullopt, {}, std::nullopt},
        device->ComputeTarget(64),
        {0, 0, 0, 128}
    };
    {
        std::lock_guard lock(pendingSnapshot.prepared->mutex);
        pendingSnapshot.prepared->pending = true;
    }
    bool pendingThrewEarly = false;
    try {
        static_cast<void>(AgcDriver::DriverDetail::InvocationFor(pendingSnapshot, 0, request, true));
    } catch (const AgcDriver::DriverDetail::DrawCompilePending&) {
        std::lock_guard lock(pendingSnapshot.prepared->mutex);
        pendingThrewEarly = pendingSnapshot.prepared->pending;
    }
    {
        std::lock_guard lock(pendingSnapshot.prepared->mutex);
        pendingSnapshot.prepared->pending = false;
        pendingSnapshot.prepared->settled.notify_all();
    }
    Require(pendingThrewEarly, "InvocationFor with deferPreparation blocked on pending registration preparation");

    AgcDriver::DriverDetail::ShaderSnapshot inFlightAbiSnapshot{program, 0, 0, {Code.begin(), Code.end()}, {}};
    request.shader.code = inFlightAbiSnapshot.code;
    {
        std::lock_guard lock(inFlightAbiSnapshot.prepared->mutex);
        inFlightAbiSnapshot.prepared->deferredPreparing = true;
    }
    bool abiThrewEarly = false;
    try {
        static_cast<void>(AgcDriver::DriverDetail::InvocationFor(inFlightAbiSnapshot, 0, request, true));
    } catch (const AgcDriver::DriverDetail::DrawCompilePending&) {
        std::lock_guard lock(inFlightAbiSnapshot.prepared->mutex);
        abiThrewEarly = inFlightAbiSnapshot.prepared->deferredPreparing;
    }
    {
        std::lock_guard lock(inFlightAbiSnapshot.prepared->mutex);
        inFlightAbiSnapshot.prepared->deferredPreparing = false;
        inFlightAbiSnapshot.prepared->settled.notify_all();
    }
    Require(abiThrewEarly, "InvocationFor with deferPreparation blocked on in-flight deferred ABI preparation");

    using ShaderSpecialsType = std::remove_pointer_t<decltype(Shader{}.specials)>;
    std::vector<std::byte> headerBytes(sizeof(Shader) + sizeof(ShaderSpecialsType));
    auto* specialsPtr = reinterpret_cast<ShaderSpecialsType*>(headerBytes.data() + sizeof(Shader));
    ShaderSpecialsType specials{};
    std::memcpy(specialsPtr, &specials, sizeof(specials));
    Shader header{};
    header.specials = specialsPtr;
    std::memcpy(headerBytes.data(), &header, sizeof(header));
    AgcDriver::DriverDetail::ShaderSnapshot deferredAbiSnapshot{
        program,
        reinterpret_cast<std::uintptr_t>(headerBytes.data()),
        0,
        {Code.begin(), Code.end()},
        headerBytes
    };
    auto regState = std::make_shared<AgcDriver::DriverDetail::RegisteredShaderState>();
    regState->shader.emplace(0x207u, 1u);
    regState->shader.emplace(0x208u, 1u);
    regState->shader.emplace(0x209u, 1u);
    regState->shader.emplace(0x20cu, static_cast<std::uint32_t>(program >> 8u));
    regState->shader.emplace(0x20du, static_cast<std::uint32_t>(program >> 40u));
    regState->shader.emplace(0x213u, 0u);
    deferredAbiSnapshot.registeredState = regState;
    std::shared_ptr<AgcDriver::VulkanDevice> sharedDevice = OpenVulkanTestDevice();
    Require(sharedDevice != nullptr, "failed to open Vulkan device for deferred ABI test");
    {
        std::lock_guard lock(deferredAbiSnapshot.prepared->mutex);
        deferredAbiSnapshot.prepared->deferredAbis.push_back({{}, {}, {}, sharedDevice});
    }
    auto deferredRequest = request;
    deferredRequest.shader.code = deferredAbiSnapshot.code;
    deferredRequest.context.compute->threadIdComponentCount = 1u;
    bool deferredSucceeded = false;
    try {
        static_cast<void>(AgcDriver::DriverDetail::InvocationFor(deferredAbiSnapshot, 0, deferredRequest, true));
        deferredSucceeded = true;
    } catch (const AgcDriver::DriverDetail::DrawCompilePending&) {
    }
    {
        std::unique_lock lock(deferredAbiSnapshot.prepared->mutex);
        deferredAbiSnapshot.prepared->settled.wait(lock, [&] { return !deferredAbiSnapshot.prepared->deferredPreparing; });
        const bool landed = std::ranges::any_of(deferredAbiSnapshot.prepared->entries, [](const auto& entry) { return entry.fromDeferredAbi; });
        Require(landed, "background deferred ABI preparation did not land an entry");
    }
    if (!deferredSucceeded) {
        static_cast<void>(AgcDriver::DriverDetail::InvocationFor(deferredAbiSnapshot, 0, deferredRequest, true));
    }

    for (int round = 0; round < 8; ++round) {
        AgcDriver::DriverDetail::ShaderSnapshot concurrentSnapshot{program, 0, 0, {Code.begin(), Code.end()}, {}};
        ShaderRecompiler::RecompileRequest concurrentRequest = request;
        concurrentRequest.shader.code = concurrentSnapshot.code;
        ShaderRecompiler::RecompileRequest otherLayoutRequest = concurrentRequest;
        otherLayoutRequest.layout.pushConstantSizeBytes = 0u;
        std::atomic<bool> go{false};
        bool syncOk = false;
        bool waiterOk = false;
        {
            std::jthread syncThread([&] {
                while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
                static_cast<void>(AgcDriver::DriverDetail::InvocationFor(concurrentSnapshot, 0, concurrentRequest, false));
                syncOk = true;
            });
            std::jthread syncWaiter([&] {
                while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
                static_cast<void>(AgcDriver::DriverDetail::InvocationFor(concurrentSnapshot, 0, otherLayoutRequest, false));
                waiterOk = true;
            });
            go.store(true, std::memory_order_release);
            bool asyncOk = false;
            for (int attempt = 0; attempt < 2000; ++attempt) {
                try {
                    static_cast<void>(AgcDriver::DriverDetail::InvocationFor(concurrentSnapshot, 0, concurrentRequest, true));
                    asyncOk = true;
                    break;
                } catch (const AgcDriver::DriverDetail::DrawCompilePending&) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
            Require(asyncOk, "concurrent InvocationFor with deferPreparation never succeeded");
        }
        Require(syncOk && waiterOk, "concurrent synchronous InvocationFor with differing layout failed");
    }
}

constexpr auto BusyHop = std::chrono::milliseconds(2000);
std::atomic<int> busyHops{0};

void KeepPrebuildPoolBusy(int hops) {
    AgcDriver::DriverDetail::SubmitLibraryPrebuild([hops] {
        busyHops.fetch_add(1);
        std::this_thread::sleep_for(BusyHop);
        if (hops > 1) KeepPrebuildPoolBusy(hops - 1);
    });
}

using Clock = std::chrono::steady_clock;
constexpr std::uint64_t WaitingProgram = 0x1234500;

[[noreturn]] void FailHung(const std::string& what) {
    std::cerr << what << '\n';
    std::cerr.flush();
    std::_Exit(1);
}

void RequireWaitReady() {
    Require(AgcDriver::DriverDetail::AsyncDispatchWaitReady(), "this test runs with APS5_ASYNC_DISPATCH_WAIT_READY=1");
}

void CheckStillWaiting() {
    using namespace std::chrono_literals;
    using AgcDriver::DriverDetail::StillWaiting;
    RequireWaitReady();
    const auto start = Clock::time_point{} + 100s;
    StillWaiting notes(WaitingProgram, "its compute pipeline to build", start, 10s);
    Require(notes.Next() == start + 10s, "the first still waiting line of a dispatch is not due 10 s into its wait");
    Require(!notes.Poll(start) && !notes.Poll(start + 9999ms), "a dispatch waiting without a limit printed a still waiting line before 10 s");
    const auto first = notes.Poll(start + 10s);
    Require(first.has_value() && first->find("compute shader 0x1234500 is still waiting for its compute pipeline to build after 10 s") != std::string::npos, "the still waiting line at 10 s does not name the shader, the work and the time: " + first.value_or("(none)"));
    Require(!notes.Poll(start + 15s), "a dispatch waiting without a limit printed two still waiting lines in one 10 s interval");
    const auto late = notes.Poll(start + 35s);
    Require(late.has_value() && late->find("after 35 s") != std::string::npos, "a still waiting line polled late did not say how long the dispatch had waited: " + late.value_or("(none)"));
    Require(notes.Next() == start + 40s, "a still waiting line polled late moved the next line off the 10 s grid");
    Require(!notes.Poll(start + 39s) && notes.Poll(start + 40s).has_value(), "the still waiting line after a late one did not come at the next 10 s mark");
    StillWaiting background(0, "its shader's background preparation or specialization", start, 10s);
    const auto unnamed = background.Poll(start + 20s);
    Require(unnamed.has_value() && unnamed->find("a dispatch is still waiting for its shader's background preparation or specialization after 20 s") != std::string::npos, "the still waiting line of a dispatch without a known shader address is wrong: " + unnamed.value_or("(none)"));

    std::vector<std::string> lines;
    const auto begin = Clock::now();
    const auto readyAt = begin + 260ms;
    const bool ready = AgcDriver::DriverDetail::WaitUntilReady(WaitingProgram, "its compute pipeline to build", [&](Clock::time_point deadline) {
        std::this_thread::sleep_until(std::min(deadline, readyAt));
        return Clock::now() >= readyAt;
    }, 50ms, [&](const std::string& line) { lines.push_back(line); });
    Require(ready, "a dispatch waiting without a limit stopped before its work was ready");
    Require(Clock::now() - begin >= 250ms, "a dispatch waiting without a limit went on before its work was ready");
    Require(lines.size() >= 1 && lines.size() <= 6,"a 260 ms wait printed " + std::to_string(lines.size()) + " still waiting lines at a 50 ms interval");
    for (const auto& line : lines) Require(line.find("still waiting for its compute pipeline to build") != std::string::npos, "unexpected still waiting line: " + line);

    auto never = std::async(std::launch::async, [] {
        return AgcDriver::DriverDetail::WaitUntilReady(WaitingProgram, "its compute pipeline to build", [](Clock::time_point deadline) {
            std::this_thread::sleep_until(deadline);
            return false;
        });
    });
    Require(never.wait_for(500ms) == std::future_status::timeout, "a dispatch waiting without a limit for work that never ends stopped before the process shut down");
    LibcRequestShutdown_nid_postfix();
    if (never.wait_for(10s) == std::future_status::timeout) FailHung("a dispatch waiting without a limit did not stop when the process shut down");
    Require(!never.get(), "a dispatch whose work never ended reported it ready at shutdown");
}

void CheckDrawsDoNotWait() {
    using namespace std::chrono_literals;
    RequireWaitReady();
    std::mutex mutex;
    bool finished = false;
    bool waited = false;
    auto draw = std::async(std::launch::async, [&] {
        const auto start = Clock::now();
        const bool done = AgcDriver::DriverDetail::AwaitBackgroundJob(mutex, finished, waited);
        return std::make_pair(done, Clock::now() - start);
    });
    if (draw.wait_for(5s) == std::future_status::timeout) {
        {
            std::lock_guard lock(mutex);
            finished = true;
        }
        draw.wait();
        Require(false, "a draw waited for its shader's background work with APS5_ASYNC_DISPATCH_WAIT_READY instead of being skipped");
    }
    const auto [done, took] = draw.get();
    Require(!done && took < 1s, "a draw waited for its shader's background work with APS5_ASYNC_DISPATCH_WAIT_READY instead of being skipped (" + Ms(took) + ")");
    auto invocation = std::async(std::launch::async, [] { CheckNonBlockingInvocationPreparation(); });
    if (invocation.wait_for(60s) == std::future_status::timeout) FailHung("a draw's shader preparation blocked on pending background work with APS5_ASYNC_DISPATCH_WAIT_READY");
    invocation.get();
}

void CheckLookAheadKeepsCap() {
    using namespace std::chrono_literals;
    using AgcDriver::DriverDetail::BackgroundWaitScope;
    RequireWaitReady();
    const auto cap = AgcDriver::DriverDetail::AsyncDispatchWait();
    Require(cap > 0ms, "this test runs with a nonzero APS5_ASYNC_DISPATCH_WAIT_MS");
    std::mutex mutex;
    bool finished = false;
    bool aheadWaited = false;
    auto ahead = std::async(std::launch::async, [&] {
        const BackgroundWaitScope scope(WaitingProgram, true);
        const auto start = Clock::now();
        const bool done = AgcDriver::DriverDetail::AwaitBackgroundJob(mutex, finished, aheadWaited);
        return std::make_pair(done, Clock::now() - start);
    });
    if (ahead.wait_for(cap + 10s) == std::future_status::timeout) {
        {
            std::lock_guard lock(mutex);
            finished = true;
        }
        ahead.wait();
        Require(false, "a dispatch resolved ahead of its turn waited past APS5_ASYNC_DISPATCH_WAIT_MS with APS5_ASYNC_DISPATCH_WAIT_READY");
    }
    const auto [aheadDone, aheadTook] = ahead.get();
    Require(!aheadDone && aheadTook < cap + 2s, "a dispatch resolved ahead of its turn did not give up at APS5_ASYNC_DISPATCH_WAIT_MS with APS5_ASYNC_DISPATCH_WAIT_READY (" + Ms(aheadTook) + ")");
    bool turnWaited = false;
    auto turn = std::async(std::launch::async, [&] {
        const BackgroundWaitScope scope(WaitingProgram, false);
        return AgcDriver::DriverDetail::AwaitBackgroundJob(mutex, finished, turnWaited);
    });
    const bool early = turn.wait_for(cap + 500ms) != std::future_status::timeout;
    {
        std::lock_guard lock(mutex);
        finished = true;
    }
    if (turn.wait_for(10s) == std::future_status::timeout) FailHung("a dispatch at its turn kept waiting after its shader's background work finished");
    const bool done = turn.get();
    Require(!early && done, "a dispatch at its turn with APS5_ASYNC_DISPATCH_WAIT_READY gave up at APS5_ASYNC_DISPATCH_WAIT_MS instead of waiting for its shader's background work");
}

bool CheckFailedBuildReleasesWaiter() {
    using namespace std::chrono_literals;
    using Ahead = AgcDriver::VulkanDevice::PipelineAhead;
    RequireWaitReady();
    auto device = OpenVulkanTestDevice();
    if (!device) return false;
    ShaderRecompiler::RecompileResult failing;
    failing.spirv = std::vector<std::uint32_t>{0x07230203u, 0x00010300u, 0u, 18u, 0u};
    failing.runtimeAbiVersion = ShaderRecompiler::RuntimeAbi::Version + 1u;
    const auto first = device->ComputePipelineAhead(failing);
    if (first == Ahead::Unavailable) return false;
    Require(first == Ahead::Start, "a compute pipeline that is not built yet was not handed out for a build ahead");
    auto waiter = std::async(std::launch::async, [&] {
        const auto start = Clock::now();
        const bool settled = AgcDriver::DriverDetail::AwaitPipelineAhead(*device, failing, WaitingProgram);
        return std::make_pair(settled, Clock::now() - start);
    });
    const bool early = waiter.wait_for(2 * AgcDriver::DriverDetail::AsyncComputeWait() + 500ms) != std::future_status::timeout;
    bool threw = false;
    try {
        device->PrebuildComputePipeline(failing);
    } catch (const std::exception&) {
        threw = true;
    }
    if (waiter.wait_for(10s) == std::future_status::timeout) FailHung("a build ahead that failed did not release the dispatch waiting for it with APS5_ASYNC_DISPATCH_WAIT_READY");
    const auto [settled, took] = waiter.get();
    Require(!early, "a dispatch waiting with APS5_ASYNC_DISPATCH_WAIT_READY for a compute pipeline built ahead gave up before the build ended (" + Ms(took) + ")");
    Require(threw, "a build ahead with an incompatible runtime ABI did not fail");
    Require(settled, "a dispatch waiting with APS5_ASYNC_DISPATCH_WAIT_READY for a build ahead that failed was skipped instead of building the pipeline itself");
    Require(device->ComputePipelineAhead(failing) == Ahead::Unavailable, "a build ahead that failed left its compute pipeline queued, so the released dispatch would not build it itself");
    return true;
}

bool CheckFailedPreparationReleasesWaiter() {
    using namespace std::chrono_literals;
    RequireWaitReady();
    auto device = OpenVulkanTestDevice();
    if (!device) return false;
    alignas(256) static constexpr std::array<std::uint32_t, 2> UnresolvableCall{0xbe842104u, 0xbf810000u};
    const auto program = reinterpret_cast<std::uintptr_t>(UnresolvableCall.data());
    AgcDriver::DriverDetail::ShaderSnapshot snapshot{program, 0, 0, {UnresolvableCall.begin(), UnresolvableCall.end()}, {}};
    ShaderRecompiler::ShaderComputeStageInfo computeInfo{};
    computeInfo.numThreads = {1, 1, 1};
    computeInfo.partialThreads = {1, 1, 1};
    const ShaderRecompiler::RecompileRequest request{
        {ShaderRecompiler::ShaderStage::Compute, program, snapshot.code, 0, {}},
        {64, 0, {}, computeInfo, std::nullopt, std::nullopt, {}, std::nullopt},
        device->ComputeTarget(64),
        {0, 0, 0, 128}
    };
    KeepPrebuildPoolBusy(1);
    while (busyHops.load() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    auto waiter = std::async(std::launch::async, [&] {
        const AgcDriver::DriverDetail::BackgroundWaitScope scope(program, false);
        const auto start = Clock::now();
        std::string outcome;
        try {
            static_cast<void>(AgcDriver::DriverDetail::InvocationFor(snapshot, 0, request, true));
            outcome = "prepared";
        } catch (const AgcDriver::DriverDetail::DrawCompilePending& pending) {
            outcome = std::string("dropped: ") + pending.what();
        } catch (const std::exception& error) {
            outcome = std::string("failed: ") + error.what();
        }
        return std::make_pair(outcome, Clock::now() - start);
    });
    if (waiter.wait_for(60s) == std::future_status::timeout) FailHung("a background shader preparation that failed did not release the dispatch waiting for it with APS5_ASYNC_DISPATCH_WAIT_READY");
    const auto [outcome, took] = waiter.get();
    Require(outcome.starts_with("failed: ") && outcome.find("not statically resolvable") != std::string::npos, "a dispatch whose background shader preparation failed did not report the error with APS5_ASYNC_DISPATCH_WAIT_READY (" + outcome + ")");
    Require(took >= BusyHop - 500ms, "the failing preparation did not wait behind the busy library prebuild pool (" + Ms(took) + ", " + outcome + "), so this test did not wait for it");
    return true;
}

std::atomic<int> failedCreates{0};

void FailCreateOnPrebuildPool(bool background) {
    if (!background) return;
    failedCreates.fetch_add(1);
    std::this_thread::sleep_for(BusyHop);
    throw std::runtime_error("compute pipeline creation on the library prebuild pool failed in this test");
}

bool CheckFailedCreateReleasesWaiter() {
    using namespace std::chrono_literals;
    RequireWaitReady();
    Require(AgcDriver::DriverDetail::AsyncDrawCompile() && AgcDriver::DriverDetail::AsyncComputePipelineWords() == 0, "this test runs with APS5_ASYNC_DRAW_COMPILE=1 and APS5_ASYNC_COMPUTE_WORDS=0");
    {
        const auto device = OpenVulkanTestDevice();
        if (!device) return false;
    }
    Output.fill(Untouched);
    AgcDriver::VulkanDevice::SetComputeCreateHookForTest(&FailCreateOnPrebuildPool);
    const auto before = AgcDriver::VulkanDevice::ComputePipelineCounts();
    auto run = std::async(std::launch::async, [] { Dispatch(); });
    if (run.wait_for(60s) == std::future_status::timeout) FailHung("a build ahead that failed while creating its compute pipeline did not release the dispatch waiting for it with APS5_ASYNC_DISPATCH_WAIT_READY");
    run.get();
    AgcDriver::VulkanDevice::SetComputeCreateHookForTest(nullptr);
    const auto after = AgcDriver::VulkanDevice::ComputePipelineCounts();
    Require(failedCreates.load() >= 1, "the build ahead never reached the compute pipeline creation, so this test did not fail it");
    Require(Done(), "a dispatch whose build ahead failed was skipped with APS5_ASYNC_DISPATCH_WAIT_READY instead of building its compute pipeline itself");
    Require(after.created > before.created, "the dispatch stored without creating its compute pipeline itself after the build ahead failed");
    AgcDriverShutdown_nid_postfix();
    return true;
}

int RunWaitReadyCheck(const std::string& mode) {
    bool ran = true;
    if (mode == "--wait-ready-still-waiting") CheckStillWaiting();
    else if (mode == "--wait-ready-draw-skipped") CheckDrawsDoNotWait();
    else if (mode == "--wait-ready-look-ahead") CheckLookAheadKeepsCap();
    else if (mode == "--wait-ready-failed-build") ran = CheckFailedBuildReleasesWaiter();
    else if (mode == "--wait-ready-failed-create") ran = CheckFailedCreateReleasesWaiter();
    else ran = CheckFailedPreparationReleasesWaiter();
    AgcDriver::DriverDetail::CloseRegistrationPreparation();
    if (!ran) return VulkanTestSkipped;
    std::printf("async draw compile tests passed (%s)\n", mode.c_str());
    return 0;
}

int main(int argc, char** argv) {
    try {
        const std::string mode = argc > 1 ? argv[1] : "";
        const bool waitReadyCheck = mode == "--wait-ready-still-waiting" || mode == "--wait-ready-draw-skipped" || mode == "--wait-ready-look-ahead" || mode == "--wait-ready-failed-build" || mode == "--wait-ready-failed-create" || mode == "--wait-ready-failed-preparation";
        Require(mode.empty() || waitReadyCheck || mode == "--busy-pool-runs" || mode == "--busy-pool-skips", "unknown argument " + mode);
        if (waitReadyCheck) return RunWaitReadyCheck(mode);
        const bool busyPool = !mode.empty();
        CheckSlidingWaitBudget();
        CheckFailedBuildAhead();
        CheckNonBlockingInvocationPreparation();
        {
            const auto device = OpenVulkanTestDevice();
            if (!device) return VulkanTestSkipped;
        }
        Output.fill(Untouched);
        const bool async = AgcDriver::DriverDetail::AsyncDrawCompile();
        const auto before = AgcDriver::VulkanDevice::ComputePipelineCounts();
        if (busyPool) {
            KeepPrebuildPoolBusy(3);
            while (busyHops.load() == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        std::size_t attempts = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        do {
            Dispatch();
            ++attempts;
            if (Done()) break;
            for (const auto word : Output) Require(word == Untouched || word == Stored, "a skipped dispatch stored a partial result");
            Require(async, "a dispatch without APS5_ASYNC_DRAW_COMPILE was skipped");
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        } while (std::chrono::steady_clock::now() < deadline);
        Require(Done(), "the dispatch never stored after its shader was prepared and specialized in the background");
        Require(async || attempts == 1, "a dispatch without APS5_ASYNC_DRAW_COMPILE needed more than one attempt");
        const bool ahead = async && AgcDriver::DriverDetail::AsyncComputePipelineWords() == 0;
        const bool waitReady = AgcDriver::DriverDetail::AsyncDispatchWaitReady();
        const bool waits = async && (waitReady || (AgcDriver::DriverDetail::AsyncDispatchWait().count() > 0 && (!ahead || AgcDriver::DriverDetail::AsyncComputeWait().count() > 0)));
        if (mode == "--busy-pool-runs") Require(attempts == 1, "a dispatch whose shader or compute pipeline was held back by a busy library prebuild pool was skipped instead of waiting for it (" + std::to_string(attempts) + " attempts)");
        else if (mode == "--busy-pool-skips") Require(attempts > 1, "a dispatch whose wait cap is shorter than a busy library prebuild pool held its shader or compute pipeline back ran on its first attempt");
        else Require(!waits || attempts == 1, "a dispatch whose shader was prepared and specialized in the background within APS5_ASYNC_DISPATCH_WAIT_MS, and whose compute pipeline was built ahead within APS5_ASYNC_COMPUTE_WAIT_MS, was skipped (" + std::to_string(attempts) + " attempts)");
        const auto after = AgcDriver::VulkanDevice::ComputePipelineCounts();
        Require(after.created > before.created, "the dispatch stored without creating a compute pipeline");
        if (ahead) Require(after.created - before.created == after.ahead - before.ahead, "a dispatch with APS5_ASYNC_DRAW_COMPILE and APS5_ASYNC_COMPUTE_WORDS=0 created its compute pipeline itself (" + std::to_string(after.created - before.created) + " created, " + std::to_string(after.ahead - before.ahead) + " on the library prebuild pool)");
        else Require(after.ahead == before.ahead, "a dispatch whose compute pipeline is below APS5_ASYNC_COMPUTE_WORDS, or without APS5_ASYNC_DRAW_COMPILE, built its pipeline on the library prebuild pool");
        AgcDriverShutdown_nid_postfix();
        std::printf("async draw compile tests passed (%s, %zu dispatches)\n", async ? "enabled" : "disabled", attempts);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        AgcDriverShutdown_nid_postfix();
        return 1;
    }
}
