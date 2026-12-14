/*
 *  k98uspd - digit substitution of Windows 98 SE's Uniscribe (GPL v2): ScriptRecordDigitSubstitution and
 *  ScriptApplyDigitSubstitution for many locales, then ScriptItemize of texts with digits for every combination of
 *  fDigitSubstitute, fContextDigits, fArabicNumContext, the paragraph level and uDefaultLanguage, and ScriptShape
 *  of each digit item (glyphs, or the error) in Arial and Tahoma, so that the Windows 95 USP10.DLL can answer the
 *  same. One line per call; a 98 log and a 95 log are compared line by line.
 *    k98uspd [dll] [log]      (default USP10.DLL and k98uspd.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98uspd.exe k98uspd.c -lgdi32
 */
#include <windows.h>
#include <usp10.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static HDC dc;
static __typeof__(&ScriptItemize) pItemize;
static __typeof__(&ScriptShape) pShape;
static __typeof__(&ScriptFreeCache) pFreeCache;
static __typeof__(&ScriptRecordDigitSubstitution) pRecord;
static __typeof__(&ScriptApplyDigitSubstitution) pApply;

static void bytes(const char* tag, const void* v, int n)
{
	int i;
	fprintf(g, " %s=", tag);
	for (i = 0; i < n; i++) fprintf(g, "%02x", ((const BYTE*) v)[i]);
}

static const struct { const char* name; const WCHAR* s; } texts[] = {
	{ "digits", L"123" },
	{ "latin", L"abc 123 def 4.5" },
	{ "num", L"-12,345.67% +8" },
	{ "arabic", L"\x0645\x0631\x062d\x0628\x0627 123 \x0627 45" },
	{ "hebrew", L"\x05e9\x05dc\x05d5\x05dd 123" },
	{ "thai", L"\x0e2a\x0e27\x0e31\x0e2a 123" },
	{ "deva", L"\x0928\x092e\x0938 123" },
	{ "mixed", L"12 abc 34 \x0645\x0631 56 \x05e9 78" },
	{ "native", L"\x0661\x0662 \x06f1 \x0e51 \x0967 12" },
	{ "para", L"\x0645 1\x2029" L"2 a 3" },
};

static const WORD langs[] = { 0, LANG_ENGLISH, LANG_ARABIC, LANG_FARSI, LANG_URDU, LANG_HEBREW, LANG_THAI, LANG_HINDI,
	LANG_TAMIL, LANG_BENGALI };

static const char* fonts[] = { "Arial", "Tahoma" };

