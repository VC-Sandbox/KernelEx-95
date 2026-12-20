/*
 *  k98dtxt - DrawText and the A text functions around it (GPL v2). Windows 98 SE draws DrawTextA text with its own
 *  code page tables (byte 80h of 1252 = the euro); Windows 95's USER32 exports DrawTextW/DrawTextExW only as "not
 *  implemented" stubs and its GDI converts A text with 95's 1252 (80h = U+0080, the missing-glyph box). KernelEx-95
 *  draws DrawText for the programs it runs with a layout of its own (apilibs/kexbases/k95/k95_drawtext.c); this probe
 *  records what 98 SE answers, so that layout can be held against it line by line.
 *  Prints, into k98dtxt.log beside the EXE (or the file given as the first argument):
 *  - per font (MS Sans Serif, Arial, Courier New, the stock system font): the face GDI selected and its metrics;
 *  - [dt]  DrawTextA and DrawTextW over strings (empty, prefixes &/&&/& at the end, tabs, CR/LF/CR LF/LF CR, long
 *          words, hyphens, a path, a URL, byte 80h/8Eh/9Eh, 0E9h/0FCh, leading/trailing spaces) x 46 format sets
 *          (single line, centre/right/vcentre/bottom, word break, expand tabs + tab stop, no prefix, prefix only,
 *          hide prefix, calc rect, end/path/word ellipsis, modify string, edit control, external leading, no clip,
 *          RTL reading, internal) x a wide and a narrow rectangle: the return value, the last error, the rectangle
 *          afterwards, the string afterwards (DT_MODIFYSTRING; the 4 characters after the terminator start as '~'),
 *          and the drawn pixels of a 256x128 monochrome bitmap (black pixel count, bounding box, FNV-1a hash);
 *  - [cnt] count -1, the length, a part, 0, a NULL string with count 0 (the NULL string in a child process each:
 *          k98dtxt -c <file> <font> <api> <format>; a fault or hang costs that line only);
 *  - [ex]  DrawTextExA/DrawTextExW with no DRAWTEXTPARAMS, with margins and tab length, with cbSize 0 and 24:
 *          the same plus uiLengthDrawn (starts as 0DEADh);
 *  - [map] MM_LOENGLISH (y axis up): return value and rectangles;
 *  - [tab] TabbedTextOutA / GetTabbedTextExtentA (no stops, one stop, three stops, a negative stop, tab origin 0 and
 *          10) with plain and euro strings: the returned extent and the pixels;
 *  - [ext] GetTextExtentPoint32A, GetTextExtentPointA, GetTextExtentExPointA (fit within 40, the partial extents),
 *          GetTextExtentPoint32W and GetCharWidthA/GetCharWidth32A of 80h, 8Eh, 9Eh, 'A';
 *  - [poly] PolyTextOutA with 80h strings, and whether its pixels equal two ExtTextOutA calls;
 *  - [cp]  the DC's current position after DrawTextA/W of prefixed strings (MoveToEx(1, 2) before each call);
 *  - (round 5, after all the lines above) [wid] the extent of each byte 00h-FFh per font, and [rows] the drawn rows
 *          of DrawTextA with DT_WORDBREAK (left, right, centred) in a tall narrow rectangle plus DT_CALCRECT's answer.
 *  - (round 6, after all the lines above) [rows2] the same rows for more strings and rectangles: a path whose first
 *          word is wider than the rectangle with DT_RIGHT, the narrow rectangle at its [dt] place, 64 pixels wide (the
 *          width DT_CALCRECT widens Courier New's long text to) from the top and 80 pixels above it (the lines
 *          below 128); [msw] DT_END_ELLIPSIS with and without DT_MODIFYSTRING (single line, word break) in one-line
 *          rectangles 40 to 80 pixels wide, for strings with and without tabs (the System font's "and\tthe..."
 *          that fits exactly but is cut one character more with DT_MODIFYSTRING).
 *  - (round 7, after all the lines above) [pe7] DT_PATH_ELLIPSIS with DT_END_ELLIPSIS or DT_WORD_ELLIPSIS (with and
 *          without DT_MODIFYSTRING) on word-broken lines without a path separator: the [dt] values and a "pe7rows"
 *          line with the drawn rows; [mc7] end ellipses with DT_MODIFYSTRING and an explicit count 1-3 units shorter
 *          than the string, in one-line rectangles 36 to 76 pixels wide (where the "..." may end).
 *  The W strings are the A strings mapped with 98 SE's code page 1252 (80h = U+20AC, 8Eh = U+017D, 9Eh = U+017E;
 *  the other bytes used are ASCII or Latin-1), written out here so that every system gets the same W text.
 *  Run on stock 98 SE (the reference), on 95 with KernelEx (default mode) and with KernelEx off (95's own answers).
 *    k98dtxt [log]
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98dtxt.exe k98dtxt.c -luser32 -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifndef DT_HIDEPREFIX
#define DT_HIDEPREFIX 0x00100000
#endif
#ifndef DT_PREFIXONLY
#define DT_PREFIXONLY 0x00200000
#endif
#ifndef DT_NOFULLWIDTHCHARBREAK
#define DT_NOFULLWIDTHCHARBREAK 0x00080000
#endif

#define BW 256
#define BH 128

static FILE* g;
static HDC dc;
static HBITMAP bm;
static BYTE bits[BW / 8 * BH];

static const char* const strs[] =
{
	"",
	"Hello",
	"Hello world, this is a fairly long line of text for wrapping",
	"&File",
	"Save &As...",
	"A && B",
	"End&",
	"&&&x",
	"Tab\there\tand\tthere",
	"\tlead tab",
	"Line1\r\nLine2\nLine3\rLine4",
	"Line1\n\r\n\nLine5",
	"Supercalifragilisticexpialidocious",
	"a verylongwordthatdoesnotfitinanarrowrectangle end",
	"Price \x80 12, Z\x8e z\x9e",
	"C:\\Program Files\\Some Folder\\Sub\\file name.txt",
	"http://example.com/a/b/c/d.html",
	"   spaces   around   ",
	"x-y-z hyphen-ated words-here",
	"\x80\x80\x80\x80\x80\x80\x80\x80\x80\x80 euro run",
	"caf\xe9 &\x80uro t\xfcr",
	"Multi word line one\nsecond line is here\nthird",
	"a\tb\t\tc &d\te",
};
#define NSTR (sizeof(strs) / sizeof(strs[0]))

static const struct { UINT f; const char* n; } fls[] =
{
	{ 0, "0" },
	{ DT_SINGLELINE, "SL" },
	{ DT_SINGLELINE | DT_CENTER, "SL|C" },
	{ DT_SINGLELINE | DT_RIGHT, "SL|R" },
	{ DT_SINGLELINE | DT_VCENTER, "SL|VC" },
	{ DT_SINGLELINE | DT_BOTTOM, "SL|B" },
	{ DT_SINGLELINE | DT_CENTER | DT_VCENTER, "SL|C|VC" },
	{ DT_WORDBREAK, "WB" },
	{ DT_WORDBREAK | DT_CENTER, "WB|C" },
	{ DT_WORDBREAK | DT_RIGHT, "WB|R" },
	{ DT_WORDBREAK | DT_VCENTER | DT_BOTTOM, "WB|VC|B" },
	{ DT_WORDBREAK | DT_SINGLELINE, "WB|SL" },
	{ DT_EXPANDTABS, "ET" },
	{ DT_EXPANDTABS | DT_TABSTOP | (4 << 8), "ET|TS4" },
	{ DT_EXPANDTABS | DT_TABSTOP | (12 << 8), "ET|TS12" },
	{ DT_TABSTOP | (4 << 8), "TS4" },
	{ DT_NOPREFIX, "NP" },
	{ DT_PREFIXONLY, "PO" },
	{ DT_HIDEPREFIX, "HP" },
	{ DT_CALCRECT, "CR" },
	{ DT_CALCRECT | DT_SINGLELINE, "CR|SL" },
	{ DT_CALCRECT | DT_WORDBREAK, "CR|WB" },
	{ DT_CALCRECT | DT_WORDBREAK | DT_EXPANDTABS, "CR|WB|ET" },
	{ DT_CALCRECT | DT_SINGLELINE | DT_CENTER | DT_VCENTER, "CR|SL|C|VC" },
	{ DT_CALCRECT | DT_SINGLELINE | DT_BOTTOM | DT_RIGHT, "CR|SL|B|R" },
	{ DT_CALCRECT | DT_RIGHT | DT_WORDBREAK, "CR|R|WB" },
	{ DT_CALCRECT | DT_END_ELLIPSIS | DT_SINGLELINE, "CR|EE|SL" },
	{ DT_END_ELLIPSIS | DT_SINGLELINE, "EE|SL" },
	{ DT_END_ELLIPSIS, "EE" },
	{ DT_END_ELLIPSIS | DT_WORDBREAK, "EE|WB" },
	{ DT_PATH_ELLIPSIS | DT_SINGLELINE, "PE|SL" },
	{ DT_WORD_ELLIPSIS | DT_SINGLELINE, "WE|SL" },
	{ DT_WORD_ELLIPSIS | DT_WORDBREAK, "WE|WB" },
	{ DT_END_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING, "EE|SL|MS" },
	{ DT_PATH_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING, "PE|SL|MS" },
	{ DT_WORD_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING, "WE|SL|MS" },
	{ DT_END_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING, "EE|WB|MS" },
	{ DT_EDITCONTROL | DT_WORDBREAK, "EC|WB" },
	{ DT_EDITCONTROL, "EC" },
	{ DT_EXTERNALLEADING | DT_WORDBREAK, "EL|WB" },
	{ DT_NOCLIP | DT_WORDBREAK, "NC|WB" },
	{ DT_NOCLIP | DT_SINGLELINE | DT_RIGHT, "NC|SL|R" },
	{ DT_RTLREADING | DT_SINGLELINE, "RTL|SL" },
	{ DT_INTERNAL, "IN" },
	{ DT_INTERNAL | DT_CALCRECT | DT_WORDBREAK, "IN|CR|WB" },
	{ DT_NOFULLWIDTHCHARBREAK | DT_WORDBREAK, "NFW|WB" },
	{ DT_WORDBREAK | DT_EXPANDTABS | DT_NOPREFIX | DT_CALCRECT | DT_END_ELLIPSIS, "WB|ET|NP|CR|EE" },
};
#define NFL (sizeof(fls) / sizeof(fls[0]))

static const RECT rects[] = { { 10, 10, 250, 110 }, { 10, 10, 70, 40 } };
static const char* const fonts[] = { "MS Sans Serif", "Arial", "Courier New", NULL };
static const int fheights[] = { -11, -13, -13, 0 };

/* 98 SE's code page 1252 for the bytes the strings use */
static WCHAR a2w(BYTE b)
{
	switch (b) {
	case 0x80: return 0x20ac;
	case 0x8e: return 0x017d;
	case 0x9e: return 0x017e;
	}
	return b;
}

