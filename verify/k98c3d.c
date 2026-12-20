/*
 *  k98c3d - CTL3D32.DLL (GPL v2). Windows 98 SE installs CTL3D32 2.31 in SYSTEM; Windows 95 (also with updates) has
 *  only the 16-bit CTL3DV2, and KernelEx-95 serves its own for the programs it runs (aux95/ctl3d32, inventory item
 *  CTL3D32). Calls every export with real windows (a dialog with an edit, a button, a list box, a combo box and a
 *  static) and logs return values, whether window procedures were replaced, the brush and colours of
 *  Ctl3dCtlColorEx and the last error, so a 98 SE log and a 95 + KernelEx log can be compared line by line.
 *  Lines starting with "info" differ by machine (the file that was loaded).
 *  Log k98c3d.log beside the EXE.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98c3d.exe k98c3d.c
 *         -luser32 -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static HMODULE c3d;
static HWND dlg, edit, btn, list, combo, stat;

#define LE() GetLastError()
#define PRE() SetLastError(0xdead)

static FARPROC fn(const char* name)
{
	FARPROC f = GetProcAddress(c3d, name);
	if (!f)
		fprintf(g, "CTL3D32.%s: missing\n", name);
	return f;
}

typedef DWORD (WINAPI* F0)(void);
typedef DWORD (WINAPI* F1)(DWORD);
typedef DWORD (WINAPI* F2)(DWORD, DWORD);
typedef DWORD (WINAPI* F3)(DWORD, DWORD, DWORD);
typedef DWORD (WINAPI* F4)(DWORD, DWORD, DWORD, DWORD);

static DWORD call(const char* name, int n, DWORD a, DWORD b, DWORD c, DWORD d, const char* what)
{
	FARPROC f = fn(name);
	DWORD r = 0;
	if (!f)
		return 0;
	PRE();
	switch (n)
	{
	case 0: r = ((F0) f)(); break;
	case 1: r = ((F1) f)(a); break;
	case 2: r = ((F2) f)(a, b); break;
	case 3: r = ((F3) f)(a, b, c); break;
	default: r = ((F4) f)(a, b, c, d); break;
	}
	fprintf(g, "%s(%s) -> %lu (%lu)\n", name, what, r, LE());
	return r;
}

static const char* procs_of(HWND h, WNDPROC cls)
{
	return (WNDPROC) GetWindowLongA(h, GWL_WNDPROC) == cls ? "class procedure" : "replaced";
}

static WNDPROC class_proc(const char* cls)
{
	WNDCLASSA wc;
	return GetClassInfoA(NULL, cls, &wc) ? wc.lpfnWndProc : NULL;
}

static int prop_count;
static BOOL CALLBACK count_prop(HWND h, LPCSTR name, HANDLE data)
{
	prop_count++;
	return TRUE;
}

static void controls(const char* when)
{
	struct { HWND h; const char* cls; const char* name; } c[] = { { edit, "EDIT", "edit" }, { btn, "BUTTON", "button" },
		{ list, "LISTBOX", "list" }, { combo, "COMBOBOX", "combo" }, { stat, "STATIC", "static" } };
	int i;
	for (i = 0 ; i < 5 ; i++)
	{
		prop_count = 0;
		EnumPropsA(c[i].h, count_prop);
		fprintf(g, "  [%s] %s: %s, %d properties\n", when, c[i].name, procs_of(c[i].h, class_proc(c[i].cls)), prop_count);
	}
	prop_count = 0;
	EnumPropsA(dlg, count_prop);
	fprintf(g, "  [%s] dialog: %s, %d properties\n", when, (WNDPROC) GetWindowLongA(dlg, GWL_WNDPROC) == class_proc("#32770")
		? "class procedure" : "replaced", prop_count);
}

static const char* brush_name(HBRUSH b)
{
	static char s[32];
	int i;
	static const int idx[] = { COLOR_BTNFACE, COLOR_WINDOW, COLOR_3DFACE, COLOR_BTNSHADOW, COLOR_BTNHIGHLIGHT };
	LOGBRUSH lb;
	if (!b)
		return "NULL";
	for (i = 0 ; i < 5 ; i++)
		if (b == GetSysColorBrush(idx[i]))
		{
			sprintf(s, "system brush %d", idx[i]);
			return s;
		}
	if (GetObjectA(b, sizeof(lb), &lb))
	{
		sprintf(s, "brush style %u colour %06lx", lb.lbStyle, (DWORD) lb.lbColor);
		return s;
	}
	return "not a brush";
}

static void ctlcolor(void)
{
	typedef HBRUSH (WINAPI* CCEX)(UINT, WPARAM, LPARAM);
	typedef HBRUSH (WINAPI* CC)(HDC, LONG);
	CCEX ex = (CCEX) fn("Ctl3dCtlColorEx");
	CC cc = (CC) fn("Ctl3dCtlColor");
	struct { UINT msg; HWND h; const char* name; } c[] = { { WM_CTLCOLOREDIT, edit, "EDIT" },
		{ WM_CTLCOLORBTN, btn, "BTN" }, { WM_CTLCOLORLISTBOX, list, "LISTBOX" }, { WM_CTLCOLORSTATIC, stat, "STATIC" },
		{ WM_CTLCOLORDLG, dlg, "DLG" }, { WM_CTLCOLORSCROLLBAR, btn, "SCROLLBAR" }, { WM_CTLCOLORMSGBOX, dlg, "MSGBOX" } };
	int i;
	for (i = 0 ; i < 7 ; i++)
	{
		HDC dc = GetDC(c[i].h);
		HBRUSH b;
		SetBkColor(dc, RGB(1, 2, 3));
		SetTextColor(dc, RGB(4, 5, 6));
		SetBkMode(dc, OPAQUE);
		if (ex)
		{
			PRE();
			b = ex(c[i].msg, (WPARAM) dc, (LPARAM) c[i].h);
			fprintf(g, "Ctl3dCtlColorEx(WM_CTLCOLOR%s) -> %s (%lu) bk %06lx text %06lx mode %d\n", c[i].name, brush_name(b),
				LE(), (DWORD) GetBkColor(dc), (DWORD) GetTextColor(dc), GetBkMode(dc));
		}
		SetBkColor(dc, RGB(1, 2, 3));
		SetTextColor(dc, RGB(4, 5, 6));
		if (cc && i < 5)
		{
			PRE();
			b = cc(dc, (LONG) c[i].h);
			fprintf(g, "Ctl3dCtlColor(%s) -> %s (%lu) bk %06lx text %06lx\n", c[i].name, brush_name(b), LE(),
				(DWORD) GetBkColor(dc), (DWORD) GetTextColor(dc));
		}
		ReleaseDC(c[i].h, dc);
	}
}

/* the COMBOBOX lines (rounds 5 and 6), USER only (no CTL3D32 call): also run when CTL3D32 does not load (95 with
 * KernelEx disabled for the EXE - round 7: tells whether 95's own USER sets last error 0 there, or KernelEx) */
