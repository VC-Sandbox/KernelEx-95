/*
 *  k98lstr - lstrcpyW / lstrcatW test (GPL v2). Windows 98's KERNEL32 implements both; Windows 95 exports them as
 *  "not implemented" stubs (error 120), which broke installers built with Unicode NSIS (Firefox 8: its System
 *  plugin builds strings with them). Run on stock 98 SE and on 95 with KernelEx; compare k98lstr.log.
 *  Then "k98lstr fault 1" .. "8" append one line each: an unmapped pointer (1-4) or NULL (5-8); no line = a crash.
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98lstr.exe k98lstr.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)

static void show(const char* what, LPWSTR r, LPWSTR base, const WCHAR* buf, DWORD e)
{
	char s[128]; int i;
	for (i = 0; i < 20 && buf && buf[i]; i++) s[i] = buf[i] < 128 ? (char) buf[i] : '?';
	s[buf ? i : 0] = 0;
	P("%-28s -> %s err %lu  '%s'", what, r == NULL ? "NULL" : r == base ? "dst" : "other", e, s);
}

int main(int argc, char** argv)
{
	WCHAR d[64]; LPWSTR r; DWORD e;
	if (argc > 1) {   /* "k98lstr fault N": one call with an unmapped pointer (0x10000000) or NULL; a crash shows as no line */
		int n = atoi(argv[2]);
		g = fopen("k98lstr.log", "a");
		lstrcpyW(d, L"keep");
		SetLastError(0xdead);
		r = n == 1 ? lstrcpyW((LPWSTR) 0x10000000, L"abc") : n == 2 ? lstrcpyW(d, (LPCWSTR) 0x10000000)
				: n == 3 ? lstrcatW((LPWSTR) 0x10000000, L"abc") : n == 4 ? lstrcatW(d, (LPCWSTR) 0x10000000)
				: n == 5 ? lstrcpyW(d, NULL) : n == 6 ? lstrcatW(d, NULL) : n == 7 ? lstrcpyW(NULL, L"abc")
				: lstrcatW(NULL, L"abc");
		e = GetLastError();
		/* case 5 (lstrcpyW, NULL source): 98 copies whatever it reads there - the content is not compared */
		if (n == 5)
			P("fault case %d -> %s err %lu", n, r == NULL ? "NULL" : r == d ? "dst" : "other", e == 0xdead ? 0 : e);
		else
			P("fault case %d -> %s err %lu  dst '%c%c%c%c'", n, r == NULL ? "NULL" : r == d ? "dst" : "other",
					e == 0xdead ? 0 : e, (char) d[0], (char) d[1], (char) d[2], (char) d[3]);
		fclose(g);
		return 0;
	}
	g = fopen("k98lstr.log", "w");
	if (!g) return 1;
#define T(name, call, dst) do { SetLastError(0xdead); r = call; e = GetLastError(); show(name, r, dst, dst, e == 0xdead ? 0 : e); } while (0)
	memset(d, 0, sizeof(d)); T("lstrcpyW abc", lstrcpyW(d, L"abc"), d);
	T("lstrcatW +de", lstrcatW(d, L"de"), d);
	T("lstrcpyW empty", lstrcpyW(d, L""), d);
	T("lstrcatW to empty", lstrcatW(d, L"xyz"), d);
	T("lstrcatW empty src", lstrcatW(d, L""), d);
	/* NULL and other low addresses are not special to 98's functions: they copy through them, and on 9x low memory is
	 * shared, ordinary memory (its content depends on what ran before) - so only report whether it is accessible */
	P("low memory: read 0 %s, write 0 %s, read 16 %s, write 16 %s", IsBadReadPtr((void*) 0, 2) ? "bad" : "ok",
			IsBadWritePtr((void*) 0, 2) ? "bad" : "ok", IsBadReadPtr((void*) 16, 2) ? "bad" : "ok",
			IsBadWritePtr((void*) 16, 2) ? "bad" : "ok");
	{   /* non-ASCII and a long string */
		WCHAR big[200]; int i; for (i = 0; i < 150; i++) big[i] = (WCHAR) (0x100 + i); big[150] = 0;
		WCHAR o[200]; o[0] = 0x263a; o[1] = 0;
		SetLastError(0xdead); r = lstrcatW(o, big); e = GetLastError();
		P("%-28s -> %s err %lu len %d first %04x last %04x", "lstrcatW long non-ASCII", r == o ? "dst" : "?", e == 0xdead ? 0 : e,
				lstrlenW(o), o[0], o[150]);
	}
	P("done");
	fclose(g);
	return 0;
}
