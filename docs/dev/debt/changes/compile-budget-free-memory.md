# libSceAgcDriver

## add Functional

- [Free memory for background compute builds](../../../core/libs/prx/libSceAgcDriver/Execution/include/CompileBudget.hpp) (libSceAgcDriver) - the host memory a compute pipeline built ahead of its dispatch takes while it compiles is estimated as `APS5_BACKGROUND_COMPILE_BYTES_PER_WORD` times its SPIR-V words, a rate taken from NVIDIA drivers only; other drivers are unmeasured. The estimate is held for the whole build, although the compiler reaches its peak only near the end. Under a cgroup v2 limit, `memory.current` includes page cache the kernel can reclaim, so a build can wait while that memory could be freed.
