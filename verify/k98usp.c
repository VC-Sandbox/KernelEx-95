/*
 *  k98usp - Uniscribe (USP10.DLL) as Windows 98 SE answers (GPL v2). Windows 95 has no USP10.DLL; KernelEx builds
 *  one (aux95/usp10) and this probe measures the two side by side: the same calls, the same fonts, one log each.
 *    k98usp [dll] [log]      (default USP10.DLL and k98usp.log beside the EXE)
 *  For every text of a fixed list: ScriptItemize (default, RTL paragraph, overrides, small buffers), then for every
 *  item and font ScriptShape, ScriptPlace, ScriptTextOut (a checksum of the pixels it draws), ScriptBreak,
 *  ScriptCPtoX/XtoCP, ScriptGetLogicalWidths, ScriptJustify, ScriptApplyLogicalWidth; then ScriptGetProperties,
 *  ScriptGetCMap, ScriptGetGlyphABCWidth, ScriptGetFontProperties, ScriptCacheGetHeight, ScriptIsComplex,
 *  ScriptLayout, digit substitution and the ScriptString functions, with the argument errors programs hit.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98usp.exe k98usp.c -lgdi32
 */
#include <windows.h>
#include <usp10.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static HMODULE usp;

#define P(n) static __typeof__(&n) p##n;
P(ScriptItemize) P(ScriptShape) P(ScriptPlace) P(ScriptTextOut) P(ScriptFreeCache) P(ScriptGetProperties)
P(ScriptBreak) P(ScriptCPtoX) P(ScriptXtoCP) P(ScriptGetLogicalWidths) P(ScriptJustify) P(ScriptApplyLogicalWidth)
P(ScriptGetCMap) P(ScriptGetGlyphABCWidth) P(ScriptGetFontProperties) P(ScriptCacheGetHeight) P(ScriptIsComplex)
P(ScriptLayout) P(ScriptRecordDigitSubstitution) P(ScriptApplyDigitSubstitution) P(ScriptStringAnalyse)
P(ScriptStringFree) P(ScriptString_pSize) P(ScriptString_pcOutChars) P(ScriptStringOut) P(ScriptStringCPtoX)
P(ScriptStringXtoCP) P(ScriptStringGetLogicalWidths) P(ScriptStringGetOrder) P(ScriptStringValidate)
#undef P

#define L(n) p##n = (void*) GetProcAddress(usp, #n); if (!p##n) fprintf(g, "missing %s\n", #n);

static const WCHAR t_hello[] = L"Hello, world!";
static const WCHAR t_num[] = L"abc 123 4.5 -12,345.67%";
static const WCHAR t_ctl[] = L"Tab\there\r\nNew line";
static const WCHAR t_greek[] = L"\x03b1\x03b2\x03b3 \x041f\x0440\x0438\x0432\x0435\x0442";
static const WCHAR t_heb[] = L"\x05e9\x05dc\x05d5\x05dd";
static const WCHAR t_hebmix[] = L"abc \x05e9\x05dc\x05d5\x05dd 123 def";
static const WCHAR t_arab[] = L"\x0645\x0631\x062d\x0628\x0627 123";
static const WCHAR t_thai[] = L"\x0e2a\x0e27\x0e31\x0e2a\x0e14\x0e35";
static const WCHAR t_deva[] = L"\x0928\x092e\x0938\x094d\x0924\x0947";
static const WCHAR t_cjk[] = L"\x65e5\x672c\x8a9e\x30c6\x30ad\x30b9\x30c8 \xd55c\xad6d\xc5b4";
static const WCHAR t_sur[] = L"a\xd83d\xde00z\xdc00";
static const WCHAR t_comb[] = L"e\x0301 o\x0308 \x00e9";
static const WCHAR t_fmt[] = L"\x200e\x200fx\x202a\x202by\x202c\x202d\x202e\x200b\x00ad\x00a0\xfeff\xfffd\xe000";
static const WCHAR t_punc[] = L"\x20ac \x2018q\x2019 \x2013 \x2014 \x201c\"\x201d (a) [b] {c} <d>";
static const WCHAR t_nul[] = L"a\0b";
static const WCHAR t_one[] = L"x";
static const WCHAR t_sp[] = L"  a  ";

