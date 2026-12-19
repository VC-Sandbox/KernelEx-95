/*
 *  k98uspf - Uniscribe's computing functions on many random inputs (GPL v2), for comparing Windows 98 SE's
 *  USP10.DLL with KernelEx's Windows 95 one line by line. Each line holds the inputs and the answer:
 *    I <ctl> <state> <max> <text hex>  -> hr, items (ScriptItemize, then ScriptBreak of every item)
 *    C <text hex> -> ScriptIsComplex with 3 flag sets
 *    L <levels> -> ScriptLayout
 *    X <rtl> <cChars> <cGlyphs> <clusters> <visattr> <advances> -> ScriptCPtoX (every cp, both edges),
 *      ScriptXtoCP (x from -3 to the width + 3), ScriptGetLogicalWidths, ScriptJustify (+d, -d),
 *      ScriptApplyLogicalWidth
 *    k98uspf [dll] [log] [cases] [real]   (real: only ScriptItemize, on texts made of words of many scripts)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98uspf.exe k98uspf.c
 */
#include <windows.h>
#include <usp10.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE* g;
static DWORD seed = 12345;
static DWORD rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static int rn(int n) { return (int) (rnd() % (DWORD) n); }

#define P(n) static __typeof__(&n) p##n;
P(ScriptItemize) P(ScriptBreak) P(ScriptIsComplex) P(ScriptLayout) P(ScriptCPtoX) P(ScriptXtoCP)
P(ScriptGetLogicalWidths) P(ScriptJustify) P(ScriptApplyLogicalWidth)
#undef P

static const WCHAR pool[] = {
	0x0000, 0x0009, 0x000a, 0x000d, 0x001b, 0x0020, 0x0020, 0x0020, 0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026,
	0x0027, 0x0028, 0x0029, 0x002a, 0x002b, 0x002c, 0x002d, 0x002e, 0x002f, 0x0030, 0x0035, 0x0039, 0x003a, 0x003b,
	0x003c, 0x003d, 0x003e, 0x0040, 0x0041, 0x0061, 0x007a, 0x005b, 0x005c, 0x005d, 0x007b, 0x007d, 0x007f, 0x0080,
	0x00a0, 0x00ab, 0x00b2, 0x00bb, 0x00c0, 0x00d7, 0x00e9, 0x0101, 0x02c6, 0x0300, 0x0301, 0x0327, 0x03b1, 0x0391,
	0x0430, 0x0531, 0x05d0, 0x05e9, 0x05b0, 0x05be, 0x0600, 0x060c, 0x061b, 0x061f, 0x0621, 0x0627, 0x0628, 0x0644,
	0x0645, 0x064b, 0x0660, 0x0665, 0x066a, 0x066b, 0x06dd, 0x06f0, 0x06f5, 0x0710, 0x0915, 0x093f, 0x094d, 0x0964,
	0x0966, 0x0995, 0x09e4, 0x09e6, 0x0a15, 0x0a66, 0x0a95, 0x0ae6, 0x0b15, 0x0b66, 0x0b95, 0x0be7, 0x0c15, 0x0c66,
	0x0c95, 0x0ce7, 0x0d15, 0x0d66, 0x0e01, 0x0e31, 0x0e3f, 0x0e48, 0x0e50, 0x0e5a, 0x0f40, 0x1100, 0x1e00, 0x2000,
	0x2007, 0x200b, 0x200c, 0x200d, 0x200e, 0x200f, 0x2013, 0x2018, 0x2019, 0x201c, 0x2028, 0x2029, 0x202a, 0x202b,
	0x202c, 0x202d, 0x202e, 0x2030, 0x2070, 0x2074, 0x2080, 0x20aa, 0x20ab, 0x20ac, 0x20d0, 0x2122, 0x2160, 0x2190,
	0x2212, 0x2500, 0x2a00, 0x206a, 0x206b, 0x206c, 0x206d, 0x206e, 0x206f, 0x3000, 0x3001, 0x3042, 0x30a2, 0x4e00,
	0xac00, 0xd800, 0xd83d, 0xdc00, 0xde00, 0xe000, 0xf000, 0xf900, 0xfb00, 0xfb1d, 0xfb1e, 0xfb2a, 0xfd3e, 0xfe70,
	0xfe73, 0xfeff, 0xff01, 0xff10, 0xff21, 0xfff9, 0xfffc, 0xfffd, 0xfffe, 0xffff,
};
#define NPOOL (sizeof(pool) / sizeof(pool[0]))

