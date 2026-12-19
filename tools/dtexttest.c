/*
 *  dtexttest - Wine harness for KernelEx-95's DrawText layout (GPL v2): verify/k98dtxt.c built with DrawTextA/W and
 *  DrawTextExA/W replaced by the layout of apilibs/kexbases/k95/k95_dtengine.h (plain GDI text functions behind it,
 *  no euro conversion - that is KernelEx's GDI part, k95_eurotext.c). Run it and the plain k98dtxt.exe under Wine
 *  and compare the two logs: the differences are where KernelEx's layout departs from Wine's user32.
 *    wine dtexttest.exe kex.log ; wine k98dtxt.exe wine.log ; diff wine.log kex.log
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o dtexttest.exe dtexttest.c -luser32 -lgdi32
 */
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../apilibs/kexbases/k95/k95_dtengine.h"

static const dte_gdi gdi = { GetTextExtentPoint32A, ExtTextOutA, GetTextExtentPoint32W, ExtTextOutW };

static int WINAPI kDrawTextExA(HDC hdc, LPSTR s, int n, LPRECT rc, UINT f, LPDRAWTEXTPARAMS d)
{
	return dte_DrawTextExA(&gdi, hdc, s, n, rc, f, d);
}

static int WINAPI kDrawTextExW(HDC hdc, LPWSTR s, int n, LPRECT rc, UINT f, LPDRAWTEXTPARAMS d)
{
	return dte_DrawTextExW(&gdi, hdc, s, n, rc, f, d);
}

static int WINAPI kDrawTextA(HDC hdc, LPCSTR s, int n, LPRECT rc, UINT f)
{
	DRAWTEXTPARAMS d;
	dte_tabparams(&f, &d);
	return dte_DrawTextExA(&gdi, hdc, (LPSTR) s, n, rc, f, &d);
}

static int WINAPI kDrawTextW(HDC hdc, LPCWSTR s, int n, LPRECT rc, UINT f)
{
	DRAWTEXTPARAMS d;
	dte_tabparams(&f, &d);
	return dte_DrawTextExW(&gdi, hdc, (LPWSTR) s, n, rc, f, &d);
}

#define DrawTextA kDrawTextA
#define DrawTextW kDrawTextW
#define DrawTextExA kDrawTextExA
#define DrawTextExW kDrawTextExW
#include "../verify/k98dtxt.c"