static const struct { const char* name; const WCHAR* s; int n; } texts[] = {
#define T(x) { #x, x, sizeof(x) / 2 - 1 }
	T(t_hello), T(t_num), T(t_ctl), T(t_greek), T(t_heb), T(t_hebmix), T(t_arab), T(t_thai), T(t_deva), T(t_cjk),
	T(t_sur), T(t_comb), T(t_fmt), T(t_punc), T(t_nul), T(t_one), T(t_sp),
#undef T
};

static const struct { const char* face; int h; int cs; } fonts[] = {
	{ "Arial", -16, ANSI_CHARSET }, { "Times New Roman", -13, ANSI_CHARSET }, { "Courier New", -12, ANSI_CHARSET },
	{ "MS Sans Serif", -11, ANSI_CHARSET }, { "Symbol", -14, SYMBOL_CHARSET }, { "Wingdings", -14, SYMBOL_CHARSET },
	{ "Arial", -16, GREEK_CHARSET },
};
#define NFONT (sizeof(fonts) / sizeof(fonts[0]))

static HDC dc;
static HBITMAP bmp;
static BYTE* bits;
#define BW 640
#define BH 48

static void ints(const char* tag, const int* v, int n)
{
	int i;
	fprintf(g, " %s", tag);
	for (i = 0; i < n; i++) fprintf(g, "%s%d", i ? "," : "=", v[i]);
}
static void words(const char* tag, const WORD* v, int n)
{
	int i;
	fprintf(g, " %s", tag);
	for (i = 0; i < n; i++) fprintf(g, "%s%x", i ? "," : "=", v[i]);
}
static void bytes(const char* tag, const void* v, int n)
{
	int i;
	fprintf(g, " %s=", tag);
	for (i = 0; i < n; i++) fprintf(g, "%02x", ((const BYTE*) v)[i]);
}
static DWORD pixsum(void)
{
	DWORD h = 2166136261u;
	int i;
	GdiFlush();
	for (i = 0; i < BW * BH * 3; i++) h = (h ^ bits[i]) * 16777619u;
	return h;
}
static void clearbmp(void)
{
	GdiFlush();
	memset(bits, 0xff, BW * BH * 3);
}

static void items_dump(const SCRIPT_ITEM* it, int n)
{
	int i;
	fprintf(g, " items=%d", n);
	for (i = 0; i <= n; i++) fprintf(g, " [%d %04x %04x]", it[i].iCharPos, *(WORD*) &it[i].a, *((WORD*) &it[i].a + 1));
}

