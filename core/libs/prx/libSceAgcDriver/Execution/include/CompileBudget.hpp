#ifndef CORE_LIBS_PRX_LIBSCEAGCDRIVER_EXECUTION_INCLUDE_COMPILEBUDGET_HPP
#define CORE_LIBS_PRX_LIBSCEAGCDRIVER_EXECUTION_INCLUDE_COMPILEBUDGET_HPP

#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace AgcDriver {

struct CompileMemory {
    std::uint64_t available = 0;
    std::uint64_t total = 0;
};

struct CompileMemoryAdmission {
    std::uint64_t bytesPerWord = 0;
    std::optional<std::uint64_t> floorBytes;
    std::function<std::optional<CompileMemory>()> read;
    std::chrono::milliseconds recheck{500};
};

inline std::uint64_t SaturatingAdd(std::uint64_t left, std::uint64_t right) {
    return left > ~std::uint64_t{0} - right ? ~std::uint64_t{0} : left + right;
}

inline std::uint64_t SaturatingMultiply(std::uint64_t left, std::uint64_t right) {
    return right != 0 && left > ~std::uint64_t{0} / right ? ~std::uint64_t{0} : left * right;
}

inline std::uint64_t DefaultCompileFreeFloor(std::uint64_t total) {
    return (std::min)(std::uint64_t{4096} << 20u, total / 16u);
}

class CompileBudget {
public:
    class Hold {
    public:
        Hold(CompileBudget& budget, std::uint64_t bytes) : budget(budget), bytes(bytes), estimate(budget.estimateFor(bytes)) {
            std::unique_lock lock(budget.mutex);
            if (bytes > budget.limit) {
                ++budget.waitingAlone;
                budget.released.wait(lock, [&] { return budget.held == 0; });
                --budget.waitingAlone;
            } else {
                budget.waitUntil(lock, [&] { return budget.waitingAlone == 0 && budget.held + bytes <= budget.limit && budget.memoryAdmits(estimate); });
            }
            budget.held += bytes;
            budget.reserved += estimate;
            ++budget.building;
            if (budget.held > budget.peak) budget.peak = budget.held;
        }

        ~Hold() {
            {
                std::lock_guard lock(budget.mutex);
                budget.held -= bytes;
                budget.reserved -= estimate;
                --budget.building;
            }
            budget.released.notify_all();
        }

        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;

    private:
        CompileBudget& budget;
        std::uint64_t bytes;
        std::uint64_t estimate;
    };

    explicit CompileBudget(std::uint64_t limit, CompileMemoryAdmission memory = {}) : limit(limit), memory(std::move(memory)) {}

    std::uint64_t Peak() const {
        std::lock_guard lock(mutex);
        return peak;
    }

    std::uint64_t WaitingAlone() const {
        std::lock_guard lock(mutex);
        return waitingAlone;
    }

    std::uint64_t Reserved() const {
        std::lock_guard lock(mutex);
        return reserved;
    }

private:
    bool memoryEnabled() const { return memory.bytesPerWord != 0 && memory.read; }

    std::uint64_t estimateFor(std::uint64_t bytes) const {
        return memoryEnabled() ? SaturatingMultiply(bytes / sizeof(std::uint32_t), memory.bytesPerWord) : 0u;
    }

    bool memoryAdmits(std::uint64_t estimate) const {
        if (!memoryEnabled() || building == 0) return true;
        const auto reading = memory.read();
        if (!reading) return true;
        const auto floor = memory.floorBytes.value_or(DefaultCompileFreeFloor(reading->total));
        return reading->available >= SaturatingAdd(SaturatingAdd(floor, reserved), estimate);
    }

    template <typename TPredicate>
    void waitUntil(std::unique_lock<std::mutex>& lock, TPredicate predicate) {
        if (!memoryEnabled()) {
            released.wait(lock, predicate);
            return;
        }
        while (!predicate()) released.wait_for(lock, memory.recheck);
    }

