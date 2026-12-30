#!/bin/sh
# build.sh OUT: libGL.so.1 for Linux programs on SDOS, with any Linux gcc; no X11 development files needed.
set -e
here=$(dirname "$0"); out=${1:-libGL.so.1}; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
# a stand-in for libX11 to link against: the program brings the real one
for f in XGetVisualInfo XCreateImage XPutImage XGetGeometry XCreateGC XFreeGC XFree XFlush; do echo "void $f(void) {}"; done > "$tmp/x.c"
gcc -shared -fPIC -Wl,-soname,libX11.so.6 -o "$tmp/libX11.so" "$tmp/x.c"
gcc -std=gnu11 -O2 -Wall -Wextra -Wno-misleading-indentation -fPIC -fvisibility=hidden -fno-builtin-calloc -shared -Wl,-soname,libGL.so.1 -Wl,-z,defs -o "$out" "$here/gl.c" -L"$tmp" -lX11
strip --strip-unneeded "$out"
