/*
 *  k98euro - the euro sign and year-2000 dates (GPL v2). Windows 98 SE has the euro in code page 1252 (80h =
 *  U+20AC, 8Eh/9Eh = Z/z with caron), euro-enabled fonts and Microsoft's year-2000 fixes. Windows 95's 1252 has
 *  none of the three (80h = U+0080) and its 1996 ARIAL.TTF has no euro glyph. On Windows 95 KernelEx converts
 *  1252 with 98's table for the programs it runs (k95/k95cp.c); the fonts are Microsoft's (the euro update).
 *  Prints: the conversions (CP_ACP and 1252), for Arial / Times New Roman / Courier New / Tahoma / Verdana /
 *  MS Sans Serif whether the font has a euro glyph (the euro drawn with TextOutW compared with an unassigned
 *  character and with nothing), the face GDI really selected, and GetDateFormatA / GetDateFormatW for
 *  1999-12-31, 2000-02-29, 2000-03-01, 1900-02-29 (invalid) with short, long and explicit formats.
 *  Run on stock 98 SE and on 95 with KernelEx (and with KernelEx off); compare k98euro.log line by line.
 *    k98euro          (log k98euro.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98euro.exe k98euro.c -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;

static void conv(UINT cp)
{
	static const char m[] = "\x80\x8e\x9e";
	static const WCHAR w[] = { 0x20ac, 0x017d, 0x017e, 0 };
	WCHAR o[4];
	char b[4];
	BOOL used = 7;
	int r, i;
	memset(o, 0xcc, sizeof(o));
	r = MultiByteToWideChar(cp, 0, m, 3, o, 4);
	fprintf(g, "cp %u m2w 80 8e 9e = %d:", cp, r);
	for (i = 0; i < 3; i++)
		fprintf(g, " %04x", o[i]);
	memset(b, 0xcc, sizeof(b));
	r = WideCharToMultiByte(cp, 0, w, 3, b, 4, NULL, &used);
	fprintf(g, " | w2m 20ac 017d 017e = %d used %d:", r, used);
	for (i = 0; i < 3; i++)
		fprintf(g, " %02x", (unsigned char) b[i]);
	fprintf(g, "\n");
}

/* a hash of the pixels of one character drawn in a 64x64 monochrome bitmap */
static DWORD draw(HDC dc, HBITMAP bm, WCHAR c, BOOL ansi)
{
	BYTE bits[64 * 8];
	RECT rc = { 0, 0, 64, 64 };
	DWORD h = 2166136261u;
	int i;
	FillRect(dc, &rc, (HBRUSH) GetStockObject(WHITE_BRUSH));
	if (ansi) {
		char a = (char) c;
		TextOutA(dc, 4, 4, &a, 1);
	} else if (c)
		TextOutW(dc, 4, 4, &c, 1);
	GdiFlush();
	memset(bits, 0, sizeof(bits));
	GetBitmapBits(bm, sizeof(bits), bits);
	for (i = 0; i < (int) sizeof(bits); i++)
		h = (h ^ bits[i]) * 16777619u;
	return h;
}

static void font(const char* face)
{
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bm = CreateBitmap(64, 64, 1, 1, NULL);
	HFONT f, old;
	LOGFONTA lf;
	char got[LF_FACESIZE];
	DWORD he, hx, hn, ha;
	SelectObject(dc, bm);
	memset(&lf, 0, sizeof(lf));
	lf.lfHeight = -40;
	lf.lfCharSet = DEFAULT_CHARSET;
	strcpy(lf.lfFaceName, face);
	f = CreateFontIndirectA(&lf);
	old = (HFONT) SelectObject(dc, f);
	got[0] = 0;
	GetTextFaceA(dc, sizeof(got), got);
	he = draw(dc, bm, 0x20ac, FALSE);
	hx = draw(dc, bm, 0x0378, FALSE);
	hn = draw(dc, bm, 0, FALSE);
	ha = draw(dc, bm, 0x80, TRUE);
	fprintf(g, "font '%s' -> '%s': euro %s (W %s, A 80h %s)\n", face, got,
		he != hx && he != hn ? "drawn" : "missing", he == hx ? "=unassigned" : he == hn ? "=blank" : "own",
		ha == he ? "=euro" : ha == hx ? "=unassigned" : ha == hn ? "=blank" : "other");
	SelectObject(dc, old);
	DeleteObject(f);
	DeleteDC(dc);
	DeleteObject(bm);
}

static void date(WORD y, WORD m, WORD d)
{
	static const char* fmts[] = { NULL, NULL, "yy-MM-dd", "yyyy-MM-dd", "dddd d MMMM yyyy", "gg yyyy" };
	SYSTEMTIME st;
	char out[128];
	WCHAR wout[128];
	int i, r;
	DWORD e;
	memset(&st, 0, sizeof(st));
	st.wYear = y;
	st.wMonth = m;
	st.wDay = d;
	for (i = 0; i < 6; i++) {
		out[0] = 0;
		SetLastError(0);
		r = GetDateFormatA(LOCALE_SYSTEM_DEFAULT, i == 0 ? DATE_SHORTDATE : i == 1 ? DATE_LONGDATE : 0, &st,
			fmts[i], out, sizeof(out));
		e = GetLastError();
		fprintf(g, "date %04u-%02u-%02u fmt %d = %d err %lu '%s'\n", y, m, d, i, r, e, r ? out : "");
	}
	wout[0] = 0;
	SetLastError(0);
	r = GetDateFormatW(LOCALE_SYSTEM_DEFAULT, 0, &st, L"yyyy-MM-dd", wout, 128);
	e = GetLastError();
	fprintf(g, "dateW %04u-%02u-%02u = %d err %lu", y, m, d, r, e);
	for (i = 0; r > 0 && i < r - 1 && i < 12; i++)
		fprintf(g, " %04x", wout[i]);
	fprintf(g, "\n");
}

int main(void)
{
	char log[MAX_PATH], *s;
	static const char* faces[] = { "Arial", "Times New Roman", "Courier New", "Tahoma", "Verdana",
		"MS Sans Serif", "Microsoft Sans Serif" };
	unsigned i;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\');
	strcpy(s + 1, "k98euro.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	fprintf(g, "k98euro version %08lx ACP %u LCID %04lx\n", GetVersion(), GetACP(), GetSystemDefaultLCID());
	conv(CP_ACP);
	conv(1252);
	for (i = 0; i < sizeof(faces) / sizeof(faces[0]); i++)
		font(faces[i]);
	date(1999, 12, 31);
	date(2000, 2, 29);
	date(2000, 3, 1);
	date(1900, 2, 29);
	date(2000, 2, 30);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
