/*
 *  k98msgw - message-only windows (parent HWND_MESSAGE) as Windows 98 SE answers (GPL v2).
 *  Windows 98's USER accepts HWND_MESSAGE as a parent and puts the window under its own message-window root;
 *  Windows 95's USER rejects it, so programs that create one (Opera 12, Pixelformer in Windows XP mode) fail there.
 *  Prints, for windows created with HWND_MESSAGE (several styles) and moved there with SetParent: the handle, last
 *  error, parent/ancestor/owner, visibility, styles, rectangle, what FindWindow/FindWindowEx/EnumWindows/
 *  EnumChildWindows see, whether sent, posted and broadcast messages arrive, ShowWindow, child windows,
 *  SetParent back to the desktop, and DestroyWindow. Then (second part) the style, size and client size of more
 *  styles, sizes and extended styles, SetWindowLong on the style, which window FindWindowEx(NULL)/FindWindowEx(desktop)
 *  return first when a top-level and a message-only window share the class, EnumThreadWindows; the work area and
 *  the default (CW_USEDEFAULT) rectangle of two hidden top-level windows, to compare with the message-only ones.
 *  Windows 98 SE faults in USER.EXE on message-only windows with WS_CHILD (GP fault at 0005:280E when one is created
 *  with WS_CHILD or a child of one is destroyed - also, in one of two runs, when the message-only parent is destroyed
 *  with its child; address of that run not recorded): those cases (WS_CHILD styles, a child window) only run with the argument "child".
 *    k98msgw [child]            (log k98msgw.log beside the EXE)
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

static int found_thread;
static BOOL CALLBACK enumt(HWND h, LPARAM l)
{
	if (h == look_for)
		found_thread++;
	return TRUE;
}

static const char* which(HWND f, HWND a, HWND b)
{
	return f == a ? "message-only" : f == b ? "top-level" : f ? "other" : "NULL";
}

/* style, rectangle and client size of one window created with HWND_MESSAGE */
static void one(DWORD ex, DWORD style, int x, int y, int cx, int cy)
{
	RECT r, c;
	HWND h;
	SetLastError(0);
	h = CreateWindowExA(ex, "K98MW", "msgwin2", style, x, y, cx, cy, HWND_MESSAGE, NULL, GetModuleHandleA(0), NULL);
	fprintf(g, "ex %08lx style %08lx %d,%d %dx%d: %s err %lu", ex, style, x, y, cx, cy, h ? "ok" : "NULL", GetLastError());
	if (h) {
		GetWindowRect(h, &r);
		GetClientRect(h, &c);
		fprintf(g, " -> style %08lx ex %08lx rect %ld,%ld %ldx%ld client %ldx%ld parent %08lx", (DWORD) GetWindowLongA(h, GWL_STYLE),
			(DWORD) GetWindowLongA(h, GWL_EXSTYLE), r.left, r.top, r.right - r.left, r.bottom - r.top, c.right, c.bottom,
			(DWORD) GetParent(h));
		DestroyWindow(h);
	}
	fprintf(g, "\n");
}

