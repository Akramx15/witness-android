#!/bin/bash
# Build the libnvsi.so stub for aarch64 Android 21.
set -e
cd "$(dirname "$0")"
CC="C:/Users/A/AppData/Local/Android/Sdk/ndk/26.1.10909125/toolchains/llvm/prebuilt/windows-x86_64/bin/aarch64-linux-android21-clang"
"$CC" -shared -fPIC -O2 -Wl,-soname,libnvsi.so -o libnvsi.so nvsi_stub.c