static void shape_items(const WCHAR* s, SCRIPT_ITEM* it, int ni)
{
	int f, i;
	for (f = 0; f < 2; f++)
	{
		HFONT hf = CreateFontA(-16, 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, fonts[f]);
		HGDIOBJ old = SelectObject(dc, hf);
		SCRIPT_CACHE sc = NULL;
		for (i = 0; i < ni; i++)
		{
			WORD gl[64], cl[64];
			SCRIPT_VISATTR va[64];
			int n = it[i + 1].iCharPos - it[i].iCharPos, ng = 0, k;
			SCRIPT_ANALYSIS a = it[i].a;
			HRESULT hr;
			const WCHAR* p = s + it[i].iCharPos;
			for (k = 0; k < n && !(p[k] >= '0' && p[k] <= '9'); k++)
				;
			if (k == n)
				continue;               /* only items with European digits */
			memset(gl, 0xcc, sizeof gl);
			hr = pShape(dc, &sc, p, n, 64, &a, gl, cl, va, &ng);
			fprintf(g, "    shape %s item %d hr=%lx ng=%d gl=", fonts[f], i, hr, ng);
			for (k = 0; k < ng && hr == 0; k++) fprintf(g, "%s%x", k ? "," : "", gl[k]);
			fprintf(g, "\n");
		}
		pFreeCache(&sc);
		SelectObject(dc, old);
		DeleteObject(hf);
	}
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	HMODULE usp;
	int t, l, m, i;
	static const LCID lc[] = { 0x0400, 0x0409, 0x0809, 0x0401, 0x0801, 0x0c01, 0x0429, 0x0420, 0x040d, 0x041e, 0x0439,
		0x0449, 0x0445, 0x0407, 0x0411, 0x0412, 0x0804, 0x0419, 0x0800, 0x0000, 0x1234 };
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98uspd.log");
	g = fopen(argc > 2 ? argv[2] : log, "w");
	if (!g) return 1;
	usp = LoadLibraryA(argc > 1 ? argv[1] : "USP10.DLL");
	fprintf(g, "k98uspd version %08lx user lcid %04lx system lcid %04lx load %s\n", GetVersion(), GetUserDefaultLCID(),
		GetSystemDefaultLCID(), usp ? "ok" : "failed");
	if (!usp) return 2;
	pItemize = (void*) GetProcAddress(usp, "ScriptItemize");
	pShape = (void*) GetProcAddress(usp, "ScriptShape");
	pFreeCache = (void*) GetProcAddress(usp, "ScriptFreeCache");
	pRecord = (void*) GetProcAddress(usp, "ScriptRecordDigitSubstitution");
	pApply = (void*) GetProcAddress(usp, "ScriptApplyDigitSubstitution");
	dc = CreateCompatibleDC(NULL);

	/* records and what applying them sets (SCRIPT_CONTROL and SCRIPT_STATE filled with 0xcc and with 0x00) */
	for (i = 0; i < (int) (sizeof lc / sizeof lc[0]); i++)
	{
		SCRIPT_DIGITSUBSTITUTE sds;
		SCRIPT_CONTROL c;
		SCRIPT_STATE st;
		HRESULT hr, h2;
		memset(&sds, 0xcc, sizeof sds);
		hr = pRecord(lc[i], &sds);
		fprintf(g, "record %04lx valid=%d hr=%lx", lc[i], IsValidLocale(lc[i], LCID_INSTALLED), hr);
		bytes("sds", &sds, sizeof sds);
		memset(&c, 0xcc, sizeof c); memset(&st, 0xcc, sizeof st);
		h2 = pApply(&sds, &c, &st);
		fprintf(g, " apply hr=%lx", h2); bytes("c", &c, sizeof c); bytes("st", &st, sizeof st);
		memset(&c, 0, sizeof c); memset(&st, 0, sizeof st);
		h2 = pApply(&sds, &c, &st);
		fprintf(g, " apply0 hr=%lx", h2); bytes("c", &c, sizeof c); bytes("st", &st, sizeof st);
		fprintf(g, "\n");
	}
	{
		/* hand-made records: every DigitSubstitute value with Arabic, Thai and English */
		static const WORD nl[] = { LANG_ARABIC, LANG_THAI, LANG_ENGLISH };
		int d;
		for (i = 0; i < 3; i++)
			for (d = 0; d < 5; d++)
			{
				SCRIPT_DIGITSUBSTITUTE sds;
				SCRIPT_CONTROL c;
				SCRIPT_STATE st;
				HRESULT h2;
				memset(&sds, 0, sizeof sds);
				sds.NationalDigitLanguage = nl[i]; sds.TraditionalDigitLanguage = nl[i]; sds.DigitSubstitute = d;
				memset(&c, 0xff, sizeof c); memset(&st, 0xff, sizeof st);
				h2 = pApply(&sds, &c, &st);
				fprintf(g, "apply lang %x sub %d hr=%lx", nl[i], d, h2); bytes("c", &c, sizeof c);
				bytes("st", &st, sizeof st);
				memset(&c, 0, sizeof c); memset(&st, 0, sizeof st);
				h2 = pApply(&sds, &c, &st);
				fprintf(g, " from0 hr=%lx", h2); bytes("c", &c, sizeof c); bytes("st", &st, sizeof st);
				fprintf(g, "\n");
			}
	}

	for (t = 0; t < (int) (sizeof texts / sizeof texts[0]); t++)
	{
		int n = lstrlenW(texts[t].s);
		fprintf(g, "text %s n=%d\n", texts[t].name, n);
		for (l = 0; l < (int) (sizeof langs / sizeof langs[0]); l++)
			for (m = 0; m < 16; m++)
			{
				SCRIPT_ITEM it[64];
				SCRIPT_CONTROL c;
				SCRIPT_STATE st;
				int ni = 0;
				HRESULT hr;
				/* m: bit 0 fDigitSubstitute, bit 1 fContextDigits, bit 2 fArabicNumContext, bit 3 RTL paragraph */
				if (!(m & 1) && l)
					continue;           /* without substitution the language plays no part */
				memset(&c, 0, sizeof c); memset(&st, 0, sizeof st);
				c.uDefaultLanguage = langs[l];
				c.fContextDigits = (m >> 1) & 1;
				st.fDigitSubstitute = m & 1;
				st.fArabicNumContext = (m >> 2) & 1;
				st.uBidiLevel = (m >> 3) & 1;
				memset(it, 0xcc, sizeof it);
				hr = pItemize(texts[t].s, n, 63, &c, &st, it, &ni);
				fprintf(g, "  lang %x sub %d ctx %d arctx %d rtl %d hr=%lx items=%d", langs[l], m & 1, (m >> 1) & 1,
					(m >> 2) & 1, (m >> 3) & 1, hr, ni);
				for (i = 0; hr == 0 && i <= ni; i++)
					fprintf(g, " [%d %04x %04x]", it[i].iCharPos, *(WORD*) &it[i].a, *((WORD*) &it[i].a + 1));
				fprintf(g, "\n");
				if (hr == 0 && (m & 1) && !(m & 4))
					shape_items(texts[t].s, it, ni);
			}
	}
	fclose(g);
	return 0;
}
