# Super Resolution — Linux Radeon

[Русский](README.md) · **English**

A fork of Super Resolution for **Minecraft 1.21.1 / NeoForge**. It adds two upscalers for Linux x86-64 on AMD Radeon with Mesa RADV:

| Menu entry | Implementation |
| --- | --- |
| **D4R (DLSS for Radeon)** | Native D4R engine, Preset K / Dot2. Prepare the K-LDR model separately. |
| **FSR 4 (Vulkan Linux)** | FSR 4.1.2 via `fsr4up-vk`, using INT8 on Rembrandt. No separate model is needed. |

Both upscalers were tested in a Minecraft world on **Radeon 660M (Rembrandt)**. Wine is not required at runtime. The original Super Resolution algorithms are unchanged.

## Installation

1. Download the JAR from [Releases](https://github.com/xnef/superresolution/releases) and put it in `mods` for a NeoForge 1.21.1 instance running Java 21. Replace the old Super Resolution JAR; don't install both.
2. In `config/super_resolution/config.toml`, set `skip_init_vulkan = false` under `[debug]` and restart the game. Minecraft can keep using OpenGL for presentation.
3. If **Enable Upscaling** is disabled, activate a supported shader pack in Iris. For an ordinary shader pack, also set `enable_unstable_incompatible_shader_support = true` and restart the game.
4. Select **FSR 4 (Vulkan Linux)**, or set up a local K-LDR model before selecting **D4R**.

[Detailed setup, D4R model discovery, and build instructions](integration/README.en.md).

## Source code and licenses

This fork is based on [IReallyWantToSleep/superresolution](https://github.com/IReallyWantToSleep/superresolution). [D4R](https://github.com/countervolts/d4r) and [fsr4up-vk](https://github.com/auz466/fsr4up-vk) are Git submodules pinned to specific commits. The original mod is GPL-3.0; its native libraries are LGPL-3.0, with separate third-party notices. The fork's build includes the relevant D4R and fsr4up-vk notices. Proprietary DLSS weights are not distributed.

Upstream documentation: [English](docs/README_EN.md) · [日本語](docs/README_JP.md).
