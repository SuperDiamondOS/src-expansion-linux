# Security policy

Please **do not open a public issue, discussion or pull request** for a security problem, here or in the projects below.

## Where to report

| The problem is | Report it to |
|---|---|
| in this expansion: `LINUX.BIN` with its X11 and Wayland servers and sound, the helpers for Linux programs, the build scripts | us, privately |
| in a Linux program or library, but **only on SDOS** | us, privately |
| in a Linux program or library on Linux too | the maintainers of that program |
| in SDOS itself, without Linux programs | [SDOS](https://github.com/SuperDiamondOS/SDOS/security) |

If you are not sure whether it is only on SDOS, report it to us.

## Reporting to us

Use GitHub's Private Vulnerability Reporting:

1. Open the [Security tab](https://github.com/SuperDiamondOS/src-expansion-linux/security) of this repository.
2. Choose **Report a vulnerability**, or go straight to the
   [form](https://github.com/SuperDiamondOS/src-expansion-linux/security/advisories/new).

Only the maintainers and you can see the report. You need a GitHub account.

It helps to include:

- what an attacker can do, and what they need for it (a file, a page in a browser, the network);
- the steps or a small program that shows it, and whether the same program does it on Linux;
- the program with its version and the distribution it comes from, the commits of this repository and of SDOS, and
  whether it was QEMU or a real computer;
- the error or a log, if there is one. Remove passwords and other private data first.

This is a hobby project, so there is no promised response time and no reward for reports. Please give us time to fix
the problem before you publish it.

## What is known already

This expansion translates system calls, it does not lock programs in. A Linux program can read and write the memory of
its translation layer and see the files of SDOS, also with `--no-host-volumes`. A report about that alone is not needed.
Of particular interest is what works **without** a hostile Linux program already running: through a file, a web page
or the network.

## Supported versions

Only the newest state of the `master` branch gets fixes.