static void per_item(const WCHAR* s, int n, SCRIPT_ANALYSIS* sa, int fi, SCRIPT_CACHE* sc)
{
	WORD gl[256], cl[256], gl2[256];
	SCRIPT_VISATTR va[256];
	int adv[256], jus[256], dx[256], ng = 0, i, x, cp, tr;
	GOFFSET go[256];
	ABC abc;
	HRESULT hr;
	SCRIPT_LOGATTR la[256];
	SCRIPT_ANALYSIS a = *sa;

	memset(gl, 0xcc, sizeof gl); memset(cl, 0xcc, sizeof cl); memset(va, 0xcc, sizeof va);
	hr = pScriptShape(dc, sc, s, n, 256, &a, gl, cl, va, &ng);
	fprintf(g, "   shape f%d hr=%lx ng=%d a=%04x", fi, hr, ng, *(WORD*) &a);
	if (hr == 0)
	{
		words("gl", gl, ng); words("cl", cl, n); bytes("va", va, ng * 2);
	}
	fprintf(g, "\n");
	if (hr) return;
	/* the same with too few glyphs, and with no DC on the filled cache */
	{
		int ng2 = -1;
		HRESULT h2 = pScriptShape(dc, sc, s, n, ng > 1 ? ng - 1 : 0, &a, gl2, cl, va, &ng2);
		HRESULT h3 = pScriptShape(NULL, sc, s, n, 256, &a, gl2, cl, va, &ng2);
		fprintf(g, "   shape-small hr=%lx  nodc hr=%lx ng=%d\n", h2, h3, ng2);
	}
	memset(adv, 0xcc, sizeof adv); memset(go, 0xcc, sizeof go); memset(&abc, 0xcc, sizeof abc);
	hr = pScriptPlace(dc, sc, gl, ng, va, &a, adv, go, &abc);
	fprintf(g, "   place hr=%lx", hr);
	ints("adv", adv, ng); ints("go", (int*) go, ng * 2); ints("abc", (int*) &abc, 3);
	fprintf(g, "\n");
	{
		HRESULT h2 = pScriptPlace(NULL, sc, gl, ng, va, &a, adv, go, NULL);
		fprintf(g, "   place-nodc-noabc hr=%lx\n", h2);
	}
	clearbmp();
	hr = pScriptTextOut(dc, sc, 3, 4, 0, NULL, &a, NULL, 0, gl, ng, adv, NULL, go);
	fprintf(g, "   textout hr=%lx pix=%08lx", hr, pixsum());
	{
		RECT rc = { 0, 0, 20, 30 };
		POINT pt;
		clearbmp();
		MoveToEx(dc, 7, 9, NULL);
		SetTextAlign(dc, TA_UPDATECP);
		hr = pScriptTextOut(dc, sc, 3, 4, ETO_CLIPPED | ETO_OPAQUE, &rc, &a, NULL, 0, gl, ng, adv, NULL, go);
		GetCurrentPositionEx(dc, &pt);
		SetTextAlign(dc, TA_LEFT | TA_TOP);
		fprintf(g, " clip+updatecp hr=%lx pix=%08lx cp=%ld,%ld", hr, pixsum(), pt.x, pt.y);
		for (i = 0; i < ng; i++) jus[i] = adv[i] + 2;
		clearbmp();
		hr = pScriptTextOut(dc, sc, 3, 4, 0, NULL, &a, NULL, 0, gl, ng, adv, jus, go);
		fprintf(g, " justified hr=%lx pix=%08lx", hr, pixsum());
	}
	fprintf(g, "\n");
	memset(la, 0xcc, sizeof la);
	hr = pScriptBreak(s, n, &a, la);
	fprintf(g, "   break hr=%lx", hr);
	bytes("la", la, n);
	fprintf(g, "\n   cptox");
	for (i = 0; i <= n; i++)
	{
		hr = pScriptCPtoX(i, FALSE, n, ng, cl, va, adv, &a, &x);
		fprintf(g, " %d:%lx/%d", i, hr, x);
		hr = pScriptCPtoX(i, TRUE, n, ng, cl, va, adv, &a, &x);
		fprintf(g, "/%lx/%d", hr, x);
	}
	fprintf(g, "\n   xtocp");
	for (x = -2, tr = 0; x < 3 + 40 * ng && x < 200; x += 3)
	{
		cp = tr = -9;
		hr = pScriptXtoCP(x, n, ng, cl, va, adv, &a, &cp, &tr);
		fprintf(g, " %d:%lx/%d/%d", x, hr, cp, tr);
	}
	fprintf(g, "\n");
	memset(dx, 0xcc, sizeof dx);
	hr = pScriptGetLogicalWidths(&a, n, ng, adv, cl, va, dx);
	fprintf(g, "   logw hr=%lx", hr);
	ints("dx", dx, n);
	memset(jus, 0xcc, sizeof jus);
	hr = pScriptJustify(va, adv, ng, 7, 1, jus);
	fprintf(g, " justify+7 hr=%lx", hr);
	ints("j", jus, ng);
	hr = pScriptJustify(va, adv, ng, -5, 1, jus);
	fprintf(g, " justify-5 hr=%lx", hr);
	ints("j", jus, ng);
	for (i = 0; i < n; i++) dx[i] += (i & 1) ? 2 : 1;
	memset(jus, 0xcc, sizeof jus); memset(&abc, 0xcc, sizeof abc);
	hr = pScriptApplyLogicalWidth(dx, n, ng, cl, va, adv, &a, &abc, jus);
	fprintf(g, " applylw hr=%lx", hr);
	ints("j", jus, ng); ints("abc", (int*) &abc, 3);
	fprintf(g, "\n");
}

static void itemize(const char* name, const WCHAR* s, int n, SCRIPT_CONTROL* c, SCRIPT_STATE* st, int max)
{
	SCRIPT_ITEM it[100];
	int ni = -1;
	HRESULT hr;
	memset(it, 0xcc, sizeof it);
	hr = pScriptItemize(s, n, max, c, st, it, &ni);
	fprintf(g, "  itemize %s max=%d hr=%lx", name, max, hr);
	if (hr == 0) items_dump(it, ni);
	fprintf(g, "\n");
}