    mutable std::mutex mutex;
    std::condition_variable released;
    std::uint64_t limit;
    CompileMemoryAdmission memory;
    std::uint64_t held = 0;
    std::uint64_t reserved = 0;
    std::uint64_t building = 0;
    std::uint64_t peak = 0;
    std::uint64_t waitingAlone = 0;
};

inline std::optional<std::uint64_t> CompileSettingNumber(const char* text) {
    if (text == nullptr || *text == '\0') return std::nullopt;
    const std::string_view view(text);
    std::uint64_t value = 0;
    const auto [end, error] = std::from_chars(view.data(), view.data() + view.size(), value);
    if (error != std::errc{} || end != view.data() + view.size()) return std::nullopt;
    return value;
}

inline std::uint64_t BackgroundCompileLimitFor(const char* configured) {
    constexpr std::uint64_t automaticKiB = 8192;
    return (configured != nullptr ? std::strtoull(configured, nullptr, 10) : automaticKiB) * 1024u;
}

inline CompileMemoryAdmission BackgroundCompileMemoryFor(const char* bytesPerWord, const char* floorMiB) {
    constexpr std::uint64_t automaticBytesPerWord = 2048;
    CompileMemoryAdmission admission;
    admission.bytesPerWord = CompileSettingNumber(bytesPerWord).value_or(automaticBytesPerWord);
    if (const auto floor = CompileSettingNumber(floorMiB)) admission.floorBytes = SaturatingMultiply(*floor, std::uint64_t{1} << 20u);
    return admission;
}

inline std::optional<std::uint64_t> MemInfoBytes(std::string_view meminfo, std::string_view key) {
    for (std::size_t start = 0; start < meminfo.size();) {
        auto end = meminfo.find('\n', start);
        if (end == std::string_view::npos) end = meminfo.size();
        auto line = meminfo.substr(start, end - start);
        start = end + 1;
        if (line.size() <= key.size() || line.substr(0, key.size()) != key || line[key.size()] != ':') continue;
        line.remove_prefix(key.size() + 1);
        line.remove_prefix((std::min)(line.find_first_not_of(' '), line.size()));
        std::uint64_t kib = 0;
        const auto [rest, error] = std::from_chars(line.data(), line.data() + line.size(), kib);
        if (error != std::errc{} || std::string_view(rest, line.data() + line.size() - rest) != " kB") return std::nullopt;
        return SaturatingMultiply(kib, 1024u);
    }
    return std::nullopt;
}

inline std::optional<CompileMemory> ParseMemInfo(std::string_view meminfo) {
    const auto available = MemInfoBytes(meminfo, "MemAvailable");
    const auto total = MemInfoBytes(meminfo, "MemTotal");
    if (!available || !total) return std::nullopt;
    return CompileMemory{*available, *total};
}

inline std::optional<std::string> ParseCgroupPath(std::string_view cgroup) {
    for (std::size_t start = 0; start < cgroup.size();) {
        auto end = cgroup.find('\n', start);
        if (end == std::string_view::npos) end = cgroup.size();
        const auto line = cgroup.substr(start, end - start);
        start = end + 1;
        if (line.substr(0, 3) != "0::") continue;
        std::string path(line.substr(3));
        while (!path.empty() && path.back() == '/') path.pop_back();
        return path;
    }
    return std::nullopt;
}

inline CompileMemory LimitByCgroup(CompileMemory memory, std::string_view max, std::string_view current) {
    const auto trim = [](std::string_view text) {
        while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) text.remove_suffix(1);
        return text;
    };
    max = trim(max);
    current = trim(current);
    std::uint64_t limit = 0;
    std::uint64_t used = 0;
    if (max.empty() || std::from_chars(max.data(), max.data() + max.size(), limit).ptr != max.data() + max.size()) return memory;
    if (current.empty() || std::from_chars(current.data(), current.data() + current.size(), used).ptr != current.data() + current.size()) return memory;
    memory.available = (std::min)(memory.available, limit > used ? limit - used : 0u);
    memory.total = (std::min)(memory.total, limit);
    return memory;
}

std::optional<CompileMemory> ReadCompileMemory();

CompileBudget& BackgroundCompileBudget();

}

#endif
