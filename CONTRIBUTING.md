# Contributing

Thank you for helping. You do not need to be a programmer.

## Without programming

- **Try your programs** and [tell us](https://github.com/VC-Sandbox/KernelEx-95/issues/new/choose) what works and what does
  not. Both are useful.
- **Try it on a real computer.** So far everything was tested in virtual machines.
- **Say where these pages are unclear.** If you got stuck, others will too.

### A good problem report

- the program's name and version, and where it can be downloaded
- Windows version (95 B/C, 98, 98 SE, ME), the KernelEx 95 release you downloaded (Windows only shows
  4.5.2), compatibility mode
- `UPDATES95.TXT` from `C:\WINDOWS\KernelEx`, on Windows 95
- what you did, what happened, and the exact text of the message. For a crash click **Details** and copy the text, or attach a
  screenshot
- whether it also happens with KernelEx 95 switched off for the program
- the processor, and which virtual machine if you use one

Please do not post product keys, and do not attach Microsoft files or other software you may not pass on.

## With programming

Start with [docs/BUILDING.md](docs/BUILDING.md), [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and
[docs/TESTING.md](docs/TESTING.md). For a bigger change, open an issue first, so that nobody does the same work twice.

### Rules for changes

1. **Find the cause first.** Show it with a test or a debugger before you change code. A change that only hides the symptom
   usually breaks another program.
2. **Windows 98 SE is the measure.** Measure what it does and do the same, including the last error. Do not copy its crashes.
3. **Native Windows 95 and DOS programs stay as they are.** Changes reach only programs that KernelEx 95 runs.
4. **Windows 98 and ME keep working** like KernelEx 4.5.2.
5. **No Microsoft code.** No DLLs or other Microsoft files, no decompiled code, no leaked source. Find out how a function behaves
   by calling it and from public documentation. Where that was not enough, facts such as an offset or whether a function is only a
   stub were read from the Windows files. Copying or translating Microsoft's code is never allowed.
6. **No new rewriting of program code** in memory without discussing it first.
7. **It must run on a 486**: no MMX, SSE or later instructions without a check.
8. **New functions come with a test** in `verify/` and a note in [WIN95.md](WIN95.md).

### Pull requests

- One subject per pull request. Say what was wrong, how you proved it, and what you tested on which Windows.
- Follow the style of the file you change: tabs, and the line endings the file already has (many original files use CRLF).
- Comments explain why, in plain English.
- Changes written with the help of an AI tool are fine. You are responsible for them, and they need the same proof.

By contributing you agree that your work is published under the
[GNU General Public License version 2](License.txt), like the rest of the project. If you bring code from another project, its
license must allow that; add it to [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md).

## Which project?

- **KernelEx 95** (here): KernelEx 4.5.2's level, with Windows 95 support.
- **[KernelEx-NG](https://github.com/VC-Sandbox/KernelEx-NG)**: functions from Windows 2000, XP and later. It is made for
  Windows 98 and does not run on Windows 95 yet.
- **[ZENFIX9X](https://github.com/VC-Sandbox/zenfix9x)**: random crashes of Windows 95/98 in virtual machines on AMD Zen processors.