static int towide(const char* s, int n, WCHAR* w)
{
	int i;
	for (i = 0; i < n; i++)
		w[i] = a2w((BYTE) s[i]);
	w[n] = 0;
	return n;
}

static void clear(void)
{
	RECT rc = { 0, 0, BW, BH };
	int mm = SetMapMode(dc, MM_TEXT);     /* the whole bitmap also in MM_LOENGLISH */
	FillRect(dc, &rc, (HBRUSH) GetStockObject(WHITE_BRUSH));
	SetMapMode(dc, mm);
}

/* black pixel count, bounding box and FNV-1a hash of the bitmap */
static void pixels(void)
{
	int x, y, n = 0, l = BW, t = BH, r = -1, b = -1;
	DWORD h = 2166136261u;
	unsigned i;
	GdiFlush();
	memset(bits, 0, sizeof(bits));
	GetBitmapBits(bm, sizeof(bits), bits);
	for (i = 0; i < sizeof(bits); i++)
		h = (h ^ bits[i]) * 16777619u;
	for (y = 0; y < BH; y++)
		for (x = 0; x < BW; x++)
			if (!(bits[y * (BW / 8) + x / 8] & (0x80 >> (x % 8)))) {
				n++;
				if (x < l) l = x;
				if (x > r) r = x;
				if (y < t) t = y;
				if (y > b) b = y;
			}
	if (n)
		fprintf(g, " px %d bb %d,%d,%d,%d h %08lx", n, l, t, r, b, h);
	else
		fprintf(g, " px 0");
}

