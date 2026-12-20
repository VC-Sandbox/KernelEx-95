/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Windows 98's system colours 25-28 and its user interface effect settings, for programs KernelEx runs on
 *  Windows 95 (inventory item GRADCAP). Only the answers programs get are changed: Windows 95's own drawing (menus,
 *  combo boxes, painted inside 16-bit USER) stays as it is; title bars of KernelEx programs: k95_gradcap.c.
 *
 *  Colours. Windows 98 added COLOR_HOTLIGHT (26), COLOR_GRADIENTACTIVECAPTION (27) and
 *  COLOR_GRADIENTINACTIVECAPTION (28); Windows 95's table ends at COLOR_INFOBK (24). Index 25 (no name in the SDK)
 *  is 0 without a brush on 95, while 98 SE answers it with RGB(180,180,180) and a brush of that colour (measured,
 *  verify/k98capt.c); GetSysColor and GetSysColorBrush give 98's answer (SetSysColors of 25 stays 95's). GetSysColor,
 *  GetSysColorBrush and SetSysColors answer 26-28 here:
 *    - SetSysColors of 26-28 sets them until the next restart, as 98 does (SetSysColors is not saved there either);
 *      the value is shared by all KernelEx programs (kexbases' data is shared by every process);
 *    - otherwise HKCU\Control Panel\Colors "HotTrackingColor", "GradientActiveTitle", "GradientInactiveTitle"
 *      ("R G B", the names 98's DESK.CPL writes - see its string table), read once per process;
 *    - otherwise 98 SE's answers without those values (measured, verify/k98capt.c): 0,0,255 / 16,132,208 /
 *      181,181,181.
 *  GetSysColorBrush(26..28) gives one solid brush per colour and process, made again when the program deleted it
 *  or the colour changed. Every other index is Windows 95's own answer.
 *
 *  Settings (SystemParametersInfoA, called from User32/SystemParametersInfo_fix.c). Windows 98 added the
 *  SPI_GET/SET pairs 0x1000-0x1009, 0x100C-0x100F (active window tracking and its z-order, menu and combo box
 *  animation, smooth list boxes, gradient captions, hot tracking) and 0x2000-0x2003 (foreground lock timeout,
 *  active window tracking timeout); Windows 95 fails them. They are answered here from
 *  HKCU\Control Panel\Desktop "UserPreferencemask" (the effect bits, documented order: 1 tracking, 2 menu
 *  animation, 4 combo box animation, 8 smooth list boxes, 10 gradient captions, 40 tracking z-order, 80 hot
 *  tracking, 20 menu underlines) and "ForegroundLockTimeout" / "ActiveWndTrkTimeout" / "ForegroundFlashCount"
 *  (REG_DWORD), else 98 SE's answers (measured, verify/k98capt.c, parity run 1: 98 SE's setup writes
 *  UserPreferencemask BE 00 00 00, so the effect default is BE; without the DWORD values 98 answers 15000 ms, 0 ms
 *  and 3 flashes). A SET changes the value for all KernelEx programs until the next restart, with
 *  SPIF_UPDATEINIFILE also in the registry, with SPIF_SENDCHANGE WM_SETTINGCHANGE is broadcast.
 *  Measured on 98 SE too: 0x100A/0x100B (menu underlines) are the effect bit 20; a GET of 0x1010-0x101E fails
 *  (FALSE, last error kept) but writes 0 to pvParam; a GET with a NULL pvParam succeeds without writing (0x1008,
 *  0x2000 measured; the effect bits and 0x2000-0x2004 answer so here); 0x2004 (SPI_GETFOREGROUNDFLASHCOUNT) is 3.
 *  0x2005 (its SET) is reasoned like 0x2001/0x2003.
 *  The answers only: 95 itself does not animate menus and does not lock the foreground (gradient captions of
 *  KernelEx programs: k95_gradcap.c).
 */

#include "k95.h"
#include "kexcoresdk.h"
#include <string.h>

#define K95_COLOR_FIRST 25            /* 25: GetSysColor/GetSysColorBrush only */
#define K95_COLOR_LAST  28
#define K95_NCOLORS     4
#define K95_COLOR_FIRST_SET 26        /* SetSysColors: 26-28 */

#define K95_SPI_FIRST_EFFECT 0x1000
#define K95_SPI_LAST_EFFECT  0x100F
#define K95_SPI_GETSAVERRUN  0x0072    /* SPI_GETSCREENSAVERRUNNING */
#define K95_SPI_GETFGLOCK    0x2000
#define K95_SPI_SETFGLOCK    0x2001
#define K95_SPI_GETTRKTIME   0x2002
#define K95_SPI_SETTRKTIME   0x2003
#define K95_SPI_GETFLASHCNT  0x2004
#define K95_SPI_SETFLASHCNT  0x2005
#define K95_SPI_FIRST_NOFX   0x1010    /* 0x1010-0x101F: no effect bit on 98 SE (GET writes 0 and fails) */
#define K95_SPI_LAST_NOFX    0x101F

static const char* const color_name[K95_NCOLORS] = { NULL, "HotTrackingColor", "GradientActiveTitle", "GradientInactiveTitle" };
static const COLORREF color_default[K95_NCOLORS] = { RGB(180, 180, 180), RGB(0, 0, 255), RGB(16, 132, 208),
	RGB(181, 181, 181) };

/* shared by every KernelEx process (kexbases' sections are shared): what SetSysColors / SPI_SET* set this boot */
static COLORREF color_set[K95_NCOLORS];
static LONG color_set_mask;               /* bit i: color_set[i] is valid */
static DWORD fx_mask, fx_known;           /* effect bits set this boot, and which bits are in fx_mask */
static DWORD fg_lock, trk_time, flash_cnt;
static LONG fg_lock_set, trk_time_set, flash_cnt_set;

/* per process: the colours read from the registry and the brushes handed out */
typedef struct
{
	BOOL loaded;
	COLORREF reg[K95_NCOLORS];
	DWORD reg_mask;
	HBRUSH brush[K95_NCOLORS];
	COLORREF brush_color[K95_NCOLORS];
} k95_sc_proc;

static int sc_index = -1;
static LONG sc_lock;

static k95_sc_proc* sc_proc(void)
{
	k95_sc_proc* p;
	if (sc_index < 0)
	{
		int i = kexPsAllocIndex();
		if (i < 0)
			return NULL;
		InterlockedCompareExchange((LONG*) &sc_index, i, -1);
	}
	p = (k95_sc_proc*) kexPsGetValue(sc_index);
	if (p)
		return p;
	while (InterlockedExchange(&sc_lock, 1))
		Sleep(1);
	p = (k95_sc_proc*) kexPsGetValue(sc_index);
	if (!p)
	{
		p = (k95_sc_proc*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(k95_sc_proc));
		if (p)
			kexPsSetValue(sc_index, p);
	}
	InterlockedExchange(&sc_lock, 0);
	return p;
}

/* "R G B" as DESK.CPL writes it; FALSE for anything else */
static BOOL parse_rgb(const char* s, COLORREF* out)
{
	int v[3], i;
	for (i = 0 ; i < 3 ; i++)
	{
		int n = 0, digits = 0;
		while (*s == ' ' || *s == '\t')
			s++;
		while (*s >= '0' && *s <= '9' && digits < 4)
			n = n * 10 + (*s++ - '0'), digits++;
		if (!digits || n > 255)
			return FALSE;
		v[i] = n;
	}
	*out = RGB(v[0], v[1], v[2]);
	return TRUE;
}

static void load_registry(k95_sc_proc* p)
{
	HKEY k;
	int i;
	if (p->loaded)
		return;
	if (!RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Colors", 0, KEY_QUERY_VALUE, &k))
	{
		for (i = 0 ; i < K95_NCOLORS ; i++)
		{
			char buf[32];
			DWORD type, size = sizeof(buf) - 1;
			if (color_name[i] && !RegQueryValueExA(k, color_name[i], NULL, &type, (BYTE*) buf, &size) && type == REG_SZ)
			{
				buf[size] = 0;
				if (parse_rgb(buf, &p->reg[i]))
					p->reg_mask |= 1 << i;
			}
		}
		RegCloseKey(k);
	}
	p->loaded = TRUE;
}

static COLORREF extra_color(int i)
{
	k95_sc_proc* p;
	if (color_set_mask & (1 << i))
		return color_set[i];
	p = sc_proc();
	if (p)
	{
		load_registry(p);
		if (p->reg_mask & (1 << i))
			return p->reg[i];
	}
	return color_default[i];
}

K95API("USER32", DWORD, GetSysColor, 4, (int nIndex))
{
	if (nIndex >= K95_COLOR_FIRST && nIndex <= K95_COLOR_LAST)
		return extra_color(nIndex - K95_COLOR_FIRST);
	return GetSysColor(nIndex);
}

K95API("USER32", HBRUSH, GetSysColorBrush, 4, (int nIndex))
{
	k95_sc_proc* p;
	COLORREF c;
	int i;
	if (nIndex < K95_COLOR_FIRST || nIndex > K95_COLOR_LAST)
		return GetSysColorBrush(nIndex);
	i = nIndex - K95_COLOR_FIRST;
	c = extra_color(i);
	if (!(p = sc_proc()))
		return NULL;
	if (p->brush[i] && (GetObjectType(p->brush[i]) != OBJ_BRUSH || p->brush_color[i] != c))
	{
		if (GetObjectType(p->brush[i]) == OBJ_BRUSH)
			DeleteObject(p->brush[i]);
		p->brush[i] = NULL;
	}
	if (!p->brush[i])
	{
		p->brush[i] = CreateSolidBrush(c);
		p->brush_color[i] = c;
	}
	return p->brush[i];
}

K95API("USER32", BOOL, SetSysColors, 12, (int cElements, CONST INT* lpaElements, CONST COLORREF* lpaRgbValues))
{
	INT idx[64];
	COLORREF rgb[64];
	int n = 0, i, extra = 0;
	BOOL ret = TRUE;
	if (cElements <= 0 || !lpaElements || !lpaRgbValues
			|| IsBadReadPtr(lpaElements, cElements * sizeof(INT)) || IsBadReadPtr(lpaRgbValues, cElements * sizeof(COLORREF)))
		return SetSysColors(cElements, lpaElements, lpaRgbValues);   /* 95's own answer for bad arguments */
	for (i = 0 ; i < cElements ; i++)
		if (lpaElements[i] >= K95_COLOR_FIRST_SET && lpaElements[i] <= K95_COLOR_LAST)
			extra++;
	if (!extra)
		return SetSysColors(cElements, lpaElements, lpaRgbValues);
	for (i = 0 ; i < cElements ; i++)
	{
		int e = lpaElements[i];
		if (e >= K95_COLOR_FIRST_SET && e <= K95_COLOR_LAST)
		{
			color_set[e - K95_COLOR_FIRST] = lpaRgbValues[i] & 0xFFFFFF;
			InterlockedExchange(&color_set_mask, color_set_mask | (1 << (e - K95_COLOR_FIRST)));
			continue;
		}
		if (n == 64)
		{
			ret = SetSysColors(n, idx, rgb) && ret;
			n = 0;
		}
		idx[n] = e;
		rgb[n] = lpaRgbValues[i];
		n++;
	}
	if (n)
		ret = SetSysColors(n, idx, rgb) && ret;   /* 95 broadcasts WM_SYSCOLORCHANGE itself */
	else
		PostMessageA(HWND_BROADCAST, WM_SYSCOLORCHANGE, 0, 0);   /* as 98 does after any SetSysColors (reasoned) */
	k95_gradcap_changed();   /* 27/28: gradient title bars of KernelEx programs repaint (k95_gradcap.c) */
	return ret;
}

/******************************** SystemParametersInfo ********************************/

#define FX_DEFAULT 0xBE   /* 98 SE's UserPreferencemask as its setup writes it (measured): every effect on, active window
                            * tracking and its z-order off */
/* the effect mask's default on Windows 95: 98's, but gradient captions (bit 10h) only when the user opted in with
 * HKLM\Software\KernelEx\GradientCaptions95 Enable = 1 (k95_gradcap.c); a stored UserPreferencemask always wins */
extern "C" BOOL k95_gradcap_default_on(void);
static DWORD fx_default(void)
{
	return k95_gradcap_default_on() ? FX_DEFAULT : (FX_DEFAULT & ~0x10UL);
}

static DWORD fx_registry(void)
{
	HKEY k;
	DWORD m = fx_default();
	if (!RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Desktop", 0, KEY_QUERY_VALUE, &k))
	{
		BYTE b[8];
		DWORD type, size = sizeof(b);
		if (!RegQueryValueExA(k, "UserPreferencemask", NULL, &type, b, &size) && size >= 1)
		{
			m = b[0];
			if (size >= 2) m |= (DWORD) b[1] << 8;
			if (size >= 3) m |= (DWORD) b[2] << 16;
			if (size >= 4) m |= (DWORD) b[3] << 24;
		}
		RegCloseKey(k);
	}
	return m;
}

static DWORD dword_registry(const char* name, DWORD def)
{
	HKEY k;
	DWORD v = def;
	if (!RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Desktop", 0, KEY_QUERY_VALUE, &k))
	{
		DWORD type, d, size = sizeof(d);
		if (!RegQueryValueExA(k, name, NULL, &type, (BYTE*) &d, &size) && (type == REG_DWORD || type == REG_BINARY)
				&& size == 4)
			v = d;
		RegCloseKey(k);
	}
	return v;
}

static void save_registry(const char* name, DWORD type, const void* data, DWORD size)
{
	HKEY k;
	if (!RegCreateKeyA(HKEY_CURRENT_USER, "Control Panel\\Desktop", &k))
	{
		RegSetValueExA(k, name, 0, type, (const BYTE*) data, size);
		RegCloseKey(k);
	}
}

static void settings_changed(UINT action, UINT fWinIni)
{
	if (fWinIni & SPIF_SENDCHANGE)
	{
		DWORD r;
		SendMessageTimeoutA(HWND_BROADCAST, WM_SETTINGCHANGE, action, 0, SMTO_ABORTIFHUNG, 5000, &r);
	}
}

/* 98 SE answers a GET with a NULL pvParam with TRUE and writes nothing (measured) */
static BOOL put_dword(PVOID pv, DWORD v)
{
	if (!pv)
		return TRUE;
	if (IsBadWritePtr(pv, sizeof(DWORD)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*(DWORD*) pv = v;
	return TRUE;
}

/* a visible top-level window of the screen-saver library's class (SPI_GETSCREENSAVERRUNNING) */
static BOOL saver_window(void)
{
	HWND w = NULL;
	BOOL found = FALSE;
	DWORD le = GetLastError();   /* the search is ours, not 98's: its last error must not reach the caller */
	while (!found && (w = FindWindowExA(NULL, w, "WindowsScreenSaverClass", NULL)) != NULL)
		if (IsWindowVisible(w))
			found = TRUE;
	SetLastError(le);
	return found;
}

/* TRUE when the action is one Windows 98 added and this answered it (*ret is the result); FALSE: 95's own */
extern "C" BOOL k95_spi(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni, BOOL* ret)
{
	if (uiAction >= K95_SPI_FIRST_NOFX && uiAction <= K95_SPI_LAST_NOFX && !(uiAction & 1))
	{
		/* 98 SE: FALSE, last error kept, 0 written */
		if (pvParam && !IsBadWritePtr(pvParam, sizeof(DWORD)))
			*(DWORD*) pvParam = 0;
		*ret = FALSE;
		return TRUE;
	}
	if (uiAction >= K95_SPI_FIRST_EFFECT && uiAction <= K95_SPI_LAST_EFFECT)
	{
		DWORD bit = 1 << ((uiAction - K95_SPI_FIRST_EFFECT) / 2);
		if (!(uiAction & 1))
		{
			DWORD m = (fx_known & bit) ? fx_mask : fx_registry();
			*ret = put_dword(pvParam, (m & bit) ? TRUE : FALSE);
			return TRUE;
		}
		/* SET: the value is pvParam itself */
		if (!(fx_known & bit))
		{
			DWORD r = fx_registry();
			fx_mask = (fx_mask & ~bit) | (r & bit);
		}
		fx_mask = pvParam ? (fx_mask | bit) : (fx_mask & ~bit);
		fx_known |= bit;
		if (fWinIni & SPIF_UPDATEINIFILE)
		{
			DWORD m = (fx_registry() & ~bit) | (fx_mask & bit);
			save_registry("UserPreferencemask", REG_BINARY, &m, 4);
		}
		if (uiAction == 0x1009)   /* SPI_SETGRADIENTCAPTIONS: captions repaint (k95_gradcap.c) */
			k95_gradcap_changed();
		settings_changed(uiAction, fWinIni);
		*ret = TRUE;
		return TRUE;
	}
	switch (uiAction)
	{
	case K95_SPI_GETSAVERRUN:
		/* 98 SE answers TRUE and 0 / 1 (measured, verify/k98stes.c none/sys: 0 until its saver window appears, 1
		 * while it is up, sampled every 5 s); Windows 95's USER has no getter and fails. A running saver is told by
		 * its window: the screen savers built on the system's screen-saver library (95's and 98's own) show a
		 * top-level window of class "WindowsScreenSaverClass" while they run (measured on 95 and 98 by the same
		 * probe: the class appears when the saver starts); the preview in Display properties is a child window
		 * and is not found. Known difference: 98's answer is USER's own flag - with a saver window left over from
		 * an earlier start, after SPI_SETSCREENSAVETIMEOUT/ACTIVE calls, 98 answered 0 until its idle countdown
		 * ran out again (parity logs s98x, first hold/sys runs); here that window answers 1. A saver that
		 * registers another class is not seen (0). A NULL pvParam is answered as the other 98 GETs (TRUE, nothing
		 * written) - not measured for this action. */
		*ret = put_dword(pvParam, saver_window() ? TRUE : FALSE);
		return TRUE;
	case K95_SPI_GETFGLOCK:
		*ret = put_dword(pvParam, fg_lock_set ? fg_lock : dword_registry("ForegroundLockTimeout", 15000));
		return TRUE;
	case K95_SPI_GETFLASHCNT:
		*ret = put_dword(pvParam, flash_cnt_set ? flash_cnt : dword_registry("ForegroundFlashCount", 3));
		return TRUE;
	case K95_SPI_GETTRKTIME:
		*ret = put_dword(pvParam, trk_time_set ? trk_time : dword_registry("ActiveWndTrkTimeout", 0));
		return TRUE;
	case K95_SPI_SETFGLOCK:
	case K95_SPI_SETTRKTIME:
	case K95_SPI_SETFLASHCNT:
	{
		DWORD v = (DWORD) pvParam;
		const char* name;
		if (uiAction == K95_SPI_SETFGLOCK)
			fg_lock = v, fg_lock_set = 1, name = "ForegroundLockTimeout";
		else if (uiAction == K95_SPI_SETTRKTIME)
			trk_time = v, trk_time_set = 1, name = "ActiveWndTrkTimeout";
		else
			flash_cnt = v, flash_cnt_set = 1, name = "ForegroundFlashCount";
		if (fWinIni & SPIF_UPDATEINIFILE)
			save_registry(name, REG_DWORD, &v, 4);
		settings_changed(uiAction, fWinIni);
		*ret = TRUE;
		return TRUE;
	}
	}
	return FALSE;
}

/******************************** UserPreferencemask in the registry ********************************/

/* Windows 98 SE's setup writes HKCU\Control Panel\Desktop "UserPreferencemask" = REG_BINARY BE 00 00 00 (measured,
 * verify/k98capt.c: "type 3 len 4: be 00 00 00"); a Windows 95 has no such value, and a program that reads it
 * itself (not through SystemParametersInfo) found none. For programs KernelEx runs on 95, RegQueryValueExA/W
 * (k95_regdef.c) answer a missing UserPreferencemask of that key with 98's value - FX_DEFAULT, the effect mask the
 * SPI answers above also use when the value is missing. Nothing is written: REGEDIT, 95's own components and
 * programs KernelEx does not run see the key as it is; once the value exists (an SPI SET with SPIF_UPDATEINIFILE,
 * a program writing it) the stored value is answered. Not covered: RegEnumValueA/W, RegQueryInfoKeyA and
 * RegQueryMultipleValuesA do not list the missing value (98's place for it in the enumeration is not measured).
 *
 * Which key a handle is: 9x key handles have no name (see k95_verreg.c), so the key is recognised by its contents:
 * the same counts and longest lengths (RegQueryInfoKeyA) and every value the same (name, type and data) as a handle
 * opened here to HKCU\Control Panel\Desktop. This runs only for a query of UserPreferencemask that found nothing. */

#define UPMASK_NAME "UserPreferencemask"

static BOOL same_values(HKEY a, HKEY b, DWORD count)
{
	char na[256], nb[256];
	BYTE da[512], db[512];
	DWORD i, nla, nlb, ta, tb, dla, dlb;
	for (i = 0 ; i < count ; i++)
	{
		nla = sizeof(na), nlb = sizeof(nb), dla = sizeof(da), dlb = sizeof(db);
		if (RegEnumValueA(a, i, na, &nla, NULL, &ta, da, &dla) != ERROR_SUCCESS ||
				RegEnumValueA(b, i, nb, &nlb, NULL, &tb, db, &dlb) != ERROR_SUCCESS)
			return FALSE;
		if (nla != nlb || lstrcmpiA(na, nb) || ta != tb || dla != dlb || memcmp(da, db, dla))
			return FALSE;
	}
	return TRUE;
}

static BOOL is_desktop_key(HKEY hKey)
{
	HKEY d;
	DWORD s1, sl1, v1, nl1, dl1, s2, sl2, v2, nl2, dl2;
	BOOL same = FALSE;
	if ((ULONG_PTR) hKey >= (ULONG_PTR) HKEY_CLASSES_ROOT && (ULONG_PTR) hKey <= (ULONG_PTR) HKEY_DYN_DATA)
		return FALSE;        /* a predefined key */
	if (RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Desktop", 0, KEY_QUERY_VALUE, &d) != ERROR_SUCCESS)
		return FALSE;
	if (RegQueryValueExA(d, UPMASK_NAME, NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND &&
			RegQueryInfoKeyA(d, NULL, NULL, NULL, &s1, &sl1, NULL, &v1, &nl1, &dl1, NULL, NULL) == ERROR_SUCCESS &&
			RegQueryInfoKeyA(hKey, NULL, NULL, NULL, &s2, &sl2, NULL, &v2, &nl2, &dl2, NULL, NULL) == ERROR_SUCCESS &&
			s1 == s2 && sl1 == sl2 && v1 == v2 && nl1 == nl2 && dl1 == dl2 && v1 > 0 && same_values(d, hKey, v1))
		same = TRUE;
	RegCloseKey(d);
	return same;
}

/* RegQueryValueExA on Windows 95 (k95_regdef.c): 'name' of hKey was not found (ERROR_FILE_NOT_FOUND). TRUE when
 * it is the missing UserPreferencemask of HKCU\Control Panel\Desktop: *ret is then the answer, as RegQueryValueExA
 * gives a 4-byte REG_BINARY value. */
extern "C" BOOL k95_upmask_missing(HKEY hKey, LPCSTR name, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData, LONG* ret)
{
	BYTE v[4] = { 0, 0, 0, 0 };
	if (!name || lstrcmpiA(name, UPMASK_NAME) || !k95_is_win95() || !is_desktop_key(hKey))
		return FALSE;
	v[0] = (BYTE) fx_default();
	if (lpType)
		*lpType = REG_BINARY;
	*ret = ERROR_SUCCESS;
	if (lpcbData)
	{
		if (lpData && *lpcbData < sizeof(v))
			*ret = ERROR_MORE_DATA;
		else if (lpData)
			memcpy(lpData, v, sizeof(v));
		*lpcbData = sizeof(v);
	}
	return TRUE;
}
