/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  CTL3D32.DLL for Windows 95. Windows 98 SE installs CTL3D32 2.31 in SYSTEM; Windows 95, also with Microsoft's
 *  updates, has only the 16-bit CTL3DV2.DLL, so an old Win32 program that imports CTL3D32 without shipping it does
 *  not load (inventory item CTL3D32). KernelEx 95 serves this DLL to the programs it runs while the system has no
 *  CTL3D32.DLL (KnownDLLs95); a program's own copy in its folder still wins.
 *
 *  On Windows 4.x the system draws 3D controls itself. What CTL3D32 2.31 does there was measured by calling
 *  Windows 98 SE's CTL3D32.DLL (from SYSTEM, wine reporting Windows 98 so the DLL takes its 4.x path) as a black box
 *  with verify/k98c3d.c; this code answers the same (no Microsoft code was looked at):
 *    - Ctl3dGetVer 0231h; Ctl3dRegister and Ctl3dUnregister count (TRUE; Ctl3dEnabled is TRUE while the count is
 *      above 0); Ctl3dAutoSubclass(Ex) TRUE while registered and counted, Ctl3dIsAutoSubclass while the count is
 *      above 0, Ctl3dUnAutoSubclass TRUE; dialogs created while auto-subclassing are left as they are.
 *    - Ctl3dSubclassDlg(grbit): only edits (CTL3D_EDITS), list boxes (CTL3D_LISTBOXES) and static text
 *      (CTL3D_STATICTEXTS) are subclassed, never buttons and combo boxes; Ctl3dSubclassDlgEx also subclasses the
 *      dialog. Ctl3dSubclassCtl: FALSE for a control already subclassed, a button, a combo box, a dialog, or while
 *      not registered; Ctl3dSubclassCtlEx with CTL3D_BUTTON_CTL answers TRUE and changes nothing.
 *      Ctl3dUnsubclassCtl always TRUE. Each subclassed window carries one property.
 *    - the subclass procedures, *WndProc3d, Ctl3dDlgProc and Ctl3dDlgFramePaint give every message to the window's
 *      own procedure (the class procedure, DefWindowProc for the last two) - their answers are the class's.
 *    - Ctl3dCtlColorEx: for WM_CTLCOLORBTN, WM_CTLCOLORSTATIC and WM_CTLCOLORDLG a solid brush of COLOR_BTNFACE
 *      (not the system brush), with the DC's background colour set to COLOR_BTNFACE and the text colour to
 *      COLOR_BTNTEXT; NULL for the others. Ctl3dCtlColor always NULL. Ctl3dColorChange TRUE, Ctl3dSetStyle 0.
 *  Reasoned, not measured: the answers before Ctl3dRegister other than those the probe logs (Ctl3dSubclassDlg,
 *  Ctl3dAutoSubclass and Ctl3dCtlColorEx refuse here); static frames (SS_*FRAME, SS_ETCHED*) go with
 *  CTL3D_STATICFRAMES; only direct children of the dialog are looked at. Not done: 98 SE's CTL3D32 refuses to work
 *  from any folder but SYSTEM or WINDOWS ("has not been correctly installed" message box) - this copy lives in the
 *  KernelEx folder and works from there. Whatever 2.31 draws itself on 4.x is not drawn here (Windows draws the
 *  controls in 3D).
 */
#include "../aux95.h"

static LONG reg_count, auto_count;
static HBRUSH face_brush;
static const char prop_name[] = "KernelEx.Ctl3d";

#define CTL3D_BUTTONS      0x0001
#define CTL3D_LISTBOXES    0x0002
#define CTL3D_EDITS        0x0004
#define CTL3D_COMBOS       0x0008
#define CTL3D_STATICTEXTS  0x0010
#define CTL3D_STATICFRAMES 0x0020

enum { K_NONE, K_BUTTON, K_LISTBOX, K_EDIT, K_COMBO, K_STATICTEXT, K_STATICFRAME };

/* the kind of control h is (GetClassName leaves the system's last error for a handle that is not a window, as 98's
 * CTL3D32 does) */
static int kind_of(HWND h)
{
	char cls[16];
	LONG st;
	if (!GetClassNameA(h, cls, sizeof(cls)))
		return K_NONE;
	if (!lstrcmpiA(cls, "Button"))
		return K_BUTTON;
	if (!lstrcmpiA(cls, "ListBox"))
		return K_LISTBOX;
	if (!lstrcmpiA(cls, "Edit"))
		return K_EDIT;
	if (!lstrcmpiA(cls, "ComboBox"))
		return K_COMBO;
	if (!lstrcmpiA(cls, "Static"))
	{
		st = GetWindowLongA(h, GWL_STYLE) & 0x1f;   /* SS_TYPEMASK */
		return (st >= SS_BLACKFRAME && st <= SS_WHITEFRAME) || (st >= SS_ETCHEDHORZ && st <= SS_ETCHEDFRAME)
			? K_STATICFRAME : K_STATICTEXT;
	}
	return K_NONE;
}

