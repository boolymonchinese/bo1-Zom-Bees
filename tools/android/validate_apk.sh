#!/usr/bin/env bash
# Checks the built APK: package, ABI, no permissions, 64-bit library with every JNI method the Java side declares.
# Usage: validate_apk.sh <app.apk>   (needs ANDROID_HOME and the NDK)
set -euo pipefail
APK="$1"
BT="$ANDROID_HOME/build-tools/34.0.0"
LLVM="$ANDROID_HOME/ndk/${NDK_VERSION:?}/toolchains/llvm/prebuilt/linux-x86_64/bin"
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
fail=0
check() { if eval "$2" >/dev/null 2>&1; then echo "PASS  $1"; else echo "FAIL  $1"; fail=1; fi; }

"$BT/aapt2" dump badging "$APK" > "$TMP/badging.txt"
grep -E "^(package|sdkVersion|targetSdkVersion|native-code|uses-permission|application-label:)" "$TMP/badging.txt" || true
check "package id" "grep -q \"name='com.bo1zombies.port'\" $TMP/badging.txt"
check "arm64-v8a only" "grep -qx \"native-code: 'arm64-v8a'\" $TMP/badging.txt"
check "no permissions requested" "! grep -q '^uses-permission' $TMP/badging.txt"
check "signature verifies" "$BT/apksigner verify $APK"
check "zip alignment" "$BT/zipalign -c 4 $APK"

unzip -q -o "$APK" 'lib/arm64-v8a/*' -d "$TMP"
LIB="$TMP/lib/arm64-v8a/libbo1port.so"
check "native library present" "test -f $LIB"
"$LLVM/llvm-readelf" -h "$LIB" | grep -E "Class|Machine"
check "64-bit AArch64 ELF" "$LLVM/llvm-readelf -h $LIB | grep -q AArch64"
check "LOAD segments aligned for 16 KiB pages" "! $LLVM/llvm-readelf -lW $LIB | awk '\$1==\"LOAD\"{print \$NF}' | grep -qv 0x4000"

"$LLVM/llvm-nm" -D --defined-only "$LIB" > "$TMP/syms.txt"
missing=0
for m in $(grep -oE "public static native [^ ]+ [a-zA-Z0-9_]+\(" "$REPO/android/app/src/main/java/com/bo1zombies/port/NativeBridge.java" | sed -E 's/.* ([a-zA-Z0-9_]+)\($/\1/'); do
    grep -q " Java_com_bo1zombies_port_NativeBridge_$m\$" "$TMP/syms.txt" || { echo "missing JNI symbol: $m"; missing=1; }
done
check "all declared native methods exported" "test $missing = 0"
ls -l "$APK" "$LIB"
exit $fail
