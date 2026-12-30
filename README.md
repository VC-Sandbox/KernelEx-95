# KernelEx-95

KernelEx 4.5.2 for Windows 95 OSR 2, 98 and ME.

This is KernelEx 4.5.2 by Xeno86, rebuilt from its original source, with Windows 95 support and Windows 98
compatibility for Windows 95 added. On Windows 98 and ME it is a replica of the 4.5.2 release: the same features,
the same compatibility database and settings, and a setup that installs exactly what the 4.5.2 setup installs.
On Windows 95, where KernelEx 4.5.2 never ran, it gives programs what they would find on Windows 98 SE.

It is not KernelEx-NG (the newer project with Windows 2000/XP-level APIs). It stays at 4.5.2's feature level and
adds only what Windows 95 needs to get there.

## What it does on Windows 95

KernelEx works by patching KERNEL32 in memory at boot (VKRNLEX.VXD) and by loading its own API libraries for
the programs it runs. All of that was written against Windows 98's internals. This port:

- **makes KernelEx itself run on 95.** Windows 95's KERNEL32 is different code with different internal data
  layouts (process and module structures, object types, critical sections, file mappings). Every difference was
  measured on Windows 95 itself and handled with 95-only paths selected at run time. On 98/ME the code takes
  its original path.
- **adds the functions Windows 98 added** to KERNEL32, USER32, GDI32, ADVAPI32, SHELL32, COMCTL32, IMM32 and
  SHLWAPI (all 137 that SHLWAPI 5.0 added), on 95 only. They are checked against what Windows 98 SE returns for
  the same calls. A few things cannot be done on 95 and stay failing stubs (WIN95.md says why).
  Where Internet Explorer or Microsoft's updates for Windows 95 installed a newer DLL that has a function itself,
  programs get that one.
- **fixes the wide-character functions of Windows 95's own SHLWAPI 4.70**, 35 of which crash or answer wrongly on
  95 (it relies on USER32 functions Windows 95 does not implement), for the programs KernelEx runs.
- **adds the DLLs Windows 95 lacks**, as KernelEx's own code: SHFOLDER, SENSAPI, POWRPROF, HID, OLEACC,
  CFGMGR32, SETUPAPI, IPHLPAPI, CABINET, USP10 (Uniscribe), STI, STREAMCI, CTL3D32, KSUSER, TWAIN_32 (the 32-bit
  TWAIN source manager) and MSCMS (Image Color Management 2.0 with its own colour matching module; ICMUI's
  SetupColorMatching is added too). They are installed in the KernelEx folder and used only while
  Windows has no DLL of that name, so a real one installed later (for example by Internet Explorer 5) wins.
  Nothing is copied into SYSTEM.
- **converts Windows 98 SE's 20 single-byte code pages with 98's tables** (the euro sign in 1252, 775/855/857, which
  95 never has, best fit as on 98) for the programs it runs - its own tables from public Unicode/ICU data.
- **enables SSE for the programs it runs** (SSE95.VXD). Windows 95 predates SSE and never saves the SSE registers. This
  driver turns SSE on while a program with KernelEx runs and saves the registers on every thread switch and across an
  APM suspend, as Windows 98 SE does. Other programs find SSE switched off, as on plain Windows 95; a setup check box (off
  by default) gives it to them too. On a CPU with SSE some programs need it: they look only at the CPU, not at
  Windows, and stop with an invalid instruction on a Windows 95 without it (in the list below VLC 1.1.1 and 2.0.5,
  the MPlayer builds, SMPlayer, AviDemux, QtWeb and Pale Moon; also DirectX 9's DirectSound).
- **optionally draws Windows 98's gradient title bars** for the programs it runs (off by default: opt in with the DWORD
  `Enable` = 1 under `HKLM\Software\KernelEx\GradientCaptions95`). Programs made for Windows 95 keep its solid bars.
- **shows a checklist of the Microsoft updates for Windows 95** (setup page and UPDATES95.TXT): each marked [X]
  installed, with the version found, or [  ] missing - Internet
  Explorer 5.5 SP2, DCOM95, Windows Installer 2.0, DirectX 8.0a, MDAC, the run-times, fonts and others that give
  Windows 95 what 98 SE has from Microsoft. KernelEx includes none of them.

