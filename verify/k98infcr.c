/*
 *  k98infcr - INF line ends (GPL v2): continued lines ("\" at the end) before CR CR LF, blank lines, comments, spaces and
 *  a new section, and CR CR LF, lone CR and lone LF without a continuation. Writes C:\K98INFCR.INF itself, log
 *  C:\K98INFCR.LOG; diff a 98 SE and a 95 log.
 *  (shdoc401.dll of IE 6 has CR CR LF after "\" in its built-in INF.)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,windows:4.0 -o k98infcr.exe k98infcr.c -lsetupapi
 */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
static const char inf[] =
	"[Version]\r\nSignature=\"$Chicago$\"\r\n"
	"[A]\r\na=1,\\\r\r\n2,\\\r\r\n3\r\nz=9\r\n"
	"[B]\r\na=1,\\\r\n\r\n2\r\nz=9\r\n"
	"[C]\r\na=1,\\\r\n   \r\n2\r\nz=9\r\n"
	"[D]\r\na=1,\\\r\n; c\r\n2\r\nz=9\r\n"
	"[E]\r\na=1,\\ ; c\r\n2\r\nz=9\r\n"
	"[F]\r\na=1,2\r\r\nb=3\r\r\nz=9\r\n"
	"[G]\r\na=1,2\rb=3\rz=9\r\n"
	"[H]\r\na=1,2\nb=3,\\\n4\nz=9\r\n"
	"[I]\r\na=1,\\\r2\r\nz=9\r\n"
	"[J]\r\na=1,\\\r\n[J2]\r\nb=2\r\nz=9\r\n"
	"[K]\r\na=\"1,\\\r\n2\"\r\nz=9\r\n"
	"[L]\r\na=1,\\\r\n\r\n\r\n\r\n2\r\nz=9\r\n"
	"[M]\r\na=1\\\r\r\n2\r\nz=9\\\r\n"
	"[N]\r\na=1,\\\t \r\n\t2\r\nz=9,x\\y\r\n"
	"[O]\r\nz=9,\\";
int main(void)
{
	static const char* s[] = {"A","B","C","D","E","F","G","H","I","J","J2","K","L","M","N","O"};
	FILE* f = fopen("C:\\K98INFCR.INF", "wb"); HINF h; UINT e = 0; INFCONTEXT x; int i; DWORD k, n; char b[600], *p; BOOL r;
	fwrite(inf, 1, sizeof(inf) - 1, f); fclose(f); f = fopen("C:\\K98INFCR.LOG", "w");
	h = SetupOpenInfFileA("C:\\K98INFCR.INF", NULL, INF_STYLE_WIN4, &e); fprintf(f, "open %d err %lx line %u\n", h != INVALID_HANDLE_VALUE, h != INVALID_HANDLE_VALUE ? 0 : GetLastError(), e);
	for (i = 0 ; i < 16 ; i++)
	{
		fprintf(f, "[%s] %ld\n", s[i], SetupGetLineCountA(h, s[i]));
		for (r = SetupFindFirstLineA(h, s[i], NULL, &x) ; r ; r = SetupFindNextLine(&x, &x))
		{
			fprintf(f, "  n=%lu", SetupGetFieldCount(&x));
			for (k = 0 ; k <= 6 ; k++)
				if (SetupGetStringFieldA(&x, k, b, sizeof(b), &n))
				{
					for (p = b ; *p ; p++) if (*p == '\r') *p = 'R'; else if (*p == '\n') *p = 'N'; else if (*p == '\t') *p = 'T';
					fprintf(f, " %lu<%s>", k, b);
				}
			fprintf(f, "\n");
		}
	}
	fclose(f); return 0;
}
