#!/bin/sh
# Cross-build Mesa (freedreno/kgsl + EGL + desktop GL) for aarch64 Android API 26.
# Run from git-bash: sh build.sh [setup|drm|mesa|libs|all]
# Layout: <proj>/mesa, <proj>/libdrm (sources) ; <proj>/deps-android-arm64 (sysroot) ;
#         <proj>/build-drm, <proj>/build-mesa (build dirs)
set -e

PROJ=$(cd "$(dirname "$0")" && pwd -W)   # native C:/ path: meson.exe is a native binary
NDK="C:/Users/A/AppData/Local/Android/Sdk/ndk/26.1.10909125/toolchains/llvm/prebuilt/windows-x86_64"
CROSS="$PROJ/android-aarch64-cross.txt"
DEPS="$PROJ/deps-android-arm64"
MESON="$PROJ/.venv/Scripts/meson.exe"
# meson.exe only honours Windows-form (backslash) PATH entries: forward-slash entries
# are silently ignored, which is why flex/mako probes failed. Prepend via cygpath -w.
PATH="$(cygpath -w "$PROJ/.venv/Scripts");$(cygpath -w "$PROJ/.tools");$PATH"
export PATH
# belt-and-braces: mako/pyyaml live in this venv even if another python3 is found first
export PYTHONPATH="$PROJ/.venv/Lib/site-packages"
# mesa git checkouts need flex/bison; portable winflexbison lives in .tools (no admin install)
export PKG_CONFIG_LIBDIR="$DEPS/usr/lib/pkgconfig"   # deps use prefix=/usr + destdir
export PKG_CONFIG_PATH=

case "${1:-all}" in
zlib)
    # freedreno's rd_output.c calls gzopen/gzwrite unguarded in mesa 26.3, so zlib is a
    # hard dep. zlib 1.3.1 has no meson support -> cmake with the NDK toolchain file.
    [ -d "$PROJ/zlib" ] || {
        curl -sSL --max-time 180 -o "$PROJ/.tools/zlib.tar.gz" \
            https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
        mkdir -p "$PROJ/zlib" && (cd "$PROJ/zlib" && tar -xzf ../.tools/zlib.tar.gz --strip-components=1)
    }
    cmake -S "$PROJ/zlib" -B "$PROJ/build-zlib" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="C:/Users/A/AppData/Local/Android/Sdk/ndk/26.1.10909125/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
        -DCMAKE_INSTALL_PREFIX="$DEPS/usr" -DCMAKE_BUILD_TYPE=Release \
        -DZLIB_BUILD_EXAMPLES=OFF
    cmake --build "$PROJ/build-zlib" -j 8
    cmake --install "$PROJ/build-zlib"
    # zlib's cmake install writes no .pc; mesa looks one up via pkg-config
    mkdir -p "$DEPS/usr/lib/pkgconfig"
    printf 'prefix=/usr\nincludedir=${prefix}/include\nlibdir=${prefix}/lib\n\nName: zlib\nDescription: zlib compression library\nVersion: 1.3.1\nLibs: -L${libdir} -lz\nCflags: -I${includedir}\n' \
        > "$DEPS/usr/lib/pkgconfig/zlib.pc"
    ;;
drm)
    "$MESON" setup "$PROJ/build-drm" "$PROJ/libdrm" --cross-file "$CROSS" \
        --prefix /usr \
        -Dfreedreno=enabled -Dintel=disabled -Dradeon=disabled -Damdgpu=disabled \
        -Dnouveau=disabled -Dvmwgfx=disabled -Dvc4=disabled -Detnaviv=disabled -Dtests=false
    "$MESON" install -C "$PROJ/build-drm" --destdir "$DEPS"
    ;;
mesa)
    # Windows git checks symlinks out as text files holding the target path; the one
    # that matters for compiling is android_stub/sync/sync.h (a real symlink upstream)
    f="$PROJ/mesa/include/android_stub/sync/sync.h"
    if [ -f "$f" ] && [ "$(wc -c <"$f")" -lt 64 ]; then
        cp "$PROJ/mesa/include/android_stub/android/sync.h" "$f"
    fi
    # local patches: mesa 26.3 assumes a Windows *target* whenever the build host is
    # Windows (win_flex --wincompat -> <io.h>, awk path check). See patches/.
    for p in "$PROJ"/patches/*.patch; do
        git -C "$PROJ/mesa" apply --reverse --check "$p" 2>/dev/null ||
            git -C "$PROJ/mesa" apply "$p"
    done
    RECONF=
    if [ -d "$PROJ/build-mesa" ]; then RECONF=--reconfigure; fi
    "$MESON" setup $RECONF "$PROJ/build-mesa" "$PROJ/mesa" --cross-file "$CROSS" \
        -Dplatforms=android \
        -Dgallium-drivers=freedreno \
        -Dfreedreno-kmds=kgsl \
        -Dvulkan-drivers= \
        -Degl=enabled -Dgles2=enabled -Dopengl=true -Dgles1=disabled \
        -Dglx=disabled -Dgbm=disabled -Ddri-drivers-path=/system/lib64 \
        -Dandroid-stub=true \
        -Dllvm=disabled -Dgallium-rusticl=false \
        -Dgallium-va=disabled -Dvideo-codecs= \
        -Dzlib=enabled -Dzstd=disabled -Dshader-cache=disabled \
        -Dlibunwind=disabled -Dlmsensors=disabled -Dvalgrind=disabled \
        -Dtools= -Dbuild-tests=false -Dandroid-libbacktrace=disabled
    ;;
libs)
    # Only what a GL driver needs: EGL + the DRI gallium driver (+ GLESv2 for the GLES path).
    # ninja, not `meson compile`: these are ninja output paths, not meson target names.
    # -k 0 + retries: win_flex races on its fixed %TEMP% output name when several
    # lexers generate in parallel and can write a scanner into the wrong output file.
    # Pass 1 goes wide; retries purge the generated scanners and run serially.
    try=0
    while :; do
        try=$((try + 1))
        if [ "$try" -eq 1 ]; then jobs=8; else jobs=1; fi
        ninja -C "$PROJ/build-mesa" -j "$jobs" -k 0 \
            src/egl/libEGL.so \
            src/gallium/targets/dri/libgallium_dri.so \
            src/mesa/glapi/es2api/libGLESv2.so && break
        [ "$try" -ge 3 ] && { echo "ninja still failing after $try passes" >&2; exit 1; }
        echo "ninja pass $try failed; purging generated scanners and retrying serially" >&2
        find "$PROJ/build-mesa/src" \( -name '*-lex.c' -o -name 'ir3_lexer.c' \
            -o -name 'lex.yy.c' -o -name 'glsl_lexer.cpp' -o -name 'glsl_parser.cpp' \) \
            -delete
    done
    ;;
all)
    sh "$0" zlib
    sh "$0" drm
    sh "$0" mesa
    sh "$0" libs
    ;;
*)
    echo "usage: sh build.sh [drm|mesa|libs|all]" >&2
    exit 2
    ;;
esac