static void text(WCHAR* t, int n)
{
	int i, mode = rn(4);
	/* mostly from a few characters at a time, so that runs form */
	WCHAR few[4];
	for (i = 0; i < 4; i++) few[i] = pool[rn(NPOOL)];
	for (i = 0; i < n; i++) t[i] = mode ? few[rn(mode + 1)] : pool[rn(NPOOL)];
	if (!rn(3)) for (i = 0; i < n; i++) if (!rn(3)) t[i] = rn(2) ? 'a' : ' ';
}

static void hexw(const WCHAR* t, int n)
{
	int i;
	for (i = 0; i < n; i++) fprintf(g, "%04x", t[i]);
}

static int real;
static const WCHAR* const words[] = {
	L"the", L"Hello", L"world", L"a", L"Qx", L"\x00e9t\x00e9", L"na\x00efve", L"123", L"4.5", L"2,000", L"-7", L"10%",
	L"$3", L"#1", L"(a)", L"[b]", L"\"q\"", L"x.y", L"e\x0301", L"\x03b1\x03b2\x03b3", L"\x0434\x0430",
	L"\x05e9\x05dc\x05d5\x05dd", L"\x05d0\x05d1", L"\x05d0\x05b0\x05d1", L"\x0645\x0631\x062d\x0628\x0627",
	L"\x0644\x0627", L"\x0627\x064b", L"\x0661\x0662", L"\x06f1\x06f2", L"\x0e2a\x0e27\x0e31\x0e2a",
	L"\x0928\x092e\x094d", L"\x65e5\x672c", L"\x30c6\x30ad", L"\xd55c\xad6d", L"\x3001", L"\x20ac" L"5",
	L"\x2013", L"\x2014", L"\x201cq\x201d", L"\x2018s\x2019", L"...", L"!", L"?", L":", L";", L",", L".",
	L"\x00a0", L"\t", L"\r\n", L"\x200e", L"\x200f", L"\x202b", L"\x202c", L"\x200d", L"\x200c", L"\xd83d\xde00",
	L"\x00b2", L"\x00bd", L"\x2122", L"@", L"/", L"+", L"=", L"<", L">", L"&", L"*", L"_", L"~", L"'", L"`", L"^",
};
#define NWORDS (sizeof(words) / sizeof(words[0]))

static int real_text(WCHAR* t, int max)
{
	int n = 0, k = 1 + rn(8), i, j;
	int pick[4];
	for (i = 0; i < 4; i++) pick[i] = rn(NWORDS);
	for (i = 0; i < k; i++)
	{
		const WCHAR* w = words[rn(3) ? pick[rn(4)] : rn(NWORDS)];
		int l = lstrlenW(w);
		if (n + l + 1 > max) break;
		if (i && rn(3)) t[n++] = ' ';
		for (j = 0; j < l; j++) t[n++] = w[j];
	}
	if (!n) t[n++] = 'a';
	return n;
}

static void itemize_case(void)
{
	WCHAR t[40];
	int n = 1 + rn(rn(4) ? 10 : 30), ni = -1, i, max;
	DWORD ctl = 0, st = 0;
	SCRIPT_ITEM it[64];
	HRESULT hr;
	int usec = rn(3), usest = rn(3);
	static const WORD langs[] = { 0, LANG_ARABIC, LANG_HEBREW, LANG_THAI, LANG_HINDI, LANG_ENGLISH, LANG_FARSI, LANG_URDU };
	if (real)
	{
		n = real_text(t, 30);
		if (usec)
		{
			ctl = langs[rn(8)];
			if (!rn(6)) ctl |= (rnd() & 0xff) << 16;
		}
		if (usest)
		{
			st = rn(5) ? rn(2) : rn(4);
			if (!rn(6)) st |= (rnd() & 0x1fe0);
		}
	}
	else
	{
		text(t, n);
		if (usec)
		{
			ctl = langs[rn(8)];
			if (rn(2)) ctl |= (rnd() & 0xff) << 16;
		}
		if (usest)
		{
			st = rn(2) ? rn(2) : rn(8);
			if (rn(2)) st |= (rnd() & 0x1fe0);
		}
	}
	max = rn(real ? 20 : 5) ? 64 : 1 + rn(n + 3);
	memset(it, 0xcc, sizeof it);
	hr = pScriptItemize(t, n, max, usec ? (SCRIPT_CONTROL*) &ctl : NULL, usest ? (SCRIPT_STATE*) &st : NULL, it, &ni);
	fprintf(g, "I %s%08lx %s%04lx %d ", usec ? "" : "-", ctl, usest ? "" : "-", st, max);
	hexw(t, n);
	fprintf(g, " -> %lx", hr);
	if (hr == 0)
	{
		fprintf(g, " %d", ni);
		for (i = 0; i <= ni; i++) fprintf(g, " %d:%04x:%04x", it[i].iCharPos, *(WORD*) &it[i].a, *((WORD*) &it[i].a + 1));
		for (i = 0; i < ni; i++)
		{
			SCRIPT_LOGATTR la[32];
			int k, m = it[i + 1].iCharPos - it[i].iCharPos;
			memset(la, 0xcc, sizeof la);
			hr = pScriptBreak(t + it[i].iCharPos, m, &it[i].a, la);
			fprintf(g, " b%lx:", hr);
			for (k = 0; k < m; k++) fprintf(g, "%02x", *(BYTE*) &la[k]);
		}
	}
	fprintf(g, "\n");
}

