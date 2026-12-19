/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  ICMUI SetupColorMatchingA/W for Windows 95 (see k95.h; inventory item ICM2). Windows 98 SE's ICMUI.DLL 5.00
 *  exports them (Image Color Management 2.0); Windows 95's ICMUI.DLL 4.00 (ICM 1.0) has only DllGetClassObject and
 *  DllCanUnloadNow, so a program importing SetupColorMatching did not load. This is KernelEx's own dialog, written
 *  from Microsoft's public documentation of SetupColorMatching and COLORMATCHSETUP: colour management on/off, the
 *  monitor and printer profiles, the rendering intent, proofing with an emulated device profile and its intent;
 *  CMS_SETRENDERINTENT/SETPROOFINTENT/SETMONITORPROFILE/SETPRINTERPROFILE/SETTARGETPROFILE give the first values,
 *  CMS_DISABLEINTENT/CMS_DISABLERENDERINTENT grey the intents, CMS_USEHOOK passes every message to lpfnHook first
 *  (WM_INITDIALOG with the structure), CMS_USEAPPLYCALLBACK adds an Apply button. OK writes the choice back
 *  (a buffer too small sets CMS_MONITOROVERFLOW/PRINTEROVERFLOW/TARGETOVERFLOW and fails with
 *  ERROR_INSUFFICIENT_BUFFER); Cancel returns FALSE with the last error 0. The profiles are the installed ones
 *  (MSCMS EnumColorProfiles: Windows 98 SE's MSCMS.DLL or KernelEx's aux95 one); the monitor's and printer's
 *  first associated profile is the default, else the standard sRGB profile for the monitor.
 *  The layout and texts are KernelEx's own; Windows 98 SE's dialog looks different. Not measured against 98 SE.
 */

#include "k95.h"
#include <string.h>
#include <icm.h>

#define ID_ENABLE  100
#define ID_MONITOR 101
#define ID_PRINTER 102
#define ID_INTENT  103
#define ID_PROOF   104
#define ID_TARGET  105
#define ID_PINTENT 106
#define ID_APPLY   107

typedef BOOL (WINAPI* ENUMPROFILES)(PCSTR, PENUMTYPEA, PBYTE, PDWORD, PDWORD);
typedef BOOL (WINAPI* STDPROFILE)(PCSTR, DWORD, PSTR, PDWORD);

/* the dialog's state (on the caller's stack: kexbases' statics are shared by all processes) */
typedef struct
{
	COLORMATCHSETUPA a;                      /* the A view of the caller's structure */
	void* caller;                            /* the caller's structure (A or W) */
	BOOL wide;
	ENUMPROFILES enum_profiles;
	STDPROFILE std_profile;
	char monitor[MAX_PATH], printer[MAX_PATH], target[MAX_PATH];
	DWORD result;                            /* 0 cancelled, 1 OK, 2 overflow */
} CMSTATE;

static const char* const intent_names[4] = { "Perceptual", "Relative colorimetric", "Saturation",
	"Absolute colorimetric" };

/******************************** the dialog template ********************************/

typedef struct { WORD* p; } TPL;

static void t_word(TPL* t, WORD w) { *t->p++ = w; }
static void t_str(TPL* t, const char* s)
{
	do
		*t->p++ = (WORD) (BYTE) *s;
	while (*s++);
}
static void t_align(TPL* t) { if ((DWORD) t->p & 2) t->p++; }

static void t_item(TPL* t, DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls, const char* text)
{
	DLGITEMTEMPLATE* it;
	t_align(t);
	it = (DLGITEMTEMPLATE*) t->p;
	it->style = style | WS_CHILD | WS_VISIBLE;
	it->dwExtendedStyle = 0;
	it->x = x; it->y = y; it->cx = cx; it->cy = cy; it->id = id;
	t->p = (WORD*) (it + 1);
	t_word(t, 0xffff);
	t_word(t, cls);
	t_str(t, text);
	t_word(t, 0);
}

