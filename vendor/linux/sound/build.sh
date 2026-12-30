#!/bin/sh
# build.sh ROOT LIBASOUND: puts the ALSA plugin and alsa.conf into the folder of a Linux system (LINUX, or that of -r).
#   LIBASOUND    a libasound.so.2 to link with
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); mkdir -p "$1/usr/lib/sdos" "$1/usr/share/alsa"
${HOST_CC:-gcc} -O2 -Wall -Wno-unused-parameter -fPIC -shared -fvisibility=hidden -Wl,-z,defs -s -o "$1/usr/lib/sdos/libasound_module_pcm_sdos.so" "$here/pcm_sdos.c" "$2"
cp "$here/alsa.conf" "$1/usr/share/alsa/alsa.conf"