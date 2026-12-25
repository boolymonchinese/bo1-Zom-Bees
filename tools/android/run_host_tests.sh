#!/usr/bin/env bash
# Builds and runs every host test (C++ and Java). Needs a C++20 compiler, zlib headers and a JDK.
# Works on a CI runner (x86_64 or arm64) and in Termux (pkg install clang openjdk-17 zlib).
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
CXX="${CXX:-c++}"
SAN="${SAN--fsanitize=address,undefined}"   # SAN= (empty) disables sanitizers, e.g. in Termux
FLAGS="-std=c++20 -O1 -g -Wall -Wextra $SAN"
APP=android/app/src/main/cpp

echo "== host: $(uname -m), compiler: $($CXX --version | head -1)"

echo "== Ptr32 / arena"
$CXX $FLAGS -Isrc -Isrc/universal android/tests/test_ptr32.cpp src/universal/ptr32_arena.cpp -o "$OUT/ptr32"
"$OUT/ptr32"

echo "== platform components"
$CXX $FLAGS -I$APP -Isrc/universal android/tests/test_platform.cpp \
    $APP/bo1/{frame_pacer,shader_cache,touch_input,gamepad_map,game_fs,log,memory_check,low_window}.cpp \
    src/universal/ptr32_arena.cpp -lpthread -o "$OUT/platform"
"$OUT/platform"

echo "== x86 vector operations"
# On ARM these go through sse2neon: BO1_SSE2NEON_DIR=<checkout of DLTcollab/sse2neon>. Fetched if unset.
SIMD_INC=()
case "$(uname -m)" in
    aarch64|arm64)
        NEON="${BO1_SSE2NEON_DIR:-}"
        if [ -z "$NEON" ]; then
            NEON="$OUT/sse2neon"
            git init -q "$NEON"
            git -C "$NEON" fetch -q --depth 1 https://github.com/DLTcollab/sse2neon 2272251cc3ad9cba8b8c47c4065811cfb396b802
            git -C "$NEON" checkout -q FETCH_HEAD
        fi
        SIMD_INC=(-Iandroid/compat -I"$NEON") ;;
esac
$CXX $FLAGS "${SIMD_INC[@]}" android/tests/test_simd.cpp -o "$OUT/simd"
"$OUT/simd"

echo "== Win32 / MSVC CRT layer"
# Needs DXVK-native's Windows headers: BO1_DXVK_DIR=<checkout of doitsujin/dxvk>. Fetched (headers only) if unset.
DXVK_COMMIT="104cf5c72298db77b12e86bb5159b1b6c077c1dc"
DXVK="${BO1_DXVK_DIR:-}"
if [ -z "$DXVK" ]; then
    DXVK="$OUT/dxvk"
    git init -q "$DXVK"
    git -C "$DXVK" fetch -q --depth 1 https://github.com/doitsujin/dxvk "$DXVK_COMMIT"
    git -C "$DXVK" checkout -q FETCH_HEAD
fi
$CXX $FLAGS -Wno-missing-field-initializers -Wl,--wrap=fopen,--wrap=remove,--wrap=rename -Iandroid/compat -I"$DXVK/include/native/windows" -I$APP -Iandroid/tests \
    android/tests/test_win32.cpp $APP/bo1/win32/*.cpp $APP/bo1/game_fs.cpp $APP/bo1/log.cpp -lpthread -o "$OUT/win32"
"$OUT/win32"

echo "== fastfile inspector"
$CXX $FLAGS -I$APP -DBO1_ENGINE_ASSETNAMES="\"$PWD/src/database/db_assetnames.cpp\"" \
    android/tests/test_ff_inspect.cpp $APP/bo1/ff_inspect.cpp -lz -o "$OUT/ff"
"$OUT/ff"

echo "== Java"
J=android/app/src
mkdir -p "$OUT/java"
javac -d "$OUT/java" $J/main/java/com/bo1zombies/port/{GameDataValidator,ControlsLayout}.java $J/test/java/com/bo1zombies/port/*.java
for t in GameDataValidatorTest ControlsLayoutTest; do
    java -cp "$OUT/java" "com.bo1zombies.port.$t"
done
echo "ALL HOST TESTS PASSED"
