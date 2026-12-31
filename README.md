# KernelEx 95

**Run programs made for Windows 98 (and some newer ones) on Windows 95.**

The original KernelEx is a compatibility layer made by Xeno86 for Windows 98 and ME. It never ran on Windows 95.
KernelEx 95 brings it there: it adds the functions Windows 98 has and Windows 95 lacks, so that programs which refuse to
start on Windows 95 can run. It also works on Windows 98 and ME, in place of the original
KernelEx 4.5.2. The [changelog](CHANGELOG.txt) lists what it adds.

> **Status: pre-release.** It works well enough to use, but it has been tested in virtual machines only. Make a backup,
> or a snapshot of your virtual machine, before you install it. Reports from real computers are very welcome.

[**Download**](../../releases) · [Installing](docs/INSTALL.md) · [What works](docs/COMPATIBILITY.md) ·
[Report a problem](../../issues/new/choose) · [Contributing](CONTRIBUTING.md)

## What you need

- **Windows 95 OSR 2 or later** (95 B or C). Windows 95 without a letter and 95 A are not supported. To check, right-click
  My Computer and choose Properties: it must say `4.00.950 B` or `4.00.950 C`.
- Or Windows 98, 98 SE or ME.
- An Intel 486 or newer, or a compatible CPU. No MMX or SSE is needed.
- `UNICOWS.DLL` from Microsoft. The programs below fetch it for you.

## Installing on Windows 95

1. On your normal PC, download `KernelEx-95.iso` from the [releases](../../releases). In a virtual machine, choose it as the CD.
   For a real computer, burn it to a CD, or open it on your PC and copy `K95UPD.EXE` and `K95SETUP.EXE` over.
2. Run **`K95UPD.EXE`**. It shows which of Microsoft's free updates for Windows 95 are missing, downloads them from the
   Internet Archive and installs them, restarting Windows as needed. Many programs need these updates.
3. Run **`K95SETUP.EXE`** and restart. That is KernelEx 95 itself.

On Windows 98 or ME you only need step 3. Computers without internet, updating and uninstalling are covered in
[docs/INSTALL.md](docs/INSTALL.md).

**Virtual machine on an AMD Ryzen?** Windows 95 and 98 can crash at random there, with or without KernelEx 95, because of a
processor problem. See [ZENFIX9X](https://github.com/VC-Sandbox/zenfix9x).

## Using it

After the restart most programs simply use KernelEx 95. If one says that it needs another Windows version:

1. Right-click the program's `.exe` file and choose **Properties**, then the **KernelEx 95** tab.
2. Select **Use specific compatibility mode** and choose one from the list, for example **Windows 98 SE**. Newer programs often
   want Windows 2000 or Windows XP.
3. Click OK and start the program again.

If a program works worse with KernelEx 95, select **Disable KernelEx 95 extensions** on the same tab.

## What works

Of 123 test runs (programs, some in more than one mode) on Windows 95 with the updates, 109 gave the same basic result as
on Windows 98 SE with KernelEx 4.5.2. "The same" can also mean that a program fails on both. Some examples that start:

- Office XP and 2003 (with [some limits](docs/COMPATIBILITY.md#microsoft-office))
- Opera 12.02 (in Windows 2000 mode), Firefox 3.6 and 9 (tested up to their first window)
- VLC 2.0.5, Windows Media Player 7.1
- Foxit Reader 4.3, SumatraPDF 1.1, GIMP 2.2 (in Windows 2000 mode)

The whole list is in [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md).

## What it does not do

- It does not run current browsers or other current software. The aim is what KernelEx 4.5.2 can do on Windows 98 SE.
- It does not add Windows 98's drivers: no USB or other WDM drivers, no second monitor.
- It does not make Windows 95 safe to use on today's internet.
- It contains no Microsoft files and changes no Windows system file on the disk, except that it installs Microsoft's
  `UNICOWS.DLL` 1.1.3790.0 when that version is not there. (Microsoft's own updates do replace system files.)
- Programs that ask Windows for its version still get Windows 95, unless you choose a mode.
- In names of files, folders and registry keys it is still called `KernelEx`, so that it can replace older versions.

## For developers

| Page | What is in it |
|---|---|
| [CONTRIBUTING.md](CONTRIBUTING.md) | How to help, with or without programming, and the rules for changes |
| [docs/BUILDING.md](docs/BUILDING.md) | Building everything on Linux |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | How it works, where things are, how to add a function |
| [docs/TESTING.md](docs/TESTING.md) | Comparing Windows 95 with Windows 98 SE |
| [WIN95.md](WIN95.md) | The long technical record: every difference found, with measurements |

## Credits and license

The original KernelEx is Copyright (C) Xeno86 and contributors. This repository starts with the unmodified KernelEx 4.5.2 source; its
history after that is the port to Windows 95. Everything is licensed under the GNU General Public License version 2
([License.txt](License.txt)); parts taken from other projects are listed in [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md).

KernelEx 95 is not made or supported by Microsoft or by the original KernelEx author. Much of the port was written with
Claude, an AI assistant, and checked by comparing against real Windows 98 SE.