static void build_template(WORD* buf, BOOL apply)
{
	TPL t;
	DLGTEMPLATE* d = (DLGTEMPLATE*) buf;
	d->style = DS_MODALFRAME | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU;
	d->dwExtendedStyle = 0;
	d->cdit = apply ? 16 : 15;
	d->x = 0; d->y = 0; d->cx = 262; d->cy = 168;
	t.p = (WORD*) (d + 1);
	t_word(&t, 0);                           /* no menu */
	t_word(&t, 0);                           /* the dialog class */
	t_str(&t, "Color Management");
	t_word(&t, 8);
	t_str(&t, "MS Sans Serif");
	t_item(&t, BS_AUTOCHECKBOX | WS_TABSTOP, 7, 7, 200, 10, ID_ENABLE, 0x80, "&Enable color management");
	t_item(&t, SS_LEFT, 7, 25, 90, 8, 0xffff, 0x82, "&Monitor profile:");
	t_item(&t, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 23, 155, 100, ID_MONITOR, 0x85, "");
	t_item(&t, SS_LEFT, 7, 43, 90, 8, 0xffff, 0x82, "P&rinter profile:");
	t_item(&t, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 41, 155, 100, ID_PRINTER, 0x85, "");
	t_item(&t, SS_LEFT, 7, 61, 90, 8, 0xffff, 0x82, "Rendering &intent:");
	t_item(&t, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 59, 155, 80, ID_INTENT, 0x85, "");
	t_item(&t, BS_AUTOCHECKBOX | WS_TABSTOP, 7, 81, 200, 10, ID_PROOF, 0x80, "Enable &proofing");
	t_item(&t, SS_LEFT, 7, 99, 90, 8, 0xffff, 0x82, "E&mulated device:");
	t_item(&t, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 97, 155, 100, ID_TARGET, 0x85, "");
	t_item(&t, SS_LEFT, 7, 117, 90, 8, 0xffff, 0x82, "Pr&oofing intent:");
	t_item(&t, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 115, 155, 80, ID_PINTENT, 0x85, "");
	t_item(&t, SS_ETCHEDHORZ, 7, 138, 248, 1, 0xffff, 0x82, "");
	t_item(&t, BS_DEFPUSHBUTTON | WS_TABSTOP, apply ? 93 : 149, 147, 50, 14, IDOK, 0x80, "OK");
	t_item(&t, BS_PUSHBUTTON | WS_TABSTOP, apply ? 149 : 205, 147, 50, 14, IDCANCEL, 0x80, "Cancel");
	if (apply)
		t_item(&t, BS_PUSHBUTTON | WS_TABSTOP, 205, 147, 50, 14, ID_APPLY, 0x80, "&Apply");
}

/******************************** the lists ********************************/

/* the installed profiles of a class (0: every class) into a combo box */
static void fill(CMSTATE* s, HWND cb, DWORD cls)
{
	ENUMTYPEA e;
	DWORD size = 0, n = 0;
	BYTE* b;
	char* p;
	memset(&e, 0, sizeof(e));
	e.dwSize = sizeof(e);
	e.dwVersion = ENUM_TYPE_VERSION;
	if (cls)
	{
		e.dwFields = ET_CLASS;
		e.dwClass = cls;
	}
	s->enum_profiles(NULL, &e, NULL, &size, &n);
	if (!size || !(b = (BYTE*) HeapAlloc(GetProcessHeap(), 0, size)))
		return;
	if (s->enum_profiles(NULL, &e, b, &size, &n))
		for (p = (char*) b ; *p ; p += strlen(p) + 1)
			SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM) p);
	HeapFree(GetProcessHeap(), 0, b);
}

/* the first profile associated with a device */
static BOOL first_of_device(CMSTATE* s, const char* device, char* out)
{
	ENUMTYPEA e;
	DWORD size = 0, n = 0;
	BYTE* b;
	BOOL ok = FALSE;
	if (!device || !*device)
		return FALSE;
	memset(&e, 0, sizeof(e));
	e.dwSize = sizeof(e);
	e.dwVersion = ENUM_TYPE_VERSION;
	e.dwFields = ET_DEVICENAME;
	e.pDeviceName = device;
	s->enum_profiles(NULL, &e, NULL, &size, &n);
	if (!n || !size || !(b = (BYTE*) HeapAlloc(GetProcessHeap(), 0, size)))
		return FALSE;
	if (s->enum_profiles(NULL, &e, b, &size, &n) && *b && strlen((char*) b) < MAX_PATH)
	{
		strcpy(out, (char*) b);
		ok = TRUE;
	}
	HeapFree(GetProcessHeap(), 0, b);
	return ok;
}

