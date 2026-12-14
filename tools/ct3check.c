/*
 *  ct3check.c LOG: build-machine check of apilibs/kexbases/Kernel32/locale_ctype3.h (CT_CTYPE3 of KernelEx's
 *  GetStringTypeW on Windows 95 without SHLWAPI 5.0) against Windows 98 SE: looks up all 65536 code units with the
 *  table's own ct3_lookup and compares each with LOG, the log verify/k98ct3.exe writes on stock 98 SE (KernelEx in
 *  an NT mode, which answers with SHLWAPI 5.0's GetStringType3ExW). Prints the differing code units and the total.
 *    cc -O1 -o ct3check tools/ct3check.c && ./ct3check K98CT3.LOG
 */
#include <stdio.h>
#include <string.h>

typedef unsigned short WORD;
typedef unsigned short WCHAR;
#include "../apilibs/kexbases/Kernel32/locale_ctype3.h"

static int ref[65536];

int main(int argc, char** argv)
{
	FILE* f = argc > 1 ? fopen(argv[1], "r") : NULL;
	char line[256];
	unsigned a, b, v, c;
	int seen = 0, bad = 0, missing = 0;
	if (!f) { fprintf(stderr, "usage: ct3check K98CT3.LOG\n"); return 2; }
	for (c = 0; c < 65536; c++)
		ref[c] = -1;
	while (fgets(line, sizeof(line), f))
	{
		if (!strncmp(line, "CT_CTYPE3", 9) && (line[9] == '\n' || line[9] == '\r'))
			seen = 1;
		else if (seen && sscanf(line, "%4x-%4x %4x", &a, &b, &v) == 3 && a <= b && b < 65536)
			for (c = a; c <= b; c++)
				ref[c] = (int) v;
	}
	fclose(f);
	for (c = 0; c < 65536; c++)
	{
		WORD got = ct3_lookup((WCHAR) c);
		if (ref[c] < 0)
			missing++;
		else if (got != ref[c])
		{
			if (bad < 40)
				printf("%04x: table %04x, 98 %04x\n", c, got, ref[c]);
			bad++;
		}
	}
	printf("ct3check: %d of 65536 the same as the log, %d differ, %d not in the log (%d runs)\n",
			65536 - bad - missing, bad, missing, CT3_NRUNS);
	return bad || missing ? 1 : 0;
}
