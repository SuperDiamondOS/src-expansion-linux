#!/bin/sh
# build.sh OUT: libmallinfo.so for Linux programs on SDOS (LD_PRELOAD), with any Linux gcc.
# Links against nothing: the program brings glibc.
set -e
gcc -std=gnu11 -O2 -Wall -Wextra -fPIC -fvisibility=hidden -shared -nostdlib -Wl,-soname,libmallinfo.so -s -o "${1:-libmallinfo.so}" "$(dirname "$0")/mallinfo.c"
