# relinker

## add Functional

- An EXTRQ, INSERTQ or CLZERO that `--to-intel` cannot give a jump to its stub stays as it is and raises an illegal instruction on a host without SSE4a or CLZERO ([matcher](../../../core/relinker/codegen/src/x86/Amd64OnlyInstructionMatcher.cpp), [converter](../../../core/relinker/codegen/src/Amd64OnlyConverter.cpp)): a branch enters the site, or the instruction is shorter than a jump and its neighbours cannot hold one, nor for CLZERO a nearby island. Only on Windows, and only for an EXTRQ or INSERTQ that begins with its 66 or F2 prefix, does the libc [SSE4a trap emulation](../../../core/libs/prx/libc/src/specifics/windows/Sse4aEmulation.hpp) run it. Any other kept EXTRQ or INSERTQ, and every kept CLZERO, goes on Windows and Linux to a handler the title installed with `sceKernelInstallExceptionHandler` and otherwise to the crash report; on macOS the process ends. The conversion completes and lists the executable's kept sites as `kept: no room for a jump`, not a guest module's.

# libc

## change [SSE4a trap emulation]

- The libc [SSE4a trap emulation](../../../core/libs/prx/libc/src/specifics/windows/Sse4aEmulation.hpp) on Windows is superseded by `--to-intel`, except for the EXTRQ and INSERTQ sites that `--to-intel` keeps because it cannot place their stubs ([relinker](relinker.md)); those still need it.
