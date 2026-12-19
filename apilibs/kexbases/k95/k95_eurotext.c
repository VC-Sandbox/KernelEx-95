/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  EURO text: Windows 98 SE's GDI draws byte 80h of an A string in a TrueType font of ANSI_CHARSET as the euro sign
 *  (verify/k98euro.c, parity run 1: "A 80h =euro" for Arial, Times New Roman, Courier New, Tahoma, Verdana), since
 *  its code page 1252 has the euro. Windows 95's GDI converts the A string with 95's 1252 table, which has no euro
 *  (80h = U+0080): the font's missing-glyph box ("A 80h =unassigned"). For programs KernelEx runs on Windows 95
 *  (95 tables only), TextOutA and ExtTextOutA (kexbases Gdi32/TextOut.c) draw such a string through 95's own
 *  TextOutW/ExtTextOutW after converting it with KernelEx's code page 1252 (98's table, k95/k95cp.c), when:
 *  - the DC draws on the display or a bitmap compatible with it (DT_RASDISPLAY, as the probe's memory DC; 95's
 *    W text output to a printer driver is not measured), and its font is TrueType (a raster font such as MS Sans
 *    Serif draws byte 80h as its own glyph 80h on 95 as on 98; that is the font file's, nothing is converted there)
 *    and of ANSI_CHARSET (98 converts it with 1252),
 *  - and the string has byte 80h (KernelEx's 1252 table maps it to U+20AC, 95's to U+0080); 8Eh and 9Eh, which 98's
 *    1252 also maps differently, stay 95's: 98 SE's GDI draws them in an A string as the missing-glyph box too
 *    (verify/k98dtxt.c [ext]); any other string goes to 95's A function unchanged.
 *  ExtTextOutA with ETO_GLYPH_INDEX (glyph numbers, no text) is never converted.
 *  The same conversion serves GetTextExtentPoint32A (kexbases Gdi32/GetTextExtentPoint32_fix.c: the extent of the
 *  euro glyph that is drawn, not of the missing-glyph box), TabbedTextOutA/GetTabbedTextExtentA and KernelEx's own
 *  DrawText (k95_drawtext.c); PolyTextOutA draws through ExtTextOutA_new. k95_euro_textA is the other direction for
 *  W text in a raster font of ANSI_CHARSET (98 SE draws U+20AC in MS Sans Serif as the font's glyph 80h - k98euro
 *  "W own" - 95 converts with its 1252 and draws the default character): KernelEx's DrawTextW uses it.
 *  GetTextExtentPointA, GetTextExtentExPointA and GetCharWidthA/GetCharWidth32A give byte 80h the euro's width there
 *  too (98 SE's answers, verify/k98dtxt.c [ext]); ABC widths keep 95's.
 *  Windows 98/ME: none of this (k95_is_win95 / 95 tables).
 */

#include "k95.h"
#include <string.h>

int WINAPI MultiByteToWideChar_new(UINT, DWORD, LPCSTR, int, LPWSTR, int);   /* Kernel32/widecharconv.c */
int WINAPI WideCharToMultiByte_new(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL);

/* bytes KernelEx's 1252 table maps differently from Windows 95's (bit set); kexbases' data is shared by all
 * processes, and the result is the same in every one */
static LONG diff1252[8];
static volatile LONG diff_ready;

static void find_diff(void)
{
	LONG d[8];
	int b;
	memset(d, 0, sizeof(d));
	for (b = 0x80 ; b < 0x100 ; b++)
	{
		char c = (char) b;
		WCHAR w95 = 0, wkex = 0;
		DWORD e = GetLastError();
		MultiByteToWideChar(1252, 0, &c, 1, &w95, 1);
		MultiByteToWideChar_new(1252, 0, &c, 1, &wkex, 1);
		SetLastError(e);
		if (w95 != wkex)
			d[b / 32] |= 1L << (b % 32);
	}
	for (b = 0 ; b < 8 ; b++)
		diff1252[b] = d[b];
	InterlockedExchange((LONG*) &diff_ready, 1);
}

/* the W text to draw instead of an A string (NULL: draw the A string as it is); a result other than buf is
 * freed with HeapFree(GetProcessHeap()) */
extern "C" LPWSTR k95_euro_text(HDC hdc, LPCSTR s, int n, LPWSTR buf, int bufn)
{
	TEXTMETRICA tm;
	LPWSTR w;
	DWORD e;
	int i;
	if (!k95_is_win95() || !s || n <= 0 || IsBadReadPtr(s, n))
		return NULL;
	if (!diff_ready)
		find_diff();
	/* only byte 80h: 98 SE's GDI draws 8Eh and 9Eh of an A string as the missing-glyph box, as 95 does (k98dtxt
	 * [ext]: GetTextExtentPoint32A/GetCharWidthA of 8Eh in Arial = 10, the box, not the 7 of U+017D; DrawTextA's
	 * pixels show no caron) */
	for (i = 0 ; i < n ; i++)
		if ((BYTE) s[i] == 0x80)
			break;
	if (i == n || !((diff1252[0x80 / 32] >> (0x80 % 32)) & 1))
		return NULL;
	e = GetLastError();
	if (GetDeviceCaps(hdc, TECHNOLOGY) != DT_RASDISPLAY || GetTextCharset(hdc) != ANSI_CHARSET ||
			!GetTextMetricsA(hdc, &tm) || !(tm.tmPitchAndFamily & TMPF_TRUETYPE))
	{
		SetLastError(e);
		return NULL;
	}
	w = n <= bufn ? buf : (LPWSTR) HeapAlloc(GetProcessHeap(), 0, n * sizeof(WCHAR));
	if (w && MultiByteToWideChar(1252, 0, s, n, w, n) != n)
	{
		if (w != buf)
			HeapFree(GetProcessHeap(), 0, w);
		w = NULL;
	}
	if (w)
	{
		/* 95's own table for every byte, KernelEx's for 80h */
		char c = (char) 0x80;
		WCHAR euro = 0;
		MultiByteToWideChar_new(1252, 0, &c, 1, &euro, 1);
		for (i = 0 ; i < n ; i++)
			if ((BYTE) s[i] == 0x80)
				w[i] = euro;
	}
	SetLastError(e);
	return w;
}

/* the A bytes to draw for W text in a raster (not TrueType) font of ANSI_CHARSET on the display, as 98 SE's 1252
 * gives them (NULL: draw the W text): only when the text holds a character KernelEx's 1252 table maps to one of the
 * bytes 95's table maps differently (U+20AC, U+017D, U+017E); a result other than buf is HeapFree'd by the caller */
extern "C" LPSTR k95_euro_textA(HDC hdc, LPCWSTR s, int n, LPSTR buf, int bufn)
{
	static WCHAR targets[256];
	static volatile LONG targets_ready;
	TEXTMETRICA tm;
	LPSTR a;
	DWORD e;
	int i, k;
	if (!k95_is_win95() || !s || n <= 0 || IsBadReadPtr(s, n * sizeof(WCHAR)))
		return NULL;
	if (!diff_ready)
		find_diff();
	if (!targets_ready)
	{
		/* the characters KernelEx's 1252 gives the differing bytes (shared data, the same in every process) */
		for (i = 0x80, k = 0 ; i < 0x100 ; i++)
			if ((diff1252[i / 32] >> (i % 32)) & 1)
			{
				char c = (char) i;
				WCHAR w = 0;
				e = GetLastError();
				MultiByteToWideChar_new(1252, 0, &c, 1, &w, 1);
				SetLastError(e);
				targets[k++] = w;
			}
		targets[k] = 0;
		InterlockedExchange((LONG*) &targets_ready, 1);
	}
	for (i = 0 ; i < n ; i++)
	{
		for (k = 0 ; targets[k] && targets[k] != s[i] ; k++)
			;
		if (targets[k])
			break;
	}
	if (i == n)
		return NULL;
	e = GetLastError();
	if (GetDeviceCaps(hdc, TECHNOLOGY) != DT_RASDISPLAY || GetTextCharset(hdc) != ANSI_CHARSET ||
			!GetTextMetricsA(hdc, &tm) || (tm.tmPitchAndFamily & TMPF_TRUETYPE))
	{
		SetLastError(e);
		return NULL;
	}
	a = n <= bufn ? buf : (LPSTR) HeapAlloc(GetProcessHeap(), 0, n);
	if (a && WideCharToMultiByte_new(1252, 0, s, n, a, n, NULL, NULL) != n)
	{
		if (a != buf)
			HeapFree(GetProcessHeap(), 0, a);
		a = NULL;
	}
	SetLastError(e);
	return a;
}

/* GetTextExtentPoint32A with the euro conversion: the extent of the W text 95's TextOutW draws for the string */
extern "C" BOOL k95_extent32A(HDC hdc, LPCSTR s, int n, LPSIZE size)
{
	WCHAR buf[256];
	LPWSTR w = k95_euro_text(hdc, s, n, buf, 256);
	BOOL r;
	if (!w)
		return GetTextExtentPoint32A(hdc, s, n, size);
	r = GetTextExtentPoint32W(hdc, w, n, size);
	if (w != buf)
	{
		DWORD e = GetLastError();
		HeapFree(GetProcessHeap(), 0, w);
		SetLastError(e);
	}
	return r;
}

K95API("GDI32", BOOL, TextOutA, 20, (HDC hdc, int nXStart, int nYStart, LPCSTR lpString, int cbString))
{
	WCHAR buf[256];
	LPWSTR w = k95_euro_text(hdc, lpString, cbString, buf, 256);
	BOOL r;
	if (!w)
		return TextOutA(hdc, nXStart, nYStart, lpString, cbString);
	r = TextOutW(hdc, nXStart, nYStart, w, cbString);
	if (w != buf)
	{
		DWORD e = GetLastError();
		HeapFree(GetProcessHeap(), 0, w);
		SetLastError(e);
	}
	return r;
}

/* The other A measuring functions for byte 80h (parity round 5, verify/k98dtxt.c [ext]: 98 SE's GetTextExtentPointA,
 * GetTextExtentExPointA (fit and partial extents) and GetCharWidthA give byte 80h in a TrueType ANSI font the euro
 * glyph's width, 7 in Arial at 13 pixels; 95 gives the box's, 10). Where k95_euro_text converts byte 80h for the
 * DC they measure the W text that is drawn; everything else is 95's own answer. */

/* the euro glyph's width in the DC's font, when k95_euro_text converts byte 80h for this DC (0: it does not) */
static int euro_width(HDC hdc)
{
	static const char c80[1] = { (char) 0x80 };
	WCHAR buf[2];
	LPWSTR w = k95_euro_text(hdc, c80, 1, buf, 2);
	SIZE s;
	DWORD e = GetLastError();
	int r = 0;
	if (w && GetTextExtentPoint32W(hdc, w, 1, &s))
		r = s.cx;
	SetLastError(e);
	return r;
}

static BOOL has80(LPCSTR s, int n)
{
	int i;
	if (!k95_is_win95() || !s || n <= 0 || IsBadReadPtr(s, n))
		return FALSE;
	for (i = 0 ; i < n ; i++)
		if ((BYTE) s[i] == 0x80)
			return TRUE;
	return FALSE;
}

K95API("GDI32", BOOL, GetTextExtentPointA, 16, (HDC hdc, LPCSTR s, int n, LPSIZE size))
{
	if (!has80(s, n) || !euro_width(hdc))
		return GetTextExtentPointA(hdc, s, n, size);
	return k95_extent32A(hdc, s, n, size);
}

/* the partial extents of the converted W text (prefix by prefix; strings up to 512 bytes, longer ones are 95's) */
K95API("GDI32", BOOL, GetTextExtentExPointA, 28, (HDC hdc, LPCSTR s, int n, int maxext, LPINT fit, LPINT dx,
	LPSIZE size))
{
	WCHAR buf[512];
	LPWSTR w;
	SIZE z;
	int i, f = 0;
	if (n > 512 || !has80(s, n) || !euro_width(hdc) || !size)
		return GetTextExtentExPointA(hdc, s, n, maxext, fit, dx, size);
	w = k95_euro_text(hdc, s, n, buf, 512);
	if (!w)
		return GetTextExtentExPointA(hdc, s, n, maxext, fit, dx, size);
	for (i = 0 ; i < n ; i++)
	{
		if (!GetTextExtentPoint32W(hdc, w, i + 1, &z))
			return FALSE;
		if (fit && z.cx > maxext)
			break;                  /* 98 SE fills dx up to the fit only */
		if (dx)
			dx[i] = z.cx;
		f = i + 1;
	}
	if (fit)
		*fit = f;
	return GetTextExtentPoint32W(hdc, w, n, size);
}

/* GetCharWidthA and (kexbases Gdi32) GetCharWidth32A: the euro's width for byte 80h */
extern "C" BOOL k95_charwidthA(HDC hdc, UINT first, UINT last, LPINT buf)
{
	int ew;
	BOOL r = GetCharWidthA(hdc, first, last, buf);
	if (r && k95_is_win95() && buf && first <= 0x80 && last >= 0x80 && last - first < 0x10000 &&
			!IsBadWritePtr(buf + (0x80 - first), sizeof(int)) && (ew = euro_width(hdc)) != 0)
		buf[0x80 - first] = ew;
	return r;
}

K95API("GDI32", BOOL, GetCharWidthA, 16, (HDC hdc, UINT first, UINT last, LPINT buf))
{
	return k95_charwidthA(hdc, first, last, buf);
}
