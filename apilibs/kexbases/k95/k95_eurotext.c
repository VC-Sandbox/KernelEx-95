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
 *  - and the string has a byte that KernelEx's 1252 table maps differently from 95's own (80h, 8Eh, 9Eh - found at
 *    run time by comparing the two tables); any other string goes to 95's A function unchanged.
 *  ExtTextOutA with ETO_GLYPH_INDEX (glyph numbers, no text) is never converted.
 *  Not covered: DrawTextA (95's USER32 DrawTextW/DrawTextExW are "not implemented" stubs and MSLU's go through the
 *  ANSI code page again), TabbedTextOutA, PolyTextOutA, and the A measuring functions (GetTextExtentPoint32A,
 *  GetCharWidthA, ...): they keep 95's answers - 98 SE's for them are not measured.
 *  Windows 98/ME: none of this (k95_is_win95 / 95 tables).
 */

#include "k95.h"
#include <string.h>

int WINAPI MultiByteToWideChar_new(UINT, DWORD, LPCSTR, int, LPWSTR, int);   /* Kernel32/widecharconv.c */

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
	for (i = 0 ; i < n ; i++)
	{
		BYTE b = (BYTE) s[i];
		if ((diff1252[b / 32] >> (b % 32)) & 1)
			break;
	}
	if (i == n)
		return NULL;
	e = GetLastError();
	if (GetDeviceCaps(hdc, TECHNOLOGY) != DT_RASDISPLAY || GetTextCharset(hdc) != ANSI_CHARSET ||
			!GetTextMetricsA(hdc, &tm) || !(tm.tmPitchAndFamily & TMPF_TRUETYPE))
	{
		SetLastError(e);
		return NULL;
	}
	w = n <= bufn ? buf : (LPWSTR) HeapAlloc(GetProcessHeap(), 0, n * sizeof(WCHAR));
	if (w && MultiByteToWideChar_new(1252, 0, s, n, w, n) != n)
	{
		if (w != buf)
			HeapFree(GetProcessHeap(), 0, w);
		w = NULL;
	}
	SetLastError(e);
	return w;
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
