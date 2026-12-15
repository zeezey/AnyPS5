# libSceAgcDriver

## add Functional

- [Dropped compute dispatches under async compile](../../../core/libs/prx/libSceAgcDriver/Execution/src/Driver/Diagnostics.cpp) (`APS5_ASYNC_DRAW_COMPILE`) - a compute dispatch whose shader preparation or specialization is not ready within `APS5_ASYNC_DISPATCH_WAIT_MS` is dropped, and one whose compute pipeline is not built within `APS5_ASYNC_COMPUTE_WAIT_MS` is skipped; its writes never happen and later passes read what it did not write. On PPSA38500 with an NVIDIA GPU, 8 of 12 async boots that dropped dispatches lost the device, 0 of 3 with both caps at 60000 ms; on an RX 7900 XT a cold vkQuake lost the device with a 2000 ms compute wait (#26165). `APS5_ASYNC_DISPATCH_WAIT_READY` waits until the work is ready instead and is off by default. Closes when: a dropped dispatch is run once its work is ready, or one default is shown safe on both.
