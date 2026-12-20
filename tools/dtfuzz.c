/*
 *  dtfuzz - random DrawTextA/DrawTextExA calls through k95_dtengine.h with tools/dtreplay.c's stand-in DC (GPL v2).
 *  Each case (random text of tabs, line ends, spaces, prefixes, separators and 80h; random format bits, rectangle,
 *  count, DRAWTEXTPARAMS) runs twice with different garbage on the stack below it: a call that does not return
 *  within 2 seconds is reported as a hang, a result (return value, rectangle, DT_MODIFYSTRING buffer, uiLengthDrawn,
 *  drawn segments) that differs between the two runs as a read of uninitialised memory, and bytes written beyond
 *  count + 4 as an overwrite. The widths come from a k98dtxt log ([wid] and font lines).
 *    gcc -O1 -I. -Itools/dtreplay -Iapilibs/kexbases/k95 -o dtfuzz tools/dtfuzz.c ; ./dtfuzz k98dtxt.log 3000000 1
 *  (also with -fsanitize=address,undefined)
 */
#define main dtreplay_main
#include "tools/dtreplay.c"
#undef main
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>

static long cur_it;
static void on_alarm(int sg) { (void) sg; fprintf(stderr, "HANG case %ld\n", cur_it); _exit(2); }
__attribute__((noinline)) static void pollute(int v)
{
	volatile unsigned char big[32768];
	(void) big;
	int i;
	for (i = 0; i < 32768; i++)
		big[i] = (unsigned char) (v + i * 7);
}

typedef struct { int r; RECT rc; char ab[128]; char sig[8192]; UINT drawn; } res;

__attribute__((noinline)) static void run(res* o, int mode, int font, const char* s, int len, int n, RECT rc, UINT f,
	DRAWTEXTPARAMS dp, int pv)
{
	pollute(pv);
	memset(o->ab, '~', 128);
	memcpy(o->ab, s, len + 1);
	cur = font;
	sl = 0;
	sig[0] = 0;
	mx = my = 0;
	o->rc = rc;
	alarm(2);
	if (mode)
	{
		DRAWTEXTPARAMS d;
		UINT ff = f;
		dte_tabparams(&ff, &d);
		o->r = dte_DrawTextExA(&gdi, 100 + cur, o->ab, n, &o->rc, ff, &d);
		o->drawn = 0;
	}
	else
	{
		o->r = dte_DrawTextExA(&gdi, 100 + cur, o->ab, n, &o->rc, f & ~DT_TABSTOP, &dp);
		o->drawn = dp.uiLengthDrawn;
	}
	alarm(0);
	strcpy(o->sig, sig);
}

int main(int argc, char** argv)
{
	static const char al[] = "ab  \t\t\r\n&&\\.:/x\x80Wi";
	static const UINT bits[] = { DT_CENTER, DT_RIGHT, DT_VCENTER, DT_BOTTOM, DT_WORDBREAK, DT_SINGLELINE, DT_EXPANDTABS,
		DT_TABSTOP, DT_NOCLIP, DT_EXTERNALLEADING, DT_CALCRECT, DT_NOPREFIX, DT_INTERNAL, DT_EDITCONTROL,
		DT_PATH_ELLIPSIS, DT_END_ELLIPSIS, DT_MODIFYSTRING, DT_RTLREADING, DT_WORD_ELLIPSIS, 0x80000, DT_HIDEPREFIX,
		DT_PREFIXONLY };
	static res r1, r2;
	FILE* lf = argc > 3 ? fopen(argv[1], "r") : NULL;
	char line[4096];
	long iters, it;
	int i, bad = 0;
	if (!lf)
	{
		fprintf(stderr, "dtfuzz <k98dtxt.log> <cases> <seed>\n");
		return 1;
	}
	iters = atol(argv[2]);
	while (fgets(line, sizeof(line), lf))
	{
		int f, h, a, d, in, e, av;
		char* p;
		if (sscanf(line, "font %d", &f) == 1 && (p = strstr(line, " h ")) &&
				sscanf(p, " h %d asc %d desc %d int %d ext %d ave %d", &h, &a, &d, &in, &e, &av) == 6)
		{
			H[f] = h; ASC[f] = a; EXT[f] = e; AVE[f] = av;
		}
		if (!strncmp(line, "wid f", 5))
		{
			int off;
			f = line[5] - '0';
			p = line + 7;
			for (i = 0; i < 256; i++)
			{
				sscanf(p, "%d%n", &W[f][i], &off);
				p += off;
			}
		}
	}
	srand(atoi(argv[3]));
	signal(SIGALRM, on_alarm);
	for (it = 0; it < iters; it++)
	{
		char s[64];
		int len = rand() % 30, n, font, mode;
		RECT rc;
		UINT f = 0;
		DRAWTEXTPARAMS dp;
		for (i = 0; i < len; i++)
			s[i] = al[rand() % (sizeof(al) - 1)];
		s[len] = 0;
		for (i = 0; i < (int) (sizeof(bits) / sizeof(bits[0])); i++)
			if (rand() % 3 == 0)
				f |= bits[i];
		if (f & DT_TABSTOP)
			f |= (rand() % 16) << 8;
		font = rand() % 4;
		rc.left = rand() % 20;
		rc.top = rand() % 20 - 10;
		rc.right = rc.left + rand() % 90 - 5;
		rc.bottom = rc.top + rand() % 60 - 5;
		n = rand() % 5 == 0 ? rand() % (len + 1) : -1;
		dp.cbSize = sizeof(dp);
		dp.iTabLength = rand() % 6;
		dp.iLeftMargin = rand() % 8;
		dp.iRightMargin = rand() % 8;
		dp.uiLengthDrawn = 0;
		mode = rand() & 1;
		cur_it = it;
		run(&r1, mode, font, s, len, n, rc, f, dp, 0);
		run(&r2, mode, font, s, len, n, rc, f, dp, 0x41);
		if (r1.r != r2.r || memcmp(&r1.rc, &r2.rc, sizeof(RECT)) || memcmp(r1.ab, r2.ab, 128) || strcmp(r1.sig, r2.sig) ||
				r1.drawn != r2.drawn)
		{
			if (bad++ < 10)
			{
				fprintf(stderr, "UNINIT case %ld font %d f %x n %d mode %d rc %d,%d,%d,%d tab %d lm %d rm %d s ", it,
					font, f, n, mode, (int) rc.left, (int) rc.top, (int) rc.right, (int) rc.bottom, dp.iTabLength, dp.iLeftMargin,
					dp.iRightMargin);
				for (i = 0; i < len; i++)
					fprintf(stderr, "\\x%02x", (unsigned char) s[i]);
				fprintf(stderr, "\n");
			}
		}
		for (i = len + 5; i < 128; i++)
			if (r1.ab[i] != '~')
			{
				fprintf(stderr, "OVERWRITE case %ld\n", it);
				bad++;
				break;
			}
	}
	printf("%ld cases, %d bad\n", iters, bad);
	return bad != 0;
}
