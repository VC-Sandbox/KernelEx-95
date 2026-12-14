/*
 *  k98uspk - the kashida glyph of Windows 98 SE's Uniscribe (GPL v2): ScriptGetFontProperties (wgKashida,
 *  iKashidaWidth) for several fonts and sizes, next to what the font itself offers - the 'cmap' glyph of U+0640
 *  (ScriptGetCMap), the extender glyphs its OpenType JSTF table lists per script and their widths
 *  (ScriptGetGlyphABCWidth) - so the rule Windows 98 uses to pick one can be checked on more than Arial 16.
 *    k98uspk [dll] [log]      (default USP10.DLL and k98uspk.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98uspk.exe k98uspk.c -lgdi32
 */
#include <windows.h>
#include <usp10.h>
#include <stdio.h>
#include <string.h>

static FILE* g;

static WORD be16(const BYTE* p) { return (WORD) ((p[0] << 8) | p[1]); }

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	HMODULE usp;
	HDC dc;
	int f, h;
	__typeof__(&ScriptGetFontProperties) pProps;
	__typeof__(&ScriptGetCMap) pCMap;
	__typeof__(&ScriptGetGlyphABCWidth) pABC;
	__typeof__(&ScriptFreeCache) pFree;
	static const char* faces[] = { "Arial", "Times New Roman", "Courier New", "Tahoma", "Microsoft Sans Serif",
		"Simplified Arabic", "Traditional Arabic", "Arabic Transparent", "Andalus", "Tahoma Bold", "MS Sans Serif" };
	static const int heights[] = { -11, -16, -24, -48 };
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98uspk.log");
	g = fopen(argc > 2 ? argv[2] : log, "w");
	if (!g) return 1;
	usp = LoadLibraryA(argc > 1 ? argv[1] : "USP10.DLL");
	fprintf(g, "k98uspk version %08lx load %s\n", GetVersion(), usp ? "ok" : "failed");
	if (!usp) return 2;
	pProps = (void*) GetProcAddress(usp, "ScriptGetFontProperties");
	pCMap = (void*) GetProcAddress(usp, "ScriptGetCMap");
	pABC = (void*) GetProcAddress(usp, "ScriptGetGlyphABCWidth");
	pFree = (void*) GetProcAddress(usp, "ScriptFreeCache");
	dc = CreateCompatibleDC(NULL);
	for (f = 0; f < (int) (sizeof faces / sizeof faces[0]); f++)
		for (h = 0; h < (int) (sizeof heights / sizeof heights[0]); h++)
		{
			HFONT hf = CreateFontA(heights[h], 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0,
				faces[f]);
			HGDIOBJ old = SelectObject(dc, hf);
			SCRIPT_CACHE sc = NULL;
			SCRIPT_FONTPROPERTIES fp;
			char face[64] = "";
			WORD k640 = 0xcccc;
			HRESULT hr, h2;
			DWORD len;
			GetTextFaceA(dc, sizeof face, face);
			memset(&fp, 0xcc, sizeof fp);
			fp.cBytes = 16;
			hr = pProps(dc, &sc, &fp);
			h2 = pCMap(dc, &sc, L"\x0640", 1, 0, &k640);
			fprintf(g, "font %s %d (%s) props hr=%lx blank=%x default=%x invalid=%x kashida=%x width=%d cmap0640 hr=%lx g=%x",
				faces[f], heights[h], face, hr, fp.wgBlank, fp.wgDefault, fp.wgInvalid, fp.wgKashida, fp.iKashidaWidth,
				h2, k640);
			len = GetFontData(dc, 0x4654534a /* 'JSTF' */, 0, NULL, 0);
			if (len == GDI_ERROR || len < 6 || len > 0x100000)
				fprintf(g, " jstf none\n");
			else
			{
				BYTE* t = (BYTE*) HeapAlloc(GetProcessHeap(), 0, len);
				int i, n;
				GetFontData(dc, 0x4654534a, 0, t, len);
				n = be16(t + 4);
				fprintf(g, " jstf len=%lu scripts=%d\n", len, n);
				for (i = 0; i < n && 12 + 6 * (DWORD) i <= len; i++)
				{
					DWORD so = be16(t + 10 + 6 * i), eo = so + 2 <= len ? be16(t + so) : 0;
					fprintf(g, "   script %.4s extenders", (const char*) t + 6 + 6 * i);
					if (eo && so + eo + 2 <= len)
					{
						int k, c = be16(t + so + eo);
						for (k = 0; k < c && so + eo + 4 + 2 * (DWORD) k <= len; k++)
						{
							WORD gl = be16(t + so + eo + 2 + 2 * k);
							ABC abc;
							HRESULT h3;
							memset(&abc, 0xcc, sizeof abc);
							h3 = pABC(dc, &sc, gl, &abc);
							fprintf(g, " %x(hr=%lx %d,%u,%d)", gl, h3, abc.abcA, abc.abcB, abc.abcC);
						}
					}
					fprintf(g, "\n");
				}
				HeapFree(GetProcessHeap(), 0, t);
			}
			pFree(&sc);
			SelectObject(dc, old);
			DeleteObject(hf);
		}
	fclose(g);
	return 0;
}
