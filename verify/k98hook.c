/*
 *  k98hook - hooks that pass a wrong handle to CallNextHookEx (GPL v2). The same procedure is installed twice and always
 *  passes the newest handle, below them is a hook of its own. NT ignores the handle: every hook gets each event once.
 *  Windows 95 and 98 call the older one again and again (CallNextHookEx_fix.c); here a counter stops that at 40.
 *
 *    k98hook            (log k98hook.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98hook.exe k98hook.c -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* f;
static HHOOK newest, bottom;
static int twice, below, depth, looped, nest;
static HWND main_wnd;

static LRESULT CALLBACK same_proc(int code, WPARAM wp, LPARAM lp)
{
	LRESULT r;
	if (code < 0) return CallNextHookEx(newest, code, wp, lp);
	twice++;
	if (depth > 40) { looped = 1; return 0; }
	depth++;
	r = CallNextHookEx(newest, code, wp, lp);
	depth--;
	return r;
}

static LRESULT CALLBACK bottom_proc(int code, WPARAM wp, LPARAM lp)
{
	if (code >= 0) below++;
	/* a message sent from inside a hook is an event of its own and must reach all hooks */
	if (nest && code >= 0) { nest = 0; SendMessageA(main_wnd, WM_USER + 7, 1, 2); }
	return CallNextHookEx(bottom, code, wp, lp);
}

/* two procedures that each pass their own handle, and the same message sent again from inside the lower one: right as
 * they are, every hook must get both */
static HHOOK upper, lower;
static int n_upper, n_lower;
static LRESULT CALLBACK upper_proc(int code, WPARAM wp, LPARAM lp) { if (code >= 0) n_upper++; return CallNextHookEx(upper, code, wp, lp); }
static LRESULT CALLBACK lower_proc(int code, WPARAM wp, LPARAM lp)
{
	if (code >= 0 && ++n_lower == 1) SendMessageA(main_wnd, WM_USER + 7, 3, 4);
	return CallNextHookEx(lower, code, wp, lp);
}

static LRESULT CALLBACK wnd(HWND h, UINT m, WPARAM w, LPARAM l) { return m == WM_USER + 7 ? 77 : DefWindowProcA(h, m, w, l); }

static void run(const char* what, int type)
{
	HHOOK a, b;
	DWORD tid = GetCurrentThreadId();
	LRESULT r = 0;
	MSG m;
	HWND w;
	bottom = SetWindowsHookExA(type, bottom_proc, NULL, tid);
	a = SetWindowsHookExA(type, same_proc, NULL, tid);
	b = newest = SetWindowsHookExA(type, same_proc, NULL, tid);
	twice = below = depth = looped = 0;
	switch (type)
	{
	case WH_CBT:
		w = CreateWindowExA(0, "k98hook", "x", 0, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
		fprintf(f, "%s: window %d", what, w != NULL);
		break;
	case WH_CALLWNDPROC:
		r = SendMessageA(main_wnd, WM_USER + 7, 3, 4);
		fprintf(f, "%s: answer %ld", what, (long) r);
		break;
	case WH_GETMESSAGE:
		PostMessageA(main_wnd, WM_USER + 7, 5, 6);
		r = GetMessageA(&m, main_wnd, WM_USER + 7, WM_USER + 7);
		fprintf(f, "%s: message %x %u", what, m.message, m.wParam);
		break;
	}
	fprintf(f, ", twice installed %s, below %d, loop %d\n", looped ? "(loop)" : twice == 2 * below ? "2 per event" : "?", below, looped);
	UnhookWindowsHookEx(b); UnhookWindowsHookEx(a); UnhookWindowsHookEx(bottom);
}

int main(void)
{
	char path[MAX_PATH], *p;
	WNDCLASSA c;
	GetModuleFileNameA(NULL, path, sizeof(path));
	p = strrchr(path, '\\'); strcpy(p ? p + 1 : path, "k98hook.log");
	if (!(f = fopen(path, "w"))) return 1;
	memset(&c, 0, sizeof(c)); c.lpfnWndProc = wnd; c.lpszClassName = "k98hook"; RegisterClassA(&c);
	main_wnd = CreateWindowExA(0, "k98hook", "main", 0, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
	run("CBT", WH_CBT);
	run("CALLWNDPROC", WH_CALLWNDPROC);
	nest = 1; run("CALLWNDPROC with a message sent inside", WH_CALLWNDPROC);
	run("GETMESSAGE", WH_GETMESSAGE);
	lower = SetWindowsHookExA(WH_CALLWNDPROC, lower_proc, NULL, GetCurrentThreadId());
	upper = SetWindowsHookExA(WH_CALLWNDPROC, upper_proc, NULL, GetCurrentThreadId());
	SendMessageA(main_wnd, WM_USER + 7, 3, 4);
	fprintf(f, "same message inside itself: upper hook %d, lower hook %d\n", n_upper, n_lower);
	UnhookWindowsHookEx(upper); UnhookWindowsHookEx(lower);
	fclose(f);
	return 0;
}
