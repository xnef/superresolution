#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
donor=$(cd -- "${D4R_ROOT:-$here/../../d4r}" && pwd)
java=${JAVA_HOME:-/usr/lib/jvm/openjdk21}
out=${1:-$here/build}
mkdir -p -- "$out"
out=$(cd -- "$out" && pwd)
engine=${D4R_ENGINE_SO:-$donor/build/native-engine/libd4r_engine.so}
[[ -f "$engine" ]] || { printf 'Missing %s; build D4R with bash engine/build.sh or set D4R_ENGINE_SO.\n' "$engine" >&2; exit 1; }
mkdir -p -- "$out/test"
"$java/bin/javac" -h "$out/test" -d "$out/test" "$here/tests/D4rNative.java"
if [[ ! "$engine" -ef "$out/libd4r_engine.so" ]]; then
    install -m 755 -- "$engine" "$out/libd4r_engine.so"
fi
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -fPIC -fvisibility=hidden -shared -pthread -I"$out/test" -I"$java/include" -I"$java/include/linux" -I"$donor/engine" \
    "$here/bridge.cpp" -L"$out" -Wl,-z,defs -Wl,-soname,libsr_d4r.so -ld4r_engine -lvulkan '-Wl,-rpath,$ORIGIN' \
    -o "$out/libsr_d4r.so"
printf 'Built %s (with %s)\n' "$out/libsr_d4r.so" "$out/libd4r_engine.so"
