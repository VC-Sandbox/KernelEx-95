/*
 *  k98u32n - USER32 exports of Windows 98 SE without an import-library entry (GPL v2): GetMouseMovePoints and the
 *  four power thunks HasSystemSleepStarted, UserIsSystemResumeAutomatic, UserSetDeviceHoldState, UserTickleTimer;
 *  also GetMouseMovePointsEx (KernelEx's, which calls GetMouseMovePoints on 98). Every call through GetProcAddress
 *  of USER32 (KernelEx answers it from its API tables on 95). Run on 98 SE and on 95 + KernelEx and diff.
 *  Prints the return value and the last error (set to 0xDEAD before each call), and for a found point the points.
 *  The mouse is moved by the probe with SetCursorPos before the history calls; the result may still depend on what
 *  the mouse did before (98 keeps the last 64 positions).
 *    k98u32n           (log k98u32n.log in the current directory)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98u32n.exe k98u32n.c -luser32
 */
#define WINVER 0x0500
#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifndef GMMP_USE_DISPLAY_POINTS
#define GMMP_USE_DISPLAY_POINTS 1
#define GMMP_USE_HIGH_RESOLUTION_POINTS 2
typedef struct { int x, y; DWORD time; ULONG_PTR dwExtraInfo; } MOUSEMOVEPOINT;
#endif

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)

typedef int (WINAPI* gmmp_t)(UINT, MOUSEMOVEPOINT*, MOUSEMOVEPOINT*, int, DWORD);
typedef DWORD (WINAPI* f0_t)(void);
typedef DWORD (WINAPI* f1_t)(DWORD);
typedef DWORD (WINAPI* f2_t)(DWORD, DWORD);

static void points(const char* fn, gmmp_t f, UINT cb, MOUSEMOVEPOINT* in, int n, DWORD res, const char* what)
{
	MOUSEMOVEPOINT out[64];
	int r, i;
	memset(out, 0, sizeof(out));
	SetLastError(0xDEAD);
	r = f(cb, in, out, n, res);
	P("%s(%s) = %d err %lu", fn, what, r, GetLastError());
	for (i = 0 ; i < r && i < 3 && r <= 64 ; i++)
		P("  point %d: %d,%d time %s", i, out[i].x, out[i].y, out[i].time == in->time ? "= input" : "other");
}

int main(void)
{
	HMODULE u = GetModuleHandleA("USER32.DLL");
	gmmp_t f[2];
	const char* fn[2] = { "GetMouseMovePoints", "GetMouseMovePointsEx" };
	MOUSEMOVEPOINT in;
	POINT cur;
	int k;
	g = fopen("k98u32n.log", "w");
	if (!g)
		return 1;
	P("version %08lx", GetVersion());
	f[0] = (gmmp_t) GetProcAddress(u, fn[0]);
	f[1] = (gmmp_t) GetProcAddress(u, fn[1]);
	SetCursorPos(100, 100);
	Sleep(50);
	SetCursorPos(120, 110);
	Sleep(50);
	GetCursorPos(&cur);
	for (k = 0 ; k < 2 ; k++)
	{
		P("%s %s", fn[k], f[k] ? "found" : "missing");
		if (!f[k])
			continue;
		memset(&in, 0, sizeof(in));
		in.x = cur.x;
		in.y = cur.y;
		in.time = GetTickCount();
		points(fn[k], f[k], sizeof(in), &in, 64, GMMP_USE_DISPLAY_POINTS, "cursor now, display");
		points(fn[k], f[k], sizeof(in), &in, 64, GMMP_USE_HIGH_RESOLUTION_POINTS, "cursor now, high resolution");
		in.time = 0;
		points(fn[k], f[k], sizeof(in), &in, 64, GMMP_USE_DISPLAY_POINTS, "cursor now, time 0");
		in.x = 7777;
		points(fn[k], f[k], sizeof(in), &in, 64, GMMP_USE_DISPLAY_POINTS, "a point never visited");
		in.x = cur.x;
		points(fn[k], f[k], sizeof(in) - 4, &in, 64, GMMP_USE_DISPLAY_POINTS, "cbSize 12");
		points(fn[k], f[k], sizeof(in) + 4, &in, 64, GMMP_USE_DISPLAY_POINTS, "cbSize 20");
		points(fn[k], f[k], 0, &in, 64, GMMP_USE_DISPLAY_POINTS, "cbSize 0");
		points(fn[k], f[k], sizeof(in), &in, 64, 0, "resolution 0");
		points(fn[k], f[k], sizeof(in), &in, 64, 3, "resolution 3");
		points(fn[k], f[k], sizeof(in), &in, 65, GMMP_USE_DISPLAY_POINTS, "65 points");
		points(fn[k], f[k], sizeof(in), &in, 0, GMMP_USE_DISPLAY_POINTS, "0 points");
		points(fn[k], f[k], sizeof(in), &in, -1, GMMP_USE_DISPLAY_POINTS, "-1 points");
	}
	{
		f0_t a = (f0_t) GetProcAddress(u, "HasSystemSleepStarted");
		f0_t b = (f0_t) GetProcAddress(u, "UserIsSystemResumeAutomatic");
		f2_t c = (f2_t) GetProcAddress(u, "UserSetDeviceHoldState");
		f1_t d = (f1_t) GetProcAddress(u, "UserTickleTimer");
		DWORD r;
		P("HasSystemSleepStarted %s", a ? "found" : "missing");
		if (a) { SetLastError(0xDEAD); r = a(); P("HasSystemSleepStarted() = %lu err %lu", r, GetLastError()); }
		P("UserIsSystemResumeAutomatic %s", b ? "found" : "missing");
		if (b) { SetLastError(0xDEAD); r = b(); P("UserIsSystemResumeAutomatic() = %lu err %lu", r, GetLastError()); }
		P("UserSetDeviceHoldState %s", c ? "found" : "missing");
		if (c)
		{
			SetLastError(0xDEAD); r = c(0, 0); P("UserSetDeviceHoldState(0, 0) = %lu err %lu", r, GetLastError());
			SetLastError(0xDEAD); r = c(0, 1); P("UserSetDeviceHoldState(0, 1) = %lu err %lu", r, GetLastError());
			SetLastError(0xDEAD); r = c(0, 0); P("UserSetDeviceHoldState(0, 0) = %lu err %lu", r, GetLastError());
		}
		P("UserTickleTimer %s", d ? "found" : "missing");
		if (d)
		{
			SetLastError(0xDEAD); r = d(0); P("UserTickleTimer(0) = %lu err %lu", r, GetLastError());
			SetLastError(0xDEAD); r = d(1); P("UserTickleTimer(1) = %lu err %lu", r, GetLastError());
			SetLastError(0xDEAD); r = d(2); P("UserTickleTimer(2) = %lu err %lu", r, GetLastError());
			SetLastError(0xDEAD); r = d(3); P("UserTickleTimer(3) = %lu err %lu", r, GetLastError());
		}
	}
	fclose(g);
	return 0;
}