static void second_part(GETANCESTOR ga)
{
	HWND h, n, f;
	LONG prev;
	one(0, 0, 10, 20, 10, 10);
	one(0, 0, 10, 20, 5000, 5000);
	one(0, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT);
	one(0, 0, CW_USEDEFAULT, 0, CW_USEDEFAULT, 0);
	one(0, WS_POPUP, 10, 20, 100, 50);
	one(0, WS_POPUP | WS_VISIBLE, 10, 20, 10, 10);
	one(0, WS_POPUP | WS_THICKFRAME, 10, 20, 1, 1);
	one(0, WS_POPUP | WS_CAPTION, 10, 20, 10, 10);
	one(0, WS_POPUP | WS_BORDER, 10, 20, 10, 10);
	one(0, WS_THICKFRAME, 10, 20, 10, 10);
	one(WS_EX_TOOLWINDOW, 0, 10, 20, 10, 10);
	one(WS_EX_APPWINDOW, 0, 10, 20, 100, 50);
	one(WS_EX_STATICEDGE, WS_POPUP | WS_DLGFRAME, 10, 20, 100, 50);
	one(WS_EX_DLGMODALFRAME, WS_POPUP, 10, 20, 100, 50);
	one(WS_EX_TOPMOST, 0, 10, 20, 100, 50);
	/* SetWindowLong on the style of a message-only window */
	h = CreateWindowExA(0, "K98MW", "msgwin", 0, 10, 20, 100, 50, HWND_MESSAGE, NULL, GetModuleHandleA(0), NULL);
	if (h) {
		prev = SetWindowLongA(h, GWL_STYLE, WS_POPUP | WS_CLIPSIBLINGS);
		fprintf(g, "SetWindowLong(style, WS_POPUP|WS_CLIPSIBLINGS) -> %08lx, now %08lx\n", (DWORD) prev,
			(DWORD) GetWindowLongA(h, GWL_STYLE));
		prev = SetWindowLongA(h, GWL_STYLE, WS_OVERLAPPEDWINDOW);
		fprintf(g, "SetWindowLong(style, WS_OVERLAPPEDWINDOW) -> %08lx, now %08lx\n", (DWORD) prev,
			(DWORD) GetWindowLongA(h, GWL_STYLE));
		prev = SetWindowLongA(h, GWL_EXSTYLE, WS_EX_APPWINDOW);
		fprintf(g, "SetWindowLong(exstyle, WS_EX_APPWINDOW) -> %08lx, now %08lx\n", (DWORD) prev,
			(DWORD) GetWindowLongA(h, GWL_EXSTYLE));
		look_for = h; found_thread = 0;
		EnumThreadWindows(GetCurrentThreadId(), enumt, 0);
		fprintf(g, "EnumThreadWindows sees it %d\n", found_thread);
		/* a top-level window of the same class: which one does FindWindowEx give first? */
		n = CreateWindowExA(0, "K98MW", "msgwin", WS_OVERLAPPEDWINDOW, 30, 30, 120, 60, NULL, NULL, GetModuleHandleA(0), NULL);
		f = FindWindowExA(NULL, NULL, "K98MW", NULL);
		fprintf(g, "both: FindWindowEx(NULL) first %s", which(f, h, n));
		f = f ? FindWindowExA(NULL, f, "K98MW", NULL) : NULL;
		fprintf(g, ", next %s", which(f, h, n));
		f = f ? FindWindowExA(NULL, f, "K98MW", NULL) : NULL;
		fprintf(g, ", next %s\n", which(f, h, n));
		f = FindWindowExA(GetDesktopWindow(), NULL, "K98MW", NULL);
		fprintf(g, "both: FindWindowEx(desktop) first %s", which(f, h, n));
		f = f ? FindWindowExA(GetDesktopWindow(), f, "K98MW", NULL) : NULL;
		fprintf(g, ", next %s\n", which(f, h, n));
		f = FindWindowA("K98MW", NULL);
		fprintf(g, "both: FindWindow(class) %s\n", which(f, h, n));
		f = FindWindowA(NULL, "msgwin");
		fprintf(g, "both: FindWindow(NULL, title) %s\n", which(f, h, n));
		DestroyWindow(n);
		f = FindWindowA(NULL, "msgwin");
		fprintf(g, "FindWindow(NULL, title) %s\n", which(f, h, NULL));
		f = FindWindowExA(NULL, NULL, NULL, "msgwin");
		fprintf(g, "FindWindowEx(NULL, NULL, NULL, title) %s\n", which(f, h, NULL));
		if (ga)
			fprintf(g, "GetAncestor(PARENT) is desktop %d, its class found by FindWindow %d\n",
				ga(h, GA_PARENT) == GetDesktopWindow(), ga(h, GA_PARENT) != NULL);
		DestroyWindow(h);
	}
	/* for the CW_USEDEFAULT cases above: the work area and what a hidden top-level window gets (twice) */
	{
		RECT wa, r;
		int i;
		SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
		fprintf(g, "work area %ld,%ld-%ld,%ld screen %dx%d\n", wa.left, wa.top, wa.right, wa.bottom,
			GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
		for (i = 0; i < 2; i++) {
			h = CreateWindowExA(0, "K98MW", "toplevel", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
				CW_USEDEFAULT, NULL, NULL, GetModuleHandleA(0), NULL);
			if (h) {
				GetWindowRect(h, &r);
				fprintf(g, "top-level CW_USEDEFAULT %d: rect %ld,%ld %ldx%ld\n", i, r.left, r.top, r.right - r.left,
					r.bottom - r.top);
				DestroyWindow(h);
			}
		}
	}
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

/* DestroyWindow, then IsWindow on the destroyed handle (two statements: as arguments of one call, gcc called
   IsWindow first, and the old logs printed IsWindow of the live window - 9x returns an internal address there) */
static void destroy(HWND h)
{
	BOOL d = DestroyWindow(h);
	fprintf(g, "  DestroyWindow %d IsWindow after %d\n", d, IsWindow(h) != 0);
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	WNDCLASSA wc;
	HWND h, c, n, prev;
	GETANCESTOR ga;
	DWORD res;
	int i;
	/* WS_CHILD last: 98 faults on it */
	static const DWORD styles[] = { 0, WS_OVERLAPPEDWINDOW, WS_VISIBLE | WS_OVERLAPPEDWINDOW, WS_POPUP | WS_VISIBLE,
		WS_CHILD, WS_CHILD | WS_VISIBLE };
	int child = argc > 1 && !strcmp(argv[1], "child"), nstyles = child ? 6 : 4;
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

	for (i = 0; i < 4; i++) {
		char what[64];
		SetLastError(0);
		h = CreateWindowExA(0, "K98MW", "msgwin", styles[i], 10, 20, 100, 50, HWND_MESSAGE, NULL, wc.hInstance, NULL);
		sprintf(what, "CreateWindowEx(HWND_MESSAGE, style %08lx) err %lu", styles[i], GetLastError());
		describe(what, h, ga);
		if (h) {
			fprintf(g, "  ShowWindow(SW_SHOW) %d -> IsWindowVisible %d\n", ShowWindow(h, SW_SHOW), IsWindowVisible(h));
			/* a child window of a message-only window: only with "child", on the first one - on Windows 98 SE,
			   destroying such a child faults in USER.EXE (GP fault at 0005:280E, measured), and destroying the
			   message-only parent with the child still in it faulted there too in one of two runs (round 3) */
			if (i == 0 && child) {
				c = CreateWindowExA(0, "K98MW", "child", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, h, NULL, wc.hInstance, NULL);
				fprintf(g, "  child of it: %s, GetParent==it %d, IsChild %d, IsWindowVisible %d\n", c ? "ok" : "NULL",
					c && GetParent(c) == h, c ? IsChild(h, c) : 0, c ? IsWindowVisible(c) : 0);
			}
			destroy(h);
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
	second_part(ga);
	for (i = 4; i < nstyles; i++) {
		char what[64];
		SetLastError(0);
		h = CreateWindowExA(0, "K98MW", "msgwin", styles[i], 10, 20, 100, 50, HWND_MESSAGE, NULL, wc.hInstance, NULL);
		sprintf(what, "CreateWindowEx(HWND_MESSAGE, style %08lx) err %lu", styles[i], GetLastError());
		describe(what, h, ga);
		if (h)
			destroy(h);
	}
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
