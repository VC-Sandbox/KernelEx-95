/*
 *  k98stes - SetThreadExecutionState as Windows 98 SE answers it (GPL v2). Windows 95 has none; KernelEx 95 keeps a
 *  state per thread and restarts the screen-saver countdown while a thread holds ES_DISPLAY_REQUIRED (98 SE starts
 *  the saver under ES_SYSTEM_REQUIRED, measured with sys/none) (apilibs/kexbases/k95/k95_kernel32.c). Run on 98 SE
 *  and on 95 + KernelEx and diff.
 *    k98stes seq            the return sequence: first call of a thread, each flag combination, invalid flags,
 *                           one-shot calls (no ES_CONTINUOUS), a second thread's own state, IsSystemResumeAutomatic
 *    k98stes hold SECONDS   holds ES_CONTINUOUS|ES_DISPLAY_REQUIRED, then logs every 5 s whether a screen saver runs
 *    k98stes sys SECONDS    the same with ES_CONTINUOUS|ES_SYSTEM_REQUIRED
 *    k98stes none SECONDS   the same without any call (the reference: the screen saver should start)
 *  For hold/sys/none: select a screen saver first (Display properties, so SYSTEM.INI [boot] SCRNSAVE.EXE is set);
 *  the probe sets the timeout to 60 s and makes the saver active for this session only (no ini write), and puts it
 *  back at the end. "Saver running" = the foreground window belongs to another process and is a full-screen
 *  topmost window (95 has no SPI_GETSCREENSAVERRUNNING; on 98 that value is logged too). Do not touch the mouse or
 *  the keyboard during the run. Log k98stes.log in the current directory.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98stes.exe k98stes.c -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef ES_USER_PRESENT
#define ES_USER_PRESENT 0x00000004
#endif
#ifndef SPI_GETSCREENSAVERRUNNING
#define SPI_GETSCREENSAVERRUNNING 0x0072
#endif

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)

typedef DWORD (WINAPI* stes_t)(DWORD);
typedef BOOL (WINAPI* isra_t)(void);
static stes_t stes;

static void call(const char* who, DWORD f)
{
	DWORD r;
	SetLastError(0xDEAD);
	r = stes(f);
	P("%s SetThreadExecutionState(%08lx) = %08lx err %lu", who, f, r, GetLastError());
}

static DWORD WINAPI second(LPVOID p)
{
	call("thread 2", ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
	call("thread 2", ES_CONTINUOUS);
	call("thread 2", ES_CONTINUOUS);
	return 0;
}

static void seq(void)
{
	static const DWORD flags[] = { ES_CONTINUOUS, ES_CONTINUOUS | ES_SYSTEM_REQUIRED, ES_CONTINUOUS | ES_DISPLAY_REQUIRED,
		ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED, ES_CONTINUOUS | ES_USER_PRESENT, ES_SYSTEM_REQUIRED,
		ES_DISPLAY_REQUIRED, ES_USER_PRESENT, 0, 8, 0x10, 0x40000000, ES_CONTINUOUS | 8, 0xffffffff, ES_CONTINUOUS };
	HANDLE t;
	DWORD id;
	int i;
	isra_t isra = (isra_t) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "IsSystemResumeAutomatic");
	for (i = 0 ; i < (int) (sizeof(flags) / sizeof(flags[0])) ; i++)
		call("thread 1", flags[i]);
	call("thread 1", ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
	t = CreateThread(NULL, 0, second, NULL, 0, &id);
	WaitForSingleObject(t, INFINITE);
	CloseHandle(t);
	call("thread 1", ES_CONTINUOUS);
	call("thread 1", ES_CONTINUOUS);
	if (isra)
	{
		SetLastError(0xDEAD);
		P("IsSystemResumeAutomatic() = %d err %lu", isra(), GetLastError());
	}
	/* added later: SPI_GETSCREENSAVERRUNNING with a NULL pvParam and with a buffer (no saver running) */
	{
		BOOL r, v = 0x55;
		SetLastError(0xDEAD);
		r = SystemParametersInfoA(SPI_GETSCREENSAVERRUNNING, 0, NULL, 0);
		P("SPI_GETSCREENSAVERRUNNING(NULL) = %d err %lu", r, GetLastError());
		SetLastError(0xDEAD);
		r = SystemParametersInfoA(SPI_GETSCREENSAVERRUNNING, 0, &v, 0);
		P("SPI_GETSCREENSAVERRUNNING(&v) = %d v %d err %lu", r, v, GetLastError());
	}
}

