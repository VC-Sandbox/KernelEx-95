/*
 *  k98usps - what Windows 98 SE's ScriptStringOut draws (GPL v2): the pixels of a password string (SSA_PASSWORD), of
 *  a selection (iMinSel..iMaxSel) and of a hot key (SSA_HOTKEY) as text art, beside ExtTextOutW of candidate password
 *  characters, so that the Windows 95 USP10.DLL can draw the same.
 *    k98usps [dll] [log]
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98usps.exe k98usps.c -lgdi32
 */
#include <windows.h>
#include <usp10.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static HDC dc;
static BYTE* bits;
#define BW 128
#define BH 20

static void clear(void)
{
	GdiFlush();
	memset(bits, 0xff, BW * BH * 3);
}

static void art(const char* title)
{
	int x, y;
	GdiFlush();
	fprintf(g, "-- %s\n", title);
	for (y = BH - 1; y >= 0; y--)
	{
		char line[BW + 1];
		for (x = 0; x < BW; x++)
		{
			BYTE* p = bits + (y * BW + x) * 3;
			DWORD c = RGB(p[2], p[1], p[0]);
			line[x] = c == RGB(255, 255, 255) ? '.' : c == RGB(0, 0, 128) ? '#' : c == RGB(255, 255, 0) ? 'y' :
				c == GetSysColor(COLOR_HIGHLIGHT) ? 'H' : c == GetSysColor(COLOR_HIGHLIGHTTEXT) ? 'T' : '?';
		}
		line[BW] = 0;
		fprintf(g, "%s\n", line);
	}
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	HMODULE usp;
	BITMAPINFO bi;
	HFONT hf;
	__typeof__(&ScriptStringAnalyse) pAnalyse;
	__typeof__(&ScriptStringOut) pOut;
	__typeof__(&ScriptStringFree) pFree;
	static const struct { const WCHAR* s; int n; DWORD fl; int sel0, sel1; const char* name; } cs[] = {
		{ L"pass", 4, SSA_GLYPHS | SSA_PASSWORD, 0, 0, "password" },
		{ L"Hello world", 11, SSA_GLYPHS, 2, 5, "selection 2-5" },
		{ L"Hello world", 11, SSA_GLYPHS, 0, 11, "selection all" },
		{ L"&File", 5, SSA_GLYPHS | SSA_HOTKEY, 0, 0, "hotkey" },
		{ L"abc \x05e9\x05dc\x05d5\x05dd 123", 12, SSA_GLYPHS, 3, 6, "bidi selection 3-6" },
	};
	static const WCHAR cand[] = { '*', 0x2022, 0x25cf, 'x', '#', 0x00b7 };
	int i;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98usps.log");
	g = fopen(argc > 2 ? argv[2] : log, "w");
	if (!g) return 1;
	usp = LoadLibraryA(argc > 1 ? argv[1] : "USP10.DLL");
	if (!usp) return 2;
	pAnalyse = (void*) GetProcAddress(usp, "ScriptStringAnalyse");
	pOut = (void*) GetProcAddress(usp, "ScriptStringOut");
	pFree = (void*) GetProcAddress(usp, "ScriptStringFree");
	dc = CreateCompatibleDC(NULL);
	memset(&bi, 0, sizeof bi);
	bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = BW; bi.bmiHeader.biHeight = BH;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24;
	SelectObject(dc, CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**) &bits, NULL, 0));
	SetBkColor(dc, RGB(255, 255, 0));
	SetTextColor(dc, RGB(0, 0, 128));
	hf = CreateFontA(-16, 0, 0, 0, 400, 0, 0, 0, ANSI_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, "Arial");
	SelectObject(dc, hf);
	fprintf(g, "k98usps version %08lx highlight %06lx text %06lx\n", GetVersion(), GetSysColor(COLOR_HIGHLIGHT),
		GetSysColor(COLOR_HIGHLIGHTTEXT));
	for (i = 0; i < (int) (sizeof cs / sizeof cs[0]); i++)
	{
		SCRIPT_STRING_ANALYSIS ssa = NULL;
		HRESULT hr = pAnalyse(dc, cs[i].s, cs[i].n, cs[i].n * 2 + 16, -1, cs[i].fl, 0, NULL, NULL, NULL, NULL, NULL, &ssa);
		clear();
		if (hr == 0)
		{
			hr = pOut(ssa, 1, 1, 0, NULL, cs[i].sel0, cs[i].sel1, FALSE);
			pFree(&ssa);
		}
		fprintf(g, "%s hr=%lx\n", cs[i].name, hr);
		art(cs[i].name);
	}
	for (i = 0; i < (int) (sizeof cand / sizeof cand[0]); i++)
	{
		char t[32];
		SIZE sz;
		clear();
		ExtTextOutW(dc, 1, 1, 0, NULL, &cand[i], 1, NULL);
		GetTextExtentPoint32W(dc, &cand[i], 1, &sz);
		sprintf(t, "char %04x width %ld", cand[i], sz.cx);
		art(t);
	}
	fclose(g);
	return 0;
}