static void combo_lines(void)
{
	/* round 5: does the system's own COMBOBOX procedure (no CTL3D32 in between) leave the last error alone for
	 * WM_GETTEXTLENGTH? Tells whether a 95/98 difference in ComboWndProc3d comes from CTL3D32 or from USER */
	{
		LRESULT r;
		PRE();
		r = CallWindowProcA(class_proc("COMBOBOX"), combo, WM_GETTEXTLENGTH, 0, 0);
		fprintf(g, "COMBOBOX class procedure(own control, WM_GETTEXTLENGTH) -> %ld (%lu)\n", (long) r, LE());
		PRE();
		r = SendMessageA(combo, WM_GETTEXTLENGTH, 0, 0);
		fprintf(g, "SendMessageA(combo, WM_GETTEXTLENGTH) -> %ld (%lu)\n", (long) r, LE());
	}
	/* round 6: the same through the other ways a program asks (GetWindowTextLengthA, SendDlgItemMessageA,
	 * DefWindowProcA), and the COMBOBOX procedure for combo boxes of other states, each a new control of the dialog
	 * (destroyed again): a drop-down list with an item selected, an empty CBS_DROPDOWN, a CBS_DROPDOWN with text.
	 * Run with KernelEx disabled on 95 too: tells whether 95's own USER sets the last error 0 there */
	{
		static const struct { DWORD style; const char* text; const char* name; } cb[] = {
			{ CBS_DROPDOWNLIST, NULL, "drop-down list, item 0 selected" }, { CBS_DROPDOWN, "", "empty drop-down" },
			{ CBS_DROPDOWN, "abc", "drop-down with text abc" } };
		WNDPROC cp = class_proc("COMBOBOX");
		LRESULT r;
		unsigned i;
		PRE();
		r = GetWindowTextLengthA(combo);
		fprintf(g, "[r6] GetWindowTextLengthA(combo) -> %ld (%lu)\n", (long) r, LE());
		PRE();
		r = SendDlgItemMessageA(dlg, 104, WM_GETTEXTLENGTH, 0, 0);
		fprintf(g, "[r6] SendDlgItemMessageA(dialog, combo, WM_GETTEXTLENGTH) -> %ld (%lu)\n", (long) r, LE());
		PRE();
		r = DefWindowProcA(combo, WM_GETTEXTLENGTH, 0, 0);
		fprintf(g, "[r6] DefWindowProcA(combo, WM_GETTEXTLENGTH) -> %ld (%lu)\n", (long) r, LE());
		for (i = 0 ; i < sizeof(cb) / sizeof(cb[0]) ; i++)
		{
			HWND c = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | cb[i].style, 0, 0, 80, 60, dlg, (HMENU) 199,
				GetModuleHandleA(NULL), NULL);
			if (!c)
			{
				fprintf(g, "[r6] %s: no control\n", cb[i].name);
				continue;
			}
			if (!cb[i].text)
			{
				SendMessageA(c, CB_ADDSTRING, 0, (LPARAM) "item");
				SendMessageA(c, CB_SETCURSEL, 0, 0);
			}
			else
				SetWindowTextA(c, cb[i].text);
			PRE();
			r = cp ? CallWindowProcA(cp, c, WM_GETTEXTLENGTH, 0, 0) : -1;
			fprintf(g, "[r6] COMBOBOX class procedure(%s, WM_GETTEXTLENGTH) -> %ld (%lu)\n", cb[i].name, (long) r, LE());
			PRE();
			r = SendMessageA(c, WM_GETTEXTLENGTH, 0, 0);
			fprintf(g, "[r6] SendMessageA(%s, WM_GETTEXTLENGTH) -> %ld (%lu)\n", cb[i].name, (long) r, LE());
			DestroyWindow(c);
		}
	}
}

