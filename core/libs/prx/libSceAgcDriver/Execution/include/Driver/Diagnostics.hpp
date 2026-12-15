#ifndef CORE_LIBS_PRX_LIBSCEAGCDRIVER_EXECUTION_INCLUDE_DRIVER_DIAGNOSTICS_HPP
#define CORE_LIBS_PRX_LIBSCEAGCDRIVER_EXECUTION_INCLUDE_DRIVER_DIAGNOSTICS_HPP

#include "prx/libSceAgcDriver/Execution/include/QueueState.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace ShaderRecompiler {
struct RecompileResult;
}

namespace AgcDriver {
class VulkanDevice;
}

namespace AgcDriver::DriverDetail {

double TraceMs();

bool SkippedShader(std::uint64_t address);

class RefusedDraw final : public std::runtime_error {
public:
    RefusedDraw(std::uint64_t address, const std::string& what) : std::runtime_error(what), address(address) {}
    std::uint64_t address;
};

class DrawCompilePending final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

bool SkipRefusedDraws();
void ReportRejectedDraw(std::string_view reason);
bool AsyncDrawCompile();
std::size_t AsyncComputePipelineWords();
std::chrono::milliseconds AsyncDispatchWait();
std::chrono::milliseconds AsyncComputeWait();
bool AsyncDispatchWaitReady();
void NoteLongDispatchWait(std::uint64_t address, const char* what, std::chrono::steady_clock::duration waited);

class StillWaiting {
public:
    using Clock = std::chrono::steady_clock;
    StillWaiting(std::uint64_t address, const char* what, Clock::time_point start, Clock::duration interval);
    Clock::time_point Next() const { return next; }
    std::optional<std::string> Poll(Clock::time_point now);

private:
    std::uint64_t address;
    const char* what;
    Clock::time_point start;
    Clock::duration interval;
    Clock::time_point next;
};

bool WaitUntilReady(std::uint64_t address, const char* what, const std::function<bool(std::chrono::steady_clock::time_point)>& waitUntil, std::chrono::steady_clock::duration interval = std::chrono::seconds(10), const std::function<void(const std::string&)>& report = {});

bool AwaitPipelineAhead(VulkanDevice& device, const ShaderRecompiler::RecompileResult& shader, std::uint64_t address = 0);

class SlidingWaitBudget {
public:
    using Clock = std::chrono::steady_clock;
    struct Grant {
        std::uint64_t id = 0;
        Clock::duration allowed{};
    };
    SlidingWaitBudget(Clock::duration perWait, Clock::duration window, Clock::duration total);
    Grant Take(Clock::time_point now);
    void Finish(const Grant& grant, Clock::time_point end);

private:
    Clock::duration perWait;
    Clock::duration window;
    Clock::duration total;
    std::mutex mutex;
    std::uint64_t nextId = 1;
    std::map<std::uint64_t, std::pair<Clock::time_point, Clock::time_point>> waits;
};

SlidingWaitBudget& ComputePipelineWaitBudget();

class BackgroundWaitScope {
public:
    explicit BackgroundWaitScope(std::uint64_t address = 0, bool lookAhead = false);
    ~BackgroundWaitScope();
    BackgroundWaitScope(const BackgroundWaitScope&) = delete;
    BackgroundWaitScope& operator=(const BackgroundWaitScope&) = delete;

private:
    std::uint64_t previous;
};

class SynchronousDrawCompileScope {
public:
    SynchronousDrawCompileScope();
    ~SynchronousDrawCompileScope();
    SynchronousDrawCompileScope(const SynchronousDrawCompileScope&) = delete;
    SynchronousDrawCompileScope& operator=(const SynchronousDrawCompileScope&) = delete;

private:
    bool previous;
};

bool AwaitBackgroundJob(std::mutex& mutex, const bool& finished, bool& waited, bool expected = true);
void NoteDispatchDropped(std::uint64_t address);
void NoteDispatchRecorded(std::uint64_t address);

void ReportRefusedDraw(const RefusedDraw& refused);
std::optional<std::size_t> RefusedShaderCount();

bool SkipRefusedDispatches();
void ReportRefusedDispatch(std::uint64_t address, std::string_view reason);
bool RefusedDispatch(std::uint64_t address);
std::size_t MaxComputeSpirvWords();

void require(bool condition, const char* reason);

std::uint32_t readRegister(const Registers& registers, std::uint32_t offset);

std::uint32_t readUserData(const Registers& shader, std::uint32_t offset);

}

#endif
