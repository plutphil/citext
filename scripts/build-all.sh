#!/bin/sh
set -eu

if [ -n "${PROJECT_DIR:-}" ]; then
    project_root=$(CDPATH= cd -- "$PROJECT_DIR" && pwd)
else
    project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
fi

build_root=${BUILD_ROOT:-"$project_root/build-all"}
build_jobs=${BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
freetype_version=2.12.1

cmake -S "$project_root" -B "$build_root/linux" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_BENCHMARKS=ON \
    -DBUILD_TESTING=ON
cmake --build "$build_root/linux" --parallel "$build_jobs"
ctest --test-dir "$build_root/linux" --output-on-failure

build_windows=${BUILD_WINDOWS:-1}
if [ "$build_windows" = "0" ]; then
    exit 0
fi
if [ "$build_windows" != "1" ]; then
    printf '%s\n' 'BUILD_WINDOWS must be 0 or 1' >&2
    exit 2
fi

dependency_root="$build_root/deps"
freetype_archive="$dependency_root/freetype-$freetype_version.tar.xz"
freetype_source="$dependency_root/freetype-$freetype_version"
freetype_prefix="$build_root/windows-freetype"
windows_test_emulator=""
if command -v wine >/dev/null 2>&1; then
    windows_test_emulator=$(command -v wine)
fi
mkdir -p "$dependency_root"

if [ ! -f "$freetype_archive" ]; then
    curl --fail --location --retry 3 \
        "https://download.savannah.gnu.org/releases/freetype/freetype-$freetype_version.tar.xz" \
        --output "$freetype_archive.tmp"
    mv "$freetype_archive.tmp" "$freetype_archive"
fi

if [ ! -f "$freetype_source/CMakeLists.txt" ]; then
    mkdir -p "$freetype_source"
    tar -xJf "$freetype_archive" --strip-components=1 -C "$freetype_source"
fi

cmake -S "$freetype_source" -B "$build_root/windows-freetype-build" -G Ninja \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc \
    -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$freetype_prefix" \
    -DBUILD_SHARED_LIBS=OFF \
    -DFT_DISABLE_ZLIB=ON \
    -DFT_DISABLE_BZIP2=ON \
    -DFT_DISABLE_PNG=ON \
    -DFT_DISABLE_HARFBUZZ=ON \
    -DFT_DISABLE_BROTLI=ON
cmake --build "$build_root/windows-freetype-build" --parallel "$build_jobs"
cmake --install "$build_root/windows-freetype-build"

cmake -S "$project_root" -B "$build_root/windows" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ \
    -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$freetype_prefix" \
    -DFREETYPE_INCLUDE_DIR_freetype2="$freetype_prefix/include/freetype2" \
    -DFREETYPE_INCLUDE_DIR_ft2build="$freetype_prefix/include/freetype2" \
    -DFREETYPE_LIBRARY_RELEASE="$freetype_prefix/lib/libfreetype.a" \
    -DBUILD_BENCHMARKS=OFF \
    -DBUILD_TESTING=ON \
    ${windows_test_emulator:+-DCMAKE_CROSSCOMPILING_EMULATOR="$windows_test_emulator"}
cmake --build "$build_root/windows" --parallel "$build_jobs"
if [ -n "$windows_test_emulator" ]; then
    ctest --test-dir "$build_root/windows" --output-on-failure
else
    printf '%s\n' 'Windows regression tests were built but not run (Wine is unavailable).'
fi