#!/bin/sh
# build_runtime.sh SYSROOT MESA_SOURCE WORK OUT
#
# The GPU renderer of the interface's glass as the recovery image carries it (tools/build_decrypt_image.py
# --gpu-glass OUT): the helper glass_gpu and, in OUT/lib, a Mesa with the Panfrost driver alone: no LLVM, no window
# system, no shader cache (17 MB, 3.6 MB packed; Alpine's packages with every driver and LLVM are 82 MB packed).
#
# SYSROOT      an aarch64 Alpine root: tools/alpine_sysroot.py SYSROOT musl-dev linux-headers libdrm-dev zlib-dev
#              libstdc++-dev gcc
# MESA_SOURCE  Mesa's unpacked source. 25.0.7 is what was built and run on the phone (2026-11-30: «Mali-G57
#              (Panfrost)», OpenGL ES 3.1, the same picture as Alpine's 26.1.6). From 25.1 on the Panfrost driver wants
#              Mesa's OpenCL compiler at build time (LLVM's SPIR-V translator and libclc on the build host).
# WORK         a folder for the build
# OUT          the bundle: glass_gpu, lib/libEGL.so.1, lib/libGLESv2.so.2, lib/libgbm.so.1, lib/libgallium-*.so,
#              lib/libdrm.so.2, lib/gbm/dri_gbm.so (regular files under their run-time names: the image takes no links)
#
# The build host needs clang, lld, llvm-ar, meson, ninja, pkg-config, bison, flex, glslang and Python's mako and yaml.
# musl's loader and libz are the image's own.
set -eu
[ $# -eq 4 ] || { echo "build_runtime.sh SYSROOT MESA_SOURCE WORK OUT" >&2; exit 2; }
sysroot=$(realpath "$1"); mesa=$(realpath "$2"); mkdir -p "$3" "$4"; work=$(realpath "$3"); out=$(realpath "$4")
here=$(dirname "$(realpath "$0")")
target=aarch64-alpine-linux-musl
cat > "$work/cross.ini" <<INI
[constants]
sysroot = '$sysroot'
common = ['--target=$target', '--sysroot=' + sysroot]
[binaries]
c = 'clang'
cpp = 'clang++'
ar = 'llvm-ar'
strip = 'llvm-strip'
nm = 'llvm-nm'
ranlib = 'llvm-ranlib'
pkg-config = 'pkg-config'
[built-in options]
c_args = common
cpp_args = common
c_link_args = common + ['-fuse-ld=lld', '-static-libgcc']
cpp_link_args = common + ['-fuse-ld=lld', '-static-libgcc', '-static-libstdc++']
[properties]
sys_root = sysroot
pkg_config_libdir = sysroot + '/usr/lib/pkgconfig:' + sysroot + '/usr/share/pkgconfig'
[host_machine]
system = 'linux'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'
INI
rm -rf "$work/build" "$work/stage"
meson setup "$work/build" "$mesa" --cross-file "$work/cross.ini" --prefix=/usr --libdir=lib -Dbuildtype=release -Db_ndebug=true \
    -Dgallium-drivers=panfrost -Dvulkan-drivers= -Dplatforms= -Dglx=disabled -Degl=enabled -Dgles1=disabled -Dgles2=enabled \
    -Dopengl=true -Dgbm=enabled -Dllvm=disabled -Dshared-llvm=disabled -Dshader-cache=disabled -Dxmlconfig=disabled \
    -Dzstd=disabled -Dexpat=disabled -Dlmsensors=disabled -Dlibunwind=disabled -Dvalgrind=disabled -Dgallium-va=disabled \
    -Dgallium-vdpau=disabled -Dgallium-xa=disabled -Dgallium-nine=false -Dgallium-opencl=disabled -Dvideo-codecs= -Dtools= \
    -Dbuild-tests=false -Dglvnd=disabled > "$work/setup.log" 2>&1
ninja -C "$work/build" > "$work/build.log" 2>&1
DESTDIR="$work/stage" meson install -C "$work/build" --strip > "$work/install.log" 2>&1
rm -rf "$out/lib" "$out/glass_gpu"; mkdir -p "$out/lib/gbm"
lib="$work/stage/usr/lib"
cp -L "$lib/libEGL.so.1" "$lib/libGLESv2.so.2" "$lib/libgbm.so.1" "$out/lib/"
cp -L "$lib"/libgallium-*.so "$out/lib/"
cp -L "$lib/gbm/dri_gbm.so" "$out/lib/gbm/"
cp -L "$sysroot/usr/lib/libdrm.so.2" "$out/lib/"
clang --target=$target --sysroot="$sysroot" -std=c11 -O2 -Wall -Wextra -Werror -fPIE -pie -fuse-ld=lld -static-libgcc \
    -o "$out/glass_gpu" "$here/glass_gpu.c"
llvm-strip "$out/glass_gpu"
chmod 644 "$out"/lib/*.so* "$out/lib/gbm/dri_gbm.so"; chmod 755 "$out/glass_gpu"
du -sh "$out" | cut -f1
