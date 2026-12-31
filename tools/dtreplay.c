/*
 *  dtreplay - offline replay of verify/k98dtxt.c's DrawTextA/DrawTextExA cases through k95_dtengine.h (GPL v2).
 *  KernelEx 95's DrawText layout is built natively on the build host with a stand-in DC: every byte has the width
 *  a k98dtxt log measured for it ([wid] lines, GetTextExtentPoint32A of each byte; the font lines give height,
 *  ascent, external leading and tmAveCharWidth), extents are sums of those widths, and each ExtTextOut and prefix
 *  underline the layout makes is written out as text. For every [dt], [cnt], [ex], [cp], [rows], [rows2] and [msw]
 *  case of the probe one line comes out in the probe's own format (return value, rectangle, uiLengthDrawn,
 *  DT_MODIFYSTRING buffer) with "SIG" and the drawn segments in place of the pixels, so the values can be held against
 *  a log line by line, and the drawn segments against the pixel hashes of a run whose layout is known (a 95 log of
 *  the same build). [rows]/[rows2] lines give the return value, DT_CALCRECT's answer and the segments, which can be
 *  held against the log's drawn rows (line index = (row - rectangle top) / line height). Round 7's [pe7] and [mc7]
 *  cases come out as [dt]-style lines too ([pe7]'s drawn rows are the log's "pe7rows" lines). tools/dtfuzz.c builds
 *  on this file.
 *  Replaying 98 SE's log with 98 SE's widths checks the layout rules; replaying a 95 log with 95's widths shows
 *  where a difference comes only from the font files (MS Sans Serif's glyph 80h). Not covered: [map] (MM_LOENGLISH).
 *    gcc -O1 -Itools/dtreplay -Iapilibs/kexbases/k95 -o dtreplay tools/dtreplay.c ; ./dtreplay k98dtxt.log
 */
#include <stdio.h>
#include "k95_dtengine.h"

static int W[4][256];                       /* [wid] widths of fonts 0-3 (3: the stock system font) */
static int H[4], ASC[4], EXT[4], AVE[4];
static int cur;                             /* the selected font */
static char sig[8192];                      /* the drawn segments of one call */
static int sl;

BOOL GetTextMetricsA(HDC dc, TEXTMETRICA* tm) { (void) dc; memset(tm, 0, sizeof(*tm)); tm->tmHeight = H[cur]; tm->tmAscent = ASC[cur]; tm->tmExternalLeading = EXT[cur]; tm->tmAveCharWidth = AVE[cur]; return 1; }
int GetGraphicsMode(HDC d) { (void) d; return GM_COMPATIBLE; }
BOOL GetWindowExtEx(HDC d, SIZE* s) { (void) d; s->cx = s->cy = 1; return 1; }
BOOL GetViewportExtEx(HDC d, SIZE* s) { (void) d; s->cx = s->cy = 1; return 1; }
HPEN CreatePen(int a, int b, COLORREF c) { (void) a; (void) b; (void) c; return 200; }
HGDIOBJ SelectObject(HDC d, HGDIOBJ o) { (void) d; if (o >= 100 && o < 104) { int old = cur; cur = (int) o - 100; return 100 + old; } return 200; }
BOOL DeleteObject(HGDIOBJ o) { (void) o; return 1; }
static int mx, my;
BOOL MoveToEx(HDC d, int x, int y, POINT* p) { (void) d; if (p) { p->x = mx; p->y = my; } mx = x; my = y; return 1; }
BOOL LineTo(HDC d, int x, int y) { (void) d; sl += sprintf(sig + sl, "U%d,%d-%d;", mx, my, x); mx = x; my = y; return 1; }
COLORREF GetTextColor(HDC d) { (void) d; return 0; }
HGDIOBJ GetStockObject(int i) { (void) i; return 103; }
HGDIOBJ GetCurrentObject(HDC d, UINT t) { (void) d; (void) t; return 100 + cur; }
/* USER's system font character width: the average of a-z and A-Z of the system font (index 3), rounded */
LONG GetDialogBaseUnits(void) { int i, s = 0; for (i = 0; i < 26; i++) s += W[3]['a' + i] + W[3]['A' + i]; return MAKELONG((s + 26) / 52, H[3]); }
int GetBkMode(HDC d) { (void) d; return OPAQUE; }
BOOL GetTextExtentPoint32W(HDC d, LPCWSTR s, int n, LPSIZE z) { (void) d; (void) s; (void) n; z->cx = z->cy = 0; return 0; }

