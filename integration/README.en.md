# Super Resolution for Linux Radeon

[Русский](README.md) · **English**

This fork adds two separate entries to the **Minecraft 1.21.1 / NeoForge** build: **D4R (DLSS for Radeon)** and **FSR 4 (Vulkan Linux)**. Both use native Vulkan on Mesa RADV, with no Wine dependency at runtime. The original Super Resolution algorithms are unchanged.

D4R Preset K / Dot2 and FSR 4.1.2 / INT8 were tested on **Radeon 660M (Rembrandt)**. Both recorded upscaling commands from Minecraft's render thread in a local world with Iris and an active shader pack. This was not a comparison of performance or image quality; other GPU and driver combinations are not guaranteed.

## Installation

1. Download the JAR from [Releases](https://github.com/xnef/superresolution/releases) and put it in `mods` for your **NeoForge 1.21.1 / Java 21** instance. Remove the old Super Resolution JAR from that directory.
2. In `config/super_resolution/config.toml`, set `skip_init_vulkan = false` in `[debug]` and restart Minecraft. You can leave presentation on OpenGL.
3. If **Enable Upscaling** is disabled, activate a Super Resolution-compatible shader pack in Iris. For an ordinary shader pack, also set top-level `enable_unstable_incompatible_shader_support = true` and restart with the pack enabled. The setting alone is not enough without an active shader pack.
4. Select **FSR 4 (Vulkan Linux)** or **D4R**. FSR 4 does not need an external model or JVM argument. D4R requires a local K-LDR model.

## D4R model

Build K-LDR using the tools from the pinned [D4R submodule](../d4r). An explicit JVM argument `-Dsr.d4r.k-ldr=/absolute/model/path` takes priority. Otherwise, the mod looks for a complete model under `d4r/engine/k-ldr` in the instance, then in `${XDG_DATA_HOME:-$HOME/.local/share}/super-resolution/d4r/engine/k-ldr`. Proprietary DLSS weights are neither bundled nor distributed.

## Building

Run these commands from the repository root. Set `JAVA_HOME` to a JDK 21 installation. Native builds also require a C++20 compiler, Vulkan loader and headers, Python 3, CMake, Ninja or Make, curl, and glslangValidator.

```sh
git submodule update --init d4r fsr4up-vk
python3 integration/fetch_upstream.py
(cd d4r && bash engine/build.sh)
(cd fsr4up-vk && bash tools/build/linux.sh)
bash integration/native/build.sh
bash integration/fsr4-native/build.sh
python3 integration/build.py \
  --native integration/native/build/libsr_d4r.so \
  --fsr4-native integration/fsr4-native/build/libsr_fsr4up.so \
  --output integration/out/super-resolution-neoforge-1.21.1-linux-radeon.jar
```

The fetch script downloads the published Super Resolution 0.9.3-alpha.1 NeoForge JAR and verifies its SHA-512. `PatchJar.java` adds classes and integration hooks to that verified JAR; it does not repack the mod with the upstream Gradle build. `fsr4up-vk` verifies the AMD FidelityFX SDK 2.4.0 DLL and uses it only as build input. The output JAR includes Linux libraries and copyright notices, not the AMD DLL.

`d4r` and `fsr4up-vk` are Git submodules pinned to specific commits. Downloaded binaries, game data, and model weights are not stored in Git. For JNI contracts and test commands, see [D4R](native/README.md) and [FSR4Up](fsr4-native/README.md).
