#!/bin/sh
# build.sh OUT.EXE: a plain Windows 95 program for the 486, no C run-time library
cd "$(dirname "$0")" && python3 mkupdates.py && rm -rf __pycache__ && i686-w64-mingw32-gcc $DEFS -Os -march=i486 -mtune=i486 -fno-builtin -fno-stack-protector \
 -fno-asynchronous-unwind-tables -Wall -nostdlib -Wl,-e,_entry@0 -Wl,--subsystem,windows:4.0 -Wl,--major-os-version,4 \
 -Wl,--no-insert-timestamp -Wl,--disable-dynamicbase -Wl,--disable-nxcompat -s update95.c -o "${1:-../../out/K95UPD.EXE}" -lkernel32 -luser32 -lgdi32 -ladvapi32 -lwsock32 -lversion -lgcc
