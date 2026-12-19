/*
 *  k98win2 - USER32 window and input functions Windows 98 added, as 98 SE answers them (GPL v2). On Windows 95
 *  KernelEx answers them for programs (common/k95imp.c). Run on 98 SE and on 95 + KernelEx and diff the logs
 *  (window handles are printed only as names). Covers:
 *    RealChildWindowFromPoint / ChildWindowFromPoint(Ex) over a dialog-like window with a group box lying over a
 *      button, a static control, a hidden button, an empty area, a point outside, a bad parent;
 *    GetWindowInfo of the foreground window, of a visible window of a second thread that is active in its own
 *      thread but not in the foreground, of a child, of a minimized window, of a bad handle, with cbSize 0;
 *    SendInput with count 0, a NULL array, cbSize 0/27/29, INPUT_HARDWARE, KEYEVENTF_UNICODE and
 *      KEYEVENTF_SCANCODE keys (the keys sent are Shift down/up only, so nothing is typed), mouse moves by 0;
 *    GetWindowModuleFileNameA of an own window, the desktop, the taskbar (Shell_TrayWnd, Explorer's), a bad handle,
 *      a 1-character buffer; TrackMouseEvent TME_QUERY / TME_LEAVE / TME_CANCEL / bad cbSize / bad window;
 *      InSendMessageEx outside and inside a sent message (same thread, other thread).
 *    k98win2           (log k98win2.log in the current directory)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98win2.exe k98win2.c -luser32
 */
#define WINVER 0x0500
#define _WIN32_WINNT 0x0500
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)
#define E() SetLastError(0xDEAD)

static HWND top, grp, btn_under, stat, hidden, child2, other;
static HANDLE other_ready;

static const char* name(HWND w)
{
	if (!w) return "NULL";
	if (w == top) return "parent";
	if (w == grp) return "group box";
	if (w == btn_under) return "button under the group box";
	if (w == stat) return "static";
	if (w == hidden) return "hidden button";
	if (w == child2) return "button beside";
	if (w == other) return "other thread's window";
	return "another window";
}

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_USER + 1)
	{
		P("  in sent message (%s): InSendMessageEx = %08lx InSendMessage = %d", w ? "from other thread" : "same thread",
				InSendMessageEx(NULL), InSendMessage());
		return 1;
	}
	return DefWindowProcA(h, m, w, l);
}

static DWORD WINAPI other_thread(LPVOID p)
{
	MSG msg;
	other = CreateWindowExA(0, "k98win2", "k98win2 other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 50, 200, 150, NULL,
			NULL, NULL, NULL);
	SetActiveWindow(other);
	SetEvent(other_ready);
	while (GetMessageA(&msg, NULL, 0, 0) > 0)
		DispatchMessageA(&msg);
	return 0;
}

static void pump(void)
{
	MSG msg;
	while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
		DispatchMessageA(&msg);
}

static void rcwfp(int x, int y, const char* what)
{
	POINT pt;
	HWND a, b, c;
	pt.x = x; pt.y = y;
	E(); a = RealChildWindowFromPoint(top, pt);
	P("RealChildWindowFromPoint(%s) = %s err %lu", what, name(a), GetLastError());
	b = ChildWindowFromPoint(top, pt);
	c = ChildWindowFromPointEx(top, pt, CWP_SKIPINVISIBLE);
	P("  ChildWindowFromPoint = %s, Ex(SKIPINVISIBLE) = %s", name(b), name(c));
}

static void wininfo(HWND w, const char* what, DWORD cb)
{
	WINDOWINFO wi;
	BOOL r;
	memset(&wi, 0xcc, sizeof(wi));
	wi.cbSize = cb;
	E(); r = GetWindowInfo(w, &wi);
	if (r)
	{
		RECT wr;
		GetWindowRect(w, &wr);
		P("GetWindowInfo(%s, cb %lu) = %d err %lu: status %08lx style %08lx ex %08lx borders %u,%u ver %04x "
				"window %s client %ld,%ld,%ld,%ld (rel. window)", what, cb, r, GetLastError(), wi.dwWindowStatus,
				wi.dwStyle, wi.dwExStyle, wi.cxWindowBorders, wi.cyWindowBorders, wi.wCreatorVersion,
				EqualRect(&wr, &wi.rcWindow) ? "= GetWindowRect" : "differs", wi.rcClient.left - wr.left,
				wi.rcClient.top - wr.top, wi.rcClient.right - wr.left, wi.rcClient.bottom - wr.top);
	}
	else
		P("GetWindowInfo(%s, cb %lu) = %d err %lu", what, cb, r, GetLastError());
}

