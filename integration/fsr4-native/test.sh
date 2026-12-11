#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
java=${JAVA_HOME:-$(dirname -- "$(dirname -- "$(readlink -f -- "$(command -v javac)")")")}
out=${FSR4UP_BUILD_DIR:-$here/build}
mode=("$@")
if [[ ${#mode[@]} -eq 0 ]]; then
    mode=(null-create invalid-size gpu-create gpu-no-provider gpu-record gpu-auto-exposure
          gpu-null-array gpu-render-size gpu-pre-exposure gpu-bad-exposure gpu-bad-output gpu-alias
          gpu-closed gpu-no-cmd)
fi
bash "$here/build.sh" "$out"
out=$(cd -- "$out" && pwd)
if [[ " ${mode[*]} " == *' gpu-'* ]]; then
    d4r=$(cd -- "${D4R_ROOT:-$here/../../d4r}" && pwd)
    "${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
        -fPIC -fvisibility=hidden -ffunction-sections -fdata-sections -shared \
        -I"$out/test" -I"$java/include" -I"$java/include/linux" -I"$d4r/engine" \
        "$here/tests/gpu_fixture.cpp" -Wl,--gc-sections,-z,defs -lvulkan -o "$out/libsr_fsr4up_test.so"
fi
for test in "${mode[@]}"; do
    args=("$out/libsr_fsr4up.so" "$test" "$out/libsr_fsr4up_test.so")
    if [[ "$test" == gpu-no-provider ]]; then
        FSR4UP_INT8=0 "$java/bin/java" -Xcheck:jni -cp "$out/test" io.homo.superresolution.common.upscale.algo.fsr4up.Fsr4UpNative "${args[@]}"
    else
        "$java/bin/java" -Xcheck:jni -cp "$out/test" io.homo.superresolution.common.upscale.algo.fsr4up.Fsr4UpNative "${args[@]}"
    fi
done
