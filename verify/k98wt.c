/*
 *  k98wt - waitable timers as Windows 98 SE answers (GPL v2). WTIMER: on Windows 95 KernelEx makes a timer an event
 *  plus a per-process timer thread; this records what 98 does where that design may differ: names shared with events
 *  and mutexes, bad handles, manual/synchronization timers, periodic timers, cancel, fResume, the completion routine
 *  (on which thread, in SleepEx), a closed timer whose handle value is used again, set/cancel from another process
 *  (OpenWaitableTimer in a child), the thread count (Toolhelp). Run on 98 SE and on 95 with KernelEx, diff the logs.
 *    k98wt            (log k98wt.log beside the EXE; "k98wt child cancel|set NAME" is the child part)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98wt.exe k98wt.c
 */
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

typedef HANDLE (WINAPI *cwt_t)(LPSECURITY_ATTRIBUTES, BOOL, LPCSTR);
typedef HANDLE (WINAPI *owt_t)(DWORD, BOOL, LPCSTR);
typedef BOOL (WINAPI *swt_t)(HANDLE, const LARGE_INTEGER*, LONG, PTIMERAPCROUTINE, LPVOID, BOOL);
typedef BOOL (WINAPI *cnwt_t)(HANDLE);

static FILE* g;
static cwt_t cwt;
static owt_t owt;
static swt_t swt;
static cnwt_t cnwt;
static volatile LONG apc_count;
static volatile DWORD apc_tid;

static void CALLBACK routine(LPVOID arg, DWORD lo, DWORD hi)
{
	InterlockedIncrement((LONG*) &apc_count);
	apc_tid = GetCurrentThreadId();
}

static const char* hres(HANDLE h)
{
	return h ? "handle" : "NULL";
}

static const char* wres(DWORD r)
{
	static char b[16];
	if (r == WAIT_OBJECT_0) return "signalled";
	if (r == WAIT_TIMEOUT) return "timeout";
	if (r == WAIT_IO_COMPLETION) return "WAIT_IO_COMPLETION";
	if (r == WAIT_FAILED) return "WAIT_FAILED";
	sprintf(b, "%lu", r);
	return b;
}

static int threads(void)
{
	HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	THREADENTRY32 te;
	int n = 0;
	if (s == INVALID_HANDLE_VALUE)
		return -1;
	te.dwSize = sizeof(te);
	if (Thread32First(s, &te))
		do
			if (te.th32OwnerProcessID == GetCurrentProcessId())
				n++;
		while (Thread32Next(s, &te));
	CloseHandle(s);
	return n;
}

static void due_ms(LARGE_INTEGER* li, LONG ms)
{
	li->QuadPart = -(LONGLONG) ms * 10000;
}

static void names(void)
{
	HANDLE t1, t2, e, m, x;
	t1 = cwt(NULL, TRUE, "K98WT_T1");
	fprintf(g, "CreateWaitableTimerA(K98WT_T1) -> %s error %lu\n", hres(t1), GetLastError());
	SetLastError(0);
	t2 = cwt(NULL, TRUE, "K98WT_T1");
	fprintf(g, "again -> %s error %lu\n", hres(t2), GetLastError());
	SetLastError(0);
	x = CreateEventA(NULL, FALSE, FALSE, "K98WT_T1");
	fprintf(g, "CreateEventA(timer name) -> %s error %lu\n", hres(x), GetLastError());
	if (x) CloseHandle(x);
	SetLastError(0);
	x = OpenEventA(EVENT_ALL_ACCESS, FALSE, "K98WT_T1");
	fprintf(g, "OpenEventA(timer name) -> %s error %lu\n", hres(x), GetLastError());
	if (x) CloseHandle(x);
	SetLastError(0);
	x = CreateMutexA(NULL, FALSE, "K98WT_T1");
	fprintf(g, "CreateMutexA(timer name) -> %s error %lu\n", hres(x), GetLastError());
	if (x) CloseHandle(x);
	SetLastError(0);
	x = owt(TIMER_ALL_ACCESS, FALSE, "K98WT_T1");
	fprintf(g, "OpenWaitableTimerA(timer name) -> %s error %lu\n", hres(x), GetLastError());
	if (x) CloseHandle(x);
	if (t2) CloseHandle(t2);
	if (t1) CloseHandle(t1);

	e = CreateEventA(NULL, TRUE, FALSE, "K98WT_E1");
	SetLastError(0);
	x = cwt(NULL, TRUE, "K98WT_E1");
	fprintf(g, "CreateWaitableTimerA(event name) -> %s error %lu\n", hres(x), GetLastError());
	if (x) CloseHandle(x);
	SetLastError(0);
	x = owt(TIMER_ALL_ACCESS, FALSE, "K98WT_E1");
	fprintf(g, "OpenWaitableTimerA(event name) -> %s error %lu\n", hres(x), GetLastError());
	if (x) CloseHandle(x);
	CloseHandle(e);
	m = CreateMutexA(NULL, FALSE, "K98WT_M1");
	SetLastError(0);
	x = cwt(NULL, TRUE, "K98WT_M1");
	fprintf(g, "CreateWaitableTimerA(mutex name) -> %s error %lu\n", hres(x), GetLastError());
	if (x) CloseHandle(x);
	CloseHandle(m);
	SetLastError(0);
	x = owt(TIMER_ALL_ACCESS, FALSE, "K98WT_NONE");
	fprintf(g, "OpenWaitableTimerA(no such name) -> %s error %lu\n", hres(x), GetLastError());
	SetLastError(0);
	x = cwt(NULL, TRUE, "");
	fprintf(g, "CreateWaitableTimerA(\"\") -> %s error %lu\n", hres(x), GetLastError());
	if (x) CloseHandle(x);
}

