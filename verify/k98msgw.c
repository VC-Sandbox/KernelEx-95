/*
 *  k98msgw - message-only windows (parent HWND_MESSAGE) as Windows 98 SE answers (GPL v2).
 *  Windows 98's USER accepts HWND_MESSAGE as a parent and puts the window under its own message-window root;
 *  Windows 95's USER rejects it, so programs that create one (Opera 12, Pixelformer in Windows XP mode) fail there.
 *  Prints, for windows created with HWND_MESSAGE (several styles) and moved there with SetParent: the handle, last
 *  error, parent/ancestor/owner, visibility, styles, rectangle, what FindWindow/FindWindowEx/EnumWindows/
 *  EnumChildWindows see, whether sent, posted and broadcast messages arrive, ShowWindow, child windows,
 *  SetParent back to the desktop, and DestroyWindow.
 *    k98msgw                    (log k98msgw.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -mwindows -Wl,--subsystem,windows:4.0 -o k98msgw.exe k98msgw.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifndef HWND_MESSAGE
#define HWND_MESSAGE ((HWND) -3)
#endif
#define GA_PARENT 1
#define GA_ROOT 2
#define GA_ROOTOWNER 3

typedef HWND (WINAPI* GETANCESTOR)(HWND, UINT);

static FILE* g;
static UINT bmsg;
static int got_user, got_bcast_sent, got_bcast_posted, got_post, got_setting;
static HWND look_for;
static int found;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_USER + 1) {
		got_user++;
		return 0x1234;
	}
	if (m == WM_USER + 2) {
		got_post++;
		return 0;
	}
	if (m == bmsg) {
		if (w == 1) got_bcast_sent++; else got_bcast_posted++;
		return 0;
	}
	if (m == WM_SETTINGCHANGE)
		got_setting++;
	return DefWindowProcA(h, m, w, l);
}

static BOOL CALLBACK enumf(HWND h, LPARAM l)
{
	if (h == look_for)
		found++;
	return TRUE;
}

static void pump(void)
{
	MSG msg;
	int i;
	for (i = 0; i < 20; i++) {
		while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE))
			DispatchMessageA(&msg);
		Sleep(10);
	}
}

static void describe(const char* what, HWND h, GETANCESTOR ga)
{
	RECT r;
	DWORD res = 0;
	LRESULT lr;
	HWND f;
	fprintf(g, "%s: hwnd %s\n", what, h ? "ok" : "NULL");
	if (!h)
		return;
	fprintf(g, "  GetParent %08lx  GetWindow(OWNER) %08lx  IsChild(desktop) %d\n", (DWORD) GetParent(h),
		(DWORD) GetWindow(h, GW_OWNER), IsChild(GetDesktopWindow(), h));
	if (ga)
		fprintf(g, "  GetAncestor PARENT %s ROOT %s ROOTOWNER %s\n",
			ga(h, GA_PARENT) == GetDesktopWindow() ? "desktop" : ga(h, GA_PARENT) ? "other" : "NULL",
			ga(h, GA_ROOT) == h ? "self" : ga(h, GA_ROOT) ? "other" : "NULL",
			ga(h, GA_ROOTOWNER) == h ? "self" : ga(h, GA_ROOTOWNER) ? "other" : "NULL");
	fprintf(g, "  IsWindowVisible %d  style %08lx  exstyle %08lx\n", IsWindowVisible(h),
		(DWORD) GetWindowLongA(h, GWL_STYLE), (DWORD) GetWindowLongA(h, GWL_EXSTYLE));
	GetWindowRect(h, &r);
	fprintf(g, "  rect %ld,%ld %ldx%ld\n", r.left, r.top, r.right - r.left, r.bottom - r.top);
	f = FindWindowA("K98MW", NULL);
	fprintf(g, "  FindWindow(class) %s\n", f == h ? "this" : f ? "other" : "NULL");
	f = FindWindowExA(HWND_MESSAGE, NULL, "K98MW", NULL);
	fprintf(g, "  FindWindowEx(HWND_MESSAGE) %s  err %lu\n", f == h ? "this" : f ? "other" : "NULL", GetLastError());
	f = FindWindowExA(NULL, NULL, "K98MW", NULL);
	fprintf(g, "  FindWindowEx(NULL) %s\n", f == h ? "this" : f ? "other" : "NULL");
	look_for = h; found = 0;
	EnumWindows(enumf, 0);
	fprintf(g, "  EnumWindows sees it %d", found);
	found = 0;
	EnumChildWindows(GetDesktopWindow(), enumf, 0);
	fprintf(g, ", EnumChildWindows(desktop) %d\n", found);
	got_user = got_post = got_bcast_sent = got_bcast_posted = 0;
	lr = SendMessageA(h, WM_USER + 1, 0, 0);
	PostMessageA(h, WM_USER + 2, 0, 0);
	SendMessageTimeoutA(HWND_BROADCAST, bmsg, 1, 0, SMTO_ABORTIFHUNG, 2000, &res);
	PostMessageA(HWND_BROADCAST, bmsg, 2, 0);
	pump();
	fprintf(g, "  SendMessage -> %08lx (handled %d)  posted %d  broadcast sent %d posted %d\n", (DWORD) lr, got_user,
		got_post, got_bcast_sent, got_bcast_posted);
}

int main(void)
{
	char log[MAX_PATH], *s;
	WNDCLASSA wc;
	HWND h, c, n, prev;
	GETANCESTOR ga;
	DWORD res;
	int i;
	static const DWORD styles[] = { 0, WS_OVERLAPPEDWINDOW, WS_VISIBLE | WS_OVERLAPPEDWINDOW, WS_CHILD, WS_CHILD | WS_VISIBLE,
		WS_POPUP | WS_VISIBLE };
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98msgw.log");
	g = fopen(log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98msgw version %08lx\n", GetVersion());
	ga = (GETANCESTOR) GetProcAddress(GetModuleHandleA("USER32.DLL"), "GetAncestor");
	fprintf(g, "GetAncestor %s\n", ga ? "present" : "missing");
	bmsg = RegisterWindowMessageA("K98MSGW_BROADCAST");
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = proc;
	wc.hInstance = GetModuleHandleA(0);
	wc.lpszClassName = "K98MW";
	RegisterClassA(&wc);

	for (i = 0; i < (int) (sizeof(styles) / sizeof(styles[0])); i++) {
		char what[64];
		SetLastError(0);
		h = CreateWindowExA(0, "K98MW", "msgwin", styles[i], 10, 20, 100, 50, HWND_MESSAGE, NULL, wc.hInstance, NULL);
		sprintf(what, "CreateWindowEx(HWND_MESSAGE, style %08lx) err %lu", styles[i], GetLastError());
		describe(what, h, ga);
		if (h) {
			fprintf(g, "  ShowWindow(SW_SHOW) %d -> IsWindowVisible %d\n", ShowWindow(h, SW_SHOW), IsWindowVisible(h));
			/* a child window of a message-only window: only on the first one - on Windows 98 SE, destroying such a
			   child faults in USER.EXE (GP fault at 0005:280E, measured), so it is left to the parent's DestroyWindow */
			if (i == 0) {
				c = CreateWindowExA(0, "K98MW", "child", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, h, NULL, wc.hInstance, NULL);
				fprintf(g, "  child of it: %s, GetParent==it %d, IsChild %d, IsWindowVisible %d\n", c ? "ok" : "NULL",
					c && GetParent(c) == h, c ? IsChild(h, c) : 0, c ? IsWindowVisible(c) : 0);
			}
			fprintf(g, "  DestroyWindow %d IsWindow after %d\n", DestroyWindow(h), IsWindow(h));
		}
	}
	/* a normal top-level window moved to HWND_MESSAGE and back */
	n = CreateWindowExA(0, "K98MW", "normal", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 30, 30, 120, 60, NULL, NULL, wc.hInstance, NULL);
	SetLastError(0);
	prev = SetParent(n, HWND_MESSAGE);
	fprintf(g, "SetParent(normal, HWND_MESSAGE) -> %s err %lu\n", prev == GetDesktopWindow() ? "desktop" : prev ? "other" : "NULL",
		GetLastError());
	describe("normal after SetParent(HWND_MESSAGE)", n, ga);
	prev = SetParent(n, NULL);
	fprintf(g, "SetParent(it, NULL) -> %s\n", prev == GetDesktopWindow() ? "desktop" : prev ? "other (message root)" : "NULL");
	describe("normal after SetParent(NULL)", n, ga);
	DestroyWindow(n);
	/* settings broadcast: does a message-only window get WM_SETTINGCHANGE? */
	h = CreateWindowExA(0, "K98MW", "msgwin", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
	got_setting = 0;
	res = 0;
	SendMessageTimeoutA(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM) "k98msgw", SMTO_ABORTIFHUNG, 2000, &res);
	pump();
	fprintf(g, "WM_SETTINGCHANGE broadcast reached the message-only window: %d\n", got_setting);
	if (h) DestroyWindow(h);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
