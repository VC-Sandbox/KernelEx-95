/*
 *  k98tend - does a program end when its start routine returns although it used a waitable timer, a registry watch or
 *  SetThreadExecutionState (KernelEx-95 runs those on threads of its own)? The start routine returns, nobody calls
 *  ExitProcess. Every case runs as a child; printed: ended in time or not, exit code. Output k98tend.log beside the EXE.
 *
 *  This program is free software; you can redistribute it and/or modify it under the terms of the GNU General Public
 *  License as published by the Free Software Foundation; version 2 of the License.
 *
 *  build: i686-w64-mingw32-gcc -Os -march=i486 -fno-builtin -nostdlib -Wl,-e,_entry@0 -Wl,--subsystem,windows:4.0
 *         -Wl,--major-os-version,4 -Wl,--disable-dynamicbase -s k98tend.c -o K98TEND.EXE -lkernel32 -ladvapi32 -luser32
 */
#define _WIN32_WINNT 0x0500
#include <windows.h>

static HANDLE out;
static void put(const char *s) { DWORD w; WriteFile(out, s, lstrlenA(s), &w, NULL); }
static HANDLE late_ev;

static DWORD WINAPI late(LPVOID p) { Sleep(2500); return (DWORD) p; }
static DWORD WINAPI waiter(LPVOID p) { return WaitForSingleObject(late_ev, 4000) == WAIT_OBJECT_0 ? 21 : 22; }

static void timer(LONG ms, LONG period);
static DWORD WINAPI quick(LPVOID p) { Sleep(500); return 0; }
static DWORD WINAPI owner(LPVOID p) { timer(600000, 0); return 0; }

static void timer(LONG ms, LONG period)
{
	HANDLE (WINAPI *c)(void *, BOOL, LPCSTR) = (void *) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "CreateWaitableTimerA");
	BOOL (WINAPI *s)(HANDLE, const LARGE_INTEGER *, LONG, void *, void *, BOOL) = (void *) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "SetWaitableTimer");
	LARGE_INTEGER d;
	late_ev = c(NULL, FALSE, NULL);
	d.QuadPart = -10000LL * ms;
	s(late_ev, &d, period, NULL, NULL, FALSE);
}
static void regwatch(void)
{
	HKEY k;
	RegOpenKeyExA(HKEY_CURRENT_USER, "Software", 0, KEY_READ, &k);
	RegNotifyChangeKeyValue(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, CreateEventA(NULL, FALSE, FALSE, NULL), TRUE);
}
static void state(void)
{
	DWORD (WINAPI *s)(DWORD) = (void *) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "SetThreadExecutionState");
	if (s) s(0x80000003);
}

static const char *const cases[] = { "0 nothing", "1 timer not due", "2 periodic timer", "3 registry watch", "4 execution state",
	"5 all of them", "6 timer, own thread ends 2.5 s later with 9", "7 timer wakes the own thread after 1 s (21)",
	"8 timer, ExitThread(6)", "9 timer, ExitProcess(4)",
	"A timer in another thread (0), main waits for it", "B timer in main, a thread (0) ends long before main (5)" };

DWORD __stdcall entry(void)
{
	char *c = GetCommandLineA(), me[MAX_PATH], t[400]; DWORD tid, i, n;
	for (n = lstrlenA(c); n && c[n - 1] == ' '; n--) ;
	if (n > 2 && c[n - 2] == '#')
	{
		switch (c[n - 1])
		{
		case '1': timer(600000, 0); break;
		case '2': timer(100, 100); break;
		case '3': regwatch(); break;
		case '4': state(); break;
		case '5': timer(600000, 0); regwatch(); state(); break;
		case '6': timer(600000, 0); CreateThread(NULL, 0, late, (void *) 9, 0, &tid); break;
		case '7': timer(1000, 0); CreateThread(NULL, 0, waiter, NULL, 0, &tid); break;
		case '8': timer(600000, 0); ExitThread(6);
		case '9': timer(600000, 0); ExitProcess(4);
		case 'A': WaitForSingleObject(CreateThread(NULL, 0, owner, NULL, 0, &tid), INFINITE); break;
		case 'B': CloseHandle(CreateThread(NULL, 0, quick, NULL, 0, &tid)); timer(600000, 0); Sleep(1500); break;
		}
		return 5;
	}
	GetModuleFileNameA(NULL, me, MAX_PATH);
	lstrcpyA(t, me); lstrcpyA(t + lstrlenA(t) - 3, "LOG");
	out = CreateFileA(t, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		STARTUPINFOA si; PROCESS_INFORMATION pi; DWORD r, code = 0, t0, ms; char *z = (char *) &si;
		for (n = 0; n < sizeof(si); n++) z[n] = 0;
		si.cb = sizeof(si); wsprintfA(t, "\"%s\" #%c", me, cases[i][0]);
		t0 = GetTickCount();
		if (!CreateProcessA(NULL, t, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { put("no process\r\n"); continue; }
		r = WaitForSingleObject(pi.hProcess, 7000); ms = GetTickCount() - t0;
		GetExitCodeProcess(pi.hProcess, &code);
		wsprintfA(t, "%-50s %s, exit code %lu, after %s\r\n", cases[i], r ? "STILL RUNNING" : "ended", code, r ? "7 s" : ms < 900 ? "less than 0.9 s" : ms < 2000 ? "0.9 to 2 s" : ms < 4000 ? "2 to 4 s" : "over 4 s");
		put(t);
		if (r) TerminateProcess(pi.hProcess, 99);
		CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
	}
	put("done\r\n"); CloseHandle(out);
	ExitProcess(0);
}
