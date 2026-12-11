#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
donor=$(cd -- "${FSR4UP_ROOT:-$here/../../fsr4up-vk}" && pwd)
java=${JAVA_HOME:-$(dirname -- "$(dirname -- "$(readlink -f -- "$(command -v javac)")")")}
out=${1:-$here/build}
provider=${FSR4UP_LIBRARY:-$donor/build/amd_fidelityfx_upscaler_vk.so}
[[ -f "$provider" ]] || { printf 'Build fsr4up-vk first; missing %s\n' "$provider" >&2; exit 1; }
mkdir -p -- "$out/test"
out=$(cd -- "$out" && pwd)
"$java/bin/javac" -h "$out/test" -d "$out/test" "$here/tests/Fsr4UpNative.java"
api=$donor/third_party/amd-fidelityfx-api/ffx
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror -fPIC -fvisibility=hidden -shared \
    -I"$out/test" -I"$java/include" -I"$java/include/linux" -I"$api/api/include" -I"$api/upscalers/include" \
    "$here/bridge.cpp" "$provider" -Wl,-z,defs -lvulkan '-Wl,-rpath,$ORIGIN' -o "$out/libsr_fsr4up.so"
if [[ ! "$provider" -ef "$out/amd_fidelityfx_upscaler_vk.so" ]]; then
    install -m 755 -- "$provider" "$out/amd_fidelityfx_upscaler_vk.so"
fi