static void one_text(int ti)
{
	const WCHAR* s = texts[ti].s;
	int n = texts[ti].n, ni = 0, i, f;
	SCRIPT_ITEM it[100];
	SCRIPT_CONTROL c;
	SCRIPT_STATE st;
	HRESULT hr;

	fprintf(g, "text %s n=%d\n", texts[ti].name, n);
	itemize("default", s, n, NULL, NULL, 100);
	memset(&c, 0, sizeof c); memset(&st, 0, sizeof st);
	st.uBidiLevel = 1;
	itemize("rtl", s, n, &c, &st, 100);
	st.uBidiLevel = 0; st.fOverrideDirection = 1;
	itemize("override0", s, n, &c, &st, 100);
	st.uBidiLevel = 1;
	itemize("override1", s, n, &c, &st, 100);
	memset(&st, 0, sizeof st);
	st.fDigitSubstitute = 1; c.uDefaultLanguage = LANG_ARABIC; c.fContextDigits = 1;
	itemize("digits-ar", s, n, &c, &st, 100);
	memset(&c, 0, sizeof c); memset(&st, 0, sizeof st);
	c.fNeutralOverride = 1; c.fNumericOverride = 1; c.fLinkStringBefore = 1;
	itemize("ctl-flags", s, n, &c, &st, 100);
	memset(&c, 0, sizeof c);
	st.fInhibitSymSwap = 1; st.fCharShape = 1; st.fDisplayZWG = 1; st.fArabicNumContext = 1;
	itemize("state-flags", s, n, &c, &st, 100);
	itemize("max1", s, n, NULL, NULL, 1);
	itemize("max2", s, n, NULL, NULL, 2);
	itemize("max3", s, n, NULL, NULL, 3);

	hr = pScriptItemize(s, n, 100, NULL, NULL, it, &ni);
	if (hr) return;
	for (f = 0; f < (int) NFONT; f++)
	{
		LOGFONTA lf;
		HFONT hf, old;
		SCRIPT_CACHE sc = NULL;
		memset(&lf, 0, sizeof lf);
		lf.lfHeight = fonts[f].h; lf.lfCharSet = fonts[f].cs;
		strcpy(lf.lfFaceName, fonts[f].face);
		hf = CreateFontIndirectA(&lf);
		old = SelectObject(dc, hf);
		for (i = 0; i < ni; i++)
		{
			fprintf(g, "  item %d font %s/%d\n", i, fonts[f].face, fonts[f].cs);
			per_item(s + it[i].iCharPos, it[i + 1].iCharPos - it[i].iCharPos, &it[i].a, f, &sc);
		}
		pScriptFreeCache(&sc);
		SelectObject(dc, old);
		DeleteObject(hf);
	}
}

