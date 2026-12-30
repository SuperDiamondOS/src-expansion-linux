#!/usr/bin/env sh
# Builds only this expansion, against the SDOS sources this folder lies in:
#   ./build.sh            -> dist/x86_64/expansions/linux/filesystem
# Results are cached in build/ and shared with the full build (EXPANSIONS='linux' ./build.sh
# in the project folder). TOOLCHAIN and BUILD_CACHE work as they do there.
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export ARCH="${ARCH:-x86_64}" EXPANSIONS=linux
exec sh "$HERE/../../build.sh" --expansion-only "$@"