static BOOL extA(HDC d, LPCSTR s, int n, LPSIZE z) { int i; (void) d; z->cx = 0; for (i = 0; i < n; i++) z->cx += W[cur][(BYTE) s[i]]; z->cy = H[cur]; return 1; }
static BOOL drawA(HDC d, int x, int y, UINT eto, const RECT* rc, LPCSTR s, UINT n, const INT* dx)
{
	UINT i; (void) d; (void) dx;
	if ((eto & ETO_CLIPPED) && (x >= rc->right || y >= rc->bottom)) return 1;
	{ UINT m = n; while (m && s[m - 1] == ' ') m--; if (!m) return 1; }
	sl += sprintf(sig + sl, "T%d,%d", x, y);
	if (eto & ETO_CLIPPED) sl += sprintf(sig + sl, "c%d,%d,%d,%d", rc->left, rc->top, rc->right, rc->bottom);
	while (n && s[n - 1] == ' ') n--;
	if (!n) return 1;
	sig[sl++] = '\'';
	for (i = 0; i < n; i++) { BYTE c = (BYTE) s[i]; if (c >= 0x20 && c < 0x7f && c != '\'' && c != '\\') sig[sl++] = c; else sl += sprintf(sig + sl, "\\x%02x", c); }
	sig[sl++] = '\''; sig[sl++] = ';'; sig[sl] = 0;
	return 1;
}
static const dte_gdi gdi = { extA, drawA, 0, 0 };

static const char* const strs[] = { "", "Hello", "Hello world, this is a fairly long line of text for wrapping", "&File",
	"Save &As...", "A && B", "End&", "&&&x", "Tab\there\tand\tthere", "\tlead tab", "Line1\r\nLine2\nLine3\rLine4",
	"Line1\n\r\n\nLine5", "Supercalifragilisticexpialidocious", "a verylongwordthatdoesnotfitinanarrowrectangle end",
	"Price \x80 12, Z\x8e z\x9e", "C:\\Program Files\\Some Folder\\Sub\\file name.txt", "http://example.com/a/b/c/d.html",
	"   spaces   around   ", "x-y-z hyphen-ated words-here", "\x80\x80\x80\x80\x80\x80\x80\x80\x80\x80 euro run",
	"caf\xe9 &\x80uro t\xfcr", "Multi word line one\nsecond line is here\nthird", "a\tb\t\tc &d\te" };
#define NSTR 23
static const struct { UINT f; const char* n; } fls[] = {
	{ 0, "0" }, { DT_SINGLELINE, "SL" }, { DT_SINGLELINE | DT_CENTER, "SL|C" }, { DT_SINGLELINE | DT_RIGHT, "SL|R" },
	{ DT_SINGLELINE | DT_VCENTER, "SL|VC" }, { DT_SINGLELINE | DT_BOTTOM, "SL|B" }, { DT_SINGLELINE | DT_CENTER | DT_VCENTER, "SL|C|VC" },
	{ DT_WORDBREAK, "WB" }, { DT_WORDBREAK | DT_CENTER, "WB|C" }, { DT_WORDBREAK | DT_RIGHT, "WB|R" },
	{ DT_WORDBREAK | DT_VCENTER | DT_BOTTOM, "WB|VC|B" }, { DT_WORDBREAK | DT_SINGLELINE, "WB|SL" }, { DT_EXPANDTABS, "ET" },
	{ DT_EXPANDTABS | DT_TABSTOP | (4 << 8), "ET|TS4" }, { DT_EXPANDTABS | DT_TABSTOP | (12 << 8), "ET|TS12" },
	{ DT_TABSTOP | (4 << 8), "TS4" }, { DT_NOPREFIX, "NP" }, { DT_PREFIXONLY, "PO" }, { DT_HIDEPREFIX, "HP" },
	{ DT_CALCRECT, "CR" }, { DT_CALCRECT | DT_SINGLELINE, "CR|SL" }, { DT_CALCRECT | DT_WORDBREAK, "CR|WB" },
	{ DT_CALCRECT | DT_WORDBREAK | DT_EXPANDTABS, "CR|WB|ET" }, { DT_CALCRECT | DT_SINGLELINE | DT_CENTER | DT_VCENTER, "CR|SL|C|VC" },
	{ DT_CALCRECT | DT_SINGLELINE | DT_BOTTOM | DT_RIGHT, "CR|SL|B|R" }, { DT_CALCRECT | DT_RIGHT | DT_WORDBREAK, "CR|R|WB" },
	{ DT_CALCRECT | DT_END_ELLIPSIS | DT_SINGLELINE, "CR|EE|SL" }, { DT_END_ELLIPSIS | DT_SINGLELINE, "EE|SL" },
	{ DT_END_ELLIPSIS, "EE" }, { DT_END_ELLIPSIS | DT_WORDBREAK, "EE|WB" }, { DT_PATH_ELLIPSIS | DT_SINGLELINE, "PE|SL" },
	{ DT_WORD_ELLIPSIS | DT_SINGLELINE, "WE|SL" }, { DT_WORD_ELLIPSIS | DT_WORDBREAK, "WE|WB" },
	{ DT_END_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING, "EE|SL|MS" }, { DT_PATH_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING, "PE|SL|MS" },
	{ DT_WORD_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING, "WE|SL|MS" }, { DT_END_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING, "EE|WB|MS" },
	{ DT_EDITCONTROL | DT_WORDBREAK, "EC|WB" }, { DT_EDITCONTROL, "EC" }, { DT_EXTERNALLEADING | DT_WORDBREAK, "EL|WB" },
	{ DT_NOCLIP | DT_WORDBREAK, "NC|WB" }, { DT_NOCLIP | DT_SINGLELINE | DT_RIGHT, "NC|SL|R" }, { DT_RTLREADING | DT_SINGLELINE, "RTL|SL" },
	{ DT_INTERNAL, "IN" }, { DT_INTERNAL | DT_CALCRECT | DT_WORDBREAK, "IN|CR|WB" }, { 0x80000 | DT_WORDBREAK, "NFW|WB" },
	{ DT_WORDBREAK | DT_EXPANDTABS | DT_NOPREFIX | DT_CALCRECT | DT_END_ELLIPSIS, "WB|ET|NP|CR|EE" } };