static void select_name(HWND cb, const char* name)
{
	int i = name && *name ? (int) SendMessageA(cb, CB_FINDSTRINGEXACT, (WPARAM) -1, (LPARAM) name) : CB_ERR;
	if (i == CB_ERR && name && *name)
		i = (int) SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM) name);
	SendMessageA(cb, CB_SETCURSEL, i == CB_ERR ? 0 : i, 0);
}

static void get_name(HWND cb, char* out)
{
	int i = (int) SendMessageA(cb, CB_GETCURSEL, 0, 0);
	out[0] = 0;
	if (i != CB_ERR && SendMessageA(cb, CB_GETLBTEXTLEN, i, 0) < MAX_PATH)
		SendMessageA(cb, CB_GETLBTEXT, i, (LPARAM) out);
}

/* the dialog's choice into the caller's structure; FALSE when a buffer is too small */
static BOOL write_back(CMSTATE* s, HWND dlg)
{
	COLORMATCHSETUPA* a = &s->a;
	BOOL ok = TRUE;
	DWORD i;
	struct { char* name; void* buf; DWORD cc; DWORD overflow; } o[3];
	get_name(GetDlgItem(dlg, ID_MONITOR), s->monitor);
	get_name(GetDlgItem(dlg, ID_PRINTER), s->printer);
	get_name(GetDlgItem(dlg, ID_TARGET), s->target);
	a->dwFlags &= ~(CMS_DISABLEICM | CMS_ENABLEPROOFING | CMS_MONITOROVERFLOW | CMS_PRINTEROVERFLOW | CMS_TARGETOVERFLOW);
	if (IsDlgButtonChecked(dlg, ID_ENABLE) != BST_CHECKED)
		a->dwFlags |= CMS_DISABLEICM;
	if (IsDlgButtonChecked(dlg, ID_PROOF) == BST_CHECKED)
		a->dwFlags |= CMS_ENABLEPROOFING;
	if ((i = (DWORD) SendDlgItemMessageA(dlg, ID_INTENT, CB_GETCURSEL, 0, 0)) < 4)
		a->dwRenderIntent = i;
	if ((i = (DWORD) SendDlgItemMessageA(dlg, ID_PINTENT, CB_GETCURSEL, 0, 0)) < 4)
		a->dwProofingIntent = i;
	if (s->wide)
	{
		COLORMATCHSETUPW* w = (COLORMATCHSETUPW*) s->caller;
		o[0].buf = w->pMonitorProfile; o[0].cc = w->ccMonitorProfile;
		o[1].buf = w->pPrinterProfile; o[1].cc = w->ccPrinterProfile;
		o[2].buf = w->pTargetProfile; o[2].cc = w->ccTargetProfile;
	}
	else
	{
		o[0].buf = a->pMonitorProfile; o[0].cc = a->ccMonitorProfile;
		o[1].buf = a->pPrinterProfile; o[1].cc = a->ccPrinterProfile;
		o[2].buf = a->pTargetProfile; o[2].cc = a->ccTargetProfile;
	}
	o[0].name = s->monitor; o[0].overflow = CMS_MONITOROVERFLOW;
	o[1].name = s->printer; o[1].overflow = CMS_PRINTEROVERFLOW;
	o[2].name = s->target; o[2].overflow = CMS_TARGETOVERFLOW;
	for (i = 0 ; i < 3 ; i++)
	{
		DWORD need = s->wide ? (DWORD) MultiByteToWideChar(CP_ACP, 0, o[i].name, -1, NULL, 0) : strlen(o[i].name) + 1;
		if (!o[i].buf)
			continue;
		if (need > o[i].cc)
		{
			a->dwFlags |= o[i].overflow;
			ok = FALSE;
		}
		else if (s->wide)
			MultiByteToWideChar(CP_ACP, 0, o[i].name, -1, (LPWSTR) o[i].buf, o[i].cc);
		else
			strcpy((char*) o[i].buf, o[i].name);
	}
	/* the structure's flags and intents */
	if (s->wide)
	{
		COLORMATCHSETUPW* w = (COLORMATCHSETUPW*) s->caller;
		w->dwFlags = a->dwFlags;
		w->dwRenderIntent = a->dwRenderIntent;
		w->dwProofingIntent = a->dwProofingIntent;
	}
	else
	{
		COLORMATCHSETUPA* c = (COLORMATCHSETUPA*) s->caller;
		c->dwFlags = a->dwFlags;
		c->dwRenderIntent = a->dwRenderIntent;
		c->dwProofingIntent = a->dwProofingIntent;
	}
	return ok;
}

