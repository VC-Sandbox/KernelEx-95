/*
 *  k98utf - UTF-8/UTF-7 code page test (GPL v2): what Windows 98 SE's KERNEL32 does with CP_UTF8 (65001) and
 *  CP_UTF7 (65000) - MultiByteToWideChar, WideCharToMultiByte, IsValidCodePage, GetCPInfo - for valid, invalid and
 *  edge-case input, flags, buffer sizes. Windows 95's KERNEL32 has neither code page; on 95 KernelEx provides them.
 *  Run on stock 98 SE (reference) and on 95 with KernelEx; compare k98utf.log line by line.
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98utf.exe k98utf.c
 *  Each call is made on its own line before its results are printed (no argument-order dependence).
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)

static void hexa(char* o, const unsigned char* p, int n)
{
	int i; o[0] = 0;
	for (i = 0; i < n && i < 40; i++) sprintf(o + strlen(o), "%02x ", p[i]);
}
static void hexw(char* o, const WCHAR* p, int n)
{
	int i; o[0] = 0;
	for (i = 0; i < n && i < 40; i++) sprintf(o + strlen(o), "%04x ", p[i]);
}

/* mb -> wide: input given as bytes with explicit length (len -1 = NUL-terminated) */
static void m2w(UINT cp, DWORD fl, const char* name, const char* in, int inlen, int outcch)
{
	WCHAR out[64]; char h[400]; int r; DWORD e;
	memset(out, 0xcc, sizeof(out));
	SetLastError(0xdead);
	r = MultiByteToWideChar(cp, fl, in, inlen, outcch ? out : NULL, outcch);
	e = GetLastError();
	hexw(h, out, r > 0 && outcch ? r : 0);
	P("M2W %u fl %lx %-18s len %3d cch %2d -> %3d err %lu  %s", cp, fl, name, inlen, outcch, r, e == 0xdead ? 0 : e, h);
}

static void w2m(UINT cp, DWORD fl, const char* name, const WCHAR* in, int inlen, int outcb, int defs)
{
	unsigned char out[96]; char h[400]; int r; DWORD e; BOOL used = 7; char def = '?';
	memset(out, 0xcc, sizeof(out));
	SetLastError(0xdead);
	r = WideCharToMultiByte(cp, fl, in, inlen, outcb ? (char*) out : NULL, outcb,
			defs & 1 ? &def : NULL, defs & 2 ? &used : NULL);
	e = GetLastError();
	hexa(h, out, r > 0 && outcb ? r : 0);
	P("W2M %u fl %lx %-18s len %3d cb %2d defs %d -> %3d err %lu used %d  %s", cp, fl, name, inlen, outcb, defs, r,
			e == 0xdead ? 0 : e, (int) used, h);
}

