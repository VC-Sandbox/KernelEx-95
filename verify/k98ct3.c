/*
 *  k98ct3 - GetStringTypeW and GetStringTypeExW with CT_CTYPE3 (GPL v2). KernelEx answers CT_CTYPE3 with
 *  SHLWAPI's GetStringType3ExW, an ordinal-only export (#35) of SHLWAPI 5.0. Writes, for all 65536 characters, runs
 *  of equal C3_* values ("first-last value"), one call per character and one call for the whole range, to
 *  C:\K98CT3.LOG (or argv[1]), then the totals.
 *  Windows 95's SHLWAPI 4.70 has PathGetArgsW at ordinal 35: before the fix, KernelEx called it with GetStringTypeW's
 *  three arguments, which faulted (read of FFFFFFFF in SHLWAPI) and left the stack 8 bytes off - seen in the Inno
 *  Setup 5.3 installers of Real Alternative 2.0.1 and K-Lite 5.9.0 in KernelEx's NT modes.
 *  Build: i686-w64-mingw32-gcc -O2 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98ct3.exe k98ct3.c
 */
#include <windows.h>
#include <stdio.h>

static WCHAR all[65536];
static WORD one[65536], whole[65536];

static void runs(FILE* f, const char* what, const WORD* t)
{
	DWORD i, start = 0, n = 0;
	fprintf(f, "%s\n", what);
	for (i = 1 ; i <= 65536 ; i++)
		if (i == 65536 || t[i] != t[start])
		{
			fprintf(f, "%04lx-%04lx %04x\n", start, i - 1, t[start]);
			start = i;
			n++;
		}
	fprintf(f, "%s: %lu runs\n", what, n);
}

int main(int argc, char** argv)
{
	FILE* f = fopen(argc > 1 ? argv[1] : "C:\\K98CT3.LOG", "w");
	DWORD i, bad = 0, sum = 0;
	BOOL r1 = TRUE, r2, r3;
	WORD ex[4] = { 0 };
	if (!f)
		return 1;
	for (i = 0 ; i < 65536 ; i++)
	{
		WCHAR c = (WCHAR) i;
		all[i] = c;
		if (!GetStringTypeW(CT_CTYPE3, &c, 1, &one[i]))
			r1 = FALSE;
	}
	SetLastError(0);
	r2 = GetStringTypeW(CT_CTYPE3, all, 65536, whole);
	fprintf(f, "per character %s, whole range %s err %lu\n", r1 ? "ok" : "FAILED", r2 ? "ok" : "FAILED", GetLastError());
	for (i = 0 ; i < 65536 ; i++)
	{
		if (one[i] != whole[i])
			bad++;
		sum = sum * 31 + one[i];
	}
	fprintf(f, "per character vs whole range: %lu differ; checksum %08lx\n", bad, sum);
	r3 = GetStringTypeExW(LOCALE_USER_DEFAULT, CT_CTYPE3, L"aZ1 ", 4, ex);
	fprintf(f, "GetStringTypeExW 'aZ1 ' %s: %04x %04x %04x %04x\n", r3 ? "ok" : "FAILED", ex[0], ex[1], ex[2], ex[3]);
	runs(f, "CT_CTYPE3", one);
	/* edge cases (added after the first 98 SE measurement; lines after the runs, so the runs stay comparable):
	   count 0 and count -1 (the string with its terminator); the output words are pre-set to 0xCCCC */
	{
		WORD e[4];
		DWORD k;
		BOOL r;
		for (k = 0 ; k < 2 ; k++)
		{
			e[0] = e[1] = e[2] = e[3] = 0xCCCC;
			SetLastError(0);
			r = GetStringTypeW(CT_CTYPE3, L"a\x30AB", k ? -1 : 0, e);
			fprintf(f, "count %d: %s err %lu: %04x %04x %04x %04x\n", k ? -1 : 0, r ? "ok" : "FAILED",
					GetLastError(), e[0], e[1], e[2], e[3]);
		}
	}
	fclose(f);
	return 0;
}
