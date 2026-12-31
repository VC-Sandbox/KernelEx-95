/*
 *  k98usr2 - USER32 functions Windows 95 gets from Microsoft's Active Accessibility 1.2.3 (USER 4.01.0971) or from
 *  KernelEx 95 (GPL v2): GetGUIThreadInfo, GetCursorInfo, GetAltTabInfo, GetAncestor, RealGetWindowClass, GetWindowInfo,
 *  GetTitleBarInfo, GetScrollBarInfo, GetMenuBarInfo, GetComboBoxInfo, GetListBoxInfo, GetWindowModuleFileName,
 *  RealChildWindowFromPoint. GetScrollBarInfo only for windows that have the bar: 98 SE faults without one. Log C:\K98USR2.LOG, for a diff of 98, 95 without and 95 with the package. Do not touch
 *  mouse and keyboard while it runs.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,windows:4.0 -o k98usr2.exe k98usr2.c
 */
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <stdio.h>
#include <string.h>
static FILE* f; static HWND top, bt, ed, cb, cl, lb, other; static HINSTANCE inst; static DWORD otid; static RECT org;
static FARPROC P(const char* n) { return GetProcAddress(GetModuleHandleA("USER32.DLL"), n); }
static const char* nm(HWND h) { static char b[4][60]; static int k; char c[40] = "?"; char* r = b[k++ & 3]; if (!h) return "0"; if (h == top) return "top"; if (h == bt) return "button"; if (h == ed) return "edit"; if (h == cb) return "combo"; if (h == cl) return "combolist"; if (h == lb) return "list"; if (h == other) return "other"; if (h == GetDesktopWindow()) return "desktop"; if (!IsWindow(h)) return "gone"; GetClassNameA(h, c, 40); wsprintfA(r, "<%s>", c); return r; }
#define E SetLastError(0xdead)
#define L GetLastError()
static void rc(const char* n, RECT r) { if (r.left || r.top || r.right || r.bottom) fprintf(f, " %s %ld,%ld %ldx%ld", n, r.left - org.left, r.top - org.top, r.right - r.left, r.bottom - r.top); else fprintf(f, " %s empty", n); }
static void pump(int ms) { MSG m; DWORD t = GetTickCount(); do { while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } Sleep(5); } while (GetTickCount() - t < (DWORD) ms); }
static void gui(const char* s, DWORD t)
{
	BOOL (WINAPI* p)(DWORD, GUITHREADINFO*) = (void*) P("GetGUIThreadInfo"); GUITHREADINFO g; BOOL r; if (!p) { fprintf(f, "GetGUIThreadInfo missing\n"); return; }
	memset(&g, 0x55, sizeof g); g.cbSize = sizeof g; E; r = p(t, &g); fprintf(f, "GUIThread %s: %d err %ld", s, r, L);
	if (r) { fprintf(f, " flags %lx active %s focus %s capture %s menu %s move %s caret %s", g.flags, nm(g.hwndActive), nm(g.hwndFocus), nm(g.hwndCapture), nm(g.hwndMenuOwner), nm(g.hwndMoveSize), nm(g.hwndCaret)); fprintf(f, " caret rect %ld,%ld %ldx%ld", g.rcCaret.left, g.rcCaret.top, g.rcCaret.right - g.rcCaret.left, g.rcCaret.bottom - g.rcCaret.top); }
	fprintf(f, "\n");
}
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM a, LPARAM l)
{
	if (m == WM_TIMER) { KillTimer(h, a); gui("own in menu", GetCurrentThreadId()); gui("foreground in menu", 0); EndMenu(); SendMessageA(h, WM_CANCELMODE, 0, 0); return 0; }
	return DefWindowProcA(h, m, a, l);
}
static HANDLE rdy, fin;
static DWORD WINAPI thr(LPVOID x) { MSG m; other = CreateWindowExA(0, "K98USR2", "other thread", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 400, 300, 150, 100, 0, 0, inst, 0); SetEvent(rdy); while (WaitForSingleObject(fin, 10)) while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m); DestroyWindow(other); return 0; }
static void anc(HWND h, const char* n) { HWND (WINAPI* p)(HWND, UINT) = (void*) P("GetAncestor"); UINT i; HWND r; if (!p) return; for (i = 0 ; i < 5 ; i++) { E; r = p(h, i); fprintf(f, "GetAncestor(%s, %u) = %s err %ld\n", n, i, nm(r), L); } }
static void cls(HWND h, const char* n) { UINT (WINAPI* p)(HWND, LPSTR, UINT) = (void*) P("RealGetWindowClass"); char b[40]; UINT r, sz[] = {40, 4, 1, 0}; int i; if (!(p = (void*) P("RealGetWindowClassA")) && !(p = (void*) P("RealGetWindowClass"))) { fprintf(f, "RealGetWindowClass missing\n"); return; } for (i = 0 ; i < 4 ; i++) { memset(b, '#', 40); b[39] = 0; E; r = p(h, b, sz[i]); fprintf(f, "RealGetWindowClass(%s, %u) = %u \"%.12s\" err %ld\n", n, sz[i], r, b, L); } }
static void info(void)
{
	BOOL (WINAPI* wi)(HWND, WINDOWINFO*) = (void*) P("GetWindowInfo"); BOOL (WINAPI* ti)(HWND, TITLEBARINFO*) = (void*) P("GetTitleBarInfo"); BOOL (WINAPI* si)(HWND, LONG, SCROLLBARINFO*) = (void*) P("GetScrollBarInfo");
	BOOL (WINAPI* mi)(HWND, LONG, LONG, MENUBARINFO*) = (void*) P("GetMenuBarInfo"); BOOL (WINAPI* ci)(HWND, COMBOBOXINFO*) = (void*) P("GetComboBoxInfo"); DWORD (WINAPI* li)(HWND) = (void*) P("GetListBoxInfo"); BOOL (WINAPI* cu)(CURSORINFO*) = (void*) P("GetCursorInfo"); BOOL (WINAPI* at)(HWND, int, ALTTABINFO*, LPSTR, UINT) = (void*) P("GetAltTabInfo"); if (!at) at = (void*) P("GetAltTabInfoA");
	HWND w[] = {top, bt, ed, cb, lb, other, 0, (HWND) 0x7654}; int i, k; BOOL r;
	for (i = 0 ; i < 8 ; i++)
	{
		if (wi) for (k = 0 ; k < 3 ; k++) { WINDOWINFO x; memset(&x, 0, sizeof x); x.cbSize = k == 0 ? sizeof x : k == 1 ? 0 : 20; E; r = wi(w[i], &x); fprintf(f, "WindowInfo %s cb %d: %d err %ld", nm(w[i]), k, r, L); if (r) { rc("window", x.rcWindow); rc("client", x.rcClient); fprintf(f, " style %lx ex %lx status %lx borders %u,%u ver %x", x.dwStyle, x.dwExStyle, x.dwWindowStatus, x.cxWindowBorders, x.cyWindowBorders, x.wCreatorVersion); } fprintf(f, "\n"); }
		if (ti) { TITLEBARINFO x; memset(&x, 0, sizeof x); x.cbSize = sizeof x; E; r = ti(w[i], &x); fprintf(f, "TitleBar %s: %d err %ld", nm(w[i]), r, L); if (r) { rc("rect", x.rcTitleBar); for (k = 0 ; k < 6 ; k++) fprintf(f, " %lx", x.rgstate[k]); } x.cbSize = 5; E; r = ti(w[i], &x); fprintf(f, "; bad size %d err %ld\n", r, L); }
		if (si && (i == 0 || i == 4 || i > 5)) for (k = 1 ; k < 2 ; k++) { LONG o[] = {-4, -5, -6}; SCROLLBARINFO x; int j; memset(&x, 0, sizeof x); x.cbSize = sizeof x; E; r = si(w[i], o[k], &x); fprintf(f, "ScrollBar %s %ld: %d err %ld", nm(w[i]), o[k], r, L); if (r) { rc("rect", x.rcScrollBar); fprintf(f, " line %d thumb %d-%d", x.dxyLineButton, x.xyThumbTop, x.xyThumbBottom); for (j = 0 ; j < 6 ; j++) fprintf(f, " %lx", x.rgstate[j]); } fprintf(f, "\n"); }
		if (mi) for (k = 0 ; k < 4 ; k++) { LONG o[] = {-3, -3, -1, -4}; LONG it[] = {0, 1, 0, 0}; MENUBARINFO x; memset(&x, 0, sizeof x); x.cbSize = sizeof x; E; r = mi(w[i], o[k], it[k], &x); fprintf(f, "MenuBar %s %ld item %ld: %d err %ld", nm(w[i]), o[k], it[k], r, L); if (r) { rc("rect", x.rcBar); fprintf(f, " menu %d wnd %s focused %d %d", x.hMenu != 0, nm(x.hwndMenu), x.fBarFocused, x.fFocused); } fprintf(f, "\n"); }
		if (ci) { COMBOBOXINFO x; memset(&x, 0, sizeof x); x.cbSize = sizeof x; E; r = ci(w[i], &x); fprintf(f, "ComboBox %s: %d err %ld", nm(w[i]), r, L); if (r) { rc("item", x.rcItem); rc("button", x.rcButton); fprintf(f, " state %lx combo %s item %s list %s", x.stateButton, nm(x.hwndCombo), nm(x.hwndItem), nm(x.hwndList)); } fprintf(f, "\n"); }
		if (li) { DWORD d; E; d = li(w[i]); fprintf(f, "ListBox %s: %ld err %ld\n", nm(w[i]), d, L); }
	}
	if (cu) { CURSORINFO x; memset(&x, 0, sizeof x); x.cbSize = sizeof x; SetCursorPos(200, 200); pump(50); E; r = cu(&x); fprintf(f, "Cursor: %d err %ld flags %lx handle %d pos %ld,%ld\n", r, L, x.flags, x.hCursor != 0, x.ptScreenPos.x, x.ptScreenPos.y); ShowCursor(FALSE); pump(30); x.cbSize = sizeof x; E; r = cu(&x); fprintf(f, "Cursor hidden: %d err %ld flags %lx handle %d\n", r, L, x.flags, x.hCursor != 0); ShowCursor(TRUE); x.cbSize = 4; E; r = cu(&x); fprintf(f, "Cursor bad size: %d err %ld\n", r, L); }
	if (at) { ALTTABINFO x; char b[40] = ""; memset(&x, 0, sizeof x); x.cbSize = sizeof x; E; r = at(0, -1, &x, b, 40); fprintf(f, "AltTab none: %d err %ld\n", r, L); E; r = at(top, -1, &x, b, 40); fprintf(f, "AltTab top: %d err %ld\n", r, L); x.cbSize = 3; E; r = at(0, -1, &x, b, 40); fprintf(f, "AltTab bad size: %d err %ld\n", r, L); } else fprintf(f, "GetAltTabInfo missing\n");
	{ UINT (WINAPI* p)(HWND, LPSTR, UINT) = (void*) P("GetWindowModuleFileNameA"); char b[300]; for (i = 0 ; p && i < 8 ; i++) { char* s; b[0] = 0; E; r = p(w[i], b, 300); s = strrchr(b, '\\'); fprintf(f, "ModuleFile %s: %d \"%s\" err %ld\n", nm(w[i]), r, s ? s : b, L); } }
	{ HWND (WINAPI* p)(HWND, POINT) = (void*) P("RealChildWindowFromPoint"); POINT q[] = {{10, 10}, {300, 200}, {-5, 5}, {10, 40}}; for (i = 0 ; p && i < 4 ; i++) { HWND h; E; h = p(top, q[i]); fprintf(f, "RealChild %ld,%ld = %s err %ld\n", q[i].x, q[i].y, nm(h), L); } }
}
/* list boxes with other item counts and sizes, scroll bars with other ranges, styles without a caption */
static void more(void)
{
	DWORD (WINAPI* li)(HWND) = (void*) P("GetListBoxInfo"); BOOL (WINAPI* si)(HWND, LONG, SCROLLBARINFO*) = (void*) P("GetScrollBarInfo"); BOOL (WINAPI* ti)(HWND, TITLEBARINFO*) = (void*) P("GetTitleBarInfo");
	static const int cnt[] = {0, 1, 2, 4, 5, 9, 10, 20, 21, 40}; static const int hgt[] = {30, 60, 150}; static const DWORD sty[] = {0, LBS_MULTICOLUMN, LBS_NOINTEGRALHEIGHT, LBS_OWNERDRAWVARIABLE, WS_BORDER, WS_VSCROLL, WS_BORDER | WS_VSCROLL}; int i, j, k, n;
	if (li) for (k = 0 ; k < 7 ; k++) for (j = 0 ; j < 3 ; j++) { fprintf(f, "ListBox style %lx height %d:", sty[k], hgt[j]); for (i = 0 ; i < 10 ; i++) { HWND h = CreateWindowExA(0, "LISTBOX", 0, WS_CHILD | WS_VISIBLE | sty[k], 210, 5, 60, hgt[j], top, (HMENU) 9, inst, 0); RECT r; for (n = 0 ; n < cnt[i] ; n++) SendMessageA(h, LB_ADDSTRING, 0, (LPARAM) "x"); GetClientRect(h, &r); fprintf(f, " %d:%ld", cnt[i], li(h)); if (i == 9) fprintf(f, " (client %ld item %ld)", r.bottom, SendMessageA(h, LB_GETITEMHEIGHT, 0, 0)); DestroyWindow(h); } fprintf(f, "\n"); }
	if (si) { static const int v[][5] = { {0, 100, 0, 0, 100}, {0, 100, 0, 50, 100}, {0, 100, 0, 100, 100}, {0, 100, 10, 0, 100}, {0, 100, 10, 40, 100}, {0, 100, 10, 91, 100}, {0, 100, 101, 0, 100}, {0, 0, 0, 0, 100}, {0, 1000, 1, 500, 100}, {0, 1000, 1, 3, 200}, {0, 100, 10, 40, 40}, {0, 100, 10, 40, 34}, {0, 100, 10, 40, 24}, {5, 6, 1, 5, 100}, {0, 100, 60, 10, 160} };
		for (i = 0 ; i < 15 ; i++) for (k = 0 ; k < 4 ; k++) { SCROLLINFO x; SCROLLBARINFO b; HWND h = k < 2 ? CreateWindowExA(0, "SCROLLBAR", 0, WS_CHILD | WS_VISIBLE | (k ? SBS_HORZ : SBS_VERT), 210, 5, k ? v[i][4] : 16, k ? 16 : v[i][4], top, 0, inst, 0) : CreateWindowExA(0, "STATIC", 0, WS_CHILD | WS_VISIBLE | WS_VSCROLL, 210, 5, 60, v[i][4], top, 0, inst, 0); int j2; BOOL r;
			x.cbSize = sizeof x; x.fMask = SIF_ALL; x.nMin = v[i][0]; x.nMax = v[i][1]; x.nPage = v[i][2]; x.nPos = v[i][3]; SetScrollInfo(h, k < 2 ? SB_CTL : SB_VERT, &x, TRUE); if (k == 3) EnableScrollBar(h, SB_VERT, ESB_DISABLE_BOTH);
			memset(&b, 0, sizeof b); b.cbSize = sizeof b; E; r = si(h, k < 2 ? -4 : -5, &b); fprintf(f, "Scroll %d kind %d: %d err %ld", i, k, r, L); rc("rect", b.rcScrollBar); fprintf(f, " line %d thumb %d-%d state", b.dxyLineButton, b.xyThumbTop, b.xyThumbBottom); for (j2 = 0 ; j2 < 6 ; j2++) fprintf(f, " %lx", b.rgstate[j2]); fprintf(f, "\n"); DestroyWindow(h); } }
	if (ti) { static const DWORD st[][2] = { {WS_POPUP, 0}, {WS_POPUP | WS_CAPTION, 0}, {WS_POPUP | WS_CAPTION | WS_SYSMENU, 0}, {WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, 0}, {WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_EX_CONTEXTHELP}, {WS_POPUP | WS_CAPTION | WS_SYSMENU, WS_EX_TOOLWINDOW}, {WS_POPUP | WS_BORDER | WS_SYSMENU, 0} };
		for (i = 0 ; i < 7 ; i++) { TITLEBARINFO x; HWND h = CreateWindowExA(st[i][1], "K98USR2", "t", st[i][0] | WS_VISIBLE, 60, 60, 160, 80, top, 0, inst, 0); memset(&x, 0, sizeof x); x.cbSize = sizeof x; fprintf(f, "TitleBar style %d: %d", i, ti(h, &x)); rc("rect", x.rcTitleBar); for (k = 0 ; k < 6 ; k++) fprintf(f, " %lx", x.rgstate[k]); fprintf(f, "\n"); DestroyWindow(h); } }
	SetFocus(bt); pump(50); gui("focus on button", GetCurrentThreadId()); SetFocus(ed); HideCaret(ed); pump(50); gui("caret hidden", GetCurrentThreadId()); ShowCaret(ed); { HWND c = CreateWindowExA(0, "STATIC", 0, WS_CHILD | WS_VISIBLE, 210, 5, 60, 60, top, 0, inst, 0); SetFocus(c); CreateCaret(c, 0, 5, 9); SetCaretPos(7, 8); gui("own caret not shown", GetCurrentThreadId()); ShowCaret(c); gui("own caret shown", GetCurrentThreadId()); DestroyCaret(); gui("caret destroyed", GetCurrentThreadId()); DestroyWindow(c); } SetFocus(ed);
}
int WINAPI WinMain(HINSTANCE i, HINSTANCE p0, LPSTR cl0, int s)
{
	WNDCLASSA c; HMENU m, sub; HANDLE t; int k;
	inst = i; f = fopen("C:\\K98USR2.LOG", "w"); setvbuf(f, 0, _IONBF, 0);
	memset(&c, 0, sizeof c); c.lpfnWndProc = wp; c.hInstance = i; c.lpszClassName = "K98USR2"; c.hbrBackground = (HBRUSH) (COLOR_WINDOW + 1); c.hCursor = LoadCursorA(0, IDC_ARROW); RegisterClassA(&c);
	m = CreateMenu(); sub = CreatePopupMenu(); AppendMenuA(sub, 0, 10, "one"); AppendMenuA(m, MF_POPUP, (UINT_PTR) sub, "File"); AppendMenuA(m, 0, 11, "Help");
	top = CreateWindowExA(0, "K98USR2", "k98usr2", WS_OVERLAPPEDWINDOW | WS_VSCROLL, 40, 40, 400, 260, 0, m, i, 0); SetScrollRange(top, SB_VERT, 0, 100, FALSE); SetScrollPos(top, SB_VERT, 30, FALSE); GetWindowRect(top, &org);
	bt = CreateWindowExA(0, "BUTTON", "push", WS_CHILD | WS_VISIBLE, 5, 5, 80, 22, top, (HMENU) 1, i, 0); ed = CreateWindowExA(0, "EDIT", "text", WS_CHILD | WS_VISIBLE | WS_BORDER, 5, 35, 80, 22, top, (HMENU) 3, i, 0);
	cb = CreateWindowExA(0, "COMBOBOX", 0, WS_CHILD | WS_VISIBLE | CBS_DROPDOWN, 5, 65, 90, 100, top, (HMENU) 4, i, 0); lb = CreateWindowExA(0, "LISTBOX", 0, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL, 100, 5, 100, 60, top, (HMENU) 5, i, 0);
	for (k = 0 ; k < 9 ; k++) { SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM) "item"); SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM) "item"); }
	rdy = CreateEventA(0, 0, 0, 0); fin = CreateEventA(0, 1, 0, 0); t = CreateThread(0, 0, thr, 0, 0, &otid); WaitForSingleObject(rdy, 5000);
	ShowWindow(top, SW_SHOW); SetForegroundWindow(top); SetFocus(ed); pump(200);
	gui("own", GetCurrentThreadId()); gui("foreground", 0); gui("other thread", otid); gui("bad thread", 0x1234567); SetCapture(bt); gui("own with capture", GetCurrentThreadId()); ReleaseCapture();
	{ BOOL (WINAPI* p)(DWORD, GUITHREADINFO*) = (void*) P("GetGUIThreadInfo"); GUITHREADINFO g; memset(&g, 0, sizeof g); g.cbSize = 8; if (p) { BOOL r; E; r = p(0, &g); fprintf(f, "GUIThread bad size: %d err %ld\n", r, L); } }
	SetForegroundWindow(other); pump(200); gui("own in background", GetCurrentThreadId()); gui("other in front", otid); gui("foreground 0", 0); fprintf(f, "-- in background\n"); info();
	SetForegroundWindow(top); SetFocus(ed); pump(200); fprintf(f, "-- in front\n"); info();
	anc(top, "top"); anc(bt, "button"); anc(0, "0"); anc((HWND) 0x7654, "bad"); anc(GetDesktopWindow(), "desktop"); cls(top, "top"); cls(bt, "button"); cls(cb, "combo"); cls(0, "0"); cls((HWND) 0x7654, "bad");
	more();
	SetTimer(top, 1, 300, 0); TrackPopupMenu(sub, 0, 150, 150, 0, top, 0); pump(100);
	SetEvent(fin); WaitForSingleObject(t, 3000); DestroyWindow(top); fprintf(f, "END\n"); fclose(f); return 0;
}
