#!/bin/sh
# build.sh OUT: lsof for Linux programs on SDOS (put it into the tree as /usr/bin/lsof), with any Linux gcc.
# Position-independent: programs on SDOS share one address space, and a fixed address may be taken.
set -e
gcc -std=gnu11 -O2 -Wall -Wextra -static-pie -fPIE -s -o "${1:-lsof}" "$(dirname "$0")/lsof.c"