static WNDPROC class_proc(const char* cls)
{
	WNDCLASSA wc;
	return GetClassInfoA(NULL, cls, &wc) ? wc.lpfnWndProc : NULL;
}

/* a subclassed window: the property holds the procedure it had */
static LRESULT CALLBACK subclass_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	WNDPROC old = (WNDPROC) GetPropA(h, prop_name);
	if (!old)
		return DefWindowProcA(h, msg, wp, lp);
	if (msg == WM_NCDESTROY)
	{
		RemovePropA(h, prop_name);
		SetWindowLongA(h, GWL_WNDPROC, (LONG) old);
	}
	return CallWindowProcA(old, h, msg, wp, lp);
}

static BOOL subclass(HWND h)
{
	WNDPROC old;
	if (GetPropA(h, prop_name))
		return FALSE;
	old = (WNDPROC) GetWindowLongA(h, GWL_WNDPROC);
	if (!old || !SetPropA(h, prop_name, (HANDLE) old))
		return FALSE;
	if (!SetWindowLongA(h, GWL_WNDPROC, (LONG) subclass_proc))
	{
		RemovePropA(h, prop_name);
		return FALSE;
	}
	return TRUE;
}

static BOOL unsubclass(HWND h)
{
	WNDPROC old = (WNDPROC) GetPropA(h, prop_name);
	if (!old)
		return FALSE;
	if ((WNDPROC) GetWindowLongA(h, GWL_WNDPROC) == subclass_proc)   /* else someone subclassed on top: stay */
	{
		SetWindowLongA(h, GWL_WNDPROC, (LONG) old);
		RemovePropA(h, prop_name);
	}
	return TRUE;
}

static void make_brush(void)
{
	if (face_brush)
		DeleteObject(face_brush);
	face_brush = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
}

X95 WORD WINAPI x95_Ctl3dGetVer(void)
{
	return 0x0231;
}

X95 BOOL WINAPI x95_Ctl3dEnabled(void)
{
	return reg_count > 0;
}

/* Measured on Windows 98 SE (verify/k98c3d.c): the first Ctl3dRegister leaves last error 203
 * (ERROR_ENVVAR_NOT_FOUND), a second one leaves it alone. 98's CTL3D32 imports GetEnvironmentVariableA and carries
 * the name "Ctl3d_RunAlways" (the documented switch that lets CTL3D32 run from any folder): this one looks it up the
 * same way when a registration starts, so the last error is 98's - 203 while the variable is not set. Reasoned:
 * that it happens each time the count goes from 0 to 1 (98 SE was measured only on the first one). */
X95 BOOL WINAPI x95_Ctl3dRegister(HANDLE inst)
{
	if (reg_count == 0)
	{
		char v[8];
		/* 203 set here, not left to Windows 95's GetEnvironmentVariableA (whether 95's sets it was not measured) */
		if (!GetEnvironmentVariableA("Ctl3d_RunAlways", v, sizeof(v)))
			SetLastError(ERROR_ENVVAR_NOT_FOUND);
	}
	if (reg_count++ == 0 || !face_brush)
		make_brush();
	return TRUE;
}

