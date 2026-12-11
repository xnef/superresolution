#!/usr/bin/env bash
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
donor=$(cd -- "${D4R_ROOT:-$here/../../d4r}" && pwd)
java=${JAVA_HOME:-/usr/lib/jvm/openjdk21}
out=${D4R_TEST_BUILD_DIR:-$here/build}
[[ $# -le 2 ]] || { printf 'Usage: %s [HDR_MODEL_DIR [LDR_MODEL_DIR]]\n' "$0" >&2; exit 2; }
bash "$here/build.sh" "$out"
out=$(cd -- "$out" && pwd)
run() {
    "$java/bin/java" -Xcheck:jni -cp "$out/test" io.homo.superresolution.common.upscale.algo.d4r.D4rNative "$out/libsr_d4r.so" "$@"
}
for mode in null-model invalid-size null-vk; do run "$mode"; done
if [[ $# -eq 0 ]]; then exit; fi
"${CXX:-g++}" -std=c++20 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -fPIC -fvisibility=hidden -shared -I"$out/test" -I"$java/include" -I"$java/include/linux" -I"$donor/engine" \
    "$here/tests/gpu_fixture.cpp" -L"$out" -Wl,-z,defs -ld4r_engine -lvulkan '-Wl,-rpath,$ORIGIN' -o "$out/libsr_d4r_test.so"
export D4R_ENGINE_TEST_NO_COOPMAT=1
for mode in gpu-create gpu-draw gpu-invalid gpu-destroy gpu-record; do
    run "$mode" "$out/libsr_d4r_test.so" "$1" true
done
if [[ $# -eq 2 ]]; then run gpu-record "$out/libsr_d4r_test.so" "$2" false; fi
