# Code and data from other projects

KernelEx 95 as a whole is under the GNU General Public License version 2 ([License.txt](../License.txt)). It contains these
parts of other projects. Each file's own header has the exact notice.

| Part | From | License |
|---|---|---|
| `apilibs/kexbases/Kernel32/locale*.c`, `locale_unicode.h`, `time.c`, `IsProcessorFeaturePresent.c`, `Advapi32/security.c`, `User32/lstr.c`, `User32/thuni_conv.c`, `Gdi32/TextOut.c`, `shell32/CommandLineToArgvW.c`, `kexbasen/winspool/uniwinspool.c`, `kexbasen/ole32/CoWaitForMultipleHandles.c` | [Wine](https://www.winehq.org/) | LGPL 2.1 or later |
| `apilibs/kexbases/comctl32/syslink.c` | Wine and ReactOS (Thomas Weidenmueller) | LGPL 2.1 or later |
| `apilibs/kexbases/k95/k95_dtengine.h` | Own code that follows the algorithm of Wine's DrawText | GPL 2; Wine: LGPL 2.1 or later |
| `apilibs/kexbases/Kernel32/MoveFileExA.c` | OpenOffice.org | LGPL 2.1 |
| `auxiliary/userenv`, `auxiliary/wtsapi32`, `auxiliary/uxtheme`, `auxiliary/msimg32` | Wine | LGPL 2.1 or later |
| `aux95/cabinet/quantum.c` | [libmspack](https://www.cabextract.org.uk/libmspack/) (Stuart Caie) | LGPL 2.1, used here under GPL 2 as its section 3 allows |
| `aux95/usp10/thaidict.h` | Word list of [libthai](https://linux.thai.net/projects/libthai) | LGPL 2.1 or later, [notice](../aux95/usp10/THAIDICT_LICENCE.txt) |
| `apilibs/kexbases/Kernel32/locale_ctype3.h` and the code page tables | Unicode Character Database, ICU | Unicode license, [notice](../tools/unicode_LICENCE.txt) |
| `apilibs/kexbasen/kernel32/jemalloc/` | [jemalloc](https://jemalloc.net/) (Jason Evans), as in Firefox 3.6 | BSD, notice below |
| Parts of `User32/GetAncestor.c` (Avery Lee), `User32/hwnd9x.h` (Matt Pietrek), `Advapi32/RtlGenRandom.c` (George Marsaglia) | See the files | Came with KernelEx 4.5.2, under GPL 2 |
| `vxd/watcom/vmm.h`, `vxd/watcom/winhack.h` | Jaroslav Hensl (JHRobotics) | MIT, [notice](../vxd/watcom/vmm_LICENSE.txt) |
| `tools/fixlink.c` | Jaroslav Hensl (JHRobotics) | MIT-0, [notice](../tools/fixlink_LICENCE.txt) |
| `kexcrt/` | klibc | See [kexcrt/LICENSE](../kexcrt/LICENSE) |

The setup program is made with [NSIS](https://nsis.sourceforge.io/). Finished files contain small run-time parts of
[llvm-mingw](https://github.com/mstorsjo/llvm-mingw)/mingw-w64, GCC's libgcc and Open Watcom, under those projects' licenses.

There is no Microsoft code here. `UNICOWS.DLL` and the Windows 95 updates are downloaded from copies of Microsoft's own files on
the user's computer, and are not part of this repository or its releases.

## jemalloc notice

```text
Copyright (C) 2006-2008 Jason Evans <jasone@FreeBSD.org>.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice(s), this list of conditions and the following disclaimer as
   the first lines of this file unmodified other than the possible
   addition of one or more copyright notices.
2. Redistributions in binary form must reproduce the above copyright
   notice(s), this list of conditions and the following disclaimer in
   the documentation and/or other materials provided with the
   distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER(S) ``AS IS'' AND ANY
EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT HOLDER(S) BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
```
