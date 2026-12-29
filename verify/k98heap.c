/*
 *  k98heap - which parts of a freed heap block can still be read, as Windows 98 SE leaves them (GPL v2). Programs written on
 *  Windows 98 or NT can read a block shortly after they freed it without noticing (Office 2003's text services do).
 *
 *    k98heap           (log k98heap.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98heap.exe k98heap.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* f;

/* a character per 512 bytes: r = readable with the old contents, x = readable but changed, . = not readable */
static void map(const char* what, BYTE* p, DWORD size)
{
	char s[300];
	DWORD i, n = 0;
	for (i = 0 ; i < size && n < sizeof(s) - 1 ; i += 512)
	{
		DWORD at = i + 256 < size ? i + 256 : size - 1;
		s[n++] = IsBadReadPtr(p + at, 1) ? '.' : p[at] == 0x5a ? 'r' : 'x';
	}
	s[n] = 0;
	fprintf(f, "%s size %lu: %s\n", what, size, s);
}

int main(void)
{
	static const DWORD sizes[] = { 600, 3000, 4000, 4096, 5000, 6000, 8000, 8192, 10000, 12000, 12288, 14000, 16384, 20000, 32768, 40000, 65536,
			100000, 131072 };
	char path[MAX_PATH], name[60], *p;
	int i, k, order;
	GetModuleFileNameA(NULL, path, MAX_PATH);
	p = strrchr(path, '\\');
	strcpy(p ? p + 1 : path, "k98heap.log");
	if (!(f = fopen(path, "w")))
		return 1;
	for (k = 0 ; k < 4 ; k++)              /* LocalAlloc, HeapAlloc on the process heap, on an own heap, GlobalAlloc */
	for (order = 0 ; order < 2 ; order++)  /* block with used neighbours; or freed as the last block */
	for (i = 0 ; i < (int) (sizeof(sizes) / sizeof(sizes[0])) ; i++)
	{
		HANDLE h = k == 2 ? HeapCreate(0, 4096, 0) : GetProcessHeap();
		BYTE *a, *b, *c = NULL;
		static const char* const kind[] = { "LocalAlloc", "HeapAlloc", "own heap", "GlobalAlloc" };
#define GET(n) (BYTE*) (k == 0 ? LocalAlloc(LMEM_FIXED, n) : k == 3 ? GlobalAlloc(GMEM_FIXED, n) : HeapAlloc(h, 0, n))
#define PUT(q) (k == 0 ? (void) LocalFree(q) : k == 3 ? (void) GlobalFree(q) : (void) HeapFree(h, 0, q))
		a = GET(100);
		b = GET(sizes[i]);
		if (!order)
			c = GET(100);
		if (!a || !b)
			continue;
		memset(b, 0x5a, sizes[i]);
		PUT(b);
		sprintf(name, "%s, %s", kind[k], order ? "last block" : "between others");
		map(name, b, sizes[i]);
		if (c)
			PUT(c);
		PUT(a);
		if (k == 2)
			HeapDestroy(h);
	}
	fclose(f);
	return 0;
}