static void misc(void)
{
	const SCRIPT_PROPERTIES** pp = NULL;
	int np = -1, i;
	HRESULT hr;
	SCRIPT_CACHE sc = NULL;
	WORD gl[64];
	ABC abc;
	long h;
	HFONT hf = CreateFontA(-16, 0, 0, 0, 400, 0, 0, 0, ANSI_CHARSET, 0, 0, 0, 0, "Arial"), old;

	hr = pScriptGetProperties(&pp, &np);
	fprintf(g, "props hr=%lx n=%d\n", hr, np);
	for (i = 0; hr == 0 && i < np; i++) { fprintf(g, " %d", i); bytes("p", pp[i], 8); fprintf(g, "\n"); }
	hr = pScriptGetProperties(NULL, &np);
	fprintf(g, "props-nopp hr=%lx n=%d\n", hr, np);
	hr = pScriptGetProperties(&pp, NULL);
	fprintf(g, "props-non hr=%lx\n", hr);

	old = SelectObject(dc, hf);
	hr = pScriptCacheGetHeight(NULL, &sc, &h);
	fprintf(g, "height nodc-empty hr=%lx\n", hr);
	h = -1; hr = pScriptCacheGetHeight(dc, &sc, &h);
	fprintf(g, "height hr=%lx h=%ld cache=%s\n", hr, h, sc ? "set" : "null");
	h = -1; hr = pScriptCacheGetHeight(NULL, &sc, &h);
	fprintf(g, "height nodc hr=%lx h=%ld\n", hr, h);
	memset(gl, 0xcc, sizeof gl);
	hr = pScriptGetCMap(dc, &sc, t_punc, 20, 0, gl);
	fprintf(g, "cmap hr=%lx", hr); words("gl", gl, 20); fprintf(g, "\n");
	memset(gl, 0xcc, sizeof gl);
	hr = pScriptGetCMap(dc, &sc, t_greek, 10, 0, gl);
	fprintf(g, "cmap-greek hr=%lx", hr); words("gl", gl, 10); fprintf(g, "\n");
	memset(gl, 0xcc, sizeof gl);
	hr = pScriptGetCMap(dc, &sc, t_cjk, 5, 0, gl);
	fprintf(g, "cmap-cjk hr=%lx", hr); words("gl", gl, 5); fprintf(g, "\n");
	memset(gl, 0xcc, sizeof gl);
	hr = pScriptGetCMap(dc, &sc, L"(a)[b]", 6, SGCM_RTL, gl);
	fprintf(g, "cmap-rtl hr=%lx", hr); words("gl", gl, 6); fprintf(g, "\n");
	for (i = 0; i < 4; i++)
	{
		static const WORD gi[] = { 0, 3, 36, 0xfff0 };
		memset(&abc, 0xcc, sizeof abc);
		hr = pScriptGetGlyphABCWidth(dc, &sc, gi[i], &abc);
		fprintf(g, "glyphabc %x hr=%lx", gi[i], hr); ints("abc", (int*) &abc, 3); fprintf(g, "\n");
	}
	for (i = 8; i <= 24; i += 4)
	{
		BYTE fp[32];
		memset(fp, 0xcc, sizeof fp);
		*(int*) fp = i;
		hr = pScriptGetFontProperties(dc, &sc, (SCRIPT_FONTPROPERTIES*) fp);
		fprintf(g, "fontprops cb=%d hr=%lx", i, hr); bytes("fp", fp, 24); fprintf(g, "\n");
	}
	pScriptFreeCache(&sc);
	fprintf(g, "freecache -> %s\n", sc ? "set" : "null");
	hr = pScriptFreeCache(NULL);
	fprintf(g, "freecache(NULL) hr=%lx\n", hr);
	SelectObject(dc, old);

	/* fonts the cache must tell apart: the same cache with another font selected */
	{
		HFONT h2 = CreateFontA(-30, 0, 0, 0, 700, 0, 0, 0, ANSI_CHARSET, 0, 0, 0, 0, "Times New Roman");
		WORD cl[8]; SCRIPT_VISATTR va[8]; int ng, adv[8]; GOFFSET go[8]; SCRIPT_ANALYSIS a; ABC abc2;
		memset(&a, 0, sizeof a);
		old = SelectObject(dc, hf);
		pScriptShape(dc, &sc, L"Wa", 2, 8, &a, gl, cl, va, &ng);
		pScriptPlace(dc, &sc, gl, ng, va, &a, adv, go, &abc2);
		fprintf(g, "cache arial"); ints("adv", adv, ng);
		SelectObject(dc, h2);
		hr = pScriptPlace(dc, &sc, gl, ng, va, &a, adv, go, &abc2);
		fprintf(g, " same-cache-times hr=%lx", hr); ints("adv", adv, ng); fprintf(g, "\n");
		pScriptFreeCache(&sc);
		SelectObject(dc, old);
		DeleteObject(h2);
	}

	for (i = 0; i < (int) (sizeof texts / sizeof texts[0]); i++)
	{
		hr = pScriptIsComplex(texts[i].s, texts[i].n, SIC_COMPLEX);
		fprintf(g, "iscomplex %s c=%lx", texts[i].name, hr);
		hr = pScriptIsComplex(texts[i].s, texts[i].n, SIC_COMPLEX | SIC_ASCIIDIGIT);
		fprintf(g, " c+d=%lx", hr);
		hr = pScriptIsComplex(texts[i].s, texts[i].n, SIC_COMPLEX | SIC_NEUTRAL);
		fprintf(g, " c+n=%lx\n", hr);
	}
	{
		static const BYTE lv[][6] = { { 0, 0, 0 }, { 1, 1, 1 }, { 0, 1, 2, 1, 0 }, { 2, 1, 0, 1, 2, 3 }, { 1, 2, 2, 1 } };
		static const int ln[] = { 3, 3, 5, 6, 4 };
		for (i = 0; i < 5; i++)
		{
			int v2l[8], l2v[8];
			memset(v2l, 0xcc, sizeof v2l); memset(l2v, 0xcc, sizeof l2v);
			hr = pScriptLayout(ln[i], lv[i], v2l, l2v);
			fprintf(g, "layout %d hr=%lx", i, hr); ints("v2l", v2l, ln[i]); ints("l2v", l2v, ln[i]); fprintf(g, "\n");
		}
		hr = pScriptLayout(3, lv[0], NULL, NULL);
		fprintf(g, "layout nulls hr=%lx\n", hr);
	}
	{
		SCRIPT_DIGITSUBSTITUTE sds;
		SCRIPT_CONTROL c;
		SCRIPT_STATE st;
		static const LCID lc[] = { LOCALE_USER_DEFAULT, 0x0401, 0x040d, 0x041e, 0x0409 };
		for (i = 0; i < 5; i++)
		{
			memset(&sds, 0xcc, sizeof sds);
			hr = pScriptRecordDigitSubstitution(lc[i], &sds);
			fprintf(g, "recorddigits %lx hr=%lx", lc[i], hr); bytes("sds", &sds, sizeof sds);
			memset(&c, 0xcc, sizeof c); memset(&st, 0xcc, sizeof st);
			hr = pScriptApplyDigitSubstitution(&sds, &c, &st);
			fprintf(g, " apply hr=%lx", hr); bytes("c", &c, sizeof c); bytes("st", &st, sizeof st); fprintf(g, "\n");
		}
		hr = pScriptRecordDigitSubstitution(0, NULL);
		fprintf(g, "recorddigits null hr=%lx\n", hr);
		memset(&c, 0xcc, sizeof c); memset(&st, 0xcc, sizeof st);
		hr = pScriptApplyDigitSubstitution(NULL, &c, &st);
		fprintf(g, "applydigits null hr=%lx", hr); bytes("c", &c, sizeof c); bytes("st", &st, sizeof st); fprintf(g, "\n");
	}
	DeleteObject(hf);
}