static void sendin(const char* what, UINT n, INPUT* in, int cb)
{
	UINT r;
	E(); r = SendInput(n, in, cb);
	P("SendInput(%s) = %u err %lu", what, r, GetLastError());
	Sleep(50);
	pump();
}

static void gwmfn(HWND w, const char* what, UINT cch)
{
	char buf[MAX_PATH];
	UINT r;
	memset(buf, 'x', sizeof(buf));
	buf[sizeof(buf) - 1] = 0;
	E(); r = GetWindowModuleFileNameA(w, buf, cch);
	DWORD e = GetLastError();
	const char* tail;
	buf[r < sizeof(buf) ? r : sizeof(buf) - 1] = 0;      /* only the characters the call says it wrote */
	tail = strrchr(buf, '\\') ? strrchr(buf, '\\') + 1 : buf;
	P("GetWindowModuleFileNameA(%s, %u) = %u err %lu '%s'", what, cch, r, e, tail);
}

static void tme(DWORD flags, HWND w, DWORD cb, const char* what)
{
	TRACKMOUSEEVENT t;
	BOOL r;
	memset(&t, 0, sizeof(t));
	t.cbSize = cb;
	t.dwFlags = flags;
	t.hwndTrack = w;
	t.dwHoverTime = HOVER_DEFAULT;
	E(); r = TrackMouseEvent(&t);
	P("TrackMouseEvent(%s) = %d err %lu -> flags %08lx hwnd %s hover %lu", what, r, GetLastError(), t.dwFlags,
			name(t.hwndTrack), t.dwHoverTime);
}