static void bad_handles(void)
{
	static const struct { HANDLE h; const char* n; } bad[] =
		{ { NULL, "NULL" }, { INVALID_HANDLE_VALUE, "INVALID_HANDLE_VALUE" }, { (HANDLE) 0x1234, "0x1234" } };
	LARGE_INTEGER li;
	HANDLE e = CreateEventA(NULL, TRUE, FALSE, NULL);
	int i;
	BOOL r;
	due_ms(&li, 100);
	for (i = 0 ; i < 3 ; i++)
	{
		SetLastError(0);
		r = swt(bad[i].h, &li, 0, NULL, NULL, FALSE);
		fprintf(g, "SetWaitableTimer(%s) -> %d error %lu", bad[i].n, r, GetLastError());
		SetLastError(0);
		r = cnwt(bad[i].h);
		fprintf(g, "; CancelWaitableTimer -> %d error %lu\n", r, GetLastError());
	}
	SetLastError(0);
	r = swt(e, &li, 0, NULL, NULL, FALSE);
	fprintf(g, "SetWaitableTimer(an event) -> %d error %lu", r, GetLastError());
	SetLastError(0);
	r = cnwt(e);
	fprintf(g, "; CancelWaitableTimer(an event) -> %d error %lu\n", r, GetLastError());
	fprintf(g, "the event after 300 ms -> %s\n", wres(WaitForSingleObject(e, 300)));
	CloseHandle(e);
}

static void behaviour(void)
{
	LARGE_INTEGER li;
	HANDLE t;
	DWORD t0, n, r;
	BOOL b;
	int th0 = threads(), th1;

	t = cwt(NULL, TRUE, NULL);
	th1 = threads();
	fprintf(g, "threads: +%d after CreateWaitableTimer", th1 - th0);
	due_ms(&li, 100);
	b = swt(t, &li, 0, NULL, NULL, FALSE);
	fprintf(g, ", +%d after SetWaitableTimer (-> %d)\n", threads() - th0, b);
	t0 = GetTickCount();
	r = WaitForSingleObject(t, 2000);
	fprintf(g, "manual timer 100 ms -> %s %s; again -> %s\n", wres(r), GetTickCount() - t0 < 400 ? "in time" : "LATE",
		wres(WaitForSingleObject(t, 0)));
	/* set again clears the state */
	due_ms(&li, 300);
	swt(t, &li, 0, NULL, NULL, FALSE);
	fprintf(g, "set again: state at once -> %s\n", wres(WaitForSingleObject(t, 0)));
	cnwt(t);
	fprintf(g, "cancelled: after 500 ms -> %s\n", wres(WaitForSingleObject(t, 500)));
	/* absolute time in the past */
	li.QuadPart = 0;
	SetLastError(0);
	b = swt(t, &li, 0, NULL, NULL, FALSE);
	fprintf(g, "due 0 (absolute, past) -> %d, state after 200 ms -> %s\n", b, wres(WaitForSingleObject(t, 200)));
	/* fResume */
	due_ms(&li, 100);
	SetLastError(0);
	b = swt(t, &li, 0, NULL, NULL, TRUE);
	fprintf(g, "fResume TRUE -> %d error %lu, state after 400 ms -> %s\n", b, GetLastError(),
		wres(WaitForSingleObject(t, 400)));
	/* negative period */
	SetLastError(0);
	b = swt(t, &li, -1, NULL, NULL, FALSE);
	fprintf(g, "period -1 -> %d error %lu\n", b, GetLastError());
	CloseHandle(t);

	/* synchronization timer: one waiter released */
	t = cwt(NULL, FALSE, NULL);
	due_ms(&li, 100);
	swt(t, &li, 0, NULL, NULL, FALSE);
	r = WaitForSingleObject(t, 2000);
	fprintf(g, "synchronization timer -> %s; again -> %s\n", wres(r), wres(WaitForSingleObject(t, 0)));
	/* periodic */
	due_ms(&li, 50);
	swt(t, &li, 50, NULL, NULL, FALSE);
	t0 = GetTickCount();
	n = 0;
	while (GetTickCount() - t0 < 1000)
		if (WaitForSingleObject(t, 200) == WAIT_OBJECT_0)
			n++;
	cnwt(t);
	/* 9x timers tick every 55 ms: a range, not an exact count */
	fprintf(g, "periodic 50 ms for 1 s: %s signals\n", n >= 10 && n <= 21 ? "10..21" : (n < 10 ? "FEWER" : "MORE"));
	CloseHandle(t);

	/* completion routine */
	t = cwt(NULL, TRUE, NULL);
	due_ms(&li, 100);
	apc_count = 0;
	apc_tid = 0;
	swt(t, &li, 0, routine, NULL, FALSE);
	Sleep(300);
	fprintf(g, "routine: after Sleep(300) %ld calls", apc_count);
	r = SleepEx(1000, TRUE);
	fprintf(g, "; SleepEx(alertable) -> %s, %ld calls, on %s thread\n", wres(r), apc_count,
		apc_tid == GetCurrentThreadId() ? "the setting" : "another");
	/* periodic routine, cancelled from the routine count */
	apc_count = 0;
	due_ms(&li, 50);
	swt(t, &li, 50, routine, NULL, FALSE);
	t0 = GetTickCount();
	while (GetTickCount() - t0 < 600)
		SleepEx(100, TRUE);
	cnwt(t);
	n = apc_count;
	SleepEx(300, TRUE);
	fprintf(g, "periodic routine 600 ms: %s calls; after cancel %s\n", n >= 3 && n <= 13 ? "3..13" :
		(n < 3 ? "FEWER" : "MORE"), apc_count == (LONG) n ? "none" : "MORE");
	CloseHandle(t);
}