static BOOL CALLBACK find_saver(HWND w, LPARAM lp)
{
	DWORD pid = 0;
	RECT rc;
	GetWindowThreadProcessId(w, &pid);
	if (pid != GetCurrentProcessId() && IsWindowVisible(w) && (GetWindowLongA(w, GWL_EXSTYLE) & WS_EX_TOPMOST) &&
			GetWindowRect(w, &rc) && rc.left <= 0 && rc.top <= 0 && rc.right >= GetSystemMetrics(SM_CXSCREEN) &&
			rc.bottom >= GetSystemMetrics(SM_CYSCREEN))
	{
		*(HWND*) lp = w;
		return FALSE;
	}
	return TRUE;
}

static void watch(const char* mode, int seconds)
{
	UINT old_to = 0;
	BOOL old_act = FALSE, running;
	int t;
	char cls[64];
	SystemParametersInfoA(SPI_GETSCREENSAVETIMEOUT, 0, &old_to, 0);
	SystemParametersInfoA(SPI_GETSCREENSAVEACTIVE, 0, &old_act, 0);
	SystemParametersInfoA(SPI_SETSCREENSAVETIMEOUT, 60, NULL, 0);
	SystemParametersInfoA(SPI_SETSCREENSAVEACTIVE, TRUE, NULL, 0);
	P("mode %s, %d s; saver timeout was %u, active %d", mode, seconds, old_to, old_act);
	if (!strcmp(mode, "hold"))
		call("thread 1", ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
	else if (!strcmp(mode, "sys"))
		call("thread 1", ES_CONTINUOUS | ES_SYSTEM_REQUIRED);
	for (t = 0 ; t <= seconds ; t += 5)
	{
		HWND s = NULL;
		BOOL spi = FALSE, spir;
		EnumWindows(find_saver, (LPARAM) &s);
		spir = SystemParametersInfoA(SPI_GETSCREENSAVERRUNNING, 0, &spi, 0);
		cls[0] = 0;
		if (s)
			GetClassNameA(s, cls, sizeof(cls));
		running = s != NULL;
		P("t=%3d s: saver %s%s%s%s SPI_GETSCREENSAVERRUNNING %s %d", t, running ? "running" : "not running",
				running ? " (class " : "", cls, running ? ")" : "", spir ? "ok" : "fails", spi);
		if (t < seconds)
			Sleep(5000);
	}
	if (strcmp(mode, "none"))
		call("thread 1", ES_CONTINUOUS);
	SystemParametersInfoA(SPI_SETSCREENSAVETIMEOUT, old_to, NULL, 0);
	SystemParametersInfoA(SPI_SETSCREENSAVEACTIVE, old_act, NULL, 0);
}

int main(int argc, char** argv)
{
	g = fopen("k98stes.log", "a");
	if (!g)
		return 1;
	stes = (stes_t) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "SetThreadExecutionState");
	P("version %08lx, SetThreadExecutionState %s", GetVersion(), stes ? "found" : "missing");
	if (!stes)
		return 1;
	if (argc > 1 && !strcmp(argv[1], "seq"))
		seq();
	else if (argc > 2)
		watch(argv[1], atoi(argv[2]));
	else
		P("usage: k98stes seq | hold SECONDS | sys SECONDS | none SECONDS");
	fclose(g);
	return 0;
}
