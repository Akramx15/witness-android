#!/usr/bin/env bash
# one test cycle: rebuild cutils stub -> pack -> sign -> install -> launch -> logs
set -e
cd "$(dirname "$0")"
NDK="C:/Users/A/AppData/Local/Android/Sdk/ndk/26.1.10909125/toolchains/llvm/prebuilt/windows-x86_64/bin"
ADB="/c/Users/A/AppData/Local/Android/Sdk/platform-tools/adb.exe"
SRC="C:/Users/A/Downloads/Compressed/the-witness-v62-full-www.androidp1.com.apk"
TAG=${1:-w9}

"$NDK/aarch64-linux-android21-clang" -shared -fPIC -O2 -Wl,-soname,libcutils.so -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -o libcutils.so cutils_stub.c
[ -f egl_mesa_shim.c ] && "$NDK/aarch64-linux-android21-clang" -shared -fPIC -O2 -Wl,-soname,libEGX.so -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -o libEGX.so egl_mesa_shim.c -llog -ldl
[ -f libGLESvX.c ] && "$NDK/aarch64-linux-android21-clang" -shared -fPIC -O2 -Wl,-soname,libGLESvX.so -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -o libGLESvX.so libGLESvX.c -llog -ldl
python3 pack_stack.py "$SRC" "out/$TAG.apk" >/dev/null
bash tools/sign.sh "out/$TAG.apk" "out/$TAG-signed.apk" >/dev/null 2>&1
"$ADB" install -r -d --bypass-low-target-sdk-block "$(pwd -W)/out/$TAG-signed.apk" | tail -1
"$ADB" shell am force-stop com.nvidia.thekla.witness || true
"$ADB" logcat -c
"$ADB" shell am start -n com.nvidia.thekla.witness/com.nvidia.thekla.witness.TheWitnessNativeActivity >/dev/null 2>&1
sleep "${2:-12}"
"$ADB" logcat -d > "/tmp/$TAG.log"
grep -iE "WitnessEGLX|mesa|zink|kopper|freedreno|Fatal signal|dlopen failed|cannot locate|GL_VERSION|unsupported" "/tmp/$TAG.log" \
  | grep -viE "qdgralloc|FBAR|WindowManager|TaskInfo" | head -25
