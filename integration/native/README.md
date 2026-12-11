# SuperResolution D4R Preset K JNI (Linux x86-64)

## Build and package

From the project root, run `bash integration/native/build.sh`. This uses the sibling `d4r` headers and the already-built `d4r/build/native-engine/libd4r_engine.so` from `bash engine/build.sh` run in the donor repo. Optional overrides: `JAVA_HOME`, `CXX`, `D4R_ROOT`, `D4R_ENGINE_SO`; pass a single output directory argument to replace `integration/native/build`.

Ship **both** `build/libsr_d4r.so` and `build/libd4r_engine.so` beside each other, from matching donor sources and binaries (tested with `d4r` revision `973fea7`). If shipping in a JAR, extract both into the same directory before calling `System.load` on the absolute path to `libsr_d4r.so`; its `$ORIGIN` RUNPATH resolves the donor. The host supplies the Vulkan loader and the C/C++ runtime. The test JNI library is not a runtime dependency. Preserve donor license/notice files when redistributing. No weights, shaders from a compiled model, or proprietary SDK binaries are packaged by this build.

## Host requirements

- Linux x86-64, AMD Mesa RADV, Vulkan **1.3** application/device. Dot2 always selected; `D4R_ENGINE_K_NETWORK=matrix` is rejected. No cooperative-matrix enablement or NGX installation is needed for the bridge itself.
- Before exposing the backend, enable on the *logical device*: `shaderInt16` and `shaderStorageImageExtendedFormats` (core feature struct); `storageBuffer16BitAccess` (1.1); `shaderFloat16` and `vulkanMemoryModel` (1.2); `subgroupSizeControl` and `computeFullSubgroups` (1.3). The physical device must provide 32/64-wide compute subgroups. The bridge checks advertised device properties/features; raw handles do not reveal which features the caller enabled when creating its logical device. Do not enter the JNI bridge when the host device contract is unmet. The unmodified SuperResolution `VkRenderSystem` requests Vulkan 1.2 and does not enable all these features; VulkanMod integration also needs to request them through its separate feature registration path.
- Use a trusted Preset K directory built by donor `engine/compile_k.py`, including unchanged generated `model.json` and Dot2 modules. Prefer a `--ldr` package for ordinary Minecraft, with `hdr=false` and display-referred input. For a `hdr` package, set `hdr=true` and supply linear HDR input; the bridge uses the model's automatic exposure stages at unity exposure/pre-exposure scales. It does not certify third-party shader content or model hashes.

## JNI contract

The class is `io.homo.superresolution.common.upscale.algo.d4r.D4rNative`; JNI signatures are in `tests/D4rNative.java` and checked against the generated JNI header during the build. `create` returns a nonzero opaque token. Any Vulkan handles passed must be real, live, and from the same host device/instance. Output width and height must each be 256–8192 (actual feasible sizes also depend on device limits/memory); max render dimensions must be positive and no larger than output. Extents can change within those maxima.

Pass exactly 20 longs. Each consecutive group is `[VkImage, VkImageView, VkFormat, current VkImageLayout, VkImageAspectFlags]`:

| Group | Format | Current layout | Image/view usage |
|---|---|---|---|
| Color | `VK_FORMAT_R16G16B16A16_SFLOAT` | `GENERAL` or `SHADER_READ_ONLY_OPTIMAL` | `SAMPLED` |
| Depth | `VK_FORMAT_R32_SFLOAT` | `GENERAL` or `SHADER_READ_ONLY_OPTIMAL` | `SAMPLED` |
| Motion | `VK_FORMAT_R16G16_SFLOAT` | `GENERAL` or `SHADER_READ_ONLY_OPTIMAL` | `SAMPLED` |
| Output | `VK_FORMAT_R16G16B16A16_SFLOAT` | `GENERAL` | `STORAGE` |

Use single-sample, matching-format 2D views of one mip and layer covering the active rectangle starting at `(0,0)`. All aspects are `VK_IMAGE_ASPECT_COLOR_BIT`, **including depth**, which is a float plane, not a depth/stencil attachment. Use an output distinct from every input. JNI cannot inspect view type, extent, usage, true image layout, memory aliasing, or validity of nonzero Vulkan handles; the caller must guarantee them. No conversion, layout mutation, ownership transfer, or output fallback occurs. Regular depth (`depthInverted=false`) needs a current shader package (`direct_origins.bin` revision 2+).

Motion is at render resolution, pointing toward the previous sample. Pass NGX-style scales (normalized vectors: normally render width and height with sign as appropriate). JNI multiplies each by `outputSize / renderSize`. If both scales are zero, this selects engine defaults for motion already in render pixels. Jitter is signed subpixel displacement in render pixels (each axis ±1 at most); jittered motion uses `(currentJitter - previousJitter) / ngxScale` in input motion units, except on reset. The first call and any render-size change reset history.

Record outside render passes/dynamic rendering, on a compute-capable queue with the borrowed images already owned and transitioned; the engine supplies compute ordering but not host OpenGL/Vulkan interop or queue ownership/layout barriers. Keep all borrowed image/view handles live until `destroy` (descriptors are cached). The first `record` includes the upload and initialization ahead of inference in the same command buffer. Submit every successful recording exactly once and in order. Never submit a partial recording after an exception. Discarded/failed command buffers or submissions require context recreation, since native upload/history state is advanced while recording. A donor exception poisons the token; pre-record validation exceptions do not. `record` and `destroy` do not submit or wait; the Java owner must quiesce the device and discard any unsubmitted recorded commands before destroying. `destroy(0)` and repeated destroys are harmless; `record` on a closed or unknown token throws `IllegalStateException`.

## Tests

- `bash integration/native/test.sh` loads the actual JNI library with Java 21 `-Xcheck:jni` and checks null model, invalid size, and null Vulkan handles before Vulkan access.
- `bash integration/native/test.sh d4r/build/k-probe/model integration/native/build/fixtures/synth-ldr` also runs real JNI create/record/destroy checks on GPU. The second model can be built from the existing synthetic parameters with `/usr/bin/python3 -B d4r/engine/compile_k.py d4r/build/k-probe/params d4r/build/k-probe/lut.bin integration/native/build/fixtures/synth-ldr --ldr`.
- The GPU test verifies unsupported variant, output format, depth aspect and stale context rejection; it records two frames at 256² → 512², submits, waits at the caller, and reads back the storage output. On Radeon 660M RADV, both synthetic LDR and HDR produced finite RGB output across the whole image. This is native JNI/GPU smoke coverage, not model accuracy, Vulkan validation-layer coverage, or an in-game result. Focused executable RED and GREEN logs are under `build/evidence/`; the earlier no-library failure is interface-only RED.
