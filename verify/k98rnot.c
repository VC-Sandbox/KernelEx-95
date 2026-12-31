/*
 *  k98rnot - RegNotifyChangeKeyValue as Windows 98 SE answers it (GPL v2).
 *  Windows 95's ADVAPI32 exports it as a stub (ERROR_CALL_NOT_IMPLEMENTED); KernelEx 95 adds a watcher
 *  (apilibs/kexbases/k95/k95_regnotify.c). Logs the answer to bad parameters, then for each filter
 *  (NAME, LAST_SET, both) with and without bWatchSubtree and each kind of change (subkey added/deleted, value
 *  added/changed/rewritten with the same data/deleted, a change one and two levels down, no change, the watched key
 *  closed) whether the event was set within 2 seconds; whether a second change sets it again without a new call
 *  (one notification per call); and the synchronous form. Test key HKCU\Software\K98RNot, removed at the end.
 *    k98rnot                    (log k98rnot.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98rnot.exe k98rnot.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef LONG (WINAPI* RNCKV)(HKEY, BOOL, DWORD, HANDLE, BOOL);
static RNCKV rnckv;
static FILE* g;

#define BASE "Software\\K98RNot"

static void wipe(void)
{
	RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\w\\sub\\deep");
	RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\w\\sub\\new");
	RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\w\\sub");
	RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\w\\newkey");
	RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\w\\gone");
	RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\w");
	RegDeleteKeyA(HKEY_CURRENT_USER, BASE);
}

/* the watched key HKCU\Software\K98RNot\w with a value "v" = "one", a subkey "gone", a subkey "sub" with value "s"
 * and a subkey "sub\deep" with value "d" */
static HKEY setup(void)
{
	HKEY k, s;
	DWORD disp;
	wipe();
	RegCreateKeyExA(HKEY_CURRENT_USER, BASE "\\w", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &disp);
	RegSetValueExA(k, "v", 0, REG_SZ, (const BYTE*) "one", 4);
	RegCreateKeyExA(k, "gone", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &s, &disp); RegCloseKey(s);
	RegCreateKeyExA(k, "sub", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &s, &disp);
	RegSetValueExA(s, "s", 0, REG_SZ, (const BYTE*) "x", 2); RegCloseKey(s);
	RegCreateKeyExA(k, "sub\\deep", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &s, &disp);
	RegSetValueExA(s, "d", 0, REG_DWORD, (const BYTE*) &disp, 4); RegCloseKey(s);
	return k;
}

static void change(HKEY k, int what)
{
	HKEY s;
	DWORD disp, v = 12345;
	switch (what)
	{
	case 0: break;                                                                      /* nothing */
	case 1: RegCreateKeyExA(k, "newkey", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &s, &disp); RegCloseKey(s); break;
	case 2: RegDeleteKeyA(k, "gone"); break;
	case 3: RegSetValueExA(k, "added", 0, REG_SZ, (const BYTE*) "a", 2); break;
	case 4: RegSetValueExA(k, "v", 0, REG_SZ, (const BYTE*) "two", 4); break;
	case 5: RegSetValueExA(k, "v", 0, REG_SZ, (const BYTE*) "one", 4); break;            /* same data again */
	case 6: RegDeleteValueA(k, "v"); break;
	case 7: if (!RegOpenKeyExA(k, "sub", 0, KEY_ALL_ACCESS, &s)) { RegSetValueExA(s, "s", 0, REG_SZ, (const BYTE*) "y", 2); RegCloseKey(s); } break;
	case 8: RegCreateKeyExA(k, "sub\\new", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &s, &disp); RegCloseKey(s); break;
	case 9: if (!RegOpenKeyExA(k, "sub\\deep", 0, KEY_ALL_ACCESS, &s)) { RegSetValueExA(s, "d", 0, REG_DWORD, (const BYTE*) &v, 4); RegCloseKey(s); } break;
	case 10: RegSetValueExA(k, "", 0, REG_SZ, (const BYTE*) "def", 4); break;           /* the default value */
	}
}

static const char* what_name[] = { "no change", "add subkey", "delete subkey", "add value", "change value",
		"same value again", "delete value", "value in subkey", "subkey in subkey", "value two levels down",
		"default value" };

static void wait_log(HANDLE ev)
{
	DWORD t = GetTickCount(), r = WaitForSingleObject(ev, 2000);
	fprintf(g, " -> %s", r == WAIT_OBJECT_0 ? "signalled" : r == WAIT_TIMEOUT ? "not signalled" : "wait failed");
	(void) t;
}

static DWORD WINAPI later(LPVOID p)
{
	Sleep(800);
	change((HKEY) p, 4);
	return 0;
}

