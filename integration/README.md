# Super Resolution для Linux с Radeon

**Русский** · [English](README.en.md)

Форк Super Resolution добавляет в **Minecraft 1.21.1 / NeoForge** два отдельных пункта: **D4R (DLSS for Radeon)** и **FSR 4 (Vulkan Linux)**. Оба используют нативный Vulkan через Mesa RADV; Wine во время игры не нужен. Исходные алгоритмы Super Resolution не заменены.

На **Radeon 660M (Rembrandt)** проверены D4R Preset K / Dot2 и FSR 4.1.2 / INT8: оба записывали команды апскейлинга из потока рендера в мире Minecraft с Iris. Производительность и качество картинки не сравнивались; другие видеокарты и драйверы не гарантированы.

## Установка

1. Скачайте JAR из раздела **Releases** и положите его в каталог `mods` экземпляра **NeoForge 1.21.1 / Java 21**. Уберите из `mods` предыдущий JAR Super Resolution: два одновременно не нужны.
2. В `config/super_resolution/config.toml` установите `skip_init_vulkan = false` в секции `[debug]` и перезапустите Minecraft. Менять режим показа на Vulkan не требуется: вход может оставаться OpenGL.
3. Если **Enable Upscaling** неактивна, включите в Iris шейдерпак, совместимый с Super Resolution. Для обычного шейдерпака установите `enable_unstable_incompatible_shader_support = true` в верхней части `config.toml` и перезапуститесь с активным шейдерпаком. Одной галочки без шейдерпака недостаточно.
4. Выберите **FSR 4 (Vulkan Linux)** или **D4R**. FSR 4 не требует отдельной модели или JVM-аргумента. Для D4R нужна локальная модель K-LDR: подробности ниже.

## Модель D4R

Подготовьте K-LDR инструментами закреплённой версии [`d4r`](../d4r). У необязательного JVM-аргумента `-Dsr.d4r.k-ldr=/абсолютный/путь` первый приоритет. Без аргумента мод ищет полную модель в папке экземпляра `d4r/engine/k-ldr`, затем в `${XDG_DATA_HOME:-$HOME/.local/share}/super-resolution/d4r/engine/k-ldr`. Проприетарные веса DLSS не входят в JAR и не публикуются.

## Сборка

Выполняйте из корня репозитория. Укажите JDK 21 в `JAVA_HOME`; для нативной сборки нужны компилятор C++20, загрузчик и заголовки Vulkan, Python 3, CMake, Ninja или Make, curl и glslangValidator.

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

Скрипт загружает и проверяет SHA-512 опубликованного JAR Super Resolution 0.9.3-alpha.1 для NeoForge. `PatchJar.java` добавляет классы и точки подключения в этот проверенный JAR; сборка не использует upstream Gradle для перепаковки. `fsr4up-vk` проверяет исходный DLL из AMD FidelityFX SDK 2.4.0 и использует его исключительно как входные данные сборки. Готовый JAR содержит Linux-библиотеки и уведомления об авторских правах, но не AMD DLL.

`d4r` и `fsr4up-vk` подключены как сабмодули на фиксированных коммитах. Скачанные бинарники, данные игры и веса не хранятся в Git. Контракты JNI и команды тестов: [D4R](native/README.md), [FSR4Up](fsr4-native/README.md).
