#!/bin/sh
# Install the package in dist/ and check that XIA2tree starts. Meant to be run as root in a clean
# container of the distribution the package was built for, so that missing dependencies show up.
# Expects exactly one package in dist/.
set -eu

src=$(cd "$(dirname "$0")/.." && pwd)
set -- "$src"/dist/xia2tree*
if [ $# -ne 1 ] || [ ! -f "$1" ]; then
    echo "Expected one package in $src/dist, found: $*" >&2
    exit 1
fi

if command -v apt-get >/dev/null; then
    apt-get update -q
    apt-get install -qy --no-install-recommends "$1"
    dpkg -s xia2tree
    dpkg -L xia2tree
else
    dnf install -qy "$1"
    rpm -qi xia2tree
    rpm -qR xia2tree
    rpm -ql xia2tree
fi

# Resolve every symbol at start-up, so that an incompatible library is noticed. A real sort is not
# possible on the CI runners: the histograms alone take about 26 GB (as of version 1.9.0).
LD_BIND_NOW=1 XIA2tree --version
test -s /usr/share/xia2tree/zrange_p.dat
# Without zstd at build time XIA2tree silently falls back to zlib, with much larger output files.
ldd /usr/bin/XIA2tree | grep libzstd
echo "Package OK"