Windows 95 is not changed on disk: KernelEx patches it in memory at boot, as on 98. No Microsoft code is
included or copied.

The details (every internal difference, the test programs, results on 98 SE and 95) are in [WIN95.md](WIN95.md).

## Results

The same test programs run on stock Windows 98 SE and on Windows 95 with this build, and their output is compared
line by line. They cover KernelEx 4.5.2's own additions, the Windows 98 API functions, SHLWAPI 5.0, the added
DLLs and SSE context switching. The results match except where each machine's own state differs (devices,
file associations, window handles). Windows 98 SE with this build gives the same results as with the stock
4.5.2 release.

A list of 123 program runs (installers and programs from the KernelEx program list) was run on plain Windows 95
OSR 2 (with the SSE option on) and on Windows 98 SE: 82 behave the same. The others need something plain Windows 95 does not
have and KernelEx does not ship - Microsoft's Windows Installer, Internet Explorer 4 or later, CRYPT32, COMCTL32 5.x,
DirectX 9, fonts - or refuse Windows 95 on purpose; WIN95.md names the cause of each.

## Requirements

- Windows 95 OSR 2 or later (95 B/C, KERNEL32 4.00.1111+), Windows 98, 98 SE or ME. Windows 95 retail and
  OSR 1 are not supported.
- Microsoft Layer for Unicode (unicows.dll) in SYSTEM, as for KernelEx 4.5.2. If it is missing, put `unicows.exe` or `unicows.dll`
  next to the setup program, or let setup download it from the Internet Archive.
- On Windows 95, Microsoft's free updates for what Windows 98 SE can do. `K95UPD.EXE` downloads and installs them (see
  WIN95.md).
- Any x86 CPU Windows 9x runs on, 486 included: built for the 486 and checked for any instruction a 486 lacks;
  tested on Windows 95 and 98 with an emulated 486 and Pentium.

## Building

On Linux with llvm-mingw (i686, msvcrt), Debian's `i686-w64-mingw32-gcc` (for its no-SSE libgcc), Open Watcom
(VxDs) and Python 3:

```bash
make -f Makefile.clang LLVM_MINGW=/path/to/llvm-mingw WATCOM=/path/to/openwatcom
```

Everything the setup installs is built from this source: KernelEx.dll, kexbases.dll, kexbasen.dll, sheet.dll
(the KernelEx tab in file Properties), kexCOM.dll, verify.exe, the auxiliary DLLs (MSIMG32, PDH, PSAPI, UXTHEME,
WTSAPI32, USERENV), VKRNLEX.VXD, the Windows 95 parts and the compatibility database KernelEx.sdb. Each binary keeps
the 4.5.2 release's exports and ordinals, imports, image base, entry point, sections and resources.
`util/sdbcreate/sdbcreate.exe` needs Microsoft's APPHELP.DLL (Windows Vista and later), so `tools/sdbgen.py` writes
KernelEx.sdb and its .reg files from the same `kexsdb.ini` and transforms instead; `sdb-check` confirms they are
byte-identical to the 4.5.2 files.

The setup (`KernelEx.nsi`) needs NSIS 2.51. `tools/build-makensis251.sh` builds makensis for Linux from the
NSIS 2.51 source and the official zip. Its output is byte-identical to the official makensis.exe.

```bash
make -f Makefile.clang installer MAKENSIS=/path/to/nsis-2.51/makensis
```

`tools/mkiso.sh` puts that setup, a readme and the license on a CD image (`out/KernelEx-95.iso`), for machines
that cannot reach the file in another way. It needs `genisoimage`.

`COMPILE.TXT` is the original build note (Visual C++ 6.0 and the Windows 98 DDK); this tree builds with
`Makefile.clang` instead.

## Origin and license

The base is the unmodified KernelEx 4.5.2 source, from the project's SourceForge release
`KernelEx-4.5.2-source-2.tar.bz2` (sha256 `ab7d16f7d025cf298edcb0b284898ba8034a478d244088a015231e18b68a23b7`),
without `util/msvc6chk.zip`. It is the first commit of this repository; the history after it is the port.

KernelEx is Copyright (C) Xeno86 and contributors, licensed under the GNU General Public License version 2
([License.txt](License.txt)). The Windows 95 additions are under the same license.