static void cases(void)
{
	static const DWORD filters[] = { REG_NOTIFY_CHANGE_NAME, REG_NOTIFY_CHANGE_LAST_SET,
			REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, REG_NOTIFY_CHANGE_ATTRIBUTES | REG_NOTIFY_CHANGE_SECURITY };
	int f, sub, w;
	for (f = 0 ; f < 4 ; f++)
		for (sub = 0 ; sub < 2 ; sub++)
			for (w = 0 ; w <= 10 ; w++)
			{
				HKEY k = setup();
				HANDLE ev = CreateEventA(NULL, TRUE, FALSE, NULL);
				LONG r = rnckv(k, sub, filters[f], ev, TRUE);
				fprintf(g, "filter %lx subtree %d %-22s: call %ld", filters[f], sub, what_name[w], r);
				change(k, w);
				wait_log(ev);
				fprintf(g, "\n");
				CloseHandle(ev);
				RegCloseKey(k);
			}
}

int main(void)
{
	char log[MAX_PATH], *s;
	HKEY k;
	HANDLE ev;
	LONG r;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98rnot.log");
	g = fopen(log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98rnot version %08lx\n", GetVersion());
#ifdef K98RNOT_IMPL       /* tools/k95rntest.c: KernelEx 95's code on the build machine (wine) */
	rnckv = K98RNOT_IMPL;
#else
	rnckv = (RNCKV) GetProcAddress(GetModuleHandleA("ADVAPI32.DLL"), "RegNotifyChangeKeyValue");
#endif
	if (!rnckv)
	{
		fprintf(g, "RegNotifyChangeKeyValue missing\n");
		return 0;
	}
	/* parameters */
	ev = CreateEventA(NULL, TRUE, FALSE, NULL);
	k = setup();
#define P(label, call) do { SetLastError(0xdead); r = call; fprintf(g, "%-40s -> %ld (lasterr %lu)\n", label, r, GetLastError()); } while (0)
	P("bad key 0x12345678", rnckv((HKEY) 0x12345678, FALSE, REG_NOTIFY_CHANGE_NAME, ev, TRUE));
	P("NULL key", rnckv(NULL, FALSE, REG_NOTIFY_CHANGE_NAME, ev, TRUE));
	P("async, NULL event", rnckv(k, FALSE, REG_NOTIFY_CHANGE_NAME, NULL, TRUE));
	P("async, bad event 0x1234", rnckv(k, FALSE, REG_NOTIFY_CHANGE_NAME, (HANDLE) 0x1234, TRUE));
	P("filter 0", rnckv(k, FALSE, 0, ev, TRUE));
	P("filter 0x10", rnckv(k, FALSE, 0x10, ev, TRUE));
	P("filter 0x80000004", rnckv(k, FALSE, 0x80000004, ev, TRUE));
	P("HKEY_CURRENT_USER, NAME", rnckv(HKEY_CURRENT_USER, FALSE, REG_NOTIFY_CHANGE_NAME, ev, TRUE));
	P("HKEY_LOCAL_MACHINE, LAST_SET", rnckv(HKEY_LOCAL_MACHINE, FALSE, REG_NOTIFY_CHANGE_LAST_SET, ev, TRUE));
	RegCloseKey(k);
	CloseHandle(ev);
	/* the event before any change (settle: a watch from above may still fire) */
	Sleep(500);
	cases();
	/* one notification per call */
	k = setup();
	ev = CreateEventA(NULL, TRUE, FALSE, NULL);
	r = rnckv(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, ev, TRUE);
	fprintf(g, "once: call %ld", r);
	change(k, 4);
	wait_log(ev);
	ResetEvent(ev);
	change(k, 3);
	fprintf(g, ", second change without a new call");
	wait_log(ev);
	fprintf(g, "\n");
	/* the key closed while watched */
	ResetEvent(ev);
	r = rnckv(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, ev, TRUE);
	fprintf(g, "close: call %ld", r);
	RegCloseKey(k);
	wait_log(ev);
	fprintf(g, "\n");
	/* the event handle closed by the caller, then a change: must not crash */
	k = setup();
	r = rnckv(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, ev, TRUE);
	CloseHandle(ev);
	change(k, 4);
	Sleep(1500);
	fprintf(g, "event closed: call %ld, survived\n", r);
	RegCloseKey(k);
	/* synchronous: a thread changes the key after 800 ms; the call returns after it */
	{
		DWORD t0, tid, dt;
		HANDLE th;
		k = setup();
		th = CreateThread(NULL, 0, later, k, 0, &tid);
		t0 = GetTickCount();
		r = rnckv(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, NULL, FALSE);
		dt = GetTickCount() - t0;
		fprintf(g, "synchronous: %ld after %s\n", r, dt >= 500 ? "the change (>= 500 ms)" : "less than 500 ms");
		if (th)
		{
			WaitForSingleObject(th, 5000);
			CloseHandle(th);
		}
		RegCloseKey(k);
	}
	wipe();
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