static void enable_controls(HWND dlg, const COLORMATCHSETUPA* a)
{
	BOOL on = IsDlgButtonChecked(dlg, ID_ENABLE) == BST_CHECKED;
	BOOL proof = on && IsDlgButtonChecked(dlg, ID_PROOF) == BST_CHECKED;
	EnableWindow(GetDlgItem(dlg, ID_MONITOR), on);
	EnableWindow(GetDlgItem(dlg, ID_PRINTER), on && a->pPrinterName);
	EnableWindow(GetDlgItem(dlg, ID_INTENT), on && !(a->dwFlags & (CMS_DISABLEINTENT | CMS_DISABLERENDERINTENT)));
	EnableWindow(GetDlgItem(dlg, ID_PROOF), on);
	EnableWindow(GetDlgItem(dlg, ID_TARGET), proof);
	EnableWindow(GetDlgItem(dlg, ID_PINTENT), proof && !(a->dwFlags & CMS_DISABLEINTENT));
}

static void init_dialog(HWND dlg, CMSTATE* s)
{
	COLORMATCHSETUPA* a = &s->a;
	DWORD i, n;
	if (a->pSourceName && *a->pSourceName)
	{
		char t[300];
		lstrcpynA(t, a->pSourceName, 200);
		lstrcatA(t, " - Color Management");
		SetWindowTextA(dlg, t);
	}
	fill(s, GetDlgItem(dlg, ID_MONITOR), CLASS_MONITOR);
	fill(s, GetDlgItem(dlg, ID_PRINTER), CLASS_PRINTER);
	fill(s, GetDlgItem(dlg, ID_TARGET), 0);
	for (i = 0 ; i < 4 ; i++)
	{
		SendDlgItemMessageA(dlg, ID_INTENT, CB_ADDSTRING, 0, (LPARAM) intent_names[i]);
		SendDlgItemMessageA(dlg, ID_PINTENT, CB_ADDSTRING, 0, (LPARAM) intent_names[i]);
	}
	/* the first values */
	if (!(a->dwFlags & CMS_SETMONITORPROFILE) || !a->pMonitorProfile)
	{
		if (!first_of_device(s, a->pDisplayName ? a->pDisplayName : "DISPLAY", s->monitor))
		{
			char path[MAX_PATH], *b;
			n = sizeof(path);
			if (s->std_profile && s->std_profile(NULL, LCS_sRGB, path, &n))
			{
				b = strrchr(path, '\\');
				strcpy(s->monitor, b ? b + 1 : path);
			}
		}
	}
	if (!(a->dwFlags & CMS_SETPRINTERPROFILE) || !a->pPrinterProfile)
		first_of_device(s, a->pPrinterName, s->printer);
	if (!(a->dwFlags & CMS_SETTARGETPROFILE) || !a->pTargetProfile)
		strcpy(s->target, s->printer);
	select_name(GetDlgItem(dlg, ID_MONITOR), s->monitor);
	select_name(GetDlgItem(dlg, ID_PRINTER), s->printer);
	select_name(GetDlgItem(dlg, ID_TARGET), s->target);
	SendDlgItemMessageA(dlg, ID_INTENT, CB_SETCURSEL, (a->dwFlags & CMS_SETRENDERINTENT) && a->dwRenderIntent < 4 ?
	                    a->dwRenderIntent : INTENT_PERCEPTUAL, 0);
	SendDlgItemMessageA(dlg, ID_PINTENT, CB_SETCURSEL, (a->dwFlags & CMS_SETPROOFINTENT) && a->dwProofingIntent < 4 ?
	                    a->dwProofingIntent : INTENT_ABSOLUTE_COLORIMETRIC, 0);
	CheckDlgButton(dlg, ID_ENABLE, a->dwFlags & CMS_DISABLEICM ? BST_UNCHECKED : BST_CHECKED);
	CheckDlgButton(dlg, ID_PROOF, a->dwFlags & CMS_ENABLEPROOFING ? BST_CHECKED : BST_UNCHECKED);
	enable_controls(dlg, a);
}

