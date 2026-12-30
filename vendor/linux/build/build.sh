#!/bin/sh
# build.sh SYSROOT.tar OUTPUT: LINUX.BIN. Runs in the repository root.
set -e
root=$PWD; sysroot=$1; output=$2; tools=$root/vendor/musl/build/sdos; here=$(CDPATH= cd -- "$(dirname -- "$0")/../src" && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT INT TERM
mkdir "$work/sys"; tar -xf "$sysroot" -C "$work/sys"
flags="-O2 -std=gnu17 -fPIE -mno-red-zone -mno-avx -fno-stack-protector -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -ftls-model=local-exec -fno-math-errno -U_FORTIFY_SOURCE"
gcc $flags -nostdinc -isystem "$work/sys/include" -isystem "$(gcc -print-file-name=include)" -I"$here" -I"$tools" -I"$root/src/files" -I"$root/src/files/SDOS/LIBS/KERNEL.LIB" \
  -I"$root/src/files/SDOS/LIBS/NET/TCP.LIB" -I"$root/vendor/musl/arch/x86_64" -I"$root/src/kernel/core/types" -DSDOS_X86_64 -Wall -Wextra -Wno-misleading-indentation -Wno-cast-function-type -Wno-unused-function -c "$here/linux.c" -o "$work/linux.o"
gcc $flags -nostdlib -nostartfiles -static -no-pie -Wl,-T,"$tools/posix64.ld" -Wl,--emit-relocs,--gc-sections,--build-id=none,-z,norelro,--no-warn-rwx-segments \
  "$work/sys/lib/entry.o" "$work/linux.o" -L"$work/sys/lib" -Wl,--start-group -lc -lgcc -Wl,--end-group -o "$work/linux.elf"
python3 "$tools/postlink.py" "$work/linux.elf" "$output"
