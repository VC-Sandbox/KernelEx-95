/*
 *  k98wev - WinEvents (GPL v2): SetWinEventHook in and out of context, UnhookWinEvent, NotifyWinEvent. Hooks its own
 *  process, does ordinary window work (create, show, text, focus, state, menu, list, destroy) and logs every event; then
 *  hooks a second process of its own ("k98wev child"), the flags, ranges and the error cases. Log C:\K98WEV.LOG, for a diff
 *  of a 98 and a 95 log. Do not touch mouse and keyboard while it runs.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,windows:4.0 -o k98wev.exe k98wev.c
 */
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <stdio.h>
#include <string.h>
typedef HANDLE (WINAPI* SWEH)(DWORD, DWORD, HMODULE, FARPROC, DWORD, DWORD, UINT);
typedef BOOL (WINAPI* UWE)(HANDLE);
typedef void (WINAPI* NWE)(DWORD, HWND, LONG, LONG);
static SWEH hook; static UWE unhook; static NWE notify;
static FILE* f; static HINSTANCE inst; static HWND w[8]; static const char* wn[8] = {"top","button","check","edit","list","second","child-top","child-edit"};
static DWORD me, tid; static int quiet, count; static char buf[60000]; static int bn;

static const char* name(HWND h)
{
	static char b[80]; int i; char c[40] = "";
	if (!h) return "0";
	for (i = 0 ; i < 8 ; i++) if (w[i] == h) return wn[i];
	if (!GetClassNameA(h, c, 40)) return "gone";
	wsprintfA(b, "<%s>", c); return b;
}
/* the text is kept in memory: a hook procedure in context must not cause events or messages itself */
static void add(const char* tag, HANDLE hk, DWORD ev, HWND h, LONG o, LONG c, DWORD t, DWORD ms)
{
	count++;
	if (quiet || bn > (int) sizeof(buf) - 200) return;
	/* USER's own helper windows and the pointer depend on the desktop, not on the function */
	if (o == -9) return;
	bn += wsprintfA(buf + bn, "  %s %04lx %s obj %ld child %ld%s%s\n", tag, ev, name(h), o, c, t == tid ? "" : " other thread", ms ? "" : " no time");
}
static void CALLBACK out(HANDLE k, DWORD e, HWND h, LONG o, LONG c, DWORD t, DWORD ms) { add("out", k, e, h, o, c, t, ms); }
static void CALLBACK in(HANDLE k, DWORD e, HWND h, LONG o, LONG c, DWORD t, DWORD ms) { add("in ", k, e, h, o, c, t, ms); }
static void flush(void) { fwrite(buf, 1, bn, f); bn = 0; }
static void pump(int ms) { MSG m; DWORD t = GetTickCount(); do { while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } Sleep(5); } while (GetTickCount() - t < (DWORD) ms); }
static void step(const char* s) { pump(120); flush(); fprintf(f, "%s\n", s); }
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM a, LPARAM l)
{
	if (m == WM_TIMER) { KillTimer(h, a); if (a == 1) { keybd_event(VK_DOWN, 0, 0, 0); keybd_event(VK_DOWN, 0, KEYEVENTF_KEYUP, 0); SetTimer(h, 2, 250, 0); } else { keybd_event(VK_ESCAPE, 0, 0, 0); keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0); } return 0; }
	return DefWindowProcA(h, m, a, l);
}
static void windows(int first)
{
	WNDCLASSA c; memset(&c, 0, sizeof c); c.lpfnWndProc = wp; c.hInstance = inst; c.lpszClassName = "K98WEV"; c.hbrBackground = (HBRUSH) (COLOR_WINDOW + 1); RegisterClassA(&c);
	w[first] = CreateWindowExA(0, "K98WEV", first ? "child process" : "k98wev", WS_OVERLAPPEDWINDOW, 40, 40, 400, 260, 0, 0, inst, 0);
}
static void work(void)
{
	HMENU m;
	step("create"); windows(0);
	step("create children");
	w[1] = CreateWindowExA(0, "BUTTON", "push", WS_CHILD | WS_VISIBLE, 5, 5, 80, 22, w[0], (HMENU) 1, inst, 0);
	w[2] = CreateWindowExA(0, "BUTTON", "check", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 5, 35, 80, 22, w[0], (HMENU) 2, inst, 0);
	w[3] = CreateWindowExA(0, "EDIT", "text", WS_CHILD | WS_VISIBLE | WS_BORDER, 5, 65, 80, 22, w[0], (HMENU) 3, inst, 0);
	w[4] = CreateWindowExA(0, "LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 100, 5, 100, 60, w[0], (HMENU) 4, inst, 0);
	step("show"); ShowWindow(w[0], SW_SHOW); UpdateWindow(w[0]); SetForegroundWindow(w[0]);
	step("text"); SetWindowTextA(w[0], "new title"); SetWindowTextA(w[1], "new button"); SetWindowTextA(w[3], "new text");
	step("focus"); SetFocus(w[1]); SetFocus(w[3]);
	step("check"); SendMessageA(w[2], BM_SETCHECK, 1, 0);
	step("disable, enable"); EnableWindow(w[1], FALSE); EnableWindow(w[1], TRUE);
	step("move"); SetWindowPos(w[0], 0, 60, 60, 420, 280, SWP_NOZORDER);
	step("list"); { int i; for (i = 0 ; i < 9 ; i++) SendMessageA(w[4], LB_ADDSTRING, 0, (LPARAM) "item"); } SetFocus(w[4]); SendMessageA(w[4], LB_SETCURSEL, 7, 0);
	step("second window"); w[5] = CreateWindowExA(0, "K98WEV", "second", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 200, 100, 0, 0, inst, 0);
	step("minimize, restore"); ShowWindow(w[5], SW_MINIMIZE); ShowWindow(w[5], SW_RESTORE);
	step("destroy second"); DestroyWindow(w[5]); w[5] = 0;
	step("popup menu"); m = CreatePopupMenu(); AppendMenuA(m, 0, 10, "one"); AppendMenuA(m, 0, 11, "two"); SetForegroundWindow(w[0]); SetTimer(w[0], 1, 250, 0); TrackPopupMenu(m, 0, 150, 150, 0, w[0], 0); DestroyMenu(m);
	step("hide"); ShowWindow(w[0], SW_HIDE);
	step("destroy"); DestroyWindow(w[0]); memset(w, 0, sizeof w);
	step("end");
}
static void err(const char* n, HANDLE h, DWORD e) { fprintf(f, "%s: %s error %ld\n", n, h ? "hook" : "0", h ? 0 : e); if (h) unhook(h); }
#define TRY(n, x) { HANDLE h; SetLastError(0); h = x; err(n, h, GetLastError()); }
int WINAPI WinMain(HINSTANCE i, HINSTANCE p, LPSTR cl, int s)
{
	HMODULE u = GetModuleHandleA("USER32.DLL"); HANDLE h, h2; BOOL r; int k;
	inst = i; me = GetCurrentProcessId(); tid = GetCurrentThreadId();
	if (strstr(cl, "child"))
	{
		Sleep(300); windows(6); ShowWindow(w[6], SW_SHOW); w[7] = CreateWindowExA(0, "EDIT", "x", WS_CHILD | WS_VISIBLE, 5, 5, 80, 22, w[6], 0, i, 0); SetWindowTextA(w[6], "child renamed"); pump(300); DestroyWindow(w[6]); pump(100); return 0;
	}
	f = fopen("C:\\K98WEV.LOG", "w"); setvbuf(f, 0, _IONBF, 0);
	hook = (SWEH) GetProcAddress(u, "SetWinEventHook"); unhook = (UWE) GetProcAddress(u, "UnhookWinEvent"); notify = (NWE) GetProcAddress(u, "NotifyWinEvent");
	fprintf(f, "exports %d %d %d\n", hook != 0, unhook != 0, notify != 0); if (!hook || !unhook || !notify) return 1;

	SetLastError(0); h = hook(1, 0x7fffffff, 0, (FARPROC) out, me, 0, 0); fprintf(f, "out of context: %d error %ld\n", h != 0, h ? 0 : GetLastError());
	if (h) { work(); fprintf(f, "unhook %d\n", unhook(h)); SetLastError(0); r = unhook(h); fprintf(f, "unhook again %d error %ld\n", r, GetLastError()); }
	SetLastError(0); h = hook(1, 0x7fffffff, inst, (FARPROC) in, me, tid, 4 /* WINEVENT_INCONTEXT */); fprintf(f, "in context: %d error %ld\n", h != 0, h ? 0 : GetLastError());
	if (h) { work(); fprintf(f, "unhook %d\n", unhook(h)); }

	h = hook(0x8000, 0x8001, inst, (FARPROC) in, me, tid, 4); h2 = hook(0x800c, 0x800c, 0, (FARPROC) out, 0, tid, 0); fprintf(f, "ranges: %d %d\n", h != 0, h2 != 0); windows(0); SetWindowTextA(w[0], "t"); pump(100);
	fprintf(f, "NotifyWinEvent\n"); flush();
	SetLastError(0); notify(0x800c, w[0], 5, 6); fprintf(f, " error %ld\n", GetLastError()); SetLastError(0); notify(0x800c, 0, 5, 6); fprintf(f, " no window: error %ld\n", GetLastError()); SetLastError(0); notify(0x800c, (HWND) 0x7654, 5, 6); fprintf(f, " bad window: error %ld\n", GetLastError()); notify(0x9000, w[0], 5, 6); notify(0x8001, w[0], 7, 8);
	pump(100); flush(); DestroyWindow(w[0]); pump(100); flush(); unhook(h); unhook(h2); w[0] = 0;

	h = hook(1, 0x7fffffff, 0, (FARPROC) out, 0, 0, 2 /* SKIPOWNPROCESS */); h2 = hook(1, 0x7fffffff, 0, (FARPROC) in, me, 0, 1 /* SKIPOWNTHREAD */); quiet = 1; count = 0; windows(0); DestroyWindow(w[0]); w[0] = 0; pump(150); fprintf(f, "skip own: %d %d, own events seen %d\n", h != 0, h2 != 0, count != 0); unhook(h); unhook(h2); quiet = 0; pump(50); flush();

	fprintf(f, "second process\n");
	{
		PROCESS_INFORMATION pi; STARTUPINFOA si; char m[MAX_PATH + 10]; memset(&si, 0, sizeof si); si.cb = sizeof si; GetModuleFileNameA(0, m, MAX_PATH); lstrcatA(m, " child");
		if (CreateProcessA(0, m, 0, 0, FALSE, CREATE_SUSPENDED, 0, 0, &si, &pi))
		{
			SetLastError(0); h = hook(0x8000, 0x800c, 0, (FARPROC) out, pi.dwProcessId, 0, 0); fprintf(f, " hook its process: %d error %ld\n", h != 0, h ? 0 : GetLastError()); if (h) unhook(h);
			h = hook(0x8000, 0x800c, 0, (FARPROC) out, 0, 0, 2); fprintf(f, " hook all others: %d\n", h != 0); ResumeThread(pi.hThread);
			for (k = 0 ; k < 40 && WaitForSingleObject(pi.hProcess, 0) ; k++) pump(50); pump(100); flush(); if (h) unhook(h); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
		}
	}
	fprintf(f, "errors\n");
	TRY("no procedure", hook(1, 10, 0, 0, 0, 0, 0)); TRY("min above max", hook(10, 1, 0, (FARPROC) out, 0, 0, 0)); TRY("in context, no module", hook(1, 10, 0, (FARPROC) in, 0, 0, 4)); TRY("in context, bad module", hook(1, 10, (HMODULE) 0x12340000, (FARPROC) in, 0, 0, 4));
	TRY("out of context with module", hook(1, 10, inst, (FARPROC) out, 0, 0, 0)); TRY("bad process", hook(1, 10, 0, (FARPROC) out, 0x1234567, 0, 0)); TRY("bad thread", hook(1, 10, 0, (FARPROC) out, 0, 0x1234567, 0)); TRY("range 0", hook(0, 0, 0, (FARPROC) out, 0, 0, 0)); TRY("bad flags", hook(1, 10, 0, (FARPROC) out, 0, 0, 0x100)); TRY("both skips", hook(1, 10, 0, (FARPROC) out, 0, 0, 3));
	SetLastError(0); r = unhook(0); fprintf(f, "unhook 0: %d error %ld\n", r, GetLastError()); SetLastError(0); r = unhook((HANDLE) 0x4321); fprintf(f, "unhook bad: %d error %ld\n", r, GetLastError());
	fprintf(f, "END\n"); fclose(f); return 0;
}