static INT_PTR CALLBACK cms_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
	CMSTATE* s = (CMSTATE*) GetWindowLongA(dlg, DWL_USER);
	if (msg == WM_INITDIALOG)
	{
		s = (CMSTATE*) lp;
		SetWindowLongA(dlg, DWL_USER, (LONG) s);
		init_dialog(dlg, s);
		if ((s->a.dwFlags & CMS_USEHOOK) && s->a.lpfnHook)
			return s->a.lpfnHook(dlg, msg, wp, (LPARAM) s->caller);
		return TRUE;
	}
	if (!s)
		return FALSE;
	if ((s->a.dwFlags & CMS_USEHOOK) && s->a.lpfnHook && s->a.lpfnHook(dlg, msg, wp, lp))
		return TRUE;
	if (msg != WM_COMMAND)
		return FALSE;
	switch (LOWORD(wp))
	{
	case ID_ENABLE:
	case ID_PROOF:
		enable_controls(dlg, &s->a);
		return TRUE;
	case IDOK:
		s->result = write_back(s, dlg) ? 1 : 2;
		EndDialog(dlg, IDOK);
		return TRUE;
	case IDCANCEL:
		s->result = 0;
		EndDialog(dlg, IDCANCEL);
		return TRUE;
	case ID_APPLY:
		if (write_back(s, dlg) && s->a.lpfnApplyCallback)
		{
			if (s->wide)
				((PCMSCALLBACKW) s->a.lpfnApplyCallback)((COLORMATCHSETUPW*) s->caller, s->a.lParamApplyCallback);
			else
				s->a.lpfnApplyCallback((COLORMATCHSETUPA*) s->caller, s->a.lParamApplyCallback);
		}
		return TRUE;
	}
	return FALSE;
}

static BOOL setup(CMSTATE* s)
{
	WORD tpl[1024];
	HMODULE ms;
	INT_PTR r;
	char* given[3];
	DWORD i;
	if (s->a.dwSize != sizeof(COLORMATCHSETUPA) || s->a.dwVersion < COLOR_MATCH_VERSION)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(ms = LoadLibraryA("MSCMS.DLL")))
		return FALSE;
	s->enum_profiles = (ENUMPROFILES) GetProcAddress(ms, "EnumColorProfilesA");
	s->std_profile = (STDPROFILE) GetProcAddress(ms, "GetStandardColorSpaceProfileA");
	if (!s->enum_profiles)
	{
		FreeLibrary(ms);
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	given[0] = s->monitor; given[1] = s->printer; given[2] = s->target;
	for (i = 0 ; i < 3 ; i++)
		given[i][0] = 0;
	if ((s->a.dwFlags & CMS_SETMONITORPROFILE) && s->a.pMonitorProfile)
		lstrcpynA(s->monitor, s->a.pMonitorProfile, MAX_PATH);
	if ((s->a.dwFlags & CMS_SETPRINTERPROFILE) && s->a.pPrinterProfile)
		lstrcpynA(s->printer, s->a.pPrinterProfile, MAX_PATH);
	if ((s->a.dwFlags & CMS_SETTARGETPROFILE) && s->a.pTargetProfile)
		lstrcpynA(s->target, s->a.pTargetProfile, MAX_PATH);
	build_template(tpl, (s->a.dwFlags & CMS_USEAPPLYCALLBACK) && s->a.lpfnApplyCallback);
	r = DialogBoxIndirectParamA(GetModuleHandleA(NULL), (LPCDLGTEMPLATEA) tpl, s->a.hwndOwner, cms_proc, (LPARAM) s);
	FreeLibrary(ms);
	if (r == -1)
		return FALSE;
	if (s->result == 1)
		return TRUE;
	SetLastError(s->result == 2 ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS);
	return FALSE;
}

