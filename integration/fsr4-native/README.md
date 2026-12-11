# Linux FSR4Up JNI bridge

Build the fsr4up-vk donor (tested at `bef010431d775de1d07e1145d387798ecf84c47b`) first, then run `bash integration/fsr4-native/build.sh [output-directory]`. The default output is `integration/fsr4-native/build/`. You need a JDK, a C++20 compiler and Vulkan development headers/library. `FSR4UP_ROOT`, `FSR4UP_LIBRARY`, `JAVA_HOME`, and `CXX` can override the default paths/tools.

Ship `libsr_fsr4up.so` and `amd_fidelityfx_upscaler_vk.so` together: the JNI bridge has a DT_NEEDED entry for the donor and a `$ORIGIN` RUNPATH. Do not mix the bridge headers and provider from different ABI revisions.

## Host contract

- Use a Vulkan 1.3 logical device configured for the selected donor network. The tested Rembrandt INT8 path enables `shaderFloat16`, `shaderInt8`, `shaderIntegerDotProduct`, `subgroupSizeControl` with 32-wide compute subgroups, `maintenance4`, `shaderStorageImageWriteWithoutFormat`, `shaderStorageImageExtendedFormats`, and compute `computeDerivativeGroupLinear` using the KHR extension (NV alias for a device that only exposes NV).
- Pass five `[VkImage, VkImageView, VkFormat, VkImageLayout, VkImageAspectFlags]` tuples: RGBA16F color, R32F depth, RG16F motion, RGBA16F output, optional 1×1 R32F exposure. Use five zeros for absent exposure. All are 2D color-aspect mip 0/layer 0; inputs need sampled usage, output needs storage usage. Render texture extent is set when creating the context; `record` reports the actual rendered rectangle at origin 0,0.
- `record` only writes to the provided, recording command buffer. The donor creates its own views from `VkImage`; the tuple view is not passed to it. Sampled resources enter and leave in `SHADER_READ_ONLY_OPTIMAL`; donor barriers temporarily use `GENERAL`. The output enters and leaves in `GENERAL`. The host owns queue-family/external ownership and semaphore synchronization. Motion vector scales are render pixels per input UV unit; pass frame time in milliseconds and vertical FOV in radians.
- Keep at most 15 frames unfinished per context and execute them in recording order. After successful recording, submit the command buffer. On a provider dispatch failure, discard the partially recorded commands and recreate the context. Drain all prior work before `destroy` and retire the context before replacing its images/device; the bridge does not wait or submit on the host's behalf.

## Native test

```sh
FSR4UP_TEST_GPU='Radeon 660M' FSR4UP_VERBOSE=1 bash integration/fsr4-native/test.sh
```

The fixture reuses D4R's image/buffer helpers, not its engine or models. The full suite includes a `gpu-no-provider` case for an INT8-only test GPU. To run just CPU argument checks, pass `null-create invalid-size`. With the Khronos validation layer available, run the same suite with `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` and `VK_LAYER_VALIDATE_SYNC=1`. The pinned donor has two known shader validation messages for this test: `VUID-vkCmdDispatch-OpImageWrite-08795` (three-component writes to RGBA16F) and `Undefined-Value-StorageImage-FormatMismatch-ImageView` (`rw_recurrent_0` format); see its `tests/validation.sh`. They also occur in its standalone harness. Other validation messages, including layout or synchronization hazards, are not expected.

Verified on Radeon 660M / RADV (Mesa 26.2.7): 17 ordinary frames and two HDR/auto-exposure frames, each with a fresh nonzero, finite GPU readback of all 262,144 RGB pixels. This synthetic Vulkan/JNI probe does not test the Minecraft external-memory path, image quality, performance, or FP8.