#define NFL ((int) (sizeof(fls) / sizeof(fls[0])))
static const RECT rects[] = { { 10, 10, 250, 110 }, { 10, 10, 70, 40 } };

static int kDrawTextA(HDC h, LPSTR s, int n, LPRECT rc, UINT f) { DRAWTEXTPARAMS d; dte_tabparams(&f, &d); return dte_DrawTextExA(&gdi, h, s, n, rc, f, &d); }

static void pa(const char* s, int n)
{
	int i; putchar('\'');
	for (i = 0; i < n; i++) { unsigned char c = (unsigned char) s[i]; if (c >= 0x20 && c < 0x7f && c != '\\' && c != '\'') putchar(c); else printf("\\x%02x", c); }
	putchar('\'');
}

static void one(const char* tag, int api, const char* s, int cnt, const RECT* rin, UINT f, DRAWTEXTPARAMS* dtp)
{
	char ab[128]; RECT rc = *rin; int len = s ? (int) strlen(s) : 0, r;
	memset(ab, '~', sizeof(ab));
	if (s) memcpy(ab, s, len + 1);
	if (dtp) dtp->uiLengthDrawn = 0xdead;
	sl = 0; sig[0] = 0;
	r = api == 0 ? kDrawTextA(100 + cur, s ? ab : NULL, cnt, &rc, f) : dte_DrawTextExA(&gdi, 100 + cur, s ? ab : NULL, cnt, &rc, f, dtp);
	printf("%s %s = %d err 0 rc %d,%d,%d,%d", tag, api == 0 ? "A" : "ExA", r, rc.left, rc.top, rc.right, rc.bottom);
	if (dtp) printf(" drawn %u", dtp->uiLengthDrawn);
	if (s && (f & DT_MODIFYSTRING)) { int m = len + 1; while (m < len + 5 && ab[m] != '~') m++; printf(" ms "); pa(ab, m); }
	printf(" SIG %s\n", sig);
}