static void errors(void)
{
	SCRIPT_ITEM it[10];
	int ni = -1, ng = -1;
	HRESULT hr;
	SCRIPT_CACHE sc = NULL;
	WORD gl[10], cl[10];
	SCRIPT_VISATTR va[10];
	SCRIPT_ANALYSIS a;
	int adv[10];
	GOFFSET go[10];
	SCRIPT_LOGATTR la[10];

	hr = pScriptItemize(L"", 0, 10, NULL, NULL, it, &ni); fprintf(g, "err itemize n=0 hr=%lx ni=%d\n", hr, ni);
	hr = pScriptItemize(NULL, 3, 10, NULL, NULL, it, &ni); fprintf(g, "err itemize null hr=%lx\n", hr);
	hr = pScriptItemize(L"abc", 3, 10, NULL, NULL, NULL, &ni); fprintf(g, "err itemize noitems hr=%lx\n", hr);
	ni = -7; hr = pScriptItemize(L"abc", 3, 10, NULL, NULL, it, NULL); fprintf(g, "err itemize nocount hr=%lx\n", hr);
	hr = pScriptItemize(L"abc", 3, 0, NULL, NULL, it, &ni); fprintf(g, "err itemize max0 hr=%lx\n", hr);
	hr = pScriptItemize(L"abc", -1, 10, NULL, NULL, it, &ni); fprintf(g, "err itemize n=-1 hr=%lx\n", hr);
	memset(&a, 0, sizeof a);
	hr = pScriptShape(NULL, &sc, L"abc", 3, 10, &a, gl, cl, va, &ng); fprintf(g, "err shape nodc-nocache hr=%lx\n", hr);
	hr = pScriptShape(dc, &sc, L"abc", 0, 10, &a, gl, cl, va, &ng); fprintf(g, "err shape n=0 hr=%lx\n", hr);
	hr = pScriptShape(dc, &sc, L"abc", 3, 0, &a, gl, cl, va, &ng); fprintf(g, "err shape max0 hr=%lx\n", hr);
	hr = pScriptShape(dc, &sc, L"abc", 3, 10, NULL, gl, cl, va, &ng); fprintf(g, "err shape nosa hr=%lx\n", hr);
	hr = pScriptShape(dc, &sc, L"abc", 3, 10, &a, gl, NULL, va, &ng); fprintf(g, "err shape nocl hr=%lx\n", hr);
	hr = pScriptShape(dc, NULL, L"abc", 3, 10, &a, gl, cl, va, &ng); fprintf(g, "err shape nocache hr=%lx\n", hr);
	hr = pScriptShape(dc, &sc, L"abc", 3, 10, &a, gl, cl, va, &ng); fprintf(g, "ok shape hr=%lx ng=%d\n", hr, ng);
	hr = pScriptPlace(dc, &sc, gl, 0, va, &a, adv, go, NULL); fprintf(g, "err place n=0 hr=%lx\n", hr);
	hr = pScriptPlace(dc, &sc, gl, 3, va, &a, NULL, go, NULL); fprintf(g, "err place noadv hr=%lx\n", hr);
	hr = pScriptPlace(dc, &sc, gl, 3, va, &a, adv, NULL, NULL); fprintf(g, "err place nogo hr=%lx\n", hr);
	hr = pScriptPlace(dc, &sc, gl, 3, NULL, &a, adv, go, NULL); fprintf(g, "err place nova hr=%lx\n", hr);
	hr = pScriptPlace(dc, NULL, gl, 3, va, &a, adv, go, NULL); fprintf(g, "err place nocache hr=%lx\n", hr);
	hr = pScriptTextOut(dc, &sc, 0, 0, 0, NULL, &a, NULL, 0, gl, 0, adv, NULL, go); fprintf(g, "err textout n=0 hr=%lx\n", hr);
	hr = pScriptTextOut(dc, &sc, 0, 0, 0, NULL, &a, NULL, 0, NULL, 3, adv, NULL, go); fprintf(g, "err textout nogl hr=%lx\n", hr);
	hr = pScriptTextOut(dc, &sc, 0, 0, 0, NULL, &a, NULL, 0, gl, 3, NULL, NULL, go); fprintf(g, "err textout noadv hr=%lx\n", hr);
	hr = pScriptTextOut(dc, &sc, 0, 0, 0, NULL, &a, NULL, 0, gl, 3, adv, NULL, NULL); fprintf(g, "err textout nogo hr=%lx\n", hr);
	hr = pScriptTextOut(dc, &sc, 0, 0, 0, NULL, NULL, NULL, 0, gl, 3, adv, NULL, go); fprintf(g, "err textout nosa hr=%lx\n", hr);
	hr = pScriptTextOut(NULL, &sc, 0, 0, 0, NULL, &a, NULL, 0, gl, 3, adv, NULL, go); fprintf(g, "err textout nodc hr=%lx\n", hr);
	hr = pScriptBreak(L"abc", 0, &a, la); fprintf(g, "err break n=0 hr=%lx\n", hr);
	hr = pScriptBreak(L"abc", 3, &a, NULL); fprintf(g, "err break nola hr=%lx\n", hr);
	hr = pScriptBreak(NULL, 3, &a, la); fprintf(g, "err break nos hr=%lx\n", hr);
	pScriptFreeCache(&sc);
}