static void close_reuse(void)
{
	LARGE_INTEGER li;
	HANDLE t = cwt(NULL, TRUE, NULL), e;
	DWORD tv = (DWORD) t;
	due_ms(&li, 200);
	swt(t, &li, 0, NULL, NULL, FALSE);
	CloseHandle(t);
	e = CreateEventA(NULL, TRUE, FALSE, NULL);
	fprintf(g, "closed set timer, new event %s the handle value; event after 600 ms -> %s\n",
		(DWORD) e == tv ? "reuses" : "does not reuse", wres(WaitForSingleObject(e, 600)));
	CloseHandle(e);
}

static void cross_process(const char* me)
{
	LARGE_INTEGER li;
	HANDLE t = cwt(NULL, TRUE, "K98WT_X");
	char cmd[MAX_PATH + 64];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	int k;
	for (k = 0 ; k < 2 ; k++)
	{
		if (k == 0)
		{
			due_ms(&li, 500);
			swt(t, &li, 0, NULL, NULL, FALSE);
		}
		else
			cnwt(t);
		sprintf(cmd, "\"%s\" child %s K98WT_X", me, k == 0 ? "cancel" : "set");
		memset(&si, 0, sizeof(si));
		si.cb = sizeof(si);
		if (!CreateProcessA(me, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
		{
			fprintf(g, "child: CreateProcess failed %lu\n", GetLastError());
			continue;
		}
		WaitForSingleObject(pi.hProcess, 5000);
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);
		fprintf(g, "%s: timer in this process after 900 ms -> %s\n", k == 0 ? "set here, child cancels" :
			"child sets 100 ms and ends", wres(WaitForSingleObject(t, 900)));
	}
	CloseHandle(t);
}

int main(int argc, char** argv)
{
	char path[MAX_PATH], me[MAX_PATH], *p;
	HMODULE k32 = GetModuleHandleA("KERNEL32.DLL");
	cwt = (cwt_t) GetProcAddress(k32, "CreateWaitableTimerA");
	owt = (owt_t) GetProcAddress(k32, "OpenWaitableTimerA");
	swt = (swt_t) GetProcAddress(k32, "SetWaitableTimer");
	cnwt = (cnwt_t) GetProcAddress(k32, "CancelWaitableTimer");
	GetModuleFileNameA(NULL, me, MAX_PATH);
	if (argc > 3 && !strcmp(argv[1], "child"))
	{
		HANDLE t = owt ? owt(TIMER_ALL_ACCESS, FALSE, argv[3]) : NULL;
		LARGE_INTEGER li;
		if (!t)
			return 2;
		if (!strcmp(argv[2], "cancel"))
			cnwt(t);
		else
		{
			due_ms(&li, 100);
			swt(t, &li, 0, NULL, NULL, FALSE);
			Sleep(300);   /* 98's timer lives in the object; here the child stays until it is due */
		}
		CloseHandle(t);
		return 0;
	}
	strcpy(path, me);
	p = strrchr(path, '\\');
	strcpy(p ? p + 1 : path, "k98wt.log");
	g = fopen(path, "w");
	if (!g)
		return 1;
	fprintf(g, "GetVersion %08lx\n", GetVersion());
	if (!cwt || !owt || !swt || !cnwt)
	{
		fprintf(g, "waitable timer functions missing\n");
		fclose(g);
		return 0;
	}
	names();
	bad_handles();
	behaviour();
	close_reuse();
	cross_process(me);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