static void pa(const char* s, int n)
{
	int i;
	fputc('\'', g);
	for (i = 0; i < n; i++) {
		BYTE c = (BYTE) s[i];
		if (c >= 0x20 && c < 0x7f && c != '\\' && c != '\'')
			fputc(c, g);
		else
			fprintf(g, "\\x%02x", c);
	}
	fputc('\'', g);
}

static void pw(const WCHAR* s, int n)
{
	int i;
	fputc('\'', g);
	for (i = 0; i < n; i++) {
		WCHAR c = s[i];
		if (c >= 0x20 && c < 0x7f && c != '\\' && c != '\'')
			fputc(c, g);
		else
			fprintf(g, "\\u%04x", c);
	}
	fputc('\'', g);
}

/* one DrawText call; api 0 A, 1 W, 2 ExA, 3 ExW; cnt -2 = -1 with the string's length for the buffer */
static void one(const char* tag, int api, const char* s, int cnt, const RECT* rin, UINT f, DRAWTEXTPARAMS* dtp)
{
	char ab[128];
	WCHAR wb[128];
	RECT rc = *rin;
	int len = s ? (int) strlen(s) : 0, r, i;
	DWORD e;
	memset(ab, '~', sizeof(ab));
	for (i = 0; i < 128; i++)
		wb[i] = '~';
	if (s) {
		memcpy(ab, s, len + 1);
		towide(s, len, wb);
	}
	if (dtp)
		dtp->uiLengthDrawn = 0xdead;
	clear();
	SetLastError(0);
	switch (api) {
	case 0: r = DrawTextA(dc, s ? ab : NULL, cnt, &rc, f); break;
	case 1: r = DrawTextW(dc, s ? wb : NULL, cnt, &rc, f); break;
	case 2: r = DrawTextExA(dc, s ? ab : NULL, cnt, &rc, f, dtp); break;
	default: r = DrawTextExW(dc, s ? wb : NULL, cnt, &rc, f, dtp); break;
	}
	e = GetLastError();
	fprintf(g, "%s %s = %d err %lu rc %ld,%ld,%ld,%ld", tag, api == 0 ? "A" : api == 1 ? "W" : api == 2 ? "ExA" : "ExW",
		r, e, rc.left, rc.top, rc.right, rc.bottom);
	if (dtp)
		fprintf(g, " drawn %u", dtp->uiLengthDrawn);
	if (s && (f & DT_MODIFYSTRING)) {
		/* the string up to the first '~' after the original terminator (at most len + 5 characters) */
		int m = len + 1;
		if (api & 1) {
			while (m < len + 5 && wb[m] != '~')
				m++;
			fprintf(g, " ms ");
			pw(wb, m);
		} else {
			while (m < len + 5 && ab[m] != '~')
				m++;
			fprintf(g, " ms ");
			pa(ab, m);
		}
	}
	pixels();
	fprintf(g, "\n");
}

static int g_quiet;   /* child: no font line */

