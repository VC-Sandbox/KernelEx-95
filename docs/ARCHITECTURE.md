# How it works

## In short

1. While Windows starts, the driver **`VKrnlEx.vxd`** changes `KERNEL32` in memory (not on the disk) at a few places, so that
   KernelEx 95 is asked when a program is loaded.
2. **`KernelEx.dll`** (the core) decides for each program and DLL whether it gets KernelEx 95's functions and in which
   compatibility mode. When the program asks for a function, the core gives it KernelEx 95's version or Windows' own.
3. The replacement functions are in **`kexbases.dll`** and **`kexbasen.dll`**.
4. DLLs Windows 95 lacks completely (SETUPAPI, CABINET, USP10, MSCMS and others) are KernelEx 95's own. They stay in
   `C:\WINDOWS\KernelEx` and are used only while Windows has no DLL of that name. (Exception: an old SETUPAPI 4.00 from Microsoft's
   updates counts as missing. A copy in the program's own folder always wins.)

Programs that KernelEx 95 is switched off for, and Windows' own parts, keep calling Windows 95 directly. Keeping native
Windows 95 programs unchanged is a firm rule of this project.

## Where things are

| Folder | Content |
|---|---|
| `core/` | `KernelEx.dll`: program loading, settings, compatibility modes. 95-only files end in `95` |
| `apilibs/kexbases/` | Replacement functions, one folder per Windows DLL |
| `apilibs/kexbases/k95/` | **Functions only Windows 95 needs.** Most of the port |
| `apilibs/kexbasen/` | Replacement functions that need per-process data |
| `apilibs/CORE.INI`, `settings.reg` | What each mode answers; built-in settings for known programs |
| `aux95/` | The DLLs Windows 95 does not have |
| `auxiliary/` | Small DLLs of the original KernelEx |
| `common/` | Shared headers. `kexcoresdk.h` is the core's interface; `k95imp.c` supplies functions KernelEx 95 itself uses |
| `vxd/`, `sse95/` | The drivers `VKrnlEx.vxd` and `SSE95.vxd` |
| `sheet/` | The KernelEx 95 tab in a file's Properties |
| `util/update95/` | The update program `K95UPD.EXE` |
| `verify/` | Test programs, see [TESTING.md](TESTING.md) |
| `kexcrt/` | KernelEx 95's small C library |
| `kexCOM/` | Small COM helper DLL, installed with KernelEx 95 |
| `util/sdbcreate/` | The compatibility database |
| `tools/`, `iso/` | Generators and checks for the build; the readme of the CD image |
| `ApiHook/`, `kexcontrol/` | From the original KernelEx, not built here |

## Things to know before you change code

- **`KernelEx.dll` and `kexbases.dll` live in shared memory.** Their global and static variables are the same for all
  processes. Per-process data goes through `kexPsAllocIndex`/`kexPsGetValue`, or into `kexbasen.dll`.
- **Handles belong to one process** on Windows 9x. Never keep one in a shared variable.
- **Your own threads:** on Windows 95 start them with `kexHelperCreate`, and use `kexHelperWait` for every longer wait in them. Otherwise a program may never end
  (`core/helper95.cpp` explains why).
- **Windows' own function:** use `kexGetProcAddress`, not `GetProcAddress`. The latter can give you KernelEx 95's function
  again.
- **Last error:** Windows 98 changes it in some calls and leaves it alone in others. Programs notice, so tests compare it.
- **486 only:** no MMX, SSE or CMOV. The build checks this.
- **No compiler C library:** `kexcrt` is used instead.

## Adding a function Windows 95 lacks

1. Write a test program in `verify/` and run it on Windows 98 SE. Its log is what Windows 95 has to give.
2. Write the function in a file in `apilibs/kexbases/k95/`:

   ```cpp
   K95API("USER32", BOOL, SomeFunction, 8, (HWND hwnd, DWORD flags))
   {
       ...
   }
   ```

   The number is the size of all parameters in bytes. The new file must be a `.c` file in that folder.
3. Run `tools/k95gen.py` to add it to the tables ([BUILDING.md](BUILDING.md#generated-files)).
4. Build, install, and run the test on Windows 95. Compare the logs.
5. Describe the difference and the test in [WIN95.md](../WIN95.md).

`tools/k95gen.py` also explains the kinds of entries: a function that replaces one Windows 95 has, one that replaces a stub,
and one that fills a gap. A newer Microsoft DLL that brings the function itself wins over a filled gap.

## Compatibility modes

A mode changes what `GetVersion` and `GetVersionEx` answer (`VerifyVersionInfo` exists only in the Windows 2000 and later modes), and chooses some functions that behave
differently between Windows versions (`apilibs/CORE.INI`). A program without a setting of its own takes the mode of the program
that started it, unless that program's setting forbids it. `GetFileVersionInfo`
gives the mode's version for `KERNEL32.DLL`, too; the file itself is not changed (`apilibs/kexbases/version/filever.c`).