int main(void)
{
	static const struct { const char* name; const char* s; int len; } mb[] = {
		{ "ascii", "Hello", -1 },
		{ "2byte a-uml", "a\xc3\xa4z", -1 },
		{ "3byte euro", "\xe2\x82\xac", -1 },
		{ "4byte U+1F600", "\xf0\x9f\x98\x80", -1 },
		{ "4byte U+10FFFF", "\xf4\x8f\xbf\xbf", -1 },
		{ "beyond 10FFFF", "\xf4\x90\x80\x80", -1 },
		{ "bom", "\xef\xbb\xbfx", -1 },
		{ "lone cont", "a\x80" "b", -1 },
		{ "bad lead fe", "a\xfe" "b", -1 },
		{ "bad lead ff", "a\xff" "b", -1 },
		{ "truncated 2", "a\xc3", -1 },
		{ "truncated 3", "a\xe2\x82", -1 },
		{ "trunc 3 then a", "\xe2\x82" "a", -1 },
		{ "overlong c0 80", "\xc0\x80", -1 },
		{ "overlong c1 bf", "\xc1\xbf", -1 },
		{ "overlong e0 80 80", "\xe0\x80\x80", -1 },
		{ "surrogate ed a0 80", "\xed\xa0\x80", -1 },
		{ "5byte f8", "\xf8\x88\x80\x80\x80", -1 },
		{ "6byte fc", "\xfc\x84\x80\x80\x80\x80", -1 },
		{ "count no nul", "abc\xc3\xa4", 5 },
		{ "count incl nul", "ab\0cd", 5 },
		{ "empty count 0", "", 0 },
		{ "empty -1", "", -1 },
		{ "utf7 plain", "Hi Mom -+Jjo--!", -1 },
		{ "utf7 nihongo", "+ZeVnLIqe-", -1 },
		{ "utf7 plus", "a+-b", -1 },
		{ "utf7 unterminated", "+AGEAYgBj", -1 },
		{ "utf7 bad base64", "+A!b", -1 },
		{ "utf7 high byte", "a\xe4" "b", -1 },
	};
	static const WCHAR w_ascii[] = { 'H', 'i', 0 }, w_uml[] = { 'a', 0xe4, 'z', 0 }, w_euro[] = { 0x20ac, 0 },
		w_pair[] = { 0xd83d, 0xde00, 0 }, w_hisur[] = { 'a', 0xd83d, 'b', 0 }, w_losur[] = { 'a', 0xde00, 'b', 0 },
		w_endhi[] = { 'a', 0xd83d, 0 }, w_ffff[] = { 0xfffe, 0xffff, 0 }, w_u7[] = { 'H', 'i', ' ', '+', 0x263a, '-', '~', '\\', 0 },
		w_jp[] = { 0x65e5, 0x672c, 0x8a9e, 0 }, w_zero[] = { 'a', 0, 'b' };
	static const struct { const char* name; const WCHAR* s; int len; } wc[] = {
		{ "ascii", w_ascii, -1 }, { "a-uml", w_uml, -1 }, { "euro", w_euro, -1 }, { "pair U+1F600", w_pair, -1 },
		{ "lone high", w_hisur, -1 }, { "lone low", w_losur, -1 }, { "high at end", w_endhi, -1 },
		{ "fffe ffff", w_ffff, -1 }, { "u7 specials", w_u7, -1 }, { "nihongo", w_jp, -1 }, { "count incl nul", w_zero, 3 },
		{ "count 2 no nul", w_uml, 2 },
	};
	static const UINT cps[] = { CP_UTF8, CP_UTF7 };
	static const DWORD mflags[] = { 0, MB_PRECOMPOSED, MB_ERR_INVALID_CHARS, MB_USEGLYPHCHARS };
	static const DWORD wflags[] = { 0, WC_COMPOSITECHECK, WC_DEFAULTCHAR, 0x400 /* WC_NO_BEST_FIT_CHARS */ };
	unsigned c, i, k;

	g = fopen("k98utf.log", "w");
	if (!g) return 1;
	{
		OSVERSIONINFOA v; v.dwOSVersionInfoSize = sizeof(v); GetVersionExA(&v);
		P("k98utf: Windows %lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber & 0xffff);
	}
	for (c = 0; c < 2; c++) {
		CPINFO ci; CPINFOEXA cx; BOOL ok; DWORD e;
		UINT cp = cps[c];
		SetLastError(0xdead); ok = IsValidCodePage(cp); e = GetLastError();
		P("IsValidCodePage(%u) = %d err %lu", cp, ok, e == 0xdead ? 0 : e);
		memset(&ci, 0xcc, sizeof(ci));
		SetLastError(0xdead); ok = GetCPInfo(cp, &ci); e = GetLastError();
		P("GetCPInfo(%u) = %d err %lu: MaxCharSize %u DefaultChar %02x %02x LeadByte %02x %02x %02x %02x", cp, ok,
				e == 0xdead ? 0 : e, ci.MaxCharSize, ci.DefaultChar[0], ci.DefaultChar[1], ci.LeadByte[0],
				ci.LeadByte[1], ci.LeadByte[2], ci.LeadByte[3]);
		{
			HMODULE k = GetModuleHandleA("KERNEL32.DLL");
			BOOL (WINAPI* gx)(UINT, DWORD, LPCPINFOEXA) = (void*) GetProcAddress(k, "GetCPInfoExA");
			if (gx) {
				memset(&cx, 0, sizeof(cx));
				SetLastError(0xdead); ok = gx(cp, 0, &cx); e = GetLastError();
				P("GetCPInfoExA(%u) = %d err %lu: MaxCharSize %u CodePage %u name '%s'", cp, ok, e == 0xdead ? 0 : e,
						cx.MaxCharSize, cx.CodePage, cx.CodePageName);
			} else P("GetCPInfoExA: not exported");
		}
		for (k = 0; k < sizeof(mflags) / sizeof(mflags[0]); k++)
			for (i = 0; i < sizeof(mb) / sizeof(mb[0]); i++)
				m2w(cp, mflags[k], mb[i].name, mb[i].s, mb[i].len, 64);
		/* size query and short buffers */
		m2w(cp, 0, "euro size", "x\xe2\x82\xac", -1, 0);
		m2w(cp, 0, "euro short 1", "x\xe2\x82\xac", -1, 1);
		m2w(cp, 0, "euro short 2", "x\xe2\x82\xac", -1, 2);
		m2w(cp, 0, "pair short 1", "\xf0\x9f\x98\x80", -1, 1);
		m2w(cp, 0, "pair short 2", "\xf0\x9f\x98\x80", -1, 2);
		m2w(cp, 0, "null input", NULL, 3, 64);
		m2w(cp, 0, "len 0", "abc", 0, 64);
		m2w(cp, 0, "len -2", "abc", -2, 64);
		m2w(cp, 0, "cch -1", "abc", -1, -1);
		for (k = 0; k < sizeof(wflags) / sizeof(wflags[0]); k++)
			for (i = 0; i < sizeof(wc) / sizeof(wc[0]); i++)
				w2m(cp, wflags[k], wc[i].name, wc[i].s, wc[i].len, 96, 0);
		w2m(cp, 0, "a-uml defchar", w_uml, -1, 96, 1);
		w2m(cp, 0, "a-uml useddef", w_uml, -1, 96, 2);
		w2m(cp, 0, "a-uml both", w_uml, -1, 96, 3);
		w2m(cp, 0, "a-uml size", w_uml, -1, 0, 0);
		w2m(cp, 0, "a-uml short 2", w_uml, -1, 2, 0);
		w2m(cp, 0, "a-uml short 3", w_uml, -1, 3, 0);
		w2m(cp, 0, "pair short 3", w_pair, -1, 3, 0);
		w2m(cp, 0, "nihongo short 4", w_jp, -1, 4, 0);
		w2m(cp, 0, "null input", NULL, 3, 96, 0);
		w2m(cp, 0, "len 0", w_ascii, 0, 96, 0);
		w2m(cp, 0, "cb -1", w_ascii, -1, -1, 0);
	}
	/* code page information for other code pages too: IsValidCodePage, GetCPInfo, GetCPInfoExA (98 has it) */
	{
		static const UINT cl[] = { 0, 1, 2, 3, 437, 850, 1252, 932, 949, 65000, 65001, 12345, 0xffff };
		HMODULE k = GetModuleHandleA("KERNEL32.DLL");
		BOOL (WINAPI* gx)(UINT, DWORD, LPCPINFOEXA) = (void*) GetProcAddress(k, "GetCPInfoExA");
		for (i = 0; i < sizeof(cl) / sizeof(cl[0]); i++) {
			CPINFO ci; CPINFOEXA cx; BOOL ok; DWORD e; unsigned q; char lb[64];
			UINT cp = cl[i];
			SetLastError(0xdead); ok = IsValidCodePage(cp); e = GetLastError();
			P("CP %u IsValidCodePage = %d err %lu", cp, ok, e == 0xdead ? 0 : e);
			memset(&ci, 0xcc, sizeof(ci));
			SetLastError(0xdead); ok = GetCPInfo(cp, &ci); e = GetLastError();
			lb[0] = 0; for (q = 0; q < 12; q++) sprintf(lb + strlen(lb), "%02x", ci.LeadByte[q]);
			P("CP %u GetCPInfo = %d err %lu: max %u def %02x %02x lead %s", cp, ok, e == 0xdead ? 0 : e,
					ci.MaxCharSize, ci.DefaultChar[0], ci.DefaultChar[1], lb);
			if (!gx) { P("CP %u GetCPInfoExA: not exported", cp); continue; }
			memset(&cx, 0xcc, sizeof(cx));
			SetLastError(0xdead); ok = gx(cp, 0, &cx); e = GetLastError();
			lb[0] = 0; for (q = 0; q < 12; q++) sprintf(lb + strlen(lb), "%02x", cx.LeadByte[q]);
			cx.CodePageName[MAX_PATH - 1] = 0;
			P("CP %u GetCPInfoExA = %d err %lu: max %u def %02x %02x lead %s udef %04x cp %u name '%.40s' (%02x)", cp,
					ok, e == 0xdead ? 0 : e, cx.MaxCharSize, cx.DefaultChar[0], cx.DefaultChar[1], lb,
					cx.UnicodeDefaultChar, cx.CodePage, (unsigned char) cx.CodePageName[0] == 0xcc ? "(untouched)" :
					cx.CodePageName, (unsigned char) cx.CodePageName[0]);
		}
		if (gx) {
			CPINFOEXA cx; BOOL ok; DWORD e;
			SetLastError(0xdead); ok = gx(1252, 1, &cx); e = GetLastError();
			P("GetCPInfoExA(1252, flags 1) = %d err %lu", ok, e == 0xdead ? 0 : e);
			SetLastError(0xdead); ok = gx(1252, 0, NULL); e = GetLastError();
			P("GetCPInfoExA(1252, NULL) = %d err %lu", ok, e == 0xdead ? 0 : e);
			SetLastError(0xdead); ok = gx(65001, 0, NULL); e = GetLastError();
			P("GetCPInfoExA(65001, NULL) = %d err %lu", ok, e == 0xdead ? 0 : e);
			SetLastError(0xdead); ok = gx(1252, 1, NULL); e = GetLastError();
			P("GetCPInfoExA(1252, flags 1, NULL) = %d err %lu", ok, e == 0xdead ? 0 : e);
			SetLastError(0xdead); ok = gx(12345, 1, &cx); e = GetLastError();
			P("GetCPInfoExA(12345, flags 1) = %d err %lu", ok, e == 0xdead ? 0 : e);
		}
		{
			BOOL ok; DWORD e;
			SetLastError(0xdead); ok = GetCPInfo(65001, NULL); e = GetLastError();
			P("GetCPInfo(65001, NULL) = %d err %lu", ok, e == 0xdead ? 0 : e);
			SetLastError(0xdead); ok = GetCPInfo(1252, NULL); e = GetLastError();
			P("GetCPInfo(1252, NULL) = %d err %lu", ok, e == 0xdead ? 0 : e);
		}
	}
	/* UTF-7: bytes 80-FF inside a base64 run - 98 decodes them as digits (value from its table): "+AA<b>" gives
	 * v >> 2 in the first character, "+<b>AA" gives v << 10 */
	for (i = 0x80; i < 0x100; i++) {
		char s1[6] = { '+', 'A', 'A', (char) i, 0 }, s2[6] = { '+', (char) i, 'A', 'A', 0 };
		WCHAR o1[8], o2[8]; int r1, r2;
		memset(o1, 0, sizeof(o1)); memset(o2, 0, sizeof(o2));
		r1 = MultiByteToWideChar(CP_UTF7, 0, s1, 4, o1, 8);
		r2 = MultiByteToWideChar(CP_UTF7, 0, s2, 4, o2, 8);
		P("U7HI %02x: +AA<b> -> %d %04x  +<b>AA -> %d %04x", i, r1, o1[0], r2, o2[0]);
	}
	/* ACP and the other KernelEx special case, CP_THREAD_ACP, for comparison */
	m2w(3, 0, "thread acp", "a\xe4" "b", -1, 64);
	w2m(3, 0, "thread acp", w_uml, -1, 96, 0);
	P("done");
	fclose(g);
	return 0;
}