static HFONT setfont(int fi)
{
	HFONT f;
	LOGFONTA lf;
	char face[LF_FACESIZE];
	TEXTMETRICA tm;
	if (!fonts[fi]) {
		f = (HFONT) GetStockObject(SYSTEM_FONT);
	} else {
		memset(&lf, 0, sizeof(lf));
		lf.lfHeight = fheights[fi];
		lf.lfCharSet = DEFAULT_CHARSET;
		strcpy(lf.lfFaceName, fonts[fi]);
		f = CreateFontIndirectA(&lf);
	}
	SelectObject(dc, f);
	face[0] = 0;
	GetTextFaceA(dc, sizeof(face), face);
	memset(&tm, 0, sizeof(tm));
	GetTextMetricsA(dc, &tm);
	if (!g_quiet)
		fprintf(g, "font %d '%s' -> '%s' h %ld asc %ld desc %ld int %ld ext %ld ave %ld max %ld pf %02x cs %d\n", fi,
		fonts[fi] ? fonts[fi] : "(SYSTEM_FONT)", face, tm.tmHeight, tm.tmAscent, tm.tmDescent, tm.tmInternalLeading,
		tm.tmExternalLeading, tm.tmAveCharWidth, tm.tmMaxCharWidth, tm.tmPitchAndFamily, tm.tmCharSet);
	return fonts[fi] ? f : NULL;
}

static void dt_matrix(int fi)
{
	unsigned s, k, ri;
	char tag[64];
	for (s = 0; s < NSTR; s++)
		for (k = 0; k < NFL; k++)
			for (ri = 0; ri < 2; ri++) {
				int api;
				for (api = 0; api < 2; api++) {
					sprintf(tag, "dt f%d s%u %s r%u", fi, s, fls[k].n, ri);
					one(tag, api, strs[s], -1, &rects[ri], fls[k].f, NULL);
				}
			}
}

static char g_log[MAX_PATH];
#define CHILD_WAIT 30000

/* child: a fault writes one line and ends the process (no error box on 9x) */
static const char* g_ctag;
static int g_capi;
static LONG WINAPI child_filter(EXCEPTION_POINTERS* e)
{
	if (g) {
		fprintf(g, "%s %s -> fault %08lx\n", g_ctag, g_capi ? "W" : "A", e->ExceptionRecord->ExceptionCode);
		fclose(g);
		g = NULL;
	}
	ExitProcess(e->ExceptionRecord->ExceptionCode);
	return EXCEPTION_EXECUTE_HANDLER;
}

/* parent: "cnt null" (DrawTextA/W with a NULL string and count 0) in a child process that writes its line to
   <log>.tmp; the line is copied into the log, or "child ended with <exit code>" when the child wrote none */
static void run_child(int fi, int api, UINT f)
{
	char self[MAX_PATH], tmp[MAX_PATH + 8], cmd[3 * MAX_PATH + 64], line[512];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	DWORD code = 0xFFFFFFFF;
	FILE* t;
	int got = 0;
	sprintf(tmp, "%s.tmp", g_log);
	DeleteFileA(tmp);
	GetModuleFileNameA(NULL, self, sizeof(self));
	sprintf(cmd, "\"%s\" -c \"%s\" %d %d %u", self, tmp, fi, api, f);
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(si);
	fflush(g);
	if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
		if (WaitForSingleObject(pi.hProcess, CHILD_WAIT) != WAIT_OBJECT_0) {
			TerminateProcess(pi.hProcess, 0xDEADDEAD);   /* hung: never leave it behind */
			WaitForSingleObject(pi.hProcess, 5000);
		}
		GetExitCodeProcess(pi.hProcess, &code);
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);
	}
	t = fopen(tmp, "r");
	if (t) {
		while (fgets(line, sizeof(line), t)) {
			fputs(line, g);
			got = 1;
		}
		fclose(t);
	}
	DeleteFileA(tmp);
	if (!got)
		fprintf(g, "cnt f%d null f%x n=0 %s -> child ended with %08lx\n", fi, f, api ? "W" : "A", code);
}

static void cnt_tests(int fi)
{
	static const int ss[] = { 1, 2, 3, 10, 14 };
	static const UINT ff[] = { 0, DT_CALCRECT, DT_SINGLELINE | DT_CALCRECT, DT_WORDBREAK };
	unsigned i, k;
	int api;
	char tag[64];
	for (i = 0; i < sizeof(ss) / sizeof(ss[0]); i++)
		for (k = 0; k < sizeof(ff) / sizeof(ff[0]); k++)
			for (api = 0; api < 2; api++) {
				const char* s = strs[ss[i]];
				int n = (int) strlen(s);
				sprintf(tag, "cnt f%d s%d f%x n=len", fi, ss[i], ff[k]);
				one(tag, api, s, n, &rects[0], ff[k], NULL);
				sprintf(tag, "cnt f%d s%d f%x n=3", fi, ss[i], ff[k]);
				one(tag, api, s, 3, &rects[0], ff[k], NULL);
				sprintf(tag, "cnt f%d s%d f%x n=0", fi, ss[i], ff[k]);
				one(tag, api, s, 0, &rects[0], ff[k], NULL);
			}
	for (k = 0; k < sizeof(ff) / sizeof(ff[0]); k++)
		for (api = 0; api < 2; api++) {
			/* a NULL string: in a child process, so a fault in USER costs this line only */
			run_child(fi, api, ff[k]);
			sprintf(tag, "cnt f%d empty f%x n=0", fi, ff[k]);
			one(tag, api, "", 0, &rects[0], ff[k], NULL);
		}
}