static void complex_case(void)
{
	WCHAR t[16];
	int n = 1 + rn(6);
	text(t, n);
	fprintf(g, "C ");
	hexw(t, n);
	fprintf(g, " -> %lx %lx %lx %lx\n", pScriptIsComplex(t, n, SIC_COMPLEX), pScriptIsComplex(t, n, SIC_COMPLEX | SIC_ASCIIDIGIT),
		pScriptIsComplex(t, n, SIC_COMPLEX | SIC_NEUTRAL), pScriptIsComplex(t, n, 0));
}

static void layout_case(void)
{
	BYTE lv[16];
	int n = 1 + rn(12), i, v2l[16], l2v[16];
	HRESULT hr;
	int top = 1 + rn(6);
	for (i = 0; i < n; i++) lv[i] = (BYTE) rn(top + 1);
	memset(v2l, 0xcc, sizeof v2l); memset(l2v, 0xcc, sizeof l2v);
	hr = pScriptLayout(n, lv, v2l, l2v);
	fprintf(g, "L ");
	for (i = 0; i < n; i++) fprintf(g, "%x", lv[i]);
	fprintf(g, " -> %lx", hr);
	for (i = 0; i < n; i++) fprintf(g, " %d", v2l[i]);
	fprintf(g, " /");
	for (i = 0; i < n; i++) fprintf(g, " %d", l2v[i]);
	fprintf(g, "\n");
}