X95 BOOL WINAPI x95_Ctl3dUnregister(HANDLE inst)
{
	if (reg_count > 0 && --reg_count == 0)
	{
		auto_count = 0;
		if (face_brush)
			DeleteObject(face_brush);
		face_brush = NULL;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_Ctl3dAutoSubclassEx(HANDLE inst, DWORD flags)
{
	if (reg_count <= 0)
		return FALSE;
	auto_count++;
	return TRUE;
}

X95 BOOL WINAPI x95_Ctl3dAutoSubclass(HANDLE inst)
{
	return x95_Ctl3dAutoSubclassEx(inst, 0);
}

X95 BOOL WINAPI x95_Ctl3dIsAutoSubclass(void)
{
	return auto_count > 0;
}

X95 BOOL WINAPI x95_Ctl3dUnAutoSubclass(void)
{
	if (auto_count > 0)
		auto_count--;
	return TRUE;
}

static BOOL subclass_dialog(HWND dlg, DWORD grbit, BOOL self)
{
	HWND c;
	if (reg_count <= 0 || !IsWindow(dlg))
		return FALSE;
	for (c = GetWindow(dlg, GW_CHILD) ; c ; c = GetWindow(c, GW_HWNDNEXT))
		switch (kind_of(c))
		{
		case K_LISTBOX: if (grbit & CTL3D_LISTBOXES) subclass(c); break;
		case K_EDIT: if (grbit & CTL3D_EDITS) subclass(c); break;
		case K_STATICTEXT: if (grbit & CTL3D_STATICTEXTS) subclass(c); break;
		case K_STATICFRAME: if (grbit & CTL3D_STATICFRAMES) subclass(c); break;
		}
	if (self)
		subclass(dlg);
	return TRUE;
}

X95 BOOL WINAPI x95_Ctl3dSubclassDlg(HWND dlg, WORD grbit)
{
	return subclass_dialog(dlg, grbit, FALSE);
}

X95 BOOL WINAPI x95_Ctl3dSubclassDlgEx(HWND dlg, DWORD grbit)
{
	return subclass_dialog(dlg, grbit, TRUE);
}

X95 BOOL WINAPI x95_Ctl3dSubclassCtl(HWND h)
{
	int k = kind_of(h);
	if (reg_count <= 0 || GetPropA(h, prop_name))
		return FALSE;
	if (k == K_LISTBOX || k == K_EDIT || k == K_STATICTEXT || k == K_STATICFRAME)
		return subclass(h);
	return FALSE;
}

/* ct: CTL3D_BUTTON_CTL 0, LISTBOX 1, EDIT 2, COMBO 3, STATICTEXT 4, STATICFRAME 5 */
X95 BOOL WINAPI x95_Ctl3dSubclassCtlEx(HWND h, int ct)
{
	if (reg_count <= 0 || !IsWindow(h) || GetPropA(h, prop_name))
		return FALSE;
	switch (ct)
	{
	case 0:
	case 3:
		return TRUE;   /* buttons and combo boxes are left to Windows */
	case 1: case 2: case 4: case 5:
		return subclass(h);
	}
	return FALSE;
}

X95 BOOL WINAPI x95_Ctl3dUnsubclassCtl(HWND h)
{
	unsubclass(h);
	return TRUE;
}

X95 HBRUSH WINAPI x95_Ctl3dCtlColorEx(UINT wm, WPARAM wp, LPARAM lp)
{
	if (reg_count <= 0 || !face_brush)
		return NULL;
	if (wm != WM_CTLCOLORBTN && wm != WM_CTLCOLORSTATIC && wm != WM_CTLCOLORDLG)
		return NULL;
	SetBkColor((HDC) wp, GetSysColor(COLOR_BTNFACE));
	SetTextColor((HDC) wp, GetSysColor(COLOR_BTNTEXT));
	return face_brush;
}

X95 HBRUSH WINAPI x95_Ctl3dCtlColor(HDC dc, LONG hwnd)
{
	return NULL;
}

X95 BOOL WINAPI x95_Ctl3dColorChange(void)
{
	if (reg_count > 0)
		make_brush();
	return TRUE;
}

X95 void WINAPI x95_Ctl3dWinIniChange(void)
{
}

X95 WORD WINAPI x95_Ctl3dSetStyle(HANDLE inst, LPSTR name, WORD style)
{
	return 0;
}

static LRESULT forward(HWND h, UINT msg, WPARAM wp, LPARAM lp, const char* cls)
{
	WNDPROC old = (WNDPROC) GetPropA(h, prop_name), p;
	if (old)
		return CallWindowProcA(old, h, msg, wp, lp);
	if (cls && (p = class_proc(cls)) != NULL)
		return CallWindowProcA(p, h, msg, wp, lp);
	return DefWindowProcA(h, msg, wp, lp);
}

X95 LRESULT WINAPI x95_BtnWndProc3d(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return forward(h, msg, wp, lp, "Button");
}

X95 LRESULT WINAPI x95_EditWndProc3d(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return forward(h, msg, wp, lp, "Edit");
}

X95 LRESULT WINAPI x95_ListWndProc3d(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return forward(h, msg, wp, lp, "ListBox");
}

X95 LRESULT WINAPI x95_ComboWndProc3d(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	/* 98 SE's ComboWndProc3d leaves the last error untouched for WM_GETTEXTLENGTH on a drop-down list; 95's
	 * COMBOBOX procedure sets it to 0 there (k98c3d: the list/static/edit procedures, reached the same way, leave
	 * it alone on 95 too) */
	if (msg == WM_GETTEXTLENGTH)
	{
		DWORD e = GetLastError();
		LRESULT r = forward(h, msg, wp, lp, "ComboBox");
		SetLastError(e);
		return r;
	}
	return forward(h, msg, wp, lp, "ComboBox");
}

X95 LRESULT WINAPI x95_StaticWndProc3d(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return forward(h, msg, wp, lp, "Static");
}

X95 LRESULT WINAPI x95_Ctl3dDlgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return forward(h, msg, wp, lp, NULL);
}

X95 LONG WINAPI x95_Ctl3dDlgFramePaint(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return forward(h, msg, wp, lp, NULL);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(inst);
	else if (reason == DLL_PROCESS_DETACH && face_brush)
		DeleteObject(face_brush);
	return TRUE;
}
