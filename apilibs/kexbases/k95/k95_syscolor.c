/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Windows 98's system colours 25-28 and its user interface effect settings, for programs KernelEx runs on
 *  Windows 95 (inventory item GRADCAP). Only the answers programs get are changed: Windows 95's own drawing (title
 *  bars, menus, combo boxes, painted inside 16-bit USER) stays as it is, for every program.
 *
 *  Colours. Windows 98 added COLOR_HOTLIGHT (26), COLOR_GRADIENTACTIVECAPTION (27) and
 *  COLOR_GRADIENTINACTIVECAPTION (28), and gives 25 a colour and a brush too; Windows 95's table ends at
 *  COLOR_INFOBK (24; 25 is 0 with no brush). GetSysColor, GetSysColorBrush and SetSysColors answer 25-28 here:
 *    - SetSysColors of 25-28 sets them until the next restart, as 98 does for 26-28 (not saved there either; 25 not
 *      measured);
 *      the value is shared by all KernelEx programs (kexbases' data is shared by every process);
 *    - otherwise HKCU\Control Panel\Colors "HotTrackingColor", "GradientActiveTitle", "GradientInactiveTitle"
 *      ("R G B", the names 98's DESK.CPL writes - see its string table), read once per process;
 *    - otherwise 98 SE's own colours, measured with no Control Panel\Colors key (verify/k98capt.c, k98mon.c):
 *      25 180,180,180 / 26 0,0,255 / 27 16,132,208 / 28 181,181,181. 25 has no registry name here (98's is not
 *      known).
 *  GetSysColorBrush(25..28) gives one solid brush per colour and process, made again when the program deleted it
 *  or the colour changed. Every other index is Windows 95's own answer.
 *
 *  Settings (SystemParametersInfoA, called from User32/SystemParametersInfo_fix.c). Windows 98 added the
 *  SPI_GET/SET pairs 0x1000-0x1009, 0x100C-0x100F (active window tracking and its z-order, menu and combo box
 *  animation, smooth list boxes, gradient captions, hot tracking) and 0x2000-0x2003 (foreground lock timeout,
 *  active window tracking timeout); Windows 95 fails them. They are answered here from
 *  HKCU\Control Panel\Desktop "UserPreferencemask" (the effect bits, documented order: 1 tracking, 2 menu
 *  animation, 4 combo box animation, 8 smooth list boxes, 10 gradient captions, 40 tracking z-order, 80 hot
 *  tracking) and "ForegroundLockTimeout" / "ActiveWndTrkTimeout" (REG_DWORD), else 98's defaults (reasoned:
 *  effects 9E, all on but tracking; 200000 ms and 0 ms). A SET changes the value for all KernelEx programs until the
 *  next restart, with SPIF_UPDATEINIFILE also in the registry, with SPIF_SENDCHANGE WM_SETTINGCHANGE is broadcast.
 *  The answers only: 95 itself does not animate menus or draw gradient captions, and does not lock the foreground.
 *  0x100A/0x100B (menu underlines / keyboard cues) are left to 95: whether 98 SE knows them is not known (the probe
 *  prints 98's answer).
 */

#include "k95.h"
#include "kexcoresdk.h"

#define K95_COLOR_FIRST 25
#define K95_COLOR_LAST  28
#define K95_NCOLORS     4

#define K95_SPI_FIRST_EFFECT 0x1000
#define K95_SPI_LAST_EFFECT  0x100F
#define K95_SPI_GETFGLOCK    0x2000
#define K95_SPI_SETFGLOCK    0x2001
#define K95_SPI_GETTRKTIME   0x2002
#define K95_SPI_SETTRKTIME   0x2003

static const char* const color_name[K95_NCOLORS] = { NULL, "HotTrackingColor", "GradientActiveTitle",
	"GradientInactiveTitle" };
static const COLORREF color_default[K95_NCOLORS] = { RGB(180, 180, 180), RGB(0, 0, 255), RGB(16, 132, 208),
	RGB(181, 181, 181) };

/* shared by every KernelEx process (kexbases' sections are shared): what SetSysColors / SPI_SET* set this boot */
static COLORREF color_set[K95_NCOLORS];
static LONG color_set_mask;               /* bit i: color_set[i] is valid */
static DWORD fx_mask, fx_known;           /* effect bits set this boot, and which bits are in fx_mask */
static DWORD fg_lock, trk_time;
static LONG fg_lock_set, trk_time_set;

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
		if (lpaElements[i] >= K95_COLOR_FIRST && lpaElements[i] <= K95_COLOR_LAST)
			extra++;
	if (!extra)
		return SetSysColors(cElements, lpaElements, lpaRgbValues);
	for (i = 0 ; i < cElements ; i++)
	{
		int e = lpaElements[i];
		if (e >= K95_COLOR_FIRST && e <= K95_COLOR_LAST)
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
	return ret;
}

/******************************** SystemParametersInfo ********************************/

#define FX_DEFAULT 0x9E   /* reasoned: 98 SE's defaults - every effect on, active window tracking and its z-order off */

static DWORD fx_registry(void)
{
	HKEY k;
	DWORD m = FX_DEFAULT;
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

static BOOL put_dword(PVOID pv, DWORD v)
{
	if (!pv || IsBadWritePtr(pv, sizeof(DWORD)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*(DWORD*) pv = v;
	return TRUE;
}

/* TRUE when the action is one Windows 98 added and this answered it (*ret is the result); FALSE: 95's own */
extern "C" BOOL k95_spi(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni, BOOL* ret)
{
	if (uiAction >= K95_SPI_FIRST_EFFECT && uiAction <= K95_SPI_LAST_EFFECT && uiAction != 0x100A && uiAction != 0x100B)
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
		settings_changed(uiAction, fWinIni);
		*ret = TRUE;
		return TRUE;
	}
	switch (uiAction)
	{
	case K95_SPI_GETFGLOCK:
		*ret = put_dword(pvParam, fg_lock_set ? fg_lock : dword_registry("ForegroundLockTimeout", 200000));
		return TRUE;
	case K95_SPI_GETTRKTIME:
		*ret = put_dword(pvParam, trk_time_set ? trk_time : dword_registry("ActiveWndTrkTimeout", 0));
		return TRUE;
	case K95_SPI_SETFGLOCK:
	case K95_SPI_SETTRKTIME:
	{
		DWORD v = (DWORD) pvParam;
		if (uiAction == K95_SPI_SETFGLOCK)
			fg_lock = v, fg_lock_set = 1;
		else
			trk_time = v, trk_time_set = 1;
		if (fWinIni & SPIF_UPDATEINIFILE)
			save_registry(uiAction == K95_SPI_SETFGLOCK ? "ForegroundLockTimeout" : "ActiveWndTrkTimeout", REG_DWORD, &v, 4);
		settings_changed(uiAction, fWinIni);
		*ret = TRUE;
		return TRUE;
	}
	}
	return FALSE;
}