static void ex_tests(int fi)
{
	static const int ss[] = { 1, 2, 3, 8, 10, 12, 15, 21, 22 };
	static const UINT ff[] = { 0, DT_SINGLELINE, DT_CALCRECT, DT_CALCRECT | DT_WORDBREAK, DT_EXPANDTABS | DT_TABSTOP,
		DT_EXPANDTABS, DT_WORDBREAK | DT_CENTER, DT_SINGLELINE | DT_RIGHT, DT_END_ELLIPSIS | DT_SINGLELINE,
		DT_CALCRECT | DT_SINGLELINE | DT_RIGHT, DT_WORDBREAK | DT_END_ELLIPSIS,
		DT_EXPANDTABS | DT_TABSTOP | DT_CALCRECT | DT_SINGLELINE };
	static const struct { UINT cb; int tab, lm, rm; } ps[] =
		{ { 0xffff, 0, 0, 0 }, { 20, 4, 5, 7 }, { 20, 0, 0, 0 }, { 20, 12, 0, 30 }, { 0, 4, 5, 7 }, { 24, 4, 5, 7 } };
	unsigned i, k, p, ri;
	int api;
	char tag[80];
	for (i = 0; i < sizeof(ss) / sizeof(ss[0]); i++)
		for (k = 0; k < sizeof(ff) / sizeof(ff[0]); k++)
			for (p = 0; p < sizeof(ps) / sizeof(ps[0]); p++)
				for (ri = 0; ri < 2; ri++)
					for (api = 2; api < 4; api++) {
						DRAWTEXTPARAMS d;
						d.cbSize = ps[p].cb;
						d.iTabLength = ps[p].tab;
						d.iLeftMargin = ps[p].lm;
						d.iRightMargin = ps[p].rm;
						sprintf(tag, "ex f%d s%d f%x p%u r%u", fi, ss[i], ff[k], p, ri);
						one(tag, api, strs[ss[i]], -1, &rects[ri], ff[k], ps[p].cb == 0xffff ? NULL : &d);
					}
}

static void map_tests(int fi)
{
	static const int ss[] = { 1, 2, 10, 21 };
	static const UINT ff[] = { 0, DT_CALCRECT, DT_CALCRECT | DT_SINGLELINE, DT_CALCRECT | DT_WORDBREAK, DT_WORDBREAK,
		DT_SINGLELINE | DT_VCENTER, DT_SINGLELINE | DT_BOTTOM, DT_CALCRECT | DT_SINGLELINE | DT_BOTTOM };
	RECT r = { 10, -10, 250, -110 };
	unsigned i, k;
	int api;
	char tag[64];
	SetMapMode(dc, MM_LOENGLISH);
	for (i = 0; i < sizeof(ss) / sizeof(ss[0]); i++)
		for (k = 0; k < sizeof(ff) / sizeof(ff[0]); k++)
			for (api = 0; api < 2; api++) {
				sprintf(tag, "map f%d s%d f%x", fi, ss[i], ff[k]);
				one(tag, api, strs[ss[i]], -1, &r, ff[k], NULL);
			}
	SetMapMode(dc, MM_TEXT);
}

static void tab_tests(int fi)
{
	static const char* const ts[] = { "a\tb\tc", "\x80\t\x80\x80\tx\x8e", "Name\tPrice \x80\t\tEnd", "\t\tlead",
		"no tabs \x80" };
	static const int st1[] = { 40 }, st3[] = { 30, 80, 150 }, stn[] = { 30, -80, 150 };
	static const struct { int n; const int* p; } stops[] = { { 0, NULL }, { 1, st1 }, { 3, st3 }, { 3, stn } };
	unsigned i, k;
	int org;
	for (i = 0; i < sizeof(ts) / sizeof(ts[0]); i++)
		for (k = 0; k < sizeof(stops) / sizeof(stops[0]); k++)
			for (org = 0; org <= 10; org += 10) {
				int n = (int) strlen(ts[i]);
				LONG r;
				DWORD e, x;
				clear();
				SetLastError(0);
				r = TabbedTextOutA(dc, 4 + org, 4, ts[i], n, stops[k].n, (int*) stops[k].p, org);
				e = GetLastError();
				fprintf(g, "tab f%d t%u s%u o%d out = %ld (%d x %d) err %lu", fi, i, k, org, r, LOWORD(r), HIWORD(r), e);
				pixels();
				SetLastError(0);
				x = GetTabbedTextExtentA(dc, ts[i], n, stops[k].n, (int*) stops[k].p);
				e = GetLastError();
				fprintf(g, " ext = %d x %d err %lu\n", LOWORD(x), HIWORD(x), e);
			}
}

