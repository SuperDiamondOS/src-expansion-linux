# Linux programs on SDOS

An expansion for [SDOS](https://github.com/SuperDiamondOS/SDOS). `LINUX.BIN` runs unchanged x86_64 Linux programs: no source, no new build. Programs with
text, X11 programs and Wayland programs work; windows appear on the SDOS desktop.

It cannot be built alone: it uses the C library, the headers and the build scripts of SDOS.

## Build

Clone this repository into `src_expansions/linux` of an SDOS checkout. The folder must have this name.

```sh
git clone https://github.com/SuperDiamondOS/SDOS.git
cd SDOS
git clone https://github.com/SuperDiamondOS/src-expansion-linux.git src_expansions/linux
```

Build SDOS as its `BUILD.MD` describes, with the expansion selected:

```sh
EXPANSIONS='linux' ARCH=x86_64 ./build.sh
ARCH=x86_64 ./package.sh --mbr-img
```

`./build.sh` in this folder builds only this expansion, into `dist/x86_64/expansions/linux/filesystem` of SDOS;
both ways share one cache. No Linux programs come with it: see "The folder LINUX" below.

## Use

```text
LINUX busybox ls -l /
LINUX bash /root/script.sh
LINUX xmessage -buttons Yes,No Hello
LINUX weston-simple-shm
LINUX -t PROGRAM      shows system calls that are missing     -T: all of them     -f: those that failed
LINUX -w PROGRAM      shows what threads wait for when that takes more than 4 s, every 15 s
LINUX -r FOLDER PROGRAM      uses another folder in place of LINUX
LINUX -m /FOLDER PROGRAM     keeps the files of that folder in memory until the program ends
LINUX -e NAME=VALUE PROGRAM  gives the program a variable (up to eight)
LINUX -q PROGRAM             ends all programs when the last window is closed
LINUX --no-host-volumes PROGRAM  leaves out /mnt/host
```

`-m` is for caches (up to four folders, 256 MB together). Browsers create, rename and delete cache files all the
time, and a USB stick can take a second for each step. The folder starts empty; files on the drive in the
same folder are hidden, not changed. A program cannot make it its current folder.

`-q` is for programs such as Steam that go on in a tray when their window is closed; SDOS has no tray for them.
5 s after the user closed the last window the first program gets SIGTERM, and what still runs 30 s later is ended.
A window that does not react to its cross: click it again (10 s then).

Everything that programs write is collected in memory for up to half a minute while LINUX runs, because a USB stick
can take a second for each small write. A power cut in that time loses these changes.

## The drives of SDOS: /mnt/host

`/mnt/host` is the root folder of SDOS, so `/mnt/host/mnt/NAME` is the drive that SDOS has at `/mnt/NAME`.
Each volume is one of its own to the program: `/proc/mounts` and `/etc/mtab` list them, and `df` shows the space of
each. `/` has the size and free space of the volume that the folder LINUX (or `-r`) is on. To install
Steam games on another drive, add a library folder below `/mnt/host/mnt/NAME`. Moving a file to another volume
copies it, as on Linux. With `--no-host-volumes` the folder is not there; that is no protection, because a path
that is missing in the folder LINUX is still looked up on SDOS.

## The folder LINUX

It looks like the root of a Linux system to the program: `/LINUX` on the system disk, or
`LINUX` on another mounted drive. Nothing in it comes with SDOS except `etc/`. Copy a
program and its libraries there from any x86_64 Linux distribution, in the same places:

```text
/LINUX/lib64/ld-linux-x86-64.so.2          dynamic linker (musl programs: lib/ld-musl-x86_64.so.1)
/LINUX/lib/x86_64-linux-gnu/libc.so.6 ...  libraries: see `ldd PROGRAM` on Linux
/LINUX/usr/bin/PROGRAM
```

The matching files of a whole small distribution work too. A path that does not exist
there is looked up on SDOS itself, so programs can open `/home` and other drives.

Titles of X11 windows need `usr/share/X11/locale` (`C`, `en_US.UTF-8`, `locale.dir`, `locale.alias`, `compose.dir`)
from the distribution: without it many programs send no title at all.

These files for that folder can be built here, with any Linux gcc:

- `vendor/linux/libgl/build.sh` makes `libGL.so.1`: OpenGL 1.x drawn by the CPU, enough for 2D interfaces.
- `vendor/linux/lsof/build.sh` makes `lsof` (put it into `usr/bin`). Steam asks it which program
  opened a connection.
- `vendor/linux/mallinfo/build.sh` makes `libmallinfo.so`, for `LD_PRELOAD` with Steam's browser: its
  memory statistics stop it above 2 GB because glibc's `mallinfo()` overflows.
- `vendor/linux/sound/build.sh FOLDER libasound.so.2` puts in what the ALSA library needs to play on SDOS.

## How it works

It is a translation layer, not a virtual machine, so programs run at full speed.

- The kernel sends a `SYSCALL` instruction outside its own libraries to the handler that
  the program set (`KernelApi.thread_set_syscall_handler`).
- `linux.c` includes `vendor/musl/build/sdos/posix.c`, which already carries out Linux
  system calls for the programs ported to SDOS, and adds what those never use: the ELF
  loader, thread pointers, unix sockets with descriptor passing, memfd, timerfd, `/proc`.
- Mappings are addresses without memory until they are touched (`KernelApi.mem_reserve`). Those
  below 64 MB share one area of 256 GB, and any part of them can be given back.
- Sockets, pipes and shared memory belong to the first program, which outlives the ones it
  started (`KernelApi.mem_give`): the other end of a connection stays usable when one ends.
- `/proc` lists the programs that were started together, with `stat`, `status` and `cmdline`.
- `x11.h` is an X11 server (core protocol) and `wayland.h` a Wayland compositor. They live
  inside the program's own memory; both draw into one SDOS window (`window.h`).
- `sound.h` is `/dev/dsp`, the sound device of the Open Sound System. The sounds of all programs that were
  started together are mixed to 48000 Hz stereo, about 80 ms ahead. ALSA programs reach it through a small
  plugin (`sound/pcm_sdos.c`); there is no PulseAudio server, so programs have to fall back to ALSA. While no
  audio driver works (`DRIVER DISABLE HDA`), programs run on without being heard.

## Limits

- x86_64 only. 32-bit x86 and ARM programs do not run, on any version of SDOS.
- Programs that cannot be moved (not PIE) must fit between 4 MiB and 8 MiB, one at a time.
- No AVX (the kernel does not save its registers), no OpenGL on the graphics card (see `libGL.so.1` above), no Vulkan driver, no recording of sound, no pseudo
  terminals, no X11 extensions but X-Resource and RANDR (so no RENDER: Xft text needs it), no clipboard between
  programs. Each program has its own X11 and Wayland server.
- Programs may need data files too (Weston's crash without
  `/usr/share/weston`), and fonts in `/usr/share/fonts` for text drawn by themselves.
- A signal for one thread runs when that thread makes its next system call or waits, not in the middle of a
  computation; the others run on the first thread. `fork()` copies memory, but not mappings of 64 MB and more: what
  the child writes there stays. `vfork()` and `posix_spawn()` copy nothing. The parent stands still
  until the child ends or starts another program.
- All memory can be read, written and run; there is no protection between a program and its
  translation layer, and SDOS' own files are visible to it.
- Two mappings of one file do not see each other's writes.

## Steam

Steam's 64-bit client starts, updates itself, shows the login page and signs in (tested on a
Lenovo G510 with 4 GB of memory). It is slow: SDOS runs it on one processor core and the
pages are drawn by the CPU. Start it with `-m /steam/config/htmlcache`: the cache of its browser is not
needed after the end, and with `-e LD_PRELOAD=libXrandr.so.2`, which its own start script would do.

