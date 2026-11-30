#include "prx/libSceAgcDriver/Execution/include/CompileBudget.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

namespace AgcDriver {

namespace {

#ifndef _WIN32
std::string readText(const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "r");
    if (file == nullptr) return {};
    std::string text;
    char block[1024];
    for (std::size_t read = 0; (read = std::fread(block, 1, sizeof(block), file)) != 0;) text.append(block, read);
    std::fclose(file);
    return text;
}
#endif

}

std::optional<CompileMemory> ReadCompileMemory() {
#ifdef _WIN32
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (::GlobalMemoryStatusEx(&status) == 0) return std::nullopt;
    return CompileMemory{status.ullAvailPhys, status.ullTotalPhys};
#else
    auto memory = ParseMemInfo(readText("/proc/meminfo"));
    if (!memory) return std::nullopt;
    auto path = ParseCgroupPath(readText("/proc/self/cgroup"));
    if (!path) return memory;
    const std::string root = "/sys/fs/cgroup";
    for (;;) {
        memory = LimitByCgroup(*memory, readText(root + *path + "/memory.max"), readText(root + *path + "/memory.current"));
        if (path->empty()) return memory;
        const auto slash = path->rfind('/');
        path->erase(slash == std::string::npos ? 0 : slash);
    }
#endif
}

CompileBudget& BackgroundCompileBudget() {
    static CompileBudget budget = [] {
        auto memory = BackgroundCompileMemoryFor(std::getenv("APS5_BACKGROUND_COMPILE_BYTES_PER_WORD"), std::getenv("APS5_BACKGROUND_COMPILE_FREE_FLOOR_MIB"));
        memory.read = ReadCompileMemory;
        return CompileBudget(BackgroundCompileLimitFor(std::getenv("APS5_BACKGROUND_COMPILE_KIB")), std::move(memory));
    }();
    return budget;
}

}