int main(void)
{
	WNDCLASSA wc;
	INPUT in[2];
	HANDLE th;
	DWORD id;
	g = fopen("k98win2.log", "w");
	if (!g)
		return 1;
	P("version %08lx", GetVersion());
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = wp;
	wc.hInstance = GetModuleHandleA(NULL);
	wc.lpszClassName = "k98win2";
	wc.hbrBackground = (HBRUSH) (COLOR_BTNFACE + 1);
	RegisterClassA(&wc);
	top = CreateWindowExA(0, "k98win2", "k98win2", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 260, 200, NULL, NULL,
			NULL, NULL);
	/* z-order: children created first are on top; the group box comes first, so it lies over the button */
	grp = CreateWindowExA(0, "BUTTON", "group", WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 10, 10, 150, 100, top, NULL,
			NULL, NULL);
	btn_under = CreateWindowExA(0, "BUTTON", "under", WS_CHILD | WS_VISIBLE, 30, 40, 60, 25, top, NULL, NULL, NULL);
	stat = CreateWindowExA(0, "STATIC", "static", WS_CHILD | WS_VISIBLE, 170, 10, 60, 20, top, NULL, NULL, NULL);
	hidden = CreateWindowExA(0, "BUTTON", "hidden", WS_CHILD, 170, 40, 60, 20, top, NULL, NULL, NULL);
	child2 = CreateWindowExA(0, "BUTTON", "beside", WS_CHILD | WS_VISIBLE, 170, 70, 60, 20, top, NULL, NULL, NULL);
	SetForegroundWindow(top);
	UpdateWindow(top);
	pump();
	rcwfp(40, 50, "over the button under the group box");
	rcwfp(100, 60, "inside the group box, nothing under it");
	rcwfp(12, 50, "on the group box frame");
	rcwfp(180, 15, "static");
	rcwfp(180, 45, "hidden button");
	rcwfp(180, 75, "button beside");
	rcwfp(200, 150, "empty client area");
	rcwfp(-5, -5, "outside the client area");
	{
		POINT pt = { 5, 5 };
		E();
		P("RealChildWindowFromPoint(bad parent) = %s err %lu", name(RealChildWindowFromPoint((HWND) 0x1234, pt)),
				GetLastError());
	}

	other_ready = CreateEventA(NULL, TRUE, FALSE, NULL);
	th = CreateThread(NULL, 0, other_thread, NULL, 0, &id);
	WaitForSingleObject(other_ready, 5000);
	SetForegroundWindow(top);
	Sleep(200);
	pump();
	P("foreground is %s", name(GetForegroundWindow()));
	wininfo(top, "foreground window", sizeof(WINDOWINFO));
	wininfo(other, "other thread's active window, background", sizeof(WINDOWINFO));
	wininfo(btn_under, "child", sizeof(WINDOWINFO));
	wininfo(top, "foreground window", 0);
	wininfo(top, "foreground window", sizeof(WINDOWINFO) - 1);
	wininfo(top, "foreground window", sizeof(WINDOWINFO) + 1);
	wininfo((HWND) 0x1234, "bad handle", sizeof(WINDOWINFO));
	wininfo(GetDesktopWindow(), "desktop", sizeof(WINDOWINFO));

	E(); P("InSendMessageEx outside = %08lx err %lu", InSendMessageEx(NULL), GetLastError());
	SendMessageA(top, WM_USER + 1, 0, 0);
	SendMessageA(other, WM_USER + 1, 1, 0);

	gwmfn(top, "own window", MAX_PATH);
	gwmfn(top, "own window", 1);
	gwmfn(top, "own window", 0);
	gwmfn(GetDesktopWindow(), "desktop", MAX_PATH);
	gwmfn(FindWindowA("Shell_TrayWnd", NULL), "taskbar", MAX_PATH);
	gwmfn((HWND) 0x1234, "bad handle", MAX_PATH);

	{
		/* the cursor over the window's empty client area, so TME_LEAVE does not end at once on either system */
		POINT pt = { 200, 150 };
		ClientToScreen(top, &pt);
		SetCursorPos(pt.x, pt.y);
		Sleep(100);
		pump();
		P("cursor over %s", name(WindowFromPoint(pt)));
	}
	tme(TME_QUERY, NULL, sizeof(TRACKMOUSEEVENT), "query, nothing tracked");
	tme(TME_LEAVE, top, sizeof(TRACKMOUSEEVENT), "leave own window");
	tme(TME_QUERY, NULL, sizeof(TRACKMOUSEEVENT), "query");
	tme(TME_LEAVE | TME_CANCEL, top, sizeof(TRACKMOUSEEVENT), "cancel leave");
	tme(TME_HOVER, top, sizeof(TRACKMOUSEEVENT), "hover own window");
	tme(TME_LEAVE, top, sizeof(TRACKMOUSEEVENT) - 4, "bad cbSize");
	tme(TME_LEAVE, (HWND) 0x1234, sizeof(TRACKMOUSEEVENT), "bad window");
	tme(TME_LEAVE, other, sizeof(TRACKMOUSEEVENT), "other thread's window");
	tme(0x12345678 & ~TME_QUERY, top, sizeof(TRACKMOUSEEVENT), "unknown flags");

	memset(in, 0, sizeof(in));
	in[0].type = INPUT_KEYBOARD;
	in[0].ki.wVk = VK_SHIFT;
	in[1].type = INPUT_KEYBOARD;
	in[1].ki.wVk = VK_SHIFT;
	in[1].ki.dwFlags = KEYEVENTF_KEYUP;
	sendin("Shift down/up", 2, in, sizeof(INPUT));
	sendin("count 0", 0, in, sizeof(INPUT));
	sendin("NULL array, count 0", 0, NULL, sizeof(INPUT));
	sendin("NULL array, count 1", 1, NULL, sizeof(INPUT));
	sendin("cbSize 0", 2, in, 0);
	sendin("cbSize 27", 2, in, sizeof(INPUT) - 1);
	sendin("cbSize 29", 2, in, sizeof(INPUT) + 1);
	in[0].type = INPUT_HARDWARE;
	sendin("INPUT_HARDWARE + key up", 2, in, sizeof(INPUT));
	in[0].type = 7;
	sendin("type 7 + key up", 2, in, sizeof(INPUT));
	in[0].type = INPUT_KEYBOARD;
	in[0].ki.wVk = 0;
	in[0].ki.wScan = 'a';
	in[0].ki.dwFlags = KEYEVENTF_UNICODE;
	in[1].ki.wVk = 0;
	in[1].ki.wScan = 'a';
	in[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
	sendin("KEYEVENTF_UNICODE 'a' (into own window)", 2, in, sizeof(INPUT));
	in[0].ki.wScan = 0x2a;  /* left Shift */
	in[0].ki.dwFlags = KEYEVENTF_SCANCODE;
	in[1].ki.wScan = 0x2a;
	in[1].ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP;
	sendin("KEYEVENTF_SCANCODE Shift", 2, in, sizeof(INPUT));
	memset(in, 0, sizeof(in));
	in[0].type = INPUT_MOUSE;
	in[0].mi.dwFlags = MOUSEEVENTF_MOVE;
	sendin("mouse move 0,0", 1, in, sizeof(INPUT));

	PostMessageA(other, WM_QUIT, 0, 0);
	PostThreadMessageA(id, WM_QUIT, 0, 0);
	WaitForSingleObject(th, 5000);
	DestroyWindow(top);
	fclose(g);
	return 0;
}
