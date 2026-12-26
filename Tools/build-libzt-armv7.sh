#!/usr/bin/env bash
set -euo pipefail
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to your Android NDK}"
root=$(cd "$(dirname "$0")/.." && pwd)
dir="$root/Apps/Loader/build/zt-armv7"
src="$dir/src"
pin=a707ea6ae0910efdc1125d04758c411e2e9ea4f9
mkdir -p "$dir"
if [ ! -d "$src/.git" ]; then
  git init -q "$src"
  git -C "$src" remote add origin https://github.com/zerotier/libzt.git
fi
git -C "$src" fetch --depth 1 origin "$pin"
git -C "$src" checkout -q --detach "$pin"
git -C "$src" submodule update --init --depth 1
cmake -S "$src" -B "$dir/out" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DANDROID_ABI=armeabi-v7a -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=MinSizeRel -DZTS_NDK_ONLY=ON \
  -DBUILD_STATIC_LIB=OFF -DBUILD_HOST_SELFTEST=OFF
cmake --build "$dir/out" --target zt-shared --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-1}"
tools=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" -maxdepth 2 -name bin -type d | head -n1)
so=$(find "$dir/out" -name libzt.so -print -quit)
"$tools/llvm-readelf" -h "$so" > "$dir/header"
grep -q ELF32 "$dir/header"
grep -Eq 'Machine: +ARM$' "$dir/header"
"$tools/llvm-nm" -D --defined-only "$so" > "$dir/exports"
for fn in node_start node_is_online node_get_id net_join net_transport_is_ready addr_is_assigned addr_compute_6plane_str bsd_socket bind bsd_listen accept connect bsd_read bsd_write bsd_close bsd_poll set_no_delay core_lock_obtain core_lock_release core_query_path_count init_from_storage; do
  grep -q " zts_${fn}$" "$dir/exports" || { echo "Missing zts_$fn"; exit 1; }
done
dest="$root/Apps/Loader/build/generated/ztJniLibs/armeabi-v7a"
mkdir -p "$dest"
"$tools/llvm-strip" --strip-unneeded -o "$dest/libzt.so" "$so"
mkdir -p "$root/Apps/Loader/build/generated/ztAssets/legal"
cp "$src/LICENSE.txt" "$root/Apps/Loader/build/generated/ztAssets/legal/LICENSE-libzt.txt"