int main(int argc, char** argv)
{
	FILE* lf = argc > 1 ? fopen(argv[1], "r") : NULL; char line[4096]; int fi, s, k, ri, i;
	if (!lf) { fprintf(stderr, "dtreplay <k98dtxt.log>\n"); return 1; }
	while (fgets(line, sizeof(line), lf)) {
		int f, h, a, d, in, e, av;
		char* p;
		if (sscanf(line, "font %d", &f) == 1 && (p = strstr(line, " h ")) && sscanf(p, " h %d asc %d desc %d int %d ext %d ave %d", &h, &a, &d, &in, &e, &av) == 6) { H[f] = h; ASC[f] = a; EXT[f] = e; AVE[f] = av; }
		if (!strncmp(line, "wid f", 5)) { int off, n = 0; f = line[5] - '0'; p = line + 7; for (i = 0; i < 256; i++) { sscanf(p, "%d%n", &W[f][i], &off); p += off; n++; } }
	}
	for (fi = 0; fi < 4; fi++) {
		char tag[80];
		cur = fi;
		for (s = 0; s < NSTR; s++) for (k = 0; k < NFL; k++) for (ri = 0; ri < 2; ri++) {
			sprintf(tag, "dt f%d s%d %s r%d", fi, s, fls[k].n, ri); one(tag, 0, strs[s], -1, &rects[ri], fls[k].f, NULL);
		}
		{ static const int ss[] = { 1, 2, 3, 10, 14 }; static const UINT ff[] = { 0, DT_CALCRECT, DT_SINGLELINE | DT_CALCRECT, DT_WORDBREAK };
		for (i = 0; i < 5; i++) for (k = 0; k < 4; k++) { const char* t = strs[ss[i]]; int n = (int) strlen(t);
			sprintf(tag, "cnt f%d s%d f%x n=len", fi, ss[i], ff[k]); one(tag, 0, t, n, &rects[0], ff[k], NULL);
			sprintf(tag, "cnt f%d s%d f%x n=3", fi, ss[i], ff[k]); one(tag, 0, t, 3, &rects[0], ff[k], NULL);
			sprintf(tag, "cnt f%d s%d f%x n=0", fi, ss[i], ff[k]); one(tag, 0, t, 0, &rects[0], ff[k], NULL); }
		for (k = 0; k < 4; k++) { sprintf(tag, "cnt f%d empty f%x n=0", fi, ff[k]); one(tag, 0, "", 0, &rects[0], ff[k], NULL); } }
		{ static const int ss[] = { 1, 2, 3, 8, 10, 12, 15, 21, 22 };
		static const UINT ff[] = { 0, DT_SINGLELINE, DT_CALCRECT, DT_CALCRECT | DT_WORDBREAK, DT_EXPANDTABS | DT_TABSTOP,
			DT_EXPANDTABS, DT_WORDBREAK | DT_CENTER, DT_SINGLELINE | DT_RIGHT, DT_END_ELLIPSIS | DT_SINGLELINE,
			DT_CALCRECT | DT_SINGLELINE | DT_RIGHT, DT_WORDBREAK | DT_END_ELLIPSIS, DT_EXPANDTABS | DT_TABSTOP | DT_CALCRECT | DT_SINGLELINE };
		static const struct { UINT cb; int tab, lm, rm; } ps[] = { { 0xffff, 0, 0, 0 }, { 20, 4, 5, 7 }, { 20, 0, 0, 0 }, { 20, 12, 0, 30 }, { 0, 4, 5, 7 }, { 24, 4, 5, 7 } };
		int p;
		for (i = 0; i < 9; i++) for (k = 0; k < 12; k++) for (p = 0; p < 6; p++) for (ri = 0; ri < 2; ri++) {
			DRAWTEXTPARAMS d; d.cbSize = ps[p].cb; d.iTabLength = ps[p].tab; d.iLeftMargin = ps[p].lm; d.iRightMargin = ps[p].rm;
			sprintf(tag, "ex f%d s%d f%x p%u r%u", fi, ss[i], ff[k], p, ri);
			one(tag, 2, strs[ss[i]], -1, &rects[ri], ff[k], ps[p].cb == 0xffff ? NULL : &d); } }
		{ static const int ss[] = { 3, 4, 22 }; static const UINT ff[] = { 0, DT_SINGLELINE, DT_EXPANDTABS, DT_CALCRECT, DT_NOPREFIX };
		for (i = 0; i < 3; i++) for (k = 0; k < 5; k++) { sprintf(tag, "cp f%d s%d f%x", fi, ss[i], ff[k]); one(tag, 0, strs[ss[i]], -1, &rects[0], ff[k], NULL); } }
		{ static const int ss[] = { 2, 8, 13, 21 }; static const UINT ff[] = { DT_WORDBREAK, DT_WORDBREAK | DT_RIGHT, DT_WORDBREAK | DT_CENTER };
		RECT rin = { 10, 0, 70, 128 };
		for (i = 0; i < 4; i++) for (k = 0; k < 3; k++) { RECT rc = rin; char ab[128]; int r, r2; strcpy(ab, strs[ss[i]]);
			sl = 0; sig[0] = 0; r = kDrawTextA(100 + cur, ab, -1, &rc, ff[k]); printf("rows f%d s%d f%x = %d SIG %s", fi, ss[i], ff[k], r, sig);
			rc = rin; sl = 0; r2 = kDrawTextA(100 + cur, ab, -1, &rc, ff[k] | DT_CALCRECT);
			printf(" calc %d rc %d,%d,%d,%d\n", r2, rc.left, rc.top, rc.right, rc.bottom); } }
		{ static const int ss[] = { 15, 2, 17, 22, 9, 8 }; static const UINT ff[] = { DT_WORDBREAK, DT_WORDBREAK | DT_RIGHT, DT_WORDBREAK | DT_CENTER };
		static const RECT rr[] = { { 10, 0, 70, 128 }, { 10, 10, 70, 40 }, { 10, 0, 74, 128 }, { 10, -80, 74, 128 } };
		static const char* const ms[] = { "Tab\there\tand\tthere", "and\tthere", "andxthere", "Supercalifragilistic" };
		static const UINT mf[] = { DT_END_ELLIPSIS | DT_SINGLELINE, DT_END_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING,
			DT_END_ELLIPSIS | DT_WORDBREAK, DT_END_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING };
		int w;
		for (i = 0; i < 6; i++) for (k = 0; k < 3; k++) for (ri = 0; ri < 4; ri++) { RECT rc = rr[ri]; char ab[128]; int r, r2; strcpy(ab, strs[ss[i]]);
			sl = 0; sig[0] = 0; r = kDrawTextA(100 + cur, ab, -1, &rc, ff[k]); printf("rows2 f%d s%d f%x r%c = %d SIG %s", fi, ss[i], ff[k], 'A' + ri, r, sig);
			rc = rr[ri]; sl = 0; r2 = kDrawTextA(100 + cur, ab, -1, &rc, ff[k] | DT_CALCRECT);
			printf(" calc %d rc %d,%d,%d,%d\n", r2, rc.left, rc.top, rc.right, rc.bottom); }
		for (i = 0; i < 4; i++) for (k = 0; k < 4; k++) for (w = 40; w <= 80; w++) { RECT rc = { 10, 10, 10, 26 }; rc.right = 10 + w;
			sprintf(tag, "msw f%d m%d f%x w%d", fi, i, mf[k], w); one(tag, 0, ms[i], -1, &rc, mf[k], NULL); } }
		{ static const char* const ps[] = { "Hello world, this is a fairly long line of text for wrapping", "Supercalifragilisticexpialidocious",
			"a verylongwordthatdoesnotfitinanarrowrectangle end", "andxthere andxthere andxthere" };
		static const UINT pf[] = { DT_PATH_ELLIPSIS | DT_END_ELLIPSIS | DT_WORDBREAK, DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS | DT_WORDBREAK,
			DT_PATH_ELLIPSIS | DT_END_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING, DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING,
			DT_PATH_ELLIPSIS | DT_END_ELLIPSIS | DT_WORDBREAK | DT_RIGHT };
		static const RECT pr[] = { { 10, 10, 70, 40 }, { 10, 0, 74, 128 } };
		static const char* const ms[] = { "andxthere", "and\tthere", "Supercalifragilistic", "Tab\there\tand\tthere" };
		static const UINT mf[] = { DT_END_ELLIPSIS | DT_SINGLELINE, DT_END_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING,
			DT_END_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING };
		int w, c;
		for (i = 0; i < 4; i++) for (k = 0; k < 5; k++) for (ri = 0; ri < 2; ri++) {
			sprintf(tag, "pe7 f%d p%d f%x r%d", fi, i, pf[k], ri); one(tag, 0, ps[i], -1, &pr[ri], pf[k], NULL); }
		for (i = 0; i < 4; i++) for (c = 1; c <= 3; c++) for (k = 0; k < 3; k++) for (w = 36; w <= 76; w += 2) { RECT rc = { 10, 10, 10, 26 };
			rc.right = 10 + w; sprintf(tag, "mc7 f%d m%d n-%d f%x w%d", fi, i, c, mf[k], w); one(tag, 0, ms[i], (int) strlen(ms[i]) - c, &rc, mf[k], NULL); } }
	}
	return 0;
}