static void cluster_case(void)
{
	int nc = 1 + rn(8), ng = 1 + rn(8), i, x, w = 0, rtl = rn(2), log = rn(4) == 0;
	WORD cl[16];
	SCRIPT_VISATTR va[16];
	int adv[16], dx[16], jus[16];
	SCRIPT_ANALYSIS a;
	HRESULT hr;
	ABC abc;
	/* the entries past nc/ng are read by 98's ScriptCPtoX for some cluster tables: zero, not stack garbage */
	memset(cl, 0, sizeof cl);
	memset(va, 0, sizeof va);
	memset(adv, 0, sizeof adv);
	memset(&a, 0, sizeof a);
	a.fRTL = rtl; a.fLogicalOrder = log; a.eScript = rn(3) ? 3 : (rn(2) ? 0x0e : 0x10);
	/* clusters: non-decreasing glyph starts (visual order reversed for RTL unless logical order) */
	{
		int g0 = 0;
		for (i = 0; i < nc; i++)
		{
			if (i && rn(3) == 0 && g0 < ng - 1) g0 += 1 + rn(ng - 1 - g0);
			else if (i && rn(4) == 0) { }
			else if (i && g0 < ng - 1) g0++;
			cl[i] = (WORD) g0;
		}
		if (rn(5) == 0) for (i = 0; i < nc; i++) cl[i] = (WORD) rn(ng);
		if (rtl && !log && rn(4)) for (i = 0; i < nc; i++) cl[i] = (WORD) (ng - 1 - cl[i]);
	}
	for (i = 0; i < ng; i++)
	{
		WORD v = (WORD) (rnd() & 0xffff);
		if (rn(3)) v = (v & 0xff00) | (rn(3) ? 0x10 : 0) | (rn(4) ? 2 : rn(16));
		*(WORD*) &va[i] = v;
		adv[i] = rn(8) ? rn(20) : -rn(5);
		w += adv[i];
	}
	fprintf(g, "X %04x %d %d", *(WORD*) &a, nc, ng);
	for (i = 0; i < nc; i++) fprintf(g, "%s%d", i ? "," : " ", cl[i]);
	for (i = 0; i < ng; i++) fprintf(g, "%s%04x", i ? "," : " ", *(WORD*) &va[i]);
	for (i = 0; i < ng; i++) fprintf(g, "%s%d", i ? "," : " ", adv[i]);
	fprintf(g, " ->");
	for (i = 0; i <= nc; i++)
	{
		int x1 = -999, x2 = -999;
		HRESULT h1 = pScriptCPtoX(i, FALSE, nc, ng, cl, va, adv, &a, &x1);
		HRESULT h2 = pScriptCPtoX(i, TRUE, nc, ng, cl, va, adv, &a, &x2);
		fprintf(g, " %lx/%d/%lx/%d", h1, x1, h2, x2);
	}
	fprintf(g, " |");
	for (x = -3; x <= w + 3; x++)
	{
		int cp = -999, tr = -999;
		hr = pScriptXtoCP(x, nc, ng, cl, va, adv, &a, &cp, &tr);
		fprintf(g, " %lx/%d/%d", hr, cp, tr);
	}
	memset(dx, 0xcc, sizeof dx);
	hr = pScriptGetLogicalWidths(&a, nc, ng, adv, cl, va, dx);
	fprintf(g, " | %lx", hr);
	for (i = 0; i < nc; i++) fprintf(g, " %d", dx[i]);
	{
		int d = 1 + rn(15);
		memset(jus, 0xcc, sizeof jus);
		hr = pScriptJustify(va, adv, ng, d, 1 + rn(3), jus);
		fprintf(g, " | %lx", hr);
		for (i = 0; i < ng; i++) fprintf(g, " %d", jus[i]);
		memset(jus, 0xcc, sizeof jus);
		hr = pScriptJustify(va, adv, ng, -d, 1, jus);
		fprintf(g, " | %lx", hr);
		for (i = 0; i < ng; i++) fprintf(g, " %d", jus[i]);
	}
	for (i = 0; i < nc; i++) dx[i] = rn(15);
	memset(jus, 0xcc, sizeof jus);
	abc.abcA = 5; abc.abcB = 7; abc.abcC = 3;
	hr = pScriptApplyLogicalWidth(dx, nc, ng, cl, va, adv, &a, &abc, jus);
	fprintf(g, " | dx");
	for (i = 0; i < nc; i++) fprintf(g, " %d", dx[i]);
	fprintf(g, " -> %lx", hr);
	for (i = 0; i < ng; i++) fprintf(g, " %d", jus[i]);
	fprintf(g, " abc %d %d %d\n", abc.abcA, abc.abcB, abc.abcC);
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	HMODULE usp;
	int i, cases = argc > 3 ? atoi(argv[3]) : 4000;
	real = argc > 4 && !strcmp(argv[4], "real");
	if (real) seed = 777;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98uspf.log");
	g = fopen(argc > 2 ? argv[2] : log, "w");
	if (!g) return 1;
	usp = LoadLibraryA(argc > 1 ? argv[1] : "USP10.DLL");
	if (!usp) { fprintf(g, "load failed %lu\n", GetLastError()); return 2; }
#define L(n) p##n = (void*) GetProcAddress(usp, #n);
	L(ScriptItemize) L(ScriptBreak) L(ScriptIsComplex) L(ScriptLayout) L(ScriptCPtoX) L(ScriptXtoCP)
	L(ScriptGetLogicalWidths) L(ScriptJustify) L(ScriptApplyLogicalWidth)
	for (i = 0; i < cases; i++) { itemize_case(); fflush(g); }
	if (real) { fprintf(g, "end\n"); fclose(g); return 0; }
	for (i = 0; i < cases / 4; i++) { complex_case(); fflush(g); }
	for (i = 0; i < cases / 4; i++) { layout_case(); fflush(g); }
	for (i = 0; i < cases; i++) { cluster_case(); fflush(g); }
	fprintf(g, "end\n");
	fclose(g);
	return 0;
}