Games start without Valve's containers. A Unity 6 game (Super Auto Pets) opens and draws its start screen.
What it needed in the folder: `steam/unity.c` in place of Unity's 4 KB start program, which can only run
where SDOS' kernel lies, a C library of version 2.34 or later in `/usr/lib/sdos/glibc`, and `libGL.so.1`
of `vendor/linux/gl/build.sh` (OpenGL 3.3 on the processor; it needs the expansion
[lwjgl](https://github.com/SuperDiamondOS/src-expansion-lwjgl) in `src_expansions/lwjgl`).

## Tests

`vendor/linux/tests/linux_test.c` checks threads, processes, signals, epoll, shared memory, descriptor
passing and files. Build it on Linux (`gcc linux_test.c -lm -lpthread`), run it there
and with `LINUX`. `fonts.h` is made by `vendor/linux/build/pcf2h.py` from X.Org's public-domain
misc-fixed fonts.

## Security

Please report security problems privately: [security policy](.github/SECURITY.md). Linux programs are not held back
from SDOS by this expansion, so run only programs you trust.

## Licence

GNU GPL version 3, see `LICENSE`. The fonts in `vendor/linux/src/fonts.h` are in the public domain
(`vendor/linux/licenses`). Linux programs and libraries that you copy into the folder LINUX have their own licences.
