/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  DrawText of KernelEx's own for the programs KernelEx runs on Windows 95 (decision of the maintainer, parity
 *  round 4). Windows 95's USER32 exports DrawTextW and DrawTextExW only as "not implemented" stubs, and the MSLU
 *  DrawTextW that kexbasen forwarded to converts the text to the ANSI code page and calls 95's DrawTextA, whose GDI
 *  converts it again with 95's code page 1252 - so the euro (80h) and the other bytes 98 SE's 1252 added are drawn
 *  as the missing-glyph box (verify/k98euro.c). Here DrawTextA/DrawTextExA/DrawTextW/DrawTextExW lay the text out
 *  with k95_dtengine.h (Wine's DrawText algorithm brought to 98 SE's measured rules: lines, word break, tabs and
 *  DT_TABSTOP, prefixes, end/path/word ellipses with DT_MODIFYSTRING, alignment, DT_CALCRECT, DRAWTEXTPARAMS) and
 *  draw it through KernelEx's GDI text
 *  functions: A text byte for byte through ExtTextOutA_new and k95_extent32A, which convert the strings holding a
 *  byte 95's 1252 maps differently with KernelEx's table (k95_eurotext.c); W text through ExtTextOutW_new and
 *  GetTextExtentPoint32W, or, in a raster ANSI font, as the bytes 98's 1252 gives (k95_euro_textA).
 *  98 SE's own DrawTextA is measured by verify/k98dtxt.c (parity round 5, log s98r3); k95_dtengine.h lists the rules
 *  taken from it. Stock 98 SE has no DrawTextW/DrawTextExW (0, error 120); 98 with KernelEx draws W text through
 *  MSLU and DrawTextA, so the W functions here follow the same layout (tools/dtexttest.c runs the probe with this
 *  layout under Wine).
 *  Switch: HKLM\Software\KernelEx, DWORD "K95DrawText" = 0 turns it off (read once per process): DrawTextA/ExA are
 *  then 95's own and DrawTextW/ExW MSLU's, as before. Off as well on a double-byte ANSI code page (the layout does
 *  not break lines between double-byte characters, which a Far East USER does).
 *  TabbedTextOutA / GetTabbedTextExtentA: a string with such a byte in a TrueType ANSI font on the display is laid
 *  out here (Wine's TabbedTextOut algorithm) with the converted W text; every other call goes to 95's own.
 *  Windows 98/ME: none of this (95 tables only; kexbasen asks k95_text_api, which answers NULL there).
 */

#include "k95.h"
#include "k95_dtengine.h"

BOOL WINAPI ExtTextOutA_new(HDC, int, int, UINT, CONST RECT*, LPCSTR, UINT, CONST INT*);    /* Gdi32/TextOut.c */
BOOL WINAPI ExtTextOutW_new(HDC, int, int, UINT, CONST RECT*, LPCWSTR, UINT, CONST INT*);

static BOOL WINAPI dtA_extent(HDC hdc, LPCSTR s, int n, LPSIZE size)
{
	return k95_extent32A(hdc, s, n, size);
}

static BOOL WINAPI dtW_extent(HDC hdc, LPCWSTR s, int n, LPSIZE size)
{
	char buf[256];
	LPSTR a = k95_euro_textA(hdc, s, n, buf, 256);
	BOOL r;
	if (!a)
		return GetTextExtentPoint32W(hdc, s, n, size);
	r = GetTextExtentPoint32A(hdc, a, n, size);
	if (a != buf)
	{
		DWORD e = GetLastError();
		HeapFree(GetProcessHeap(), 0, a);
		SetLastError(e);
	}
	return r;
}

static BOOL WINAPI dtW_draw(HDC hdc, int x, int y, UINT eto, CONST RECT* rc, LPCWSTR s, UINT n, CONST INT* dx)
{
	char buf[256];
	LPSTR a = k95_euro_textA(hdc, s, (int) n, buf, 256);
	BOOL r;
	if (!a)
		return ExtTextOutW_new(hdc, x, y, eto, rc, s, n, dx);
	r = ExtTextOutA_new(hdc, x, y, eto, rc, a, n, dx);
	if (a != buf)
	{
		DWORD e = GetLastError();
		HeapFree(GetProcessHeap(), 0, a);
		SetLastError(e);
	}
	return r;
}

static const dte_gdi k95_dtgdi = { dtA_extent, ExtTextOutA_new, dtW_extent, dtW_draw };

/* KernelEx's DrawText for this process? (Windows 95, not switched off, single-byte ANSI code page) */
static BOOL dt_on(void)
{
	k95_proc* p;
	if (!k95_is_win95())
		return FALSE;
	p = k95_get_proc();
	if (!p)
		return FALSE;
	if (!p->dt_mode)
	{
		DWORD e = GetLastError(), v = 1, t, cb = sizeof(v);
		HKEY k;
		CPINFO ci;
		int mode = 1;
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\KernelEx", 0, KEY_QUERY_VALUE, &k) == ERROR_SUCCESS)
		{
			if (RegQueryValueExA(k, "K95DrawText", NULL, &t, (LPBYTE) &v, &cb) == ERROR_SUCCESS && t == REG_DWORD &&
					cb == sizeof(v) && v == 0)
				mode = -1;
			RegCloseKey(k);
		}
		if (!GetCPInfo(CP_ACP, &ci) || ci.MaxCharSize != 1)
			mode = -1;
		p->dt_mode = mode;
		SetLastError(e);
	}
	return p->dt_mode > 0;
}

static int WINAPI k95_dtExW(HDC hdc, LPWSTR s, int n, LPRECT rc, UINT f, LPDRAWTEXTPARAMS d)
{
	return dte_DrawTextExW(&k95_dtgdi, hdc, s, n, rc, f, d);
}

static int WINAPI k95_dtW(HDC hdc, LPCWSTR s, int n, LPRECT rc, UINT f)
{
	DRAWTEXTPARAMS d;
	dte_tabparams(&f, &d);
	return dte_DrawTextExW(&k95_dtgdi, hdc, (LPWSTR) s, n, rc, f, &d);
}

/* kexbasen's DrawTextW/DrawTextExW (user32/uniuser32.c) ask this first: the two functions, or NULL to use MSLU's */
typedef struct
{
	int (WINAPI* DrawTextW)(HDC, LPCWSTR, int, LPRECT, UINT);
	int (WINAPI* DrawTextExW)(HDC, LPWSTR, int, LPRECT, UINT, LPDRAWTEXTPARAMS);
} k95_textapi;

extern "C" __declspec(dllexport) const void* k95_text_api(void)
{
	static const k95_textapi api = { k95_dtW, k95_dtExW };
	return dt_on() ? &api : NULL;
}

K95API("USER32", int, DrawTextExA, 24, (HDC hdc, LPSTR lpchText, int cchText, LPRECT lprc, UINT dwDTFormat,
	LPDRAWTEXTPARAMS lpDTParams))
{
	if (!dt_on())
		return DrawTextExA(hdc, lpchText, cchText, lprc, dwDTFormat, lpDTParams);
	return dte_DrawTextExA(&k95_dtgdi, hdc, lpchText, cchText, lprc, dwDTFormat, lpDTParams);
}

K95API("USER32", int, DrawTextA, 20, (HDC hDC, LPCSTR lpString, int nCount, LPRECT lpRect, UINT uFormat))
{
	DRAWTEXTPARAMS d;
	if (!dt_on())
		return DrawTextA(hDC, lpString, nCount, lpRect, uFormat);
	dte_tabparams(&uFormat, &d);
	return dte_DrawTextExA(&k95_dtgdi, hDC, (LPSTR) lpString, nCount, lpRect, uFormat, &d);
}

/* the default tab width of 95's own TabbedTextOutA for the DC's font (k98dtxt [tab]: 95's and 98 SE's are the same
 * for every font, and not 8 * tmAveCharWidth: Arial at 13 pixels 56, not 48): what 95 measures for "\tA" less the
 * 'A' (0: not known) */
static int native_deftab(HDC hdc)
{
	SIZE s;
	DWORD e = GetLastError(), r = GetTabbedTextExtentA(hdc, "\tA", 2, 0, NULL);
	int t = 0;
	if (r && GetTextExtentPoint32A(hdc, "A", 1, &s))
		t = (int) LOWORD(r) - s.cx;
	SetLastError(e);
	return t > 0 ? t : 0;
}

/* TabbedTextOutA/GetTabbedTextExtentA: a string the euro conversion applies to is laid out by dte_tabbed with the
 * converted W text; any other goes to 95's own */
K95API("USER32", LONG, TabbedTextOutA, 32, (HDC hDC, int X, int Y, LPCSTR lpString, int nCount, int nTabPositions,
	CONST INT* lpnTabStopPositions, int nTabOrigin))
{
	WCHAR buf[256];
	LPWSTR w = k95_euro_text(hDC, lpString, nCount, buf, 256);
	LONG r;
	if (!w)
		return TabbedTextOutA(hDC, X, Y, lpString, nCount, nTabPositions, lpnTabStopPositions, nTabOrigin);
	r = dte_tabbed(hDC, X, Y, w, nCount, nTabPositions, lpnTabStopPositions, nTabOrigin, ExtTextOutW_new,
		native_deftab(hDC));
	if (w != buf)
		HeapFree(GetProcessHeap(), 0, w);
	return r;
}

K95API("USER32", DWORD, GetTabbedTextExtentA, 20, (HDC hDC, LPCSTR lpString, int nCount, int nTabPositions,
	CONST INT* lpnTabStopPositions))
{
	WCHAR buf[256];
	LPWSTR w = k95_euro_text(hDC, lpString, nCount, buf, 256);
	DWORD r;
	if (!w)
		return GetTabbedTextExtentA(hDC, lpString, nCount, nTabPositions, lpnTabStopPositions);
	r = (DWORD) dte_tabbed(hDC, 0, 0, w, nCount, nTabPositions, lpnTabStopPositions, 0, NULL, native_deftab(hDC));
	if (w != buf)
		HeapFree(GetProcessHeap(), 0, w);
	return r;
}