K95API("ICMUI", BOOL, SetupColorMatchingA, 4, (PCOLORMATCHSETUPA cms))
{
	CMSTATE s;
	if (!cms || IsBadWritePtr(cms, sizeof(DWORD) * 3))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	memset(&s, 0, sizeof(s));
	memcpy(&s.a, cms, cms->dwSize == sizeof(s.a) ? sizeof(s.a) : sizeof(DWORD));
	s.caller = cms;
	return setup(&s);
}

/* the W structure's strings as A ones for the dialog; the answers go back into the W buffers. A profile buffer
 * is only read when its CMS_SET... flag says it holds a name (otherwise it is an output buffer that may hold
 * anything, without a terminating zero) */
static char* w2a(LPCWSTR w, char* buf)
{
	buf[0] = 0;
	if (!w)
		return NULL;
	if (!WideCharToMultiByte(CP_ACP, 0, w, -1, buf, MAX_PATH, NULL, NULL))
		buf[0] = 0;
	return buf;
}

static char* w2a_if(LPCWSTR w, char* buf, BOOL given)
{
	buf[0] = 0;
	if (!w)
		return NULL;
	return given ? w2a(w, buf) : buf;
}

K95API("ICMUI", BOOL, SetupColorMatchingW, 4, (PCOLORMATCHSETUPW cms))
{
	CMSTATE s;
	char src[MAX_PATH], disp[MAX_PATH], prn[MAX_PATH], mon[MAX_PATH], pr[MAX_PATH], tg[MAX_PATH];
	if (!cms || IsBadWritePtr(cms, sizeof(DWORD) * 3))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	memset(&s, 0, sizeof(s));
	if (cms->dwSize == sizeof(*cms))
	{
		s.a.dwSize = sizeof(s.a);
		s.a.dwVersion = cms->dwVersion;
		s.a.dwFlags = cms->dwFlags;
		s.a.hwndOwner = cms->hwndOwner;
		s.a.pSourceName = w2a(cms->pSourceName, src);
		s.a.pDisplayName = w2a(cms->pDisplayName, disp);
		s.a.pPrinterName = w2a(cms->pPrinterName, prn);
		s.a.dwRenderIntent = cms->dwRenderIntent;
		s.a.dwProofingIntent = cms->dwProofingIntent;
		s.a.pMonitorProfile = w2a_if(cms->pMonitorProfile, mon, cms->dwFlags & CMS_SETMONITORPROFILE);
		s.a.ccMonitorProfile = cms->ccMonitorProfile;
		s.a.pPrinterProfile = w2a_if(cms->pPrinterProfile, pr, cms->dwFlags & CMS_SETPRINTERPROFILE);
		s.a.ccPrinterProfile = cms->ccPrinterProfile;
		s.a.pTargetProfile = w2a_if(cms->pTargetProfile, tg, cms->dwFlags & CMS_SETTARGETPROFILE);
		s.a.ccTargetProfile = cms->ccTargetProfile;
		s.a.lpfnHook = cms->lpfnHook;
		s.a.lParam = cms->lParam;
		s.a.lpfnApplyCallback = (PCMSCALLBACKA) cms->lpfnApplyCallback;
		s.a.lParamApplyCallback = cms->lParamApplyCallback;
	}
	s.caller = cms;
	s.wide = TRUE;
	return setup(&s);
}