static void ext_tests(int fi)
{
	static const char* const es[] = { "\x80", "a\x80" "b", "\x8e\x9e", "abc", "\x80\x80\x80\x80\x80\x80\x80\x80\x80" };
	static const BYTE chs[] = { 0x80, 0x8e, 0x9e, 'A' };
	unsigned i;
	for (i = 0; i < sizeof(es) / sizeof(es[0]); i++) {
		SIZE s1, s2, s3, sw;
		WCHAR w[16];
		int n = (int) strlen(es[i]), fit = -1, dx[16], j;
		BOOL r1, r2, r3, rw;
		memset(&s1, 0, sizeof(s1)); s2 = s3 = sw = s1;
		memset(dx, 0, sizeof(dx));
		r1 = GetTextExtentPoint32A(dc, es[i], n, &s1);
		r2 = GetTextExtentPointA(dc, es[i], n, &s2);
		r3 = GetTextExtentExPointA(dc, es[i], n, 40, &fit, dx, &s3);
		towide(es[i], n, w);
		rw = GetTextExtentPoint32W(dc, w, n, &sw);
		fprintf(g, "ext f%d e%u 32A %d %ldx%ld A %d %ldx%ld ExA %d %ldx%ld fit %d dx", fi, i, r1, s1.cx, s1.cy,
			r2, s2.cx, s2.cy, r3, s3.cx, s3.cy, fit);
		for (j = 0; j < n && j < 16; j++)
			fprintf(g, " %d", dx[j]);
		fprintf(g, " | 32W %d %ldx%ld\n", rw, sw.cx, sw.cy);
	}
	for (i = 0; i < sizeof(chs) / sizeof(chs[0]); i++) {
		int w1 = -1, w2 = -1;
		BOOL r1 = GetCharWidthA(dc, chs[i], chs[i], &w1);
		BOOL r2 = GetCharWidth32A(dc, chs[i], chs[i], &w2);
		fprintf(g, "cw f%d %02x A %d %d 32A %d %d\n", fi, chs[i], r1, w1, r2, w2);
	}
}

static void poly_tests(int fi)
{
	static const char* const ps[] = { "P \x80 1", "Z\x8e z\x9e \x80" };
	POLYTEXTA pt[2];
	DWORD h1, h2;
	BOOL r;
	unsigned i;
	memset(pt, 0, sizeof(pt));
	for (i = 0; i < 2; i++) {
		pt[i].x = 4;
		pt[i].y = 4 + 30 * i;
		pt[i].n = (UINT) strlen(ps[i]);
		pt[i].lpstr = ps[i];
	}
	clear();
	SetLastError(0);
	r = PolyTextOutA(dc, pt, 2);
	fprintf(g, "poly f%d = %d err %lu", fi, r, GetLastError());
	pixels();
	h1 = 2166136261u;
	for (i = 0; i < sizeof(bits); i++)
		h1 = (h1 ^ bits[i]) * 16777619u;
	clear();
	for (i = 0; i < 2; i++)
		ExtTextOutA(dc, pt[i].x, pt[i].y, 0, NULL, pt[i].lpstr, pt[i].n, NULL);
	GdiFlush();
	GetBitmapBits(bm, sizeof(bits), bits);
	h2 = 2166136261u;
	for (i = 0; i < sizeof(bits); i++)
		h2 = (h2 ^ bits[i]) * 16777619u;
	fprintf(g, " %s ExtTextOutA\n", h1 == h2 ? "same as" : "differs from");
}

/* [cp] the DC's current position after DrawText with a prefix (the underline is a line): MoveToEx(1, 2) first */
static void cp_tests(int fi)
{
	static const int ss[] = { 3, 4, 22 };
	static const UINT ff[] = { 0, DT_SINGLELINE, DT_EXPANDTABS, DT_CALCRECT, DT_NOPREFIX };
	unsigned i, k;
	char tag[64];
	for (i = 0; i < sizeof(ss) / sizeof(ss[0]); i++)
		for (k = 0; k < sizeof(ff) / sizeof(ff[0]); k++) {
			int api;
			for (api = 0; api < 2; api++) {
				POINT p = { -1, -1 };
				MoveToEx(dc, 1, 2, NULL);
				sprintf(tag, "cp f%d s%d f%x", fi, ss[i], ff[k]);
				one(tag, api, strs[ss[i]], -1, &rects[0], ff[k], NULL);
				GetCurrentPositionEx(dc, &p);
				fprintf(g, "%s %s cp %ld,%ld\n", tag, api ? "W" : "A", p.x, p.y);
			}
		}
}

/* [wid] (round 5, after all older lines): the extent of every single byte 00h-FFh (GetTextExtentPoint32A), so the
 * DrawText layout can be replayed offline with this font's widths; [rows] the drawn rows of DrawTextA in a tall
 * narrow rectangle (each run of rows with black pixels: first-last row, leftmost-rightmost column), to see which
 * lines 98 SE makes with DT_RIGHT/DT_CENTER and DT_WORDBREAK, and DT_CALCRECT's answer for the same */
static void wid_rows(int fi)
{
	static const int ss[] = { 2, 8, 13, 21 };
	static const UINT ff[] = { DT_WORDBREAK, DT_WORDBREAK | DT_RIGHT, DT_WORDBREAK | DT_CENTER };
	RECT rin = { 10, 0, 70, BH };
	unsigned i, k;
	int b;
	fprintf(g, "wid f%d", fi);
	for (b = 0; b < 256; b++) {
		char c = (char) b;
		SIZE z;
		z.cx = -1;
		GetTextExtentPoint32A(dc, &c, 1, &z);
		fprintf(g, " %ld", z.cx);
	}
	fprintf(g, "\n");
	for (i = 0; i < sizeof(ss) / sizeof(ss[0]); i++)
		for (k = 0; k < sizeof(ff) / sizeof(ff[0]); k++) {
			RECT rc = rin, rcc = rin;
			int r, rc2, x, y, y0 = -1, l = BW, rr = -1;
			char ab[128];
			strcpy(ab, strs[ss[i]]);
			clear();
			r = DrawTextA(dc, ab, -1, &rc, ff[k]);
			rc2 = DrawTextA(dc, ab, -1, &rcc, ff[k] | DT_CALCRECT);
			GdiFlush();
			memset(bits, 0, sizeof(bits));
			GetBitmapBits(bm, sizeof(bits), bits);
			fprintf(g, "rows f%d s%d f%x = %d calc %d rc %ld,%ld,%ld,%ld:", fi, ss[i], ff[k], r, rc2, rcc.left, rcc.top,
				rcc.right, rcc.bottom);
			for (y = 0; y <= BH; y++) {
				int bl = BW, br = -1;
				if (y < BH)
					for (x = 0; x < BW; x++)
						if (!(bits[y * (BW / 8) + x / 8] & (0x80 >> (x % 8)))) {
							if (x < bl) bl = x;
							br = x;
						}
				if (br >= 0) {
					if (y0 < 0)
						y0 = y;
					if (bl < l) l = bl;
					if (br > rr) rr = br;
				} else if (y0 >= 0) {
					fprintf(g, " %d-%d:%d-%d", y0, y - 1, l, rr);
					y0 = -1;
					l = BW;
					rr = -1;
				}
			}
			fprintf(g, "\n");
		}
}

