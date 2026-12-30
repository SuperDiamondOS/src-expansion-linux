#!/bin/sh
# unity.sh OUT: builds unity.c, with any Linux gcc
set -e
# Unity needs glibc 2.34 or newer, Steam's folder has 2.31: games get a newer one and its loader from here.
# All its parts are named by the program itself, so that none is taken from the older one.
new=/usr/lib/sdos/glibc
here=$(dirname "$0"); out=${1:-unity-player}; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
echo 'int PlayerMain(int n, char** v) __asm__("_Z10PlayerMainiPPc"); int PlayerMain(int n, char** v) { (void)n; (void)v; return 0; }' > "$tmp/u.c"
gcc -shared -fPIC -Wl,-soname,UnityPlayer.so -o "$tmp/UnityPlayer.so" "$tmp/u.c"
gcc -O2 -Wall -Wextra -fPIE -pie -fno-stack-protector -nostartfiles -Wl,--disable-new-dtags,-rpath,'$ORIGIN':$new,--dynamic-linker=$new/ld-linux-x86-64.so.2 \
    -o "$out" "$here/unity.c" "$tmp/UnityPlayer.so" -Wl,--no-as-needed -lm $(for l in pthread dl rt anl resolv util; do ls /lib/x86_64-linux-gnu/lib$l.so.[0-2]; done)
strip "$out"