static void strings(void)
{
	static const struct { const WCHAR* s; int n; DWORD fl; int w; } cs[] = {
		{ L"Hello world", 11, SSA_GLYPHS, 0 }, { L"Hello world", 11, SSA_GLYPHS | SSA_CLIP, 40 },
		{ L"Hello world", 11, SSA_GLYPHS | SSA_FIT, 120 }, { L"abc \x05e9\x05dc\x05d5\x05dd 123", 12, SSA_GLYPHS, 0 },
		{ L"abc \x05e9\x05dc\x05d5\x05dd 123", 12, SSA_GLYPHS | SSA_RTL, 0 }, { L"a\tb\tc", 5, SSA_GLYPHS | SSA_TAB, 0 },
		{ L"&File", 5, SSA_GLYPHS | SSA_HOTKEY, 0 }, { L"pass", 4, SSA_GLYPHS | SSA_PASSWORD, 0 },
		{ L"Hello world", 11, SSA_BREAK, 0 }, { L"Hello world", 11, SSA_GLYPHS | SSA_LINK, 0 },
	};
	int i, k;
	HFONT hf = CreateFontA(-16, 0, 0, 0, 400, 0, 0, 0, ANSI_CHARSET, 0, 0, 0, 0, "Arial"), old = SelectObject(dc, hf);
	for (i = 0; i < (int) (sizeof cs / sizeof cs[0]); i++)
	{
		SCRIPT_STRING_ANALYSIS ssa = NULL;
		HRESULT hr = pScriptStringAnalyse(dc, cs[i].s, cs[i].n, cs[i].n * 3 / 2 + 16, -1, cs[i].fl, cs[i].w, NULL,
			NULL, NULL, NULL, NULL, &ssa);
		fprintf(g, "ssa %d fl=%lx hr=%lx", i, cs[i].fl, hr);
		if (hr == 0)
		{
			const SIZE* sz = pScriptString_pSize(ssa);
			const int* oc = pScriptString_pcOutChars(ssa);
			int lw[32], ord[32], x, cp, tr;
			fprintf(g, " size=%ld,%ld out=%d", sz ? sz->cx : -1, sz ? sz->cy : -1, oc ? *oc : -1);
			memset(lw, 0xcc, sizeof lw);
			hr = pScriptStringGetLogicalWidths(ssa, lw);
			fprintf(g, " lw hr=%lx", hr); ints("w", lw, oc ? *oc : 0);
			memset(ord, 0xcc, sizeof ord);
			hr = pScriptStringGetOrder(ssa, (UINT*) ord);
			fprintf(g, " order hr=%lx", hr); ints("o", ord, oc ? *oc : 0);
			fprintf(g, " valid=%lx\n  cptox", pScriptStringValidate(ssa));
			for (k = 0; k < (oc ? *oc : 0); k++)
			{
				x = -9; hr = pScriptStringCPtoX(ssa, k, FALSE, &x); fprintf(g, " %d:%lx/%d", k, hr, x);
				x = -9; hr = pScriptStringCPtoX(ssa, k, TRUE, &x); fprintf(g, "/%lx/%d", hr, x);
			}
			fprintf(g, "\n  xtocp");
			for (x = -3; x < (sz ? sz->cx + 6 : 0); x += 5)
			{
				cp = tr = -9; hr = pScriptStringXtoCP(ssa, x, &cp, &tr); fprintf(g, " %d:%lx/%d/%d", x, hr, cp, tr);
			}
			clearbmp();
			hr = pScriptStringOut(ssa, 2, 3, 0, NULL, 0, 0, FALSE);
			fprintf(g, "\n  out hr=%lx pix=%08lx", hr, pixsum());
			clearbmp();
			hr = pScriptStringOut(ssa, 2, 3, 0, NULL, 2, 5, FALSE);
			fprintf(g, " sel hr=%lx pix=%08lx\n", hr, pixsum());
			hr = pScriptStringFree(&ssa);
			fprintf(g, "  free hr=%lx ssa=%s\n", hr, ssa ? "set" : "null");
		}
		else
			fprintf(g, "\n");
	}
	SelectObject(dc, old);
	DeleteObject(hf);
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	BITMAPINFO bi;
	int i;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98usp.log");
	g = fopen(argc > 2 ? argv[2] : log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98usp version %08lx\n", GetVersion());
	usp = LoadLibraryA(argc > 1 ? argv[1] : "USP10.DLL");
	fprintf(g, "load %s -> %s err %lu\n", argc > 1 ? argv[1] : "USP10.DLL", usp ? "ok" : "failed", GetLastError());
	if (!usp) return 2;
	L(ScriptItemize) L(ScriptShape) L(ScriptPlace) L(ScriptTextOut) L(ScriptFreeCache) L(ScriptGetProperties)
	L(ScriptBreak) L(ScriptCPtoX) L(ScriptXtoCP) L(ScriptGetLogicalWidths) L(ScriptJustify) L(ScriptApplyLogicalWidth)
	L(ScriptGetCMap) L(ScriptGetGlyphABCWidth) L(ScriptGetFontProperties) L(ScriptCacheGetHeight) L(ScriptIsComplex)
	L(ScriptLayout) L(ScriptRecordDigitSubstitution) L(ScriptApplyDigitSubstitution) L(ScriptStringAnalyse)
	L(ScriptStringFree) L(ScriptString_pSize) L(ScriptString_pcOutChars) L(ScriptStringOut) L(ScriptStringCPtoX)
	L(ScriptStringXtoCP) L(ScriptStringGetLogicalWidths) L(ScriptStringGetOrder) L(ScriptStringValidate)

	dc = CreateCompatibleDC(NULL);
	memset(&bi, 0, sizeof bi);
	bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = BW; bi.bmiHeader.biHeight = BH;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24;
	bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**) &bits, NULL, 0);
	SelectObject(dc, bmp);
	SetBkColor(dc, RGB(255, 255, 0));
	SetTextColor(dc, RGB(0, 0, 128));

	fprintf(g, "== errors\n"); errors();
	fprintf(g, "== misc\n"); misc();
	fprintf(g, "== strings\n"); strings();
	fprintf(g, "== texts\n");
	for (i = 0; i < (int) (sizeof texts / sizeof texts[0]); i++) one_text(i);
	fprintf(g, "== end\n");
	return 0;
}
