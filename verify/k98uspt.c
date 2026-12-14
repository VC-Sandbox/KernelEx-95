/*
 *  k98uspt - Thai word breaking of Windows 98 SE's Uniscribe (GPL v2): ScriptBreak's SCRIPT_LOGATTR for Thai
 *  texts (words without spaces, leading and following vowels, marks, mai yamok, paiyannoi, digits, invalid mark
 *  sequences, mixed Thai and Latin), itemized with and without SCRIPT_CONTROL/SCRIPT_STATE. ScriptBreak needs no
 *  font, so a Windows 98 without Thai fonts answers too. One line per item; the 95 log is compared line by line.
 *    k98uspt [dll] [log]      (default USP10.DLL and k98uspt.log beside the EXE)
 *  Each attribute byte: 01 fSoftBreak, 02 fWhiteSpace, 04 fCharStop, 08 fWordStop, 10 fInvalid.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98uspt.exe k98uspt.c
 */
#include <windows.h>
#include <usp10.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static __typeof__(&ScriptItemize) pItemize;
static __typeof__(&ScriptBreak) pBreak;

static const struct { const char* name; const WCHAR* s; } texts[] = {
	{ "sawatdee", L"\x0e2a\x0e27\x0e31\x0e2a\x0e14\x0e35" },
	/* "ภาษาไทย" (Thai language) */
	{ "phasathai", L"\x0e20\x0e32\x0e29\x0e32\x0e44\x0e17\x0e22" },
	/* "สวัสดีครับ" */
	{ "sawatdeekhrap", L"\x0e2a\x0e27\x0e31\x0e2a\x0e14\x0e35\x0e04\x0e23\x0e31\x0e1a" },
	/* "ประเทศไทย" */
	{ "prathetthai", L"\x0e1b\x0e23\x0e30\x0e40\x0e17\x0e28\x0e44\x0e17\x0e22" },
	/* "เด็กๆ เล่น" */
	{ "dekdek", L"\x0e40\x0e14\x0e47\x0e01\x0e46 \x0e40\x0e25\x0e48\x0e19" },
	/* "กรุงเทพฯ" */
	{ "krungthep", L"\x0e01\x0e23\x0e38\x0e07\x0e40\x0e17\x0e1e\x0e2f" },
	/* "ทำงาน" (sara am) */
	{ "thamngan", L"\x0e17\x0e33\x0e07\x0e32\x0e19" },
	/* "แม่น้ำ" (tone marks, sara am) */
	{ "maenam", L"\x0e41\x0e21\x0e48\x0e19\x0e49\x0e33" },
	/* "โรงเรียน" */
	{ "rongrian", L"\x0e42\x0e23\x0e07\x0e40\x0e23\x0e35\x0e22\x0e19" },
	/* "ใจดีมาก" */
	{ "jaidee", L"\x0e43\x0e08\x0e14\x0e35\x0e21\x0e32\x0e01" },
	/* "นะคะ" (sara a) */
	{ "nakha", L"\x0e19\x0e30\x0e04\x0e30" },
	{ "digits", L"\x0e1b\x0e35 \x0e52\x0e55\x0e54\x0e52 123 \x0e1a\x0e32\x0e17" },
	{ "marks-alone", L"\x0e31\x0e48 \x0e34\x0e01\x0e48\x0e49\x0e35" },
	{ "leading-twice", L"\x0e40\x0e40\x0e01\x0e44" },
	{ "baht", L"\x0e3f" L"100 \x0e5a\x0e5b \x0e4f" },
	{ "latin-mix", L"abc\x0e01\x0e32" L"def \x0e44\x0e17\x0e22" },
	{ "lakkhangyao", L"\x0e24\x0e45\x0e29\x0e35" },
	{ "zwsp", L"\x0e01\x0e32\x200b\x0e44\x0e1b" },
	{ "nbsp", L"\x0e01\x0e32\x00a0\x0e44\x0e1b" },
	{ "long", L"\x0e01\x0e32\x0e23\x0e17\x0e14\x0e2a\x0e2d\x0e1a\x0e01\x0e32\x0e23\x0e15\x0e31\x0e14\x0e04\x0e33"
		L"\x0e20\x0e32\x0e29\x0e32\x0e44\x0e17\x0e22\x0e43\x0e19\x0e04\x0e2d\x0e21\x0e1e\x0e34\x0e27\x0e40\x0e15\x0e2d\x0e23\x0e4c" },
};

static void run(const char* how, const WCHAR* s, int n, const SCRIPT_CONTROL* c, const SCRIPT_STATE* st)
{
	SCRIPT_ITEM it[128];
	int ni = 0, i, k;
	HRESULT hr = pItemize(s, n, 127, c, st, it, &ni);
	fprintf(g, "  %s itemize hr=%lx items=%d\n", how, hr, ni);
	for (i = 0; hr == 0 && i < ni; i++)
	{
		SCRIPT_LOGATTR la[128];
		int len = it[i + 1].iCharPos - it[i].iCharPos;
		HRESULT h2;
		memset(la, 0xcc, sizeof la);
		h2 = pBreak(s + it[i].iCharPos, len, &it[i].a, la);
		fprintf(g, "   [%d %04x %04x] break hr=%lx la=", it[i].iCharPos, *(WORD*) &it[i].a, *((WORD*) &it[i].a + 1), h2);
		for (k = 0; k < len; k++) fprintf(g, "%02x", *(BYTE*) &la[k]);
		fprintf(g, "\n");
	}
	{
		/* the whole text as one Thai item, whatever it holds */
		SCRIPT_ANALYSIS a;
		SCRIPT_LOGATTR la[128];
		HRESULT h3;
		memset(&a, 0, sizeof a);
		a.eScript = hr == 0 && ni ? it[0].a.eScript : 0;
		memset(la, 0xcc, sizeof la);
		h3 = pBreak(s, n, &a, la);
		fprintf(g, "   whole script %x break hr=%lx la=", a.eScript, h3);
		for (k = 0; k < n; k++) fprintf(g, "%02x", *(BYTE*) &la[k]);
		fprintf(g, "\n");
	}
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *p;
	HMODULE usp;
	int t;
	GetModuleFileNameA(0, log, MAX_PATH);
	p = strrchr(log, '\\'); strcpy(p + 1, "k98uspt.log");
	g = fopen(argc > 2 ? argv[2] : log, "w");
	if (!g) return 1;
	usp = LoadLibraryA(argc > 1 ? argv[1] : "USP10.DLL");
	fprintf(g, "k98uspt version %08lx load %s\n", GetVersion(), usp ? "ok" : "failed");
	if (!usp) return 2;
	pItemize = (void*) GetProcAddress(usp, "ScriptItemize");
	pBreak = (void*) GetProcAddress(usp, "ScriptBreak");
	for (t = 0; t < (int) (sizeof texts / sizeof texts[0]); t++)
	{
		SCRIPT_CONTROL c;
		SCRIPT_STATE st;
		int n = lstrlenW(texts[t].s);
		fprintf(g, "text %s n=%d\n", texts[t].name, n);
		run("default", texts[t].s, n, NULL, NULL);
		memset(&c, 0, sizeof c); memset(&st, 0, sizeof st);
		run("state", texts[t].s, n, &c, &st);
	}
	fclose(g);
	return 0;
}
