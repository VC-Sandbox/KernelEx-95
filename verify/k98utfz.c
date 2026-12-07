/*
 *  k98utfz - randomized UTF-8/UTF-7 conversion test (GPL v2): 20000 deterministic cases (k98utfz.h) through
 *  MultiByteToWideChar and WideCharToMultiByte with CP_UTF8 and CP_UTF7. Logs, per case, the result, the error
 *  and the whole output buffer as far as the call may write it (partial writes included). Run on stock Windows 98
 *  SE (reference; also used by tools/utfcheck.c on the build machine) and on Windows 95 with KernelEx; compare
 *  k98utfz.log line by line. Optional argument: the generator seed (default 1).
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98utfz.exe k98utfz.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "k98utfz.h"

int main(int argc, char** argv)
{
	FILE* g = fopen("k98utfz.log", "w");
	static const unsigned cps[] = { 65001, 65000 };
	int k, m, i, j;
	if (!g) return 1;
	utfz_seed = argc > 1 ? (unsigned) atoi(argv[1]) : 1;   /* another seed: another 20000 cases */
	for (k = 0; k < 2; k++)
		for (m = 0; m < 2; m++)
			for (i = 0; i < UTFZ_COUNT; i++) {
				utfz_case c; int r, lim; DWORD e;
				utfz_make(&c, m, cps[k]);
				SetLastError(0xdead);
				if (m == 0) {
					WCHAR out[64];
					memset(out, 0xcc, sizeof(out));
					r = MultiByteToWideChar(c.cp, c.flags, (const char*) c.mb, c.inlen, c.outlen ? out : NULL, c.outlen);
					e = GetLastError();
					fprintf(g, "%u M %d %d %lu", c.cp, i, r, e == 0xdead ? 0 : e);
					lim = c.outlen < 64 ? c.outlen : 64;
					for (j = 0; j < lim && (r > 0 ? j < r : out[j] != 0xcccc); j++) fprintf(g, " %04x", out[j]);
				} else {
					unsigned char out[96]; char def = '?'; BOOL used = 7;
					memset(out, 0xcc, sizeof(out));
					r = WideCharToMultiByte(c.cp, c.flags, (const WCHAR*) c.wc, c.inlen, c.outlen ? (char*) out : NULL,
							c.outlen, c.defs & 1 ? &def : NULL, c.defs & 2 ? &used : NULL);
					e = GetLastError();
					fprintf(g, "%u W %d %d %lu u%d", c.cp, i, r, e == 0xdead ? 0 : e, (int) used);
					lim = c.outlen < 96 ? c.outlen : 96;
					for (j = 0; j < lim && (r > 0 ? j < r : out[j] != 0xcc); j++) fprintf(g, " %02x", out[j]);
				}
				fprintf(g, "\n");
			}
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
