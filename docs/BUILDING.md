# Building

KernelEx 95 is built on Linux (tested on Debian 13, 64-bit). Nothing from Microsoft is needed.

## Tools

| Tool | Tested with | Used for |
|---|---|---|
| [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases), the **msvcrt** package | 20250114 (clang 19.1.7) | All DLLs and programs |
| `i686-w64-mingw32-gcc` (Debian: `gcc-mingw-w64-i686`) | GCC 14 | Its libgcc, which has no SSE code; the update program; test programs |
| [Open Watcom V2](https://github.com/open-watcom/open-watcom-v2/releases) | 2.0 beta | The two VxDs (kernel drivers) |
| Python 3, GNU make | 3.13 | Generators and checks |
| `gcc` for Linux; also `g++`, `unzip`, `bzip2` | GCC 14 | A small linker helper; the others only to build `makensis` |
| NSIS 2.51 | 2.51 | The setup program (optional) |
| `genisoimage` | | The CD image (optional) |

## Build

```bash
make -j4 -f Makefile.clang LLVM_MINGW=/path/to/llvm-mingw WATCOM=/path/to/openwatcom
```

Everything lands in `out/`. The build ends with checks and fails when one does:

- `sse-check`, `cpu-check`: no instruction a 486 lacks (except behind a CPUID check)
- `pe-check`: headers and time stamps of the DLLs
- `seh-check`: files with `__try` include the header clang needs
- `vxd-check`: the drivers' jumps into Windows were not inlined
- `sdb-check`: the compatibility database is byte-identical to KernelEx 4.5.2's

After changing inline assembler, also run `make -f Makefile.clang asm-import-check` with the same settings. It is not part of the
normal build.

## Setup and CD image

NSIS 2 is needed, because newer stubs do not run on Windows 95. The script makes a Linux `makensis` from two files of the
NSIS project (names and checksums are at its top):

```bash
tools/build-makensis251.sh nsis-2.51-src.tar.bz2 nsis-2.51.zip /path/to/output
make -f Makefile.clang installer LLVM_MINGW=/path/to/llvm-mingw WATCOM=/path/to/openwatcom \
     MAKENSIS=/path/to/output/nsis-2.51/makensis
tools/mkiso.sh
```

The results are `out/KernelEx-4.5.2-setup.exe` and `out/KernelEx-95.iso`. `mkiso.sh` also builds `K95UPD.EXE`; to build that
alone, run `util/update95/build.sh`.

## Generated files

These are in the repository, so a normal build does not run their generators:

| File | Made by | When to run it |
|---|---|---|
| `apilibs/kexbases/k95/k95_apilist.c` | `tools/k95gen.py` | You added a function for Windows 95 |
| `aux95/*/*.def`, `aux95/*/*_stubs.c` | `tools/k95dll.py` | You added a function to one of the `aux95` DLLs |
| `util/update95/updates.h` | `util/update95/mkupdates.py` (runs in `build.sh`) | A file or address of the update program changed |
| `k95cptab.h`, `k95cpcomp.h`, `locale_ctype3.h` (public Unicode and ICU data) | `tools/k95cpgen.py`, `k95cpcompgen.py`, `k95ct3gen.py` | Hardly ever |
| `k95loctab.h`, the USP10 character table (measured on Windows 98 SE) | `tools/k95locgen.py`, `k95usptab.py` | Hardly ever |
| `aux95/usp10/thaidict.h` (libthai) | `tools/k95thaidict.py` | Hardly ever |
| `apilibs/kexbases/k95/cursors/` | `tools/mkcursors.py` | Hardly ever |

The comment at the top of each script lists its arguments. `k95gen.py` compares the exports of Windows 98 SE's and Windows 95's
DLLs. You need both sets from your own Windows installations; they are not and must not be in this repository:

```bash
LLVM=/path/to/llvm-mingw python3 tools/k95gen.py apilibs/kexbases/k95/k95_apilist.c DLLS98 DLLS95 \
    $(ls apilibs/kexbases/*/*_apilist.c apilibs/kexbasen/*/*_apilist.c | grep -v /k95/)
```

Set `LLVM` correctly: with a wrong path the script does not stop, but leaves out functions. Look at `git diff` afterwards; only
your function should be new.

`COMPILE.TXT` and the `.dsp`/`.dsw` files belong to the original Visual C++ 6 build and are kept for reference.