static void wndprocs(void)
{
	static const struct { const char* name; const char* cls; } p[] = { { "BtnWndProc3d", "BUTTON" },
		{ "EditWndProc3d", "EDIT" }, { "ListWndProc3d", "LISTBOX" }, { "ComboWndProc3d", "COMBOBOX" },
		{ "StaticWndProc3d", "STATIC" } };
	HWND hw[5];
	int i;
	hw[0] = btn; hw[1] = edit; hw[2] = list; hw[3] = combo; hw[4] = stat;
	for (i = 0 ; i < 5 ; i++)
	{
		WNDPROC f = (WNDPROC) fn(p[i].name);
		if (f)
		{
			LRESULT r1, r2;
			PRE();
			r1 = f(hw[i], WM_GETDLGCODE, 0, 0);
			r2 = CallWindowProcA(class_proc(p[i].cls), hw[i], WM_GETDLGCODE, 0, 0);
			fprintf(g, "%s(own control, WM_GETDLGCODE) -> %08lx (%lu), class procedure %08lx\n", p[i].name, (DWORD) r1, LE(),
				(DWORD) r2);
			PRE();
			r1 = f(hw[i], WM_GETTEXTLENGTH, 0, 0);
			fprintf(g, "%s(own control, WM_GETTEXTLENGTH) -> %ld (%lu)\n", p[i].name, (long) r1, LE());
		}
	}
	combo_lines();
	{
		WNDPROC f = (WNDPROC) fn("Ctl3dDlgProc");
		if (f)
		{
			LRESULT r;
			PRE();
			r = f(dlg, WM_NULL, 0, 0);
			fprintf(g, "Ctl3dDlgProc(dialog, WM_NULL) -> %ld (%lu)\n", (long) r, LE());
			PRE();
			r = f(dlg, WM_GETTEXTLENGTH, 0, 0);
			fprintf(g, "Ctl3dDlgProc(dialog, WM_GETTEXTLENGTH) -> %ld (%lu)\n", (long) r, LE());
		}
		f = (WNDPROC) fn("Ctl3dDlgFramePaint");
		if (f)
		{
			LRESULT r;
			PRE();
			r = f(dlg, WM_GETTEXTLENGTH, 0, 0);
			fprintf(g, "Ctl3dDlgFramePaint(dialog, WM_GETTEXTLENGTH) -> %ld (%lu)\n", (long) r, LE());
		}
	}
}

static INT_PTR CALLBACK dlgproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return FALSE;
}

/* a dialog template in memory: the dialog and its five controls */
static WORD* align4(WORD* p)
{
	return (WORD*) (((ULONG_PTR) p + 3) & ~3);
}

