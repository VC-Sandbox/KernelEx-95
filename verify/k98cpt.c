/*
 *  k98cpt - the single-byte code page tables (GPL v2): what MultiByteToWideChar/WideCharToMultiByte,
 *  IsValidCodePage, GetCPInfo and GetCPInfoExA answer for Windows 98 SE's 20 default single-byte code pages
 *  (437 737 775 850 852 855 857 866 869 1250 1251 1252 1253 1254 1257 20866 28591 28592 28595 28597) and for
 *  CP_ACP/CP_OEMCP. On Windows 95 KernelEx converts these code pages with its own tables (k95/k95cp.c).
 *  Run on stock 98 SE (reference) and on 95 with KernelEx (and with KernelEx off: Windows 95's own answers);
 *  compare k98cpt.log line by line.
 *  Per code page: valid / CPINFO / CPINFOEX lines; every byte -> Unicode (flags 0 and MB_USEGLYPHCHARS);
 *  Unicode -> byte for U+0000-U+FFFF as 16-character rows, only rows with a mapped character (row "-" = all
 *  default; "?" in a row where U+003F is not = default), then the count of characters that used the default.
 *  Then edge cases: buffer too small, size queries, lpDefaultChar, lpUsedDefaultChar, -1 lengths, flags
 *  (MB_COMPOSITE, WC_COMPOSITECHECK, WC_NO_BEST_FIT_CHARS, invalid ones) - reasoned on 95 until this log decides.
 *    k98cpt          (log k98cpt.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98cpt.exe k98cpt.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static const UINT cps[] = { 437, 737, 775, 850, 852, 855, 857, 866, 869, 1250, 1251, 1252, 1253, 1254, 1257, 20866,
	28591, 28592, 28595, 28597, CP_ACP, CP_OEMCP };

typedef BOOL (WINAPI* GETCPINFOEXA)(UINT, DWORD, LPCPINFOEXA);

static void table(UINT cp)
{
	static WCHAR all[0x10000];
	static char out[0x10000];
	char mb[256];
	WCHAR w[256];
	CPINFO ci;
	CPINFOEXA cx;
	GETCPINFOEXA gx = (GETCPINFOEXA) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "GetCPInfoExA");
	int i, j, r, used_n;
	BOOL ok, used;
	DWORD e;
	SetLastError(0);
	ok = IsValidCodePage(cp);
	e = GetLastError();
	fprintf(g, "cp %u valid %d err %lu\n", cp, ok, e);
	memset(&ci, 0xcc, sizeof(ci));
	SetLastError(0);
	ok = GetCPInfo(cp, &ci);
	e = GetLastError();
	fprintf(g, "cp %u cpinfo %d err %lu max %u def %02x %02x lead", cp, ok, e, ci.MaxCharSize, ci.DefaultChar[0],
		ci.DefaultChar[1]);
	for (i = 0; i < MAX_LEADBYTES; i++)
		fprintf(g, " %02x", ci.LeadByte[i]);
	fprintf(g, "\n");
	if (gx) {
		memset(&cx, 0xcc, sizeof(cx));
		SetLastError(0);
		ok = gx(cp, 0, &cx);
		e = GetLastError();
		cx.CodePageName[MAX_PATH - 1] = 0;
		fprintf(g, "cp %u cpinfoex %d err %lu cp %u max %u def %02x udef %04x '%s'\n", cp, ok, e, cx.CodePage,
			cx.MaxCharSize, (unsigned char) cx.DefaultChar[0], cx.UnicodeDefaultChar,
			(unsigned char) cx.CodePageName[0] == 0xcc ? "(untouched)" : cx.CodePageName);
	}
	for (i = 0; i < 256; i++)
		mb[i] = (char) i;
	for (j = 0; j < 2; j++) {
		memset(w, 0xcc, sizeof(w));
		SetLastError(0);
		r = MultiByteToWideChar(cp, j ? MB_USEGLYPHCHARS : 0, mb, 256, w, 256);
		e = GetLastError();
		fprintf(g, "cp %u m2w%s = %d err %lu\n", cp, j ? " glyph" : "", r, e);
		for (i = 0; i < 256; i += 16) {
			int k;
			fprintf(g, " %02x:", i);
			for (k = 0; k < 16; k++)
				fprintf(g, " %04x", w[i + k]);
			fprintf(g, "\n");
		}
	}
	for (i = 0; i < 0x10000; i++)
		all[i] = (WCHAR) i;
	memset(out, 0xcc, sizeof(out));
	used = 7;
	SetLastError(0);
	r = WideCharToMultiByte(cp, 0, all, 0x10000, out, 0x10000, NULL, &used);
	e = GetLastError();
	fprintf(g, "cp %u w2m = %d err %lu used %d\n", cp, r, e, used);
	/* which characters used the default: the same conversion one by one with default '\1' */
	used_n = 0;
	for (i = 0; i < 0x10000; i += 16) {
		int k, any = 0;
		for (k = 0; k < 16; k++)
			if ((unsigned char) out[i + k] != '?' || i + k == '?')
				any = 1;
		if (!any)
			continue;
		fprintf(g, " %04x:", i);
		for (k = 0; k < 16; k++)
			fprintf(g, " %02x", (unsigned char) out[i + k]);
		fprintf(g, "\n");
	}
	{
		static char out2[0x10000];
		char d = 1;
		memset(out2, 0xcc, sizeof(out2));
		r = WideCharToMultiByte(cp, 0, all, 0x10000, out2, 0x10000, &d, &used);
		for (i = 0; i < 0x10000; i++)
			if (out2[i] == 1 && i != 1)
				used_n++;
		fprintf(g, "cp %u w2m default 01h = %d used %d, %d characters got the default\n", cp, r, used, used_n);
		/* characters that map to '?' without being the default (best fit to '?') */
		for (i = 0; i < 0x10000; i++)
			if (out2[i] == '?' && i != '?')
				fprintf(g, " best fit to '?': %04x\n", i);
	}
}

