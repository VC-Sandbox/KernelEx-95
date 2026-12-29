/*
 *  k98dbgp - GetProcAddress and KERNEL32 calls in a program that is being debugged, as Windows 98 SE answers (GPL v2).
 *  While a process is debugged Windows 9x puts stubs before the KERNEL32 functions GetProcAddress gives it; KernelEx has to
 *  see the real caller behind them (core/internals.cpp, debug_stub_caller95).
 *
 *    k98dbgp           (log k98dbgp.log beside the EXE; "k98dbgp child LOG" is the debugged part)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98dbgp.exe k98dbgp.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef FARPROC (WINAPI *gpa_t)(HMODULE, LPCSTR);
typedef BOOL (WINAPI *idp_t)(void);

static void child(const char* log, const char* when)
{
	static const char* const names[] = { "IsDebuggerPresent", "GetLongPathNameA", "InterlockedCompareExchange", "GetProcAddress",
			"InterlockedIncrement", "NoSuchFunction" };
	FILE* f = fopen(log, "a");
	HMODULE k = GetModuleHandleA("KERNEL32");
	gpa_t gpa = (gpa_t) GetProcAddress(k, "GetProcAddress");    /* debugged: a stub, the inner calls go through it */
	BYTE* heap = (BYTE*) VirtualAlloc(NULL, 4096, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
	idp_t idp;
	int i;
	if (!f || !gpa || !heap)
		return;
	/* the call from memory outside any module, as unpacked code makes it: push the name / push the module / call the stub / ret 12 */
	memcpy(heap, "\xff\x74\x24\x0c\xff\x74\x24\x0c\xff\x54\x24\x0c\xc2\x0c\x00", 15);
	for (i = 0 ; i < (int) (sizeof(names) / sizeof(names[0])) ; i++)
	{
		FARPROC a = GetProcAddress(k, names[i]), b, c;
		SetLastError(0);
		b = gpa(k, names[i]);
		c = ((FARPROC (WINAPI*)(gpa_t, HMODULE, LPCSTR)) heap)(gpa, k, names[i]);
		fprintf(f, "%s %s: imported GetProcAddress %s, its own result %s, called from heap memory %s, err %lu\n", when, names[i],
				a ? "found" : "NULL", b ? "found" : "NULL", c ? "found" : "NULL", GetLastError());
	}
	idp = (idp_t) gpa(k, "IsDebuggerPresent");
	fprintf(f, "%s IsDebuggerPresent() = %d\n", when, idp ? idp() : -1);
	fclose(f);
}

int main(int argc, char** argv)
{
	char path[MAX_PATH], log[MAX_PATH], cmd[3 * MAX_PATH], *p;
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	DEBUG_EVENT ev;
	int n = 0;
	if (argc > 2 && !strcmp(argv[1], "child"))
	{
		child(argv[2], "debugged");
		return 7;
	}
	GetModuleFileNameA(NULL, path, MAX_PATH);
	strcpy(log, path);
	p = strrchr(log, '\\');
	strcpy(p ? p + 1 : log, "k98dbgp.log");
	DeleteFileA(log);
	child(log, "alone");
	sprintf(cmd, "%s child %s", path, log);
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &si, &pi))
		return 1;
	while (n < 2000 && WaitForDebugEvent(&ev, 20000))
	{
		DWORD how = DBG_CONTINUE;
		n++;
		if (ev.dwDebugEventCode == EXCEPTION_DEBUG_EVENT && ev.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
			how = DBG_EXCEPTION_NOT_HANDLED;
		ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, how);
		if (ev.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT)
		{
			FILE* f = fopen(log, "a");
			fprintf(f, "child ended with %lu\n", ev.u.ExitProcess.dwExitCode);
			fclose(f);
			return 0;
		}
	}
	return 2;
}