static WORD* item(WORD* p, DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls, const char* text)
{
	DLGITEMTEMPLATE* t = (DLGITEMTEMPLATE*) align4(p);
	t->style = style | WS_CHILD | WS_VISIBLE;
	t->dwExtendedStyle = 0;
	t->x = x; t->y = y; t->cx = cx; t->cy = cy; t->id = id;
	p = (WORD*) (t + 1);
	*p++ = 0xffff;
	*p++ = cls;
	p += MultiByteToWideChar(CP_ACP, 0, text, -1, (LPWSTR) p, 32);
	*p++ = 0;
	return p;
}

static HWND make_dialog(void)
{
	static DWORD buf[512];
	DLGTEMPLATE* t = (DLGTEMPLATE*) buf;
	WORD* p;
	memset(buf, 0, sizeof(buf));
	t->style = WS_POPUP | WS_CAPTION | DS_MODALFRAME;
	t->cdit = 5;
	t->cx = 200; t->cy = 120;
	p = (WORD*) (t + 1);
	*p++ = 0; *p++ = 0;
	p += MultiByteToWideChar(CP_ACP, 0, "k98c3d", -1, (LPWSTR) p, 32);
	p = item(p, ES_AUTOHSCROLL | WS_BORDER, 5, 5, 80, 12, 101, 0x81, "edit");
	p = item(p, BS_PUSHBUTTON, 5, 20, 50, 14, 102, 0x80, "button");
	p = item(p, LBS_NOTIFY | WS_BORDER, 5, 40, 80, 40, 103, 0x83, "");
	p = item(p, CBS_DROPDOWNLIST, 100, 5, 80, 60, 104, 0x85, "");
	p = item(p, SS_LEFT, 100, 40, 80, 12, 105, 0x82, "static");
	return CreateDialogIndirectParamA(GetModuleHandleA(NULL), t, NULL, dlgproc, 0);
}

