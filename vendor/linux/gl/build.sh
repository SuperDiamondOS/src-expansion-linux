#!/bin/sh
# build.sh OUTPUT LIBX11 GL-HEADERS: libGL.so.1 for Linux programs (glx.c with the OpenGL of the
# lwjgl expansion), made with the host's own compiler for x86_64 Linux.
#   LIBX11       a libX11.so.6 to link with
#   GL-HEADERS   the folder that has GL/gl.h (the lwjgl build fetches them)
set -eu
out=$1; x11=$2; headers=$3; here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd); root=$here/../../../../..
gl=$root/src_expansions/lwjgl/vendor/lwjgl/build/java; work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
flags="-O2 -w -fPIC -fvisibility=hidden -fno-strict-aliasing -msse2 ${GL_FLAGS:-} -DXU=16 -DMAX_TEXTURE=4096 ${GL_COLD--DSDGL_COLD=1} -I$gl -I$root/src/files -I$root/src/files/SDOS/LIBS/KERNEL.LIB -idirafter $root/src/kernel/core/types -idirafter $headers"
for f in "$here/glx.c" "$gl/gl.c" "$gl/glsl.c" "$gl/glforms.c" "$gl/nop.c"; do ${HOST_CC:-gcc} $flags -c "$f" -o "$work/$(basename "$f" .c).o" & pids="${pids:-} $!"; done
for p in $pids; do wait "$p"; done
${HOST_CC:-gcc} -shared -Wl,-soname,libGL.so.1 -Wl,-z,defs -o "$out" "$work"/*.o "$x11" -lm -lpthread -ldl
