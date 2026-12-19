/*
 *  k98mwmo - MsgWaitForMultipleObjectsEx flags (GPL v2). MSGWAIT: KernelEx-95's MsgWaitForMultipleObjectsEx ignored
 *  MWMO_ALERTABLE (APCs, waitable-timer completion routines and ReadFileEx completions never ran inside a message
 *  loop) and MWMO_INPUTAVAILABLE. Run on 98 SE and on 95 with KernelEx and diff the logs (times are printed in
 *  buckets, so slices do not show).
 *    k98mwmo          (log k98mwmo.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98mwmo.exe k98mwmo.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifndef MWMO_INPUTAVAILABLE
#define MWMO_INPUTAVAILABLE 4
#endif

typedef DWORD (WINAPI *mwmo_t)(DWORD, const HANDLE*, DWORD, DWORD, DWORD);
typedef HANDLE (WINAPI *cwt_t)(LPSECURITY_ATTRIBUTES, BOOL, LPCSTR);
typedef BOOL (WINAPI *swt_t)(HANDLE, const LARGE_INTEGER*, LONG, PTIMERAPCROUTINE, LPVOID, BOOL);

static FILE* g;
static mwmo_t mwmo;
static volatile LONG apc_runs, timer_runs;
static HANDLE main_thread;

static void CALLBACK apc(ULONG_PTR p)
{
	InterlockedIncrement((LONG*) &apc_runs);
}

static void CALLBACK timer_apc(LPVOID arg, DWORD lo, DWORD hi)
{
	InterlockedIncrement((LONG*) &timer_runs);
}

static const char* bucket(DWORD ms)
{
	if (ms < 50) return "<50ms";
	if (ms < 400) return "50-400ms";
	if (ms < 900) return "400-900ms";
	if (ms < 2000) return "900-2000ms";
	return ">=2000ms";
}

static const char* res(DWORD r, DWORD n)
{
	static char b[32];
	if (r == WAIT_TIMEOUT) return "WAIT_TIMEOUT";
	if (r == WAIT_IO_COMPLETION) return "WAIT_IO_COMPLETION";
	if (r == WAIT_FAILED) return "WAIT_FAILED";
	if (r == WAIT_OBJECT_0 + n) return "WAIT_OBJECT_0+nCount (input)";
	sprintf(b, "%lu", r);
	return b;
}

static void wait(const char* what, DWORD n, HANDLE* h, DWORD ms, DWORD mask, DWORD flags)
{
	DWORD t = GetTickCount(), r, e;
	LONG a0 = apc_runs, t0 = timer_runs;
	SetLastError(0x12345678);
	r = mwmo(n, h, ms, mask, flags);
	e = GetLastError();
	fprintf(g, "%s: -> %s (%s) apc %ld timer %ld", what, res(r, n), bucket(GetTickCount() - t), apc_runs - a0,
		timer_runs - t0);
	if (r == WAIT_FAILED)
		fprintf(g, " error %lu", e);
	fputc('\n', g);
	/* clean up anything left for the next case */
	SleepEx(0, TRUE);
}

static DWORD WINAPI later_apc(LPVOID p)
{
	Sleep(150);
	QueueUserAPC(apc, main_thread, 0);
	return 0;
}

static DWORD WINAPI later_post(LPVOID p)
{
	Sleep(150);
	PostThreadMessageA((DWORD) p, WM_USER + 1, 0, 0);
	return 0;
}

static void drain(void)
{
	MSG m;
	while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
		;
}