/* [rows2] (round 6) the rows of more DT_WORDBREAK layouts, in the [rows] format with the rectangle's letter;
 * [msw] (round 6) end ellipses with and without DT_MODIFYSTRING in one-line rectangles of each width 40-80 */
static void dump_rows(void)
{
	int x, y, y0 = -1, l = BW, rr = -1;
	GdiFlush();
	memset(bits, 0, sizeof(bits));
	GetBitmapBits(bm, sizeof(bits), bits);
	for (y = 0; y <= BH; y++) {
		int bl = BW, br = -1;
		if (y < BH)
			for (x = 0; x < BW; x++)
				if (!(bits[y * (BW / 8) + x / 8] & (0x80 >> (x % 8)))) {
					if (x < bl) bl = x;
					br = x;
				}
		if (br >= 0) {
			if (y0 < 0)
				y0 = y;
			if (bl < l) l = bl;
			if (br > rr) rr = br;
		} else if (y0 >= 0) {
			fprintf(g, " %d-%d:%d-%d", y0, y - 1, l, rr);
			y0 = -1;
			l = BW;
			rr = -1;
		}
	}
	fprintf(g, "\n");
}

static void rows2_msw(int fi)
{
	static const int ss[] = { 15, 2, 17, 22, 9, 8 };
	static const UINT ff[] = { DT_WORDBREAK, DT_WORDBREAK | DT_RIGHT, DT_WORDBREAK | DT_CENTER };
	static const RECT rr[] = { { 10, 0, 70, 128 }, { 10, 10, 70, 40 }, { 10, 0, 74, 128 }, { 10, -80, 74, 128 } };
	static const char* const ms[] = { "Tab\there\tand\tthere", "and\tthere", "andxthere", "Supercalifragilistic" };
	static const UINT mf[] = { DT_END_ELLIPSIS | DT_SINGLELINE, DT_END_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING,
		DT_END_ELLIPSIS | DT_WORDBREAK, DT_END_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING };
	unsigned i, k, ri;
	int w;
	char tag[64];
	for (i = 0; i < sizeof(ss) / sizeof(ss[0]); i++)
		for (k = 0; k < sizeof(ff) / sizeof(ff[0]); k++)
			for (ri = 0; ri < sizeof(rr) / sizeof(rr[0]); ri++) {
				RECT rc = rr[ri], rcc = rr[ri];
				int r, rc2;
				char ab[128];
				strcpy(ab, strs[ss[i]]);
				clear();
				r = DrawTextA(dc, ab, -1, &rc, ff[k]);
				rc2 = DrawTextA(dc, ab, -1, &rcc, ff[k] | DT_CALCRECT);
				fprintf(g, "rows2 f%d s%d f%x r%c = %d calc %d rc %ld,%ld,%ld,%ld:", fi, ss[i], ff[k], 'A' + ri, r, rc2,
					rcc.left, rcc.top, rcc.right, rcc.bottom);
				dump_rows();
			}
	for (i = 0; i < sizeof(ms) / sizeof(ms[0]); i++)
		for (k = 0; k < sizeof(mf) / sizeof(mf[0]); k++)
			for (w = 40; w <= 80; w++) {
				RECT rc = { 10, 10, 10, 26 };
				rc.right = 10 + w;
				sprintf(tag, "msw f%d m%u f%x w%d", fi, i, mf[k], w);
				one(tag, 0, ms[i], -1, &rc, mf[k], NULL);
			}
}

/* [pe7] (round 7) path ellipsis with an end or word ellipsis on word-broken lines without a separator (the drawn
 * rows follow each [dt]-style line); [mc7] (round 7) DT_MODIFYSTRING end ellipses with an explicit count shorter than
 * the string. Each line is flushed first: a fault in the system's DrawText costs only the rest of the log. */
