# libSceAgcDriver

## add Functional

- [Pixel-interlock merges into DCC and non-resident color targets](../../../core/libs/prx/libSceAgcDriver/Graphics/src/GuestTextureResource.cpp) (libSceAgcDriver) - not measured on a console. The merge of a one-sample color target with DCC keys (a 4_4_4_4 blend or partial write, or an unclamped normalized blend) binds a merge descriptor that carries the keys' address, alpha position and pipe alignment, so the pixel shader reads and writes the target's resident image and the keys end uncompressed. Only blends into 4_4_4_4 targets are tested, under each clear code and component swap, on one NVIDIA GPU. A merge into a multisampled DCC target has no descriptor encoding and throws. Every merge throws when its target has no resident image (`APS5_NO_RESIDENT_TARGETS`, or a target that stays non-resident), as the merge stores only into a resident image.