static void hexa(const char* t, const char* p, int n)
{
	int i;
	fprintf(g, "%s", t);
	for (i = 0; i < n; i++)
		fprintf(g, " %02x", (unsigned char) p[i]);
	fprintf(g, "\n");
}

static void hexw(const char* t, const WCHAR* p, int n)
{
	int i;
	fprintf(g, "%s", t);
	for (i = 0; i < n; i++)
		fprintf(g, " %04x", p[i]);
	fprintf(g, "\n");
}

static void edges(UINT cp)
{
	static const WCHAR ws[] = { 0x20ac, 0x0100, 0x4e00, 'a', 0x0301, 'e', 0x0301, 0 };
	static const char ms[] = "\x80\x8e\x9e\x01\x7f" "a";
	char b[16];
	WCHAR w[16];
	BOOL used;
	int r;
	DWORD e;
	unsigned flags[] = { 0, MB_PRECOMPOSED, MB_COMPOSITE, MB_PRECOMPOSED | MB_COMPOSITE, MB_USEGLYPHCHARS,
		MB_ERR_INVALID_CHARS, 0x10, 0x80000000 };
	unsigned wflags[] = { 0, WC_COMPOSITECHECK, WC_COMPOSITECHECK | WC_DISCARDNS, WC_COMPOSITECHECK | WC_SEPCHARS,
		WC_COMPOSITECHECK | WC_DEFAULTCHAR, WC_DEFAULTCHAR, WC_DISCARDNS, 0x400 /* WC_NO_BEST_FIT_CHARS */, 0x80,
		0x8000 };
	unsigned i;
	fprintf(g, "edges cp %u\n", cp);
	for (i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
		memset(w, 0xcc, sizeof(w));
		SetLastError(0);
		r = MultiByteToWideChar(cp, flags[i], ms, -1, w, 16);
		e = GetLastError();
		fprintf(g, " m2w flags %x = %d err %lu", flags[i], r, e);
		hexw("", w, 8);
	}
	for (i = 0; i < sizeof(wflags) / sizeof(wflags[0]); i++) {
		memset(b, 0xcc, sizeof(b));
		used = 7;
		SetLastError(0);
		r = WideCharToMultiByte(cp, wflags[i], ws, -1, b, 16, NULL, &used);
		e = GetLastError();
		fprintf(g, " w2m flags %x = %d err %lu used %d", wflags[i], r, e, used);
		hexa("", b, 9);
	}
	/* buffer too small, size query, default character, NULL arguments */
	memset(w, 0xcc, sizeof(w));
	SetLastError(0);
	r = MultiByteToWideChar(cp, 0, ms, 6, w, 3);
	e = GetLastError();
	fprintf(g, " m2w small = %d err %lu", r, e);
	hexw("", w, 6);
	SetLastError(0);
	r = MultiByteToWideChar(cp, 0, ms, 6, NULL, 0);
	e = GetLastError();
	fprintf(g, " m2w size = %d err %lu\n", r, e);
	SetLastError(0);
	r = MultiByteToWideChar(cp, 0, ms, 0, w, 16);
	e = GetLastError();
	fprintf(g, " m2w len 0 = %d err %lu\n", r, e);
	SetLastError(0);
	r = MultiByteToWideChar(cp, 0, NULL, 3, w, 16);
	e = GetLastError();
	fprintf(g, " m2w NULL src = %d err %lu\n", r, e);
	memset(b, 0xcc, sizeof(b));
	used = 7;
	SetLastError(0);
	r = WideCharToMultiByte(cp, 0, ws, 4, b, 2, "*", &used);
	e = GetLastError();
	fprintf(g, " w2m small = %d err %lu used %d", r, e, used);
	hexa("", b, 5);
	used = 7;
	SetLastError(0);
	r = WideCharToMultiByte(cp, 0, ws, 4, NULL, 0, "*", &used);
	e = GetLastError();
	fprintf(g, " w2m size = %d err %lu used %d\n", r, e, used);
	memset(b, 0xcc, sizeof(b));
	used = 7;
	SetLastError(0);
	r = WideCharToMultiByte(cp, 0, ws, 4, b, 16, "*", &used);
	e = GetLastError();
	fprintf(g, " w2m default * = %d err %lu used %d", r, e, used);
	hexa("", b, 5);
	memset(b, 0xcc, sizeof(b));
	SetLastError(0);
	r = WideCharToMultiByte(cp, 0, ws, 4, b, 16, NULL, NULL);
	e = GetLastError();
	fprintf(g, " w2m no used = %d err %lu", r, e);
	hexa("", b, 5);
	SetLastError(0);
	r = WideCharToMultiByte(cp, 0, NULL, 3, b, 16, NULL, NULL);
	e = GetLastError();
	fprintf(g, " w2m NULL src = %d err %lu\n", r, e);
	SetLastError(0);
	r = WideCharToMultiByte(cp, 0, ws, 0, b, 16, NULL, NULL);
	e = GetLastError();
	fprintf(g, " w2m len 0 = %d err %lu\n", r, e);
}

int main(void)
{
	char log[MAX_PATH], *s;
	unsigned i;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\');
	strcpy(s + 1, "k98cpt.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	fprintf(g, "k98cpt version %08lx ACP %u OEMCP %u\n", GetVersion(), GetACP(), GetOEMCP());
	for (i = 0; i < sizeof(cps) / sizeof(cps[0]); i++) {
		table(cps[i]);
		fflush(g);
	}
	edges(1252);
	edges(775);
	edges(28595);
	edges(CP_ACP);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
