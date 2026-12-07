/*
 *  utfcheck.c LOG [SEED [SHOW]]: build-machine check of apilibs/kexbases/k95/k95utf.c (KernelEx's CP_UTF8/CP_UTF7 for Windows 95)
 *  against Windows 98 SE: replays the 20000 cases of verify/k98utfz.h and compares each line with LOG, the
 *  k98utfz.log of stock 98 SE (KernelEx 4.5.2's wrapper clears MB_ERR_INVALID_CHARS / WC_ERR_INVALID_CHARS for
 *  these code pages before KERNEL32 sees them; the same is done here).
 *    cc -O1 -o utfcheck tools/utfcheck.c && ./utfcheck k98utfz_98.log
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../verify/k98utfz.h"
#include "../apilibs/kexbases/k95/k95utf.c"

int main(int argc, char** argv)
{
	FILE* f = argc > 1 ? fopen(argv[1], "r") : NULL;
	static const unsigned cps[] = { 65001, 65000 };
	char ref[4096], got[4096];
	int k, m, i, j, bad = 0, shown = 0, total = 0;
	if (!f) { fprintf(stderr, "usage: utfcheck k98utfz.log\n"); return 2; }
	utfz_seed = argc > 2 ? (unsigned) atoi(argv[2]) : 1;
	for (k = 0; k < 2; k++)
		for (m = 0; m < 2; m++)
			for (i = 0; i < UTFZ_COUNT; i++) {
				utfz_case c; int r, lim; unsigned e; char* p = got;
				utfz_make(&c, m, cps[k]);
				if (m == 0) {
					unsigned short out[64];
					memset(out, 0xcc, sizeof(out));
					r = k95utf_m2w(c.cp, c.flags & ~8u, (const char*) c.mb, c.inlen, c.outlen ? out : NULL, c.outlen, &e);
					p += sprintf(p, "%u M %d %d %u", c.cp, i, r, e);
					lim = c.outlen < 64 ? c.outlen : 64;
					for (j = 0; j < lim && (r > 0 ? j < r : out[j] != 0xcccc); j++) p += sprintf(p, " %04x", out[j]);
				} else {
					unsigned char out[96];
					memset(out, 0xcc, sizeof(out));
					r = k95utf_w2m(c.cp, c.flags & ~0x80u, c.wc, c.inlen, c.outlen ? (char*) out : NULL, c.outlen,
							c.defs & 1, c.defs & 2, &e);
					p += sprintf(p, "%u W %d %d %u u7", c.cp, i, r, e);
					lim = c.outlen < 96 ? c.outlen : 96;
					for (j = 0; j < lim && (r > 0 ? j < r : out[j] != 0xcc); j++) p += sprintf(p, " %02x", out[j]);
				}
				if (!fgets(ref, sizeof(ref), f)) { fprintf(stderr, "log ends early\n"); return 2; }
				ref[strcspn(ref, "\r\n")] = 0;
				total++;
				if (strcmp(ref, got)) {
					bad++;
					if (shown++ < (argc > 3 ? atoi(argv[3]) : 25)) {
						int q;
						printf("case %s\n  98 : %s\n  ours: %s\n  in:", c.cp == 65001 ? (m ? "W8" : "M8") : (m ? "W7" : "M7"), ref, got);
						if (m == 0) for (q = 0; q < c.n; q++) printf(" %02x", c.mb[q]);
						else for (q = 0; q < c.n; q++) printf(" %04x", c.wc[q]);
						printf("  inlen %d outlen %d flags %x defs %d\n", c.inlen, c.outlen, c.flags, c.defs);
					}
				}
			}
	printf("%d of %d cases differ\n", bad, total);
	return bad != 0;
}
