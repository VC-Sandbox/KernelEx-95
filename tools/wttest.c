/*
 *  wttest.c: build-machine check of common/k95imp.c's Windows 95 waitable timers (an event + a per-process timer
 *  thread), run under Wine: verify/k98wt.c is compiled against the 95 fallbacks (k95imp.c's binding to the real
 *  functions is made to fail). Diff its log with the plain k98wt.exe's log under Wine (NT behaviour): the
 *  differences are WTIMER's open items (names shared with events, cross-process cancel, the extra thread).
 *    LLVM=/home/claude/tc/llvm-mingw-20250114-msvcrt-ubuntu-20.04-x86_64
 *    $LLVM/bin/i686-w64-mingw32-clang++ -O1 -w -fms-extensions -I common -static -o wttest.exe tools/wttest.c -lgdi32
 *    (each EXE in its own folder) wine k98wt.exe; wine wttest.exe; diff the two k98wt.log
 */
#include <windows.h>

/* KernelEx process storage: one process here */
static void* ps[16];
static int psn;
extern "C" int kexPsAllocIndex(void) { return psn < 16 ? psn++ : -1; }
extern "C" void* kexPsGetValue(int i) { return ps[i]; }
extern "C" int kexPsSetValue(int i, void* v) { ps[i] = v; return 1; }
#define __KEXCORESDK_H

/* k95imp.c binds to the real functions with GetProcAddress: the timer ones are "not there" */
static FARPROC WINAPI bind_gpa(HMODULE m, LPCSTR n)
{
	if (!lstrcmpA(n, "CreateWaitableTimerA") || !lstrcmpA(n, "OpenWaitableTimerA") || !lstrcmpA(n, "SetWaitableTimer") ||
			!lstrcmpA(n, "CancelWaitableTimer"))
		return NULL;
	return GetProcAddress(m, n);
}
#define GetProcAddress bind_gpa
#include "../common/k95imp.c"
#undef GetProcAddress


static FARPROC WINAPI probe_gpa(HMODULE m, LPCSTR n)
{
	if (!lstrcmpA(n, "CreateWaitableTimerA")) return (FARPROC) k95_CreateWaitableTimerA;
	if (!lstrcmpA(n, "OpenWaitableTimerA")) return (FARPROC) k95_OpenWaitableTimerA;
	if (!lstrcmpA(n, "SetWaitableTimer")) return (FARPROC) k95_SetWaitableTimer;
	if (!lstrcmpA(n, "CancelWaitableTimer")) return (FARPROC) k95_CancelWaitableTimer;
	return GetProcAddress(m, n);
}
/* kexbases' CloseHandle on Windows 95 (k95_kernel32.c) */
static BOOL WINAPI t_CloseHandle(HANDLE h)
{
	k95_timer_closed(h);
	return CloseHandle(h);
}
#define GetProcAddress probe_gpa
#define CloseHandle t_CloseHandle
#include "../verify/k98wt.c"
