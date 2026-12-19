/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  DrawText of KernelEx's own for the programs KernelEx runs on Windows 95 (decision of the maintainer, parity
 *  round 4). Windows 95's USER32 exports DrawTextW and DrawTextExW only as "not implemented" stubs, and the MSLU
 *  DrawTextW that kexbasen forwarded to converts the text to the ANSI code page and calls 95's DrawTextA, whose GDI
 *  converts it again with 95's code page 1252 - so the euro (80h) and the other bytes 98 SE's 1252 added are drawn
 *  as the missing-glyph box (verify/k98euro.c). Here DrawTextA/DrawTextExA/DrawTextW/DrawTextExW lay the text out
 *  with k95_dtengine.h (Wine's DrawText algorithm: lines, word break, tabs and DT_TABSTOP, prefixes, end/path/word
 *  ellipses with DT_MODIFYSTRING, alignment, DT_CALCRECT, DRAWTEXTPARAMS) and draw it through KernelEx's GDI text
 *  functions: A text byte for byte through ExtTextOutA_new and k95_extent32A, which convert the strings holding a
 *  byte 95's 1252 maps differently with KernelEx's table (k95_eurotext.c); W text through ExtTextOutW_new and
 *  GetTextExtentPoint32W, or, in a raster ANSI font, as the bytes 98's 1252 gives (k95_euro_textA).
 *  98 SE's own DrawText has not been measured yet: verify/k98dtxt.c logs it (return values, rectangles, modified
 *  strings, uiLengthDrawn, pixels) and the next VM run decides; until then the layout follows Wine (tools/dtexttest.c
 *  runs the probe with this layout under Wine; WIN95.md lists where it departs from Wine 10).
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

/* TabbedTextOut of W text (Wine's TEXT_TabbedTextOut): tabs to the given stops (one stop: every multiple of it;
 * none: every 8 average character widths) from nTabOrg; a negative stop right-aligns the text after it. Returns
 * MAKELONG(width, height). */
static LONG tabbed(HDC hdc, int x, int y, LPCWSTR s, int count, int nstops, const INT* stops, int org, BOOL draw)
{
	TEXTMETRICA tm;
	SIZE ext;
	int defw, start = x;
	ext.cx = ext.cy = 0;
	if (!stops)
		nstops = 0;
	memset(&tm, 0, sizeof(tm));
	GetTextMetricsA(hdc, &tm);
	if (nstops == 1)
	{
		defw = *stops;
		nstops = 0;
	}
	else
		defw = 8 * tm.tmAveCharWidth;
	while (count > 0)
	{
		RECT r;
		int x0 = x, i, j;
		r.left = x0;
		for (i = 0 ; i < count && s[i] == '\t' ; i++)
			;
		for (j = i ; j < count && s[j] != '\t' ; j++)
			;
		ext.cx = 0;
		ext.cy = tm.tmHeight;
		if (j > i)
			GetTextExtentPoint32W(hdc, s + i, j - i, &ext);
		if (i)
		{
			for ( ; nstops >= i ; stops++, nstops--)
			{
				if (org + (*stops < 0 ? -*stops : *stops) > x)
				{
					if (stops[i - 1] >= 0)
					{
						x = org + stops[i - 1] + ext.cx;
						break;
					}
					else if (org - stops[i - 1] - ext.cx > x)
					{
						x = org - stops[i - 1];
						x0 = x - ext.cx;
						break;
					}
				}
			}
			if (nstops < i && defw > 0)
			{
				x0 = org + ((x - org) / defw + i) * defw;
				x = x0 + ext.cx;
			}
			else if (nstops < i && defw < 0)
			{
				x = org + ((x - org + ext.cx) / -defw + i) * -defw;
				x0 = x - ext.cx;
			}
		}
		else
			x += ext.cx;
		if (draw)
		{
			r.top = y;
			r.right = x;
			r.bottom = y + ext.cy;
			ExtTextOutW_new(hdc, x0, y, GetBkMode(hdc) == OPAQUE ? ETO_OPAQUE : 0, &r, s + i, j - i, NULL);
		}
		count -= j;
		s += j;
	}
	if (!ext.cy)
		ext.cy = tm.tmHeight;
	return MAKELONG(x - start, ext.cy);
}

K95API("USER32", LONG, TabbedTextOutA, 32, (HDC hDC, int X, int Y, LPCSTR lpString, int nCount, int nTabPositions,
	CONST INT* lpnTabStopPositions, int nTabOrigin))
{
	WCHAR buf[256];
	LPWSTR w = k95_euro_text(hDC, lpString, nCount, buf, 256);
	LONG r;
	if (!w)
		return TabbedTextOutA(hDC, X, Y, lpString, nCount, nTabPositions, lpnTabStopPositions, nTabOrigin);
	r = tabbed(hDC, X, Y, w, nCount, nTabPositions, lpnTabStopPositions, nTabOrigin, TRUE);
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
	r = (DWORD) tabbed(hDC, 0, 0, w, nCount, nTabPositions, lpnTabStopPositions, 0, FALSE);
	if (w != buf)
		HeapFree(GetProcessHeap(), 0, w);
	return r;
}