static void pe7_mc7(int fi)
{
	static const char* const ps[] = { "Hello world, this is a fairly long line of text for wrapping",
		"Supercalifragilisticexpialidocious", "a verylongwordthatdoesnotfitinanarrowrectangle end",
		"andxthere andxthere andxthere" };
	static const UINT pf[] = { DT_PATH_ELLIPSIS | DT_END_ELLIPSIS | DT_WORDBREAK,
		DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS | DT_WORDBREAK,
		DT_PATH_ELLIPSIS | DT_END_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING,
		DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING,
		DT_PATH_ELLIPSIS | DT_END_ELLIPSIS | DT_WORDBREAK | DT_RIGHT };
	static const RECT pr[] = { { 10, 10, 70, 40 }, { 10, 0, 74, 128 } };
	static const char* const ms[] = { "andxthere", "and\tthere", "Supercalifragilistic", "Tab\there\tand\tthere" };
	static const UINT mf[] = { DT_END_ELLIPSIS | DT_SINGLELINE, DT_END_ELLIPSIS | DT_SINGLELINE | DT_MODIFYSTRING,
		DT_END_ELLIPSIS | DT_WORDBREAK | DT_MODIFYSTRING };
	unsigned i, k, ri;
	int w, c;
	char tag[64];
	for (i = 0; i < sizeof(ps) / sizeof(ps[0]); i++)
		for (k = 0; k < sizeof(pf) / sizeof(pf[0]); k++)
			for (ri = 0; ri < sizeof(pr) / sizeof(pr[0]); ri++) {
				fflush(g);
				sprintf(tag, "pe7 f%d p%u f%x r%u", fi, i, pf[k], ri);
				one(tag, 0, ps[i], -1, &pr[ri], pf[k], NULL);
				fprintf(g, "pe7rows f%d p%u f%x r%u:", fi, i, pf[k], ri);
				dump_rows();
			}
	for (i = 0; i < sizeof(ms) / sizeof(ms[0]); i++)
		for (c = 1; c <= 3; c++)
			for (k = 0; k < sizeof(mf) / sizeof(mf[0]); k++)
				for (w = 36; w <= 76; w += 2) {
					RECT rc = { 10, 10, 10, 26 };
					rc.right = 10 + w;
					fflush(g);
					sprintf(tag, "mc7 f%d m%u n-%d f%x w%d", fi, i, c, mf[k], w);
					one(tag, 0, ms[i], (int) strlen(ms[i]) - c, &rc, mf[k], NULL);
				}
}

static void setup_dc(void)
{
	dc = CreateCompatibleDC(NULL);
	bm = CreateBitmap(BW, BH, 1, 1, NULL);
	SelectObject(dc, bm);
	SetTextColor(dc, RGB(0, 0, 0));
	SetBkColor(dc, RGB(255, 255, 255));
	SetBkMode(dc, OPAQUE);
}

/* child: k98dtxt -c <file> <font> <api> <format>: one "cnt null" line into <file> */
static int child_main(char** argv)
{
	char tag[64];
	int fi = atoi(argv[3]), api = atoi(argv[4]);
	UINT f = (UINT) strtoul(argv[5], NULL, 10);
	SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
	if (fi < 0 || fi > 3)
		return 2;
	g = fopen(argv[2], "w");
	if (!g)
		return 1;
	sprintf(tag, "cnt f%d null f%x n=0", fi, f);
	g_ctag = tag;
	g_capi = api;
	SetUnhandledExceptionFilter(child_filter);
	setup_dc();
	g_quiet = 1;
	setfont(fi);
	one(tag, api, NULL, 0, &rects[0], f, NULL);
	fclose(g);
	return 0;
}

int main(int argc, char** argv)
{
	char* log = g_log, *s;
	int fi;
	if (argc >= 6 && !strcmp(argv[1], "-c"))
		return child_main(argv);
	if (argc > 1) {
		lstrcpynA(log, argv[1], MAX_PATH);
	} else {
		GetModuleFileNameA(0, log, MAX_PATH);
		s = strrchr(log, '\\');
		strcpy(s ? s + 1 : log, "k98dtxt.log");
	}
	g = fopen(log, "w");
	if (!g)
		return 1;
	fprintf(g, "k98dtxt version %08lx ACP %u LCID %04lx\n", GetVersion(), GetACP(), GetSystemDefaultLCID());
	setup_dc();
	fprintf(g, "dc tech %d\n", GetDeviceCaps(dc, TECHNOLOGY));
	for (fi = 0; fi < 4; fi++) {
		HFONT f = setfont(fi);
		dt_matrix(fi);
		cnt_tests(fi);
		ex_tests(fi);
		map_tests(fi);
		tab_tests(fi);
		ext_tests(fi);
		poly_tests(fi);
		cp_tests(fi);
		SelectObject(dc, GetStockObject(SYSTEM_FONT));
		if (f)
			DeleteObject(f);
		fflush(g);
	}
	for (fi = 0; fi < 4; fi++) {
		HFONT f;
		g_quiet = 1;
		f = setfont(fi);
		wid_rows(fi);
		SelectObject(dc, GetStockObject(SYSTEM_FONT));
		if (f)
			DeleteObject(f);
	}
	for (fi = 0; fi < 4; fi++) {
		HFONT f;
		g_quiet = 1;
		f = setfont(fi);
		rows2_msw(fi);
		SelectObject(dc, GetStockObject(SYSTEM_FONT));
		if (f)
			DeleteObject(f);
	}
	for (fi = 0; fi < 4; fi++) {
		HFONT f;
		g_quiet = 1;
		f = setfont(fi);
		pe7_mc7(fi);
		SelectObject(dc, GetStockObject(SYSTEM_FONT));
		if (f)
			DeleteObject(f);
	}
	DeleteDC(dc);
	DeleteObject(bm);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