int main(void)
{
	char log[MAX_PATH], *s, path[MAX_PATH];
	HINSTANCE self = GetModuleHandleA(NULL);
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98c3d.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98c3d version %08lx\n", GetVersion());
	c3d = LoadLibraryA("CTL3D32.DLL");
	fprintf(g, "LoadLibrary(CTL3D32.DLL) -> %s\n", c3d ? "loaded" : "NULL");
	if (!c3d)
	{
		/* round 7: the COMBOBOX lines without CTL3D32 (new lines; the CTL3D32 lines are not reached) */
		dlg = make_dialog();
		combo = GetDlgItem(dlg, 104);
		fprintf(g, "[nc3d] dialog %s, combo %d\n", dlg ? "created" : "NULL", !!combo);
		if (dlg && combo)
			combo_lines();
		if (dlg)
			DestroyWindow(dlg);
		fclose(g);
		return 2;
	}
	GetModuleFileNameA(c3d, path, MAX_PATH);
	fprintf(g, "info: %s\n", path);
	dlg = make_dialog();
	edit = GetDlgItem(dlg, 101); btn = GetDlgItem(dlg, 102); list = GetDlgItem(dlg, 103);
	combo = GetDlgItem(dlg, 104); stat = GetDlgItem(dlg, 105);
	fprintf(g, "dialog %s, controls %d%d%d%d%d\n", dlg ? "created" : "NULL", !!edit, !!btn, !!list, !!combo, !!stat);

	fprintf(g, "[before Ctl3dRegister]\n");
	{
		DWORD v = call("Ctl3dGetVer", 0, 0, 0, 0, 0, "");
		fprintf(g, "  version word %04lx\n", v & 0xffff);
	}
	call("Ctl3dEnabled", 0, 0, 0, 0, 0, "");
	call("Ctl3dIsAutoSubclass", 0, 0, 0, 0, 0, "");
	call("Ctl3dSubclassCtl", 1, (DWORD) edit, 0, 0, 0, "edit");
	controls("before");

	fprintf(g, "[register]\n");
	call("Ctl3dRegister", 1, (DWORD) self, 0, 0, 0, "program");
	call("Ctl3dEnabled", 0, 0, 0, 0, 0, "");
	call("Ctl3dRegister", 1, (DWORD) self, 0, 0, 0, "program, again");
	call("Ctl3dAutoSubclass", 1, (DWORD) self, 0, 0, 0, "program");
	call("Ctl3dIsAutoSubclass", 0, 0, 0, 0, 0, "");
	call("Ctl3dAutoSubclassEx", 2, (DWORD) self, 0, 0, 0, "program, 0");
	call("Ctl3dEnabled", 0, 0, 0, 0, 0, "");
	{
		DWORD v = call("Ctl3dSetStyle", 3, (DWORD) self, 0, 0, 0, "program, NULL, 0");
		fprintf(g, "  low word %04lx\n", v & 0xffff);
	}

	fprintf(g, "[subclass]\n");
	call("Ctl3dSubclassDlg", 2, (DWORD) dlg, 0xffff, 0, 0, "dialog, CTL3D_ALL");
	controls("SubclassDlg");
	call("Ctl3dSubclassDlgEx", 2, (DWORD) dlg, 0xffff, 0, 0, "dialog, CTL3D_ALL");
	controls("SubclassDlgEx");
	call("Ctl3dSubclassCtl", 1, (DWORD) edit, 0, 0, 0, "edit");
	call("Ctl3dSubclassCtlEx", 2, (DWORD) list, 2, 0, 0, "list, 2");
	call("Ctl3dSubclassCtl", 1, (DWORD) btn, 0, 0, 0, "button");
	call("Ctl3dSubclassCtl", 1, (DWORD) combo, 0, 0, 0, "combo");
	call("Ctl3dSubclassCtlEx", 2, (DWORD) btn, 0, 0, 0, "button, 0");
	call("Ctl3dSubclassCtl", 1, (DWORD) dlg, 0, 0, 0, "dialog");
	call("Ctl3dSubclassCtl", 1, 0, 0, 0, 0, "NULL");
	call("Ctl3dSubclassCtl", 1, 0x1234, 0, 0, 0, "not a window");
	controls("SubclassCtl");
	call("Ctl3dUnsubclassCtl", 1, (DWORD) edit, 0, 0, 0, "edit");
	call("Ctl3dUnsubclassCtl", 1, (DWORD) btn, 0, 0, 0, "button");
	call("Ctl3dUnsubclassCtl", 1, 0, 0, 0, 0, "NULL");
	controls("UnsubclassCtl");

	fprintf(g, "subclassed edit: WM_GETDLGCODE %08lx WM_GETTEXTLENGTH %ld; list WM_GETDLGCODE %08lx; static WM_GETTEXTLENGTH %ld\n",
		(DWORD) SendMessageA(edit, WM_GETDLGCODE, 0, 0), (long) SendMessageA(edit, WM_GETTEXTLENGTH, 0, 0),
		(DWORD) SendMessageA(list, WM_GETDLGCODE, 0, 0), (long) SendMessageA(stat, WM_GETTEXTLENGTH, 0, 0));

	fprintf(g, "[subclass a new dialog with single kinds]\n");
	{
		static const DWORD bits[] = { 1, 2, 4, 8, 16, 32, 0 };
		HWND keep = dlg;
		int i;
		for (i = 0 ; i < 7 ; i++)
		{
			char what[32];
			dlg = make_dialog();
			edit = GetDlgItem(dlg, 101); btn = GetDlgItem(dlg, 102); list = GetDlgItem(dlg, 103);
			combo = GetDlgItem(dlg, 104); stat = GetDlgItem(dlg, 105);
			sprintf(what, "new dialog, %#lx", bits[i]);
			call("Ctl3dSubclassDlg", 2, (DWORD) dlg, bits[i], 0, 0, what);
			controls(what);
			DestroyWindow(dlg);
		}
		dlg = keep;
		edit = GetDlgItem(dlg, 101); btn = GetDlgItem(dlg, 102); list = GetDlgItem(dlg, 103);
		combo = GetDlgItem(dlg, 104); stat = GetDlgItem(dlg, 105);
	}

	fprintf(g, "[colours]\n");
	ctlcolor();
	call("Ctl3dColorChange", 0, 0, 0, 0, 0, "");
	call("Ctl3dWinIniChange", 0, 0, 0, 0, 0, "");
	wndprocs();

	fprintf(g, "[a dialog created while auto-subclassing]\n");
	DestroyWindow(dlg);
	dlg = make_dialog();
	edit = GetDlgItem(dlg, 101); btn = GetDlgItem(dlg, 102); list = GetDlgItem(dlg, 103);
	combo = GetDlgItem(dlg, 104); stat = GetDlgItem(dlg, 105);
	controls("auto");
	ctlcolor();

	fprintf(g, "[unregister]\n");
	call("Ctl3dUnAutoSubclass", 0, 0, 0, 0, 0, "");
	call("Ctl3dIsAutoSubclass", 0, 0, 0, 0, 0, "");
	call("Ctl3dUnregister", 1, (DWORD) self, 0, 0, 0, "program");
	call("Ctl3dUnregister", 1, (DWORD) self, 0, 0, 0, "program, again");
	call("Ctl3dEnabled", 0, 0, 0, 0, 0, "");
	DestroyWindow(dlg);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