int main(void)
{
	char path[MAX_PATH], *p;
	HANDLE ev, th, tm;
	HMODULE k32 = GetModuleHandleA("KERNEL32.DLL");
	cwt_t cwt = (cwt_t) GetProcAddress(k32, "CreateWaitableTimerA");
	swt_t swt = (swt_t) GetProcAddress(k32, "SetWaitableTimer");
	MSG m;
	LARGE_INTEGER due;
	DWORD tid;

	GetModuleFileNameA(NULL, path, MAX_PATH);
	p = strrchr(path, '\\');
	strcpy(p ? p + 1 : path, "k98mwmo.log");
	g = fopen(path, "w");
	if (!g)
		return 1;
	fprintf(g, "GetVersion %08lx\n", GetVersion());
	mwmo = (mwmo_t) GetProcAddress(GetModuleHandleA("USER32.DLL"), "MsgWaitForMultipleObjectsEx");
	fprintf(g, "MsgWaitForMultipleObjectsEx: %s\n", mwmo ? "exported" : "missing");
	if (!mwmo)
	{
		fclose(g);
		return 0;
	}
	DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &main_thread, 0, FALSE,
		DUPLICATE_SAME_ACCESS);
	PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE);   /* this thread gets a message queue */
	ev = CreateEventA(NULL, TRUE, FALSE, NULL);

	/* APC queued before the call */
	QueueUserAPC(apc, main_thread, 0);
	wait("queued APC, flags 0, 300 ms", 1, &ev, 300, QS_ALLINPUT, 0);
	QueueUserAPC(apc, main_thread, 0);
	wait("queued APC, MWMO_ALERTABLE, 2000 ms", 1, &ev, 2000, QS_ALLINPUT, MWMO_ALERTABLE);
	QueueUserAPC(apc, main_thread, 0);
	wait("queued APC, MWMO_ALERTABLE, no handles, 0 ms", 0, NULL, 0, QS_ALLINPUT, MWMO_ALERTABLE);

	/* APC queued during the call */
	th = CreateThread(NULL, 0, later_apc, NULL, 0, &tid);
	wait("APC after 150 ms, MWMO_ALERTABLE, 2000 ms", 1, &ev, 2000, QS_ALLINPUT, MWMO_ALERTABLE);
	WaitForSingleObject(th, INFINITE);
	CloseHandle(th);
	th = CreateThread(NULL, 0, later_apc, NULL, 0, &tid);
	wait("APC after 150 ms, flags 0, 600 ms", 1, &ev, 600, QS_ALLINPUT, 0);
	WaitForSingleObject(th, INFINITE);
	CloseHandle(th);

	/* waitable timer with a completion routine */
	if (cwt && swt && (tm = cwt(NULL, FALSE, NULL)) != NULL)
	{
		due.QuadPart = -100 * 10000;   /* 100 ms */
		fprintf(g, "SetWaitableTimer -> %d\n", swt(tm, &due, 0, timer_apc, NULL, FALSE));
		wait("timer routine after 100 ms, MWMO_ALERTABLE, 2000 ms", 1, &ev, 2000, QS_ALLINPUT, MWMO_ALERTABLE);
		due.QuadPart = -100 * 10000;
		swt(tm, &due, 0, timer_apc, NULL, FALSE);
		wait("timer routine after 100 ms, flags 0, 600 ms", 1, &ev, 600, QS_ALLINPUT, 0);
		/* the timer handle itself, alertable */
		due.QuadPart = -100 * 10000;
		swt(tm, &due, 0, NULL, NULL, FALSE);
		wait("timer handle after 100 ms, MWMO_ALERTABLE", 1, &tm, 2000, QS_ALLINPUT, MWMO_ALERTABLE);
		CloseHandle(tm);
	}
	else
		fprintf(g, "CreateWaitableTimerA: %s\n", cwt ? "failed" : "missing");

	/* a signalled handle and an APC: which wins */
	SetEvent(ev);
	QueueUserAPC(apc, main_thread, 0);
	wait("signalled event + queued APC, MWMO_ALERTABLE", 1, &ev, 2000, QS_ALLINPUT, MWMO_ALERTABLE);
	wait("signalled event, MWMO_ALERTABLE", 1, &ev, 2000, QS_ALLINPUT, MWMO_ALERTABLE);
	ResetEvent(ev);

	/* input: posted, then seen with GetQueueStatus/PeekMessage(PM_NOREMOVE) */
	drain();
	PostThreadMessageA(GetCurrentThreadId(), WM_USER, 0, 0);
	wait("posted message, flags 0", 1, &ev, 300, QS_ALLINPUT, 0);
	GetQueueStatus(QS_ALLINPUT);
	wait("posted message seen by GetQueueStatus, flags 0", 1, &ev, 300, QS_ALLINPUT, 0);
	wait("posted message seen, MWMO_INPUTAVAILABLE", 1, &ev, 300, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
	PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE);
	wait("posted message seen by PeekMessage, MWMO_INPUTAVAILABLE", 1, &ev, 300, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
	wait("posted message seen, MWMO_INPUTAVAILABLE, mask QS_KEY", 1, &ev, 300, QS_KEY, MWMO_INPUTAVAILABLE);
	wait("posted message seen, MWMO_INPUTAVAILABLE|MWMO_ALERTABLE", 1, &ev, 300, QS_ALLINPUT,
		MWMO_INPUTAVAILABLE | MWMO_ALERTABLE);
	drain();
	th = CreateThread(NULL, 0, later_post, (LPVOID) GetCurrentThreadId(), 0, &tid);
	wait("message posted after 150 ms, MWMO_ALERTABLE", 1, &ev, 2000, QS_ALLINPUT, MWMO_ALERTABLE);
	WaitForSingleObject(th, INFINITE);
	CloseHandle(th);
	drain();

	/* MWMO_WAITALL with an unsignalled handle and posted input */
	PostThreadMessageA(GetCurrentThreadId(), WM_USER, 0, 0);
	wait("posted message, MWMO_WAITALL, event not set", 1, &ev, 300, QS_ALLINPUT, MWMO_WAITALL);
	drain();

	/* unknown flag bits */
	wait("flags 8", 1, &ev, 100, QS_ALLINPUT, 8);
	wait("flags 0x80000000", 1, &ev, 100, QS_ALLINPUT, 0x80000000);
	wait("bad wake mask 0x80000000", 1, &ev, 100, 0x80000000, 0);

	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
