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
    $APP/bo1/{frame_pacer,shader_cache,touch_input,gamepad_map,game_fs,log,memory_check}.cpp \
    src/universal/ptr32_arena.cpp -lpthread -o "$OUT/platform"
"$OUT/platform"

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
