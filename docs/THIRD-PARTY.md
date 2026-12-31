# Code and data from other projects

KernelEx-95 as a whole is under the GNU General Public License version 2 ([License.txt](../License.txt)). It contains these
parts of other projects. Each file's own header has the exact notice.

| Part | From | License |
|---|---|---|
| `apilibs/kexbases/Kernel32/locale*.c`, `locale_unicode.h`, `time.c`, `IsProcessorFeaturePresent.c`, `Advapi32/security.c`, `User32/lstr.c`, `kexbasen/winspool/uniwinspool.c` | [Wine](https://www.winehq.org/) | LGPL 2.1 or later |
| `apilibs/kexbases/comctl32/syslink.c` | Wine and ReactOS (Thomas Weidenmueller) | LGPL 2.1 or later |
| `apilibs/kexbases/k95/k95_dtengine.h` | Own code that follows the algorithm of Wine's DrawText | GPL 2; Wine: LGPL 2.1 or later |
| `apilibs/kexbases/Kernel32/MoveFileExA.c` | OpenOffice.org | LGPL 2.1 |
| `auxiliary/userenv`, `auxiliary/wtsapi32`, `auxiliary/uxtheme` | Wine | LGPL 2.1 or later |
| `aux95/cabinet/quantum.c` | [libmspack](https://www.cabextract.org.uk/libmspack/) (Stuart Caie) | LGPL 2.1, used here under GPL 2 as its section 3 allows |
| `aux95/usp10/thaidict.h` | Word list of [libthai](https://linux.thai.net/projects/libthai) | LGPL 2.1 or later, [notice](../aux95/usp10/THAIDICT_LICENCE.txt) |
| `apilibs/kexbases/Kernel32/locale_ctype3.h` and the code page tables | Unicode Character Database, ICU | Unicode license, [notice](../tools/unicode_LICENCE.txt) |
| `vxd/watcom/vmm.h` | Jaroslav Hensl (JHRobotics) | MIT, [notice](../vxd/watcom/vmm_LICENSE.txt) |
| `tools/fixlink.c` | Jaroslav Hensl (JHRobotics) | MIT-0, [notice](../tools/fixlink_LICENCE.txt) |
| `kexcrt/` | klibc | See [kexcrt/LICENSE](../kexcrt/LICENSE) |

The setup program is made with [NSIS](https://nsis.sourceforge.io/). Finished files contain small run-time parts of
[llvm-mingw](https://github.com/mstorsjo/llvm-mingw)/mingw-w64, GCC's libgcc and Open Watcom, under those projects' licenses.

There is no Microsoft code here. `UNICOWS.DLL` and the Windows 95 updates are downloaded from copies of Microsoft's own files on
the user's computer, and are not part of this repository or its releases.
