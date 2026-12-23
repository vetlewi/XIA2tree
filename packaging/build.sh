#!/bin/sh
# Build, test and package XIA2tree for the distribution this runs on. Meant to be run as root in
# a clean container, see packaging/README.md. The package is written to dist/.
set -eu

src=$(cd "$(dirname "$0")/.." && pwd)
build=${BUILD_DIR:-/tmp/xia2tree-build}

if command -v apt-get >/dev/null; then
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -q
    apt-get install -qy --no-install-recommends \
        ca-certificates cmake dpkg-dev file g++ git make libzstd-dev zlib1g-dev
else
    dnf install -qy cmake gcc-c++ git make rpm-build libzstd-devel zlib-devel
fi

# The checkout belongs to another user than the container's root; without this git refuses to
# read the version from it.
export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0="$src"

# Without zstd's CMake package NoROOTo searches for the library and takes the shared one. The CMake
# package of newer zstd versions (Debian 13, Ubuntu 26.04) gives it the static one.
cmake -S "$src" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DENABLE_TESTS=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_zstd=ON
cmake --build "$build" -j "$(nproc)"
"$build/test/XIA2tree_tests"

mkdir -p "$src/dist"
cd "$build"
cpack -B "$build/packages"
cp "$build"/packages/*.deb "$build"/packages/*.rpm "$src/dist/" 2>/dev/null || true
ls "$src"/dist/xia2tree*
