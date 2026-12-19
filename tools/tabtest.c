/*
 *  tabtest - Wine harness for KernelEx-95's TabbedTextOut layout (GPL v2): dte_tabbed of
 *  apilibs/kexbases/k95/k95_dtengine.h against Wine's TabbedTextOutW/GetTabbedTextExtentW over the strings and tab
 *  stops of verify/k98dtxt.c [tab] (W text, euro included; no stops, one stop, three stops, a negative stop, one
 *  negative stop, tab origin 0 and 10) in Arial, Courier New and MS Sans Serif: returned extents and pixels.
 *    wine tabtest.exe        (prints each difference and "tabbed: N of M differ")
 *  Since parity round 5 dte_tabbed follows 98 SE's measured layout (consecutive tabs one by one, a negative stop
 *  only when the text fits), where Wine's differs: such differences are expected.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o tabtest.exe tabtest.c -luser32 -lgdi32
 */
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../apilibs/kexbases/k95/k95_dtengine.h"
#include <stdio.h>

static DWORD hashbm(HBITMAP bm)
{
	static BYTE b[256 / 8 * 64];
	DWORD h = 2166136261u;
	unsigned i;
	GdiFlush();
	GetBitmapBits(bm, sizeof(b), b);
	for (i = 0; i < sizeof(b); i++)
		h = (h ^ b[i]) * 16777619u;
	return h;
}

int main(void)
{
	static const WCHAR t0[] = { 'a', 9, 'b', 9, 'c', 0 };
	static const WCHAR t1[] = { 0x20ac, 9, 0x20ac, 0x20ac, 9, 'x', 0x17d, 0 };
	static const WCHAR t2[] = { 'N', 'a', 'm', 'e', 9, 'P', 'r', 'i', 'c', 'e', ' ', 0x20ac, 9, 9, 'E', 'n', 'd', 0 };
	static const WCHAR t3[] = { 9, 9, 'l', 'e', 'a', 'd', 0 };
	static const WCHAR t4[] = { 'n', 'o', ' ', 't', 'a', 'b', 's', ' ', 0x20ac, 0 };
	static const WCHAR t5[] = { 9, 'x', 9, 'y', 9, 'z', 9, 'w', 0 };
	static const WCHAR* const ts[] = { t0, t1, t2, t3, t4, t5 };
	static const int st1[] = { 40 }, st3[] = { 30, 80, 150 }, stn[] = { 30, -80, 150 }, stm[] = { -40 };
	static const struct { int n; const int* p; } stops[] = { { 0, NULL }, { 1, st1 }, { 3, st3 }, { 3, stn }, { 1, stm } };
	static const char* const faces[] = { "Arial", "Courier New", "MS Sans Serif" };
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bm = CreateBitmap(256, 64, 1, 1, NULL);
	int bad = 0, tot = 0, f, org;
	unsigned i, k;
	SelectObject(dc, bm);
	for (f = 0; f < 3; f++) {
		HFONT fo = CreateFontA(-13, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, faces[f]);
		SelectObject(dc, fo);
		for (i = 0; i < sizeof(ts) / sizeof(ts[0]); i++)
			for (k = 0; k < sizeof(stops) / sizeof(stops[0]); k++)
				for (org = 0; org <= 10; org += 10) {
					int n = lstrlenW(ts[i]);
					RECT rc = { 0, 0, 256, 64 };
					LONG a, b;
					DWORD ha, hb, ea, eb;
					FillRect(dc, &rc, (HBRUSH) GetStockObject(WHITE_BRUSH));
					a = TabbedTextOutW(dc, 4 + org, 4, ts[i], n, stops[k].n, (int*) stops[k].p, org);
					ha = hashbm(bm);
					FillRect(dc, &rc, (HBRUSH) GetStockObject(WHITE_BRUSH));
					b = dte_tabbed(dc, 4 + org, 4, ts[i], n, stops[k].n, stops[k].p, org, ExtTextOutW, 0);
					hb = hashbm(bm);
					ea = GetTabbedTextExtentW(dc, ts[i], n, stops[k].n, (int*) stops[k].p);
					eb = (DWORD) dte_tabbed(dc, 0, 0, ts[i], n, stops[k].n, stops[k].p, 0, NULL, 0);
					tot++;
					if (a != b || ha != hb || ea != eb) {
						bad++;
						printf("f%d t%u s%u o%d: wine %ld/%08lx/%lx kex %ld/%08lx/%lx\n", f, i, k, org, a, ha, ea, b, hb, eb);
					}
				}
		SelectObject(dc, GetStockObject(SYSTEM_FONT));
		DeleteObject(fo);
	}
	printf("tabbed: %d of %d differ\n", bad, tot);
	return 0;
}
