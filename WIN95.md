# KernelEx 95: the technical record

In this document "KernelEx" means KernelEx 95, unless it says 4.5.2, "stock" or "original".

This repository builds KernelEx 4.5.2 (clang/lld for the DLLs, Open Watcom for the VxD, see `Makefile.clang`). On
Windows 98/ME the result behaves like the stock release. This page describes what makes the same build run on
Windows 95 (tested: Windows 95 OSR 2.5, KERNEL32 4.00.1111, in QEMU/KVM) and what is still missing there.

Everything below was proven from the Windows 95 system files themselves (disassembly of KERNEL32, IFSMGR and the
VMM behaviour) and checked on the running system with small probe programs; no Windows code is copied.

## What differs on Windows 95

| Area | Windows 98/ME | Windows 95 | Handled in |
|---|---|---|---|
| VMM version | 4.10 / 4.90 | 4.00 | `vxd/patch_kernel32.*` selects the 95 patterns |
| Ring-0 FS in Begin_PM_App | a usable FS (`fs:[0]` SEH chain) | **FS = 0** | `vxd/watcom/kexseh_w.h`: no SEH frame when FS is 0 |
| KERNEL32 loader code | 98 patterns | different code: ExportFromX, FLoadTreeNotify, subsystem check, resource checks, MODREF/PDB allocation sizes | 95 patterns in `vxd/patch_kernel32.cpp` |
| Import loop frame | ImplicitImports cursor at `[ebp-4Ch]` | `[ebp-48h]` | `ExportFrom*Static95_thunk` in `core/thunks.cpp` |
| PDB `pExeMODREF` | +98h | +94h | `core/k9xlayout.h` |
| PDB size (KernelEx keeps a pointer right after it) | 0C4h | 0C0h | `core/k9xlayout.h` |
| PDB `tlsInUseBits` | 3 dwords (80 TLS slots) | 2 dwords (64 slots) | `kexbasen/kernel32/TlsExt.c`: for programs KernelEx runs, TlsAlloc gives 98's index numbers and count (0..78, then 111..1102: 1071, as 4.5.2 on 98 - reasoned from 4.5.2's code, `verify/k98tlsc.c` checks); 63..78 come from the extended table on 95, so they are not in the TIB; each extended index has its own bitmap bit (4.5.2 on 98 frees the wrong bit in TlsFree - not copied). A program KernelEx does not run keeps 95's 64 slots. The parity reference (k98tlsc, s98r3) ran with KernelEx off on 98 SE, so it shows 98's native 2..79 and no extended table; the same TlsExt.c code runs on 98 for KernelEx programs (79 reserved, then 111..1102) - a k98tlsc run on 98 SE with KernelEx on confirms the numbering |
| MODREF `ImplicitImports` | +1Ch | +20h | `core/k9xlayout.h` |
| K32 object type | byte; process 6, thread 7 | dword; process 5, thread 6 | `core/internals.cpp` |
| TIB inside the TDB | TDB+8 | TDB+10h | `TlsExt.c` works from the TIB |
| Critical section owner | TDBX pointer (`[TIB+50h]`) | the TDB itself | `kexbases/Kernel32/TryEnterCriticalSection.c` |
| CRITICAL_SECTION internal pointer | +4 | +0Ch | same |
| File mapping object | type 0Dh, MapHandle mask 1000h, view at +0Ch | type 0Bh, mask 400h, view at +14h | `kexbases/Kernel32/MapViewOfFile.c` |
| TIDtoTDB, MRLoadTree, AllocHandle | found by 98 call-site patterns | other code; 95 patterns | `core/internals.cpp` |
| COMCTL32 ordinal 361 (StrCmpNIW, used by the SysLink control) | compares | always returns -1 (COMCTL32 4.70) | `kexbases/comctl32/syslink.c` compares itself on 95 |
| COMCTL32 W messages (LVM_/TVM_/HDM_/TCM_/SB_/TB_/TTM_*W) | answered (5.80) | not answered (4.70): nothing is inserted, set or read | not handled - Unicode programs that drive these controls need Microsoft's COMCTL32 update or Internet Explorer 5 (`verify/k98ccw.c`) |
| SHLWAPI ordinal 35 (KernelEx's GetStringTypeW/GetStringTypeExW answer CT_CTYPE3 with it, in the NT modes) | GetStringType3ExW (SHLWAPI 5.0) | PathGetArgsW (SHLWAPI 4.70): called with three arguments it faulted and left the stack 8 bytes off - the Inno Setup 5.3 installers of K-Lite 5.9.0 and Real Alternative 2.0.1 stopped in the NT modes | `kexbases/Kernel32/locale.c`: when #35 has a name, a table built from Unicode 2.1 data and checked against 98's answers (`locale_ctype3.h`, see CT_CTYPE3 below; `verify/k98ct3.c`) |
| KERNEL32's internal MapProcessHandle (found from SetFilePointer's code; used by GetProcessId) | pushes 20h (process = object type 6) | pushes 10h (process = type 5) | kexbases' GetProcessId and, since this round, KernelEx's PSAPI.DLL (`auxiliary/psapi`) accept both; before, PSAPI's copy failed on 95, every PSAPI process function worked on process 0 and EnumProcessModules listed PSAPI.DLL first (`verify/k98psapi.c`) |
| MSVCRT.DLL | 6.0, not bound: the loader asks KernelEx for its KERNEL32 imports | 5.0, bound to the running KERNEL32: the loader keeps the stored addresses, so `_wfopen`, `_wopen`, `_wfindfirst`... call 95's W stubs | `core/resolver.cpp` (`rebind95`) resolves MSVCRT's bound imports through KernelEx before its DllMain |

Unchanged on 95 (checked): PDB DefaultHeap +18h, Flags +20h, ParentPDB +48h, MODREFList +4Ch, ThreadList +50h,
debuggee context +54h; MODREF mteIndex/cImportedModules/ppdb; IMTE layout; LastError at TIB+60h; TLS slots at
TIB+88h; GetProcAddress and its helper (dynamic import thunks); `[ebp+8]` = module path at the subsystem check;
KERNEL32's `CommonUnimpStub` (ordinal 17); the IFSMgr_CheckLocks service; MPREXE's `MPRServices` key (loads
KernelEx.dll at boot); USER's WND structure as kexbases' Unicode window layer reads it (IsWindow returns the
WND pointer; hQueue +20h, lpfnWndProc +28h with the same `66 68` 16-bit thunk, dwFlags +2Ch WF_EX_WIN32, style
+30h, ExStyle +34h, dialog flag in moreFlags +38h, hWnd16 +46h - probe `wndq`); the GDI heaps as kexbases' GDI code reads them (16-bit local heap entries and the
32-bit object heap at GDI segment offset 10000h, object type words 4F47h... - probe `gdiq`, all object kinds).

## Functions Windows 98 added

kexbases.dll and kexbasen.dll call a few functions that only Windows 98 has (fibers, waitable timers,
GetLongPathNameA, GetFileAttributesExA, WinEvent hooks, GetAncestor, ...). With static imports Windows 95 refuses to
load them (error 31). `common/k95imp.c` defines these imports itself: each binds to the real function on first
use (always found on 98/ME) and otherwise runs a Windows 95 fallback - a real implementation where it is simple
(GetFileAttributesExA, GetLongPathNameA, GetAncestor, RealGetWindowClass, MsgWaitForMultipleObjectsEx,
IsDebuggerPresent, InterlockedCompareExchange/ExchangeAdd, RtlNtStatusToDosError) or a clean
ERROR_CALL_NOT_IMPLEMENTED.
Waitable timers on 95 are events signalled by a per-process timer thread (`common/k95imp.c`). Since this round a
timer stops when its handle is closed (kexbases' CloseHandle for programs on 95 tells the timer code), so a handle
value used again for another object is no longer signalled by the old timer and no completion routine of a closed
timer runs. KernelEx's own timer-queue timers (kexbasen ThreadPool.c: CreateTimerQueueTimer, RegisterWaitForSingleObject
timeouts) stop the same way when DeleteTimerQueueTimer or the wait's end closes them - a periodic one went on
signalling its old handle value before. SetWaitableTimer on a value that is no handle fails with ERROR_INVALID_HANDLE (was
ERROR_INVALID_PARAMETER) and CancelWaitableTimer on one fails too (it returned TRUE). fResume TRUE succeeds with last error 0, as 98
SE measured (`verify/k98wt.c`, parity run 1; it was ERROR_NOT_SUPPORTED). 98 SE itself, in that run, woke the
alertable SleepEx with WAIT_IO_COMPLETION without calling the completion routine (and a periodic routine ran fewer
than 3 times in 600 ms); 95 calls it on the setting thread - not copied, since a routine that never runs is a defect
and one run is no proof (parity run s98r2 shows the same: "0 calls" and "FEWER calls" - still a 98 defect, not
copied).
KernelEx's own threads in a program on 95 (waitable timers, RegNotifyChangeKeyValue, RasConnectionNotification,
SetThreadExecutionState) are started with kexHelperCreate and wait with kexHelperWait (`core/helper95.cpp`): such a thread
also waits for a thread of the program and ends when only helper threads are left. Without that a program whose start
routine returns, or whose last thread calls ExitThread, never ended (up to pre-release 9): MSTINIT.EXE /setup of Internet
Explorer 5.5's setup did not, and the restart after it stood at "System Services" for ever when KernelEx was installed
before Internet Explorer. `verify/k98tend.c`: end and exit codes as on 98 SE.
The timer thread (parity round 4 decision, no code change): 98 SE starts no thread for a waitable timer (`k98wt`,
s98r2: "threads +0 after SetWaitableTimer"); KernelEx on 95 starts one per process at the first SetWaitableTimer
("+1"; one thread serves every timer of the process, so it is already a single shared worker). Considered and not
done: hiding it from Toolhelp (Thread32First/Next) - the thread would still be real: every DLL of the program gets
DLL_THREAD_ATTACH for it, its ID shows up in other calls, and a program that suspends all other threads it
enumerates (debuggers, profilers, garbage collectors that walk Toolhelp) would skip it, so it changes what a program
sees without making 95 behave like 98; sharing it with kexbasen's timer-queue thread - saves a thread only in a
program that uses both, and both block in different waits; one thread for all processes - not possible, the
thread signals events and queues APCs with the process's own handles (9x handles are per process). The only way to
"+0" is to drop the thread: timeouts in VKRNLEX.VXD (Set_Global_Time_Out) that signal the timer's event through
VWIN32_SetWin32Event and queue the completion routine with VWIN32_QueueUserApc, with the named-timer generation
check moved to ring 0 - a ring-0 redesign that needs VM tests (crash risk in ring 0) and is a decision for the
maintainer; until then 95 keeps the thread.
Timer names and cross-process cancel (`verify/k98wt.c`, parity run 1 measured 98 SE): a timer named N is now the
event `KEX95WT_N`, so N itself stays free, and for KernelEx programs (`k95/k95_wtname.c`, 95 tables only)
CreateEventA/OpenEventA/CreateMutexA with a timer's name fail with error 6, CreateWaitableTimerA/OpenWaitableTimerA
with the name of an event, mutex, semaphore or file mapping fail with error 6, and Set/CancelWaitableTimer refuse an
event handle the program got from CreateEventA/OpenEventA (error 6) - all as 98 SE answers. OpenMutexA,
Create/OpenSemaphoreA and Create/OpenFileMappingA with a timer's name get the timer's event name, so they give 95's
own answer for a name of another type, as before (98 SE's answers to these are not measured). A system-wide table of
named timers (kexbases' shared data, guarded by a mutex) carries a generation that every SetWaitableTimer and
CancelWaitableTimer on that name advances, in any process; a timer thread fires a named timer only while its own Set
is the latest, so a child's CancelWaitableTimer (or SetWaitableTimer) stops the parent's pending timer, as on 98.
DuplicateHandle within the process carries a handle's kind over (DUPLICATE_CLOSE_SOURCE moves a running timer to the
copy). A host test of the code with a model of 95's object namespace gives the probe's name, handle and cancel lines
as 98 SE. Not covered: an unnamed timer used from another process (DuplicateHandle into it, inheritance) is still
not cancelled there; an event the program gets elsewhere (W functions through MSLU, from another process) is
still accepted as a timer; CreateEventW/CreateMutexW (MSLU, which calls 95's A functions directly) with a timer's
name now get an object of their own instead of the timer's event (98 SE refuses both; neither path was right); a timer name too long for the prefix keeps the old behaviour; the timer thread still
shows in Toolhelp. 95's event object layout was not needed for this (names and handle values only), and none of
the logs measures it.

MsgWaitForMultipleObjectsEx's fallback (`common/k95mwmo.h`) now also honours MWMO_INPUTAVAILABLE (input already in
the queue ends the wait) and MWMO_ALERTABLE (APCs, ReadFileEx completions and waitable-timer completion routines run
inside a message loop and the call returns WAIT_IO_COMPLETION): 95's MsgWaitForMultipleObjects is not alertable, so
the alertable wait runs in 10 ms slices with an alertable SleepEx(0) between them (an APC runs at most one slice
late). `verify/k98mwmo.c` measured 98 SE (parity run 1), and the fallback follows it: with MWMO_ALERTABLE a queued
APC wins over a handle that is already signalled (WAIT_IO_COMPLETION, the APC has run), and flags other than
MWMO_WAITALL/ALERTABLE/INPUTAVAILABLE (e.g. 8, 0x80000000) fail at once with WAIT_FAILED, the last error left as it
was. Every other line of the probe already matched. Under Wine (`tools/mwmotest.c`) the 95 code gives Wine's log except
those two cases, where Wine answers as NT.

Programs written for Windows 98 also import those functions. On Windows 95 kexbases adds API tables
(`apilibs/kexbases/k95/k95_apilist.c`, generated by `tools/k95gen.py` from the export lists of both systems) for
every name Windows 98's KERNEL32, USER32, GDI32 and ADVAPI32 export and Windows 95's do not:

* where Windows 98 itself only has a "not implemented" stub, the same stub (same argument count, return value
  and last error) - read from 98's code, which jumps to KERNEL32's common stub with that information in CL; SHELL32
  and ADVAPI32 write the same failure out (`push 78h / call [SetLastError] / xor eax,eax / ret N`, so 98's
  ShellHookProc is such a stub), and a few SHELL32 functions only return 0 (`xor eax,eax / ret N`);
* the `k95imp.c` implementations;
* a failing stub for the rest; the generated file lists them ("not implemented on 95").

The generator reads the K95API lines from the source text; a K95API built by a macro (`name##A`) is not seen. That
is how SHELL32's `Control_RunDLLA/W`, `OpenAs_RunDLLA/W`, `PrintersGetCommand_RunDLLA/W`, `SHHelpShortcuts_RunDLLA/W`
and `Control_FillCache_RunDLLA/W` stayed failing stubs on 95 although `k95_shell32.c` implemented them (with a
RUNDLL_PAIR macro): they are now written out one by one, and `tools/k95gen.py` stops with an error when a file has a
K95API it cannot read. One function may serve several DLLs (`K95API("SHELL32|COMCTL32", ..., DllInstall, ...)`).

Names the import libraries give no argument count for are left out by the generator (listed in the generated file).
Six of them are internal exports other Windows 98 modules import, so such a module did not load on 95: KERNEL32's
K32_NtCreateFile (98's NTDLL), RegisterSysMsgHandler, SignalSysMsgHandlers and ResetNLSUserInfoCache (98's MPRSERV),
NTDLL's IoUnregisterDeviceInterface (98's CFGMGR32) and NtGetDevnodeFromFileHandle. They are now K95API functions
with Windows 98 SE's argument counts (11, 5, 4, 0, 1, 2 - the "ret N" of 98's exports; `k95_k32int.c`,
`k95_ntdll.c`). `verify/k98k32i.c` calls each with bogus arguments in a child process; 98 SE's answers (parity run
1) are now given on 95: K32_NtCreateFile and NTDLL's NtCreateFile STATUS_OBJECT_PATH_NOT_FOUND for a name and
STATUS_OBJECT_PATH_SYNTAX_BAD without one (nothing written; on 95 for every call, since 95 has no NTKERN to open
anything); RegisterSysMsgHandler FALSE with ERROR_INVALID_PARAMETER for flags above the low two bits, else
ERROR_INVALID_HANDLE (no handler list on 95); SignalSysMsgHandlers -1 with ERROR_INVALID_PARAMETER for flags above the
low three bits, else 0 with last error 0 (no handler took the message); ResetNLSUserInfoCache 1, last error kept;
IoUnregisterDeviceInterface STATUS_INVALID_PARAMETER (no interface is ever registered on 95);
NtGetDevnodeFromFileHandle STATUS_INVALID_HANDLE for INVALID_HANDLE_VALUE (and any value that is no handle) and
STATUS_OBJECT_TYPE_MISMATCH for a Win32 handle, *Devnode not written. USER32's
GetMouseMovePoints, HasSystemSleepStarted, UserIsSystemResumeAutomatic, UserSetDeviceHoldState, UserTickleTimer and
RASAPI32's RnaConfigureServer are still left out.

These tables are only added on Windows 95; Windows 98/ME never see them. Core merges every table an API library
gives for a module (it used to stop at the first one).

The tables fit the DLLs the machine really has (`apilibs/kexbases/k95/k95_tables.c`). Internet Explorer 4/5 and
Microsoft's updates for Windows 95 replace SHLWAPI, WININET and COMCTL32 and add DLLs such as SETUPAPI 4.00. A
generated entry is a fill-in, kept only while the installed DLL lacks that export: at start-up kexbases reads the
export names from each DLL file in the system folder and drops the fill-ins it finds there, so programs get the real
functions, as on Windows 98. Before, on a 95 with Internet Explorer's DLLs, 134 SHLWAPI and all 97 WININET entries
shadowed real functions (InternetTimeFromSystemTimeA answered ERROR_CALL_NOT_IMPLEMENTED although IE's WININET has
it). Only K95API functions that deliberately replace Windows 95's own (the generator marks them: the original 95
DLL exports the same name - CreateWindowExA, GetParent, CryptReleaseContext, ...) always stay. SETUPAPI and
CFGMGR32 get tables too, for when Microsoft's copies are installed: those lack the device-interface functions
(SetupDiEnumDeviceInterfaces, CM_Get_Device_Interface_List, ...), so USBView did not load; the fill-ins fail
(generated from the aux95 stubs; regenerated 2026-12-15, so the W fill-ins are Windows 98 SE's stubs as in aux95),
and SetupDiGetClassDevsExA - 6 arguments, as Windows 98 SE exports it - uses 4.00's SetupDiGetClassDevsA, a machine
name going to CM_Connect_MachineA as in aux95 (SetupDiGetClassDevsExW is a stub, as on 98 SE). While no such DLL is installed,
the aux95 copy serves every name and the table is dropped.
A third kind of entry replaces a function Windows 95's DLL exports only as a "not implemented" stub (VirtualUnlock,
DefineDosDeviceA, RegNotifyChangeKeyValue, SHELL32's icon helpers and RealShellExecute*): kexbases checks the
installed DLL's code at that export for the stub patterns above and keeps the entry only while it is still a stub -
Internet Explorer 4's desktop update brings SHELL32 4.72, whose real functions then win.

Other Windows 95 differences in the API libraries:

* **Unicode windows.** CreateWindowExW & co. mark new windows Unicode from an `EVENT_OBJECT_CREATE` WinEvent.
  Windows 95 has no WinEvents; a CBT hook records the windows created inside the call instead and they are
  marked once the call returns. Each thread has one hook; a creation inside another (a dialog creating its
  controls, a window procedure creating a child) only adds a nesting level, so the hook chain never calls itself
  (Firefox 8's setup overflowed its stack with one hook per call).
* **Internet Explorer level.** Windows 98 SE ships the IE 5 shell libraries. A Windows 95 without IE 5 lacks
  SHLWAPI's `SHQueueUserWorkItem` (QueueUserWorkItem then gives each work item its own thread) and
  `SHGetFolderPath` in SHELL32/SHFOLDER (the special-folder list, the Shell Folders key or the Windows
  directory are used instead).
* **SHLWAPI 4.70's wide functions.** Windows 95 OSR2's SHLWAPI 4.70 walks wide strings with USER32's CharNextW,
  CharPrevW, CharUpperW and CharLowerW and asks KERNEL32's wide file functions - all "not implemented" stubs on
  Windows 95 (its import table binds them to two stub addresses). Of its 73 W exports, 35 crash or answer wrongly
  there: PathAppendW, PathCombineW, PathFindFileNameW, PathGetArgsW and 25 more path functions crash or say a
  folder does not exist, SHGetValueW/SHQueryValueExW/SHSetValueW cut strings to one character, StrFormatByteSizeW
  gives NULL, StrRStrIW crashes and StrFromTimeIntervalW counts the terminator (Real Alternative's setup reports an
  access violation from PathGetArgsW). For programs KernelEx runs these 35 go through SHLWAPI's ANSI functions, which work on 95
  (`apilibs/kexbases/k95/k95_shlwapi_w470.c`); a newer SHLWAPI (Internet Explorer 4/5) has working W functions,
  and then its own are called. Measured with `verify/k98shw.c`, every W export one process at a time: Windows 95
  now gives Windows 98 SE's 73 lines, including 98's PathMakePrettyW, which only reports whether the path has a
  lowercase letter and leaves it as it is. USER32 itself is not changed - native Windows 95 programs keep 95's
  behaviour.
* **WININET.** Windows 95's WININET is Internet Explorer 3's and lacks InternetGetConnectedState(Ex) and
  InternetCheckConnection, which Windows 98 SE's (IE 5) has. Inno Setup 4 and 5 import them, so every Inno setup
  stopped on 95 with "Unable to execute file in the temporary directory" (error 31, the loader refusing its
  temporary program). They are added for 95, answering as measured on 98 SE (`verify/k98inet.c`): the connected
  state with 98's flags (LAN, modem, RAS installed), and InternetCheckConnection FALSE without
  FLAG_ICC_FORCE_CONNECTION; with that flag 98 SE + KernelEx 4.5.2 faults inside KERNEL32, so here it simply tries
  a TCP connection to the URL's host. When a newer WININET (IE 4/5 on 95) has the functions, those are used. Of the
  other 92 functions IE 5's WININET added, the ones the installed WININET lacks fail cleanly. Setups that embed Internet Explorer's WebBrowser control
  (IE 4 and later) still need Internet Explorer 4 or 5 installed on 95, as on a 95 without KernelEx.
* **Special folders.** SHELL32 4.00 does not know the folders SHELL32 4.72 (Windows 98 SE) added: Application Data,
  PrintHood, Temporary Internet Files, Cookies, History (and ALTSTARTUP, COMMON_ALTSTARTUP, COMMON_FAVORITES, which
  98 knows without a folder). For these, SHGetSpecialFolderLocation and SHGetSpecialFolderPathA/W answer as 98 SE:
  the "Shell Folders" value or the folder in the Windows directory. Windows 98's setup creates these folders; on 95
  a missing one is created the first time a program asks (PrintHood hidden) - Firefox 8 keeps its profile in
  Application Data and could not start without it. Folders SHELL32 4.00 knows keep its answer, and
  SHGetSpecialFolderPath now returns FALSE for the virtual folders (95 returned TRUE with an empty path), as 98
  does. Measured with `verify/k98fold.c` (every CSIDL 0-3Fh); the remaining differences on the test system are its
  state - no My Documents, Favorites or NetHood folder yet, the desktop folder spelled DESKTOP. CSIDL_INTERNET (the
  Internet Explorer namespace), which SHELL32 4.00 refuses with E_INVALIDARG: 98 SE always answers S_OK with a PIDL
  that has no path (98 SE always has Internet Explorer's namespace). On 95 SHGetSpecialFolderLocation now gives the
  same PIDL as 98, with or without Internet Explorer: the desktop's registered item for CLSID_Internet
  {871C5380-42A0-1069-A2EA-08002B30309D} (14h bytes, type 1Fh, sort order 1Eh - measured on 98 SE with
  `verify/k98csint.c`); CSIDL_INTERNET | CSIDL_FLAG_CREATE gives E_INVALIDARG and no PIDL, as on 98;
  SHGetSpecialFolderPath stays FALSE as on 98, and a SHELL32 with Internet Explorer 4's desktop update answers itself.
  What the desktop folder says about the item (its name "Internet Explorer", attributes, BindToObject) and
  ParseDisplayName("::{871C5380-...}") come from 95's own SHELL32 and Internet Explorer's registration
  (HKCR\CLSID\{871C5380-...}, InProcServer32 SHDOCVW.DLL): the 95 test system has Internet Explorer 3 ("The
  Internet", {FBF23B42-...}) and no such key, so there they fail with E_INVALIDARG (machine state; 98 SE always has
  Internet Explorer 5). The PIDLs of My Computer and Network Neighborhood, which 95's SHELL32 4.00 builds itself, carry
  sort order 0 where 98's 4.72 writes 0Fh and 2Dh (95's own shell, left as it is: its desktop enumerates its items
  with these IDs).

## Windows 98 API level on Windows 95

The goal is that a program written for Windows 98 finds on Windows 95 what Windows 98 SE gives it - the same
functions, and as far as measured the same answers. Everything is measured against a stock Windows 98 SE in the
VM: the test programs below run on 98 (Microsoft's code) and on 95 (KernelEx's), and their logs are compared line
by line. Where Windows 98 itself fails, has a stub or behaves oddly, the 95 code does the same, so programs see
one behaviour.

**Functions of system DLLs** (`apilibs/kexbases/k95/*.c`, `K95API`; tables only added on Windows 95):

| DLL | What Windows 95 gets |
|---|---|
| KERNEL32 | calendars (GetCalendarInfoA answers only the two-digit-year limit, as 98), EnumCalendarInfoExA, EnumDateFormatsExA, write watching (VirtualAlloc `MEM_WRITE_WATCH`, GetWriteWatch, ResetWriteWatch: the written pages exactly, through the page table Dirty bits with VKRNLEX.VXD's help - see "Write watching" below; `verify/k98ww.c`), RequestDeviceWakeup (FALSE as 98), VirtualUnlock (98's range checks; 98 locks nothing, so the pages stay as they are), DefineDosDeviceA (SUBST drives through Int 21h 71AAh, as 98 makes them), SetMessageWaitingIndicator (FALSE with ERROR_INVALID_PARAMETER for every handle and count, as measured on 98 with NULL, bad, event, file and mailslot handles; which check inside 98 refuses them was not traced), plus the `common/k95imp.c` functions |
| USER32 | GetTitleBarInfo, GetScrollBarInfo, GetMenuBarInfo, Get/SetMenuInfo (stored; MNS_NOTIFYBYPOS menus send WM_MENUCOMMAND with 98's parameters; other MNS_ styles are not drawn), EndMenu, GetComboBoxInfo, GetListBoxInfo, GetWindowModuleFileNameW, Register/UnregisterDeviceNotification, GetClipboardSequenceNumber (a clipboard viewer in KernelEx core counts the changes), BlockInput (a journal playback hook makes Windows ignore keyboard and mouse until BlockInput(FALSE) or the blocking thread ends; Ctrl+Alt+Del still cancels it, as on 98), message-only windows (CreateWindowExA/W with parent HWND_MESSAGE, which 95's USER rejects: the window becomes a child of a hidden per-thread root, so as on 98 - measured with `verify/k98msgw.c` - it is never visible, not enumerated and gets no broadcasts, while sent and posted messages arrive; GetParent, GetAncestor, FindWindowA and FindWindowExA - which on 98 finds them with a NULL parent - answer as 98; GetWindowLong/SetWindowLong show and take 98's top-level style (WS_CLIPSIBLINGS, WS_CAPTION unless WS_POPUP, WS_EX_WINDOWEDGE; no WS_CHILD), the size is held to the minimum tracking size as on 98, and EnumWindows, EnumThreadWindows, EnumChildWindows(desktop) and FindWindow(Ex) never show the hidden roots or, from the desktop, the windows below them (still showing them: GetWindow/GetTopWindow walks of the top-level list, GetWindowInfo's style, the CREATESTRUCT style a window gets in WM_CREATE, which is the real child style, and EnumProps, which lists the window's KexMessageWindow95 property). Opera 12 and Pixelformer need them), AlignRects (rules derived from 98's answers, see below), DrawMenuBarTemp (98's is a thunk to 16-bit USER.EXE's DRAWMENUBARTEMP; Windows 95's USER.EXE 4.00.950 exports the same function, ordinal 662, so 95 calls it the same way through QT_Thunk) |
| GDI32 | SetMagicColors (98's is a thunk to GDI.EXE's SETMAGICCOLORS, which 95's GDI.EXE has: the same call), ColorCorrectPalette (98 corrects with GDI.EXE's ICM 2 engine, which 95 lacks; without a colour transform the palette stays as it is: 98's DC and palette checks - not the entry range - and TRUE; with ICM switched on, 98's default transform on a system without a monitor profile is sRGB to sRGB, so the entries most likely stay too - reasoned, `verify/k98gdi.c` [ccpal] logs the profile and the entries with ICM on); pattern brushes larger than 8x8 and from DIB sections (below) |
| ADVAPI32 | CryptEnumProviders, CryptEnumProviderTypes, CryptGet/SetDefaultProvider, CryptContextAddRef (CryptReleaseContext replaced on 95); CryptDuplicateHash (`k95_cryptdup.c`: 95's ADVAPI32 hides the provider's hash handle, so for programs KernelEx runs the hash functions keep a record of each hash - algorithm, key, HMAC info, data up to 1 MB per hash and 8 MB per process, finishing - and the copy is a new hash with the record replayed; it needs the provider to export CPDuplicateHash, as on 98, and a MAC/HMAC key still alive; under Wine (`tools/cduptest.c`) MD5, SHA-1 and HMAC copies give the same digests as Wine's own function; argument error codes reasoned; `verify/k98cdup.c`); a NULL output pointer succeeds with the last error untouched, as 98 SE (parity run 1); CryptDuplicateKey (98 SE duplicates an RC4 key
from CryptDeriveKey and the copy decrypts - parity run 1) the same way for keys made with CryptDeriveKey (the record
keeps a copy of the hash's record, so the hash may be gone) or CryptImportKey: CryptSetKeyParam (IV, salt, mode,
padding, permissions, effective key length) and the data CryptEncrypt/CryptDecrypt ran through the key (an RC4 key's
position in its key stream) are replayed on the new key; a host test with a model RC4 provider gives the probe's
"copy decrypts right", a copy made in mid-stream that continues the stream, and a copy of a copy. Keys from
CryptGenKey/CryptGetUserKey (parity round 5, measured on 98 SE: `verify/k98cdup.c` [genkey]/[userkey], s98r3): 98 SE
duplicates them all. On 95 a key pair from CryptGetUserKey is duplicated by asking for the same pair again (98: "public
key of the copy = original"), and a session key from CryptGenKey by exporting it as a SIMPLEBLOB with its container's
key exchange pair and importing it again with that pair (salt as at CryptGenKey, CRYPT_EXPORTABLE/CRYPT_NO_SALT as
given there, then the recorded parameters and data replayed) - the 98 "[userkey] RC4 in the container" case.
Parity round 8 (user decision 2026-12-19: match 98 for 98's "[genkey] RC4" - not exportable - and "[genkey] RC2
exportable", both in a CRYPT_VERIFYCONTEXT handle): for the programs KernelEx runs, CryptGenKey makes a session key
(flags CRYPT_EXPORTABLE, CRYPT_CREATE_SALT, CRYPT_NO_SALT and a key length only) from material KernelEx keeps: 32
bytes from the provider's CryptGenRandom, hashed with SHA-1, made into the key by the provider's CryptDeriveKey with
the caller's algorithm, length and flags (CRYPT_EXPORTABLE exactly as asked; a random salt of the provider's length
through KP_SALT for CRYPT_CREATE_SALT, or when the provider's own keys get random salts - two reference keys with
different non-zero salts). It is then a derived key with a record, which CryptDuplicateKey copies by deriving again,
as 95's providers already do for derived keys (u95h "base: CryptDuplicateKey(RC4)", base and enhanced, in a
CRYPT_VERIFYCONTEXT handle). The provider first makes a reference key with the caller's arguments; KernelEx's key is
used only when CryptGetKeyParam answers alike for both for every KP_ parameter (algorithm, block length, key length,
salt - its length when random -, permissions including CRYPT_EXPORT, IV, padding, mode, mode bits, effective key
length), else the provider's CryptGenKey makes the key as before. Not made this way: other flags
(CRYPT_USER_PROTECTED, ...), key pairs. Keys longer than 160 bits (3DES-192) are made this way since round 10 (below). Under Wine (`tools/cduptest.c`) every [genkey] line equals 98 SE's log, and
the new [genprop] lines of `verify/k98cdup.c` (every KP_ parameter of CryptGenKey keys of RC4, RC2, DES, 3DES-112 and
3DES for seven flag sets, their copies, SIMPLEBLOB export in a container) equal Wine's own CryptGenKey for every key;
only 3DES (192 bits) was not copied (copied since round 10). Round 8b: on real 95 the base provider makes 56-bit RC2/RC4 keys (flags 0x00380000) and DES keys that 98 SE refuses (NTE_BAD_FLAGS, NTE_BAD_ALGID); that is the provider, not KernelEx: the 95 system has RSABASE.DLL 5.0.1877.7, 98 SE 5.0.1877.3, and under Wine with each system's own RSABASE.DLL (`tools/cduptest.c` header) every base [genprop]/[genkey] line equals that system's log, with KernelEx's functions and with the provider alone (own keys are made only after the provider's CryptGenKey succeeded with the same arguments; every failure is the provider's). `verify/k98cdup.c` now prints each provider's file version ([provider] lines). Round 9 (user decisions 23:45: keep 95's own newer provider answers; make 3DES-192 and any CryptGenKey key over 160 bits duplicable from more own material): not possible in a CRYPT_VERIFYCONTEXT handle of 95's providers - under Wine with 95's RSABASE 5.0.1877.7 and RSAENH 5.0.1877.8 (and with 98 SE's RSABASE 5.0.1877.3, also with Wine reporting Windows 95) every way of putting outside key material into a key there is refused: PLAINTEXTKEYBLOB, OPAQUEKEYBLOB, PRIVATEKEYBLOB (normal and exponent-one), CryptGenKey(AT_KEYEXCHANGE), a SIMPLEBLOB with an imported public key and a SIMPLEBLOB or type 11 blob under a derived RC4 session key NTE_PERM (the provider's own export under a session key: NTE_BAD_KEY, type 11 NTE_BAD_TYPE); CALG_SSL3_SHAMD5 takes no data, and CryptDeriveKey after CryptSetHashParam(HP_HASHVAL) - with SSL3_SHAMD5 the only way to more than 160 bits - answers error 6 for SHA-1 and SSL3_SHAMD5 (review: no fault in RSAENH with a 3DES/RC4 derive there); CryptDeriveKey makes 3DES from SHA-1 by Microsoft's documented extension of the hash's 160 bits (the probe's ciphertext equals the model computed offline). Wine's own RSAENH takes the same blobs (the probe's ciphertexts then show the key bytes), so the blobs are right. A 3DES-192 key made by KernelEx could therefore hold at most 160 bits of own material: left to the provider (not copied, ERROR_CALL_NOT_IMPLEMENTED) - decision for the user; `verify/k98cdup.c` [import] (new, after [provider]) measures this on the real systems. Round 10 (user rule: programs KernelEx runs get 98 SE's behaviour; 98 SE duplicates every CryptGenKey session key): CryptGenKey keys longer than 160 bits (3DES-192 in the enhanced provider; anything up to the extension's 320 bits the provider derives) are made like the shorter ones from KernelEx's 160-bit SHA-1 seed through CryptDeriveKey's documented extension - the one route real 95 takes (u95k: "enhanced [import] 3DES derived from SHA-1" succeeds; the SHA-1 and SSL3_SHAMD5 HP_HASHVAL routes fail with error 87, every import form in a CRYPT_VERIFYCONTEXT handle fails). Closest safe answer, documented: such a key holds 160 random bits instead of 192 (Triple DES's practical strength is about 112 bits because of meet-in-the-middle, so it is unchanged). The same guards as for every own key apply: the provider's own CryptGenKey with the same arguments must succeed first, every KP_ answer (algorithm, lengths, salt, permissions, IV, padding, mode) must equal that reference key, else the provider's key is used; the seed and every record holding it are zeroed when freed. Under Wine with 95's own RSAENH 5.0.1877.8 every enhanced [genprop] 6603 line now shows a duplicate with the same KP_ answers as the original, and the new `verify/k98cdup.c` [gen3des] lines (3DES and 3DES-112, flags 0, CRYPT_EXPORTABLE, CRYPT_NO_SALT; after [import]) show each copy decrypting what the original encrypts, with 98's argument errors. The four untagged "reserved pointer / flags 1 / NULL output / handle 0" lines that only 95 prints are CryptDuplicateHash's argument errors for the enhanced provider (the probe prints them without a tag; 98 has no enhanced provider) and equal 98's base ones. Still ERROR_CALL_NOT_IMPLEMENTED: a key the provider made itself (above) that is
not exportable or lives in a CRYPT_VERIFYCONTEXT handle, a key whose record broke and a provider without
CPDuplicateKey. A key pair is not copied either when its container has a new pair of that kind since (the pair asked
for again then has another public key). A CryptGenKey key without CRYPT_EXPORTABLE and a CryptGetUserKey pair keep no
data in their records (nothing a copy would need). Argument errors for keys as 98 SE: reserved pointer and key handle 0 ERROR_INVALID_PARAMETER before the
flags (s98r3: "handle 0 + flags" and "reserved + flags" give ERROR_INVALID_PARAMETER), flags NTE_BAD_FLAGS, a NULL
output pointer TRUE with the last error untouched for every key with a record (CryptGenKey session keys included) -
for the key exchange pair from CryptGetUserKey TRUE with NTE_FAIL, as 98 SE (a signature pair is not measured). A
host test under Wine (`tools/cduptest.c`) gives the [userkey] lines of 98 SE's log. Not copied: 98's "HMAC-SHA1: copy after the original was destroyed DIFFERS" (98's HMAC copy depends on the
destroyed original - a 98 defect; KernelEx's copy is a fresh hash), and "enhanced: CryptAcquireContext failed" on
98 (no enhanced provider installed there: machine state). `tools/cduptest.c` (Wine) now runs the key functions
through k95_cryptdup.c too; data a hash takes in through CryptEncrypt/CryptDecrypt's hHash now goes into its record; RegSetValueExA/W store a value without data (NULL, length 0) of a non-string type, which 95 refuses with ERROR_INVALID_PARAMETER and 98 stores (`verify/k98regv.c`; Opera 12's setup writes its OpenWithProgIDs so); RegNotifyChangeKeyValue (below; RegCloseKey and RegSetValueA are replaced on 95 only to report closes and writes to its watches) |
| SHELL32 4.72 | the `*_RunDLLA/W` entries (4.00's ANSI functions; PrintersGetCommand_RunDLLA/W and SHInvokePrinterCommandA/W translate 4.72's printer command line `action,len1,len2,buf1 buf2` to the shared-memory block 4.00's PrintersGetCommand_RunDLL takes), DuplicateIcon, ExtractAssociatedIconW/ExA (4.00's ExtractAssociatedIconA), FreeIconList, InternalExtractIconListA/W (0, as 98's), RealShellExecute(Ex)A/W (ShellExecuteEx, as 4.72 fills it), ShellHookProc (98's own stub), DllInstall (S_OK as 98; 4.00 has no REGINST data to register), SHExitWindowsEx, SHGetPathFromIDListW, SHGetNewLinkInfo (95's ordinal 179), DllGetVersion (95's real 4.00), SHQueryRecycleBin, SHEmptyRecycleBin (4.00's own command 141; without confirmation the bin is emptied directly), SHGetSettings; SHGetDataFromIDListW is E_NOTIMPL as on 98 |
| COMCTL32 | FlatSB_* on the standard scroll bars, Init/GetMUILanguage, ImageList_Duplicate, ImageList_DrawIndirect; ImageList_Read reads streams with flag 0x1000 (written by newer COMCTL32 versions, e.g. in Delphi 2009+ forms) and, for lists with a mask, 0x2000 as 98 does (without a mask 98 refuses 0x2000, as 95's 4.70 does); DllInstall (S_OK as 98); rebar bands of Internet Explorer 4's size on 4.70 (below) |
| COMDLG32 | LoadAlterBitmap (a bitmap resource of the installed COMDLG32 with one colour replaced; Windows 95's COMDLG32 - also every Microsoft update for 95 - has no bitmap resources, so for 98's ids 38, 576 and 800 KernelEx draws its own pictures, not Microsoft's, with 98's sizes, 4-bit VGA colours and background colour per part, and applies the same replacement; the last error is left alone as on 98); WantArrows, dwLBSubclass, dwOKSubclass (the subclass procedures of 98's own dialog controls: outside those dialogs, the only place a program can call them, 98 SE's answer every message with 0 and WantArrows' WM_GETDLGCODE with DLGC_WANTARROWS \| DLGC_WANTCHARS - measured by calling 98 SE's COMDLG32 as a black box under wine; on 98 SE itself `k98stub internal` faults in the first call, WantArrows(edit, WM_NULL), so 95 keeps these clean answers instead of copying the fault). Ordinal 100 (unnamed) stays missing: nothing on 98 SE imports it |
| DESK.CPL | InstallScreenSaverA (98's is the same function as InstallScreenSaver, which 95's DESK.CPL has: that one), InstallScreenSaverW (98's only sets ERROR_CALL_NOT_IMPLEMENTED: the same), DisplayClassInstaller (ERROR_DI_DO_DEFAULT), DoAdvancedProperties (0), DllInitialize (TRUE) - argument counts and zero-argument answers measured by calling 98 SE's DESK.CPL as a black box; DeskSetCurrentScheme/A/W (measured on 98 SE: FALSE for a NULL or unknown name, last error left alone, W with a NULL name ERROR_INVALID_PARAMETER - the same; a scheme that exists is not applied: FALSE, ERROR_CALL_NOT_IMPLEMENTED), DllCanUnloadNow (S_OK, measured on 98 SE), DllGetClassObject (CLASS_E_CLASSNOTAVAILABLE: 95's DESK.CPL has no COM classes), DllRegisterServer/DllUnregisterServer (S_OK, nothing to register), InstallGraphicsDriver (3 arguments, the "ret N" of 98's export; fails with ERROR_CALL_NOT_IMPLEMENTED) - the last four reasoned. tools/k95gen.py takes K95APIX(dll, ret, export, function, N, ...) for an export name another DLL's K95API already uses (DllCanUnloadNow: SHELL32 S_FALSE, DESK.CPL S_OK) (`apilibs/kexbases/k95/k95_desk.c`, `verify/k98desk.c`; reached through GetProcAddress, e.g. from RUNDLL32) |
| SHLWAPI 5.0 | all 137 functions IE 5 added to 95's SHLWAPI 4.70: strings, wnsprintf (own wide formatter), paths, colours, SHReg*US*, key helpers, registry and file streams, the Url* family, HashData/UrlHash (98's permutation table, measured), AssocQueryString/Key |
| IMM32, RASAPI32 | ImmAssociateContextEx & co. (FALSE without an IME, as 98), RasConnectionNotification (a watcher thread) |

**Pattern brushes** (`apilibs/kexbases/k95/k95_brush.c`). Measured with the first `verify/k98brush.c`: on 98 SE
CreatePatternBrush takes DIB sections and bitmaps of any size, CreateDIBPatternBrushPt packed DIBs of any size, and
FillRect tiles the whole bitmap. Windows 95's brushes are 16-bit GDI's 8x8 ones: CreatePatternBrush returns NULL
(last error unchanged) for every DIB section, even 8x8; a DDB or packed DIB larger than 8x8 gives a brush that tiles
only its top-left 8x8 pixels; a 753x489 32-bit packed DIB is refused (NULL; 128x96 is taken). SUPERAntiSpyware 2013
loads its 753x489 background with LoadImage(LR_CREATEDIBSECTION) and calls CreatePatternBrush: a grey window on 95.
Measured with the rewritten probe (the same EXE on 98 SE and on 95 with the previous KernelEx 95 build, 616 lines
each, 136 differing): 98 SE draws the whole pattern **only in FillRect, PatBlt and DefWindowProc's class-background
erase**. Rectangle, RoundRect, Ellipse, Pie, Chord, Polygon, PolyPolygon, FillRgn, PaintRgn, ExtFloodFill and
FloodFill tile only the top-left 8x8 pixels on 98 too (the 16-bit GDI brush; every brush, 32-bit and 8-bit DIB
targets and the screen; for "Ellipse pen brushorg 9,2" 98's pixels match neither origin the probe tries - the brush
was selected before SetBrushOrgEx, and 16-bit GDI takes the origin when it realizes the brush). A pattern of 3x5
pixels fills white everywhere on 98, whatever it is made of (DDB, DIB section, packed DIB; checksum = 480000 pixels
of FFFFFF; PATINVERT gives what DSTINVERT gives); 95 does the same for a 3x5 DDB or packed DIB. The previous build
drew the whole pattern in all eleven shape/region/flood calls (116 of the 136 lines: 100 on the 32-bit DIB, 8 each on the 8-bit DIB and the screen DDB) and tiled 3x5 DIB sections (7).
On 95 KernelEx now:
* makes the brush for every bitmap 98 accepts: CreatePatternBrush, CreateDIBPatternBrush, CreateDIBPatternBrushPt and
  CreateBrushIndirect (BS_PATTERN, BS_DIBPATTERN, BS_DIBPATTERNPT) first ask 95; when 95 refuses (DIB sections, large
  packed DIBs) the handle the program gets is a real 95 brush made from an 8x8 copy of the top-left corner - or, for
  a DIB section that fits 8x8 or has a side below 8 pixels, from a copy of the whole of it, so 95 answers as for
  a packed DIB of that size (3x5, 16x5, 64x3: white, as 98). For DIB sections that copy is a 32-bit packed DIB
  (CreateDIBPatternBrushPt; a DDB copy only if 95 refuses it), for packed DIBs a packed DIB of their own format. That real brush is what every fill call but FillRect and PatBlt
  draws, as on 98. For every pattern larger than 8x8 with both sides at least 8 (and every such DIB section) KernelEx keeps its own copy of the whole pattern (repeated to at
  least 256x256 pixels; DDBs as a DDB of the same kind - monochrome stays monochrome - DIBs as a 32-bit DIB section,
  DIB_PAL_COLORS patterns as the packed DIB, drawn against the target DC's palette at each fill), so the program may
  delete its bitmap or free its DIB at once, as on 98. The last error is left as 95's call leaves it.
  CreateBrushIndirect(BS_DIBPATTERNPT and BS_DIBPATTERN) with a colour use above DIB_PAL_COLORS answers NULL (98,
  measured with 2; 95 made a brush); CreateBrushIndirect(NULL or an unreadable pointer) a black solid brush (below);
* draws the whole pattern in USER32 FillRect and GDI32 PatBlt (every ROP that uses the pattern and no source:
  PATCOPY, PATINVERT, DPa, Pn, ...): the copy is tiled with BitBlt (the ROP made the matching source ROP), clipped by
  the DC's clip region, aligned to the DC's current brush origin (SetBrushOrgEx, device units; 98 honours it here even
  when it was set after the brush was selected - measured). Rectangles given right to left or bottom to top and
  negative PatBlt extents are drawn by 95's own call into a monochrome mask, so the area is 95's. Monochrome DDB
  patterns take the DC's text and background colours. The shape, region and flood-fill overrides of the previous
  build are gone: those calls are 95's own again;
* DeleteObject frees the copy (a brush deleted elsewhere, e.g. by UnregisterClass inside 16-bit USER, is noticed
  through the GDI object's serial number when the handle comes back); GetObject (A and W) answers 95's LOGBRUSH, with
  lbHatch naming the program's bitmap / DIB where 95 would name KernelEx's copy; for a DIB section's brush (95's is a
  DIB pattern brush) it answers BS_PATTERN, colour 0, the DIB section, as 98 (measured: style 3, colour 0, =app);
* DefWindowProcA/W answer WM_ERASEBKGND for a window whose class background is such a brush: the client area is
  filled with the whole pattern (as FillRect does) and 1 returned. A class registered by RegisterClassW with
  DefWindowProcW as its procedure got USER's own DefWindowProcA (`User32/thuni_layer.c` turns DefWindowProcW into
  DefWindowProcA for 95's ANSI windows), so its background stayed 8x8 (measured: the 3 "class brush, DefWindowProcW"
  lines); on 95 it now gets KernelEx's DefWindowProcA (and GetClassLongW still answers DefWindowProcW).
Still 95's 8x8 brush (painted inside 16-bit USER, out of reach of 32-bit code without patching USER.EXE): dialog and
control backgrounds from WM_CTLCOLOR* brushes, the class background of dialogs (DefDlgProc) and of windows whose
procedure passes WM_ERASEBKGND to something other than DefWindowProcA/W, WM_ICONERASEBKGND, menus and scroll bars;
also metafile and printer DCs (only display and memory DCs are handled; not measured on 98 yet - `verify/k98brush.c`
[emf], [wmf] and [printer] log what 98 records and prints, see below).
Measured with the 731-line probe (stock 98 SE and 95 with the gaps-integ build, the same EXE; 52 lines differed).
What they showed and what changed this round:
* **Patterns narrower or lower than 8 pixels fill white on 98** - all 25 [small] patterns, 75 lines (4x4, 8x4, 16x5, 5x16, 64x3
  of DIB sections at 32 and 8 bits, DDBs, monochrome DDBs and packed DIBs) in FillRect, PatBlt and Rectangle, like
  the 3x5 ones; 8x8 and larger ones (8x8, 16x16, 37x29, ...) are tiled. 95's own brush of such a DDB or packed DIB
  fills white too (measured: PatBlt and Rectangle, 16x5, 5x16, 64x3), but KernelEx tiled them in FillRect (9 lines)
  and tiled DIB sections of those sizes everywhere (18 lines). Now a pattern with a side below 8 is left to 95's own
  brush: DDBs and packed DIBs as 95 makes them, a DIB section as a DDB copy of the whole bitmap (as for one that fits
  8x8), a packed DIB 95 refuses (too large) as its corner of at most 8x8; FillRect and PatBlt no longer draw it.
  Rule used: either side < 8 -> white; derived from the six measured sizes, sizes such as 8x7 or 7x9 not measured.
* **dib8 lines with equal checksums but other counts** (10 lines: FillRect, PATINVERT and the mono16 shape lines on
  the 8-bit DIB target) were the probe's: its 8-bit expectations were made only when GetObjectType /
  GetCurrentObject(OBJ_BITMAP) / GetObject of the target DC said "memory DC with a DIB section", and on 95 they did
  not, so the expectations stayed 32-bit colours (only the 8 pixels that happen to be palette colours counted as
  "tile"). Proof by elimination: GetObject(DIB section, sizeof(DIBSECTION)) answers 84 on 95 (KernelEx's own
  CreatePatternBrush relies on it, and its DIB-section branch ran: those brushes were made); which of GetObjectType
  (KernelEx's own `GetObjectType_fix` reads 16-bit GDI's DC flags at 98's offsets) or GetCurrentObject(OBJ_BITMAP)
  answers otherwise on 95 is not yet known - the new [diag] line logs both. The probe now takes the target's kind
  instead of asking the DC, so the same pixels give the same line (reasoned; both systems' 32-to-8-bit BitBlt give the
  same colours: equal FillRect checksums). If [diag] shows a 95 answer that differs from 98's, that is a KernelEx gap
  of its own.
* **dib8 dibsec753 Rectangle blackpen, Ellipse nullpen, FillRgn, ExtFloodFill** (4 lines, checksums differ): 98 draws
  the 8x8 corner in the 8-bit target in the colours its 32-to-8-bit BitBlt gives; 95 draws KernelEx's real brush (an
  8x8 32-bit DDB copy) in other colours - 16-bit GDI's realization of a colour DDB brush for an 8-bit DIB matches
  colours otherwise. Not changed yet: which construction 95 realizes in 98's colours is not known, and guessing
  could break the 32-bit and screen targets that are right now. The new [dib8brush] section draws the same 8x8
  corner as a 32-bit DDB, 32- and 24-bit packed DIBs and 32- and 24-bit DIB sections with Rectangle blackpen and
  Ellipse nullpen on the 8-bit target: the construction whose 95 checksums equal 98's [targets] checksums (f15632b2,
  6e0b82e1) is the one to use for the real brush.
* **[invalid]**: 26/37/38 FillRect(dc, NULL rect, any brush): 98 nonzero, nothing drawn; 95 0 - FillRect now answers 1
  without drawing for a NULL rectangle, a nonzero brush and a DC (display, memory or metafile DC), last error
  unchanged. 35 CreateBrushIndirect(BS_DIBPATTERN, colour use 2): 98 NULL, 95 made a brush - now NULL for a colour use
  above DIB_PAL_COLORS (LOWORD, as BS_DIBPATTERNPT: 36 with 0x10000 makes a brush on both). 18/34
  CreateBrushIndirect(NULL): 98 makes a brush whose LOGBRUSH is style 0x1000, colour 0, hatch 0; 95 answers NULL -
  now KernelEx asks 95 for a brush of exactly that LOGBRUSH (reasoned: 95 made one for style 99, [invalid] 22; not
  run with style 0x1000 on 95, and whether 98's 0x1000 is the same on every machine is not known - [invalid2] 47
  draws that brush and 52 passes a low non-NULL pointer). 31 ExtFloodFill(type 5) with a pattern brush: 98 1, 95 0 -
  not changed: one value does not tell 98's rule (type & 1, or any type but 0 a surface fill?) - [invalid2] 39-46
  try types 0, 1, 2, 3, 5, 0x10000 and 0x10001 with a solid and the pattern brush on a black area (surface fill:
  1 and 4096 pixels).
* **static WM_CTLCOLORSTATIC** (line 579 and the [window2] lines 722, 724, 726): 98 does draw the whole pattern in the
  static control - [window2] finds it at offset 20,20 (all 60000 pixels for ddb64 and packed37x29), i.e. aligned to
  the parent's client area, which the old [window] line does not try (client- and screen-aligned only), hence its
  "neither". 95 paints the control in 16-bit USER with its 8x8 brush (8x8 at offset 4,4: 60000). Not changed: that
  fill is inside USER.EXE, out of reach without patching it.
Expected against 98 SE with this build and the new probe (reasoned, not run): 9 of the old 731 lines still differ -
the 4 dib8 shape lines, [invalid] 31 and the 4 static-control lines - plus 18/34 if 95 will not make a brush of
style 0x1000. Wine (`tools/k95brushtest.c`, its 95 simulation now answers NULL for CreateBrushIndirect(NULL)) runs
the new probe through: dib8 lines as 98, [dib8brush] all f15632b2 (wine matches colours one way only), [diag]
10 / =selected / 84. Open question kept: a Rectangle/Ellipse/... with such a brush inside a BeginPath/EndPath
bracket is no longer special (95's own call).
Measured with the 759-line probe (stock 98 SE and 95 with the gaps-integ 91ed260 build, the same EXE; 20 lines
differed after the version line). What they showed and what changed this round:
* **[dib8brush] settles the dib8 colours** (measured on 95): the 8x8 corner of the large pattern as a 32-bit or
  24-bit packed DIB brush (95's own CreateDIBPatternBrushPt) gives exactly 98's checksums on the 8-bit DIB target
  (f15632b2 Rectangle, 6e0b82e1 Ellipse - 98 maps the pattern through the target's colour table); the same corner as
  KernelEx's brush of an 8x8 32-bit or 24-bit DIB section (then a screen-depth DDB copy) gives other colours. Now the
  real brush of every DIB section is 95's brush of a 32-bit packed DIB copy (its 8x8 corner, or all of it when it fits
  8x8 or a side is below 8; a DDB copy only if 95 refuses the packed DIB). Expected (reasoned from that measurement,
  not run yet): the 4 "dib8 dibsec753" shape lines (Rectangle, Ellipse, FillRgn, ExtFloodFill) and the 4 dibsec32 /
  dibsec24 [dib8brush] lines as 98. On 32-bit targets and the 32-bit screen the colours cannot change (32-bit pixels
  either way); the thin sizes stay white (95's 32-bit packed 16x5, 5x16, 64x3, 4x4, 8x4 brushes fill white in
  [small], measured, as the DIB sections do). GetObject of such a brush now answers BS_PATTERN, colour 0, the DIB
  section, field by field as far as 95 wrote (a 4-byte buffer: the style only - [invalid] 24 expects 03), since 95
  answers style 5 for its DIB pattern brushes (measured, packedpt lines). Wine (`tools/k95brushtest.c`): all
  [dib8brush] lines f15632b2 / 7702fa16 (wine's own colours), dibsection lines "hatch =app" now (before: "other").
* **dib8 ddb32 8x8** (2 lines): KernelEx does nothing for a DDB that fits 8x8 (95's own CreatePatternBrush brush,
  returned as it is), so this is 95's own 16-bit GDI realizing a 32-bit DDB brush for an 8-bit DIB in other colours
  than 98's. 98's DDB sums (87a42156 / 8a0f9676) also differ from 98's packed and DIB-section sums, so 98's rule for
  DDB brushes is not "the target's colour table" either; not changed (documented, 95's own GDI).
* **[diag] GetObjectType(memory DC with an 8-bit DIB section) = 12** (OBJ_ENHMETADC) on 95, 10 (OBJ_MEMDC) on 98.
  The probe asks GetObjectType of the memory DC the 8-bit DIB section is selected into. Programs on 95 get KernelEx's
  `GetObjectType_fix` (Gdi32/GdiObjects.c, all systems): it reads the 16-bit DC object at 98's offsets (enhmetadc
  +106h, dcFlags +0Eh) and answers OBJ_ENHMETADC whenever the word at +106h is nonzero - the only way it returns 12
  for a DC. 95's own GDI32 answer is not 12: KernelEx's FillRect pattern path asks 95's GetObjectType (dc_ok) for the
  same DC and drew the whole pattern there (the dib8 FillRect lines match 98, measured; dc_ok accepts OBJ_MEMDC, or
  OBJ_DC on a raster display, so this proves "not 12", not yet "10"). So the 12 is KernelEx's, from
  98's DC layout on 95's GDI. Now on 95 GetObjectType_fix answers every 16-bit DC object (GDI_TYPE_DC) with 95's own
  GDI32 GetObjectType (other object types keep the fast path; 98/ME unchanged). Expected: 10 (reasoned: 95's
  GetObjectType knows memory DCs; if it answered OBJ_DC the line shows 1). Should 95's GDI32 answer 0 for a live
  16-bit DC object, GetObjectType_fix answers OBJ_DC (as the old path did for a DC) and keeps the last error. Every other GetObjectType in KernelEx:
  k95_brush.c (3) and k95_stubs98.c (1) call 95's GDI32 directly; unigdi32.c (GetObjectW) uses GetObjectType_fix and
  gets the fix. Gdi32/TextOut.c (SetWorldTransform_NT, GetTextMetricsA_NT, ExtTextOutW_new) reads and writes the
  DC's map mode and extents at 98's offsets (window extent +84h, viewport extent +8Ch, map mode +94h) on 95 too.
  These three are at the same offsets on 95 (byte patterns, not code: in both GDI.EXEs - 95's 4.00 from `all95u` and
  98 SE's - the entry stubs of GETMAPMODE, GETWINDOWEXT and GETVIEWPORTEXT load the DC field offset as an immediate
  byte, 94h, 84h and 8Ch on both; the next accessor in that table loads C8h on 95 and CCh on 98, so 98's DC grew by 4
  bytes further on, which fits the +106h word that misled GetObjectType_fix). So TextOut.c needs no 95 change
  (reasoned from that evidence); `verify/k98gdi.c` [dclayout] checks the behaviour (SetWorldTransform in an NT mode,
  SetMapMode after it, GetTextMetricsA and ExtTextOutW under scaled extents: public answers and the bounding boxes of
  what is drawn) for a 98/95 diff.
* **[invalid]**: 49 FillRect(dc, NULL, NULL brush) and 51 FillRect(dc, 0x10, stock brush): 98 nonzero, 95 0 - FillRect
  now answers 1 without drawing for a NULL or unreadable (IsBadReadPtr) rectangle and a display, memory or metafile
  DC, whatever the brush (a NULL DC: 0, as both - 50); whether 98 draws anything for 0x10 is not measured (there is no
  rectangle to draw). 52 CreateBrushIndirect(0x10): 98 a brush, 95 NULL - an unreadable LOGBRUSH is now answered as NULL
  is (reasoned: the same brush). 34 CreateBrushIndirect(NULL)'s LOGBRUSH: 98 answered style 4096 in the previous run (r6b) and 0 in this one
  (r7), colour 0 and hatch 0 both times - the style is whatever was in memory, so no fixed answer matches every run;
  the brush draws black on 98 and on 95 ([invalid2] 47, measured, equal). Now KernelEx makes a black BS_SOLID brush
  (style 0, as 98's last run; black, as 98 draws). 31 ExtFloodFill(type 5) with the pattern brush: 98 1, 95 0, while
  the same fill on a BLACKNESS area matches ([invalid2] 39-46: type 5 is a surface fill on both, solid and pattern).
  31 fills from 1,1 of a new 64x64 CreateCompatibleBitmap nothing drew in, so the difference is most likely what a new
  bitmap holds (98 black, 95 not) - reasoned; the new [invalid3] 53 logs the new bitmap's pixels. Not changed.
* **WM_CTLCOLORSTATIC** (4 lines: [window] packed37x29 and [window2] dibsec753, ddb64, packed37x29): 95 paints the
  static control inside 16-bit USER with its 8x8 brush; 98 the whole pattern. Not matchable without patching USER.EXE
  or taking over the control's painting; documented only. What a fix needs (inventory BRUSH16): USER.EXE
  (16-bit, shared by every process) fills with the brush itself in the static, button, edit and list box painting,
  DefDlgProc's WM_ERASEBKGND, WM_ICONERASEBKGND, scroll bars and menus. Each of those fill points would have to call
  out to 32-bit KernelEx code that checks whether the current process is a KernelEx program and the brush one of
  KernelEx's large pattern brushes, and fill the whole pattern (aligned to the parent's client area, as 98) - else
  take 95's own fill. KernelEx has no 16-bit patch or 16-to-32-bit call path yet (its VxD patches only KERNEL32),
  every program would run through the patched code, and it cannot be verified without the 98/95 machines; not done
  in this round.
Expected against 98 SE with this build (reasoned, not run): 7 of the 759 lines differ - the 2 ddb32 8x8 lines (95's
GDI), [invalid] 31, the 4 WM_CTLCOLORSTATIC lines - plus 34 when 98's junk style is not 0, plus whatever [invalid3]
53 shows.
Measured with the 761-line probe (its latest logs: stock 98 SE and 95 with KernelEx 95, the same EXE): 7 lines
differ after the version line - the 4 WM_CTLCOLORSTATIC lines (16-bit USER), the 2 "dib8 ddb32 8x8" lines (95's own 16-bit GDI
brush) and [invalid3] 53. [invalid] 31 and 34 were equal in that run. 53 settles 31: a new 64x64
CreateCompatibleBitmap is not black on 98 either (98: 4086 non-black pixels, 000099 at 1,1; 95: 3908, 252525) - both
hand out old memory, so 31 (an ExtFloodFill on such a bitmap) depends on what was there; no fixed answer to copy, not
changed. New sections, logged after [invalid3] so the old lines keep their places (not run yet on either system;
under wine with tools/k95brushtest.c they run through):
* [small2]: 8x7, 7x8, 7x9, 9x7, 9x9 and 7x7 patterns (DIB section, DDB, packed DIB) - the "either side below 8 ->
  white" rule was derived from six sizes only;
* [dib8ddb]: the 8x8 DDB pattern turned into packed DIB brushes through GetDIBits at 32, 24, 16, 8, 4 and 1 bits, and
  a 5-5-5 packed DIB, drawn as "dib8 ddb32 8x8" is: a construction whose 95 sums equal 98's 87a42156 / 8a0f9676 is
  the one KernelEx 95 could give 95 for a small DDB brush (today 95's own brush is returned unchanged);
* [path]: FillPath, StrokeAndFillPath and SelectClipPath + PatBlt with five pattern brushes: 98 fills paths with
  16-bit GDI's brush (8x8, as the shapes) or with the whole pattern? KernelEx 95 leaves path fills to 95 (8x8) and
  draws the whole pattern in PatBlt inside a clip path;
* [emf] / [wmf]: FillRect, PatBlt, Rectangle and FillRgn recorded into an enhanced metafile and a Windows metafile:
  the brush records (EMR_CREATEDIBPATTERNBRUSHPT / META_DIBCREATEPATTERNBRUSH with the bitmap's size and a checksum
  of its bits: does 98 record the whole bitmap or its 8x8 corner?) and the pixels of the played-back metafile.
  KernelEx 95 records 95's brush, i.e. the 8x8 corner for every pattern 95 refuses (DIB sections, large packed DIBs);
* [printer], only with a printer name as second argument: one page per brush printed into `K98PRN.PRN` beside the
  log (DOCINFO lpszOutput, no port), size and checksum - needs the same printer driver on both systems.
What to change for metafiles, printers and paths is decided by those lines; nothing is changed before they exist.
Parity round 4 (user decision: fix both cases for KernelEx programs): **static controls** - KernelEx 95 subclasses
the top-level parent of a static control and, when the parent's procedure answers WM_CTLCOLORSTATIC with one of its
large pattern brushes for an SS_LEFT control on a DC that maps the control's client area (USER's paint DC of the
control; a DC a program sends WM_CTLCOLORSTATIC with itself gets the answer unchanged - review), fills the control's
client area with the
whole pattern tiled from the parent's client origin (98: offset 20,20 for the control at 20,20) and gives USER the
NULL brush, so USER only draws the text (k95_brush.c, "static controls"; parents found at CreateWindowExA/W or by a
per-thread WH_CALLWNDPROC hook installed with the brush, only while such a brush exists). **Metafiles** - the real
brush of a 32-bit DIB section and of a 32-bit DDB is a full-size 32-bit packed copy where 95 makes one (at most
0xFFFF bytes, checked before the copy is made: [pklimit] 127x127 made, 128x128 refused), so 95 records the whole
pattern as 98 does; larger ones keep the 8x8 corner. 16- and 24-bit DDBs (screens of those depths) keep 95's own
brush: 98 measured only the 32-bit DDB of its 32-bit test screen (review). New sections [mfbrush] and [window3] measure what this round left to 95.
Parity round 10 (**metafile records and playback of large pattern brushes**, k95_brush.c "metafile records" /
"metafile playback"; KernelEx programs only - native programs and 95's own metafile code are untouched). Proven from
s98r7/u95i k98brush: 98 SE records the whole pattern of every brush (EMF: EMR_CREATEDIBPATTERNBRUSHPT usage 0 - DIB
sections at their depth, 32-bit DDBs as 32-bit DIBs, packed DIBs as given -, EMR_CREATEMONOBRUSH 16x16/1 for a 16x16
monochrome DDB; WMF: style 5 for DIB sections and packed DIBs, the DIB area the brush's packed copy rounded like the
memory block holding it - 32 bytes for 16424 ... 262184 bytes, 4096 for 1472908 -, style 3 at 24 bits without
rounding for 32-bit DDBs, style 3 at 1 bit for monochrome DDBs) and plays FillRect/PatBlt records with the whole
pattern (shapes and regions 8x8); 95 records its 16-bit brush (the 8x8 corner for everything over 0xFFFF bytes, an
8x8 mono record for mono16, style 5/32 for KernelEx's DDB copies, shifted rows plus 12 bytes of other memory in
style 3 records of its own 32-bit DDB brushes) and plays every pattern record 8x8, 98's own metafiles and its own
128x96 record included. Now: (1) the real brushes whose 95 record differs from 98's are made from a packed DIB that
carries a tag in its pixels-per-metre fields (a per-process value and a brush number; 95 copies the header into its
records as it is, as the [wmfhdr] fields set in round 8 showed): DIB sections and packed DIBs 95 refuses (their
8x8 corner), every 32-bit DDB of 8x8 and more (full-size packed copy up to 0xFFFF bytes, else the 8x8 corner - so a
128x128 DDB now also draws through a 32-bit packed 8x8 brush; an 8x8 32-bit DDB's brush is a 32-bit packed copy of
it, drawn as 95's own); CloseEnhMetaFile / CloseMetaFile replace each tagged record whose pixels are that brush's
with 98's record of the whole pattern (EMF same handle index, iUsage 0 or the program's colour use, ppm 0; WMF style,
usage, header, colours, bits and 98's DIB-area rounding, extra bytes 0 where 98 has left-over memory) and clear any
other tag; a monochrome brush's 8x8 EMF record is replaced when its pixels (either polarity) match exactly one live
large monochrome brush (else the one deleted last), keeping 95's header and colour table (95's EMF monochrome brush
record carries no tag - a DDB brush has no header to put one in - so an 8x8 monochrome brush whose pixels equal the
top-left 8x8 of a live, or the last deleted, large monochrome brush of the program is recorded as that large one:
the closest answer 95 allows; it draws the same wherever the large pattern repeats every 8 pixels); the metafile is rebuilt
(SetEnhMetaFileBits / SetMetaFileBitsEx) and returned instead - a file metafile made with CreateEnhMetaFileA /
CreateMetaFileA is written again and reopened (W calls go through the Unicode layer to 95's A function unseen: such
file metafiles keep 95's records in the file, the returned handle has 98's). Deleted tagged brushes are kept as
their pattern (last 8) for metafiles closed later. (2) PlayEnhMetaFile / PlayMetaFile (only for metafiles that have
a brush record larger than 8x8 and a display, memory or metafile DC), PlayEnhMetaFileRecord / PlayMetaFileRecord
(what EnumEnhMetaFile / EnumMetaFile callbacks play) make such brush records with KernelEx's constructors into the
slot 95 would use, and draw FillRect / PatBlt records (EMR_BITBLT/EMR_STRETCHBLT, META_PATBLT; ROP with pattern, no
source) on display and memory DCs with the whole pattern through the FillRect fill, on exactly the area 95 draws:
the record is played twice with DSTINVERT (the second restores every pixel) and the changed pixels are the area,
whatever mapping 95's playback applies. Brushes made are deleted at their delete record, the end-of-file record and
after the enumeration. Build-machine test (tools/k95brushtest.c under wine, -DK95SIM_WHOLE for 95's full-size
records): [emf]/[wmf]/[pklimit]/[mfbrush] records of dibsec753, packed32 128..753, dibsec32 128, ddb 128, ddb64,
ddb8x8 equal 98's (record sizes too; WMF sums of style-5 records differ only by 98's left-over bytes) and every
FillRect/PatBlt playback line equals 98's. Not changed: 1-, 4- and 16-bit DIB sections over 0xFFFF bytes, palette,
16- and 24-bit DDBs (98 not measured); the dib8 colours of DDB brushes (98 maps DDB brushes on 8-bit DIBs in its own
way; 95's DDB brush and the packed copy both differ); W-created file metafiles (above). Measurements added
(k98brush, after [wmfbits]): [emfhdr] (EMF brush record fields), [wmfsize] (where 98's 32-byte rounding becomes 4096:
KernelEx uses 4096 from 1 MB on, not measured between 262184 and 1472908 bytes), [wmfpad] (the row padding bytes of
98's style-3 24-bit records - KernelEx writes 0; ddb 127's WMF sum differs only if 98's are not 0) and [mfplay]
(playback scaled, offset and through Enum callbacks). Review: an EMR_CREATEMONOBRUSH without a colour table (bmi 40, as other writers
make it) is played the same way as 95's and 98's (bmi 48): the colour table plays no part in a monochrome brush.
Parity round 11 (s98r8 vs u95l, the round-10 build on real 95). **EMF brush origin**: [mfplay]'s EMF has FillRect,
SetBrushOrgEx(5, 3) and PatBlt PATINVERT. Every EMF line of a large brush differed (95: the sums of brush origin 0,0;
WMF lines, which have no origin record, were equal). Recomputed offline (the probe's background and pattern, a plain
FillRect from origin 0,0 and PatBlt from origin x,y in device units): 98 SE's sums of all 18 such lines (9 brushes, each PlayEnhMetaFile half and EnumEnhMetaFile at 37,23: DIB sections
of 32 and 8 bits incl. 753x489, 32-bit DDBs 64 and 128, packed DIBs of 8 and 32 bits, and with black text on a white
background the monochrome DDBs 16 and 64) are exactly those of origin 5,3 for the PatBlt - not scaled by
PlayEnhMetaFile's half-size rectangle, not moved by EnumEnhMetaFile's 37,23 - and 95's are those of 0,0; 95's own
8x8 brushes keep 0,0 there, as 98's do (ddb8x8: equal on both). KernelEx 95 now keeps the origin of each played
EMR_SETBRUSHORGEX (per handle table; EMR_SAVEDC / EMR_RESTOREDC save and restore it, EMR_HEADER / EMR_EOF and the end
of an enumeration forget it) and its own whole-pattern fills of EMF records use it; the DC itself and 95's 8x8
brushes are not touched. **WMF colour DDB records of 8x8**: since round 10 a 32-bit DDB brush of 8x8 is recorded as
98 does (META_DIBCREATEPATTERNBRUSH style 3, 24 bits), and 95 plays such a record wrongly ([wmf] "wmf ddb8x8":
FillRect/PatBlt in other colours, FillRgn not at all; 98 tiles the pattern): every style-3 record of more than 1 bit
is now made into a brush by KernelEx at any size (wmf_pattern), not only those larger than 8x8. Not changed, proven:
[wmfpad] - the three padding bytes of each row of 98's style-3 24-bit records are bytes of a 32-bit top-down copy of
the pattern at the record row's offset + 3 x width - 4 (all 12 measured rows of 127x127 and 63x9), i.e. what 98's own
freed conversion buffer held: left-over memory, not copied (KernelEx writes 0); [wmfbits] rest bytes, mono16 row
padding, the EMF monochrome bits (98: a different sum in each of the four records of the same brush) - left-over
memory (round 9); [invalid] 34 / [invalid2] 47 CreateBrushIndirect(NULL) - 98 reads a LOGBRUSH from memory at a NULL
pointer (style 1180, colour 4650044; the colour 650044 is also what [invalid3] 53 finds in a new bitmap), not copied;
[window]/[window2] DefWindowProcW and [create]/[getobj] GetObjectW - functions stock 98 lacks (W lines by design).
Not derived yet (measurements added after every older line, not run yet): [mfplay] with 24-bit patterns - 98's
24-bit DIB section sums differ from its 32-bit ones, and a 24-bit style-3 DDB record's sums (equal on 95 and 98) from
both, while a FillRect + PatBlt of the same colours gives the 32-bit sums; no origin (64x64 scan), row/column shift,
flip, 5-bit cut, 8x8 tile or fourth-byte variant of either call fits - [mfplay24] logs raw pixels; the colours of
DDB brushes on 8-bit DIB targets ([dib8brush] ddb32 8x8, [mfbrush] ddb 64/127/128: 98 draws the same pixels for
every size - not the whole pattern - in other colours than 95 and than its own packed/DIB-section brushes; no [dib8ddb]
construction matches) - [dib8raw] logs them.
Parity round 12 (s98r9 against u95m, the round-11 build on real 95): the EMF brush origin above is **not effective on
real 95** - all 18 [mfplay] EMF sums of u95m are exactly u95l's (origin 0,0), and [mfplay24]'s first PATINVERT row
(row 73 of the EMF through EnumEnhMetaFile) is 0 on 95 (the PatBlt drew the same tiling as the FillRect) where 98 shows
the pattern XOR the pattern shifted by 5,3; the whole-pattern fill itself works (the 95 rows are the whole pattern).
So KernelEx's playback never got an origin: either 95's GDI writes no EMR_SETBRUSHORGEX for SetBrushOrgEx on an EMF
DC (wine, where the fix was tested, does) or the record does not reach PlayEnhMetaFileRecord there - not proven, not
changed. `verify/k98brush.c` [mfrec] (new, after every older line) logs that EMF's record types (with the origin of an
EMR_SETBRUSHORGEX) and the DC's brush origin after each record EnumEnhMetaFile plays.
Parity round 14 ([mfrec], s98z against u95z): 98 SE's EMF is 1 94 37 77 37 13(5,3) 77 14, 95's 1 94 37 77 37 77 14 -
95's GDI writes no record for SetBrushOrgEx on an EMF DC (EnumEnhMetaFile: 98's brush origin is 5,3 after record 13,
95's stays 0,0). For programs KernelEx runs (95 only), SetBrushOrgEx on an enhanced metafile DC now leaves, after a
successful call, a tagged GdiComment with the origin as given, and CloseEnhMetaFile replaces each such comment by
98's 16-byte EMR_SETBRUSHORGEX (one record for one; a comment in an EMF other code closes is ignored by every
player). 98's record for a failed call or an unchanged origin is not measured. Whether [mfplay] and [mfplay24] row 73
now give 98's sums on real 95 needs the next measurement. [mfplay24]'s WMF rows: the
sampled pixels have equal colours on both systems; only the unused fourth byte differs in the PATINVERT rows (98
writes other values there), so the WMF sums of the 24-bit patterns differ by that byte - not derived.

**UTF-8 and UTF-7** (`apilibs/kexbases/k95/k95utf.c`). Windows 98 added CP_UTF8 (65001) and CP_UTF7 (65000) to
KERNEL32; Windows 95 rejects them (error 87), so on 95 every program that reads UTF-8 failed - for example the
7-Zip installers of Opera 11 and Firefox 8, whose configuration is UTF-8 ("Could not find setup.exe"). On 95
KernelEx converts both code pages itself, the way Windows 98 SE does, quirks included: 98's UTF-8 decoder builds
each character in the caller's output buffer (reading what was there), keeps only 16 bits (4-byte forms lose
their top bits), skips invalid bytes, lets an ASCII byte interrupt a sequence without ending it; its encoder
writes surrogates one by one; its UTF-7 decoder takes bytes 80-FF inside base64 as digits (0, and 1 for
80/EC/F0/F4/F8/FC); its UTF-7 encoder writes only RFC 2152 set D directly and closes every run with '-'.
IsValidCodePage, GetCPInfo and GetCPInfoExA answer as on 98 for both code pages. Measured: `verify/k98utfz.c` runs
20000 random cases (seeded, `verify/k98utfz.h`) on stock 98 SE; `tools/utfcheck.c` replays them against this code
on the build machine - three seeds, 60000 cases, all equal - and the same program on Windows 95 with KernelEx gives
98's log line for line. GetCPInfoExA's CodePageName: 98 names code pages from its own resources, the number
left-aligned in 6 columns and the name in parentheses (measured: `1252  (ANSI - Latin I)`,
`437   (OEM - United States)`, `850   (OEM - Multilingual Latin I)`); Windows 95 has no such strings and KernelEx 95
gave only the number. It now has a table of 98 code pages (`common/k95imp.c`, `k95_cp_names`) with 98 SE's own
strings: the 94 code page names of the string table of 98 SE's KERNEL32.DLL, read as data (e.g. `852   (OEM - Slovak
Latin II)`, `1250  (ANSI - Eastern Europe)`, `28593 (ISO 8859-3 Turkish)`, `20000  (CNS - Taiwan)` with one space
more), and for 858, 10021, 21866 and 28605, which 98 cannot install, Windows 2000's names; a code page without an
entry keeps the bare number. `verify/k98cpn.c` on 98 SE and on 95: every name of the code pages both have installed
is now the same. The lists of EnumSystemCodePagesA in the probe's first lines still differ (95: 850 after 775, and
CP_SUPPORTED lists 1255 1256 1361 862 864 874 932 936 949 950 too; 98: CP_SUPPORTED = CP_INSTALLED): that is 95's
own function (KernelEx now only appends the code pages it adds, see below), reading the machine's registry - the probe now also prints the
values of HKLM\System\CurrentControlSet\Control\Nls\CodePage in registry order, to tell the two apart. Measured
(round 3): the registry lines prove it machine state. 95's key holds empty values for 1255 1256 1361 862 864 874 932
936 949 950 (95 Setup's list of code pages it can install) and 437 737 775 850 in that order; 98 SE's key has only
the installed ones, 850 before 737. Both systems list as CP_INSTALLED the values that name a file and as
CP_SUPPORTED all values (both leave out the ISO/KOI8 pages 20866 and 285xx), in registry order - the same rule on
both. 28593 and 28594: 95's key has `28593=cp_28593.nls` and `28594=cp_28594.nls`, 98 SE's has neither, so 95's
GetCPInfo accepts them and 98's refuses (machine state; GetCPInfoExA then gives 98's own names for them).

**Windows 98 SE's single-byte code pages** (`apilibs/kexbases/k95/k95cp.c`, tables `k95cptab.h`). 98 SE installs 20
single-byte code pages by default: 437 737 775 850 852 855 857 866 869 1250 1251 1252 1253 1254 1257 20866 28591
28592 28595 28597. Windows 95 never has 775, 855 and 857, has 737/852/866/869/1250/1251/1253 only with the
Multilanguage Support of its CD (28591/28595 came with the updated 95 machine's Internet Explorer), and the tables it
has are not 98's (compared from the files of both systems): 95's 1252 maps 80h, 8Eh and 9Eh to U+0080/U+008E/U+009E
(98: the euro sign and Z/z with caron, and back), maps the arrows and symbols U+2190... to the control bytes 10h-1Fh
(98: '?'), 28592/28597 have no best-fit mappings (98: 287 and 361, e.g. U+00C0 -> 'A'), 437 and 850 no best fit for
the fullwidth forms U+FF01-U+FF5E. For the programs KernelEx runs, all 20 code pages (also as CP_ACP, CP_OEMCP and
CP_THREAD_ACP) are now converted with KernelEx's own tables: `tools/k95cpgen.py` makes them from ICU's Windows
mapping tables (unicode-org/icu-data, `charset/data/ucm/windows-<cp>-2000.ucm`, recorded from Windows 2000; Unicode
License) and Unicode's `IBMGRAPH.TXT` (the glyphs of 01h-1Fh and 7Fh for MB_USEGLYPHCHARS in the OEM code pages; free
use with its notice), with the one measured difference to Windows 2000 applied: 98 SE has no best fit for the
fullwidth forms in 775, 857 and 125x. The result was compared with 98 SE's behaviour for every byte (with and without
MB_USEGLYPHCHARS) and every UCS-2 value, for all 20 code pages: identical (measured on the build machine against 98
SE's own tables; nothing of them is in KernelEx). Parameter and flag checks, lengths and error codes stay those of
Windows 95's KERNEL32: the system converts first with a single-byte code page it has (one byte is one character in
every single-byte code page, so the result has the same length), then KernelEx replaces each character it wrote;
lpUsedDefaultChar and a caller's default character follow the table. `verify/k98cpt.c` measured 98 SE (parity run 1)
and the edge cases now follow it for all 20 code pages, also those 95 has: MB_COMPOSITE decomposes (1252: 8Eh -> Z +
U+030C) and WC_COMPOSITECHECK composes a base and its combining marks before the table maps them (1252: a + U+0301 ->
E1h, the euro sign still 80h; 775: '?'; 28595: 'a' by best fit), with the canonical two-character decompositions of
the Unicode Character Database (`k95cpcomp.h`, made by `tools/k95cpcompgen.py`; a mark that does not compose follows
WC_DISCARDNS/WC_DEFAULTCHAR/WC_SEPCHARS as documented - reasoned, 98's probe has only composing pairs);
WC_NO_BEST_FIT_CHARS (refused by 95's KERNEL32) gives round-trip mappings only; lpUsedDefaultChar is left alone when
the flags are refused, and with a buffer that is too small it tells whether the characters written used the default.
Before, 95's own conversion ran for MB_COMPOSITE/WC_COMPOSITECHECK on 1252, without the euro sign. A host test
(edges of `verify/k98cpt.c` against KernelEx's functions over a 95-like 1252 shim) gives 98 SE's lines exactly. IsValidCodePage and GetCPInfo accept the added code pages (MaxCharSize 1,
DefaultChar '?', no lead bytes - 98's values for all 20), GetCPInfoExA names them with 98's strings, and
EnumSystemCodePagesA lists them after the system's own entries (that order is reasoned; `verify/k98cpn.c` shows 98's).
Windows 95's own conversions - its KERNEL32, USER32 and GDI, and every program KernelEx does not run - keep 95's
tables (native programs rule), so text a KernelEx program hands to an ANSI function of Windows 95 itself is still
converted by 95 there. Which programs those are: DOS and 16-bit programs never; a 32-bit program made for
Windows 95 does when KernelEx's extensions are enabled for it, which the setup's default ("Enable KernelEx extensions
for all applications") does - such a program then sees 98's tables too, as it would on 98 SE. Open consequence
(reasoned, not measured): only the program's own MultiByteToWideChar/WideCharToMultiByte calls use 98's tables;
KernelEx's own conversions inside its W functions (common/common.h AtoW/WtoA, kexbases being a shared module) and
Windows 95's own W functions (e.g. GDI's TextOutW) still use 95's. On a 95 machine without the euro update, text
with 80h/8Eh/9Eh in code page 1252 can therefore change on a round trip between the two (for example a file name
with Z caron read through FindFirstFileW and converted back by the program). `verify/k98cpt.c` prints every table and the edge cases on both systems; `verify/k98euro.c` the
euro conversions, which fonts draw a euro glyph, and year-2000 dates. 28593/28594 (on the 95 machine, refused by
98) are left as Windows 95 has them - a question for the maintainer whether KernelEx programs should see 98's
refusal. The euro glyph itself is a font matter: Windows 95's 1996 ARIAL.TTF (65,412 bytes) has none (98's, 273,020
bytes, has it); Microsoft's euro update for Windows 95 brings the fonts, and KernelEx's setup lists it when it is
missing.
**The euro in A text** (`k95/k95_eurotext.c`). 98 SE's GDI draws byte 80h of an A string in a TrueType ANSI font
as the euro (`verify/k98euro.c`, parity run 1: "A 80h =euro" for Arial, Times New Roman, Courier New, Tahoma,
Verdana); 95's GDI converts with 95's 1252 and draws the missing-glyph box, even with euro-enabled fonts installed
("=unassigned" on the 95 machine with Microsoft's updates). For KernelEx programs on 95, TextOutA and ExtTextOutA
(not with ETO_GLYPH_INDEX) now draw a string that holds byte 80h through 95's own TextOutW/ExtTextOutW, 80h converted
to U+20AC and every other byte with 95's 1252 (parity round 5: 98 SE's GDI draws 8Eh and 9Eh of an A string as the
missing-glyph box, as 95 does - `verify/k98dtxt.c` [ext] GetTextExtentPoint32A/GetCharWidthA of 8Eh in Arial = 10,
the box, and DrawTextA's pixels show no caron; round 4 had converted them to Z/z with caron), when the DC draws
on the display or a compatible bitmap (DT_RASDISPLAY, as measured; printers are not) and its font is TrueType and
ANSI_CHARSET; everything else goes to 95's A function unchanged. A raster font (MS Sans Serif)
draws its own glyph 80h on both systems; whether that is a euro depends on the font file (95's SSERIFE.FON has none:
machine state, as is the "Microsoft Sans Serif" substitution, Tahoma on 98 and Arial on 95, from FontSubstitutes).
GetTextExtentPoint32A measures such a string as the W text that is drawn (the euro glyph's width, not the box's);
PolyTextOutA already draws through ExtTextOutA_new. GetTextExtentPointA, GetTextExtentExPointA (fit and partial
extents, filled up to the fit as 98 does) and GetCharWidthA/GetCharWidth32A give byte 80h the euro glyph's width there
too (round 5: 98 SE's [ext] answers - 7 in Arial at 13 pixels, 95's box 10); ABC widths keep 95's. Stock 98 SE has no
PolyTextOutA and no GetCharWidth32A (0, error 120 / 0); KernelEx provides both on 98 as well, so those [poly]/[cw]
differences are the reference run's KernelEx being off.

**DrawText of KernelEx's own** (`k95/k95_drawtext.c`, `k95/k95_dtengine.h`; decision of the maintainer, parity round 4).
95's USER32 exports DrawTextW and DrawTextExW only as "not implemented" stubs (their export addresses 1038h/1041h
sit among the 9-byte stubs), and MSLU's DrawTextW, which kexbasen forwarded to, converts to the ANSI code page and
calls 95's DrawTextA, whose GDI converts again with 95's 1252: the euro is lost in every DrawText. For the programs
KernelEx runs on 95, DrawTextA and DrawTextExA (K95API) and DrawTextW and DrawTextExW (kexbasen's entries ask
kexbases' exported `k95_text_api` first and fall back to MSLU's) now lay the text out with KernelEx's own code: Wine's
DrawText algorithm (lines at CR, LF, CR LF, LF CR; DT_WORDBREAK at spaces, DT_EDITCONTROL breaking inside a word;
DT_EXPANDTABS with 8 average character widths or DT_TABSTOP's length - bits 8-15 of DrawText's format, iTabLength of
DRAWTEXTPARAMS; '&' prefixes, "&&", the underline one pixel under the baseline; DT_NOPREFIX; DT_END_ELLIPSIS (on the
last visible line and where a line does not fit), DT_PATH_ELLIPSIS (before the last '\' or '/'), DT_WORD_ELLIPSIS,
DT_MODIFYSTRING writing the shortened line back (at most count + 4 characters, as documented); DT_CENTER, DT_RIGHT,
DT_VCENTER and DT_BOTTOM with DT_SINGLELINE; DT_CALCRECT, DT_NOCLIP (else ETO_CLIPPED), DT_EXTERNALLEADING,
DT_RTLREADING as ETO_RTLREADING; DRAWTEXTPARAMS margins, cbSize check and uiLengthDrawn; y-up mapping modes;
count -1, 0 and NULL strings as Wine's A and W functions; DT_INTERNAL, DT_NOFULLWIDTHCHARBREAK, DT_HIDEPREFIX and
DT_PREFIXONLY are ignored, as Wine 10 does). A text is laid out byte for byte (a unit per byte; no code page
conversion in the layout) and drawn and measured with ExtTextOutA_new and GetTextExtentPoint32A's euro path above;
W text with ExtTextOutW_new and GetTextExtentPoint32W (95's GetTextExtentExPointW is a stub and is not used), and in
a raster font of ANSI_CHARSET as the bytes 98's 1252 gives (98 draws U+20AC in MS Sans Serif as the font's glyph 80h,
`k98euro` "W own"; 95 draws its default character). TabbedTextOutA and GetTabbedTextExtentA lay out a string the euro
conversion applies to with 98 SE's measured TabbedTextOut rules (k98dtxt [tab], round 5: each tab on its own to the
first stop beyond the position; a negative stop right-aligns the text after it only when that text fits before the
stop, else the next stop counts; past the last stop and without stops the default tab width of 95's own
TabbedTextOutA for the font, which equals 98's - Arial at 13 pixels 56, not 8 * tmAveCharWidth = 48) and leave every
other call to 95. Replayed with 98's Arial and Courier New widths, all 80 [tab] lines of those fonts match 98 SE. Switch: `HKLM\Software\KernelEx`, DWORD `K95DrawText` = 0 turns KernelEx's DrawText off (read once per process;
DrawTextA/ExA are then 95's own, DrawTextW/ExW MSLU's); it is off as well on a double-byte ANSI code page, where a
Far East USER breaks lines between double-byte characters, which this layout does not. Windows 98/ME: unchanged
(95 tables only; `k95_text_api` answers NULL there). Not covered: text that Windows 95 draws itself - static
controls, buttons, menus, list boxes, GrayString and DrawState with DST_PREFIXTEXT - still goes through 95's USER.

98 SE's own DrawTextA **is measured** (parity round 5, `verify/k98dtxt.c`, log s98r3: 23 strings x 46 format sets x 2
rectangles x 4 fonts, counts, DrawTextExA with DRAWTEXTPARAMS, MM_LOENGLISH). Stock 98 SE has no DrawTextW/ExW (0,
error 120 in every W line; the reference runs have KernelEx off) - 98 with KernelEx draws W text through MSLU and
DrawTextA, so KernelEx 95's W functions keep the A layout. The layout was brought to 98's rules (the list is in
`k95_dtengine.h`): count 0 answers 1; an empty text is no line (answer 1) or one empty single line placed by
DT_VCENTER/DT_BOTTOM; DT_VCENTER at top + (height - line height) / 2; the prefix underline covers the whole
character, a '&' ending the text underlines the terminator's width and draws nothing; DT_INTERNAL takes the line
height from the system font; DT_WORDBREAK breaks at tabs too (not expanded ones), with DT_EXPANDTABS a tab passing
the right edge ends the line and a word after a tab that does not fit starts the next one; DT_TABSTOP with tab length
0 expands tabs to nothing; DT_CALCRECT|DT_WORDBREAK lays the text out again in the width of a word wider than the
rectangle; DT_END_ELLIPSIS cuts the source text (a '&' counts, at least one unit stays) and the last line runs to the
end of the text; DT_WORD_ELLIPSIS only cuts a line that does not fit; DT_PATH_ELLIPSIS separates at '\' and ':' only
and puts "..." in front of a line without a separator (not with DT_MODIFYSTRING); DT_MODIFYSTRING writes in place
("..." and a terminator after the kept units, the text before the line kept); uiLengthDrawn counts source units
(prefixes, line ends; on a single or last line with an end ellipsis up to and with the "..."). Checked offline with a
native build of `k95_dtengine.h` and the Arial (98 SE's file, hdmx widths) and Courier New widths: 7072 of the 7074
A cases in those two fonts give 98's return value, rectangle, DT_MODIFYSTRING buffer and uiLengthDrawn, and no two
cases that draw the same text and underlines have different pixels on 98.
Parity round 6 replayed all four fonts offline (`tools/dtreplay.c`: the layout built on the build host with each
font's measured byte widths, k98dtxt [wid], log s98r4; the drawn segments held against the pixel hashes of the 95 run
u95e, whose layout is known). Rules taken from 98 SE's lines: DT_CENTER rounds a negative half down (a line wider than
the rectangle with an odd difference lies one pixel further left: every such case in all four fonts, no even one);
a word-broken centred line consumes the break and the space after it as a left-aligned one does (Arial
"   spaces   around   "); DT_RIGHT keeps a tab that is itself the first unit not fitting for the next line (Arial
and System "Tab\there\tand\tthere" in 60 pixels: "\tand" and "there" - this also settles Arial's
DT_CALCRECT|DT_RIGHT|DT_WORDBREAK line count); DT_EXPANDTABS counts in USER's system font character width (8, the
dialog base unit; tmAveCharWidth is 7) when the stock system font is selected; the underline after a "..." put in
front of a path without a separator moves with the text. With them every MS Sans Serif, Arial, Courier New and System
value (return, rectangle, uiLengthDrawn, DT_MODIFYSTRING buffer) equals 98's but two, and no drawn case contradicts
98's pixels. MS Sans Serif's remaining lines with byte 80h are the font file (95's SSERIFE.FON: 80h is the default
glyph, 3 pixels wide; 98's a euro, 6): replayed with 98's widths they give 98's values.
Parity round 7 settled the three open cases with the lines round 6 added (k98dtxt [rows2], [msw], log s98g; the
replay now covers them too). DT_RIGHT with DT_WORDBREAK consumes the break after a line only when that space fits,
and never the space after a word wider than the rectangle: the space starts the next line, which is empty when the
word after it does not fit behind it. Courier New's "...text for wrapping" in the widened 64 pixels: "text for"
fills the line, an empty line follows, then "wrapping" (98's 9 lines; the space after "a fairly" changes nothing,
as " long" fits); the path in 60 pixels: an empty line after every word wider than the rectangle (Arial and System
6 lines, Courier New 7 - its " name.txt" does not fit either). DT_MODIFYSTRING's end ellipsis does not reach past
the end of the text: where "..." would end beyond the original text, one unit more goes (System "andxthere" in 64
pixels: "andxthe..." fits exactly, 98 writes and draws "andxth..."; "and\tthere" in 60 likewise; MS Sans Serif,
Arial and Courier New keep every exact fit that ends inside the text). With these rules all 17108 replayed A lines
of the four fonts ([dt], [cnt], [ex], [cp], [rows], [rows2], [msw]) give 98 SE's values and drawn lines, and no two
cases that draw the same segments have different pixels on 98 (MS Sans Serif with 98's widths, as above).
`tools/dtfuzz.c` runs random calls twice over different stack contents (hangs, reads of uninitialised memory,
writes beyond count + 4): it found a pre-round-7 read of uninitialised memory - DT_PATH_ELLIPSIS with
DT_END_ELLIPSIS or DT_WORD_ELLIPSIS on a word-broken line without a separator took the line's source end from the
map of the "..." it had put in front, which has no entries (a loop of up to 2^31 steps or a fault); the source end
is now taken before the path ellipsis. 98 SE's answer for these combinations is not measured; k98dtxt [pe7] (new,
last) measures them (values, DT_MODIFYSTRING buffer and drawn rows), and [mc7] (new, last) the DT_MODIFYSTRING end
ellipsis with an explicit count 1-3 units shorter than the string (the "not past the end" rule uses the count given;
the [msw] lines are all count -1). `tools/dtreplay.c` replays both.
Parity round 11 took the [pe7] rules from 98 SE's lines (log s98h, in s98r8; 160 cases: four fonts, four strings,
DT_PATH_ELLIPSIS with DT_END_ELLIPSIS or DT_WORD_ELLIPSIS, with DT_MODIFYSTRING and with DT_RIGHT, two rectangles;
round 10's 95 run u95l differed in 84 of them). A word-broken line without a path separator gets the path "..." in
front only when an end or word ellipsis also cuts it; the source units then go from the end until "..." + the kept
units + "..." fits ("...Supercali..." in 64 pixels of MS Sans Serif, "...Su..." in Courier New); a line no ellipsis
cuts stays as it is (98 drew "verylongwordthat..." clipped, without the "..." round 7 put in front). With a path and
a word ellipsis the last line runs to the end of the text, as with an end ellipsis. DT_MODIFYSTRING writes every
line's ellipsis, not only the first ("andxt...\0\0andxt...\0\0andxt...\0"): each "..." with its terminator, and the
break unit after an ellipsised word-broken line becomes a terminator too; the "..." does not reach past the end of
a word-broken line (System "andxthere" lines: "andxth..."), as it does not reach past the end of the text. With these
rules the replay gives all 160 values (return value, rectangle, DT_MODIFYSTRING buffer) as 98 SE, and every drawing
is confirmed: 94 by a pixel hash of the 95 run that drew the same visible segments, the other 66 by the drawn rows'
extents (glyph bearings taken from the 95 run; for four MS Sans Serif lines of which only two pixel rows lie inside
the rectangle, by where their ascenders stand); the 20132 other replayed lines did not change, and `tools/dtfuzz.c`
ran 900000 random cases without a hang, an uninitialised read or an overwrite (also under ASan/UBSan). Not measured
yet on 95 (next run: k98dtxt [pe7] should equal 98's lines). Not measured on 98 at all: the path ellipsis with
DT_WORDBREAK alone, and these rules without DT_WORDBREAK; they keep round 7's behaviour.
One difference Wine's pixels do not show: Wine 10 leaves the DC's current position at the end of the prefix
underline (a MoveToEx/LineTo); KernelEx's DrawText puts the caller's position back, so a program's next LineTo or
TA_UPDATECP text does not start at the underline (review of round 4; reasoned, not measured - k98dtxt [cp] logs 98's
position after DrawText of prefixed strings). The probe's DrawTextA/W calls with a NULL string run in child processes
(`k98dtxt -c`), so a fault in USER costs one line, not the run.
`tools/tabtest.c` holds the TabbedTextOut layout against Wine's TabbedTextOutW/GetTabbedTextExtentW (round 4: 0 of 180
cases differed; since round 5 the layout follows 98 SE where Wine differs - consecutive tabs, a negative stop the text
does not fit, the default tab width - so those cases now differ from Wine by design).

Parity run s98r2 vs u95c (reviewed in round 4): k98euro's MS Sans Serif line "euro missing (W =unassigned, A 80h
=euro)" on 95 is that font file: 95's SSERIFE.FON has dfDefaultChar 80h (read from both disks for k98uspk, see
USP10), so its glyph 80h is the default glyph and draws exactly like the unassigned U+0378 and like the W euro,
which 95's GDI converts to the default character; 98's SSERIFE.FON has a real glyph there. The "Microsoft Sans
Serif" line is the font mapper's choice described there. The dateW lines: stock 98 SE has no GetDateFormatW
(0, error 120; the reference runs have KernelEx disabled), 95 answers with KernelEx's own, as 98 with KernelEx does;
the A date lines are equal. All machine state or by design - nothing to fix.

**CT_CTYPE3** (`apilibs/kexbases/Kernel32/locale_ctype3.h`). In the NT modes KernelEx's GetStringTypeW and
GetStringTypeExW answer CT_CTYPE3 with SHLWAPI 5.0's GetStringType3ExW (ordinal 35), as on 98 SE; Windows 95 without
Internet Explorer 5 has SHLWAPI 4.70, whose #35 is another function. There KernelEx answers from a table of 301 runs
that `tools/k95ct3gen.py` builds from the Unicode 2.1.9 Character Database (UnicodeData, PropList; licence note
`tools/unicode_LICENCE.txt`; the raw files are not in the repository) by rules: C3_SYMBOL for the categories P, S, Z
and the white-space controls, without the dashes, the compatibility forms of So and the Sk letters that are no spacing
diacritic; C3_HALFWIDTH/C3_FULLWIDTH from the <narrow>/<wide> decompositions (both ends); C3_KATAKANA/C3_HIRAGANA from
the names; C3_IDEOGRAPH for the CJK ideographs. 98's SHLWAPI sets no other bit (no C3_ALPHA, C3_NONSPACING,
C3_DIACRITIC, C3_VOWELMARK, C3_KASHIDA, C3_LEXICAL) for any character, and neither does the table. The rules give
65338 of 98's 65536 answers; the other 198 code units are listed in the generator with the value `verify/k98ct3.c`
measured on 98 SE. They show that 98's table follows Unicode 2.0 rather than 2.1 (no euro sign; U+0E2F and U+3006 as
symbols; U+309B/U+309C full-width, the targets of U+FF9E/U+FF9F in 2.0) and has its own choices (no symbols in
Tibetan and parts of Letterlike Symbols, the ideographic telegraph symbols as symbols, the quotation marks
U+2018/U+2019/U+201C/U+201D full-width, the apostrophes not symbols). With them the table equals 98's log in all 65536
code units (`tools/ct3check.c`, build machine); the build on 95 is still to be measured with `verify/k98ct3.c`.
Unchanged: with SHLWAPI 5.0 installed (on 98/ME, or IE5 on 95) Microsoft's function answers.

**Functions Windows 95 exports only as stubs.** The 95 tables add what 95 does not export; a few functions 95 exports
as "not implemented" stubs (error 120) are real on 98. `lstrcpyW` and `lstrcatW` are now implemented for 95 (and
used for KernelEx's own calls - CommandLineToArgvW, SysLink, LookupAccountSidW): Unicode NSIS installers build
strings with them (Firefox 8's setup failed its version check). Measured with `verify/k98lstr.c`; one deliberate
difference: `lstrcpyW` with a NULL source gives an empty string, where 98 copies whatever it finds at address 0 -
an unbounded copy of unknown length into the caller's buffer, which can overrun it, so it is not copied. KERNEL32
`VirtualUnlock` and `DefineDosDeviceA`, ADVAPI32 `RegNotifyChangeKeyValue` and SHELL32's icon helpers (DuplicateIcon,
ExtractAssociatedIconW/ExA, ExtractVersionResource16W, FreeIconList, InternalExtractIconListA/W) and
`RealShellExecute*` (as 98's SHELL32 4.72 answers them) are implemented too (`apilibs/kexbases/k95/k95_stubs98.c`,
`k95_regnotify.c`, `k95_shell32.c`), with every other function the generated report listed as "not implemented on
95" apart from WININET and the ones below that cannot be done. `verify/k98stub.c` logs every answer of these
(return value, last error, out parameters) and `verify/k98rnot.c` the notification cases, for a line-by-line
comparison of a 98 SE log with a 95 log. On the build machine `tools/k95stubtest.c` and `tools/k95rntest.c` run the
same probes around KernelEx 95's code under wine. Both probes have run on 98 SE and on 95 (round 3); what still
differs is listed with the probes at the end of this file.

**RegNotifyChangeKeyValue** (`k95_regnotify.c`). Windows 98's asks the VMM registry to signal an event; Windows 95's
VMM has no such service. On 95 one watcher thread per process compares each watched key, twice a second, with a
hash of what it held when the call was made - subkey names for REG_NOTIFY_CHANGE_NAME, value names, types and data
for REG_NOTIFY_CHANGE_LAST_SET, every key below with bWatchSubtree (up to 1024 keys per watch) - and sets the
event once when it differs (one notification per call, as on 98). fAsynchronous FALSE waits on an event of its
own, as 98 does. Measured on 98 (`verify/k98rnot.c`) and done the same on 95: a filter with a bit above
REG_NOTIFY_CHANGE_SECURITY gives ERROR_INVALID_PARAMETER (filter 0 is accepted); REG_NOTIFY_CHANGE_LAST_SET signals
on every value write, also one that stores the same data again - 9x keys have no write time, so the hash cannot see
that, and the writes themselves are reported instead: RegSetValueExA/W (kexbases' RegSetValueExA_fix) and
RegSetValueA of the same process on the watched key handle, or into a subkey of a subtree watch's handle; RegCloseKey
of the watched key ends its watches without a signal (98 does not signal), and a key that cannot be read any more
otherwise (deleted) signals its watches and ends them, as NT does (98 not measured). Known limits: a same-data
write through another handle to the same key or by another process is not seen (9x key handles cannot be compared
across handles or processes), and a change can take up to half a second to be signalled. A changed state counts only when two reads in a row
agree: a pass that ran while a subkey was being deleted saw a shifted subkey list and signalled a LAST_SET subtree
watch for an empty subkey's deletion (under wine, `tools/k95rntest.c`; 98 does not signal it). ATTRIBUTES and SECURITY:
9x keys have neither; 98 accepts them and never signals.

**Locale data (LOCALES).** Windows 98 SE's LOCALE.NLS has locales 95 lacks (3009, 3409, 1404, 180C; 042F and 0C1A
are valid too), LCTYPEs 95 lacks (59h/5Ah ISO names, 1006h SYEARMONTH, 1007h/1008h currency names, 100Ah/1011h/1012h code
pages, 1013h) and newer values (Latin American Spanish formats, "a.m."/"p.m.", AM/PM for English UK/Australia,
currency symbols and ISO codes, ...). `verify/k98loc.c` measured every LCID x LCTYPE on stock 98 SE and on 95 (parity
run 1); `tools/k95locgen.py` keeps 98's answers that 95 lacks or gives differently (`k95/k95loctab.h`, measured
answers only), and `k95/k95_locale.c` gives them to KernelEx programs on 95: GetLocaleInfoA (a value the user changed
stays 95's registry answer; LOCALE_RETURN_NUMBER/USE_CP_ACP work on them), KernelEx's GetLocaleInfoW, IsValidLocale
(98's new locales; LCID_INSTALLED as the same-language locale; Serbian Latin 081A refused, as 98 SE does; Korean Johab 0812 too since parity round 12 - 98 SE refused it in every run, 95's own answer for LCID_SUPPORTED changed between boots),
EnumSystemLocalesA (98 SE's order; 400A-500A, 042F, 0C1A added, 081A gone; 1404/3009/3409/180C valid but not listed,
as on 98) and GetNumberFormatA/GetCurrencyFormatA/GetDateFormatA/GetTimeFormatA without a caller's format (numbers and
currency composed with 98's patterns, dates and times with 98's format strings and designators). A host test over
95's logged answers gives 98 SE's values, its supported list and its number/currency lines exactly. Machine-dependent
and left alone: the installed list (98's test machine had the Multilanguage Support, 95u not); LCID_INSTALLED: see
the shared NLS heap below.
The rerun of the child-process probe (logs s98r, Windows 95 u95b with KernelEx off) added 98's answers for
Hungarian 040E, Icelandic 040F, Italian 0410/0810, French Luxembourg 140C and Hebrew 040D (1013h) and
LOCALE_FONTSIGNATURE, now logged whole in hex (Arabic xx01, Hebrew 040D, Chinese Hong Kong 0C04 differ from 95's; the
locales only 98 has get their measured value): 962 answers in all (`tools/k95locgen.py` takes several 98 SE logs and
uses a value only where they agree). A host test of `k95_locale.c` over 95's logged answers gives every value line of
the s98r log for each locale both systems answer, the FONTSIGNATURE bytes included.
**The shared NLS heap (parity round 12).** KERNEL32 of Windows 95 and of 98 SE keeps, for the whole system and
until the next boot, every locale's node (44h bytes), every loaded code page's node and, for a locale with sort
exceptions in its code page file (Danish, Norwegian, Finnish, Swedish, Icelandic, Spanish, German phone book; 98's
CP_1252.NLS also lists 081D and the 20 Latin American Spanish locales), a 1 KB sort table in one heap that is never
freed: 16 KB on 95, 32 KB on 98 SE (the HeapCreate maximum in each KERNEL32). GetLocaleInfoA and the format
functions need the locale's node; IsValidLocale(LCID_INSTALLED) needs the node, the code page and the sort table,
and when not even the node fits it falls back to the `Nls\Locale` / `Nls\AddLocales` registry names (a non-empty
name: installed). `verify/k98loc.c` asks every LCID in ascending order and so fills the heap. What the logs show is
exactly this: from some locale on GetLocaleInfoA answers nothing (ERROR_INVALID_PARAMETER) for every later locale,
and the cut-off moves between boots of the same disk - 98 SE from Japanese 0411 on (s98b to s98r9) but from Hebrew
040D on in s98 (which had loaded the 20 code pages of k98cpt first); 95 from 0412/0413 (u95 to u95l) or from 041E
(u95m). The 1 KB tables of the last locales that still got a node fail (98 SE: Finnish 040B and Icelandic 040F,
after its 21 Spanish tables; in s98 040F had no node and answered 1 from its registry name, and French Monaco 180C,
which has no name, was refused). As the heap is the whole system's, child processes, range runs and Sleep(3000) of
the same boot all saw the same. A model of these allocations (one free size per boot, about 10 KB of 95's 16 KB at
the first k98loc) reproduces the cut-offs and the 040B/040F answers of u95h, u95i and u95m; u95h and u95i ran the
same probe binary and differ only in KernelEx skipping 95's IsValidLocale for 040B (round 8), which left 1 KB more
room and flipped the native (KernelEx off) answers 040B 1->0, 040F 0->1 later in that boot - KernelEx did change
native answers. Fixed (95 only, `k95/k95_locale.c`): KernelEx's IsValidLocale always calls 95's first, and
GetLocaleInfoA lets 95 make the locale's node before answering from its table (nls_touch, last error kept), so
the heap fills as the same calls fill it natively.
Earlier rounds copied this full heap as if it were 98's rule: "98 SE answers nothing for languages from 11h up"
(rounds 4-8, user decision 2026-12-19 to copy strictly) and LCID_INSTALLED 0 for Finnish 040B (round 8) and
Icelandic 040F (round 11). Both are removed: copying a resource failure is not copying a function (like a crash).
98 SE's rule with room in its heap is copied instead: GetLocaleInfoA and the format functions answer for every
locale 95 knows (95's data where `k95loctab.h` has no 98 value - 98's values for languages from 11h up were never
measured, the reference heap being full), and IsValidLocale(LCID_INSTALLED) is 95's own answer, or, where 95 said
no while KernelEx's GetLocaleInfoA gives the locale's ANSI code page - only heap room or the code page can then be
missing - TRUE exactly when that code page's table is installed (`Nls\Codepage` names a file the system folder has).
A locale with 98 values in `k95loctab.h` (languages 01h-10h, the added ones) gets these answers even when 95's heap
had no room for its node. A locale without them (languages from 11h up) keeps 95's answers when 95's heap cannot
hold its node: GetLocaleInfoA nothing (ERROR_INVALID_PARAMETER) and IsValidLocale the registry fallback - 95's own
limit, which every program on that 95 shares (98 SE does the same once its heap is full). Measuring
98 SE with room needs `k98loc heap` as the first program after a fresh boot (new mode; see the probe).
KernelEx itself does not use these answers: its code pages come from GetACP/GetOEMCP and the keyboard layout (95's
own GetLocaleInfoA), the calendar functions and SHLWAPI's decimal separator ask 95's own GetLocaleInfoA, and
KernelEx's GetLocaleInfoW only converts an answer it got. French Monaco 180C (parity round 6): valid and installed on 98 SE with the same 109 answers in
every fresh-boot run of the current probe - s98b, the range runs r01 of s98e and s98f and s98f's main run (main
process, child process and range process each asked IsValidLocale) - and refused only in the very first run (s98,
round-1 probe); `k95loctab.h` is now generated from s98r + s98f, so 180C is one of 98's added locales here (supported,
LCID_INSTALLED as French 040C, its measured values and font signature, French 040C as donor - 98's date, time,
number and currency lines for 180C equal 040C's), not listed by EnumSystemLocalesA, as on 98 SE. LCID_INSTALLED for Finnish 040B and Icelandic 040F: see the shared NLS heap above (no longer a copied 0). Monaco 180C: s98g
(round 7) answers as before, and 95 now gives the same lines.
**Parity round 13.** The fresh-boot runs s98n and s98r10 (the heap probe first, which made the nodes of 040B ... 0401)
logged 98 SE's full answers for locales its earlier main logs had no heap room for. `tools/k95locgen.py` takes such
logs as values-only input (a locale the main logs answered nothing for) and more 95 logs for 95's values (u95n,
KernelEx off): Macedonian 042F now has all 109 of 98's values (the heap log's 'Macedonian'; before, KernelEx accepted
042F and answered nothing), and Dutch, Norwegian, Polish (short date yy-MM-dd, abbreviated names), Russian (currency
digits), Swedish (long date 'den '), Turkish and Serbian Cyrillic get 98's new LCTYPEs and changed values - 1275
answers in all. A host model (95's logged answers + the table) gives every GetLocaleInfoA line of s98n, s98r and s98f.
Serbian Cyrillic 0C1A is in 95's LOCALE.NLS (native 95: all 100 LCTYPEs and the same date, number and currency lines
as 98 SE), so its Russian donor is gone for its data (it had turned its long date, number and currency into Russian
ones); LCID_INSTALLED still goes by Russian's code page 1251. GetDateFormatA puts in 98's day and month names where
95's would differ - every name of a locale only 98 has (95 would use the donor's, Russian with genitive month names,
for 042F; 98 SE writes '<Tuesday>, 29 <February> 2000'), and for a locale 95 has the day and short month names
`k95loctab.h` holds (Bulgarian Thursday, Polish abbreviations); full month names stay 95's (both systems write the
genitive after a day: Polish '29 lutego 2000' while LOCALE_SMONTHNAME2 is 'luty'). The names go in as quoted literal
text and the rest of the format is still 95's, so day numbers, years and genitives see the same pictures; the weekday
is the one 95's own "dddd" picks for the date. 'heap after-all 0418 / 041B' (98 SE 1, 95 0): no heap room for the
node, so IsValidLocale answered from each system's own registry - 98 SE's `Nls\Locale` names Romanian and Slovak,
95's has both empty (0411 0412 0401: empty on both, 0 on both; 0810 0C0C 0416 0421 042D 0436: named on both, 1 on
both). Native 95 answers 0 too; that is the machine's registry, not a function, and stays. Language-neutral LCIDs
(0002 ... 001F): round 12's code-page fallback made IsValidLocale(LCID_INSTALLED) 1 for them on 95 (u95n: 16 "valid
00xx sup 0 inst 1" lines), because 95's GetLocaleInfoA answers a neutral LCID with the language's default locale;
98 SE and native 95 refuse them in every k98loc log, so the fallback now skips sublanguage 0 and language 0.
**Parity round 14 (same-order final run s98z / u95z).** Both systems ran every probe in one order after a fresh boot,
the k98loc heap rows first. Their scan fills the shared NLS heap of both systems, so every later NLS probe of that
boot ran on a full heap: k98cpt on 98 SE fails IsValidCodePage with error 8 (and every other function with 87) for
the 14 code pages nothing had loaded yet (737 775 850 852 855 857 866 869 1257 20866 28591 28592 28595 28597, plus
the 775 and 28597 cases of the edge section) - 57938 lines; 437, 1250-1254 (loaded before: OEM, ANSI and the ANSI
code pages of the locales the scan made installed) are identical, and native 95 (k98cpt_off) fails the same 14.
Against 98 SE with room (s98r10, the old order) 95 with KernelEx is identical but for the version line. KernelEx
keeps answering from its own tables there: a heap that ran out is a resource failure, not 98's function (as for the
locales, round 12), and 95's heap is half of 98's, so failing with 95 would lose code pages long before 98 SE does.
IsValidCodePage now calls 95's own function first for every code page (its answer and error dropped for the ones
KernelEx answers), so a KernelEx program makes the same code page nodes in that heap as natively (as nls_touch
does for locales). In k98loc (main and range rows) every line that differs, beside the W lines stock 98 lacks and
the registry / NLS file lines (machine data), is heap state: locale blocks whose locale had no node on 98 SE (040C
080C 0810 0C0C 100C 140C 0410 040D 040E 500A: no answers) or on 95 (the Latin American Spanish xx0A, 2409, 2809,
2C09: only `k95loctab.h`'s values, or not valid at all), 180C and 081A (no node and no registry name on 98 SE), and
LCID_INSTALLED from each machine's registry names (0418 041A-041C 0422-0427, as 'heap after-all 0418' in round 13).
None of these lines can be compared after the heap rows, so the parity test script now runs the
heap rows only on request, as the first program of a boot of their own, and the main run keeps the order in which
k98cpt matched (k98cpt with room, then k98loc filling the heap the same way on both systems).
The W format
functions and EnumSystemLocalesW are served by MSLU from 95's data. The k98loc log of 95 with KernelEx has 12706 lines
against 98's 6839 because KernelEx's GetLocaleInfoW answers on 95 (5924 W lines, one per A line), while stock 98 SE
has no GetLocaleInfoW (0 W lines); the A lines differ only as described here.

**ExpandEnvironmentStringsA with no buffer.** Windows 98 answers a NULL buffer with the size the result needs
(whatever nSize says); Windows 95 fails with ERROR_INVALID_PARAMETER, so MSLU's ExpandEnvironmentStringsW failed too
and Firefox 8 did not add its folder to PATH. On 95 the size is asked with an empty buffer, which 95 already answers
as 98. `verify/k98env.c` (both functions, sizes 0 to result+2, unknown variables, lone and doubled '%') gives 98's
log on 95. A NULL source: 98 expands whatever lies at linear address 0 (12, ERROR_ENVVAR_NOT_FOUND on the 98 SE test
machine); 95 refused it with ERROR_INVALID_PARAMETER. Since the function writes at most nSize bytes this is harmless,
so on 95 the string at address 0 is now expanded too (read under an exception guard; 95's answer stays if the page is
not readable). Parity run 1: 98 SE answered 12 (ERROR_ENVVAR_NOT_FOUND) - bytes of the real-mode interrupt table, so
machine-dependent -, while 95 with this build still answered 0/ERROR_INVALID_PARAMETER: the read of address 0 faults
on 95 (the guard takes 95's answer). 98's value cannot be had there; it stays 95's.
ExpandEnvironmentStringsW (parity round 5): MSLU calls the system's ExpandEnvironmentStringsA directly, not
KernelEx's, so the fix above did not reach it - u95d: W "NULL size 0" gave the A rows' sizes, W "NULL size 100" 0 with
ERROR_INVALID_PARAMETER (95's A refusing a NULL buffer with a size). KernelEx's ExpandEnvironmentStringsW
(`kexbasen/kernel32/unikernel32.c`) now passes a NULL buffer with size 0 on 95, so the size query gets the answer 98's
A gives through MSLU on 98 (KernelEx's W on 98 is the same MSLU forward; the arguments are passed unchanged there).
The reference log's W lines (ERROR_CALL_NOT_IMPLEMENTED) are stock 98 SE's stub - KernelEx was off for the probe on
98, while it serves the W function on 98 as on 95.

**Unloading order (FreeLibrary).** When FreeLibrary unloads a DLL, Windows 98 SE calls its DLL_PROCESS_DETACH while
the DLLs it imports still hold its references and detaches them after it. Windows 95 drops those references first,
so a balanced LoadLibrary/FreeLibrary pair in the DLL's own detach code unloads one of its imports right there
(`verify/k98fl.c`: on 95 the imported DLL's detach ran inside the importer's). MDAC 2.8's setup crashed on 95 so
(invalid page fault in MSADO15.DLL, also with KernelEx turned off for DASETUP): MSADO15's C runtime exit handlers
call MSDART.DLL, which 95 had already detached; 98 frees the same DLL cleanly. On 95 KernelEx's FreeLibrary and
FreeLibraryAndExitThread give every module of the freed DLL's import closure one more reference before Windows
frees it and drop them afterwards, importers first - 98's order. `verify/k98fl.c` now writes 98's log on 95, and
MDAC 2.8 installs ("Setup was Successful"). When the DLL stays loaded the extra references only come and go.
While a process is ending (KERNEL32 95 marks that in the process's record) FreeLibrary is 95's own: KERNEL32 then
detaches every DLL in turn, and an extra reference on one that already had its DLL_PROCESS_DETACH started it again with
its old data. SECUR32.DLL frees its security packages there; MSVCRT40.DLL, which MSNSSPC.DLL imports, faulted at the end
of processes that had used them.

**Static TLS in a DLL loaded at run time.** Windows 98 SE ignores the TLS directory of a DLL loaded with LoadLibrary:
its index variable is not written, no TLS callback runs, and the load succeeds (MSVC's `__declspec(thread)`; Firefox
8's xul.dll has such a directory). Windows 95 sets up TLS only for the modules present at process start and fails
any later load of a DLL with a TLS directory (ERROR_DLL_INIT_FAILED). `vxd/patch_kernel32.cpp` (`tls_dynamic_dll`,
95 only) makes its TLS helper succeed without doing anything for such a module, as 98 does; the EXE and the DLLs
loaded with it keep 95's own TLS. Measured with `verify/k98tls.c` and its test DLL `verify/k98tlsd.c`: Windows 95
with KernelEx now writes 98's log line for line.

Write watching (VirtualAlloc `MEM_WRITE_WATCH`, GetWriteWatch, ResetWriteWatch; `apilibs/kexbases/k95/k95_kernel32.c`
and `vxd/ww95.cpp`). Windows 98 SE reports exactly the pages that were written - by the program, by
WriteProcessMemory from the same and from another process, by buffered and unbuffered ReadFile and by KERNEL32
(GetModuleFileNameA, lstrcpyA) - and clears them on a reset (`verify/k98ww.c`). That is what the processor's page
table Dirty bit records: any write through the page's entry sets it, from ring 3 or ring 0. A write-protect scheme
cannot do it: Windows 9x runs with CR0.WP clear, so ring-0 writers would go unseen, and ReadFile into a read-only
page fails with error 57 on both systems (the `[probes]` lines of k98ww). Windows 95's VirtualAlloc does not know
the flag, so kexbases reserves without it, remembers the region and asks the VxD:
- **lock** - the committed pages of a watched region (at VirtualAlloc, and when pages are committed into a watched
  reservation later) are locked with `_LinPageLock`, so the pager never takes them out and back (a page that is
  paged in gets a fresh, clean entry), and their Dirty bit is cleared;
- **harvest** - GetWriteWatch and ResetWriteWatch first read and clear the Dirty bits of the locked pages
  (`lock btr` with interrupts disabled, then `invlpg`, a 486 instruction) and OR them into the region's "written"
  bitmap in kexbases; the answer and the reset work on that bitmap, so a reset with a small array resets only the
  pages it reported, as on 98;
- **unlock** - on decommit (98: the page drops out, and recommitted it starts clean), release and process exit
  (kexbases' DLL_PROCESS_DETACH) the VxD sets the Dirty bit again and unlocks the page: the pager then treats it
  as changed, as if it had never been watched.

The Dirty bit is the pager's too ("changed since the swap file copy"); the VxD only ever clears it on pages it
holds locked (it keeps the physical frame number and the linear page number of each, and harvests or unlocks a page
only when its present frame is in the table for that same page number; kexbases names in every harvest and unlock
only the pages it locked, so a frame left behind by a process that ended without unlocking is never touched when it
is reused for another page), and gives it back before unlocking, so the pager never loses a change.

Processes ended by TerminateProcess. Windows 95 has no DESTROY_PROCESS message and such a process gets no
DLL_PROCESS_DETACH, so its locks stay in the VxD's table. Measured on 95 under KVM (k98ww round 4, before the
change below): a child that calls TerminateProcess leaves its 16 pages counted ("locked now" +16), the VMM still
hands those physical frames to other processes' pages, and in a later process never-written pages were reported as
written: with 16 entries leaked (the `page` run) a run of 16 contiguous pages in each of the [1 MB], [1 MB
top-down] and [4 MB] regions and 7 in the paging region; with 32 leaked (a second run without restart) only 1 page,
in the [4 MB] region - how many show up depends on which frames the VMM happens to reuse, never more than were
leaked. Read from the code: kexbases counts a page the VxD did not lock as written on every call, and the VxD
refused a lock when the page's frame was already in its table (the other refusals - cap reached, `_LinPageLock`
failing, entry not present - do not fit: at most 52 of 4096 pages were locked, and no region ever showed more such
pages than were leaked); the new `taken over` count below
is there to confirm it on 95. Now a frame that is already in the table when a newly committed watched page is locked is taken over:
the entry is given the new page number, the count and the cap do not change, the new page's Dirty bit is cleared
as for any lock. Reasoned, not measured: the frame can only be there because its old page is gone (private memory
from 95's VirtualAlloc is not shared between private pages and there is no copy-on-write below 2 GB), so the old
lock belonged to a context that no longer exists; should that ever be wrong, the old owner's harvest and unlock no
longer match its page number, so it sees "written" and keeps its page locked - the superset, and no Dirty bit is
lost. `verify/k98ww.c` now runs its size sections a second time after the TerminateProcess child ("again after the
TerminateProcess child: ...", whose VAL lines must equal the first pass's) and prints how many entries the VxD took
over in that pass (`taken over from ended owners`, a 4th field of the INFO answer; a 12-byte caller still gets the
old 3 fields). Not yet measured on 95 with this VxD: that the second pass's VAL lines now equal 98's; whether the
VMM's lock count of a taken-over frame carries the dead process's lock (then the page would stay locked after its
new owner unlocks it - harmless for the answers, and the second pass's `VirtualFree(release)` VAL lines would show a
refused release). Entries of ended processes whose frames are never reused by a watched page still count against
the cap until the system restarts. Windows 95 gives a VxD no documented per-process end message; the thread messages
(Create_Thread ... Destroy_Thread, which SSE95.VXD uses) and a hook on the VMM's `_ContextDestroy` service (ordinal
292, below `_PageModifyPermissions` 307 that the VxD already hooks on 95) are candidates to drop a dead process's
entries, but mapping a thread or a context handle to the entries needs owner data the VxD does not have, and none
of it has been tried. Up to 16 MB (4096 pages, `WW95_MAX_PAGES` in `vxd/ww95.cpp`) are locked for all
processes together. A committed page of a watched region that is not locked - beyond that cap, committed by a module
KernelEx does not serve, or on a system where the VxD's page table access is refused (below) - counts as written on
every call and is never reset: the safe superset, which a garbage collector survives (it only rescans more).

The VxD reaches the page tables through the page directory's mapping of itself (entry 3FEh: page table entries at
FF800000h, page directory at FFBFE000h), which the DDK does not document; every request first proves it in the
calling process (the documented `_CopyPageTable` must show FFBFE000h mapped to the physical page in CR3, entry 3FEh
must hold that page, and the entry of the first requested page must equal `_CopyPageTable`'s), else it is refused and
kexbases falls back to the superset for the whole process. Only Windows 95 answers the request (98/ME: refused, and
kexbases' functions are 95-only).

The answers to arguments follow 98's (k98ww `[arguments]`): no SetLastError on any path; a NULL lpdwCount, or a NULL
array with a nonzero count, returns 87 (ERROR_INVALID_PARAMETER) as the result; a base in free memory or below
4 MB, or a range past 7FFFFFFFh, returns -1 and writes nothing; a base in the shared arena (KERNEL32) returns 0 with
no pages; NULL lpdwGranularity is allowed; only flag bit 0 (reset) matters; an array that cannot be written (address
10h) is not written (98 also returns 0 and the count - 95's old code faulted); ResetWriteWatch resets and then
returns -1 when the last byte of the range is in free memory (98's "ResetWriteWatch past the end"; GetWriteWatch
over the same tail succeeds on 98).

Limits, not yet measured on 95 (k98ww reports them): writes that do not go through the page's own page table entry
(a ring-0 alias mapping, bus-master DMA) are seen only if Windows marks the page dirty afterwards, as it must for the
pager anyway; a page made PAGE_NOACCESS (entry not present) counts as written, and if its region is released or decommitted in
that state the VxD cannot reach its entry, so it keeps the lock rather than unlock a page whose Dirty bit it cannot
give back (k98ww's PAGE_NOACCESS probe lines show what 95 does); two threads committing the same page
at the same moment, one writing before the other's commit returns, can lose that write; for processes ended by
TerminateProcess see above (k98ww's `[probes: watched memory left allocated ...]` lines show the count).

Not possible on 95:
- **GetFiberData after a USER/GDI call** - fibers themselves work (`apilibs/kexbases/k95/k95_fiber.c`, section "Fibers"
  below); this inline macro reads TIB+10h, which Windows 95 also uses.
- **AlignRects** (USER32) - implemented (`apilibs/kexbases/k95/k95_alignrects.c`). 98's export is a flat thunk
  into 16-bit USER.EXE code that has no exported name there; Windows 95's USER32 has no such thunk and its USER.EXE
  exports nothing of that kind (unlike DRAWMENUBARTEMP), so there is no Microsoft function on 95 to call. Wine
  (`dlls/user32/misc.c`) and ReactOS (`win32ss/user/user32/misc/stubs.c`) only have stubs returning FALSE, and no
  public source documents the rules, so they are derived only from 98's answers (98's USER.EXE code was not looked
  at). Measured on 98 SE with `verify/k98alr.c` (4816 calls, log of round 4) and rebuilt from that log:
  - arguments: count 0 -> FALSE; rects NULL or 0x10 -> TRUE, nothing done; a buffer not writable for count
    rectangles (read-only, count 3 or 1000 on 2 rectangles at the end of committed memory) and counts 80000000h /
    FFFFFFFFh -> FALSE, nothing written. The last error is never changed (the old code set 87 - wrong). The primary
    index is ignored (every index, also 2, 3 and FFFFFFFFh on 2 rectangles, gives the same answer); only flags bits
    0..2 count (bit 2 is not ignored: 98 answers 696,96 with flags 4 and keeps 700,100 with flags 5).
  - coordinates are cut to 16 bits on the way in and out (40000 -> -25536); at the end everything is moved so that
    rectangle 0 starts at 0,0, with every flag (the old code kept the input origin and never moved "the primary").
  - bit 0 clear (grid): left/top to the nearest multiple of 8 counted from 0 (halfway goes down, also below 0),
    width/height cut down to a multiple of 8 (641 x 479 -> 640 x 472), rectangle 0 included; while the grid is on,
    the arranging compares centers in grid units ((a / 8 + b / 8) / 2, rounded down), which decides near ties.
  - bit 1 clear: overlaps are removed, then (bit 2 clear) gaps are closed. Overlaps: repeatedly the first
    overlapping pair in index order; "deep" (one center inside the other) goes along the axis where the centers
    lie further apart, otherwise along the axis with the smaller move (ties: horizontal); the side is where its
    center lies (level: away from the center of the bounding box of all rectangles); the rectangle whose center is
    further from that bounding-box center along the push axis moves (tie: the later one). Gaps: start with the
    rectangle whose center is nearest the bounding-box center, then add the others one at a time - of the pairs
    (placed, not placed) that do not overlap, touching first, then facing (x or y ranges overlap), then diagonal,
    smallest x gap + y gap first, ties by placing order then index - and the new one alone moves next to the
    placed one (diagonally into the corner when both axes have a gap). Overlaps in the gap step (added 2026-12-14
    from the two layouts the earlier rules got wrong): a placed rectangle that was moved onto one not yet placed
    forms a pair of the "diagonal" kind with gap 0, and the new one goes to the right of the placed one with its y
    kept (C4081: rectangle 1 moves up onto rectangle 2, which 98 then puts right of 1, not into the corner of 3);
    and a move that would leave the moved rectangle deep in another one (overlap with one center inside the other,
    the test of the overlap step; a plain overlap does not count) is skipped for the next pair (C4785: closing
    rectangle 2 onto 3 would cover rectangle 0, not yet placed, so 98 places 1 and 0 first and then closes 2 onto
    0; only a deep overlap with a rectangle not yet placed is measured - that placed ones and touching pairs, which
    do not move, are checked too is this code's choice). Other overlaps a move leaves are
    kept; 98 itself leaves one in a generated layout (C3762), and so does this code.
  Result: `verify/k98alr.c` built with `-DK98ALR_LOCAL` around this code (clang++ for i686, run under wine) gives
  98's log for all 4816 case lines (fresh 98 SE log of the current probe, 2026-12-14; the `[arguments]` lines are
  the same too); against the earlier rules exactly the 16 lines of C4081.. and C4785.. changed, none of the others.
  The two overlap rules rest on one layout each (every primary, flags 0 and 1) and are reasoned from those
  answers: another rule giving the same answers would fit too (for C4785, skipping deep pairs and afterwards
  pushing the older rectangle out of the new one does), and not measured are the side an overlapping rectangle
  takes when it lies further right than the placed one (C4081 has it on the left) and what 98 does when every move
  would leave a deep overlap (here the first move is made). Still this code's choice, not measured: halving of negative center sums (rounding
  down and truncating both give 98's log), which pointers below 64 KB mean "nothing done" (NULL and 0x10 measured),
  the largest count 98 arranges (8 measured; here more than 64 rectangles are only put on the grid and moved to the
  origin), intermediate values beyond 16 bits while arranging, and a loop limit for pushing (this code needs at most
  5 pushes on the log's layouts; how many 98 makes is not measured). The 95 log of the old code (round 4) differed in 3300 lines;
  measured on 95 + KernelEx with the code before the overlap rules (2026-12-14): only those 16 lines differed, a
  log identical to that code's under wine. The code with the overlap rules has not run on 95 yet.
- **ImageList_SetFlags** (COMCTL32 5.80) - changing the colour depth of an existing image list means rebuilding
  COMCTL32 4.70's internal bitmaps behind the same HIMAGELIST, whose layout is private to that version. As with
  4.70's missing W messages, a program that needs it needs Microsoft's COMCTL32 update on 95. Failing stub.
- **SHELL32 ExtractIconResInfoA/W** - Windows 95's SHELL32 4.00 exports them as "not implemented" stubs; 98's
  SHELL32 4.72 has 32-bit code for them. Measured on 98 (`verify/k98stub.c`): one call each answers 0 with error 120
  and leaves the size and handle untouched - the same as 95's stubs, so they stay 95's own. (ExtractVersionResource16W,
  the third of these, fails on 98 because its CreateFileW is 98 KERNEL32's stub; KernelEx 95 now answers that.)
  Only that one failing call has been measured; `verify/k98stub.c` now also calls them with valid inputs (SHELL32.DLL
  index 0 and 3, EXPLORER.EXE, a 16-bit USER.EXE, PROGMAN.EXE, an .ico, a missing file, a NULL size pointer, NULL
  and a module handle). Parity run 2: 98 SE answers all 17 of them 0 with error 120 and leaves the size and handle
  untouched, as 95's stubs do (inventory items EXTRICON, EXTRICON-CORR: no difference).
- **SHELL32 ExtractAssociatedIconA's last error** - for a .txt file 95's own SHELL32 4.00 function leaves 126
  (ERROR_MOD_NOT_FOUND) where 98 SE leaves 87, with the same icon and outputs. The function is 95's own; a K95API
  wrapper would reach only the programs KernelEx runs, but it needs a rule, and parity run 2 gives none: of the
  eight added cases (.bmp, an extension without association, .ini, SHELL32.DLL with a valid and an invalid index,
  missing .txt and .exe) all answer alike on both systems, only .txt differs - although .ini's class has the same
  kind of DefaultIcon (a relative "shell32.dll,-151"). Which call inside either SHELL32 sets the error is not
  traced. Left as 95's (inventory item ASSOCICON); the error after a successful call is not documented.
- a few internal USER/GDI functions stay failing stubs, as do device features without drivers (HID devices,
  ACPI power states). The generated `k95_apilist.c` lists every function and what it is.

**Monitors, metrics, wheel, power and input** (`common/k95imp.c`, `apilibs/kexbases/k95/k95_user32.c`,
`k95_kernel32.c`, `User32/SystemParametersInfo_fix.c`; 2026-12-18). All of this reaches only programs KernelEx
resolves (its API tables); KernelEx's own DLLs, DOS programs and 16-bit programs never see it. Each point has a
probe that decides it (`verify/k98mon.c`, `k98u32n.c`, `k98stes.c`, `k98win2.c`); the parity run of 2026-12-19
measured them on stock 98 SE and on 95 - what it showed is marked below, the rest is still reasoned:
- GetSystemMetrics 75-81 (replaced for programs on 95 - the one Windows 95 function changed here, and only for the
  indices where 95's own answer is 0): SM_XVIRTUALSCREEN/SM_YVIRTUALSCREEN 0, SM_CXVIRTUALSCREEN/SM_CYVIRTUALSCREEN
  the screen size, SM_CMONITORS 1, SM_SAMEDISPLAYFORMAT TRUE (multimon.h's values for one display; before, a
  multimon.h-built program found KernelEx's monitor functions and then 0 monitors), SM_MOUSEWHEELPRESENT from
  IntelliPoint's wheel window ("MouseZ"/"Magellan MSWHEEL", the public zmouse.h interface), else 0.
- SPI_GETWHEELSCROLLLINES / SPI_SETWHEELSCROLLLINES, which 95's USER refuses: the value set this session, else
  HKCU\Control Panel\Desktop\WheelScrollLines, else IntelliPoint's MSH_SCROLL_LINES_MSG answer, else 3; a set
  writes that value with SPIF_UPDATEINIFILE. ANSI only (SystemParametersInfoW goes through KernelEx's Unicode layer;
  the probe shows whether it arrives).
- GetMonitorInfoA's szDevice is `\\.\Display1`, the name EnumDisplayDevicesA gives (was "DISPLAY");
  EnumDisplaySettingsExA and ChangeDisplaySettingsExA take NULL or `\\.\Display1` (any case) and refuse other names
  (ChangeDisplaySettingsExA also a non-NULL hwnd, DISP_CHANGE_BADPARAM).
  Parity run 2026-12-19 (`k98mon` on stock 98 SE and on 95 with Microsoft's updates; fixed to 98's answers):
  MonitorFromWindow of a handle that is not a window gives NULL with every flag; GetMonitorInfoA's failures leave
  the last error alone (was 87); EnumDisplayDevicesA gives the adapter and, below `\\.\DISPLAY1`, its monitor
  (`<name>\Monitor1`) as the configuration manager has them - the present device of class Display / Monitor
  (HKEY_DYN_DATA\Config Manager\Enum), DeviceID its Enum key, DeviceKey `System\CurrentControlSet\Services\Class\`
  + its Driver, DeviceString its FriendlyName else its driver's DriverDesc, StateFlags 15h (VGA compatible too); with
  cb 420 DeviceID/DeviceKey are left out and the call succeeds, as on 98. ENUM_CURRENT_SETTINGS /
  ENUM_REGISTRY_SETTINGS never reach 95's EnumDisplaySettingsA, which answered them TRUE with garbage
  ("0x15829x16248"): the mode in use with fields 001C0020h (001E0020h for the registry settings: DM_LOGPIXELS, with
  dmLogPixels the screen's LOGPIXELSY - 98's value is not measured yet, `k98mon` now prints it; round 2 set
  DM_DISPLAYFLAGS by mistake, 003C0020h in the parity run of 2026-12-19), no frequency, as
  98; listed modes carry DM_POSITION too; EnumDisplaySettingsA itself now takes `\\.\Display1` (95's refuses any
  name). SPI_GETWHEELSCROLLLINES with a NULL buffer is TRUE (98) instead of error 87. GetSysColor 25 is 180,180,180
  with a brush (95: 0, no brush) and 26's default 0,0,255 (98 SE without a Colors key; was 0,0,128).
  Differences that stay: GetVersion (intended: the default mode keeps reporting Windows 95), SM_MOUSEPRESENT 75 on 98 against 1 (the same
  in all three 98 SE runs; it is the mouse driver's value: USER answers the msExists byte of MOUSE.DRV's Inquire, and
  98's MOUSE.DRV sets it to 1 and then to whatever its VMOUSE call (service 5) returns in BL, while 95's MOUSE.DRV
  has no such call - a driver value, not copied; programs test it for nonzero), SM_MOUSEWHEELPRESENT 1 on 98 (98's
  mouse driver reads QEMU's wheel; 95's does not, so 0 is right there), the device IDs and names, which are what each configuration manager stored (parity run 2026-12-19: 95's PCI
  enumerator writes `PCI\VEN_1234&DEV_1111\BUS_00&DEV_02&FUNC_00` without 98's SUBSYS/REV part, the adapter's
  driver is Display\0001 there and 0002 on 98, and 95's monitor has no FriendlyName, so its driver's DriverDesc
  "Plug and Play Monitor" is given where 98 has "QEMU Monitor" - machine state), SystemParametersInfoW
  (stub on stock 98; KernelEx's Unicode layer answers it on 98 too).
- SetThreadExecutionState (was: always ES_CONTINUOUS, no effect): a state per thread, as measured on 98 SE
  (`k98stes seq`): only calls with ES_CONTINUOUS change it, keeping their ES_SYSTEM_REQUIRED / ES_DISPLAY_REQUIRED
  bits (ES_USER_PRESENT and unknown bits dropped, nothing refused); every call returns ES_CONTINUOUS | the kept
  bits (was: the last flags, and 0 for unknown bits); while a live thread holds ES_DISPLAY_REQUIRED continuously, a
  helper thread re-sets the screen saver's own "active" value every 20 s (no ini write, no broadcast), which restarts
  USER's screen-saver countdown (measured, `k98stes hold 150` on 95: no saver in 150 s with a 60 s timeout).
  ES_SYSTEM_REQUIRED alone does not hold the saver: 98 SE starts it as without the call (`k98stes sys`/`none`: at
  65 s both); round 4 held it for ES_SYSTEM_REQUIRED too (95 never started it) - fixed. In `none` mode 95's own saver
  started at 60 s in one run and at 120 s in the next (98: 65 s both times) with no SetThreadExecutionState call:
  that is 95 USER's own countdown, left as it is. Not done: APM idle suspend and monitor power-down timers (95's
  VPOWERD offers programs no busy request).
- SPI_GETSCREENSAVERRUNNING (114), which 95's USER fails: TRUE and 1 while a visible top-level window of class
  `WindowsScreenSaverClass` (the screen-saver library's, used by 95's and 98's savers) exists, else 0 (measured,
  `k98stes none`/`sys`: 98 answers 0 until its saver window appears and 1 while it is up). Known difference: 98's
  answer is USER's own flag - with a saver window left over from an earlier start, after SPI_SETSCREENSAVETIMEOUT /
  ACTIVE calls, 98 answered 0 until its idle countdown ran out again; here such a window answers 1. A saver with its
  own window class is not seen. NULL pvParam: TRUE, nothing written, as 98's other GETs (not measured for 114; `k98stes
  seq` now logs it).
- GetMouseMovePoints and the four OnNow thunks of 98's USER32 (HasSystemSleepStarted, UserIsSystemResumeAutomatic,
  UserSetDeviceHoldState, UserTickleTimer; argument counts from 98's export entries) are now in the tables: 95's
  USER keeps no mouse history, so GetMouseMovePoints (and KernelEx's GetMouseMovePointsEx, which calls it) answers
  -1, as 98 SE does for a point not in its history; a wrong cbSize or any resolution but GMMP_USE_DISPLAY_POINTS
  returns 87 as the value; the last error is never changed (measured, `k98u32n`). HasSystemSleepStarted and
  UserIsSystemResumeAutomatic answer 0, as 98 SE. UserSetDeviceHoldState answers 5863 (parity round 6): 98 SE gave
  5863 for (0, 0) and (0, 1) in two fresh boots (s98, s98f), again after Sleep(1000), from a 4 KB deeper stack and on
  a new thread - repeatable, so copied (other arguments not measured; the same value). UserTickleTimer stays 0: on
  98 SE its arguments 0 and 1 answer a millisecond clock (16120/16124 in one boot, 30181/30186 in another, 1010 more
  after Sleep(1000), 0 and 1 the same a moment apart; 2 and 3 answer 0) - not a constant. Parity round 7: the
  "clock:" lines of s98g (one boot) give GetTickCount minus exactly 131072 (20000h) twice, 0.9 s apart, +501 over
  Sleep(500), not reset by a mouse move or a Shift press (not an idle timer); UserSetDeviceHoldState was 5863 again
  (third fresh boot). Whether the offset is 131072 in every boot and what 98 answers below that uptime is one boot
  short of proof, so UserTickleTimer keeps 0 until a second boot's appended "clock: GetTickCount" line shows it; `k98u32n` now prints "clock:" lines (appended: the value against GetTickCount, across Sleep(500), a
  synthetic mouse move and a Shift press) so a 98 SE run can tell whether it is the idle time or another clock.
  Parity round 11: the second boot (s98h) gave GetTickCount - 131072 again, but both boots ran the probe at an
  uptime between 131072 and 196607 ms, where that and the low 16 bits of GetTickCount are the same number (every
  98 value seen, 16120 to 37670, is below 65536). The probe now appends a "clock late:" line past 200000 ms of
  uptime, which tells the two apart; UserTickleTimer keeps 0 until that line is measured on 98 SE.
  Parity round 14: s98z ran the probe at an uptime of 231235 ms and UserTickleTimer(0) and (1) gave 34627 =
  GetTickCount - 196608, the low 16 bits of GetTickCount (every "clock:" line of that run too). UserTickleTimer(0)
  and (1) now answer GetTickCount's low word, 2 and 3 answer 0 as measured, other arguments 0 (not measured).
- RealChildWindowFromPoint passes over children whose WM_NCHITTEST is HTTRANSPARENT (group boxes) except static
  controls, as documented (was ChildWindowFromPointEx), and with nothing below gives the group box itself (98 SE,
  `k98win2`; was the parent); GetWindowInfo's WS_ACTIVECAPTION follows the foreground window (GetActiveWindow also
  names a background thread's window), cbSize 0 and bad handles fail without an error code (98). Measured on 98 SE
  and now the same: SendInput's argument failures (count 0, NULL, wrong cbSize) and an unknown input type return 0
  without an error code; TrackMouseEvent fails a wrong cbSize, leaves the caller's structure alone (COMCTL32's
  emulation wrote 400 over HOVER_DEFAULT) and never leaves COMCTL32's error 127 behind; GetWindowModuleFileNameA
  finds another process's module with ToolHelp (the taskbar gives EXPLORER.EXE, was the caller's own EXE), counts the
  terminating zero as 98 does, gives the desktop `<system>\user.exe`, and fails a bad handle without an error code.
  TME_QUERY answers the calling thread's tracking, as 98 SE does whatever hwndTrack holds (`k98win2`: after TME_LEAVE
  of the probe's window, a query with hwndTrack NULL gives TME_LEAVE, that window, hover 0). COMCTL32's emulation
  (5.81 on the measured 95, read from its code) keeps the tracking per window and its query only looks at the window
  in hwndTrack, so with NULL it answered "nothing tracked" (parity run 2026-12-19, cursor inside the window); now the
  thread's windows are asked in turn (hwndTrack, the window under the cursor and its parents, then all of the
  thread's windows) and the first one COMCTL32 tracks is the answer. Not measured: which window 98 reports when a
  thread tracks several (COMCTL32 allows one per window, 98 one per thread).
- Not changed, and why: WM_MOUSEWHEEL is not produced (95's mouse driver does not read the wheel; with IntelliPoint
  95 programs get MSH_MOUSEWHEEL, and turning it into WM_MOUSEWHEEL needs a message hook in every GUI thread of a
  KernelEx program; 95's own controls would still not scroll). GetAltTabInfo still fails (95's Alt+Tab window is
  16-bit USER's, its layout is not known without reading USER.EXE's code; needs the 98 log first). Menu background
  brushes, cyMax scrolling and the other MNS_ styles (would mean patching 16-bit USER's menu painting, per process).
  The remaining traces of the message-only window emulation (GetWindow walks, GetWindowInfo style, CREATESTRUCT
  style, the property): hooking GetWindow/GetTopWindow is possible for KernelEx programs, the CREATESTRUCT needs a
  WM_NCCREATE rewrite - not done in this round. AnimateWindow effects, FlashWindowEx counts, GetCursorInfo's show
  state and InSendMessageEx's ISMEX_NOTIFY/CALLBACK/REPLIED are as before (`k98win2.c` records 98's answers).
**Window events (WinEvents): Microsoft's Active Accessibility 1.2.3.** SetWinEventHook, UnhookWinEvent and NotifyWinEvent
need a USER that raises the events. Microsoft's free Active Accessibility 1.2.3 redistributable (`msaardk.exe`, 1999)
puts USER 4.01.0971 and GDI 4.01.0970 for Windows 95 in place, which do (it keeps the old files in `SYSTEM\MSAABAK`, needs
a restart and leaves newer files alone). KernelEx 95 does not contain it; the setup's checklist names it. Nothing in
KernelEx has to be switched: the fill-ins of functions the installed USER32 exports are dropped. Without the package
SetWinEventHook fails as before. `verify/k98wev.c` on 98 SE and on 95 with the package: the same events and
error answers, except that a menu's opening gives its show and focus events in another order and one of the desktop's own
is missing, and that a few events of other programs (task bar, Program Manager) come in another order or not at all.
SendInput stays KernelEx's own also with the package: after a KEYEVENTF_SCANCODE key from the package's SendInput, sent by a
console program that also has a window, the console window stays open when the program has ended (also without KernelEx),
and Windows waits for it at shutdown; on 98 SE it closes.
Known problem of the package with SoftGPU 0.8.2025.53: PC Wizard 2010 crashes in SoftGPU's `MESA3D.DLL` while it looks at the
video card, also with KernelEx switched off for it; without the package it does not. Ordinary OpenGL windows work with both.

**The window information functions** (`verify/k98usr2.c`: GetGUIThreadInfo, GetWindowInfo, GetTitleBarInfo,
GetScrollBarInfo, GetMenuBarInfo, GetComboBoxInfo, GetListBoxInfo, GetCursorInfo, GetAltTabInfo, GetAncestor,
RealGetWindowClass, GetWindowModuleFileNameA, RealChildWindowFromPoint). With Active Accessibility 1.2.3 every line on 95 is
98 SE's. Without it KernelEx's own functions answer; corrected to 98's: no last error on failure; GetGUIThreadInfo's focus,
capture, menu and caret, also of another thread in front, and failure for an unknown thread; the thumb (at least half a
button) and page states of GetScrollBarInfo; GetTitleBarInfo without a caption; GetAncestor of the desktop;
RealGetWindowClass leaving the buffer alone for a bad window. Still different without the package, because 95 does not
tell: whether the pointer or caret is hidden, the size of a program's own caret (taken as the font's height), the disabled
arrows of a window's scroll bar. Not copied: 98's chance thumb positions in a bar too short for one, its fault in
GetScrollBarInfo for a window that never had the bar, and the entry its GetMenuBarInfo(OBJID_CLIENT) seems to add to a list box.

**Rebar bands of Internet Explorer 4's size on COMCTL32 4.70** (`apilibs/kexbases/k95/k95_rebar.c`). REBARBANDINFO
grew with COMCTL32 4.71 (cyChild, cyMaxChild, cyIntegral, cxIdeal, lParam, cxHeader after wID): a program built
with `_WIN32_IE >= 0x400` sends cbSize 50h (Vista headers 64h); Windows 95's COMCTL32 4.70 knows 38h and refuses
more, and it has only Internet Explorer 3's RB_GETBANDINFO (WM_USER+5), not RB_GETBANDINFOA/W (+29/+28). MFC 7.1
inserts its bands with the IE4 size, so FileZilla 2.2.22 never got its main window on plain 95. While the COMCTL32
in the process is older than 4.71 (its DllGetVersion), every ReBarWindow32 window a program KernelEx runs creates
with CreateWindowExA/W is subclassed: INSERTBAND and SETBANDINFO (A and W) with a cbSize above 38h reach 4.70 as an
ANSI 38h structure (W text converted, mask bits and band styles 4.70 does not know taken out), and the IE4 fields
and styles are kept per band; GETBANDINFOA/W - and the old +5 with a bigger cbSize - read the V3 part from 4.70 and
the rest from that list. A structure of 38h or less, and every other message, reaches 4.70 unchanged, so a program
written for 95 (which cannot send the IE4 size - 4.70 refuses it) sees 95's COMCTL32; with Internet Explorer 4/5 or
Microsoft's COMCTL32 update nothing is subclassed. Checked on the build machine: `tools/k95rbbtest.c` runs
`verify/k98rbb.c` against a model of 4.70's rebar (written from IE3's commctrl.h) under wine. Reasoned, not
measured on 98 SE yet (k98rbb decides): which cbSize values 5.80 accepts (here everything above 38h, the IE4 fields
from 50h); what 5.80 answers for IE4 fields never set (here 0; Wine computes cxHeader) and for cyChild without
RBBS_VARIABLEHEIGHT. Limits: 4.70 lays bands out with the V3 fields only (ideal width, header width, child height
range and the IE4 styles - gripper, chevron - are remembered and answered, not drawn); bands are matched to their
entries by child window and ID; rebars from dialog templates are not subclassed; COMCTL32 4.70's other missing
messages (RB_GETBARHEIGHT, RB_IDTOINDEX, ...) still answer 0.

**DLLs Windows 98 SE installs that 95 lacks: CTL3D32, KSUSER, TWAIN_32** (`aux95/ctl3d32`, `aux95/ksuser`,
`aux95/twain_32`; KnownDLLs95, so they reach only the programs KernelEx runs, and only while the system has no DLL
of that name - a program's own copy in its folder wins too):
- CTL3D32 (98 SE: 2.31 in SYSTEM; 95: only the 16-bit CTL3DV2) - all 25 exports. On Windows 4.x CTL3D32 leaves 3D
  drawing to Windows; its answers were measured by calling 98 SE's CTL3D32 as a black box (under wine reporting
  Windows 98) with `verify/k98c3d.c` and are reproduced: version 0231h; the first Ctl3dRegister leaves last error 203
  as 98 SE's does (measured on 98 SE; 98's CTL3D32 imports GetEnvironmentVariableA and names "Ctl3d_RunAlways", so
  this one looks that variable up when a registration starts); Ctl3dRegister/Unregister and
  Ctl3dAutoSubclass(Ex)/UnAutoSubclass counted (Ctl3dEnabled while registered); dialogs created while
  auto-subclassing stay as they are; Ctl3dSubclassDlg subclasses only edits, list boxes and static text (never
  buttons or combo boxes), Ctl3dSubclassDlgEx the dialog too; the subclass procedures and *WndProc3d pass every
  message on; Ctl3dCtlColorEx gives a solid COLOR_BTNFACE brush (background COLOR_BTNFACE, text COLOR_BTNTEXT) for
  buttons, statics and dialogs and NULL for the rest, Ctl3dCtlColor always NULL. The probe's log of this DLL under
  wine equals 98 SE's DLL's except last errors that come from wine's USER. Not done: 98's CTL3D32 refuses to work
  from any folder but SYSTEM or WINDOWS (a message box); this one works from the KernelEx folder.
- KSUSER (98 SE: 4.10.1998, imported by VFWWDM32, ENHXOVR, the WebTV VBI decoder and DirectX 8/9's KSPROXY.AX) -
  98 SE's four functions with its ordinals. On 98 they open the object through NTKERN (NtCreateFile relative to the
  parent handle); 95 has no NTKERN and no kernel streaming device, so every call fails, never claiming success.
  `verify/k98ks.c` (imports KSUSER statically; NULL, INVALID_HANDLE_VALUE, a file and an event as the parent) stopped
  98 SE in parity run 1 (no log; a crash not to copy). On the 95 with updates the answer came from Microsoft's own
  KSUSER.DLL, which DirectX 9 installs into SYSTEM (its setup log shows it; KnownDLLs95 then yields to it): for every
  parent ERROR_INVALID_FUNCTION (1), the output handle set to INVALID_HANDLE_VALUE, the last error left alone.
  KernelEx 95's copy (95 without DirectX's) now answers the same, so programs see one answer on 95 with and without
  DirectX 9 (before: ERROR_INVALID_HANDLE, the output handle untouched, reasoned). NULL structure pointers give
  ERROR_INVALID_PARAMETER and write nothing where 98's faults. The probe now prints whether KSUSER.DLL came from
  the system folder and its file version.
- TWAIN_32 (98 SE: the 32-bit TWAIN source manager 1.6.0.1 in WINDOWS when its imaging/scanner parts are installed -
  the 98 SE reference system of the parity runs has none, so LoadLibrary fails there; 95 retail: only the 16-bit
  TWAIN.DLL; 95 OSR2 itself installs TWAIN_32.DLL 1.6.0.1 of August 1996 in WINDOWS, which then is the system's own
  and wins - that build faults on MSG_OPENDSM with NULL data (parity run 1) and on a NULL origin (run 2, the first
  bad-argument call), measured with `verify/k98twn.c`; under wine the 98 SE CD's TWAIN_32 (also 1.6.0.1) and
  OSR2's give the same log and fault at the same instruction (GETFIRST with NULL data) - so the probe makes the
  OPENDSM call last) - a TWAIN
  1.x source manager written from the public specification: sources are WINDOWS\TWAIN_32\*.ds and one folder
  below; DSM_Entry with OPENDSM/CLOSEDSM, the source list, the default source, OPENDS/CLOSEDS, a "Select Source"
  dialog, DAT_STATUS, and every other triplet passed to the open source. Where the specification leaves room it
  answers as 98 SE's DSM does, measured as a black box under wine with `verify/k98twn.c` and its test source
  `verify/k98twds.c` (the log of this DLL equals 98's, apart from the first lines naming the file): NULL data for
  OPENDSM accepted, a second OPENDSM TWCC_SEQERROR, CLOSEDSM closes the open sources and succeeds, an unknown
  source name TWCC_BADVALUE, an unknown destination TWCC_BADDEST, a listed but closed source failure without a
  condition, other manager triplets TWCC_BADPROTOCOL, a second OPENDS of an open source passed to it again, Cancel
  in the dialog TWRC_CANCEL. Where 98's DSM faults (GETFIRST with NULL data, CLOSEDS of a closed source) this one
  fails. Reasoned: the default source is WIN.INI [twain] "default source" (written when the user selects one), else
  the first one listed. Not done: 16-bit sources (98 reaches them through TWUNK_16). Core: KnownDLLs95 now also
  counts a TWAIN_32.DLL in the Windows folder as the system's own (a scanner driver's copy wins) and serves the
  name when a program loads it by its full Windows-folder path (`core/resolver.cpp`).

**Image Color Management 2.0: MSCMS.DLL and ICMUI SetupColorMatching** (`aux95/mscms`, KnownDLLs95;
`apilibs/kexbases/k95/k95_icmui.c`; inventory item ICM2, user decision 2026-12-19 "write our own if there is no
installer for it" - Microsoft shipped ICM 2.0 for 98 and later only, Windows 95 and its free updates have ICM 1.0:
ICM32.DLL 4.00.408 for GDI, ICMUI.DLL 4.00 without SetupColorMatching). Windows 98 SE has MSCMS.DLL 5.00.1977.1 with
58 exports and ICM32.DLL 2.0 as its colour matching module; programs importing MSCMS.DLL did not start on 95 (the
Flash Player 11.2 setup). KernelEx 95 serves its own MSCMS.DLL to the programs it runs - all 58 exports with 98 SE's
names, ordinals and argument bytes (each "ret N" of 98's exports checked against the built DLL) - written from the
ICC specification (ICC.1:1998-09) and Microsoft's public ICM 2.0 documentation. Every answer where those leave room
was measured by calling 98 SE's MSCMS.DLL (with its ICM32.DLL) as a black box under wine reporting Windows 98, with
`verify/k98icm.c`; no Microsoft code was looked at. 98's MSCMS imports only ANSI functions (its W exports convert),
so wine gives the same answers as 98 for everything but devices (below).
- Profiles: OpenColorProfileA/W (files, names without a folder in the colour directory, memory profiles copied -
  the caller's buffer never changes; CREATE_NEW/CREATE_ALWAYS/OPEN_ALWAYS on a new file give 98's empty profile:
  size 132, version bytes 00 00 00 02, "acsp"), checked when used as 98 checks them: a file always opens (a text
  file too; the header functions then fail with ERROR_INVALID_PROFILE), a memory profile needs its signature and
  at least the header's size; the header's size field is the profile's size for GetColorProfileFromHandle and the
  file written on close; Get/SetColorProfileHeader (host byte order, reserved bytes as they are),
  GetCountColorProfileElements (the table's count as it is), GetColorProfileElementTag/Element (offsets, partial
  reads, the reference flag of shared data, 98's error codes and their order; an offset at the tag's end is
  ERROR_INVALID_PARAMETER as on 98 SE), IsColorProfileTagPresent,
  IsColorProfileValid (measured required tags: desc and cprt always, wtpt for device classes, the matrix/TRC tags
  only with RGB data, kTRC only with gray data, output profiles all six LUTs and gamt, input profiles A2B0;
  version 4 headers pass; an unusable header is TRUE with FALSE, missing tags FALSE with FALSE),
  SetColorProfileElement (existing tags only, clipped to the tag; the offset of the tag's end is
  ERROR_INVALID_PARAMETER), SetColorProfileElementSize (creates zero-filled, resizes, 0 removes) and
  SetColorProfileElementReference (ERROR_DUPLICATE_TAG, ERROR_TAG_NOT_FOUND). Round 11: edits move the bytes in
  place exactly as 98 SE's MSCMS does (measured as a black box under wine on about 60 single-step edit sequences
  and k98icm [edit], which now gives 98 SE's lines; rules in `aux95/mscms/mscms.c` before set_size): a new entry
  goes at the end of the table and moves the data up 12 bytes, a new tag's zeroed data starts at the size field
  rounded up to 4 plus 12, resizing moves the data behind the tag by the difference of the sizes rounded up to 4,
  removing takes the tag's rounded bytes and its entry (the size field rounded up first), a reference rounds the
  size field up before adding 12, and 98's quirks are copied: resizing a shared tag gives it a new zeroed block
  of the new size at the end but keeps the old size in its entry; SetColorProfileElement on a shared tag first
  resizes a tag named by the tag's bytes swapped ('rTRC' -> 'CRTr', added when missing) to the tag's size and
  then writes into the shared data; before the first edit a size field larger than the profile is
  ERROR_INVALID_PROFILE. Not copied (closest safe answer): 98 SE reads and writes past its buffer for entries such
  edits leave reaching past the size field - KernelEx keeps the image long enough, bytes never written there read
  as zeros (98's buffer gave zeros under wine) and SetColorProfileElement's bytes there read back as on 98 SE (the
  image grows; 98 SE's write overruns its heap block); a size field inside the tag table makes 98 SE fault -
  ERROR_INVALID_PROFILE here; when SetColorProfileElement on a shared tag adds the swapped tag, 98 SE's write can
  land 12 bytes before the tag, at its offset before the new table entry, in the tag before it (review, a 400-sequence
  random edit run under wine with 98's DLL: 39 sequences, mostly the first edit of a freshly opened memory profile;
  the same call after earlier edits wrote into the shared data - it follows the buffer's history, not the call,
  so it is taken as a write through a pointer from before the buffer grew (not copied); in k98icm [edit] on real 98 SE and under wine the bytes before the tag stayed intact, and
  [edit2] step 1 shows where real 98 SE writes) and a new tag's block inside
  an old, larger buffer keeps that buffer's bytes - here the data always goes to the shared data and new blocks
  are zero. CreateProfileFromLogColorSpaceA/W gives 98's 538-byte profile byte for byte (endpoints scaled to D50 by
  D50 / the endpoints' sum with MulDiv and rounding, 98's D50 white, gammas, intent mapping, 'Win ' CMM, creator
  'UJK ', the local time) except the copyright text, which is KernelEx's own of the same length (98's names its CMM's
  makers); the colour space type is not looked at, a file name is ERROR_INVALID_PARAMETER.
- Colour matching: KernelEx's own module (`aux95/mscms/cmm.c`): matrix/TRC and gray TRC profiles, lut8/lut16
  (A2Bn/B2An by intent, multilinear CLUT interpolation, the ICC PCS encodings), XYZ/Lab PCS joins, the absolute
  intent by media white, abstract and device link profiles, proofing (the target rendered to the destination with
  the absolute intent unless USE_RELATIVE_COLORIMETRIC, Microsoft's documentation), curv (gamma and tables) and the
  parametric curves; double precision, curves sampled into 4097-point tables, no SSE. TranslateColors evaluates per
  colour with 16-bit results; TranslateBitmapBits/CheckBitmapBits use a 33-point grid (tetrahedral) for 3 channels,
  9 points for 4, 256 for 1, and every 98 bitmap format with 98's byte orders (measured on transforms that are not
  the identity: BM_RGBTRIPLETS is blue, green, red in memory, BM_xRGBQUADS blue, green, red, unused - the unused byte
  is left alone -, BM_xBGRQUADS red, green, blue, unused, BM_10b_RGB blue in the low bits, BM_CMYKQUADS K, Y, M, C,
  BM_KYMCQUADS C, M, Y, K). Copied from 98: the colour types given to TranslateColors are not looked at; a bitmap
  format of another channel count fails with -209, CheckColors/CheckBitmapBits without ENABLE_GAMUT_CHECKING or for
  a LUT destination without gamt with -203, one profile that is not a device link with -208; GetCMMInfo answers
  'Win ', 0x40000, 0x10000 (0 for no transform); CreateMultiProfileTransform with a module id other than
  INDEX_DONT_CARE is ERROR_INVALID_PARAMETER, more intents than profiles too; gamut answers come from gamt (0..255),
  else 255 for a colour that had to be clipped, and for a gray destination 98's quirk (the gray value). Results
  were compared with 98 SE's module and with Little CMS (wine's MSCMS) on 30 transforms: within a few 1/65535 of
  Little CMS for matrix, gray and LUT transforms; 98 SE's module works with 8-bit precision inside (sRGB -> sRGB maps
  0x8000 to 0x8080 and 0x1234 to 0x1111) and differs from both by up to about 1/40 in dark colours, more for its
  quirks (98's device link maps black to 0x0B0B; its gamut answers flag primaries that are in gamut). CreateDeviceLinkProfile
  (round 10) makes 98 SE's layout, measured byte for byte on 35 profile lists with 98 SE's MSCMS under wine (sizes,
  tag table, header, desc, wtpt, pseq, padding and the A2B0 header equal; verify/k98icm.c [link] on 98 SE: 100856
  bytes for sRGB + MNB22G18, the same on 95 now): header 'Win ' 2.0 class link, the first profile's colour space and
  the last one's as PCS, the time, MSFT, the intent, D50, creator 'UJK '; desc ("DeviceLink profile", 114 bytes as
  98's LCS profile), wtpt D50, cprt 56 bytes (KernelEx's own text; 98's names its colour module's makers), pseq (per
  profile its header's manufacturer, model and attributes, technology 0, then its own dmnd and dmdd tags copied as
  they are - the odd bytes in 98's pseq of MNB22G18 are that profile's own tag bytes, not uninitialised memory -, a
  missing tag as a 90-byte 'desc' with only the ASCII count 1), A2B0 with an identity matrix: lut8 with 256-entry
  tables, lut16 with 256/1024 entries for BEST_MODE; grid points 128 for one input channel, 32 for three (16 with
  PROOF_MODE), 16 for four (8 with PROOF_MODE); other channel counts were not measured (5 points). The table entries
  are KernelEx's: identity tables and its own module's colours (98 shapes its input tables; colour values stay
  KernelEx's). The buffer is a locked moveable block (98's too); the last error is 0, or ERROR_TAG_NOT_FOUND (2012)
  when the last profile has no dmdd tag (98's last description lookup).
- Directories and the registry (98's layout, from its SHELL2.INF and measured): GetColorDirectoryA/W read
  Setup\ICMPath (95's GDI32 names that value too), else SYSTEM\COLOR; Get/SetStandardColorSpaceProfileA/W keep the
  path under ICM\RegisteredProfiles named by the id's four characters (sRGB without a value is the colour directory's
  "sRGB Color Space Profile.icm"; the Windows colour space is sRGB; other ids without a value ERROR_FILE_NOT_FOUND);
  InstallColorProfileA/W copies the file into the colour directory (only valid profiles) and writes ICM\<class>
  "<file>" = 12 bytes {number of devices it is associated with, the header's manufacturer and model bytes}; a
  profile already installed under its class is TRUE at once (no copy, the count kept; error 0);
  UninstallColorProfileA/W refuses while that count is not 0, deletes the file when asked; EnumColorProfilesA/W lists
  the installed profiles class by class (mntr, prtr, scnr, link, abst, spac, nmcl, each list newest first, names only)
  filtered by every ENUMTYPE header field, or a device's own list (a device without profiles: TRUE with a count of 0);
  Associate/DisassociateColorProfileWithDeviceA/W keep printers' lists in PrinterDriverData "Files" (REG_MULTI_SZ)
  and the monitor's in its driver key "ICMProfile" (98: REG_BINARY name list) and count the associations. Where a
  device is looked for (98 SE's calls watched as a black box under wine, its answers measured on 98 SE): monitors by
  their device instance id (case-sensitive), then printers, then STI, Windows 98's still image service, which keeps
  device values in Services\Class\<device name>\DeviceData (98 SE wrote the ICMProfile list of the names DISPLAY and
  Monitor to Class\Display\DeviceData and Class\Monitor\DeviceData as REG_BINARY, and failed with error 0 for names
  without such a class key); Windows 95 has no STI, so KernelEx serves that registry layout itself. A monitor
  profile is looked for in all three, a printer profile among printers only (ERROR_FILE_NOT_FOUND), a scanner
  profile among STI devices only; not found otherwise is FALSE with error 0, and EnumColorProfiles of an unknown
  device TRUE with a count of 0 and error 0. Monitors are named by their device instance id: EnumerateMonitors
  (98-only export, 12 argument bytes; error 0) lists them as a double-zero list (Enum\MONITOR\<model>\<instance>
  with a Driver value on 95); 98 SE lists present monitors only (SetupDiGetClassDevs with DIGCF_PRESENT), so only
  monitors Config Manager has a devnode for (HKEY_DYN_DATA\Config Manager\Enum, HardWareKey; the id as Config
  Manager spells it) are listed, all of them when that key cannot be read. RegisterCMMA/W (ICMatchers "<id>" = DLL) takes a
  DLL with the ICM 2.0 module entry points whose CMGetInfo(CMM_IDENT) is the id (measured: 98 SE's own ICM32.DLL
  under another id is ERROR_INVALID_CMM), UnregisterCMMA/W ERROR_FILE_NOT_FOUND when there is none, SelectCMM TRUE
  for 'Win ' and a registered module, else ERROR_INVALID_CMM; transforms always use KernelEx's module.
- PostScript Level 2 (`aux95/mscms/ps2.c`, KernelEx's own text from the PostScript Language Reference):
  GetPS2ColorSpaceArray (CIEBasedA for gray, CIEBasedABC from the matrix, CIEBasedDEF/DEFG sampled from A2B0; the
  kinds each profile answers and ERROR_TAG_NOT_PRESENT measured), GetPS2ColorRenderingDictionary (type 1 with a
  sampled RenderTable from the B2A table of the intent - measured: no fallback, a matrix/TRC RGB profile is
  ERROR_INVALID_PROFILE), GetPS2ColorRenderingIntent (a ps2i tag, else ERROR_TAG_NOT_PRESENT); a profile's own
  ps2s/psd0..3 tags are passed on. 98 SE's text differs; a size query is TRUE with the exact size (98: an upper bound
  of its own text, so the sizes in k98icm differ with the text). A dictionary leaves the last error as it was (98 SE,
  round 11; 98 SE's dictionary for a gray profile faults in ASCII - not copied).
  A colour space array KernelEx made leaves error 0, or ERROR_TAG_NOT_PRESENT for an RGB/Lab array of a matrix
  profile without A2B0 (98 SE looked for the table first).
- Hostile input (review of ICM2): every profile length, table count and tag size is checked without wrap-around
  (curv point counts, lut8/lut16 grid points checked per input channel - 255^8 wraps a DWORD -, the PCS side of a
  LUT must have three channels, GetColorProfileElementTag indexes), as are caller sizes (colour counts,
  profile lists, bitmap extents - stride times height - in 64 bits before IsBadRead/WritePtr); a parametric curve
  with a = 0 takes its lower part instead of dividing by zero (programs may run with x87 exceptions unmasked).
  Threads: a transform may be used by several threads at once (the bitmap grid is built once under the lock and
  published complete, the clipped flag of the gamut answer is per call); handles are looked up under the lock.
  Closing a handle while another thread still uses it is the caller's error, as with any Win32 handle.
- The rest with 98's answers: named colour functions (ERROR 2302 for profiles that are not named; ncl2 read for
  named ones), InternalGet/SetDeviceConfig (20 argument bytes; ERROR_INVALID_PARAMETER), GenerateCopyFilePaths (FALSE,
  last error left), SpoolerCopyFileEvent (TRUE; events 1, 2, 3 and 5 leave ERROR_FILE_NOT_FOUND, black box under
  wine). Every transform made, device link and association leaves error 0 as on 98 SE; CreateProfileFromLogColorSpace
  and CreateDeviceLinkProfile with a NULL buffer pointer are TRUE (98 SE; CreateProfileFromLogColorSpace writes the block's
  address through the NULL pointer - its DLL faults at address 0 under wine - which KernelEx does not copy: nothing is written); the
  logical colour space profile is a locked moveable block as 98 SE's (GlobalSize of the pointer is below its size on
  98 SE; 98 SE's DLL under wine: GlobalHandle(buffer) differs from the buffer, lock count 1). STI names with an
  empty part (\\.\DISPLAY1) are never looked up as class keys.
- Colour values (round 7, first 98 SE vs 95 measurement): 98 SE's module (ICM32.DLL, called as a black box under wine
  - its answers there are 98 SE's bit for bit) works in fixed point: TranslateColors and TranslateBitmapBits are the
  same function (TranslateColors of i * 257 equals the bitmap answer for i), monotonic, with an input index close to
  (v - v / 256) / 64 (8.2 bits; reproduces its steps on linear profiles but for 82 of 65536 inputs), RGB results of
  matrix destinations as 8-bit * 257, gray and CMYK-source results as 8-bit * 256 and other LUT results with more
  bits. The full chain (PCS precision, output tables, gamut answers) is not derived; KernelEx keeps its double
  precision module, so colours differ by up to a few 1/255 (more in dark colours and for 98's gamut quirks). 98 SE's
  device link is desc, wtpt, cprt, pseq, A2B0 as lut8 with 32 grid points; KernelEx makes that layout since round 10
  (above; the pseq bytes are the source profile's own dmnd/dmdd tags).
- 95 only: Windows 95's COLOR folder has no "sRGB Color Space Profile.icm" (only its ICM 1.0 monitor profiles):
  reading that standard path when the file is missing gives an sRGB profile of KernelEx's own (IEC 61966-2-1: the
  1024-point curve, the Bradford-adapted D50 primaries ICC publishes), so LCS_sRGB transforms work; nothing is written
  to the system. Windows 95's GDI (ICM 1.0) reads the monitor's ICMProfile as a string (its monitor INFs write
  REG_SZ), so a monitor list of one profile is written as REG_SZ on 95 and longer lists as 98's binary list; both are
  read. Kept by the rule (native 95 programs keep 95's behaviour): the monitor's driver key is shared by every
  program and 95's own GDI32 (GetICMProfile, ICM 1.0) reads ICMProfile there as a string, so a REG_BINARY value
  would break native colour matching; k98icm's "value ICMProfile type 1 size 12" against 98's "type 3 size 13" is
  this documented difference. EnumColorProfiles and Disassociate read both forms, so KernelEx programs get 98's
  answers. To be measured on 98 SE: a real monitor's device instance id from EnumerateMonitors (98 SE under wine gives
  wine's), the monitor association values, CheckColors' gamut answers (98's module is not deterministic enough to
  copy: in gamut primaries are flagged), and what Windows 95's GDI32 does with a REG_BINARY ICMProfile.
- k98icm s98r8 against u95l (round 11), the lines left after the fixes above and why: colour values, gamut answers,
  the LCS and device link cprt text and the PostScript text with its sizes (decisions above); the LCS headers differ
  only in the date; GetColorProfileFromHandle of a 1-byte file (98: size 6842739 - three bytes of the text file the
  probe wrote before, read past the 1-byte file: uninitialised, not copied; KernelEx 0 = the missing bytes as zeros);
  the ICM registry value order (95's own ICM 1.0 setup made ICM\scnr before ICM\mntr, 98 SE's mntr, prtr, scnr -
  registry enumeration order of keys 95's GDI uses, machine state); Class\K98STI\DeviceData "ICMProfile" lines on
  98 only (left there by k98auxp, which faulted before its cleanup in the same 98 run s98l - machine state); the
  REG_SZ monitor ICMProfile (above); EnumerateMonitors' device instance id (95's PCI enumerator names the display
  PCI\VEN_1234&DEV_1111\BUS_00&DEV_02&FUNC_00 without 98's SUBSYS/REV part, so the monitor's id and the list size
  61 against 84 are the 95 machine's own device names, which every program and 95 itself use).
- ICM32 2.0's CM* entry points (15 that 95's ICM32 4.00.408 lacks): not needed and not added. On 98 SE only MSCMS
  calls them (its default module, "icm32.dll" in its data) and GDI32 imports only the six ICM 1.0 entries
  (CMGetInfo, CMCreateTransform, CMDeleteTransform, CMTranslateRGB/RGBs, CMCheckColorsInGamut - names in 98's and
  95's GDI32), which 95's ICM32 has; no program in the test collection imports ICM32.DLL. KernelEx's MSCMS has its
  own module, and 95's ICM32 stays as it is for 95's GDI and native programs.
- ICMUI SetupColorMatchingA/W (a documented application API): added for programs on 95 through a Windows 95 table
  for ICMUI.DLL (95's ICMUI.DLL stays): KernelEx's own dialog from the public COLORMATCHSETUP documentation (colour
  management on/off, monitor and printer profiles, rendering intent, proofing with an emulated device and its
  intent, CMS_SET*/CMS_DISABLE* flags, the hook with WM_INITDIALOG's structure, the Apply callback, overflow flags
  with ERROR_INSUFFICIENT_BUFFER, Cancel FALSE with last error 0); tested on the host with a hook that presses OK.
  Its look differs from 98 SE's dialog; not measured against 98 SE.

**Typed default values in the registry** (`apilibs/kexbases/k95/k95_regdef.c`). Windows 95's registry keeps only a
string as a key's default (unnamed) value: RegSetValueEx with an empty name and REG_DWORD, REG_BINARY, REG_EXPAND_SZ
or REG_MULTI_SZ fails with ERROR_INVALID_PARAMETER, and REGEDIT drops such lines; 98 stores them. They cannot be
stored as REG_SZ instead, because 95 and 98 both cut REG_SZ data at the first zero byte. Real Alternative 2.0.1's
setup writes one and stopped ("RegSetValueEx failed; code 87"). For programs KernelEx runs on 95, such a value is now
kept as a named value `KernelEx.DefaultValue` of the same key, with its own type and data (95 stores any type under a
name). 95's own string default value is left where it is (an empty one is written first when the key lists none):
98 replaces its default in place, so the typed default keeps the default's place in the enumeration (measured on 98
SE: "first", default, "second"), and so does a string default written over it later.
RegSetValueExA/W with the default name and another type write it; RegQueryValueExA/W of the default name read it;
RegEnumValueA/W list it with an empty name at the place of 95's default (else at its own place) and leave the named
value and 95's hidden string default out; RegQueryInfoKeyA counts the values and takes the longest name and data as
that enumeration lists them; the old RegQueryValueA (also for a subkey) gives the typed data and its length as 98
does; RegQueryMultipleValuesA reads a typed default (packed into the buffer one value after the other); RegDeleteValueA
deletes both; a REG_SZ default (RegSetValueExA/W, RegSetValueA) writes 95's default in place and deletes the named
value. Measured: `verify/k98regd.c` on 98 SE and on 95 with the earlier version - the same except RegQueryValueA,
RegQueryMultipleValuesA and the enumeration order, which this version changes; checked on the build machine:
`tools/regdeftest.c` runs the probe under Wine against this code with Wine's registry made to refuse typed defaults
as 95's does, and every RegQueryValueA/RegQueryMultipleValuesA/RegQueryInfoKeyA line equals 98's log (Wine sorts
value names, so its order is no test of 95's; on 95 the order relies on 95 keeping a rewritten default value where it
is - not yet measured on 95). Limits: programs KernelEx does not run (REGEDIT, the shell, 95's own components) see
the named value and 95's own (old) string default as they are - 95's REGEDIT shows and exports
`"KernelEx.DefaultValue"=dword:...` where 98's shows (Default), and still refuses `@=dword:...` lines in .reg files;
the W functions MSLU serves (RegDeleteValueW, RegQueryInfoKeyW, RegSetValueW, RegQueryValueW,
RegQueryMultipleValuesW) are not covered; a string default that such a program writes later leaves the named value,
which still wins.

**System colours 26-28 and the 98 effect settings** (`apilibs/kexbases/k95/k95_syscolor.c`, inventory GRADCAP).
Windows 98 added COLOR_HOTLIGHT (26), COLOR_GRADIENTACTIVECAPTION (27) and COLOR_GRADIENTINACTIVECAPTION (28), and
the SystemParametersInfo pairs 0x1000-0x1009 and 0x100C-0x100F (active window tracking and its z-order, menu and
combo box animation, smooth list boxes, gradient captions, hot tracking) and 0x2000-0x2003 (foreground lock and
active window tracking timeouts). Windows 95's colour table ends at 25 and its SystemParametersInfo fails these
actions. For KernelEx programs on 95: GetSysColor, GetSysColorBrush and SetSysColors answer 26-28 (SetSysColors sets
them until the next start, as 98's does; otherwise HKCU\Control Panel\Colors `HotTrackingColor`,
`GradientActiveTitle`, `GradientInactiveTitle` - the names 98's DESK.CPL writes -, otherwise 98 SE's answers
0,0,255 / 16,132,208 / 181,181,181), and GetSysColor/GetSysColorBrush answer index 25 with 98's RGB(180,180,180) and a
brush (95: 0 and no brush); SystemParametersInfoA answers the actions from HKCU\Control Panel\Desktop
`UserPreferencemask` (the documented effect bits, 0x100A/0x100B menu underlines included), `ForegroundLockTimeout`,
`ActiveWndTrkTimeout` and `ForegroundFlashCount`, otherwise 98 SE's answers (effects BE - the value 98's setup writes -,
15000 ms, 0 ms, 3 flashes); a SET lasts until the next start, with SPIF_UPDATEINIFILE it is saved, with
SPIF_SENDCHANGE WM_SETTINGCHANGE is broadcast. `verify/k98capt.c` measured 98 SE (parity run 1) and these answers
follow it: the defaults above, a GET with a NULL pvParam returns TRUE and writes nothing, a GET of 0x1010-0x101E
returns FALSE (last error kept) and writes 0, 0x2004 (SPI_GETFOREGROUNDFLASHCOUNT) is 3; the SET of 0x2005 is
reasoned like 0x2001/0x2003. Not changed, and still different: Windows 95 itself does not animate menus or combo
boxes and does not lock the foreground, for every program - that drawing happens inside 16-bit USER. Title bars:
see "Gradient title bars" below (KernelEx programs only).
UserPreferencemask, which 98's setup writes and 95 lacks: for KernelEx programs on 95, RegQueryValueExA/W answer a
missing UserPreferencemask of HKCU\Control Panel\Desktop with 98 SE's REG_BINARY BE 00 00 00 (`k98capt`: "type 3
len 4: be 00 00 00"); nothing is written, so REGEDIT and programs KernelEx does not run see 95's key as it is, and a
stored value (an SPI SET with SPIF_UPDATEINIFILE, a program writing it) is answered as stored. The key is recognised
by its contents (counts, longest lengths and every value equal to a handle opened to that key), only for a query of
that name that found nothing. RegEnumValueA/W, RegQueryInfoKeyA and RegQueryMultipleValuesA do not list the missing
value (where 98 lists it is not measured). Not run yet (Wine could not
start on the build machine in this round: xvfb-run's Xvfb hung in the kernel).
SystemParametersInfoW is KernelEx's on both systems: kexbasen forwards it to MSLU in every mode, which calls the A
function, so on 98 SE with KernelEx SPI 0x1008 (W) answers 98's own A answer, TRUE with 1 - what 95 gives now (stock
98 SE answers ERROR_CALL_NOT_IMPLEMENTED; the reference runs have KernelEx disabled). Parity run s98r2 vs u95c (reviewed in round 4): the
`[spi]` line left is exactly this one (1008 W); the `[title]` and `[draw]` lines with DC_GRADIENT (0029, 002d, 002b,
0028) are 98's gradient captions, which 95 kept solid in round 4; since round 5 (below) 95 draws 98's gradient for
KernelEx programs; simulated on 95's own pixels these lines equal 98's (not yet re-run on 95).

**Gradient title bars for KernelEx programs** (`apilibs/kexbases/k95/k95_gradcap.c`, parity round 4; user decision:
gradient title bars yes, after measuring 98; user decision 2026-12-20: gradient by opt-in). **Off by default:**
without `Enable = 1` under HKLM\Software\KernelEx\GradientCaptions95 the effect mask's default has gradient captions
off, so KernelEx programs get Windows 95's solid captions and SPI_GETGRADIENTCAPTIONS answers FALSE (as on a 98 SE
whose user turned gradient captions off); a program that turns them on with SPI_SETGRADIENTCAPTIONS, or a stored
UserPreferencemask, still decides, as on 98. With `Enable = 1` (the opt-in) the default is 98 SE's: on. Windows 95
paints captions solid inside 16-bit USER, for every process; that code is not touched. For the windows of KernelEx
processes on 95 only, when gradient captions are on:

* every GUI thread gets a thread-local WH_CALLWNDPROCRET hook, installed the first time the thread creates a window
  (CreateWindowExA/W, CreateDialog(Indirect)ParamA/W, DialogBox(Indirect)ParamA/W, MessageBoxA/ExA/IndirectA - the
  A dialog and message box functions are now K95API overrides that only add this) or reads its queue
  (GetMessageA/W, PeekMessageA/W); a thread that found the gradient off checks again only after a change through
  KernelEx (SPI_SETGRADIENTCAPTIONS, SetSysColors 27/28);
* after the window procedure handled WM_NCPAINT, WM_NCACTIVATE, WM_SETTEXT or WM_SETICON of a visible top-level
  window with a caption, the caption box (inside the frame, SM_CY(SM)CAPTION - 1 rows) is read back from the screen;
  pixels in the caption colour - compared in the screen's own format: both caption brushes are drawn into a bitmap of
  that format and read back the same way - become the gradient colour of their column; the caption buttons (95's
  layout: close 2 px from the right, maximize or help 2 px further, minimize next to maximize, each SM_CXSIZE-2 x
  SM_CYSIZE-4, 2 px from the top - confirmed by `k98grad_off` on 95: applied to those pixels, the gradient below
  gives 98 SE's rows exactly) are left out; text and icon stay as 95 drew them. The state drawn (active/inactive) is read from the pixels (the colour
  covering more of the box; WM_NCACTIVATE's wParam or GetActiveWindow only when both caption colours are equal); a
  box with less than a quarter of its pixels in the caption colour (a program drawing its own caption) and a box the
  client area reaches into are left alone. Nothing is subclassed: GWL_WNDPROC and the Unicode window layer's thunks
  are untouched (this answers point 3 of the earlier design);
* DrawCaption: with DC_GRADIENT (95's ignores the flag - the same pixels with and without it, u95c `k98capt`), 95's
  DrawCaption draws into two 32-bit DIB sections over different fills; pixels it paints in the caption colour become
  the gradient, its other pixels are copied, pixels it does not paint keep the target's. Since parity round 7 the
  copied pixels came from a third drawing of 95's DrawCaption over a copy of the target's own pixels: 95 writes the
  icon's last column with an alpha byte that depends on what was there (k98capt `[drawa]` 002d, s98g/u95f: 50/40/20
  over the probe's 0x77 fill, as 95's own and 98's DrawCaption give - the only difference, RGB equal). u95h showed
  that copy still gave 00 there, so since parity round 8 95's DrawCaption draws on the target itself and the
  gradient is then written, run by run, only into the pixels it painted in the caption colour: every other pixel is
  95's own (98 SE's 002d alpha rows equal its 000d rows, and 95's 000d gives 98's alpha). Round 9: u95j still gave
  00 there while round 8b's `[drawb]` cases of 95's own 000d (alone, after other drawings, BitBlt runs from column 18)
  all kept 98's alpha. The alpha byte sits in the pixel right of the icon (column 17 at height 18; the alpha of
  columns 4-17 is the colour byte of the pixel left of it), whose RGB is the caption colour - so it starts a run the
  gradient is written into, and the gradient's 00 top byte replaced it (also the cause in rounds 7 and 8). The
  gradient now keeps the top byte of the target's pixel (read back after 95's drawing), as 98 SE's 002d keeps it.
  DC_INBUTTON stays 95's (98
  draws no gradient there: `[draw] flags 0039`). Only for a screen or memory DC (DT_RASDISPLAY, MM_TEXT) of more
  than 8 bits per pixel whose pixels read back (not a printer DC); otherwise 95's DrawCaption as before;
* FlashWindow (now a K95API) repaints the caption after 95's and answers 1 where 95 answers 0x40 (an active caption
  before the call; 98 SE: 1, `k98grad [flash]`); SPI_SETGRADIENTCAPTIONS and SetSysColors(26-28)
  through KernelEx repaint every top-level caption (RedrawWindow RDW_FRAME, 95 paints solid, the hooks of KernelEx
  programs paint over it; windows of other programs just repaint solid).

Off unless SPI_GETGRADIENTCAPTIONS (KernelEx's answer: UserPreferencemask bit 10, 98's default on) is on, the two
colours of the state differ (2/27 active, 3/28 inactive) and the display has more than 8 bits per pixel (Microsoft
documents no gradient at 256 colours; not measured on 95's drivers). 98 SE and ME are unchanged (95-only tables and
k95_is_win95). Native 95 programs keep solid captions.

The gradient is 98 SE's own, derived in parity round 5 from `k98grad`'s whole caption rows (s98r3: widths 104-640,
nine shapes, maximized, active/inactive, three colour pairs, DrawCaption at four widths, offsets 0/7, heights 15/18/30)
and exact for every logged pixel (with 95's own pixels from u95d `k98grad_off` as input, every row of every case
equals 98's; `k98capt` `[title]`/`[draw]` too). A caption box (or DrawCaption rectangle) w wide, h high, the same in
every row:

* [0, xs) is c0 (the caption colour, the icon area), [xe, w) is c1 (the gradient colour, under the buttons), the
  gradient between;
* the gradient's length R = xe - xs is rounded up (R') to a multiple of 16 when h is 18 or less and to a multiple
  of 2 when h is 19 or more, and centred: it starts at x0 = xs - (R' - R) / 2; it is painted in 2-pixel bands from
  x0, column x in band n = (x - x0) / 2, each channel c0 + floor(2n * step / 256) with step = (c1 - c0) * 256 / R'
  truncated toward zero. The rounding is measured (round 6, s98r4 `k98grad [dc] bwx`: DrawCaption 200 px wide) at
  heights 12-18 (16: R 188/186/184/183 -> 192) and 19-40 (2: R 181 -> 182, 171 -> 172, 169 -> 170, even R kept),
  DC_SMALLCAP at 12-30;
* windows: xs = h (SM_CYCAPTION - 1) with a system menu (also WS_EX_DLGMODALFRAME), else 0 (tool windows, no
  system menu); xe = w without a system menu, w - SM_CXSMSIZE for a tool window, w - 3 SM_CXSIZE with a minimize or
  maximize box, w - 2 SM_CXSIZE with WS_EX_CONTEXTHELP, w - SM_CXSIZE - 2 with the close button only;
* DrawCaption: xs = h (the rectangle's height, with or without DC_ICON: without it 98 and 95 leave [0, h)
  unpainted), 0 with DC_SMALLCAP (with or without DC_ICON: `[dc] bwx` 002f at 15 and 18 rows); xe = w.

| Shapes bit | caption | default |
|---|---|---|
| 1 | normal window captions (not minimized, not a tool window) | on (measured) |
| 2 | minimized windows (the same rule; with the shell running they are off screen anyway) | off (not measured) |
| 4 | tool windows (small caption) | on (measured) |
| 8 | DrawCaption(DC_GRADIENT) | on (measured) |

Parameters, read once per process from HKLM\Software\KernelEx\GradientCaptions95 (REG_DWORD, all optional):
`Enable` (1: on by default - the opt-in; 0: never, the kill switch; no value: off by default), `Shapes` (the bits above, default 13), `Unit` (the rounding of R up to
`UnitMaxHeight`, default 16; 0 or 1: none), `UnitMaxHeight` (default 18), `UnitTall` (the rounding of R above
`UnitMaxHeight`, default 2).

`k98capt [draw]` flags 002d (DC_ICON|DC_GRADIENT, 200x18) still has a different checksum on 95 while its
left/middle/right pixels and every RGB pixel of `k98grad`'s same case are equal. `k98grad` draws for a window titled
"k98grad Wg", `k98capt` for "k98capt caption", so the text pixels (column 21 on) are not covered by `k98grad`; uniform
alpha or RGB differences over rectangles of the icon area and over full-width bands are ruled out by the checksums.
`k98capt` now prints `[drawa]` lines (RGB-only checksum, alpha and RGB of the icon columns per row, alpha of every
row, RGB of every row) for the next 98 and 95 runs. Round 7 (s98g vs u95f): the RGB checksums and every RGB row are
equal; only column 19 (the icon's last column, rows 3-14) has alpha 50/40/20 on 98 and 00 on 95 - fixed above (the
third drawing); u95h (round-7 build) still 00 there - round 8 draws 95's caption on the target itself (above);
u95i/u95j still 00: round 9 found the run written back over column 17 (above, DrawCaption); not rerun yet.

The thread hook of gradient captions (WH_CALLWNDPROCRET) and the per-thread check in front of DialogBoxParamA,
CreateDialog*, MessageBox* and FlashWindow read their TLS slots with TlsGetValue, which sets the last error to 0 on 95
(u95f `k98tlsc`: "TlsGetValue -> same error 0" after a preset 0x12345678). Every SendMessage of a thread with the hook
therefore left last error 0, also the messages a control sends inside its own procedure: `k98c3d`'s COMBOBOX
WM_GETTEXTLENGTH lines (class procedure through CallWindowProcA, SendMessageA, GetWindowTextLengthA,
SendDlgItemMessageA: 0 on 95, untouched on 98; DefWindowProcA, which sends nothing, untouched on both; the probe
creates its dialog with CreateDialogIndirectParamA, which installs the hook). Since round 7 both keep the caller's last
error (KernelEx code only; nothing of 95 changes).

Still solid or flickering: 95 paints solid first and the gradient follows (a short flash on activation, title
changes and repaints); USER repaints captions without one of the hooked messages where it is not measured on 95 - the
minimize/restore animation, FlashWindowEx (KernelEx's calls 95's FlashWindow directly; `k98grad [flash]` shows
whether 95's FlashWindow sends WM_NCACTIVATE), menu mode, a caption button pressed and released (the buttons are left
out anyway) - those show 95's caption until the next WM_NCPAINT; MDI child windows (not top-level) and
DrawCaptionTempA/W stay solid; at 16 bits per pixel the gradient is truncated to the screen format (98's way there is
not measured); with 95 Plus! font smoothing, text edge pixels blended with the solid colour keep that blend; a thread
that never creates a window or reads messages through KernelEx (MessageBoxW, MessageBoxIndirectW only) gets no hook.
Under Wine (`tools/gradcaptest.c`: `k98grad` compiled against k95_gradcap.c, Wine's own gradient off, all shapes on)
the hook, the colour matching in both directions, the buttons left out and the DrawCaption composition work; Wine's
caption layout is not 95's, so this checks the mechanism, not 98's pixels. Not run on 95 yet.

**DLLs Windows 95 does not have** (`aux95/`, built by `Makefile.clang`): SHFOLDER (SHGetFolderPath), STI (95 has no
Still Image drivers, so it is a 98 SE without imaging devices: StiCreateInstanceA/W give an IStillImage object of the
public sti.h interface with an empty device list, launch applications are registered under
`StillImage\Registered Applications`, versions below 2 fail with STIERR_OLD_VERSION, DllGetClassObject serves
CLSID_Sti; measured on 98 SE with `verify/k98auxp.c` and copied: StiCreateInstance without a suffix makes the Unicode
object, whose QueryInterface(IUnknown) gives a separate IUnknown; an unknown device gives E_INVALIDARG from
CreateDevice, E_INVALIDARG (ANSI, buffer untouched) or E_FAIL (Unicode, buffer NULL) from GetDeviceInfo and
SetDeviceValue, STIERR_INVALID_DEVICE_NAME from GetDeviceValue, S_OK from RefreshDeviceBus; GetSTILaunchInformation
is E_FAIL; the methods that need the Still Image monitor answer RPC_S_SERVER_UNAVAILABLE; a registered command line
gets " /StiDevice:%1 /StiEvent:%2" appended; unregistering an unknown application and an outer unknown give S_OK and
E_INVALIDARG; device values as 98 SE's STI keeps them (round 10, 98 SE's STI.DLL called as a black box under wine
reporting Windows 98, its registry calls watched, every case answered the same by KernelEx's): a device name is a key
under `System\CurrentControlSet\Services\Class` (appended as given), GetDeviceValue/SetDeviceValue open it
(STIERR_INVALID_DEVICE_NAME / E_FAIL when it does not open), create its `DeviceData` subkey and hand the value name
(ANSI), type, data and size to RegQueryValueExA/RegSetValueExA, whose error is the answer (missing value
ERROR_FILE_NOT_FOUND, short buffer ERROR_MORE_DATA with the size); the ANSI object's SetDeviceValue is E_INVALIDARG
without touching the registry - the store KernelEx's MSCMS uses for STI device profile lists, so both agree. Not
copied: 98's STI writes `Control\StillImage\Logging` and `Sti_Trace.log` in the Windows folder when an object is
made (its own trace, no answer depends on it), and a data buffer without a size answers E_INVALIDARG without asking
95's registry (wine's answer; 98 SE's is to be measured: k98auxp "values" lines); parity round 11: 98 SE's ANSI
object faults (illegal operation, s98l `k98auxp.fault.txt`) in GetDeviceValue with a buffer shorter than the value
(the probe's "ICMProfile, size 3"), which ended 98's log there - not copied: KernelEx answers ERROR_MORE_DATA as an
HRESULT with the needed size, as the Unicode object and RegQueryValueExA do (the probe now guards that call and
prints "fault", so 98's Unicode-object "values" lines can be measured); the DLL carries 98 SE's fixed file version
4.10.0.1998 (below); Picasa 3's setup plug-in imports it), SENSAPI, POWRPROF (APM standby; the power schemes are read as 98 SE reads them - see the limits below), IPHLPAPI (the TCP/IP tables
from 95's MSTCP through WsControl, as 98's IPHLPAPI asks for them; DHCP data from the VxD's registry;
GetAdapterIndex ERROR_NOT_SUPPORTED for every name as on 98 SE, GetRTTAndHopCount with ICMP echoes through 95's
ICMP.DLL, the last error left alone for a NULL HopCount or MaxHops 0 and IP_REQ_TIMED_OUT for a host that does not
answer, as 98 SE - measured with `verify/k98auxp.c`), HID (95 has no HID class driver: the HidD_* functions send the HID class IOCTLs the DDK documents to the
handle they get, so they fail with the error DeviceIoControl gives for it; as measured on 98 SE, HidD_GetConfiguration
writes the structure's cookie first, HidD_SetConfiguration refuses a structure without that cookie and
HidD_FreePreparsedData a block that is no preparsed data, both with FALSE and the last error unchanged; the HidP_* parser functions answer
HIDP_STATUS_INVALID_PREPARSED_DATA because no preparsed data can exist on 95, HidP_UsageListDifference works in full;
HidD_Hello and HidP_TranslateUsagesToI8042ScanCodes stay stubs - reasoned, `verify/k98auxp.c` compares), and:
- CFGMGR32 - the device tree from Configuration Manager's dynamic registry (`HKEY_DYN_DATA\Config Manager\Enum`),
  device properties from `HKLM\Enum`, class GUIDs from a table (95 has none in the registry). All 179 exports of
  98 SE's CFGMGR32 exist: CM_Reset_Children_Marks(_Ex) and CM_Remove_Unmarked_Children(_Ex) (before: left out, so a
  module importing them did not load) take the argument counts of the DDK's CONFIGMG services (reasoned; 
  `verify/k98auxp.c` measured 8 and 12 stack bytes on 98 SE) and answer as 98 SE did: CR_INVALID_FLAG,
  CR_INVALID_DEVNODE or, for a devnode without children, CR_SUCCESS, each with the last error set to 0; the _Ex forms
  with a machine handle CR_CALL_NOT_IMPLEMENTED; a devnode with children still gives CR_CALL_NOT_IMPLEMENTED (a
  program cannot reach CONFIGMG's marks on 95; not measured on 98); the _Ex list functions, CM_Open_DevNode_Key_Ex and CM_Get_Version_Ex forward to the plain ones.
  Still stubs (CR_CALL_NOT_IMPLEMENTED): the class functions (CM_Enumerate_Classes, CM_Get_Class_Name,
  CM_Open_Class_Key and their _Ex forms), log configurations and resource descriptors, range lists, hardware
  profiles, device interfaces and every function that changes devices;
- SETUPAPI - device information sets over that tree (SetupDiGetClassDevs, ...Enum/Get/SetDeviceRegistryProperty,
  class keys) and INF files (SetupOpenInfFile & the Setup*Line/Field functions, with 98's parsing quirks). 242 of
  the 350 exports of Windows 98 SE's SETUPAPI (5.00.1671.1) are implemented (`aux95/setupapi`), the others are
  failing stubs with 98's argument counts. Reference measurements were also taken on the build machine by running
  Windows 98 SE's own SETUPAPI (and CFGMGR32) under wine as a black box (calling it, reading its results and output
  files; wine's version set to win98 so the DLL takes its Windows 9x paths); only results that do not depend on the
  machine (no Configuration Manager behind them) were used:
  - argument counts: every export was called with 16 zero arguments and the stack measured. All match 98 SE except
    what was wrong before: SetupDiGetClassDevsExA/W take **6** arguments on 98 SE (ClassGuid, Enumerator,
    hwndParent, Flags, MachineName, Reserved - the DeviceInfoSet parameter came with Windows 2000), so they now take
    6 here and in the KernelEx table for SETUPAPI 4.00; a program built with a later setupapi.h passes 7 - its
    DeviceInfoSet is then read as the machine name and its machine name as Reserved, and 4 bytes stay on its stack,
    exactly as on 98 SE. The 59 internal exports without an argument count in the import libraries (StringTable*,
    pSetupDi*, ...) now have stubs with the measured counts (`tools/k95dll.py` MEASURED), so programs that import
    them load as on 98; ConcatenatePaths (could not be measured) is still left out;
  - machine names: 98 SE's SETUPAPI hands every non-NULL MachineName ("" too, any length) to CFGMGR32's
    CM_Connect_MachineA (it imports it), and 98 SE's CFGMGR32 answers CM_Connect_MachineA/W and CM_Disconnect_Machine
    with CR_CALL_NOT_IMPLEMENTED whatever the arguments, without touching the handle (a stub: no API call made). So
    every *Ex function (SetupDiGetClassDevsEx, SetupDiCreateDeviceInfoListEx, SetupDiOpenClassRegKeyEx,
    SetupDiClassNameFromGuidEx, SetupDiClassGuidsFromNameEx, SetupDiGetClassDescriptionEx,
    SetupDiBuildClassInfoListEx, SetupDiGetHwProfileListEx, SetupDiGetHwProfileFriendlyNameEx) fails with
    ERROR_CALL_NOT_IMPLEMENTED for a machine name. Checked before the machine: a non-NULL Reserved
    (ERROR_INVALID_PARAMETER, all of them), a missing class without DIGCF_ALLCLASSES (SetupDiGetClassDevsEx), a NULL
    class name (SetupDiClassGuidsFromNameEx), bad flags (SetupDiOpenClassRegKeyEx, ERROR_INVALID_FLAGS). aux95
    CFGMGR32's machine functions now answer as 98 SE's; SP_DEVINFO_LIST_DETAIL_DATA_A is 42 bytes on 98 SE
    (RemoteMachineName[MAX_COMPUTERNAME_LENGTH + 3]) - the only cbSize its SetupDiGetDeviceInfoListDetailA accepts,
    so also here (60 for W);
  - adding to existing sets: SetupDiOpenDeviceInfo (a present device by instance ID, any case; the element already
    there is returned; ERROR_CLASS_MISMATCH into a set of another class; NULL and "" - ERROR_CLASS_MISMATCH in a set of a class, as on 98 SE; in a set without class
    the root of the device tree is added, which is reasoned from CM_Locate_DevNode, not measured: the probe's "NULL into
    a set without class" line measures it now), SetupDiCreateDeviceInfo (an explicit new ID: the
    device key is created under `HKLM\Enum` with ClassGUID, Class and DeviceDesc, and removed with its driver key
    when the set is destroyed unless SetupDiRegisterDeviceInfo registered it; DICD_GENERATE_ID fails with
    ERROR_INVALID_DATA and an existing device's ID is accepted, as on 98 SE - see the k98dev round below),
    SetupDiDeleteDeviceInfo, SetupDiGetDeviceInfoListDetail, install parameters, class install
    parameters, the selected device, SetupDiSetDeviceRegistryProperty (Windows 9x form: ID lists comma-separated),
    SetupDiCreateDevRegKey (device key, or a new Services\Class\<class>\NNNN driver key; an INF section's
    AddReg/DelReg with HKR = the key), hardware profiles (IDConfigDB FriendlyName<NNNN>), SetupDiInstallClass
    ([ClassInstall32], else [ClassInstall], into Services\Class\<name>; Services\Class\<ClassGUID> made too, empty -
    see the round-10 notes below), SetupDiGetINFClass; device interface
    functions find none (ERROR_NO_MORE_ITEMS, ERROR_NO_SUCH_DEVICE_INTERFACE). (SetupDiGetClassDevsEx cannot add to
    a set on 98 SE: it has no such parameter.) Not measured against 98 SE (its device functions need its own
    CFGMGR32 and Configuration Manager);
  - INF and files: SetupOpenAppendInfFile (LayoutFile= with NULL), %dirid% substitution with Windows 98 SE's
    directory IDs (see the k98dev round below), SetupGetTargetPath,
    SetupSetDirectoryId(Ex), SetupGetSourceFileLocation/Info/FileSize, SetupGetInfInformation and the
    SetupQueryInf*Information functions, SetupGetInfFileList, SetupGetFileCompressionInfo,
    SetupDecompressOrCopyFile (SZDD expanded here, cabinets through CABINET.DLL), SetupIterateCabinet, file
    queues (copy/delete/rename, sections, commit with every notification in the order deletes, renames, copies,
    scan; a file in use is replaced at the next start through WININIT.INI), the default queue callback and its
    prompts (own English message boxes), SetupInstallFromInfSection (CopyFiles, DelFiles, RenFiles, AddReg,
    DelReg, UpdateInis, RegisterDlls, UnregisterDlls), SetupInstallFilesFromInfSection, SetupInstallFile(Ex),
    InstallHinfSection, SetupInstallServicesFromInfSection (a section with a valid AddService line or a DelService
    line fails with ERROR_CALL_NOT_IMPLEMENTED: 9x has no service manager), SetupPromptReboot, disk space lists, source lists,
    SetupOpenLog/SetupLogError, SetupOpenMasterInf, IsUserAdmin (FALSE, see round 10)/DoesUserHavePrivilege (TRUE), MyMalloc/MyFree/
    MyRealloc. Measured against 98 SE and matched: the error codes for NULL handles where both of wine's
    version settings agree (SetupGetLineText, SetupFindFirstLine with no context, SetupGetSourceFileLocation/Info,
    SetupQueueCopy/CopySection/ScanFileQueue, SetupInstallServicesFromInfSection), SetupInstallFromInfSection
    succeeding with nothing to do (no flags, a NULL INF, a missing section), SetupSetSourceList (one of
    SRCLIST_SYSTEM/USER/TEMPORARY needed), SetupCreateDiskSpaceList (any flags), SetupLogError without a log (no
    error code), SetupDiGetActualSectionToInstall (9x: no .NT decorations, the INF not looked at, NULL buffer
    gives the size; a NULL name: see round 10). Where the two settings disagree (SetupGetFieldCount, SetupGetStringField,
    SetupGetIntField, SetupGetTargetPath and SetupOpenAppendInfFile with NULL) nothing was changed;
  - INF styles, syntax, sources and size requests (found in a second review, measured the same way with both of
    wine's version settings agreeing, `verify/k98dev.c` [INF styles, syntax, sources, NULL buffers]; were wrong
    before): a file with a [Version] Signature of $Chicago$, $Windows NT$ or $Windows 95$ is WIN4, any other OLDNT;
    SetupOpenInfFile refuses a file of a style not asked for with ERROR_WRONG_INF_STYLE (InfStyle 0 refuses all),
    then reports syntax errors with their line in *ErrorLine: a line before the first section
    (ERROR_EXPECTED_SECTION_NAME), a section line without "]" (ERROR_BAD_SECTION_NAME_LINE); an empty (0-byte) file
    is ERROR_FILE_INVALID, Ctrl+Z ends the text; *ErrorLine is written only when the call fails.
    SetupOpenAppendInfFile appends only WIN4 files (else ERROR_WRONG_INF_STYLE) and nothing to an OLDNT INF
    (ERROR_INVALID_PARAMETER); SetupDiGetINFClass refuses OLDNT files (ERROR_WRONG_INF_STYLE) and answers
    ERROR_NO_ASSOCIATED_CLASS for an INF without Class/ClassGUID; SetupGetInfFileList lists files by style even
    with a syntax error. SetupGetSourceFileLocation and SetupGetSourceFileSize look up the first field of a copy
    line (the destination name), the section form stops at the first file not found (ERROR_LINE_NOT_FOUND, the sum
    so far stored); SetupGetSourceInfo for a disk not in [SourceDisksNames] gives an empty path and tag file
    (TRUE) but no description. A NULL buffer is a size request that succeeds (TRUE, *RequiredSize set, any size
    argument) in SetupGetStringField, SetupGetLineText, SetupGetMultiSzField, SetupGetBinaryField,
    SetupGetTargetPath, SetupGetSourceFileLocation, SetupGetSourceInfo, SetupGetInfInformation,
    SetupQueryInfFileInformation, SetupQueryInfVersionInformation and SetupGetInfFileList (they failed with
    ERROR_INSUFFICIENT_BUFFER here before, which broke the usual two-call pattern); the SetupDi* functions keep
    failing with ERROR_INSUFFICIENT_BUFFER, as on 98 SE. SetupQueryInfVersionInformation without a key returns
    "key\0value\0...\0" (was "key=value"). SetupGetStringField for a field past the end fails with NO_ERROR. The
    error code left after success follows 98 SE where measured (cleared by SetupGetStringField, SetupGetTargetPath,
    SetupGetSourceFileLocation/Info, SetupQueryInfVersionInformation, SetupGetLineText by section and key; left as
    it was by SetupGetLineText with a context, SetupGetMultiSzField, SetupGetBinaryField,
    SetupQueryInfFileInformation, SetupGetInfFileList, SetupGetInfInformation);
  - file logs (were stubs): SetupInitializeFileLog, SetupLogFile, SetupQueryFileLog, SetupRemoveFileLogEntry,
    SetupTerminateFileLog. The log is an INI-style file written as 98 SE writes it - `target=source,checksum,,tag,
    "description"` (checksum in lower-case hex, OtherInfo dropped) - and read back as 98 SE reads it (field n of
    the value, quotes kept, a blank ends the value: so DiskTagfile comes back empty, DiskDescription gives the tag,
    OtherInfo the quoted description). The system log is <Windows>\repair\setup.log. Since round 10 this DLL
    writes the file itself (no profile functions; details there);
  - SetupCopyOEMInf (was a stub): <Windows>\INF\oem<n>.inf, an existing copy with the same contents used again,
    else the first free number; no media information added; SP_COPY_NOOVERWRITE with a copy there is
    ERROR_FILE_EXISTS; *DestinationInfFileNameComponent left untouched (all as 98 SE). 98 SE also writes a
    precompiled oem<n>.PNF; this DLL does not;
  - SetupSetPlatformPathOverride (TRUE, 9x has one platform), SetupGetInfSections (lower-case section names; 98 SE
    lists them in an order of its own, this DLL in file order), pSetupGuidFromString, pSetupStringFromGuid,
    pSetupMakeSurePathExists, pSetupGetField, UnicodeToMultiByte, MultiByteToUnicode (all ANSI, as on 98 SE).
  - the k98dev round on real systems (2026-12-15; `verify/k98dev.c` run on a pristine 98 SE, KernelEx off for the
    probe, and on plain 95 with KernelEx; on 98 SE it stopped in the file part, see below). Followed since, measured
    on real 98 SE unless marked "wine" (Windows 98 SE's own SETUPAPI called under wine, version win98, as a black
    box): (1) the W exports are stubs, as in 98 SE's ANSI DLL - KernelEx's own W implementations (a superset until
    now) are gone. Each stub returns what 98 SE's returns (wine, 16 zero arguments; the 4 probe lines with valid
    arguments on real 98 SE agree): FALSE/NULL with ERROR_CALL_NOT_IMPLEMENTED; INVALID_HANDLE_VALUE for
    SetupDiGetClassDevs(Ex)W, SetupDiCreateDevRegKeyW, SetupDiCreateDeviceInterfaceRegKeyW, SetupOpenInfFileW,
    SetupInitializeFileLogW and -1 for SetupGetLineCountW; 1 (DPROMPT_CANCEL) for SetupPromptForDiskW and
    SetupCopy/Delete/RenameErrorW; ERROR_CALL_NOT_IMPLEMENTED as the return value (last error untouched) for
    SetupDecompressOrCopyFileW and SetupGetFileCompressionInfoW. InstallHinfSectionW, SetupFreeSourceListW and
    SetupLogErrorW are real on 98 SE and stay. (2) Directory IDs: 98 SE's SETUPAPI does not use the SETUPX IDs of
    Windows 9x: 12 is SYSTEM\DRIVERS; 18 help, 20 fonts, 21 SYSTEM\viewers, 23 SYSTEM\color, 51 SYSTEM\spool (lower
    case); 50 <Windows>\system; 52 the spooler's printer driver folder (SYSTEM on 98 SE; wine: its spool folder) and
    55 its print processor folder (wine); 53 %USERPROFILE%, ERROR_ENVVAR_NOT_FOUND without one (98 SE has none);
    13, 22, 99, 16384+CSIDL and every other unknown ID give SYSTEM\unknown (16, 19, 26, 28, 16384 too: wine).
    (3) Directory ID 1 (and the default source root of an INF): an INF in the Windows folder or below has the
    system's setup source (HKLM\...\Setup SourcePath, without its trailing backslash; "A:\" when unset - wine),
    any other INF its own folder (wine: C:\windowsx\temp gives the INF folder, C:\windows\a\b the source); the
    real 98 SE answered C:\WINCD for an INF in C:\WINDOWS\TEMP. (4) Contexts of an appended INF's lines carry
    that file as CurrentInf (a handle of its own, accepted by every function taking a context) and the line's
    number within that file's part of the section (98 SE: "line 0, same Inf 0" for the first appended line).
    (5) SP_INF_INFORMATION's VersionData in 98 SE's layout (wine, buffers read back): per INF a 24-byte header
    (offset of the next entry from the structure's start, 0 in the last; the INF's last write time; WORD number
    of [Version] pairs; WORD path length with NUL; DWORD strings length; DWORD entry length), the path, then
    key\0value\0 pairs - the sizes now match 98 SE's (99 bytes for the probe's INF on 98 SE). SetupGetInfInformation
    by file name leaves NO_ERROR for both styles (wine left ERROR_LINE_NOT_FOUND for OLDNT files: a wine effect).
    (6) SetupDiGetClassDescription(Ex) with no class succeeds (what it returns is not known yet: the root class
    key's default value here, "" without one; the probe prints it now). (7) SetupDiOpenDeviceInfo with NULL or
    "": ERROR_CLASS_MISMATCH in a set of a class. (8) SetupDiSetDeviceInstallParams refuses DI_NOVCP without a
    FileQueue (FALSE; error code: see (17)).
    (9) SetupDiCreateDeviceInfo: DICD_GENERATE_ID fails with ERROR_INVALID_DATA, measured with "K98DEVTEST" and
    with "BAD\NAME" (98 SE leaves an empty Enum\ROOT\<name> key behind, which its Plug and Play then offered to the
    Add New Hardware wizard - not copied); the ID of an existing (started) device is accepted (98 SE then removed
    that device when the set was destroyed - its Plug and Play installed SWENUM again; here an existing device's
    element is that device and is never removed; a registry-only device gets an element over its key, also kept:
    reasoned, the probe measures that case now). (10) SetupDiGetHwProfileFriendlyName(Ex) of a profile that is not
    there: ERROR_INVALID_DATA. (11) CM_Get_Version answers 0x040B. (12) File queues (wine, the real 98 SE agrees
    where it got): copies go by source media (description, tag file, source root) in the order of each medium's
    first copy, also in SetupScanFileQueue; SPFILENOTIFY_NEEDMEDIA comes before a medium's first copy whether the
    file is there or not (tag file in lower case, NULL description/tag when none), FILEOP_SKIP skips that copy
    without STARTCOPY and the next copy of the medium asks again; STARTCOPY/ENDCOPY name the file actually read
    (B.TX_ when only the compressed one is there); SP_COPY_NOOVERWRITE with the target there sends
    SPFILENOTIFY_TARGETEXISTS (TRUE: replace); a STARTQUEUE answered with FALSE still gets ENDQUEUE. (13) The
    default queue callback answers STARTQUEUE with FALSE for the owner INVALID_HANDLE_VALUE (wine: 98 SE cannot make
    its progress window; its ENDQUEUE then waits for messages forever - the probe's hang). (14)
    SetupInstallFromInfSection takes only the flags 0x0006001F (98 SE's SPINST_ALL 0x1F, LOGCONFIG_IS_FORCED,
    LOGCONFIGS_ARE_OVERRIDES); others - the 0x3FF of later headers too - fail with ERROR_INVALID_FLAGS (wine).
    (15) SetupInstallServicesFromInfSection checks an AddService line first (wine): no install section named -
    ERROR_INVALID_PARAMETER, a missing one or one without ServiceType/StartType/ErrorControl/ServiceBinary -
    ERROR_BAD_SERVICE_INSTALLSECT (only a section with none of them was measured). (16) Disk space lists name
    drives in lower case ("c:", wine).
    Round 10 (2026-12-15, second real-system run of the same probe, `K98DEV_r9.EXE` at 22e6a49: 98 SE reached END,
    754 lines; 95 + KernelEx 95 764 lines). Followed: (17) SetupDiSetDeviceInstallParams refuses DI_NOVCP without a
    queue with ERROR_INVALID_FLAGS, and SetupDiGet/SetDeviceInstallParams clear the error code on success. The real
    98 SE probe line shows 0 because the probe reads the error code only after a later successful
    SetupDiGetDeviceInstallParams; the refusal's own code and the clearing were measured with 98 SE's SETUPAPI under
    wine on a set (verify-side test program, not in the repo: Get 1/0, Set(DI_NOVCP) 0/0x3EC, Set 1/0). The first
    round-10 change had made the refusal itself clear the code, which only matched the probe line by accident. (18) IsUserAdmin answers 0 on 98 SE. Whether that is
    general: the same 98 SE SETUPAPI answers 1 under wine (NT-style token functions), 0 on the real 98 SE, where
    the token functions do not work on any 9x system; so the answer follows the 9x security functions, not a
    setting of the measured machine (reasoned from these two runs, no disassembly). Now FALSE here. (19)
    SetupDiInstallClass with both [ClassInstall] and [ClassInstall32] installs [ClassInstall32], and the key
    Services\Class\<ClassGUID> is there afterwards (its contents were not measured: made empty here; an INF with
    only [ClassInstall] still installs that one - not measured). (20) A NULL context: SetupGetFieldCount and
    SetupGetIntField ERROR_INVALID_HANDLE, SetupGetStringField FALSE with NO_ERROR (also used for a context whose
    INF is not open: reasoned); SetupFindFirstLine with a NULL context succeeds (TRUE, NO_ERROR) when the line is
    there, nothing written. (21) SetupQueueCopy and SetupQueueCopySection (section there) with a NULL queue:
    ERROR_NOT_ENOUGH_MEMORY; SetupCloseFileQueue clears the error code. (22) SetupDiGetActualSectionToInstall with a
    NULL name succeeds with a required size of 4 (a smaller buffer fails with ERROR_INSUFFICIENT_BUFFER); 98 SE
    then copies 3 characters of no meaning, here an empty string; the probe no longer prints that buffer. The same
    98 SE DLL under wine answers 1 (an empty name), so the 4 is likely the length of whatever is at address 0 (on
    9x the VM's low memory is readable) and may differ between machines - not proven; 4 is copied as measured. (23)
    File logs: SetupQueryFileLog of an entry that is not there (or of a NULL handle) is ERROR_FILE_NOT_FOUND - the
    old code used GetPrivateProfileString with a "\x01" default, which 95 answered with something else (so it
    "found" every entry); SetupTerminateFileLog(NULL) is TRUE with NO_ERROR. The file's text: CR LF lines, an
    empty line before every section after the first (98 SE's file is 178 bytes: the 7 shown lines = 176 + one
    empty line), a target logged again keeps the first spelling of its key. When it is written: on 98 SE the file
    read while the log is still open shows every SetupLogFile entry, but not the removals made after them
    (SetupRemoveFileLogEntry of a.txt and of [T], a NULL target for [S]); the log is now read into the handle when
    opened and written by SetupLogFile with a target and, when changes are left, by SetupTerminateFileLog (whether
    98 SE writes the removals at the end could not be seen: the probe empties the file next; 98 SE's DLL under wine,
    whose profile functions write at once, shows the file empty at that point and the removals with the error codes
    of WritePrivateProfileString, so 98 SE does apply the removals - the real 98 SE file just did not show them yet;
    a log is kept per handle here, so two handles of one log do not see each other's unwritten changes, unlike the
    shared profile cache 98 SE goes through). 95's own profile
    functions had left the file as 66 bytes of zeros at that point. The probe's first file dump (taken right after
    the SetupLogFile calls) is no longer printed: on 98 SE it read 66 bytes of uninitialised disk data. (24)
    pSetupMakeSurePathExists(NULL) leaves the error code; pSetupGetField with a NULL context returns a pointer that
    is not NULL with the error code untouched (98 SE's points to no INF text; here ""), and the probe prints only
    "nonzero" for it. Left: the two steps where 98 SE blocks (SetupInstallFromInfSectionA with the default
    callback, and the SetupCopyOEMInf part after its 7th line - both TIMEOUT on 98 SE, while 95 goes on: kept, not
    copied); the empty Enum\ROOT\K98DEVTEST key of (9). This round was built and checked on the build machine
    only: the probe under wine with this DLL (xvfb) gives every line above as 98 SE answered (DI_NOVCP shows
    87 as the device step fails under wine, and SetupInitializeFileLog(existing) b7 under wine, for 98 SE's own DLL as well: wine effects); no VM run yet.
    Machine state, not differences: the device tree and counts, the spelling of the System class key (98 SE
    answered "SYSTEM" for the System class: the probe now prints the Services\Class key's own spelling, which this
    DLL returns), the setup source path behind directory ID 1. Kept different on purpose: a NULL callback for
    SetupInstallFromInfSection with SPINST_FILES (98 SE calls it and crashes, wine; here ERROR_INVALID_PARAMETER);
    98 SE crashes on a NULL queue in SetupQueueDelete/Rename/DeleteSection, SetupCommitFileQueue and
    SetupCloseFileQueue (these fail cleanly here); the empty key and the device removal of (9). Not followed yet,
    seen only under wine, waiting for the next 98 SE run: SetupInstallFile without an INF (wine: ERROR_FILE_NOT_FOUND
    for a plain file, ERROR_LINE_NOT_FOUND for B.TXT with only B.TX_ there), SetupDiOpenDeviceInterface (wine
    answers depend on aux95 CFGMGR32 under it), the number of oem<n>.inf files left by the SetupCopyOEMInf part
    (wine: one of the two is gone at the end; not reproduced with the same calls alone; 98 SE blocked before it).
  Still stubs (ERROR_CALL_NOT_IMPLEMENTED): driver lists and driver selection (SetupDiBuildDriverInfoList & co.,
  no INF search), SetupDiCallClassInstaller and the class installer/wizard/property sheet functions, class icons
  and image lists (98 SE's come from its own resources), removing/changing devices (SetupDiRemoveDevice,
  SetupDiChangeState, SetupDiUnremoveDevice, SetupDiDeleteDevRegKey - need Configuration Manager calls 95's
  CFGMGR32 cannot make), creating device interfaces, and the internal helpers other than the ones above. A created
  element's DevInst is not a Configuration Manager devnode (95's CFGMGR32 cannot create one), so CM_* calls on it
  fail where 98 has a phantom devnode. With Microsoft's SETUPAPI copied onto 95 and aux95's CFGMGR32 it would not
  work: aux95 CFGMGR32 lacks the _Ex class functions 98 SE's SETUPAPI imports (CM_Open_Class_Key_ExA,
  CM_Enumerate_Classes_Ex, CM_Get_Class_Name_ExA, CM_Get_Hardware_Profile_Info_ExA - stubs there);
- CABINET - FDI extracts none/MSZIP/LZX/Quantum cabinets and cabinet sets (the Quantum decoder is ported from
  libmspack, LGPL 2.1, notice in `aux95/cabinet/quantum.c`); FCI makes cabinets with every compression type 98's
  does: none, MSZIP, LZX (window 2^15..2^21) and Quantum (level 1..7, memory 2^10..2^21), with KernelEx's own
  compressors (`lzxc.c`, `qtmc.c`, match finder `lzmatch.c`; another compressor than Microsoft's, so the
  compressed bytes and sizes differ from 98's, the files in them do not - byte-identical output would need
  Microsoft's encoder); LZX folders carry the E8 call translation with a translation size of 12000000, as every LZX
  folder of the Windows 98 SE CD's cabinets does (their first frame header, measured; about 3.5% smaller on program
  files); FDITruncateCabinet removes a folder and the ones after it with their files. Extract and
  DeleteExtractedFiles (the helpers ADVPACK's ExtractFiles uses) work on the SESSION structure of the public cabinet
  headers (Wine's cabinet.h as the layout reference): the file list filled in cabinet order, extraction filtered by
  FilterList or the list's DoExtract flags, destination folders created, CurrentFile, FileSize/FileCount and the
  ERF set; DeleteExtractedFiles frees the list and leaves the files (reasoned; `verify/k98cab.c` prints every SESSION
  field). Checked on the build machine (`tools/cabtest.c`): all 6949 files of the
  Windows 98 SE CD cabinets come out byte-identical to 7-Zip's extraction; `cabtest -r` makes cabinets of 626
  files (59 MB: 161 kinds of files from the CD, plus empty, 1-byte, random, zero, pattern and far-repeat files at
  every window size) with none, MSZIP, LZX 15..21 and Quantum 10..21 (levels 1..7) and FDI, 7-Zip 25.01 and
  libmspack give back every file byte for byte, also after FDITruncateCabinet at each folder (the compressors
  keep the window plus hash chains in memory: about 13 MB for a 2 MB LZX or Quantum window, under 1 MB for
  32 KB). `verify/k98cab.c` with the aux95 DLL under Wine gives every file back with the expected CRC, the
  LZX/Quantum cabinets made on the build machine included, and EMBE8.CAB (x86-like code full of E8 calls, LZX
  with the translation). Still differing or
  unmeasured: the compressed sizes; Extract/DeleteExtractedFiles details;
  what 98's FCI does with a Quantum level or memory out of range (taken like a bad LZX window, FCIERR_MCI_FAIL)
  and how 98's FDITruncateCabinet lays out the file it leaves (here: header and names kept, the remaining
  folders' data moved up, the file written again; a folder number past the last leaves the cabinet as it is) -
  `verify/k98cab.c` logs these for the next 98 run. The FCI*.CAB files the probe leaves on 98 are cabinets from
  Microsoft's own LZX and Quantum compressors: `cabtest OUTDIR FCI*.CAB` on them is the only check of the Quantum
  decoder against Microsoft's encoder (no Quantum cabinet was at hand). Wine's own FDI (extrac32) fails on
  Quantum memory 10..14 cabinets from this FCI while 7-Zip, libmspack and this FDI read them (Wine's older
  cabextract-based decoder assumes a window of at least 32 KB); whether 98's FDI reads them is measured by the
  FCIQ1A/FCIQ7A/EMBQ3 parts of the probe;
- OLEACC - Active Accessibility: the standard objects of windows, their frame parts and the common controls
  (names from labels, mnemonics, roles, states, values, default actions, locations, children, focus, hit tests),
  AccessibleObjectFromWindow/Point/Event, AccessibleChildren, and LresultFromObject/ObjectFromLresult through
  COM marshaling, also between processes (IAccessible's type library, built from `aux95/oleacc/oleacc.idl` with
  widl, is a resource of the DLL and registered on first use). Windows 95 itself sends no WinEvents: clients that
  wait for events get them with Active Accessibility 1.2.3 installed (below), none without it;
- USP10 - Uniscribe as Windows 98 SE's version 1.0175 answers it (Opera 11 and 12 import it; KernelEx's own
  glyph-index GDI functions use it too). ScriptItemize has 98's two ways: with a NULL SCRIPT_CONTROL or
  SCRIPT_STATE, or left-to-right text without bidirectional characters, items follow scripts only; otherwise
  the bidirectional algorithm of that time runs, with its differences from today's (numbers keep level 2 in
  left-to-right runs, plus and minus are number terminators, neutrals before a number follow the paragraph).
  The script and direction of every UTF-16 code unit come from a table measured on 98 (`tools/k95usptab.py`
  turns `verify/k98uspc.c`'s output into `aux95/usp10/usp_chars.h`). ScriptShape maps through the font's own
  `cmap` (symbol fonts through U+F0xx, fonts without outlines through their ANSI code page), mirrors brackets in
  right-to-left items, takes Arabic presentation forms, composes Latin letters with combining marks, and fails
  with USP_E_SCRIPT_NOT_IN_FONT for a complex script the font lacks; ScriptPlace takes the widths from
  GetGlyphOutline with A never below zero; ScriptTextOut draws glyph indices with
  ExtTextOutW. The caret functions (ScriptCPtoX, ScriptXtoCP, ScriptGetLogicalWidths, ScriptJustify,
  ScriptApplyLogicalWidth, ScriptLayout) reproduce 98's arithmetic exactly, its oddities included. The
  ScriptString functions are built on these; ScriptStringOut draws a selection one pixel wider on the right of
  each selected character, never past the end of the text, as 98 does (`verify/k98usps.c`). The bidirectional
  pass also has 98's neutral rule after numbers: neutrals between a number and a right-to-left letter go
  right-to-left when a right-to-left letter comes before the number (not with `fNeutralOverride`). Thai and
  Indic digits are left-to-right (level 0 in a left-to-right paragraph), laid out right-to-left after a
  right-to-left letter. `fArabicNumContext` makes the digits 0..9 before the first letter of the first paragraph
  Arabic numbers (other digits and later paragraphs keep their class). Digit substitution (`verify/k98uspd.c`,
  measured with every flag combination and ten languages): with `fDigitSubstitute` ScriptItemize always takes
  the bidirectional path and keeps the flag in every item. Without `fContextDigits` European digits take the
  national digits of `uDefaultLanguage` (Arabic, Farsi, Urdu, Thai, Hindi, Tamil...; Bengali has none on 98,
  English and Hebrew neither) or stay script 4. With it the letters before them decide: Arabic letters give
  Arabic-Indic digits (0x11, also for Farsi or Urdu), Latin or Hebrew letters script 6, Thai or Indic digits
  their own digits (and digits that now share the script of the item before them join it); with no letter before
  them the national digits only when their script runs in the paragraph's direction (Arabic digits in a
  right-to-left paragraph, Thai or Devanagari digits in a left-to-right one). ScriptShape draws '0'..'9' of a
  national digit item as that script's digits, and ',' '.' '%' of an Arabic, Farsi or Urdu digit item as U+066C
  (U+060C in a font without it: 98's Arial), U+066B, U+066A (failing like any complex script when the font lacks them). ScriptRecordDigitSubstitution gives
  an installed locale English national digits, its own language as the traditional one and no substitution
  (`LOCALE_NEUTRAL` is the user's locale); ScriptApplyDigitSubstitution fails on an unknown DigitSubstitute value
  without changing anything. The kashida glyph of ScriptGetFontProperties is the narrowest extender of the
  font's OpenType JSTF table for 'arab' (98's Arial: glyph 0x467; GSUB plays no part, 98's Arabic forms come
  from the `cmap` presentation forms), else the `cmap` glyph of U+0640; a font without outlines that cannot show
  U+0640 has none (0xFFFF, width 0), and its wgDefault and its ScriptGetCMap answer for a character it lacks
  (S_FALSE) are its default character. ScriptGetGlyphABCWidth and ScriptPlace keep A at zero or more but leave
  C negative, as 98 reports Arial 48's extenders (0,11,-1). ScriptBreak: Windows 98 breaks Thai words with a
  dictionary (`verify/k98uspt.c`: "สวัสดี|ครับ", "ใจ|ดี|มาก", "การ|ทดสอบ|การ|ตัด|คำ|ภาษา|ไทย|ใน|คอมพิวเตอร์",
  nothing inside "ประเทศ", "โรงเรียน", "กรุงเทพ"). Microsoft's word list cannot be used; KernelEx's USP10 has
  libthai's (25110 words from libthai-data 0.1.29's thbrk.tri, LGPL 2.1 or later, notice and licence in
  `aux95/usp10/THAIDICT_LICENCE.txt`, converted by `tools/k95thaidict.py`) and splits each Thai run by maximal
  matching (fewest characters outside known words, then fewest words); a known word starts a word. The rules from
  the 98 log apply as well (libthai keeps compounds such as "ทำงาน" whole, which 98 splits): before a consonant
  after sara a, sara am, mai yamok or paiyannoi, before digits after Thai; before sara ai maimuan and sara ai
  maimalai after a Thai letter only where the words say so (98 does not break the nonsense "เเกไ"). No word ends
  before a mark or sara am, mai yamok and paiyannoi stay with the word before them. Under Wine against 98 SE's
  `k98uspt` log: 4 differing lines (only "แม่น้ำ", which 98's list splits and libthai's keeps whole), 20 with the
  rules alone; `k98uspt ... corpus` makes seeded sentences of libthai words for a wider comparison with 98 (3591
  of 5000 come out exactly as generated, 59 with the rules alone). Measured details that now match: after
  white space a Thai item marks a soft break without word stop; an item of more than one character starts a word
  whatever comes first (a mark there is invalid), a single character does not; sara am is no character stop; a
  tone mark or vowel mark after a tone mark and the same vowel mark twice are invalid; in Indic items a letter
  after a virama is no stop and the same mark twice is invalid; a mark that starts a combining item is no stop.
  Compared with 98's logs (integration build on the updated 95 OSR2 machine against stock 98 SE, same TrueType
  fonts and code pages, and under wine against the 98 logs of `verify/k98usp.c` and the `verify/k98uspf.c`
  fuzz/real-text runs): every ScriptItemize line of `verify/k98uspd.c` matches. (The 95 logs of `verify/k98uspt.c`
  that matched 98's line for line were taken on a 95 with Microsoft's USP10.DLL in SYSTEM - all95u has one, and
  KnownDLLs95 yields to it - so they measured Microsoft's code: KernelEx's rules alone cannot break "สวัสดี|ครับ".
  KernelEx's own DLL is compared above.) Still different, with the cause: `k98uspd` record 0439
  (Windows 95's NLS has no Hindi, so KERNEL32's IsValidLocale(0x439, LCID_INSTALLED) is 0 on 95 and 1 on 98 -
  the line's own `valid=` column, the probe's own call of KERNEL32's IsValidLocale (not hooked by KernelEx on 95), differs too; USP10
  answers for an installed locale what 98 does and fails like 98 for one that is not, as 98 does for 0401);
  `k98uspk` 14 lines, all machine state: MS Sans Serif's default character is 0x80 in Windows 95's SSERIFE.FON
  and 0x81 in 98's (dfFirstChar + dfDefaultChar of all six sizes read from both disks; MS Serif's SERIFE.FON is
  0x80 on both and matches), and GDI maps the missing "Microsoft Sans Serif" (and the absent Arabic faces) at 48
  pixels to Arial on 95 and to Tahoma on 98 - the probe's GetTextFaceA shows it before any USP10 call; 98's
  `Fonts` key lists Tahoma before Arial, the 95 machine's lists Tahoma last (installed later), so the font load order
  is the probable tie-break of GDI's mapper (not confirmed by reordering the key). With the same font the kashida, width and JSTF lines match (Arial 48 itself
  matches). In the fuzz logs two lines still differ where the old code matched (right-to-left runs of one Indic
  digit script separated by neutrals: 98 puts the neutral right-to-left, which contradicts the measured Thai
  digit-space-Devanagari digit case; no single rule fits both), plus the older differences: a few bidirectional
  itemizations with overrides, fNumericOverride/fNeutralOverride and format characters, and Thai words where 98's
  list and libthai's differ. The reserved U+09E4 is now a Bengali mark as on 98 (`tools/k95usptab.py`; 57 more
  fuzz lines match under Wine, none lost). UspAllocCache/UspAllocTemp/UspFreeMem and the _GetOtl*/_*Otl* helpers
  stay E_NOTIMPL stubs (their behaviour is undocumented; `verify/k98auxp.c` calls the allocators guarded on 98 SE),
  UspDllControl is an E_NOTIMPL stub with 3 arguments (`k98auxp args` under wine with 98 SE's USP10 as a black box
  measured 12 bytes, for the 98 SE CD's 1.0175 and for a 1.0325.2180.1, the parity reference's version). Windows 95's own
  fonts have no Hebrew, Arabic or Greek, so those scripts fail as on a 98 without such fonts.

Still open in these DLLs (each with what it needs):
- POWRPROF: the reading scheme functions answer as Windows 98 SE's (measured with `verify/k98auxp.c`, parity run
  1): GLOBAL_POWER_POLICY is the 176-byte user `Policies` of `HKCU\Control Panel\PowerCfg\GlobalPowerPolicy`
  followed by the 16-byte machine `Policies` of `HKLM\...\Controls Folder\PowerCfg\GlobalPowerPolicy`, POWER_POLICY
  the 80-byte user and 64-byte machine `Policies` of `PowerPolicies\<n>`; GetActivePwrScheme reads
  CurrentPowerPolicy, EnumPwrSchemes lists the user key's schemes that have both halves (name and description sizes
  with the terminating zero), GetPwrDiskSpindownRange reads DiskSpinDownMax/Min, IsAdminOverrideActive is FALSE
  without writing, an unknown scheme FALSE with the last error unchanged. 95 has neither key; while one is missing,
  the values 98 SE's setup left on the test machine answer (schemes 0, 1, 3, active 3, 3600/3 seconds). Nothing is
  written. CallNtPowerInformation answers level 4 (the capabilities) and 6, 10, 11 (STATUS_INVALID_PARAMETER) as
  98 SE. Still ERROR_CALL_NOT_IMPLEMENTED: Write/DeletePwrScheme, SetActivePwrScheme, WriteGlobalPwrPolicy,
  LoadCurrentPwrScheme, MergeLegacyPwrScheme, and GetCurrentPowerPolicies/ValidatePowerPolicies (98 adjusts the
  actions to the machine's capabilities - sleep button None, power button Shutdown on the 98 test machine - by rules
  one machine cannot show); CallNtPowerInformation 0, 1 and 12 (converted policies with run-time fields, idle
  state) stay STATUS_NOT_IMPLEMENTED (level 5: parity round 12, below). GetPwrCapabilities differs by hardware (98's test machine: no APM,
  FullWake and DiskSpinDown set; 95's: APM, S1, S5 - see parity round 14 below). DllInitialize (3 arguments: 98's DLL entry point),
  GetAlarmRunPrograms (4) and SetAlarmRunPrograms (2) are now exported with their ordinals as
  ERROR_CALL_NOT_IMPLEMENTED stubs (parity run 2: 98 SE exports them, 95 lacked them, so a program importing one
  could not load). 98's POWRPROF cannot be called outside 98 (its DllMain fails under wine), so the counts are the
  "ret N" of each 98 export (`tools/k95dll.py` MEASURED); their answers on 98 are not measured. Since parity round
  11 POWRPROF, HID and STI carry 98 SE's fixed file version (5.0.910.1900, 4.10.0.2222, 4.10.0.1998; below).
  Parity round 11: GetCurrentPowerPolicies and CallNtPowerInformation 0/1 cannot be copied from 98 SE's answers as
  they are: 98's output holds bytes that change from run to run (s98r7 against s98r8: "6f01e213"/"6f013833", a
  KERNEL32 address bff7363b, a lone 41h among untouched fill bytes) - uninitialised memory - and its other fields
  are the policies adjusted to the machine's capabilities by rules one machine cannot show. GetPwrCapabilities
  (98: no S states, no APM, FullWake and DiskSpinDown set; 95: APM, S1, S5) and CallNtPowerInformation 5 (98: AC
  on line, no battery) depend on what APM reports: `k98auxp` now prints an "info: GetSystemPowerStatus" line at the
  end of the POWRPROF part on both systems, so the next measurement shows whether the two machines' APM state
  differs (then the lines are hardware) or KernelEx's ApmPresent rule is wrong.
  Parity round 12 (s98r9 against u95m): that line is the same on both machines (AC 1, battery flag 128 = no system
  battery, percent 255). So CallNtPowerInformation(5) now answers 98 SE's 32 bytes for that state (STATUS_SUCCESS,
  AcOnLine 1, every other byte 0 - the same in all 14 parity runs of 98 SE; a smaller buffer STATUS_BUFFER_TOO_SMALL
  as level 4); any other state (a battery, AC off or unknown) keeps STATUS_NOT_IMPLEMENTED (not measured). The
  GetPwrCapabilities difference is not explained by that status: with an equal status 98 says no APM and 95's rule
  says APM - which power drivers each machine has is now logged ("info r12:" lines: the APM and ACPI devices and
  the VPOWERD / NTKERN keys); not changed before that. CallNtPowerInformation(12) (98: 52h, 0, -15, 0 in 13 runs - the
  idle detection state of 98's power manager) is not derived and stays STATUS_NOT_IMPLEMENTED.
  Parity round 14 (s98z against u95z): the "info r12:" lines show the APM BIOS devnode (Enum\Root\*PNP0C05\0000)
  and VPOWERD on both machines (98 also has NTKERN, the WDM power manager), so the difference is not the hardware:
  with APM present and the same status 98 SE's POWRPROF reports no APM. In that measured state (AC on line, battery
  flag 128) GetPwrCapabilities and CallNtPowerInformation(4) now answer 98 SE's 76 bytes (FullWake and DiskSpinDown
  only, the same in s98, s98l, s98m and s98z) and CallNtPowerInformation(12) 98's 16 bytes (82, 0, -15, 0; a buffer
  under 16 bytes STATUS_BUFFER_TOO_SMALL as levels 4 and 5); any other state keeps the APM rule (APM and S1 when
  APM reports a status, S5) and STATUS_NOT_IMPLEMENTED - 98 is not measured there.
- DHCPCSVC: no DLL yet, and IpReleaseAddress/IpRenewAddress stay ERROR_NOT_SUPPORTED. Releasing and renewing a lease
  on 95 goes through the VDHCP VxD's DeviceIoControl interface (what WINIPCFG uses), which is not documented; it has
  to be measured (WINIPCFG's calls traced on 95 with a VxD-call log, then the lease change checked with WINIPCFG
  under QEMU user-net) before an own DHCPCSVC can implement DhcpAcquire/Release and IPHLPAPI can use it. Not
  implemented by guessing.
- IPHLPAPI: SendARP, the Set*/Create*/Delete* entry functions, SetIpTTL, Add/DeleteIPAddress, NotifyAddrChange/
  NotifyRouteChange and the NTP time conversions stay ERROR_NOT_SUPPORTED stubs; the 28 internal *FromStack/*ToStack
  exports are left out (no argument count).
- SETUPAPI/CFGMGR32 with Microsoft's SETUPAPI 4.00 installed (DirectX and other updates bring it): programs KernelEx
  runs get KernelEx 95's own pair since the round after pre-release 3, see "SETUPAPI and Microsoft's older copy" below.
  Parity round 11, CFGMGR32 4.10.1422 (the copy a Microsoft update put on the 95 test machine; plain 95 with
  aux95's copy gives every k98auxp CFGMGR32 line as 98 SE, p95 log): its plain A functions are real, but all 92 _Ex
  and W exports are "mov eax,2Ch / ret N" stubs and CM_Reset_Children_Marks leaves the last error untouched (98 SE:
  0). For programs KernelEx runs, kexbases now stands in for those stubs as Windows 98 SE's CFGMGR32 answers
  (`apilibs/kexbases/k95/k95_cfgmgr32.c`). 98 SE's file shows (facts read, no code copied) that each of its 53
  _Ex forms that 4.10.1422 has as a stub is "machine handle ? CR_CALL_NOT_IMPLEMENTED (34h, last error untouched;
  CM_Get_Version_Ex: AX = 34h) : the plain function with the same arguments", and that its W forms,
  CM_Connect_MachineA/W and CM_Disconnect_Machine only return 34h (same argument bytes as 4.10.1422's stubs). So
  every _Ex form calls the installed DLL's plain function unless a machine handle is given, the 33 others return
  34h, and CM_Reset_Children_Marks sets the last error to 0 after the installed one (marks forms measured on 98 SE,
  machine case included). aux95's own _Ex forms now also answer 34h for a machine handle (they ignored it). Table
  kind 'u' (`tools/k95gen.py` OPTIONAL_OWN, `k95_tables.c` exports_update_stub): such an entry is kept only while
  an installed CFGMGR32 exports the name as such a stub (or not at all), so newer Microsoft copies and aux95's own
  are left alone. Left as 4.10.1422 has them: the six CM_Get_Interface_Device_List* exports 98 SE does not have,
  and CM_Get_Version, which reports CONFIGMG's version (0400 on 95; a version report, kept).
  Native 95 programs keep 4.10.1422 as it is.
  Parity round 12: CM_Get_Child_Ex without a machine handle left the last error 0 on 98 SE (s98m, the root devnode)
  and untouched through 4.10.1422's plain CM_Get_Child (u95m); 98's _Ex form only calls its plain function and its
  CFGMGR32 imports no SetLastError, so the 0 belongs to 98's CM_Get_Child. KernelEx's CM_Get_Child_Ex now sets it
  to 0 after CR_SUCCESS (the measured outcome); failures, and 4.10.1422's plain CM_Get_Child itself (a real
  function KernelEx does not replace), wait for `k98auxp`'s new "r12:" lines (plain CM_Get_Child of the root, a
  leaf, a bad devnode and a bad flag; CM_Get_Child_Ex of a leaf and a bad devnode).
  Parity round 14 (s98z against u95z): 98 SE's plain CM_Get_Child sets the last error to 0 for all four measured
  outcomes (CR_SUCCESS, CR_NO_SUCH_DEVNODE, CR_INVALID_DEVNODE, CR_INVALID_FLAG) and so does CM_Get_Child_Ex without
  a machine handle; 4.10.1422 leaves it untouched. KernelEx now stands in for 4.10.1422's real CM_Get_Child for
  KernelEx programs ('o' entry: the installed function, then last error 0) and CM_Get_Child_Ex does the same for
  every outcome; aux95's own copy sets it too and answers CR_INVALID_FLAG for flags as 98 SE.
- IPHLPAPI 4.00.1500 (a Microsoft copy on the 95 test machine): GetAdaptersInfo, GetNetworkParams, GetInterfaceInfo
  and others share "push 32h / pop eax / ret N" (ERROR_NOT_SUPPORTED) stubs, so KernelEx programs found no network
  adapter; GetBestInterface failed with 1003 for an address its own GetBestRoute answers, and GetRTTAndHopCount left
  the last error 0 for a host that does not answer (98 SE and aux95: 11010). After pre-release 7 kexbases stands in for
  those five (`apilibs/kexbases/k95/k95_iphlpapi.c`, which compiles aux95's implementation; `tools/k95gen.py`
  OPTIONAL_OWN, stub pattern in `k95_tables.c`). 4.00.1500's tables, statistics and route/ARP functions stay in use;
  its other stubs fail as aux95's do. Native 95 programs keep the installed DLL.
- MDAC 2.8's setup (DASETUP) faulted on 95 with updates in a run from an older build; the FreeLibrary fix in
  core (section above) ended that. Checked after pre-release 7 on 95 with updates: "Setup was Successful: 1",
  2.80.1022.3 over 2.62, ADO recordsets (sort, filter, save, reopen) and the ODBC Administrator work. The program list
  calls it "nothing to start" there because MDAC 2.62 had brought ODBCAD32 before.
- The registry (`verify/k98reg64.c`, 98 SE against 95): one key's values may total only about 60 KB on 95 (28880 bytes
  in 16-byte values, 52000 in 100-byte ones, 60000 in 1000-byte ones), then RegSetValueEx fails with error 14; 98 SE
  took every total tried (320000 bytes). For programs KernelEx runs this limit is gone, see "Large registry keys" below.
  One value may have 16300 bytes on 95, 16384 on 98: 95's own limit, it stays. Text (REG_SZ) of more than 64 KB was
  reported as written on 95 and stored with the low 16 bits of its length (65540 bytes as 4): for KernelEx programs
  RegSetValueExA and RegSetValueA now refuse text that does not end within 16384 bytes with error 87, as 98 SE does.
  3000 subkeys in one key work on both.

  **Large registry keys** (`apilibs/kexbases/k95/k95_regbig.c`, after pre-release 7). Both systems keep a key's values in
  one record of a 64 KB block of the registry file. 98 goes on in further records that hang below the key like hidden
  subkeys (names "1", "2", ...; seen in files 98's RegSaveKey wrote; 95 loads such a file, but shows the first record's
  values and the records as subkeys). KernelEx 95 does the same with ordinary subkeys: what does not fit goes to
  `<key>\K95~more\1`, `\2`, ... No system file or memory of 95 is changed. The A and W functions for values, key
  information and subkey lists, RegQueryMultipleValues, RegNotifyChangeKeyValue's comparison and KernelEx's own SHReg*
  functions put the parts together; a value goes where 98 puts it, so RegEnumValue's order is 98's too. The probe
  `verify/k98rbig.c` (growing, replacing, deleting, refilling, default values, files, W functions, 9000 small values)
  gives 98 SE's answers but for one point: the default value always stays in the key itself, and values at the end of
  the key's own part make room for it (98 puts it behind the others).
  Limits: programs without KernelEx (REGEDIT too) and 95's own DLLs (SHLWAPI's SHGetValue, SHDeleteKey, ...) see the
  first 60 KB and a subkey `K95~more`; deleting, saving, loading or exporting the key takes the parts along. KernelEx
  uninstalled: the same view. If two programs write the same value at the very moment the key overflows for the first
  time, the older data can stay. Keys that are not full cost one failing RegOpenKeyEx more per write, delete, missing
  value, subkey listed and key information (a call takes 1 to 3 microseconds in all on the test machine).

Exports keep Windows 98's names and ordinals; what is not implemented fails cleanly (`tools/k95dll.py` generates
those stubs). Core loads them from the KernelEx folder
for names listed under `HKLM\Software\KernelEx\KnownDLLs95` (`aux95/knowndlls95.reg`) - on 95 only, and only
while the system has no DLL of that name, so a real one installed later (e.g. by Internet Explorer 5) wins.
As on 98, a DLL of that name in the program's own folder or the current folder comes first (98 searches both
before the system folder), so a program that ships its own SHFOLDER.DLL or CABINET.DLL gets it. Those checks
(GetFileAttributes of both folders) are KernelEx's own and leave the caller's last error as it was (parity round 11:
`LoadLibraryA("MSCMS.DLL")` left ERROR_FILE_NOT_FOUND on 95, k98gdi [icm2]; 98 SE leaves it untouched).
Components Microsoft shipped as updates for Windows 95 (Internet Explorer 5.x, DirectX, Windows Installer, MDAC,
the Visual C++/VB runtimes, TAPI 2.1) are installed from Microsoft's own packages - KernelEx ships none.
The same holds for COMCTL32: 4.70 answers none of the W messages of its list view, tree view, header, tab
control, status bar, toolbar and tooltip, so a Unicode program that fills these controls (SISContents' tabs,
BurnAware in Windows 2000 mode) needs Microsoft's COMCTL32 update or Internet Explorer 5 on 95.
Programs of the KernelEx program list that need such a component on plain 95 (each cause proven from the program's
files or its own message): Foxit Reader 4.3 and PHP 4.3 (MDAC's ODBC32), Python 2.5, Cole2k and OpenOffice 3.2.1
(Windows Installer 2.0), Avast 4.8, MDAC 2.8 and ALShow 1.7 (Internet Explorer 4 or later), ArtWeaver 0.5 (HTML
Help), Eraser 5.8.8 (CRYPT32's CryptProtectData) and Shockwave 10 in Windows 98 mode (CRYPT32). AptDiff 1.1's setup
asks for "Windows version 4.1 or later": in KernelEx's Windows 98 mode it installs and runs as on 98. K-Lite 5.9.0
needs DirectX 9 (its ffdshow.ax imports d3d9.dll): on plain 95 with DirectX 8.0a the setup asks about the old DirectX,
then cannot register ffdshow.ax (RegSvr32 exit code 3) and stops in silent mode; with DirectX 9.0c installed as below
it installs in its Windows XP mode as on 98, and its Codec Tweak Tool and Media Player Classic HC open. Real Alternative
2.0.1's setup stopped at a typed default registry value, which is now emulated (above); in the final program list it
installs on 95 as on 98 SE, and its "RealMedia Settings" window opens in the Windows 2000 mode on both.
The final program list (KernelEx 95 at gaps-integ 3a3eaa4, plain Windows 95 OSR2 against Windows 98 SE, 123 runs:
82 identical) leaves these differences besides the ones above, each traced to its cause:
- Windows Installer, which plain 95 lacks: Acrobat Reader 7.0.9 (its package carries only the NT installer
  redistributable; its MSI also needs Internet Explorer 5.01, which stops it on 98 SE too), Graphviz 2.28 (its MSI;
  its dot.exe also needs the Visual C++ 2008 runtime, which the MSI does not ship), Java 1.5.0_22 (its setup runs
  Microsoft's 9x installer redistributable, which ends at a restart prompt), Wings3D 1.0 (its bundled Visual C++ 2005
  runtime is an MSI).
- other Microsoft components plain 95 lacks: Flash Player 11.2 (its setup imports mscms.dll, ICM 2.0 - KernelEx 95 has
  its own since ICM2, above, not yet run on 95 -, and CRYPT32),
  FileZilla 2.2.22 (MFC 7.1's toolbar code always uses the Internet Explorer 4 size of REBARBANDINFO, which 95's
  COMCTL32 4.70 refuses, so the main window was never created; since this round KernelEx converts these bands for
  4.70 - "Rebar bands" above - not yet run on 95), Windows Media Player 7.1 (its
  package requires SHDOCVW.DLL 4.71, Internet Explorer 4), SMPlayer's first-run web page (ShellExecute of an http URL
  answers 2 on plain 95 with or without KernelEx: opening web links needs Internet Explorer 4 or later; the player
  itself works), SyncBack 3.2's setup (Inno Setup asks for Verdana and Tahoma, which 95 lacks: the welcome text is laid
  out a few pixels differently), the Tahoma font in general (ArtWeaver 0.5 warns). KernelEx does not add or
  substitute Tahoma and Verdana: Windows 95 has no per-process fonts (AddFontResourceEx with FR_PRIVATE is Windows
  2000's), so a font KernelEx installed would be seen by every program, also those made for 95 (font lists, GDI's
  face matching), and mapping "Tahoma" to another face for KernelEx programs only would show different glyphs under
  Tahoma's name (ArtWeaver checks that the face exists, not how it looks). Freely licensed candidates were checked:
  Wine's own Tahoma replacement (LGPL 2.1 or later) exists, but its metric compatibility is not measured; for
  Verdana no freely licensed metric-compatible font is known (DejaVu Sans, from Bitstream Vera, is similar but not
  metric-compatible). Microsoft gave Verdana away in its Core fonts for the Web; the setup's update page lists both
  fonts when they are missing, and the user installs them as on 98 SE.
- INDICDLL.DLL: 98 SE's exports ordinals 1-7, 95's 1-3 (no names). No Windows 98 SE system file imports it; its
  only user is 98's own INTERNAT.EXE (the keyboard language indicator), which loads it by name at run time - the
  two belong together, and 95's INTERNAT works with 95's INDICDLL. Nothing to fill in; no program of the list uses it.
- locales: done for what the 98 SE log holds - see "Locale data" below.
- the ASPI layer each Windows ships: Windows 95's WNASPI32.DLL (1996, 16 KB) leaves HA_Unique in SC_HA_INQUIRY at 0,
  and InfraRecorder 0.50 takes byte 3 of it as the number of targets to scan, so it finds no drive ("unable to find
  any disc devices"); Windows 98 SE ships another build (1999, 36 KB), and the 98 test machine had Adaptec's 2002 ASPI,
  which answers 8. Both find the same drives with SC_GET_DEV_TYPE. Not a KernelEx matter: a newer ASPI layer helps.
- installers that refuse Windows 95 on purpose: Internet Explorer 6 SP1 in the default mode (its wizard accepts only
  Windows 98 or later; it works in Windows 98 mode, see its section below), XP Codec Pack 2.5.0 in the default mode (its NSIS script reads the
  registry value HKLM\Software\Microsoft\Windows\CurrentVersion\VersionNumber, 4.00.1111 on 95, and stops with
  "Windows 98 or newer needed!"; in Windows 98 SE mode it now reads 98 SE's value - see "Version values in the
  registry" below; not yet rerun on 95).
- not 95-only: MSN Fireplace 2011 needs NETAPI32's NetWkstaGetInfo and NetApiBufferFree (its REALbasic plugin
  MBSSystemInformationPlugin imports them); 95's and 98 SE's NETAPI32 export only Netbios and KernelEx 4.5.2 adds
  neither, so it shows a runtime error on 98 SE as well (on 95 its unpacking had not finished when the test looked).
- test artifacts: VLC 2.0.5 shows its first-run privacy dialog on 95 because the 98 test image already held a VLC
  profile; the Acrobat Reader "unexpected error" box comes from the test starting the NT installer redistributable.
- fixed after pre-release 5: TopOCR 2.4 (Armadillo-protected) showed "Error while unpacking program, code 2". Its parent
  process debugs the child, and Windows 95 puts stubs before the KERNEL32 functions GetProcAddress gives to a debugged
  process. The stub's return address lies in KERNEL32, so KernelEx took the caller for a system module and left
  GetProcAddress to Windows 95: every function KernelEx adds was missing in a program under a debugger. Armadillo copied
  the first bytes of IsDebuggerPresent without checking the NULL. KernelEx now reads the real caller from the stub's record
  (`core/internals.cpp`, debug_stub_caller95, Windows 95 only); `verify/k98dbgp.c` answers as on 98 SE, and TopOCR shows
  its key window as there. (It fails the same way on a Windows 95 without KernelEx, which has no IsDebuggerPresent.)

Fixes these needed in core: API tables for a DLL Windows 95 relocates per process (IMM32) keep offsets, not one
process's addresses (`core/apilib.cpp`); KnownDLLs95, where a DLL of that name in the program's own folder or the
current folder wins (`core/resolver.cpp`); MSVCRT's bound imports (`rebind95` in `core/resolver.cpp`).

### Version values in the registry

KernelEx's Windows 98 SE mode changes GetVersion/GetVersionEx, but on Windows 95 the key
HKLM\Software\Microsoft\Windows\CurrentVersion still holds VersionNumber "4.00.1111", Version "Windows 95",
SubVersionNumber " C" (OSR2.5) and ProductName "Microsoft Windows 95"; setups that read them (XP Codec Pack 2.5.0)
refused 95 even in Windows 98 mode. On Windows 98 SE every program reads 98's values, whatever its mode. Now, on
Windows 95 only, a process whose EXE gets another version than Windows 95's through its KernelEx mode (Windows 98 SE,
ME and the NT modes - not the default and Windows 95 modes) reads stock Windows 98 SE's values through
RegQueryValueExA/W, RegEnumValueA/W and RegQueryMultipleValuesA: VersionNumber "4.10.2222", Version "Windows 98",
SubVersionNumber " A ", ProductName "Microsoft Windows 98" (measured from a pristine 98 SE registry; REG_SZ on both).
Nothing is written: REGEDIT, 95's own components, programs in the default or 95 mode and programs KernelEx does not
run see 95's stored values. 9x key handles have no name, so the key is recognised by its contents (counts, longest
lengths, VersionNumber, ProductId, FirstInstallDateTime, SystemRoot equal to a handle opened to that key). Not
covered: SHLWAPI's SHGetValue/SHQueryValueEx (Windows' own SHLWAPI calls ADVAPI32 directly, so they give 95's values)
and a remote registry. The mode comes from KernelEx core's new `kexK95ExeVersion` (the GetVersion the EXE's own
configuration gives). Probe `verify/k98verr.c` (run per mode; on 95 in Windows 98 SE/2000 mode its lines must equal
98 SE's); under Wine with the k95 functions (`tools/verregtest.c`): mode 95 gives the plain probe's log, modes 98 and
2000 give 98 SE's values for the key and leave a control key with the same value names unchanged. Not yet run on 95
or 98.

## Results

`verify/k452test.c` checks what KernelEx 4.5.2 adds (Unicode files/registry/windows, extended TLS,
TryEnterCriticalSection, thread pool, timer queues, registered waits, GetProcessId, OpenThread, VirtualAllocEx,
GetAncestor, the monitor API, SHGetFolderPath) through static imports:

| System | Result |
|---|---|
| Windows 98 SE, stock KernelEx 4.5.2 | 47 passed, 2 failed |
| Windows 98 SE, this build | 47 passed, 2 failed (the same checks) |
| Windows 95 OSR 2.5, this build | 47 passed, 2 failed (the same checks) |

The two failures are Unicode window text with characters the ANSI code page cannot hold - a Windows 9x limit.

The Windows 98 API level is measured with more programs, each run on stock Windows 98 SE and on Windows 95
with this build:

| Test | Windows 98 SE (Microsoft's code) | Windows 95 + this build |
|---|---|---|
| `verify/k98api.c` (98 functions of the system DLLs) | 52 ok, 1 failed | 52 ok, 1 failed - the same check (98's GetCalendarInfoA) |
| `verify/k98shlw.c` (SHLWAPI 5.0, ~800 results) | reference | the same lines except each machine's file associations |
| `verify/k98aux.c` (the DLLs 95 lacks) | all load | all load (KernelEx's aux95 DLLs) |
| `verify/k98iph.c` (IPHLPAPI) | reference | the same tables and parameters; interface numbers are each stack's own |
| `verify/k98ui.c` (clipboard sequence, BlockInput, MNS_NOTIFYBYPOS) | reference | the same behaviour (window handles differ) |
| `verify/k98mon.c` (monitor and display API, GetSystemMetrics 0..90, GetSysColor, wheel settings) | reference (parity run 2026-12-19) | 33 lines differed; fixed to 98's answers except GetVersion, SM_MOUSEPRESENT/SM_MOUSEWHEELPRESENT and the machine's device IDs (see Monitors above); rerun on 95 2026-12-19: the same, except ENUM_REGISTRY_SETTINGS' fields (DM_DISPLAYFLAGS where 98 has DM_LOGPIXELS - fixed in round 3, not rerun), the device IDs and monitor name (95 enumerates PCI as `PCI\VEN_1234&DEV_1111\...` without SUBSYS/REV, driver Display\0001; its monitor has no FriendlyName: machine state) and SystemParametersInfoW (KernelEx's on 98 too); s98r2 vs u95c (reviewed in round 4): the round-3 fix holds (EnumDisplaySettingsExA -1/-2 fields and dmLogPixels 96 equal); the 8 lines left are SM_MOUSEPRESENT 75/1 and SM_MOUSEWHEELPRESENT (GetSystemMetrics 75 and the SM_MOUSEWHEELPRESENT line) 1/0 - the mouse drivers' values -, the three device ID/monitor name lines (machine state) and SPI_GETWHEELSCROLLLINES (W) (stub on stock 98) - all noise as described in Monitors above |
| `verify/k98u32n.c` (GetMouseMovePoints(Ex), USER32's OnNow thunks) | reference (2026-12-19) | GetMouseMovePoints fixed to 98's answers; Ex is KernelEx's on both; the thunks' leftover values not copied; rerun (s98r2 vs u95c, reviewed in round 4): GetMouseMovePoints equal, the rest exactly these two (GetMouseMovePointsEx missing on stock 98 - KernelEx's own on 98 too -, UserSetDeviceHoldState/UserTickleTimer 98's moving leftover values 5863/16120/16124 against 0) - noise; round 6 (s98r4 vs u95e): GetMouseMovePointsEx (KernelEx's, missing on stock 98) by design; UserSetDeviceHoldState now 5863 as 98 SE (repeatable in every context); UserTickleTimer(0/1) is a moving millisecond clock on 98 SE, kept 0 until the appended "clock:" lines are measured on 98; round 14 (s98z "clock late:"): GetTickCount's low word, given since |
| `verify/k98stes.c` (SetThreadExecutionState sequence; `hold`/`sys`/`none` screen-saver runs) | reference (`seq`, 2026-12-19) | `seq` same as 98; `hold`/`sys`/`none` (logs s98x/u95x): SPI_GETSCREENSAVERRUNNING answered and ES_SYSTEM_REQUIRED no longer holding the saver (round 5, not rerun); 95's own saver start time in `none` varies 60/120 s (95 USER); `seq` has 2 new SPI_GETSCREENSAVERRUNNING lines (not run) |
| `verify/k98win2.c` (RealChildWindowFromPoint, GetWindowInfo, InSendMessageEx, GetWindowModuleFileNameA, TrackMouseEvent, SendInput) | reference (2026-12-19) | fixed to 98's answers; rerun on 95 2026-12-19: only the TME_QUERY line after TME_LEAVE still differed (COMCTL32's query looks only at hwndTrack) - fixed in round 3, not rerun. Round 5: RealChildWindowFromPoint (95 fallback, common/k95imp.c) set last error 0 when it returned a child (95's helper calls inside it; 98 leaves it untouched in every case) - it now keeps the caller's last error. Round 6: 'SendInput(NULL array, count 1)' 98 = 1 only in s98f; s98, s98b, s98d (same probe source) and every 95 run answer 0 - not repeatable on 98 (where its 1 comes from with a NULL array is not known; the probe source did not change), not a round-5 regression; not copied. Round 7: s98g answered 1 again - 98 SE now 0 in three boots (s98, s98b, s98d) and 1 in two (s98f, s98g), with the same probe order before it in s98 and s98f - still not repeatable; a count of 1 with a NULL array means 98 took an INPUT from address 0, which a Win32 program cannot rely on; kept 0. |
| `verify/k98dev.c` (CFGMGR32, SETUPAPI) | reference | INF results identical; the devices are each machine's own. 2026-12-15 on real systems: on 98 SE the probe hung after its file queue (the default queue callback's ENDQUEUE without a progress window waits forever; before that, 98's Plug and Play reinstalled SWENUM and offered K98DEVTEST to the Add New Hardware wizard, see SETUPAPI above), on 95 it ran to the end; of the first 553 lines 82 differed - fixed or explained in the SETUPAPI text above. The probe since runs every part in a thread with a 30-second watchdog ("TIMEOUT in <step>", the part's windows listed and cancelled, the thread ended), logs exceptions, runs the NULL-callback install in a child process, answers NEEDMEDIA itself (DOIT when the file is there), no longer sends ENDQUEUE to the default callback (and answers STARTQUEUE/ENDQUEUE itself around the install), no longer creates a device info with a real device's ID (a registry-only device under the enumerator K98ENUM instead) and removes Enum\ROOT\K98DEVTEST at once; it now also prints the Services\Class key spelling, the class description for no class, NULL into a set without class, the flags SetupInstallFromInfSection refuses, directory IDs 16/19/26/28/55/16384, TARGETEXISTS paths; it no longer prints FILEPATHS.Flags for deletes, renames and TARGETEXISTS or the answers to END notifications, ENDCOPY of the direct default-callback line included (undefined on 98 SE); a run cleans its output folder first. Not yet run on 98 or 95 in this form. On the build machine, 98 SE's SETUPAPI run under wine (with aux95 CFGMGR32, `-DK98DEV_NO_FILES`, wine set to win98) gives the original INF lines as on real 98, and the same machine-name, argument-check, file-log, SetupCopyOEMInf and helper lines as aux95 SETUPAPI, except the documented differences (W stubs, section order of SetupGetInfSections, NULL-context error codes, results that need 98's own CFGMGR32, directory IDs, appended-INF contexts, VersionData size). The [INF more] and [INF styles, syntax, sources, NULL buffers] lines were compared after the second review's fixes |
| `verify/k98cab.c` (CABINET: CD cabinet sets, every FDI notification, FCI) | reference (5.00.2147) | identical except the module address and how often FCI's progress callback is called |
| `verify/k98auxp.c` (parity round: CFGMGR32 mark functions, POWRPROF schemes and PowerCfg keys, USP10 allocators, HID, STI, IPHLPAPI GetAdapterIndex/GetRTTAndHopCount; `k98auxp args` on 98 SE only) | run (parity run 1; STI, HID, CFGMGR32 marks, IPHLPAPI, POWRPROF reading copied from it; `args` not run on 98 SE - under wine 98 SE's USP10 gives UspDllControl 12 bytes, 98's POWRPROF does not load there (its DllMain fails), so its counts are the "ret N" of its exports) | run on 95 with updates: CFGMGR32 (4.10.1422), IPHLPAPI (4.00.1500), USP10 are Microsoft's there, so those lines measured Microsoft's DLLs (under Wine with the aux95 DLLs: CFGMGR32 mark functions 8/12 argument bytes, HID/STI as described above; IPHLPAPI cannot run under Wine - aux95's WsControl path overflows Wine's stack, also before this round) The probe now prints, for each DLL, whether it came from the system folder and its file version, so a log shows whose DLL answered. Parity run 2: CFGMGR32 "from the system folder: yes, 4.10.0.1422" and IPHLPAPI "yes, 4.0.1500.1" on 95u - Microsoft's DLLs installed there, so the mark-function last errors, the _Ex values 2Ch, CM_Get_Version 0400 and GetRTTAndHopCount's last error are their answers (machine state); GetPwrCapabilities and the adapter lines are hardware. POWRPROF, HID and STI are KernelEx's ("no") with the same answers as 98 SE apart from what "Still open" lists; the three missing POWRPROF exports are added. `k98auxp args` under wine: 98 SE's USP10 UspDllControl 12 bytes; KernelEx's DLLs 12/16/8/12. s98r2 vs u95c (reviewed in round 4): every line left is one of these - CFGMGR32 mark functions, their _Ex forms, CM_Get_Device_ID_List_Size_ExA and CM_Get_Version(_Ex) (Microsoft's CFGMGR32 4.10.1422 on the 95 machine), POWRPROF's file version and GetCurrentPowerPolicies / CallNtPowerInformation 0, 1, 5, 12 ("Still open" above), the PowerCfg keys (absent on 95: machine state; the reading functions answer 98's values), GetPwrCapabilities and CallNtPowerInformation 4 (hardware), HID/STI "from the system folder: no" and "file version: none" (aux95 DLLs, open decision), IPHLPAPI's version line, GetInterfaceInfo 0 adapters, GetAdapterIndex of its adapters and GetRTTAndHopCount's last error for an unreachable host (Microsoft's IPHLPAPI 4.00.1500 on the 95 machine, network setup) - nothing new to fix Parity round 11 (s98r8 vs u95l, 65/186 lines): 98 SE's log ends in STI's first "values" block - its ANSI object faults on the short-buffer GetDeviceValue (s98l fault box; not copied, the call is now guarded); every STI line 98 printed before that, and every non-"values" STI line of its round-7 log, equals 95's, so the ~120 STI lines only 95 printed are unmeasured on 98, not differences. Fixed: CFGMGR32 4.10.1422's _Ex stubs and CM_Reset_Children_Marks' last error for KernelEx programs (kexbases, above), version resources of POWRPROF/HID/STI. Left: the system-folder lines (by design), CM_Get_Version(_Ex) 0400 (CONFIGMG version), POWRPROF GetCurrentPowerPolicies/CallNtPowerInformation 0/1/5/12 and GetPwrCapabilities (uninitialised bytes in 98's answer, unmeasured rules, APM state - new "info: GetSystemPowerStatus" line), the PowerCfg keys (98 setup's registry; native 95 programs must not see new keys), IPHLPAPI (Microsoft's 4.00.1500 stubs, above). |
| `verify/k98cab.c` LZX E8 header lines, EMBE8.CAB, Extract/DeleteExtractedFiles | parity run 1: the 2766 lines identical on 98 SE and 95 with updates, both measuring Microsoft's CABINET 5.00.2134.1 (its GetDllVersion string and load address on both; aux95's reports 98 SE's 5.00.2147.1, so on 95 an installed Microsoft copy answered and KnownDLLs95 yielded to it), and both faulted right after the second DeleteExtractedFiles, where "Extract EXTRACTFILES (no list)" came next (Microsoft's code, a crash not to copy). The probe now runs that case last, with a line before the call, so the remaining Extract cases are measured | the aux95 DLL was not measured on 95 (it is not loaded there); under Wine with it: E8 on with 12000000 for KernelEx's LZX folders, EMBE8.CAB extracted with CRC 25b0d09a, the Extract lines as reasoned (the no-list case extracts every file and gives S_OK). Parity run 2 (reordered probe): the 2779 lines identical on both, again Microsoft's CABINET 5.00.2134.1 on both (same GetDllVersion string and module base 75A00000), and both fault in "Extract EXTRACTFILES (no list)", the call after the marker line - the same crash in the same Microsoft DLL on 98 SE and 95, not KernelEx code |
| `verify/k98uspt.c corpus` (5000 seeded sentences of libthai words) | parity run 1 | parity run 1 on 95 with updates: identical apart from the GetVersion line (Microsoft's USP10.DLL in SYSTEM there, so it measured Microsoft's code, not aux95's). Parity run 2: the same (k98uspt and the corpus: only the version line) |
| `verify/k98cab.c` new parts (FCI with LZX/Quantum: layout and files; LZX/Quantum cabinets from KernelEx's FCI extracted by FDI, also with a Quantum memory outside 10..21; FDITruncateCabinet with every file callback logged; `k98cab qbad 0..3`) | not run yet | not run yet (under Wine with the aux95 DLL: every file extracted with the expected CRC; `qbad` 0..3 FCIERR_MCI_FAIL) |
| `verify/k98acc.c` (OLEACC: texts, standard objects of 11 control types, WM_GETOBJECT in and between processes) | reference (4.02.2209) | identical |
| `verify/k98kn.c` (KernelEx-served DLLs vs the program's own copy, own and current folder) | reference | identical |
| `verify/k98il.c` (ImageList_Read and the flag bits of image-list streams, 8 colour formats) | reference (5.80) | identical for every bit 0x0100-0x1000 and 0x4000-0x8000; 0x2000 was refused as by 95's 4.70 and is now read for lists with a mask as by 5.80 (not yet measured on 95; the probe now also prints flag combinations) |
| `verify/k98crt.c` (MSVCRT's wide file functions, where its KERNEL32 imports point) | reference (MSVCRT 6.0) | identical (before: 95's bound MSVCRT 5.0 called KERNEL32's W stubs, errno 9/22) |
| `verify/k98ccw.c` (W messages of 8 common controls) | reference (5.80): all answered | not answered by 95's COMCTL32 4.70 for 7 controls; KernelEx 95 leaves this to Microsoft's COMCTL32 update |
| `verify/k98ct3.c` (GetStringTypeW CT_CTYPE3, all 65536 characters, NT2K mode) | reference (SHLWAPI 5.0's GetStringType3ExW) | measured: 63607 characters the same, no fault (before: SHLWAPI 4.70's PathGetArgsW was called - access violation). Since the CT_CTYPE3 table: measured on 95: all 65536 characters and the count 0 and -1 cases the same as 98 |
| `verify/k98psapi.c` (KernelEx's PSAPI: EnumProcesses, EnumProcessModules, module names, GetProcessId) | reference | identical (before: GetProcessId wrong, this process's first module PSAPI.DLL) |
| `verify/k98shw.c` (the 73 W functions of SHLWAPI 4.70, one process each) | reference (SHLWAPI 5.0) | identical (before: 35 crashed or differed) |
| `verify/k98regv.c` (registry values without data) | reference | identical |
| `verify/k98msgw.c` (message-only windows) | reference | measured: the same except SetParent(HWND_MESSAGE) (95 refused it), the size of a WS_EX_TOOLWINDOW window (held to the minimum tracking size; now held only to twice its sizing border, which leaves 98's 10x10 as it is - the first round-2 version still counted the caption and gave 10x42 under Wine), FindWindowEx(NULL/desktop) after the last top-level match (went on into the message-only windows) - all three now as 98 (checked under Wine with `tools/msgwtest.c`, not yet on 95); not a difference: the nonzero "IsWindow after DestroyWindow" value (a USER-internal address) on both - a probe bug, gcc called IsWindow before DestroyWindow (round 4 calls them in turn and prints 0/1); 98 SE itself is not stable with message-only windows, which Microsoft documents for Windows 2000 and later: the
round-4 probe (no child window) faulted on 98 SE in 4 of 4 runs - with KernelEx installed at USER.EXE 0005:280E when
it destroyed a message-only window, and with KernelEx disabled for the probe at USER.EXE 001C:13B8 right after
GetParent (in GetAncestor); earlier runs of the same steps finished. 98's USER takes the HWND_MESSAGE parent without
a check, and what it then does depends on memory it should not touch, so its answers are a reference only where
they are repeatable; 95 gives the Windows 2000 behaviour programs expect and does not reproduce 98's faults; still different: (fixed after round 3) the size and place of CW_USEDEFAULT message-only windows: 98 gives them a top-level window's default rectangle from USER's one cascade counter, which they advance too (round 1: 0,0 then 22,22; round 3: 88,88 then 0,0 and the following top-level windows 22,22 and 44,44; always 480x321 at 640x452) - 95 gave 0,0 and the minimum size; now the rectangle of a hidden top-level window of the same style, created and destroyed at once (95's USER has the same cascade rule; checked under Wine: the same rectangle as Wine's top-level window, last error kept). The cascade position itself depends on every CW_USEDEFAULT window created before in the session (round 3: 95's top-level windows started at 44,44, 98's at 22,22), so it may still differ from run to run on either system |
| `verify/k98cpn.c` (GetCPInfoExA's name of every code page) | reference | names: three differed (852, 1250, 28592), all now 98's strings (round 3: every name the same); still different, all proven machine state by the probe's registry line: the EnumSystemCodePagesA lists (95's key has empty values for not installed code pages and another order) and 28593/28594 (installed on the 95 system only) |
| `verify/k98csint.c` (CSIDL_INTERNET: PIDL bytes, the desktop's answers, registry) | reference | PIDL sort order and CSIDL_FLAG_CREATE now as 98 (round 3: CSIDL_INTERNET's PIDL bytes identical); still different: GetDisplayNameOf, GetAttributesOf, BindToObject and ParseDisplayName("::{CLSID_Internet}") - the probe's registry lines show HKCR\CLSID\{871C5380-...} absent on the 95 system (no Internet Explorer 4+, only IE 3's "The Internet" desktop item {FBF23B42-...}) and present on 98 SE (SHDOCVW.DLL), so 95's SHELL32 has no folder to ask (machine state); the sort byte of 95's own My Computer and Network Neighborhood PIDLs (00 where 98 has 0F and 2D): SHELL32 4.00 makes these PIDLs and compares them with the ones it enumerates, so KernelEx leaves them (a changed byte would make 95's shell see two different items) |
| `verify/k98regd.c` (typed default registry values) | reference | measured: the same except RegQueryValueA, RegQueryMultipleValuesA and the enumeration order - all three changed to 98's answers (Wine harness `tools/regdeftest.c`; not yet on 95) |
| `verify/k98stub.c` (functions 95 has only as stubs or lacks: VirtualUnlock, DefineDosDeviceA, SetMessageWaitingIndicator, SetMagicColors, ColorCorrectPalette, DrawMenuBarTemp, AlignRects, SHELL32's RunDLL entries, icon helpers, RealShellExecute*, ShellHookProc, DllInstall, ImageList_SetFlags, LoadAlterBitmap) | reference | the same except: AlignRects (was a failing stub, implemented since: above); SetMagicColors' value (1391 on 95, 1455 on 98 - GDI.EXE's own answer through the same thunk; parity round 1 showed 98's 1455 for every DC, colour, index and pass of `verify/k98gdi.c` [magic] and on two boots, 95's always 1391, so KernelEx 95 now answers 98's 1455 for every nonzero GDI.EXE answer, 0 stays 0); LoadAlterBitmap ids 38, 576, 800 (NULL: 95's COMDLG32 has no bitmap resources; since this round KernelEx's own pictures with 98's sizes - the probe now logs the corner colours too; not yet run on 95); ExtractAssociatedIconA(.txt) last error 126 where 98 leaves 87 (95's own SHELL32 4.00 function, not replaced; which call inside it sets the error was not traced; more cases added this round). Parity run 2: the eight added cases (.bmp, an unassociated extension, .ini, SHELL32.DLL index 3 and 9999, missing .txt and .exe) answer the same on both; only .txt differs, so no rule can be read from the logs (in a stock 98 SE's registry export - the 98b test VM's, not the reference's - inifile has the same kind of DefaultIcon, "shell32.dll,-151", as txtfile's "shell32.dll,-152", and .ini leaves 0 on both systems); still 95's. On 95u Explorer (the pid of Shell_TrayWnd) showed "Z:\ is not accessible" after k98stub; run 1 had no such box. The probe does use Z: (review, round 12): "X:" in its DefineDosDeviceA lines is only a label for the last free drive letter (verify/k98stub.c t_ddd counts down from Z:), so on a machine without network or other drives above the hard disk and CD it creates and terminates a SUBST drive Z: (Int 21h 71AAh, the same call 98's KERNEL32 makes; every DefineDosDeviceA line equal on both), and one more line passes "Z:\" (refused with 161 on both). Why 95's Explorer then reports the vanished Z: and 98's does not is not traced (95's own shell or IFSMGR, or KernelEx's call); a native SUBST Z: / SUBST Z: /D on 95 with Explorer running tells which; since parity round 12 the probe ends with a "drives (round 12)" line (each drive letter and its GetDriveType before and after DefineDosDevice, after the shell part and at the end). Round 3 fixed SetMessageWaitingIndicator (87 everywhere), ColorCorrectPalette (no range check), ExtractAssociatedIconW/ExA, ExtractVersionResource16W, FreeIconList(NULL) and RealShellExecuteW/ExW (98's failures); `tools/k95stubtest.c` under wine gives 98's lines for all of them |
| `verify/k98rbb.c` (rebar bands with cbSize 30h/38h/3Ch/50h/64h, A and W: insert, set, get, delete) | parity run 1 (COMCTL32 5.80) | parity run 1 on 95 OSR2 with Microsoft's updates (COMCTL32 5.81 of Internet Explorer 5.5, so KernelEx's 4.70 conversion is not active): the same up to RB_GETBANDINFOA with a NULL structure, where 5.81 faults (5.80 answers 0) - not KernelEx code; the probe now makes the NULL calls last, on a rebar of their own. cxHeader of a band with RBBS_HIDETITLE: 5.81 9, 5.80 35 (the installed COMCTL32's own answer). `tools/k95rbbtest.c` (the conversion against a model of 4.70 under wine) keeps every IE4 field. Parity run 2 (reordered probe): every line up to the NULL calls as 98 SE except that cxHeader and CreateWindowExW (98: NULL - the reference runs with KernelEx disabled, so 98's USER32 stub answers; KernelEx's Unicode layer creates the window on 98 too); 5.81 then faults in RB_SETBANDINFOA(0, NULL) on 95 (98 SE's 5.80: 1, and the band's text, ID and lParam are cleared - 98 reads through the NULL pointer). Machine state, proven: 95u's COMCTL32 is byte-identical (MD5 db0b0ace...) to the COMCTL32.DLL 5.81.4807.2300 in IE 5.5 SP2's SETUPW95.CAB, which IE 5.5 SP2 installs on 95 and 98 alike (its IESETUP.CIF: component BASEIE40_Win, Platform=Win95,Win98, from SETUPW95.CAB; iebase.INF copies COMCTL32.DLL to SYSTEM; ME gets the same file from IEMIL_1.CAB); KernelEx's rebar conversion is off for it (k95_rebar.c converts only for a COMCTL32 older than 4.71) and SendMessageA_fix touches only LB_/EM_SETTABSTOPS. Under wine 5.81 gives the same log with Windows reported as 98 and as 95, and 5.80 and 5.81 differ only in that cxHeader (39 / 9), so it is the DLL version; their NULL answers are not comparable there (wine faults on GETBANDINFOA(NULL) with 5.80 too, where 98 SE answers 0), so whether 98 SE with IE 5.5 SP2 faults in the same call is not measured |
| `verify/k98c3d.c` (CTL3D32: every export with a real dialog) | parity run 1 (98 SE's CTL3D32 in SYSTEM) | parity run 1: the same except the module path (KernelEx folder - KnownDLLs95) and the first Ctl3dRegister's last error (98 203, fixed since). Parity run 2: only the version line and the module path differ. The path stays: 95 has no CTL3D32.DLL (only the 16-bit CTL3DV2 - the OSR2 CD's cabinets have no CTL3D32), KernelEx's copy is served from the KernelEx folder to KernelEx programs only, and reporting SYSTEM\CTL3D32.DLL would name a file that does not exist (a program reading its version from that path would fail); putting the DLL into SYSTEM would give it to 95's own programs too Round 5: u95d's ComboWndProc3d WM_GETTEXTLENGTH left last error 0 (95's COMBOBOX procedure for a drop-down list; the edit/list/static procedures reached the same way leave it) - ComboWndProc3d now keeps it for that message, as 98's. New lines measure the COMBOBOX class procedure and SendMessageA directly (does USER itself differ?). Round 6: 'COMBOBOX class procedure WM_GETTEXTLENGTH' and 'SendMessageA(combo, WM_GETTEXTLENGTH)' set last error 0 on 95: the class procedure is called straight (GetClassInfoA's lpfnWndProc through CallWindowProcA, whose KernelEx wrapper only jumps on; nothing in KernelEx subclasses COMBOBOX), so it is 95's own USER - to be confirmed with KernelEx off (new [r6] lines, k98c3d_off run). A KernelEx-only fix (keep the last error around WM_GETTEXTLENGTH to a ComboBox in SendMessageA/CallWindowProcA) is possible, but GetWindowTextLengthA, SendDlgItemMessageA, DefWindowProcA and USER's own sends would still clear it; [r6] measures those and other combo states first. Round 7 (s98g vs u95f, [r6] measured): 98 leaves the last error untouched in all ten COMBOBOX lines (class procedure, SendMessageA, GetWindowTextLengthA, SendDlgItemMessageA; drop-down list with an item, empty drop-down, drop-down with text); 95 + KernelEx gives 0 in all of them and untouched for DefWindowProcA. The cause is KernelEx's, not 95's USER: the gradient-caption thread hook (WH_CALLWNDPROCRET, installed by the probe's CreateDialogIndirectParamA) called TlsGetValue, which sets last error 0 on 95, for every message sent on the thread - including the ones the COMBOBOX procedure sends to its own list/edit child; the hook (and its per-thread check) now keep the caller's last error (gradient-caption section). The KernelEx wrappers on the path (CallWindowProcA_fix, SendMessageA_fix) only jump on for this message. A fix in SendMessageA/CallWindowProcA (keep the last error around WM_GETTEXTLENGTH) would have been wrong: CallWindowProcA_fix must stay a plain jump, and the cause is the hook. The probe now runs its COMBOBOX lines also when CTL3D32 does not load ("[nc3d]", 95 with KernelEx disabled for the EXE: 95's own USER without any KernelEx hook) - to be run, with the rerun on 95 + KernelEx. |
| `verify/k98grad.c` (gradient title bars: whole caption rows for 4 widths, 10 shapes, active/inactive, 3 colour pairs; DrawCaption(DC_GRADIENT) at 4 widths with offsets; FlashWindow/SetWindowText messages) | 98 SE s98r3, 95 u95d (k98grad, k98grad_off); the round-5 `[dc] bwx` height sweep not run yet | parity round 5: k95_gradcap.c's gradient derived from 98's rows, exact for every logged case; k98grad_off differences are 95 with KernelEx disabled (solid captions, SPI 0x1008 unknown), expected |
| `verify/k98ks.c` (KSUSER, static import, four parent handles) | parity run 1: 98 SE stopped (no log) | parity run 1 measured DirectX 9's KSUSER.DLL in SYSTEM (1, INVALID_HANDLE_VALUE, last error kept); KernelEx 95's own copy copies that answer. The probe now names the DLL's folder and version. Parity run 2: 98 SE stopped again (no log); 95u's line "KSUSER.DLL from the system folder: yes, file version 4.90.3010.900" shows DirectX 9's Microsoft DLL answered again (machine state), with the same answers as run 1 |
| `verify/k98twn.c` + `k98twds.c` (TWAIN_32 source manager with a test source) | 98 SE's TWAIN_32 called under wine; parity run 1 on 98 SE: no TWAIN_32.DLL on that system | parity run 1 on 95 OSR2: OSR2's own TWAIN_32 1.6.0.1 (1996) answers, and faults on MSG_OPENDSM with NULL data (now the probe's last call); KernelEx 95's TWAIN_32 under wine gives 98's log (98's faults on GETFIRST with NULL data, so the lines after it are KernelEx's own). Parity run 2 (reordered probe): 95u measured the whole protocol with OSR2's TWAIN_32 (C:\WINDOWS, 1.6.0.1) and faulted in the first bad-argument call (NULL origin); 98 SE again has no TWAIN_32.DLL. Machine state: the OSR2 CD's WIN95_07.CAB holds that TWAIN_32.DLL (77312 bytes, 1996-08-24, 1.6.0.1), so it is 95's own; KnownDLLs95 rightly yields to it. Under wine, OSR2's DLL and the 98 SE CD's TWAIN_32.DLL (94208 bytes, also 1.6.0.1) give identical logs and both fault at the same place (RVA 2C36h in both, the copy of a TW_IDENTITY to the NULL data of DAT_IDENTITY MSG_GETFIRST), so a 98 SE with TWAIN_32 installed runs a source manager that faults on bad arguments too; nothing to change (a crash not to copy) |
| `verify/k98icm.c` (MSCMS: every export - colour directory, standard profiles, open/header/tags/edits/validity of 98's sRGB and MNB22G18 profiles and five profiles the probe builds from the ICC specification, CreateProfileFromLogColorSpace, transforms of a fixed colour set and bitmaps in every format, gamut checks, device links, CMM registration, install/enumerate/associate with a temporary printer key and the monitors, named profiles, PostScript, the internal functions; "k98icm xform" only the transforms) | 98 SE's MSCMS 5.00.1977.1 with its ICM32 2.0 called under wine (reporting 98; ICMPath and the ICM keys as SHELL2.INF writes them) | KernelEx 95's MSCMS under wine: the same answers except the documented ones (above: the LCS copyright text, colour values within 98's 8-bit precision, gamut answers of matrix destinations, PostScript text, last errors 98 leaves from inside, monitors named by wine). Not yet run on 98 SE or 95: copy 98 SE's "sRGB Color Space Profile.icm" beside k98icm.exe for 95 (the probe takes it from the colour directory, else from its own folder) |
| `verify/k98desk.c` (DESK.CPL's 98 names) | parity run 1 | parity run 1: five names missing on 95 and the DeskSetCurrentScheme last errors differed - fixed since (above); "install" found no .SCR in 98's SYSTEM (now also WINDOWS) and on 95 closed the console window instead of Display Properties (the probe now skips console windows) |
| `verify/k98alr.c` (USER32 AlignRects: 4816 calls - grid snapping, every side/corner/inside position, chains, degenerate rectangles, generated layouts with every primary index and flags 0..7, bad arguments in child processes) | reference (round 4) | round 4 on 95 with the old code: 3300 lines differed. Rewritten from the 98 log; on 95 (2026-12-14) that code differed from 98 in 16 case lines (two generated 4-rectangle layouts), the same log as under wine. With the gap step's overlap rules added since, the code built into the probe (`-DK98ALR_LOCAL`, wine) gives 98's log for all 4816 cases; not yet run on 95 |
| `verify/k98brush.c` (pattern brushes: constructors, every fill call, targets, windows, bad arguments) | 731-line probe run: whole pattern only in FillRect, PatBlt, DefWindowProc erase and static controls (aligned to the parent); 8x8 in the 11 shape/region/flood calls; patterns with a side below 8 white | 731-line probe with the gaps-integ build: 52 lines differed (27 [small], 10 dib8 probe expectations, 4 dib8 shape colours, 7 [invalid], 4 static control); this round fixes the [small] rule, the probe's dib8 expectations and [invalid] 26/35/37/38 (18/34 reasoned) - 9 expected to remain, see the pattern-brush section; [invalid2], [dib8brush] and [diag] (new, after line 731) not yet run on either; 761-line run (latest): 7 lines differ - 4 WM_CTLCOLORSTATIC (16-bit USER), 2 dib8 ddb32 8x8 (95's own brush), [invalid3] 53 (a new compatible bitmap holds old memory on both, so [invalid] 31 is not fixed); new [small2], [dib8ddb], [path], [emf]/[wmf], [printer] not yet run; parity round 1 (961 lines, 98 SE without KernelEx): GetObjectW of every pattern brush answers 0 on 98 (98's own GDI32) and 12 under KernelEx (Gdi32/unigdi32.c, the same with KernelEx on 98: not a 95 difference), likewise DefWindowProcW windows ("no window (120)" on 98); CreateBrushIndirect(NULL) and FillRect(NULL rectangle) are not stable on 98 itself (a brush with style 0x1000 on one boot, NULL on the next; 0 or 3904 pixels filled - 98 reads whatever its thunk finds behind the NULL pointer), so KernelEx 95's answers stay; [invalid3] 53 holds old memory on both (different garbage); left: WM_CTLCOLORSTATIC (16-bit USER), dib8 ddb32 8x8 colours, and [emf]/[wmf]: 98 records the whole pattern of a large brush (EMF dibpt 753x489, 64x64; mono16 16x16) where KernelEx 95's real brush is the 8x8 copy, and 95's own GDI writes different DIB bits into WMF dibpattern records of 32-bit DDB brushes (8x8 and 64x64, not a KernelEx brush) that play back in other colours. Parity round 3, can KernelEx 95 record 98's whole pattern? Not as 98 does it: 95 records a brush from 16-bit GDI's brush object (the 8x8 copy for DDBs and for the corner KernelEx makes; the whole packed DIB for the 128x96 8-bit packed brush - u95b's EMF record equals 98's), and no API lets a program-side DLL write a brush record into a recording DC (GdiComment only writes comments; PlayEnhMetaFileRecord of a brush record calls 95's own constructor, which refuses the large bitmap - reasoned from the documented API and the measured refusal, not tried). Two ways are open, neither measured: (a) where 95 accepts a full-size packed DIB, make the real brush from a full-size 32-bit packed copy instead of the 8x8 corner - 95 then records the whole pattern itself and still tiles the same 8x8 corner in shapes; [pklimit] (new, last: 32-bit packed DIB brushes 64x64 to 753x489, a FillRect recorded into an EMF and a WMF) shows up to which size 95 makes and records them (753x489 is refused, so the SUPERAntiSpyware case stays 8x8 either way); (b) draw FillRect/PatBlt fills into metafile DCs as tiled bitmaps (BitBlt records): playback then shows the whole pattern as 98's does, but the records are not 98's and every metafile of such a fill grows by the sheet's bits per tile. Playback is 95's own in both: PlayEnhMetaFile/PlayMetaFile create 95's brushes, so even 98's own metafiles of large brushes play 8x8 on 95 (packed8 [emf] play: 8x8) unless KernelEx also replays the brush records. Decision for the user; nothing changed. WM_CTLCOLORSTATIC: USER.EXE fills the static control with the brush inside its own 16-bit code after the parent's window procedure has returned it; a WH_CALLWNDPROCRET hook sees that brush but cannot change it, and a fill done before USER's is painted over (reasoned from the message order, not tried). Matching 98 needs either a patch of USER.EXE's fill (every program would run the patched code) or KernelEx taking over the painting of static controls of KernelEx programs (subclassing); both are a user decision, not done Parity round 4 (user decision: fix both big-brush cases for KernelEx programs on 95; u95c/s98r2 logs): (1) WM_CTLCOLORSTATIC: KernelEx 95 now fills SS_LEFT static controls itself - the top-level parent of a static control is subclassed (CreateWindowExA/W, or a per-thread WH_CALLWNDPROC hook at the first WM_CTLCOLORSTATIC for dialog-template controls, only while the process has a large pattern brush), and when the parent answers with such a brush the control's client area gets the whole pattern tiled from the parent's client origin (98's measured 20,20) while USER gets NULL_BRUSH and draws only the text; under wine (tools/k95brushtest.c) all 7 static lines of [window]/[window2] equal 98's; other styles, statics in child windows stay 95's until [window3] (new) measures them, with dialogs and SetWindowText repaints. (2) metafiles, way (a) from [pklimit]: 95 makes and records a 32-bit packed DIB brush up to 127x127 (64556 bytes) and refuses 128x128 (65576) and up, so the real brush of a 32-bit DIB section and of a colour DDB (more than 8 bits) is now a full-size 32-bit packed copy when it is at most 0xFFFF bytes and 95 makes it; expected: [emf] ddb64 records 64x64/32 as 98 (its WMF record becomes style 5 64x64/32 where 98 writes style 3 64x64/24; 95's own style-3 record played back black), dibsec753 stays 8x8 (95 refuses 1.47 MB); playback stays 95's (8x8). [mfbrush] (new) measures 24/8-bit DIB sections, DDBs around the limit and dib8 shape colours of large DDB brushes. Not changed: GetObjectW of pattern brushes 0 on 98 vs 12 (KernelEx on 98 too), mono16 records, dib8 ddb32 8x8 colours. Round 5 (s98r3 vs u95d): [window3] showed SS_CENTER, SS_RIGHT and SS_LEFTNOWORDWRAP filled as SS_LEFT on 98 (SS_SIMPLE white on both) and a static in a child window tiled from that child's client origin - KernelEx now handles these text styles and child-window parents. [mfbrush]: 98 records 24- and 8-bit DIB sections at their own depth (64x64/24, 64x64/8 bmi 1064) - their real brush is now a full-size packed copy at that depth. Left: brushes 95 refuses (packed DIB over 0xFFFF bytes: dibsec753, 128x128 and up) record 8x8 and play back 8x8; DDB records (WMF style 3/24-bit on 98 vs style 5/32 for the 32-bit copy), dib8 colours of DDB brushes, WMF record sums, metafile playback (inside 95's GDI); [create] GetObjectW 0 and DefWindowProcW 'no window (120)' on 98 are 98 SE's own Unicode stubs (the reference runs without KernelEx), [getobj] (new) measures GetObjectA with other sizes; CreateBrushIndirect(NULL) garbage and a new bitmap's contents on 98 are uninitialised memory (not copied). Round 6 classification (s98r4 vs u95e): GetObjectW W32/(W) lines and DefWindowProcW 'no window (120)' - stock 98 has no W functions (KernelEx off for the reference), by design; 34/47 CreateBrushIndirect(NULL) and 38 FillRect(dc, NULL, ...) - 98 reads the LOGBRUSH/RECT at address 0, not copied; 53 new CreateCompatibleBitmap - uninitialised pixels; [window3] 'SS_LEFT in a dialog' - u95d (round 4, same dialog code) matched 98, u95e's run had a screen saver up (wins_end.txt: WindowsScreenSaverClass), so the non-topmost scan was covered - rerun with the saver off; [getobj] A sizes all equal; [mfbrush]/[emf]/[wmf]/[pklimit] - patterns above 95's 64 KB brush limit and the WMF bits of DDB/mono brushes recorded by 95's 16-bit GDI (p95 the same) need an own metafile writer (user decision), the WMF bits of 64x64 24/8/32-bit DIB section brushes differ in content only (header fields not logged); 8-bit DIB targets with DDB brushes: 98 gives the same pixels for 64/127/128 DDBs (probably the 8x8 corner in other colours - not proven) - needs raw pixels. Round 7 (s98g vs u95f): [getobj] every GetObjectA size equal (A0 12, A8 8, A12-A32 12, last error untouched); W32 0 (120) on 98 is stock 98's GetObjectW stub (reference without KernelEx), by design. Record sums: the EMF dibpt bits of the 64x64 32/24/8-bit DIB section brushes are equal, the WMF dibpattern record sums are not (the WMF sum covers the BITMAPINFOHEADER, the colour table and the bits) - [wmfhdr] (new, last) logs the record's header fields and the colour table and bits sums separately for 9 brushes, so the differing part can be found; DDB/mono/over-64 KB records and playback stay the metafile-writer user decision. Round 8 (s98h [wmfhdr] vs u95h): the WMF dibpattern record of the full-size DIB section brushes differs in biSizeImage (98: the bits' size, KernelEx 95: 0) and biClrUsed (98: 256 for 8 bits, 0) - the packed copy now carries 98's values; packed DIB and DDB brushes keep 0/0 as on 98. The bits area is 24 bytes longer than the pixels on both systems and neither sum is the probe's pattern alone: [wmfbits] (new) logs the pixel part and the rest separately. ddb64 (98: style 3, 24 bits) and the ddb8x8/mono16 bits stay with 95's own record writer (metafile writer decision). Round 9 ([wmfbits] s98i vs u95i): the pixel part is equal for dibsec32/24/8 64, packed8 and packed32 64 (sums 706983c0, b4f2bc40, 23ca4fed, dd2365c0, 706983c0 on both); only the 24 bytes after it differ, and they are memory behind the pixels on both systems (98's are stale pattern pixels from elsewhere - dibsec32: pixels (17..22, 48); dibsec24's rest is laid out as 32-bit pixels, dibsec8's as 24-bit, i.e. the previous brush's memory), so they are not copied. ddb8x8 (95's own brush, KernelEx does nothing for a DDB that fits 8x8): 95's GDI writes row 7 as pixels 4-7 of row 6 then 0-3 of row 7, and so on, ending in 12 bytes of garbage before row 0's pixels 0-3 - 95's own 32-bit DDB conversion, the same DDB-record question as ddb64; mono16: only the two padding bytes of each 4-byte row differ (unwritten on both). Round 11: see the round-11 paragraph of the pattern brush section (EMF brush origin and 8x8 style-3 WMF playback fixed; [wmfpad] proven left-over memory; [mfplay24] and [dib8raw] added). |
| `verify/k98gdi.c` (GDI32: SetMagicColors with four DCs, colours and indexes, twice; ColorCorrectPalette with ICM on; GetLayout/SetLayout/EnableEUDC; the DC fields TextOut.c uses: SetWorldTransform, SetMapMode, GetTextMetricsA, ExtTextOutW under scaled extents) | reference (parity round 1) | the same except: SetMagicColors 1391 (fixed: 98's 1455); SetWorldTransform's last error (98's own GDI32 stub: 120 for every call; KernelEx's SetWorldTransform_9x, which the default mode puts in its place, left it untouched - now 120 on 95, 98 with KernelEx unchanged); SetICMMode(ICM_ON) on the screen DC leaves last error 126 on 98 (inside 98's ICM 2 engine, which 95 does not have; 0 on 95, a success either way, not copied); GetICMProfileA names each system's own default profile (98: "sRGB Color Space Profile.icm", 95: "mnB22G18.icm" - installed files). Parity round 3 (probe only): the profile name is now an "info:" line (machine state; diff.sh IGNORE='^info' drops it, the answer line stays). SetICMMode's 126: one 98 boot, first call of the process (screen DC) 126, second (memory DC) 0; the 98 reference VM has every module 98's MSCMS.DLL names as data (ICM32, SETUPAPI, STI in SYSTEM), so it is not a missing component, but the call that sets it is unknown - not copied. [icm2] (new, last) runs SetICMMode(ICM_ON) as the first ICM call of a fresh child process screen-first, memory-DC-first and with MSCMS.DLL loaded first, with the ICM modules loaded before and after (info lines): "first call of a process" or "the screen DC", and "a module not yet loaded" or not, decide whether a 95 rule exists Parity round 4: the [icm2] logs (s98r2) settle it - in all three children the process's first SetICMMode(ICM_ON) leaves 126 and the three after it 0, whatever DC comes first and with MSCMS.DLL loaded first; [ccpal]'s first call gives 126 in all three 98 runs. Copied for programs on 95 (k95_stubs98.c, K95API SetICMMode): the first ICM_ON call 95 answers nonzero with last error 0 leaves 126. Not measured: a process whose first call is ICM_OFF or fails - [icm2] gains the children "ICM_OFF first" and "NULL DC first". Round 5: [icm2] "MSCMS.DLL loaded first" - LoadLibraryA(MSCMS.DLL) loads on 98 SE and gives NULL (1157) on 95: MSCMS.DLL (ICM 2.0) is a Windows 98 SE system file (on the 98 SE CD, installed by Setup), Windows 95 and its free updates have only ICM32.DLL - a missing component, not machine state; KernelEx has no MSCMS of its own (open: whether to write one). Round 6 (ICM2): KernelEx 95 serves its own MSCMS.DLL now (aux95/mscms, above), so [icm2]'s LoadLibraryA(MSCMS.DLL) loads on 95 too. |
| `verify/k98img.c` (MSIMG32, imported statically: where it was loaded from, its exports and ordinals, AlphaBlend 22 cases, TransparentBlt 15, GradientFill 17, each into 32/24/16/8-bit DIB sections with checksums; since parity round 1 every AlphaBlend into the 8-bit DIB section runs in a child process) | parity round 1 (98's own MSIMG32): 98 faults in its first AlphaBlend into the 8-bit DIB section, so [transparent] and [gradient] were never reached; two runs on 98 give different sums for the 1:1 unclipped blends (SCA 128/255, per-pixel, shrink - 98 reads something that is not stable), the stretched and clipped ones are stable | parity round 1, AlphaBlend fixed for 95 in auxiliary/msimg32/msimg32.c (95 only, by kexGetVersion; 98 with KernelEx keeps 4.5.2's code): 98's checks (NULL destination DC 6; NULL source DC FALSE, last error unchanged; BlendFlags, AlphaFormat other than 0/AC_SRC_ALPHA, negative extents 87; AC_SRC_ALPHA with a source bitmap not of 32 bits 87; a source rectangle outside the source bitmap FALSE, last error unchanged; source DC = destination DC with overlapping rectangles TRUE, nothing drawn), 98's rounding (s*a + d*(255-a) + 127)/255 - found by modelling the probe: it gives 98's stable sums of "stretch x2 SCA 200" and "destination clipped" on 32- and 24-bit DIBs exactly, 4.5.2's /255 gives 95's - (an 8-bit DIB section destination still draws as before: 98's process died at its first 8-bit case with no fault details, so where 98 faults and what it answers there is not measured; the child-process probe will show it). Parity round 2's probe (8-bit cases in children) died on 98 in its very first case, dib32 SCA 128, in k98img and k98img_off (s98b: the log ends after the [alpha] header, fault box "K98img"), a case the round-1 probe ran. That case's code did not change; its place did: round 1's compiler inlined the alpha loop into main, round 2 calls it as a function (shared with the child mode), so AlphaBlend runs about 0xC0 bytes deeper on the stack (the two 98 runs also differ in the probes run before k98img in the same boot: k98brush/k98gdi in round 1, k98mon/k98win2 in round 2). Together with the unstable 1:1 sums this points at 98's MSIMG32 reading memory it did not write - not proven. Parity round 3 (probe only): every case runs in a child process (one per target depth and section; every 8-bit AlphaBlend and both NULL-array GradientFills alone); a faulting child logs the case, the exception, module+offset and the address touched, and the parent continues with the next case in a new child (also after a hang or an unlogged exit), so one fault costs one line; children call vSetDdrawflag first as the single process did. [stack] (new, last) repeats dib32 SCA 128 as a child's first AlphaBlend with 16 KB of stack below the call filled with 00, CC and 5A: different answers there prove reads of unwritten stack. Under wine every old line is identical to round 2's probe, and injected faults, hangs and early exits cost one line each. Note: each child's first AlphaBlend is a process's first, so on 98 the first lines of dib24 and dib16 (and every 8-bit line) may show last error 0 like dib32 SCA 128 - 98's first-call side effect, logged, not copied yet. Still different: "destination clipped" answers 24 on 98 (1 on 95: which count it is was not measured), the first AlphaBlend of a process leaves last error 0 on 98, MM_ANISOTROPIC x2 and the per-pixel sums, MSIMG32 loaded from the KernelEx folder (98: SYSTEM). Earlier note: with KernelEx disabled it is expected not to load on 95 (no MSIMG32.DLL) - wine with KernelEx's 4.5.2 msimg32.c already differs from wine's own MSIMG32 in most AlphaBlend sums, in the source-rectangle, BlendOp, zero-width and per-pixel-alpha-on-a-non-32-bit-source checks and in the last errors (wine is no reference for 98; 98's log decides what KernelEx 95 should answer - any change must stay 95-only, since 98 with KernelEx uses the same msimg32.c) Parity round 4 (s98r2 and s98d equal line for line; 95-only in msimg32.c): the first AlphaBlend/TransparentBlt/GradientFill of a process leaves last error 0 before its checks (one flag; [first] (new) measures per process or per function); "destination clipped" answers the destination height (98: 24 into 32/24/16-bit DIB sections, 1 into 8-bit; only the measured shape - unstretched, constant alpha below 255; [alpha2] (new) measures stretched/shrunk/unclipping/invisible clips); TransparentBlt: NULL destination DC 6, NULL source DC, zero height and a source past the right edge FALSE with the last error unchanged, a success from a 32-bit DIB section leaves 87 (8-bit and monochrome sources unchanged); the dib16 shrink that faults inside 98's MSIMG32 is not copied - drawn and answered as the other shrinks (TRUE, 87); GradientFill: NULL DC FALSE unchanged, NULL vertices/meshes TRUE without drawing (98 draws from address 0: not copied), meshes with an index not below nvert skipped (98: "no vertices" TRUE, nothing drawn), a zero-area triangle FALSE. Under wine with this msimg32 (95 version stub) every old line but the sums matches 98 SE's except the dib16 shrink. [transparent2] and [gradient2] (new) measure zero widths, other source edges, 24/16-bit sources, partly out-of-range meshes and a degenerate triangle next to a good one. Not touched (stack-dependent or not modelled yet): the 1:1 sums, MM_ANISOTROPIC and per-pixel sums, TransparentBlt's and GradientFill RECT_H's drawing (98's TransparentBlt sums differ per transparent colour where KernelEx's do not; RECT_V and "low colour bits" already match). Round 5 (s98r3 vs u95d): the 98 faults (MSIMG32+8eb2/1f3d/2075/4817, reading past the bitmap) are not copied, and a '(0)' right after a faulted case is the first-call side effect of the next child, not a rule. Copied: AlphaBlend answers the destination height only when the clip region cuts the destination rectangle (a clip that holds it: 1), also stretched/shrunk (then last error 87) and per-pixel; TransparentBlt fails (last error unchanged) for zero widths, a source past the bottom or with a negative origin, and leaves 87 after 24-, 16- and stretched 8-bit sources; GradientFill checks the mode before the first-call side effect, fails at a rectangle index out of range (0 after one drawn), and answers the last triangle's result. [tpix] (new) reads TransparentBlt's pixels (95's sums do not change with the transparent colour). Round 6 (s98r4 vs u95e; 98's answers checked for repeatability over s98d/s98e/s98f, and every fix checked by recomputing 98's checksums offline from the probe's own drawing and then under wine with this msimg32 and a 95 version stub): GradientFill rectangles step each channel as 98 does (step ((c2-c1)<<8)/n, top 8 of (c1<<8)+step*i), after LPtoDP of the two vertices, written on the bits of 24/32-bit DIB sections with the alpha byte in 32-bit ones - every RECT_H/RECT_V line of 32- and 24-bit targets now gives 98's sum; the first-call last error 0 comes with the first rectangle drawn (an index out of range before it, or after it later in the process, leaves the last error alone, as 98). AlphaBlend samples a stretched/shrunk source at pixel centres ((2i+1)*src/(2*dst), 98's clipped shrink) and rounds per-pixel blends with constant alpha 255 (s + (d*(255-a)+127)/255). TransparentBlt between DIB sections of 8/24/32 bits works on the bits: exact colours, the transparent colour compared on R,G,B, an 8-bit target picks the nearest table entry to the colour cut to 5 bits per channel (|4) - 98's stretch sums - or, from an 8-bit source, to the source colour itself; 95's GDI route had ignored the transparent colour (same sums for ff00ff and 010203). Not copied: 98's unclipped same-size/shrink TransparentBlt and AlphaBlend at a non-zero destination origin take source pixel (x,y) for destination pixel (x,y) (tpix: (7,6), outside the destination rectangle, is changed; the 8-bit to 8-bit same-size sum is reproduced only that way) and read past the source bitmap (different sums per run, faults) - here each destination pixel takes its own source pixel. Not settled (raw data from [r6pix], new): GradientFill triangles, 16- and 8-bit targets (98 dithers or converts otherwise: the 16-bit background itself is not plain rounding), monochrome TransparentBlt sources, which of four equivalent fixed-point step forms 98 uses ([r6pix] gfix). Round 7 (s98g [r6pix] vs u95f; every rule checked by recomputing 98's checksums offline from the probe's own drawing - the model reproduces 95's own sums too - and then under wine with this msimg32 and a 95 kexGetVersion stub, where every 32/24-bit RECT, TRIANGLE, gfix and gtri line equals 98's): GradientFill rectangles step with 16 fraction bits (((c2 - c1) << 16) / n, top 8 of the 32-bit value; "gfix" with pseudo-random colours and widths settles it, round 6's 8 fraction bits gave other sums there; truncated and floored steps are still not told apart); GradientFill triangles in 24/32-bit DIB sections are drawn on the bits: row y covers the x with xl <= x < xr (exact edge crossings, an edge counts for top <= y < bottom, the bottom vertex's row empty) and each pixel is the exact barycentric mix of the 16-bit vertex colours rounded to the nearest, top 8 bits ("gtri rows": all 80 end pixels; [gradient] TRIANGLE, partly outside, [gradient2] first degenerate: 98's sums) - only for MM_TEXT-like DCs and vertices within +-2^20, the alpha byte mixed the same way (98's triangles with an alpha not measured); TransparentBlt from a black-and-white 1-bit DIB section goes the bits route too: the GDI route drew a white (transparent) source pixel into an 8-bit DIB section as 33ffff (SRCAND/SRCPAINT on colour table indexes; 98 keeps the background there). Not fixed: 98's 16- and 8-bit GradientFill targets are dithered to the 6x6x6 cube (row 10: the 16-bit pixels are cube colours as 5-5-5 and the same cube entries as the 8-bit target, alternating levels) with a position-dependent threshold that row 10 and the triangle ends do not pin down (a 4x4 or 8x8 matrix does not fit all three channels, 16x16 is not determined) - [r7pix] "dith y0..y15" (new) logs every pixel's thresholds of a 16x16 block, "dith shifted" whether the pattern follows the rectangle, "dith low ff" whether the low colour byte counts; 98's TransparentBlt from a monochrome source keeps (9,6) (its source pixel is black) and blackens (10..12,6) - no shift, bit order or same-coordinate model reproduces 98's sums (dib32 bba1b078, dib24 af1a41a6) - [r7pix] "mono rows" (new) logs whole destination rows; [r7pix] "tri alpha" (new, review of round 7) logs whether 98 writes a triangle's alpha byte and how (KernelEx 95 now mixes the vertex alphas like the colours, as 98 does for rectangles - triangles with an alpha are not measured; under wine with the round-7 MSIMG32 the dib32 line reads (6,6) eff12908 (20,25) 90976645 (40,38) 643c9ea0 (12,42) 117f7e1a (2,2) 77080a48, the point outside keeping the 0x77 preset); the 1:1/stretched AlphaBlend and same-size TransparentBlt differences stay the round-6 'not copied' cases (98 reads outside the source, unstable sums, faults; [stack]: the same answer with 00/CC/5A fills, a value other than the plain call's, so it is not stack contents but where the read lands). Round 8 (s98h [r7pix] vs u95h): 98 SE dithers GradientFill in 16- and 8-bit DIB sections to the 6x6x6 cube with an ordered 16x16 matrix tied to the bitmap: level = (c + t) / 51, t = M * 51 / 256, M = 16 * D[y&3][x&3] + D[(y>>2)&3][(x>>2)&3], D the 4x4 Bayer matrix with its lowest bit flipped - the only fit of all 240 measured thresholds (row 7 lost to a child timeout on 98), the same for R, G, B and every level, low colour byte ignored ("dith low ff"); it reproduces 98's [r6pix] "RECT_H row 10 raw" (x 4-59, bitmap-aligned, period 16), every "gtri rows" end and "tri alpha" on 16 and 8 bits, the 8-bit entry being k95dib_index's pick for the cube colour (its 5-bit cut also gives the non-cube grey entries 98's 8-bit "dith" lines show). msimg32.c now draws rectangles and triangles into BI_RGB 16-bit (5-5-5) and 8-bit DIB sections on the bits with it (other palettes and BI_BITFIELDS 16-bit DIB sections not measured: the cube rule and 95's GDI respectively). Review (offline, s98r6): with 95's and 98's equal 16-bit SetPixelV background ("no vertices" sum 0420fc93 on both; stored as max(c - 4, 0) >> 3 per channel, which fits all 12 "setpixel raw" colours and gives that sum) and the 8-bit one (nearest colour table entry without the 5-bit cut, 06cc53dc), this dither plus k95_grad_step gives 98's [gradient] sums of RECT_H, RECT_V, two RECT_H, upper-left below-right, RECT_V with alpha, low colour bits 0x80, MM_ANISOTROPIC x2 and width 1 and [r6pix] "gfix" on 16 and 8 bits exactly (the same model gives the 32-bit sums too). 98's monochrome TransparentBlt ("mono rows": shifted one pixel, early white runs and the pixel before kept, later ones drawn white) is not derivable from two source rows: [r8pix] (new) logs single pixels; [r7pix] now runs one child per case (98's "deaddead" lines were CHILD_WAIT timeouts of children running several 256-fill cases). Round 9: [r8pix] has no 98 lines yet - s98i's k98img hit the run's 300 s limit inside [r7pix] (dib8 dith) and s98j did not run k98img; u95i has them. Run it on 98 SE with a longer limit, or [r8pix] alone: `K98IMG.EXE <log> w <t> 0 6` for t = 0..3 (32/24/16/8 bits). Round 10 (s98r7 vs u95i; every rule checked by recomputing 98's checksums offline from the probe's own drawing, then under wine with this msimg32, a 95 kexGetVersion stub and - test build only, wine reports BI_BITFIELDS for 16-bit DIB sections - 16-bit sections let through, where every 16-bit line equals the model): 98 SE does not dither AlphaBlend or TransparentBlt into 16-bit (5-5-5) DIB sections - AlphaBlend reads each 5-bit channel v as v << 3, blends ((s*a + d*(255-a) + 127) / 255; per-pixel with SCA 255 s + (d*(255-a) + 127) / 255) and writes the top 5 bits; TransparentBlt writes each channel's top 5 bits (rounding or SetPixelV's max(c - 4, 0) >> 3 give other sums). This gives 98's [alpha] "destination clipped" and "stretch x2 SCA 200", [alpha2] "clipped, stretch", "clipped, shrink", "clipped, destination at 0,0", "clipped, per-pixel SCA 255", [transparent] "stretch x2" and [transparent2] "8-bit source, stretch x2" on 16 bits exactly; msimg32.c now draws both on the bits of BI_RGB 16-bit DIB sections (AlphaBlend only where the DC's mapping does not scale the destination rectangle). 8-bit targets: AlphaBlend's 95 route (32-bit copy, written back as the nearest entry to the colour cut to 5 bits) already gives 98's stable 8-bit sums (clipped, stretch x2, [alpha2]); no dither there either. Triangles on 16/8 bits: [gradient]/[gradient2]/[r6pix] equal to 98 since round 8. Not copied, proven not repeatable on 98 (sums of s98r2..s98r7 differ between runs or fault): the 1:1 and shrinking AlphaBlend/TransparentBlt cases at a non-zero origin (98 takes source pixel (x,y) for destination pixel (x,y) and reads past the source: [alpha] SCA 128/255/0, per-pixel, shrink per-pixel, [stack], [alpha2] "clip region that clips nothing", [transparent] same size, colour not present, shrink, 8-bit source, colour 0x01ff00ff, PALETTEINDEX(5), [transparent2] 24/16/32-bit sources, [tpix]), AlphaBlend "destination MM_ANISOTROPIC x2" into 32/24/16-bit sections (three different 32-bit sums in five runs); a '(0)' after a faulted case is the next child's first-call side effect. Not derived yet (repeatable on 98, raw data needed): TransparentBlt "destination MM_ANISOTROPIC x2" (32-bit 874e830c in all five runs; no origin, size or sampling of a plain mapped blend fits), AlphaBlend MM_ANISOTROPIC x2 into the 8-bit section (e9f1e348), 98's 8-bit "SCA 0" and "source = destination, overlapping" (both 01b8039c: 98 changes the 8-bit target where nothing is blended - not a re-quantisation of the background to the cube or the 5-bit-cut nearest entry, which leave it as is) - [r10pix] (new) logs the mapped blends' pixels as source coordinates and the 8-bit changes; the monochrome TransparentBlt ("mono rows": a destination pixel shows source pixel x-1; for destination x < (c - y) mod 32 (c 7 or 8; rows y 0..2 and 23 measured) a white source pixel keeps that pixel and the one before, further right whites are drawn white; destination x 0 and 31 kept - fits all four measured rows, not 98's full-picture sum with 95's source bits, so 98's 1-bit conversion of rows 2..23 or the rule for other rows differs) still needs [r8pix] on 98. Round 11 (s98r8 vs u95l; s98r8 has [r8pix] and [r10pix]): every remaining line is one of these. Not copied, proven: [r10pix] "tb aniso rows" / "ab aniso rows" on 32/24/16 bits - 98 draws destination pixel (x,y) with source pixel (x,y) (rows 5-8: x 0..27 exact source colours of the same row, x 28..31 those of the row above), changes row 5, above the destination rectangle (device rows 6..53), and rows 30 and 47 although the source has 24 rows (reads past the source bitmap; the 32-bit sums were not repeatable over five runs) - so [alpha]/[transparent] "destination MM_ANISOTROPIC x2" on those depths stay ours; "ab sca0 changes" / "ab overlap changes" on 8 bits - 98 rewrites 1341 pixels of x 8..39, rows 6..47, while the destination rectangle ends at row 29, and the same case faults at MSIMG32+8eb2 in the dib24 and dib16 children of the same run (its 1:1 path reading past the source), so [alpha] dib8 "SCA 0" and "source = destination, overlapping" (01b8039c) are not copied either. Not derived (98 data present, repeatable): "ab aniso raw" on 8 bits (98's geometry is right there - x 0..7 and row 5 kept - but its colours are neither KernelEx's 5-bit-cut nearest entry nor a plain nearest entry of the blend). Needs measurement: the monochrome TransparentBlt - [r8pix] shows the source shifted one pixel right and a transparency decided per source byte (a white pixel among black ones is transparent, with the pixel before it, only in the row's first byte; later it is drawn white; among white ones a black pixel is not drawn, and only the byte value bf at x 9/17/25 leaves one white pixel; x 0 and 31 always kept) - [r11pix] (new) logs destination pixels for all 256 values of source byte 0 and byte 1 on black and on white rows. 95 (u95l): one fault, "dib32 dith y0" -> KERNEL32+98c0 (LeaveCriticalSection, reading ffffffff), not seen in u95h/u95i on the same case - needs a rerun before it is called machine noise or a KernelEx fault. |
| `verify/k98rnot.c` (RegNotifyChangeKeyValue: parameters, 4 filters x subtree x 11 kinds of change, once per call, closed key, synchronous) | reference | round 3 fixed the three differences: filter bits above 8 (87), a same-data rewrite signals, closing the key does not; `tools/k95rntest.c` under wine (with the write and close reports wired as kexbases wires them on 95) gives 98's 103 lines except the bad-key answer, which comes from the host's RegQueryInfoKey (wine 6, 95 and 98 1010); before the review fix (two agreeing reads) it also signalled "filter 4 subtree 1 delete subkey" under wine - a race of the watcher pass with the deletion; the round-3 95 run did not hit it |
| `verify/k98dtxt.c` (DrawText, TabbedTextOutA, A text extents and widths, PolyTextOutA) | s98r3 / u95d (round 5), s98g (round 7) | KernelEx's own DrawText brought to 98 SE's measured rules (above; round 7: all 17108 replayed A lines equal 98's; round 11: the 160 [pe7] cases too, offline); W lines: stock 98 has no DrawTextW (error 120), KernelEx's follow the A layout; MS Sans Serif euro glyph = font file |

Windows 98 SE with this build gives exactly the stock 98 results in all of them, and kextest 566/44 as stock.

**Parity run 2, shell and auxiliary DLLs: open decisions.** What remains between the two logs and could only be
changed by a choice, not by a measured answer:
- COMCTL32 5.81 (Internet Explorer 5.5 SP2) faults on RB_SETBANDINFOA with a NULL structure on 95, where 98 SE's
  5.80 answers 1. It is Microsoft's DLL, the same file IE 5.5 SP2 puts on 98 SE (see `verify/k98rbb.c` above). A
  rebar subclass for KernelEx programs on 95 that answers RB_SET/GETBANDINFOA/W with a NULL lParam itself (0, as
  98 SE's 5.80 does for GET) would hide the fault without touching Microsoft's code; not built - a 98 SE with
  IE 5.5 SP2 runs the same code (whether it faults there too is not measured), so the difference comes with the
  installed COMCTL32, not with 95.
- ExtractAssociatedIconA(.txt): mapping 95's last error 126 to 87 after a successful call, for KernelEx programs
  only; not built - one measured case and no rule (above).
- The aux95 DLLs had no version resource (k98auxp: "file version: none" for POWRPROF, HID and STI). Parity round
  11 (rule: programs KernelEx runs get 98 SE's answers): POWRPROF, HID and STI now carry the fixed file information
  of 98 SE's DLLs of the same name (`aux95/aux95ver.rc`, values in `Makefile.clang` AUX95_VER_*, read from 98 SE's
  files: file and product version, FILEFLAGS, FILEOS, FILETYPE) - numbers only, no StringFileInfo (no company or
  product text). Only programs KernelEx runs load these DLLs (KnownDLLs95, from the KernelEx folder); an installer
  that checks SYSTEM still finds no such file there. "from the system folder: no" stays (next item).
- GetModuleFileName of a KernelEx-served DLL names the KernelEx folder (k98c3d: C:\WINDOWS\KERNELEX\CTL3D32.DLL,
  98: SYSTEM). Kept: the alternative names a file that does not exist on 95.

## Remaining differences (final measurement, parity round 14)

Current for the final same-order parity measurement: 98 SE reference s98z (every probe in the same order as on 95,
KernelEx disabled for the probes on 98) against 95 with updates and the round-13 build u95z (`diff_s98z_vs_u95z`);
restart probes s98g / u95g, screen-saver probes s98x / u95e. Every differing line group of every probe was checked
against both logs, the probe sources and the code in parity round 14 (package "table"). GetVersion and the version
values are left out (intended: 95 keeps reporting 4.0). Reasons used below: "by design" - the 98 reference ran with
KernelEx disabled, so stock 98 SE's stub answers a function KernelEx serves on 98 as on 95 (W functions etc.);
"native 95" - the 95 log was taken with KernelEx disabled, where 95's own behaviour must stay (project rule);
"98 noise / 98 fault / uninitialised" - 98's answer changes between runs, faults or reads memory it did not write,
which is never copied; "machine" - each machine's own drivers, devices, registry or Microsoft files every program
shares; "decision" - recorded user decisions (dates in this file).

**Summary.** 68 logs. 17 identical: k98c3d, k98cab (both time out in the same fault box: a same-on-both line),
k98cab_qbad0-3, k98desk, k98desk_install, k98gdi, k98grad, k98k32i, k98mwmo, k98stes_seq, k98uspf, k98uspf_real,
k98uspt, k98uspt_corpus. 11 on one side only, all accounted for: the restart probes k98dirn_setup, k98ronc,
k98ronc_setup run in their own boots (s98g / u95g): k98dirn, k98dirn_setup and k98ronc_setup are identical there, k98ronc
differs only in the order of its HKCU [ran] lines (row below); k98stes_hold/none/sys are compared as
s98x / u95e (below); k98stub_install equals 95's u95x run but for the k98stub lines below; k98addr is 98's SETUPX
DWORD (decision: SETUPX keeps 95's REG_BINARY); k98auxp_args is 98-only reference data (export argument bytes; 98's
probe faults after "done"); k98ks: 98 SE not run (no log); k98img_off: both fail (98's own MSIMG32 faults; native 95
cannot start a program importing a DLL 95 lacks). 40 differ. Of these, 8 are native 95 only (k98cpt_off,
k98dtxt_off, k98euro_off, k98grad_off, k98loc_off, k98loc_heap_off, k98loc_r11_off, k98tlsc_off); 17 differ only for
proven reasons (k98capt, k98cdup, k98dtxt, k98env, k98euro, k98icm, k98mon, k98rbb, k98tlsc, k98twn, k98twn_select,
k98verr, k98verr_m2k, k98verr_m98, k98win2, k98wt, k98stub); the NLS probes (k98cpt, k98loc, k98loc_heap,
k98loc_r01, r11, r13, r19, r20, r40) belong to round 14's NLS package (their W, registry and NLS-file lines are by
design / machine here); 6 have a KernelEx item fixed in round 14 and still to be measured on 95 or an open item
(k98auxp: CM_Get_Child last error, GetPwrCapabilities, CallNtPowerInformation(4) and (12) fixed, IPHLPAPI 4.00.1500
open; k98u32n: UserTickleTimer fixed; k98brush: EMR_SETBRUSHORGEX fixed; k98img: 98's monochrome TransparentBlt
rule open, not derived from the now complete data; k98stub_internal: 95 Explorer's Z: box open; ksse: 98 SE under
KVM open). Every other line of these six has a proven reason in the table.
(After pre-release 7, items (1) and (2) below are settled: see the k98img row and "IPHLPAPI 4.00.1500" above.)
Open items, each with what settles it: (1) k98img mono TransparentBlt - deriving 98's transparency rule from
s98z's [r7pix]/[r8pix]/[r11pix] (repeatable: s98l = s98z; drawn colour always the source pixel to the left - proven
over 1128 measured pixels; transparency not local - no window of up to 5 source pixels with the byte position, and
no one- or two-pixel scan state, fits) - if the rule needs it, a two-byte table (byte 0 and byte 1 varied together)
on 98 SE; (2) IPHLPAPI 4.00.1500's stub exports on the 95 machine - the DLL is in the private reference set (all95u,
FileVersion 4.00.1500.1); its "push 32h / pop eax / ret N" stubs are AddIPAddress, CreateProxyArpEntry,
DeleteIPAddress, DeleteProxyArpEntry, FlushIpNetTableFromStack, GetAdapterIndex, GetAdaptersInfo,
GetBestInterfaceFromStack, GetIgmpList, GetInterfaceInfo, GetNetworkParams, GetPerAdapterInfo, IpReleaseAddress,
IpRenewAddress, NTPTimeToNTFileTime, NTTimeToNTPTime, NhpAllocateAndGetInterfaceInfoFromStack,
NhpGetInterfaceIndexFromStack, NotifyAddrChange, NotifyRouteChange, SendARP, SetBlockRoutes and SetRouteWithRef
(GetRTTAndHopCount is a real function there: its last error 0 for a silent host comes from inside it). Standing in
for these as for CFGMGR32 4.10.1422 needs aux95's TDI/registry code built into kexbases as 'u' entries and the
stub pattern added to k95_tables.c exports_update_stub - a package of its own;
(3) the Z: box - native `SUBST Z: C:\WINDOWS` and `SUBST Z: /D` on 95 with Explorer running (KernelEx not involved)
tells 95's own Explorer behaviour from KernelEx's; (4) ksse - one 98 SE run under KVM (every 98 SE reference so far
ran under TCG). Round-14 fixes to confirm on 95: k98auxp (r12 CM_Get_Child lines err 0, GetPwrCapabilities /
CallNtPowerInformation(4) and (12) bytes), k98u32n (UserTickleTimer = the low word), k98brush ([mfrec] record 13,
[mfplay] EMF sums, [mfplay24] row 73).

| Probe (log) | Difference (98 SE / 95) | Proven reason | Status |
|---|---|---|---|
| k98auxp | CM_Get_Version(_Ex) 040b / 0400 | CONFIGMG's version of each system | version (intended, see CFGMGR32) |
| k98auxp | r12 CM_Get_Child (root, leaf, bad devnode, flags 0x80) and CM_Get_Child_Ex (leaf, bad devnode): last error 0 / untouched | 98's CM_Get_Child sets 0 for every measured outcome; 4.10.1422's real function leaves it | fixed in round 14 (`k95_cfgmgr32.c` 'o' entry, aux95 cfgmgr32); to be measured |
| k98auxp | POWRPROF, HID, STI "from the system folder" yes / no | KnownDLLs95 serves KernelEx's copies from the KernelEx folder; SYSTEM would name a file 95 does not have | kept, documented (closest safe answer) |
| k98auxp | GetCurrentPowerPolicies 1 / 0 error 120; CallNtPowerInformation(0) and (1) converted policies / STATUS_NOT_IMPLEMENTED | 98's output holds bytes that change between runs (s98r7/s98r8/s98z: "6f01e213", "32ff0723", a KERNEL32 address) - uninitialised memory - and policies adjusted by rules one machine cannot show | 98 uninitialised, not copied |
| k98auxp | GetPwrCapabilities and CallNtPowerInformation(4): no APM, no S1/S5, FullWake, DiskSpinDown / APM, S1, S5 | "info r12:" lines: both machines have the APM BIOS devnode and VPOWERD (98 also NTKERN) and the same GetSystemPowerStatus; 98's 76 bytes the same in s98, s98l, s98m, s98z | fixed in round 14 for that power state (`aux95/powrprof`); to be measured |
| k98auxp | CallNtPowerInformation(12) 0 with 82, 0, -15, 0 / STATUS_NOT_IMPLEMENTED | the same 16 bytes in every 98 run, same power state and scheme | fixed in round 14 for that state; to be measured |
| k98auxp | PowerCfg keys dumped / "none"; "info r12:" NTKERN key subkeys / none | 95 has neither PowerCfg key (POWRPROF reads 98's setup values then: equal ReadPwrScheme lines) nor NTKERN | machine |
| k98auxp | STI ANSI GetDeviceValue: 98 "fault" in 2 of 6 calls (different calls in its two objects) / KernelEx's answers | 98's ANSI GetDeviceValue faults reading; which call faults changes between objects | 98 fault, not copied |
| k98auxp | IPHLPAPI file version line, GetInterfaceInfo 2 / 0 adapters, its two GetAdapterIndex lines, GetRTTAndHopCount(192.0.2.1) last error 11010 / 0 | the 95 machine has Microsoft's IPHLPAPI 4.00.1500 in SYSTEM (file version 5.0.1717.2 / 4.0.1500.1), whose GetInterfaceInfo and GetAdapterIndex are ERROR_NOT_SUPPORTED stubs and whose real GetRTTAndHopCount leaves the last error 0; KnownDLLs95 yields to an installed DLL; aux95's copy gives 98's answers (p95) | open: plan (2) above |
| k98brush | GetObject(W) 0 / 12 ([create], [small], [small2], [getobj]); DefWindowProcW "no window" / drawn ([window], [window2]) | stock 98 has no GetObjectW / DefWindowProcW | by design |
| k98brush | [invalid] 38 FillRect(dc, NULL, pattern) changed 4096 / 0; [invalid3] 53 a new CreateCompatibleBitmap's pixels (9e9e9e / 9f9f9f) | FillRect(dc, NULL) changes 0, 3904 or 4096 pixels in different 98 runs (KernelEx: 0); the new bitmap holds old memory on both | machine memory / 98 noise, not copied |
| k98brush | [invalid] 34, [invalid2] 47: CreateBrushIndirect(NULL) LOGBRUSH and PatBlt colour | 98 reads a LOGBRUSH at address 0 (s98m 650000, s98z 450000) | 98 uninitialised, not copied |
| k98brush | [dib8brush], [dib8raw], [mfbrush] dib8: DDB brushes (8x8, 127, 128, 64) on the 8-bit DIB target - counts, sums, colours | not repeatable on 98: s98m's lines equal 95's, s98l and s98z each give other counts and colours | 98 noise, not copied |
| k98brush | WMF/EMF record sums ([emf], [pklimit], [mfbrush], [wmfhdr], [wmfbits], [wmfpad], [emfhdr] mono16) | the pixel parts are equal; rest bytes, padding and mono bits are left-over memory on 98 (their sums change between 98 runs) | 98 left-over memory, not copied |
| k98brush | [mfrec] records 1 94 37 77 37 13(5,3) 77 14 / no record 13, and brush origin 5,3 / 0,0 after it; [mfplay] 18 EMF sums, [mfplay24] EMF row 73 | 95's GDI writes no EMR_SETBRUSHORGEX for SetBrushOrgEx on an EMF DC, so playback never moves the origin | fixed in round 14 (`k95_brush.c` SetBrushOrgEx + CloseEnhMetaFile); to be measured |
| k98brush | [mfplay24] dibsec24/ddb64 WMF rows 73 and 150 and their [mfplay] WMF sums | equal colours (RGB 0 after PATINVERT); 98 writes other values into the unused fourth byte of 24-bit pattern fills | not derived (fourth byte only) |
| k98capt | [spi] 1008 W 0 error 120 / 1 value 1 | stock 98's SystemParametersInfoW stub; SPI 1008 W works with KernelEx | by design (decision 2026-12-19) |
| k98cdup | base HMAC-SHA1 copy after the original was destroyed DIFFERS / fresh | 98's HMAC copy depends on the destroyed original | 98 defect, not copied |
| k98cdup | base [genprop] 6801/6602 flags 380000 and 6601: CryptGenKey refused / made and copied; [provider] 5.0.1877.3 / .7 | each system's RSABASE (under wine each provider alone gives its system's lines) | machine provider (decision 2026-12-19 23:45: keep 95's provider) |
| k98cdup | all "enhanced" lines and the four untagged argument lines | 98 SE has no enhanced provider (80090019); the argument lines equal 98's base ones | machine |
| k98cpt | 98: code pages 737, 775, 850 ... 869, 1257, 20866, 28591-28597 refused (IsValidCodePage 0 err 8, 87 after) / converted | 98's shared NLS heap is full after the k98loc_heap rows run first in this order (err 8 = not enough memory); s98r9 (other order) was identical | 98 resource state; round-14 NLS package |
| k98cpt_off, k98dtxt_off, k98euro_off, k98grad_off, k98loc_off, k98loc_heap_off, k98loc_r11_off, k98tlsc_off | every line (95's code pages without the euro, DrawText and fonts, solid captions, locale data and LCID_INSTALLED, 64 TLS slots; k98cpt_off's 98 lines also show 98's full NLS heap) | KernelEx off on 95 | native 95 |
| k98dtxt | 14292 W lines (DrawTextW/ExW, cnt/ex/map/cp W); [cw] GetCharWidth32A, [poly] PolyTextOutA | stock 98 SE has no DrawTextW, its GDI32 answers 0 there | by design |
| k98dtxt | MS Sans Serif (f0) lines with byte 80h; [font] tmMaxCharWidth Arial 35/14, Courier New 9/8 | 95's SSERIFE.FON has the default glyph at 80h, 98's a euro (replayed with 98's widths these give 98's values, round 6); the font files' own maximum, all 256 widths equal | machine (Microsoft font files) |
| k98env | 123 W lines (0 error 120 / the A answers) | stock 98's W stub | by design |
| k98env | NULL source: 12 error 203 / 0 error 87 (3 lines) | 98 expands the bytes at linear address 0; on 95 the read faults and the guard keeps 95's answer | 98 uninitialised, not copied |
| k98euro | MS Sans Serif "euro missing"; "Microsoft Sans Serif" mapped to Arial (98: Tahoma) | SSERIFE.FON's glyph at 80h; each system's FontSubstitutes | machine |
| k98euro | 5 dateW lines | stock 98 SE has no GetDateFormatW | by design |
| k98icm | colour values, gamut answers, own CMYK/gray/RGB transforms, PostScript CSA/CRD text and sizes | KernelEx's own colour math and PostScript text (no ICM32 emulation, no Microsoft text) | decisions 2026-12-19 (ICM section) |
| k98icm | LCS profile header date / GlobalSize crc / header lines, the cprt tag | the creation time (changes every run on both systems); KernelEx's own cprt text (98's is third-party text) | by design (date) / not copied (text) |
| k98icm | ICM registry value order, EnumerateMonitors device id and list size | 95's own ICM 1.0 setup order, 95's PCI device names | machine |
| k98img | "loaded from the system folder" / another folder | KnownDLLs95: MSIMG32 from the KernelEx folder | kept, documented |
| k98img | [alpha]/[transparent]/[alpha2]/[transparent2]/[stack]/[tpix] faults (MSIMG32+8eb2/1f3d/2075/4817) / answers; 1:1, shrink, colour, clip, MM_ANISOTROPIC x2 sums, NULL vertices; the "(0)" after a faulted case | 98's MSIMG32 reads past the source (and GradientFill from address 0); these sums differ between 98 runs again (s98m against s98z) | 98 fault / uninitialised, not copied |
| k98img | [r10pix] "tb aniso rows", "ab aniso rows"/"raw" (32/24/16 bits), dib8 "ab sca0"/"ab overlap" | 98 draws destination (x,y) with source (x,y), writes outside the destination rectangle and reads past the source (round 11); dib8 sca0 faults at MSIMG32+8eb2 in s98z | 98 fault / uninitialised, not copied |
| k98img | [r10pix] dib8 "ab aniso raw" colours | 98's geometry is KernelEx's; its 8-bit colours fit neither KernelEx's 5-bit-cut nearest entry nor a plain nearest entry | not derived (repeatable on 98) |
| k98img | [r7pix] "mono rows", [r8pix] (all cases), [r11pix] (all byte tables): TransparentBlt from a monochrome source | 98 draws the source shifted one pixel right with a transparency that depends on earlier bytes of the row (data complete since s98z, repeatable) - KernelEx draws plain "white transparent" | closed after pre-release 7: with KernelEx on, 98 SE also loads KernelEx's MSIMG32, and k98img run so on 98 SE gives the same pixels as 95 for every monochrome case on 32, 24 and 16 bits (8 bits: the same transparency, another nearest palette entry - 95 follows stock 98 there). Stock 98's shifted drawing is not copied |
| k98loc, k98loc_r01, _r11, _r13, _r19, _r20, _r40, k98loc_heap | W lines (GetLocaleInfoW) | stock 98 SE has no GetLocaleInfoW | by design |
| k98loc_r01, _r11, _r13, _r19, _r20, _r40 | `reg` lines (Nls\Codepage, Nls\Locale) and `nls file` lines | each system's own registry and NLS files (95's LOCALE.NLS 134022, 98's 174996 bytes) | machine |
| k98loc, k98loc_r01, _r11, _r20, k98loc_heap | locale data, "valid"/"locale"/"why" lines, LCID_INSTALLED, EnumSystemLocalesA lists, heap after-all 0418/041b | the shared NLS heap (rule of round 12) and 98's locale tables | round-14 NLS package (not this table's) |
| k98mon | SM_MOUSEPRESENT 75 / 1; SM_MOUSEWHEELPRESENT 1 / 0 (2 lines) | 98's MOUSE.DRV puts its VMOUSE call's BL into USER's flag and reads QEMU's wheel; 95's driver does neither | machine (mouse driver) |
| k98mon | EnumDisplayDevicesA DeviceID, DeviceKey, monitor string (4 lines) | what each configuration manager stored | machine |
| k98mon | SPI_GETWHEELSCROLLLINES (W) | stock 98's SystemParametersInfoW stub | by design |
| k98rbb | cxHeader of an RBBS_HIDETITLE band 35 / 9 (2 lines) | COMCTL32 5.81 on 95u, 5.80 on the 98 reference (under wine they differ in exactly this) | machine (COMCTL32 version) |
| k98rbb | CreateWindowExW(ReBarWindow32) NULL / window and its 9 band lines | stock 98's USER32 W stub | by design |
| k98rbb | NULL band pointer lines: 5.80 answers / 5.81 faults in RB_SETBANDINFOA(0, NULL) (fault box, timeout) | Microsoft's COMCTL32 5.81 faults | machine (decision 2026-12-19: leave as is) |
| k98stub, k98stub_internal, k98stub_install | ExtractAssociatedIconA(.txt) last error 87 / 126 | 95's own SHELL32 4.00 sets it | decision 2026-12-19 (leave as is) |
| k98stub, k98stub_internal | "drives (round 12)" A2 C3 D3 E5 F5 / C3 D5 E5 | each machine's drives (98: floppy A:, hard disk D:, two CD drives; 95: one disk, two CD drives); the line is the same before and after DefineDosDevice and the shell part on both | machine |
| k98stub, k98stub_internal | 95's Explorer shows "Z:\ is not accessible" after the probe (u95z: after k98stub_internal) | the probe's SUBST drive is Z: (last free letter), made and removed by DefineDosDeviceA (every line equal on both); the drive lists are unchanged; why 95's Explorer reports it is not traced | open: plan (3) above |
| k98stub_internal | 15 WantArrows/dwLBSubclass/dwOKSubclass lines, "drives" and "done" | 98 SE faults in the first call, WantArrows(edit, WM_NULL) | 98 fault, not copied |
| k98tlsc | TLS count and range, TlsFree of 79/111/112/500/1102, far 1102 | stock 98's 2..79; KernelEx programs get TlsExt.c's numbering (0..78, 111..1102) on 98 and 95 alike | by design |
| k98tlsc | TIB slot of indexes 63..78 "holds it" / "does not" (4 lines) | 98 keeps slots 0..79 in the TIB; 95's TDB has room for 64 only, so 63..78 live in KernelEx's extended table (TlsGetValue gives them on both) | 95 component every program shares (closest safe answer; TlsExt.c note) |
| k98twn, k98twn_select | LoadLibrary(TWAIN_32.DLL) NULL / the whole TWAIN session, then a fault box on 95 | the 98 reference has no TWAIN_32.DLL; 95 OSR2's own TWAIN_32 1.6.0.1 answers and faults in the bad-argument part (98 SE's CD copy is the same version; under wine both give the same log and fault) | no 98 reference (95's own component) |
| k98u32n | GetMouseMovePointsEx missing / 12 lines | KernelEx's function on both systems | by design |
| k98u32n | UserTickleTimer(0/1) GetTickCount's low word / 0 (12 lines incl. "clock:" and "clock late:") | s98z at 231235 ms: 34627 = GetTickCount - 196608, the low 16 bits | fixed in round 14 (`k95_user32.c`); to be measured |
| k98verr | registry version strings (VersionNumber, Version, SubVersionNumber, ProductName - Query/Enum/QueryMultiple A, total 46 / 45) | each system's version values | version (intended) |
| k98verr, _m2k, _m98 | QueryW/EnumW lines: type 65535 and 0xCCCC or stack bytes / the value | stock 98's W registry stubs; 98's data is uninitialised memory | by design |
| k98verr_m2k | the mode line (5.0 "Service Pack 4" / none) | no NT mode with KernelEx off on 98 | by design |
| k98win2 | SendInput(NULL array, count 1) 1 / 0 | 98 answers 1 in some runs and 0 in others (s98, s98b, s98d: 0; s98f, s98g, s98z: 1) | 98 noise, not copied |
| k98wt | threads +0 / +1 after SetWaitableTimer | KernelEx's per-process timer thread on 95 | decision 2026-12-19 23:45 (keep the extra thread) |
| k98wt | completion routine 0 calls on another thread / 1 call on the setting thread; periodic routine "FEWER calls" / 3..13 | 98 SE's alertable wait returns without running the routine, in every 98 run | 98 defect, not copied |
| ksse | IsProcessorFeaturePresent XMMI/XMMI64/SSE3 0 / 1 | KernelEx's answer on both, stock 98 SE 0 | by design |
| ksse | SSE95.VXD status lines (7) | 95's optional SSE VxD; 98 SE enables SSE itself | 95-only component lines |
| ksse | unmasked divide by zero: no exception / c000001d | every 98 SE reference (s98z too) ran under QEMU's TCG emulator, every 95 run under KVM; the line follows the CPU | open: plan (4) above |
| ksse | SSE/x87 check counts, thread churn time | timing of the run | noise |
| k98stes_none, k98stes_sys (s98x / u95e) | saver timeout 840 / 900; saver start 65 s / 60 or 120 s in `none` | each machine's setting; 95 USER's own countdown (it varies between 95 runs) | machine / native 95 |
| k98stes_none, _sys (s98z) | SPI_GETSCREENSAVERRUNNING 1 with no saver window | 98's answer is USER's own flag; KernelEx answers by the saver window | documented (known difference, SPI 114 above) |
| k98ronc (s98g / u95g, also s98z / u95z) | order of the HKCU "[ran]" lines and their "K98 values left" counts | the same set of values runs and is deleted on both; the order is the order the started programs reach the registry, and it differs between 98 runs too (s98f, s98g, s98z: three different orders) | timing noise |
| k98gdi, k98c3d ("info:" lines only) | screen/memDC ICM profile name; [icm2] modules loaded by the first ICM call (98: MSCMS.DLL ICM32.DLL / 95: ICM32.DLL); CTL3D32 module path | each system's installed default profile; 98's GDI loads its ICM 2 engine (MSCMS), 95's GDI its ICM 1 engine (ICM32) - shared system component; KnownDLLs95 folder | machine / 95 component / kept, documented |
| k98addr (s98z / u95x) | SETUPX AddReg dword: REG_DWORD 4 bytes / REG_BINARY with the INF byte count | 95's 16-bit SETUPX | decision 2026-12-19 (leave as is) |

## Fibers

Windows 95 keeps the per-thread list of free LDT selectors for 16-bit thunks at TIB+10h, where programs read the
current fiber (98 moved the list to TIB+34h; the 95 TIB has no free slot for that). The list ends at any value with
bit 0 set: every place in 95's KERNEL32 that takes a slot, gives one back, trims the list or frees it at thread end
tests only that bit and passes the end value on. KernelEx 95's fibers are therefore blocks at odd addresses: with one
in TIB+10h the list is empty for Windows 95 and GetCurrentFiber gives the fiber. No Windows code is changed; threads
without fibers are not touched. Stack layout (the EXE's stack reserve or the size asked for, 64 KB free at both ends,
committed top, a no-access page below it), exit codes (a returning fiber procedure ends the thread with -1,
DeleteFiber of the running fiber with 1), last error and FPU control word follow 98 SE (`verify/k98fib.c`).

Windows 95 grows a stack only while it lies above the stack its thread was created with, so a fiber made in one thread
and used in another could fault on its first deep call. Fiber stacks are therefore placed at the first free address
from 20000000h up, above every thread's own stack.

What differs from 98: after a call into USER or GDI, TIB+10h holds a free selector slot whose list ends at the fiber.
GetCurrentFiber then returns that slot's address; SwitchToFiber and DeleteFiber take it as the fiber, but it is not the
value CreateFiber returned, and GetFiberData (inline, reads through TIB+10h) does not give the parameter. A program
that uses the parameter of its fiber procedure, as most do, is not affected.

## The version of KERNEL32.DLL in the compatibility modes

After pre-release 10, on Windows 95, 98 and ME. A mode changes what GetVersion and GetVersionEx answer. Some setups do not
ask: IExpress packages can carry a rule (their VERCHECK resource) about the file version of KERNEL32.DLL in the SYSTEM folder.
Windows Media Player 9's package wants at least 4.10.0.2222 there. On Windows 95 (4.0.0.1111) it stopped with "can be
installed only on ..." in every mode. KernelEx 4.5.2 has the same gap on Windows 98 for packages that want Windows 2000 or XP.

With a mode set GetFileVersionInfoA and GetFileVersionInfoW give the mode's version for the system's KERNEL32.DLL
(`apilibs/kexbases/version/filever.c`, chosen in `CORE.INI`):

| Mode | Version | Mode | Version |
|---|---|---|---|
| Windows 95 | 4.0.0.950 | Windows XP SP2 | 5.1.2600.2180 |
| Windows 98 SE | 4.10.0.2222 | Windows 2003 SP1 | 5.2.3790.1830 |
| Windows Millennium | 4.90.0.3000 | Windows Vista | 6.0.6000.16386 |
| Windows NT 4.0 SP6 | 4.0.1381.7224 | Windows 2008 SP1 | 6.0.6001.18000 |
| Windows 2000 SP4 | 5.0.2195.6688 | default, no custom heap | as Windows says |

The file does not change. Other files, and a copy of KERNEL32.DLL in another folder, keep their own version. A later file of the
same system keeps its number (98 SE's hotfix 4.10.2225 in Windows 98 mode). SETUPAPI gets the real version, because it decides
with it whether an installed file is replaced. Test: `verify/k98fver.c`, run in every mode on Windows 95 and 98 SE.

Windows Media Player 9's own package (9.0.0.2980), set to Windows 98 SE mode, now installs on Windows 95 OSR 2 with Microsoft's
updates: all nine parts report success in WMSETUP.LOG (QEMU with an emulated processor). It was also installed in VMware, there
unpacked and with pre-release 10. In QEMU/KVM on an AMD Zen 2 processor
its setup crashed in most runs (6 of 6 with this version, 1 of 2 with pre-release 10 and a package without the rule), at changing
places and on instructions such as `push ebx`. The cause was not KernelEx: the virtual machine had ZENFIX9X 1.0, which covers 9 of
Windows 95's 14 stack switches. With the same disk 1.0 crashed 5 of 8 times, 1.1 (all 14) 0 of 16.

## Internet Explorer 6 on Windows 95

IE 6 SP1's setup refuses Windows 95 unless it runs in KernelEx's Windows 98 mode. Its WININET.DLL and BROWSEUI.DLL
import KERNEL32.InterlockedCompareExchange, which 95 lacks, and KernelEx's settings keep IE's DLLs on the standard API;
so IE 6 did not load after the restart. `core/resolver.cpp` (ie6_import95) gives these two DLLs, in the system folder
and on 95 only, that one function.

To install it, set `ie6setup.exe` (or the one-file installer) to Windows 98 mode as described for DXSETUP.EXE below.
Tested on Windows 95 OSR 2.5 with Microsoft's updates and DirectX 9.0c: IE 6 SP1 (6.0.2800.1106) over 5.5 SP2, JScript
and VBScript 5.6, MSXML 3, XMLHTTP, filters, Flash and the Media Player control in a page; Outlook Express 6, the
Address Book and HTML Help start. During its work the setup reports a failure for VBScript once: Windows 95's 16-bit
SETUPX writes the DWORD value IsInstalled of `scr56en.inf` as one byte (REG_BINARY 01; 98 SE writes a DWORD), and IE's
setup takes that for "not installed". The files are in place, and vbscript.dll writes the right value when it registers at
the restart. The first start also showed an error for shdoc401.dll (80004005) and its registration failed every time: the
INF inside that DLL continues lines with `\` CR CR LF, and KernelEx 95's SETUPAPI took the second CR as an empty line, which
cut a long value into 37 lines. Only LF ends a line now, and a CR is dropped, as in 98 SE's and 95's own SETUPAPI
(`verify/k98infcr.c`, no difference left).

The first start ended in endless RUNDLL32 faults before the FreeLibrary fix ("Unloading order" above): KernelEx 95's
FreeLibrary took extra references on DLLs while the process was ending.

The setup checks each component's signature, which asks for Microsoft's certificate revocation list. With a network
connection whose name server never answers, each component waits about 100 seconds for it.

## SETUPAPI and Microsoft's older copy

Microsoft's updates for Windows 95 install SETUPAPI 4.00 and CFGMGR32 4.10.1422, which lack Windows 98's device interface
functions (SetupDiEnumDeviceInterfaces, SetupDiGetDeviceInterfaceDetail): USBView did not load on a 95 with updates, and
did on one without. A pair whose SETUPAPI lacks them now counts as missing for the programs KernelEx runs, and they get
KernelEx 95's own two DLLs, which follow 98 SE (`core/resolver.cpp`, known95_old_setupapi; `k95_tables.c` fits the API
tables alike). 95's own programs and components keep Microsoft's.

A file queue also copies files that [SourceDisksNames] puts into a cabinet (the tag file field), in 98 SE's order: loose
files, the cabinet's, missing ones (`verify/k98icab.c`; missing up to pre-release 9, Jet 4.0 SP8's setup failed). A file from the cabinet
gets the attribute "archive" only and is not expanded a second time. Not copied: when neither the file nor the tag file is there, 98 SE asks for the medium again without end; here it is a COPYERROR.

KernelEx 95's SETUPAPI reads INF lines as 98 SE's 5.00.1671.1 does (`verify/k98inf.c`, no difference left): a line has a
key only when its "=" comes before the first comma, a line of one value is its own key, SetupSetDirectoryId changes what
the lines read afterwards contain, a drive's root loses its backslash before another one, and successful calls clear the
last error. Windows Media Player 7.1's setup depends on the first and the third; it now installs and plays on 95 in
Windows 98 mode.

## DirectX 9 on Windows 95

Microsoft's DirectX 9.0c (October 2006, the last runtime for Windows 98/ME) refuses Windows 95. KernelEx's
default settings turn KernelEx off for `DXSETUP.EXE` (as in stock 4.5.2), and that stays so. To install it on 95,
the user sets the installer to Windows 98 mode: right-click `DXSETUP.EXE` (in the folder the redistributable was
extracted to) - Properties - KernelEx - "Use specific compatibility mode" - "Windows 98 SE" - OK. The setting is
for that file only, applies at once (no restart) and wins over the default rule. Tested on a clean Windows 95
OSR 2.5 with SoftGPU: `DXSETUP.EXE /silent` ends with "Installation succeeded need restart". DirectX's RunOnce
entries then call 98's WDM stream class installer (STREAMCI.DLL), which 95 does not have; without it Windows shows
"Error loading streamci" three times at the next start. KernelEx 95 installs a small STREAMCI.DLL
(`aux95/streamci`) whose StreamingDeviceSetup entries do nothing (the WDM drivers they would set up cannot run on
95 anyway). Tested: KernelEx 95 setup over the earlier version, DirectX 9 installed as above, restart - the six
RunOnce entries ran without a message and verify/k98dx9 (with sound) gave 98's results.

SoftGPU (vmdisp9x/vmhal9x) changes code in the shared DDRAW.DLL from ring 0 (its hooks for Direct3D through
wined3d). On Windows 95 those changed pages did not survive paging: during a program that used Direct3D 9 and
Direct3D 8, the VMM paged DDRAW's changed pages out and later brought them back with other data (seen from the
host by following the pages' physical frames). DDHELP then crashed in DDRAW's cleanup and DirectDraw stayed
broken until a restart. `vxd/patch_pagelock95.cpp` fixes this on Windows 95 only: the VxD hooks the VMM service
_PageModifyPermissions, and when the VMM refuses to make pages of the shared arena writeable (a mapped DLL image,
which the caller then writes from ring 0 anyway), it locks those pages in memory (with SoftGPU: 3 pages of
DDRAW.DLL). Calls the VMM accepts are not touched; Windows 98 and ME do not get the hook.

DirectX 9's DSOUND.VXD crashed Windows 95 at ring 0 the first time a program used DirectSound (DirectX 8.0a's
driver works). The driver frees a sound buffer object and then calls a function through the freed block. 98's
_HeapFree leaves a freed block as it was, so the call still works there; 95's writes its free-list links into
it, so the call jumps to an arbitrary address (seen with a debugger on both). `vxd/patch_dsound95.cpp` fixes
this on Windows 95 only: the VxD hooks _HeapFree and holds back the last 16 blocks freed by DSOUND.VXD's code
before really freeing them. Windows 98 and ME do not get the hook.

SoftGPU's renderer on Windows 95: SoftGPU installs its Pentium II ("mmx-w95") Mesa build on 95, and Mesa asks
GetVersion: on Windows 95 it never uses llvmpipe and renders with softpipe, Mesa's slow reference renderer (98 and
ME get llvmpipe when the CPU has SSE2). softpipe allocates and clears 768 texture tile caches of 256 KB per GL
context (about 192 MB), and DirectX 9 through wined3d creates several contexts: on a 256 MB machine
Direct3DCreate9 then needs about 670 MB (98: under 100 MB) and Windows pages for half a minute. About one start
in three of a DirectX 9 program right after boot ended in a blue screen ("fatal exception 0E in VMM") while the
VMM was paging with no free memory - with or without KernelEx for that program. With SSE95.VXD (below) installed,
llvmpipe can be used on 95 too: add the string value `GALLIUM_DRIVER` = `llvmpipe` under
`HKEY_LOCAL_MACHINE\Software\vmdisp9x\apps\global\mesa` (SoftGPU passes the values of that key to Mesa). Then
the same test needs under 100 MB, as on 98, and Direct3DCreate9 is 4 times faster; 10 boot-and-run cycles of
verify/k98dx9 had no blue screen (before: 2 of 6). The memory use is SoftGPU's, not Windows 95's: on Windows 98 SE
with SoftGPU's Pentium II Wine and Mesa files and softpipe, Direct3DCreate9 also fills the memory (47 s, 100% load).
Without SSE95.VXD, llvmpipe ran the Direct3D 9 part of verify/k98dx9 too (device, Clear, Present - a test build of
SSE95.VXD that stays inactive); only that was tried.

DirectX 9 needs SSE95.VXD on a Windows 95 machine whose CPU has SSE: DirectX 9's DSOUND.DLL asks the CPU itself
(CPUID) whether it has SSE, not Windows, and then runs SSE instructions (verify/k98dx9 died in DSOUND.DLL with an
invalid instruction, `movups`, with SSE95.VXD inactive). Windows 98 SE always enables SSE, so this never shows
there; on 95 nothing but SSE95.VXD can make those instructions legal (CPUID cannot be intercepted).

`verify/k98dx9.c` (Direct3D 9 device + Present, Direct3D 8, DirectDraw 7, DirectSound 8 with a played buffer,
DirectInput 8, D3DX 9 24-30) on Windows 95 with SoftGPU and DirectX 9.0c gives the same results as on Windows 98
SE with SoftGPU, except the video memory size and the adapter name D3D9 reports (95: "VMware SVGA 3D (WDDM)",
98: "QEMU STD VGA PCI Adapter", with the same SoftGPU settings). The adapter name comes from SoftGPU: its Tray3D
hot-patches DDRAW so that Direct3D 9 goes to Wine; on 98 that patch of DDRAW's entry point is gone after boot
(Tray3D reports the hook installed, the bytes are the original ones), so Direct3D 9 runs on Microsoft's HAL
there; with the hook installed again 98 gives 95's lines. On 95 the patched DDRAW pages stay resident
(`patch_pagelock95.cpp`), so SoftGPU's intended Wine path is kept. The video memory line followed the desktop
colour depth (24 bits per pixel on the 95 machine, 32 on the 98 one); with 32 on both it is the same. SoftGPU's
own setup writes its DWORD settings through INF lines with the type flag 0x00010001; Windows 95's 16-bit SETUPX
stores those as 1-byte REG_BINARY values (98's as REG_DWORD). Left as it is (inventory SETUPX): SETUPX is a 16-bit DLL
that runs only in Windows 95's own processes - RUNDLL.EXE, the hardware wizard, the shell's device installer -, never
inside a program KernelEx runs (a 32-bit program reaches it only by starting one of those), so a patch gated to
KernelEx programs would never apply, and an ungated one would change INF installs of 95's own programs. Programs
KernelEx runs that install INFs through SETUPAPI get 98's REG_DWORD from KernelEx's SETUPAPI (`aux95/setupapi`) on a 95
without Microsoft's SETUPAPI. `verify/k98addr.c` installs the same AddReg lines (DWORD with 1-5 byte fields and no
data, binary, multi-string with APPEND, expand, none, NOCLOBBER, a type number) through SETUPAPI and through
`RUNDLL.EXE SETUPX.DLL,InstallHinfSection` and prints the values. Measured (parity logs s98x/u95x): through SETUPAPI
95 gives 98's values for every line; through SETUPX 98 stores the DWORD lines as REG_DWORD (1 number: its value;
"1,2": 01 00 00 00; "1,2,3,4" and "1,2,3,4,5": 01 02 03 04), 95 as REG_BINARY with the INF's bytes (first byte of a
number, every byte field); both SETUPXs stop at the DWORD line without data (the lines after it are missing on both).

## SSE on Windows 95

Windows 95 predates SSE: it never sets CR4.OSFXSR, so every SSE instruction is an invalid opcode, and its VMM saves
a thread's floating-point state with FNSAVE, which leaves out the XMM registers. Almost every modern program and
runtime needs SSE2. `sse95/sse95.c` builds **SSE95.VXD**, a static VxD that does for the programs KernelEx runs what
Windows 98 SE does for all (measured there: CR4 = 200h, OSFXSR only; an unmasked SSE exception is an invalid opcode):

- It acts only on Windows 95 (VMM 4.00), only on a CPU with CPUID, FXSR and SSE, and only while CR4.OSFXSR is
  clear; anywhere else it stays inactive (checked: Windows 98 SE, Pentium II, Pentium).
- It sets CR4.OSFXSR and, through VMM 4.0's documented thread-switch callback, stores the old thread's XMM0-7 and
  MXCSR and loads the new thread's at every switch. MOVUPS/STMXCSR/LDMXCSR only: the x87 registers, which the VMM
  switches lazily with CR0.TS and FNSAVE/FRSTOR, are not touched, and CR0.TS is left as it was.
- Each thread has a save area from its creation (Create_Thread; a VM's initial thread at VM_Init) to its end; a
  new thread starts with zero XMM registers and MXCSR 1F80h, as on 98 SE.
- kexbases' IsProcessorFeaturePresent now reports SSE/SSE2/SSE3 only when the system really runs SSE instructions
  (it tries one), so programs on a Windows 95 without the VxD no longer take SSE paths that crash.

Tested with `verify/ksse.c` (6 SSE, 3 x87 and 2 mixed threads checking their registers after every yield, the
exception behaviour, new threads, 2000 threads created and ended, the VxD's counters) and `verify/ksse2gen.c` (SSE2
code as gcc makes it, 8 threads, results bit-identical to a single-threaded run), on Windows 95 with the VxD and on
Windows 98 SE: the same results (parity run 2026-12-19, with KernelEx disabled for the probe on 98 SE: one line differs
- an unmasked SSE divide by zero raised no exception on 98 SE, while 95 with the VxD raises c000001d, as 98 SE did on
2026-12-06 on the same VM with KernelEx enabled for ksse; whether KernelEx or a change of that VM since makes the
difference is not measured, so the VxD stays as it is - running ksse on 98 SE with KernelEx on and off in one session
decides it (parity round 6: every 98 SE reference run, s98 to s98f, booted the 98 VM under QEMU's TCG emulator
(the harness boots it with ACCEL=tcg) while 95u runs under KVM, so the run should also use KVM to rule out the emulator; round 7: all seven 98 SE ksse logs (s98 to s98r5, every one
under TCG) say no exception and all seven 95 logs (u95 to u95g, KVM, the host's real CPU) say c000001d, with the same
MXCSR 1d84 - the line follows the CPU (emulated or real), not the system, so it is not counted as a 95 difference
until a 98 SE run under KVM with KernelEx off shows otherwise); IsProcessorFeaturePresent's SSE answers are KernelEx's on both systems, stock 98 SE answers 0). With a DOS box doing x87 work and a second test process at the same time: no
wrong value; 10 minutes: 7.5 million SSE and 2.6 million x87 checks, 11 million in the DOS box, all correct. A
test build of the VxD that enables SSE without switching the registers makes ksse fail (230 976 of 271 230 checks
wrong) - the test sees what the VxD prevents.

APM suspend/resume (VxD version 2): the VxD handles Power_Event, the system control message VPOWERD sends every VxD.
At the suspend request it saves the running thread's XMM registers and MXCSR to the thread's area; at the resume
notification it sets CR4.OSFXSR again if the BIOS cleared it and, when no thread switch happened in between, loads
that thread's registers back, so the first SSE instruction after a resume can neither fault nor see lost
registers. The repair at the next thread switch stays as a fallback. Reasoned, not measured: a virtual machine
cannot show it (QEMU's BIOS does not power the CPU down on an APM suspend, and clearing CR4 through QEMU's debugger
stub under KVM does not reach the virtual CPU); `verify/ksse.c` prints the VxD's power counters (events, saves, CR4
repairs, reloads), so a run across a suspend on real APM hardware with SSE (a laptop of that time)
decides it.

**Only for the programs KernelEx runs (version 3).** 98 SE enables SSE for everything, but CR4.OSFXSR is one bit for the
whole machine, and programs made for Windows 95 keep what plain Windows 95 gives them. So the VxD sets the bit only while
a thread runs that asked for SSE, and clears it for the others at the thread switch. kexbases, which is attached to every
program KernelEx runs before the program's own code, asks for each thread (`apilibs/kexbases/k95/k95_sse.c`, DeviceIoControl
4). The setup always installs the VxD on Windows 95; its check box (off by default) sets the value `AllPrograms`, which
gives SSE to every program, as versions 1 and 2 did. An upgrade keeps it for those who had chosen the VxD before.
Measured with `verify/k95ssen.c` (does this thread have SSE?): with KernelEx every thread of the program has it, with KernelEx
disabled none, and with AllPrograms all; also with two ksse, two such programs and one native one running at the same time for 100
seconds (556 000 SSE and 123 000 x87 checks, 916 threads of the native program: nothing wrong).

Fixed after pre-release 1: on the path for a thread switched to without a save area, the hook called a C helper
(note_noarea) while EDX held the saved CR0, and wrote EDX back to CR0 when CR0.TS had been set. The helper may change
EDX, so CR0 could become 8 (protected mode and paging off): seen on 95 under KVM as an emulation failure right after
a restart that started about 50 programs at once (RunOnce). EDX is now saved around the call. ksse and that restart
pass with the fixed VxD.

**Programs that need it.** GCC's `-ffast-math` start-up code (crtfastmath) runs `stmxcsr` before main() when CPUID
reports SSE and never asks the system, so a program linked with it stops with an invalid instruction on a Windows 95
without SSE95.VXD, on any CPU with SSE. Seen 2026-12-20 with the same code bytes in VLC 1.1.1's vlc.exe and mplayer2's
mplayer.exe (`0f ae 5c 24 0c`). Before version 3, without the VxD nine runs of the program list ended in an illegal operation: VLC 1.1.1
and 2.0.5, mplayer2, MPlayerWW, Redxii's MPlayer, SMPlayer, AviDemux, QtWeb and Pale Moon 3.6.32; the two dumps above
were read, the other seven only seen. With the VxD all nine give the same result as in pre-release 1. A program that
tests the system itself (an SSE instruction under SetUnhandledExceptionFilter) is answered correctly without the VxD.

The setup installs it. By hand: copy SSE95.VXD to `C:\WINDOWS\KERNELEX`, import `sse95/sse95.reg` (StaticVxD key) and
restart; deleting the key turns it off.

## Installing on Windows 95

`KernelEx-4.5.2-setup.exe` (`make -f Makefile.clang installer`, from `KernelEx.nsi`) is one setup for
Windows 95 OSR 2 (build 1111 or later), 98 and ME. On 98/ME it installs exactly what the stock 4.5.2 setup
installs (registry and file footprint compared with the stock setup on a clean 98 SE: identical; the uninstaller
leaves nothing behind). On Windows 95 it adds:

- the 95-only DLLs from `aux95/` (SHFOLDER, SENSAPI, POWRPROF, HID, OLEACC, CFGMGR32, SETUPAPI, IPHLPAPI,
  CABINET, USP10, STI) in the KernelEx folder, each listed under `HKLM\Software\KernelEx\KnownDLLs95` - KernelEx loads them
  only for programs it runs, nothing is put into SYSTEM;
- SSE95.VXD (SSE for the programs KernelEx runs), and on the Default configuration page a check box that gives SSE to
  every program (off by default; the setup remembers it);
- a page "Microsoft updates for Windows 95" after the Default configuration page: a checklist of Microsoft's free
  updates for Windows 95, each marked [X] installed (with the version found) or [  ] missing, in install order with
  Microsoft's names (DCOM95 1.3, Windows Sockets 2,
  Internet Explorer 5.5 SP2 with its SHDOCVW/COMCTL32 5.81/CRYPT32/HTML Help, Windows Installer 2.0, the VB 5 and VC 6
  run-times, Jet 4.0 SP8, MDAC 2.6 SP2, DirectX 8.0a, TAPI 2.1, Dial-Up Networking 1.4, WMI Core 1.5,
  Active Accessibility 1.2.3, the CD's
  Multilanguage Support, the euro font update, the Tahoma and Verdana fonts, MSLU). Each check is a file version
  (the DirectX version from the registry, CP_1251.NLS for the Multilanguage Support, ARIAL.TTF's size for the euro
  fonts). It never blocks and downloads nothing; the page is shown on every Windows 95 install (also when nothing is
  missing), and the checklist is also
  written to `UPDATES95.TXT` in the KernelEx folder and to the details log (also in silent mode). Not yet run on a
  Windows 95 machine; its logic ran under Wine. Thresholds that are reasoned rather than taken from a measured
  package: TAPI32/RASAPI32 4.10 (98 SE's own versions; 95 has 4.00), WMI (`WBEM\wbemcore.dll`); the Windows 95 year
  2000 update is not detected (no file marker known yet), and the package names of the euro update and of Tahoma
  are to be confirmed;
- `K95UPD.EXE` (`util/update95`, a program of its own on the same CD image as setup) installs these updates: a checklist with the
  checks of setup's page; the chosen ones are downloaded from the Internet Archive's copies of Microsoft's own addresses,
  checked (size and SHA-1, `filelist.py`), and installed in order with Microsoft's silent switches; it restarts Windows
  where a setup needs it and goes on by itself (HKLM `Run`, removed at the end). Nothing is installed before everything
  is downloaded. It needs nothing but Windows 95 OSR 2 and TCP/IP: its own HTTP over WSOCK32, no Internet Explorer.
  Files in the folder of the program or in `UPDATES` beside it are used instead of a download when their SHA-1 is right.
  Windows Sockets 2 has no silent mode of its own (`/Q:A` does nothing and returns 0): it is started as
  `/Q /R:N /C:"setup.exe"` and its message box is answered. It leaves its files write-protected, `MSVCRT.DLL` too, and
  the setup of Internet Explorer 5.5 then gives up; so the program takes that attribute off first (since pre12).
  Details go to `K95UPD.TXT` in the Windows folder. It contains no Microsoft files. Not covered: TAPI 2.1 (no copy of
  Microsoft's file found) and the CD's Multilanguage Support. Active Accessibility 1.3
  comes out of Microsoft's SDK (`MSAA_13_SDK.EXE`), because the archive's only copy of `msaardk.exe` ends after 1 MB. Dial-Up Networking 1.4
  is not ticked: its setup asks about older files and wants the Windows 95 CD;
- Windows 95 retail (build 950) is refused with a message: KernelEx needs OSR 2.

MSLU (unicows.dll 1.1.3790.0) must be in SYSTEM, as on 98. If it is missing, setup takes `unicows.dll` or Microsoft's
`unicows.exe` from the folder it was started from; otherwise it offers the Internet Archive's copy of Microsoft's file (Microsoft
removed the original). `unicows.exe` runs only when its SHA-1 is the known one (6bbbe7e68b3630c5e6c73bdf6b9d7806ef079104).
Without the file setup stops before it changes anything and says where to get it.

Two Windows 95 limits the setup works around or lives with (both measured):

- **RunOnce value names.** Windows 95 does not run a RunOnce value whose name is 32 characters or longer (measured,
  `k98ronc`, parity logs s98f/u95e: 31 runs, 32-255 stay unrun and are not deleted, so they stay for good, and the
  values after them still run; HKCU the same; a '!' name of 41 stays too). 98 SE runs every one up to 255 in the
  key's order, each value deleted before it runs ('!' too); HKLM's values run one after the other, HKCU's are
  started without waiting on both systems (their log order varies). When a DLL is in use during a reinstall,
  `UpdateDLL.nsh` registers it at the next boot through RunOnce; on 95 the value is named after the file only
  (`Register sheet.dll`), on 98 it keeps the stock name (`Register C:\WINDOWS\KernelEx\sheet.dll`).
  For the values KernelEx programs write, KernelEx 95 gives 98's result (inventory RUNONCE); the pass itself is
  Explorer's and runs every program's values, so it is not patched:
  - record (`apilibs/kexbases/k95/k95_runonce.c`, called by kexbases' RegSetValueExA/W after a successful write,
    95 only): a value name of 32 or more characters that is then in HKLM's or HKCU's
    `Software\Microsoft\Windows\CurrentVersion\RunOnce` is noted as a value of `Software\KernelEx\RunOnce95` in
    the same root (only while HKLM\Software\KernelEx exists; never in MPREXE). 9x key handles cannot be compared:
    the test is a value of that name with the written type and data in RunOnce, and the same value count and
    longest name as the written key. RegSetValueA writes only default values, so it never writes such a name.
  - rename (`core/runonce95.cpp`, KernelEx.dll's MprStart in MPREXE, in the same waited thread as the DIRNUL step
    and before it): records whose value is gone are dropped; from the first recorded value to the end of the key,
    every value is written again in the key's order, the recorded ones under a unique name of 31 characters or less
    (first 26 characters without a leading '!', then `~` and a number), the others with the same name, type and
    data; values before the first recorded one are not touched. A value written again goes to the end of the key's
    order (or back to its own place), so the order is the one the program wrote, as 98 runs it. The records are
    then deleted (the key when empty; HKCU\Software\KernelEx when it is empty after that). A write that fails stops the step
    there (the values after it keep place and data, the records stay for the next start). 95 then runs and deletes
    the renamed values itself. Long names written by Windows 95 programs keep their names and stay as on 95.
  - Must be measured (next VM run, see `verify/k98ronc.c`): that MprStart's thread has renamed the values before
    Explorer's pass reads the key (95 starts the shell after MPREXE's logon; if the shell came first, `report` would
    list the `~N` names as `[left]`), that 95's registry appends a value written again (the run order lines), and
    the profile case (with user profiles, MPREXE may start before the user's hive is HKCU; its records then wait).
    Not covered and not measured: RunServicesOnce (run by MPREXE itself, perhaps before the MPRServices entries),
    RunOnce\Setup and RunOnceEx (Internet Explorer's IERNONCE). `k98ronc setupx`/`reportx` measure the first two on
    98 SE and 95 with a separate restart.
  - How to check: on 95 run `k98ronc setup` as a KernelEx program, restart, `k98ronc report`: every line should
    equal 98 SE's log (HKCU's order apart), with `[rec] ... records: 0`. Repeat with KernelEx disabled for
    K98RONC.EXE (`off`): the output must stay 95's (the long names `[left]`, no record made).
- **Folders removed at reboot.** NSIS removes an in-use folder with a `DIRNUL=` line in WININIT.INI. Windows 95's
  WININIT deletes every file but not the folder (measured); 98's removes the folder. WININIT runs in real mode
  before Windows, so it is not patched. For DIRNUL lines that KernelEx programs write, KernelEx 95 does what 98's
  WININIT does (inventory DIRNUL): kexbases notes the WININIT.INI DIRNUL lines that were not there when a KernelEx
  program started and are there when it ends (`apilibs/kexbases/k95/k95_dirnul.c`, kept as
  HKLM\Software\KernelEx\Dirnul95 with their order), and at the next start KernelEx.dll, in MPREXE before the shell
  starts, removes those folders after WININIT has deleted their files (`core/dirnul95.cpp`) and deletes the records.
  As measured on 98 SE (`verify/k98dirn.c`, parity logs s98x/u95x): a folder goes with everything in it (a file no
  line deleted, a subfolder listed after its parent), a line naming a folder by a long name (not 8.3, e.g. with a
  blank) is not done (98's WININIT runs in real mode without long names), short names and lower case work, an
  empty read-only folder goes, and so do a read-only file, a hidden system file and a file three folders deep with
  their folders (`k98dirn` cases H, S, T; logs s98f): Windows 95's DeleteFileA refuses a read-only file, so here its
  attribute is cleared first (put back if it still cannot be deleted, e.g. in use); a long-named folder (LongFolderX)
  stays as on 98. Never removed here: a drive root,
  the Windows and system folders and the folders holding them. Lines written by programs KernelEx does not run stay as 95
  leaves them; MPREXE, which loads kexbases itself for KernelEx's start, never records (it is not a KernelEx
  program, and its detach would otherwise take the whole session's lines). Not covered: KernelEx's own uninstaller (KernelEx is gone at the next start, so an empty
  `C:\WINDOWS\KernelEx` still remains on 95 after uninstalling - no record is made once HKLM\Software\KernelEx is
  gone), a program ended with TerminateProcess, and a line a 95 program writes while a KernelEx program runs (taken
  as the KernelEx program's).

The setup is made with NSIS 2.51, like the stock one with NSIS 2 (NSIS 3 stubs do not run on Windows 95).
`tools/build-makensis251.sh` builds makensis on Linux from the NSIS 2.51 source and uses the official stubs and
plug-ins. NSIS 2.51's POSIX makensis is not 64-bit clean; the script fixes the host types it measured as wrong.
One of them (`COLORREF`/`HBRUSH` 8 bytes, which moves the SetCtlColors records) made a setup read past its own
header on Windows 95 and stop with "Error decompressing data". With the fixes, `KernelEx.nsi` builds
byte-identical to the official makensis.exe 2.51.

Testing the setup's user interface in QEMU: run Windows 95/98 under TCG (emulated CPU). Under KVM on fast host
CPUs Windows 9x's COMCTL32 crashes in NSIS wizard pages on a clean 98 without KernelEx too - a timing problem of
the host, not of the setup.

## Windows 95 hangs at shutdown, rarely

About one shutdown in 200 stops at "Please wait while your computer shuts down", with and without KernelEx (counted on one
virtual machine: 1 of 197 without KernelEx, 3 of 517 with pre-release 6, 4 of 563 with the version after it). While it
ends the programs, Windows suspends a thread that is just inside KERNEL32 and holds its global lock; every other thread then
waits for that lock. In the hangs looked at, with and without KernelEx, the thread was at the same place in KERNEL32.
KernelEx does not change this: it would have to change KERNEL32 for every program.

## Diagnostics

`make -f Makefile.clang OUT=out_e9 E9DEBUG=1 vxd` builds a VxD whose debug messages go to I/O port 0E9h
(QEMU: `-chardev file,id=dbg,path=x.txt -device isa-debugcon,chardev=dbg,iobase=0xe9`). This is how the FS = 0
boot failure was found.

## CPUs

KernelEx runs on every CPU Windows 9x runs on, the 486 included, with or without CPUID. The DLLs are compiled
for the 486 (`-march=i486 -mtune=generic -mno-mmx -mno-sse`), the VxDs with Watcom's 486 setting (`-4s`; SSE95.VXD
uses `-6s` only because Watcom's inline assembler takes SSE instructions with it). The compiler setting alone is
not trusted: `make -f Makefile.clang` ends with `sse-check` and `cpu-check`. `tools/cpu486check.py` disassembles
every DLL and verify.exe (llvm-objdump) and every VxD object (wdis - llvm-objdump cannot read LE files, and VxDs link no
libraries, so the objects are all their code) and fails on any instruction a 486 lacks: Pentium (CPUID,
CMPXCHG8B, RDTSC, RDMSR/WRMSR, CR4), Pentium Pro and later (CMOV, FCMOV, FCOMI, UD2, multi-byte NOPs,
SYSENTER, RDPMC), MMX/3DNow, SSE and later. Only code that runs after a CPUID check is allowed, per function:
kexbases' `get_cpuinfo` (after the EFLAGS ID test) and its SSE probe, and SSE95.VXD's CPU test, CR4 and register
switching. Library code the toolchain links in is checked too - kexbasen's getaddrinfo/getnameinfo fallback is
KernelEx's own code for that reason (`verify/kaddr.c`: the same answers as the 4.5.2 release on Windows 98).
A CPU without CPUID reports no optional features to IsProcessorFeaturePresent, only a missing FPU (from the EM
bit).

Tested on emulated CPUs (QEMU TCG): Windows 95 OSR 2.5 with `-cpu 486` and `-cpu pentium`, Windows 98 SE with
`-cpu 486` (the setup ran there too). The test programs, rebuilt for the 486 with an i486 MinGW start-up code (the
usual MinGW CRTs contain CMOV), give the same results as on a modern CPU: k452test 47/2 and k98api 52/1 on both
systems, every other 95 test log unchanged. Lines that differ: handles, process ids, addresses, timings, and a
few test lines that print a value next to the call that changes it - clang evaluates those arguments left to
right, GCC (the reference builds) right to left. IsProcessorFeaturePresent gave the right answers (486: no
CMPXCHG8B/MMX/RDTSC; Pentium MMX: all three). QEMU's 486 model has CPUID (a DX4), so the path for CPUs without
CPUID was run with test builds on Windows 95: kexbases with its EFLAGS.ID test forced to "no CPUID" (every
IsProcessorFeaturePresent answer 0, the FPU one from the EM bit; Windows and KernelEx start and run the test
programs) and SSE95.VXD forced the same way (the VxD stays inactive, SSE is reported missing).

### Office XP (pre-release 5)

Office XP Professional installs and runs when `SETUP.EXE` and `%WINDIR%\SYSTEM\MSIEXEC.EXE` are both in Windows 98 SE mode:
KernelEx's own rule for MSIEXEC.EXE is the default mode, in which Windows Installer reports Windows 95 and Office's System
Files Update stops. On a Windows 95 with Microsoft's updates that update replaces five fonts and CP_1252.NLS only. Word, Excel,
PowerPoint and Access: documents written, saved and opened again. FrontPage was only started.

Fixed: with Office XP installed Explorer ended at every start of Windows ("stack fault in KERNEL32.DLL"). KernelEx's
ImageList_Read asked GetProcAddress for COMCTL32's own function. In a process that has not loaded kexbases.dll KERNEL32 takes
the call for the EXE's, so the answer was KernelEx's function again, which called itself until the stack was full. All
functions in `apilibs/kexbases/k95` and `common/k95imp.c` now use kexGetProcAddress, which always gives Windows' function.

Fixed after pre-release 5: Outlook 2002's first start ended in MSMAPI32.DLL while it created the profile. Windows 95's
InterlockedIncrement and InterlockedDecrement return only the sign of the new value (-1, 0, 1), Windows 98's the value
itself. MSMAPI32 compares the count a release returns with the references held inside the object; on 95 "2 left" looked
like "1 left", it closed the registry key of a section still in use, the next read failed with ERROR_BADKEY, and Outlook
went on without a profile. KernelEx programs now get the exact value on 95 too (`apilibs/kexbases/k95/k95_interlocked.c`,
`verify/k98ilk.c`: every answer as on 98 SE). Native 95 programs keep Windows 95's functions.

### Office 2003 (after pre-release 5)

Compared with Windows 98 SE and KernelEx 4.5.2 (IE 6 SP1 installed there: without it the setup rejects its own CD after the
product key; Windows 95 had Microsoft's updates with IE 5.5 SP2). `SETUP.EXE` starts on neither system (error C06D007F, an
ADVAPI32 function both lack); `PRO11.MSI` installs. The programs need Windows 2000 mode for the folder `Microsoft Office`: in
the default mode Word does not start on 98 and shows garbled edit boxes on 95.

Same on both, with pre-release 6: Word writes, saves and reopens; Excel opens and calculates (saving checked on 95 only); Access
creates a database; Publisher opens. PowerPoint's slide stayed grey and saving failed, Outlook did not start ("file not
found"), InfoPath closed itself and CTFMON.EXE ended with a stack fault at almost every start on 98 and at times on 95.

Fixed after pre-release 6, on both systems (`verify/k98o11.c`: the same log on 95 and 98):
- PowerPoint: StgCreateStorageEx and StgOpenStorageEx are new; CreateEnhMetaFileW takes a missing description;
  GetRandomRgn gives only the system region in screen coordinates; EnumDisplaySettingsW no longer writes a private part of
  a size the caller never set (24 KB over PowerPoint's stack in its slide show). Office's own UNICOWS.DLL 1.0 has the second
  and fourth fault, too.
- Outlook: CoAllowSetForegroundWindow, the event tracing functions and NetUserChangePassword are new; OpenThreadToken gives a
  token only while the thread impersonates; the profile functions read and write Unicode INI files; the Unicode INF
  functions work.
- InfoPath: a DLL's window class is found without an instance; pictures load from a module loaded as data. It needs
  Internet Explorer 6 (designed and saved a form on both systems).
- CTFMON: CallNextHookEx never gives the same event to the same hook twice (`verify/k98hook.c`).
"Windows configures Office" still appears at the start of a program on both systems.

Different: with MDAC 2.6 or later (which no longer brings the Jet ODBC drivers) the setup reports five ODBC data sources it
cannot create (error 1919, Ignore); 98 SE's MDAC 2.1 still has the drivers.

Fixed for it: a registry key name with one backslash at the end. Windows 98 ignores the backslash, Windows 95 finds such a
key only while it has subkeys. Office's speech module (SPTIP.DLL) could not read "...\CTF\Sapilayr\", took itself for not
set up and dropped the list of input methods while MSCTF was using it: Excel crashed at its start and PowerPoint hung.
KernelEx programs now get 98's answers (`apilibs/kexbases/k95/k95_regname.c`, `verify/k98rkey.c`).
