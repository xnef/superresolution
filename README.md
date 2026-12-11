# Super Resolution — Linux Radeon

**Русский** · [English](README.en.md)

Форк мода Super Resolution для **Minecraft 1.21.1 / NeoForge**. Добавляет два отдельных апскейлера для Linux x86-64 с AMD Radeon и Mesa RADV:

| Пункт в меню | Реализация |
| --- | --- |
| **D4R (DLSS for Radeon)** | Нативный движок D4R, Preset K / Dot2. Модель K-LDR подготавливается отдельно. |
| **FSR 4 (Vulkan Linux)** | FSR 4.1.2 через `fsr4up-vk`; на Rembrandt — INT8. Отдельная модель не нужна. |

Оба апскейлера проверены в мире Minecraft на **Radeon 660M (Rembrandt)**. Wine во время игры не нужен. Остальные алгоритмы оригинального мода сохранены.

## Как установить

1. Скачайте JAR из раздела **Releases** и положите его в `mods` экземпляра NeoForge 1.21.1 с Java 21 **вместо** старого Super Resolution.
2. В `config/super_resolution/config.toml` установите `skip_init_vulkan = false` в секции `[debug]` и перезапустите игру. Minecraft может остаться на OpenGL.
3. Если **Enable Upscaling** неактивна, включите в Iris поддерживаемый шейдерпак. Для обычного шейдерпака дополнительно установите `enable_unstable_incompatible_shader_support = true` и перезапуститесь.
4. Выберите **FSR 4 (Vulkan Linux)**. Если хотите использовать **D4R**, сначала настройте локальную модель K-LDR.

[Подробная установка, модель D4R и сборка из исходников](integration/README.md).

## Исходники и лицензии

Форк основан на [IReallyWantToSleep/superresolution](https://github.com/IReallyWantToSleep/superresolution). [D4R](https://github.com/countervolts/d4r) и [fsr4up-vk](https://github.com/auz466/fsr4up-vk) подключены как Git-сабмодули на фиксированных коммитах. Оригинальный мод распространяется по GPL-3.0; его нативные библиотеки — по LGPL-3.0, с отдельными уведомлениями сторонних компонентов. В сборку форка входят соответствующие уведомления D4R и fsr4up-vk. Проприетарные веса DLSS не публикуются.

Документация оригинального проекта: [English](docs/README_EN.md) · [日本語](docs/README_JP.md).
