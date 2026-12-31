/*
 *  k98img - MSIMG32.DLL (AlphaBlend, TransparentBlt, GradientFill, vSetDdrawflag, DllInitialize) (GPL v2).
 *  The EXE imports MSIMG32 statically: on plain Windows 95 (no MSIMG32.DLL) it does not load at all; with
 *  KernelEx it loads only if KernelEx serves its own MSIMG32 (HKLM\Software\KernelEx\KnownDLLs). Run it
 *    - on Windows 98 SE with KernelEx disabled for the EXE (98's own MSIMG32 from SYSTEM: the reference),
 *    - on Windows 98 SE with KernelEx enabled (KernelEx's MSIMG32: 4.5.2's code),
 *    - on Windows 95 with KernelEx 95, enabled and disabled for the EXE,
 *  and diff the logs. [load] names the folder the DLL came from (system / other) and the exports; [alpha],
 *  [transparent] and [gradient] draw into 32-, 24-, 16- (5-5-5) and 8-bit (6x6x6 cube + greys) DIB sections and log
 *  each call's answer, its last error (set to 57005 before the call) and a checksum of the target's bits.
 *  Every case runs in a child process (the parent only writes the headers): each target depth of each section is one
 *  child, every AlphaBlend into the 8-bit DIB section and GradientFill with NULL vertex or mesh arrays a child of its
 *  own. A child that faults logs the case, the exception, the faulting module and offset (and for an access violation
 *  the address it touched) and ends; the parent then starts the next case in a new child, so one fault loses one case
 *  (with 98 SE's own MSIMG32 the probe process has died in its first case and in its first case into the 8-bit DIB
 *  section, with no fault details). Each child calls vSetDdrawflag first, as the single process of the first probe
 *  did.
 *  [stack] repeats "dib32 SCA 128" as the first AlphaBlend of a child after filling 16 KB of the stack below the call
 *  with 00, CC and 5A: different answers or sums there mean the DLL reads stack memory it did not write (98 SE's 1:1
 *  blends gave different sums in two runs of the same EXE, and the same first case ran in one build and died in
 *  another, where the case code is the same and AlphaBlend runs deeper on the stack).
 *  Added later, after [stack] so the old lines keep their places: [alpha2] (AlphaBlend's answer with a clipped
 *  destination: 98 SE answers 24 for the clipped 32x24 blend - rows of what, destination or source?), [transparent2]
 *  (TransparentBlt checks [transparent] did not try, and the last error of a success from 24-, 16- and 8-bit
 *  sources: 98 leaves 87 after a success from a 32-bit source), [gradient2] (vertex indices out of range, a degenerate
 *  triangle next to a good one) and [first] (98 leaves last error 0 after a process's first call: once per process
 *  or once per function?).
 *  Usage: k98img [log]      (default C:\K98IMG.LOG)
 *         (child: k98img log section depth first end - section a/t/g/s, cases first..end-1 of that depth)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98img.exe k98img.c
 *         -lmsimg32 -lgdi32 -lversion
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifndef AC_SRC_ALPHA
#define AC_SRC_ALPHA 0x01
#endif

static FILE* g;
static char g_log[MAX_PATH];
static struct { const struct sec_t* sec; unsigned t, c; } g_cur;   /* child: the case running (for the fault line) */
#define LOG(...) do { fprintf(g, __VA_ARGS__); fflush(g); } while (0)
#define PRE() SetLastError(0xDEAD)
#define LE() GetLastError()

#define DW 64
#define DH 48
#define SW 32
#define SH 24

typedef struct { HDC dc; HBITMAP bm; HGDIOBJ old; BYTE* px; int w, h, bpp, stride; } dib;

static BOOL dib_new(dib* d, int w, int h, int bpp)
{
	struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi;
	void* p = NULL;
	int i;
	ZeroMemory(&bi, sizeof(bi));
	ZeroMemory(d, sizeof(*d));
	bi.h.biSize = sizeof(BITMAPINFOHEADER);
	bi.h.biWidth = w;
	bi.h.biHeight = -h;
	bi.h.biPlanes = 1;
	bi.h.biBitCount = (WORD) bpp;
	if (bpp == 1)
	{
		bi.c[1].rgbRed = bi.c[1].rgbGreen = bi.c[1].rgbBlue = 255;
	}
	else
	{
		for (i = 0 ; i < 216 ; i++)
		{
			bi.c[i].rgbRed = (BYTE) ((i % 6) * 51);
			bi.c[i].rgbGreen = (BYTE) (((i / 6) % 6) * 51);
			bi.c[i].rgbBlue = (BYTE) ((i / 36) * 51);
		}
		for ( ; i < 256 ; i++)
			bi.c[i].rgbRed = bi.c[i].rgbGreen = bi.c[i].rgbBlue = (BYTE) ((i - 216) * 6 + 8);
	}
	d->dc = CreateCompatibleDC(NULL);
	d->bm = CreateDIBSection(NULL, (BITMAPINFO*) &bi, DIB_RGB_COLORS, &p, NULL, 0);
	if (!d->dc || !d->bm)
		return FALSE;
	d->old = SelectObject(d->dc, d->bm);
	d->px = (BYTE*) p;
	d->w = w;
	d->h = h;
	d->bpp = bpp;
	d->stride = ((w * bpp + 31) / 32) * 4;
	return TRUE;
}

static void dib_free(dib* d)
{
	if (d->dc)
	{
		SelectObject(d->dc, d->old);
		DeleteDC(d->dc);
	}
	if (d->bm)
		DeleteObject(d->bm);
	ZeroMemory(d, sizeof(*d));
}

static DWORD sum(const dib* d)
{
	DWORD s = 0;
	int i, n = d->stride * d->h;
	GdiFlush();
	for (i = 0 ; i < n ; i++)
		s = s * 31 + d->px[i];
	return s;
}

/* the destination's background: a smooth pattern drawn with SetPixelV (the same colours on every depth) */
static void background(dib* d)
{
	int x, y;
	for (y = 0 ; y < d->h ; y++)
		for (x = 0 ; x < d->w ; x++)
			SetPixelV(d->dc, x, y, RGB((x * 4) & 255, (y * 5) & 255, ((x + y) * 3 + 60) & 255));
	GdiFlush();
}

/* a 32-bit source with an alpha channel (premultiplied, as AlphaBlend requires) */
static void source32(dib* s)
{
	int x, y;
	GdiFlush();
	for (y = 0 ; y < s->h ; y++)
		for (x = 0 ; x < s->w ; x++)
		{
			BYTE* p = s->px + y * s->stride + x * 4;
			unsigned a = (x * 8 + y * 3) & 255;
			unsigned r = (x * 9 + 20) & 255, gg = (y * 11 + 40) & 255, b = ((x ^ y) * 7) & 255;
			p[0] = (BYTE) (b * a / 255);
			p[1] = (BYTE) (gg * a / 255);
			p[2] = (BYTE) (r * a / 255);
			p[3] = (BYTE) a;
		}
}

static void source_any(dib* s)
{
	int x, y;
	for (y = 0 ; y < s->h ; y++)
		for (x = 0 ; x < s->w ; x++)
			SetPixelV(s->dc, x, y, (x + y) % 5 == 0 ? RGB(255, 0, 255) : RGB((x * 9 + 20) & 255, (y * 11 + 40) & 255,
				((x ^ y) * 7) & 255));
	GdiFlush();
}

static const int g_bpps[] = { 32, 24, 16, 8 };

/* the stack below the caller: 16 KB filled with v (the next call's frame lies in it) */
static void __attribute__((noinline)) stack_fill(int v)
{
	volatile BYTE b[16384];
	int i;
	for (i = 0 ; i < (int) sizeof(b) ; i++)
		b[i] = (BYTE) v;
}

/********************************* [alpha] *********************************/

static const char* const g_alpha_cases[] = {
	"SCA 128", "SCA 255", "SCA 0", "per-pixel SCA 255", "per-pixel SCA 100", "stretch x2 SCA 200",
	"shrink per-pixel", "source = destination, overlapping", "source rectangle past the bitmap",
	"negative destination width", "negative source width", "BlendOp 1", "BlendFlags 1", "AlphaFormat 2",
	"NULL destination DC", "NULL source DC", "zero width", "per-pixel, 24-bit source", "destination MM_ANISOTROPIC x2",
	"per-pixel, 8-bit source", "destination clipped", "source origin negative" };

/* one AlphaBlend case c into the depth g_bpps[t]; fill >= 0: the stack below the call is filled with it first */
static void alpha_one(unsigned t, unsigned c, const char* label, int fill)
{
	dib d, s;
	BLENDFUNCTION bf;
	BOOL r;
	HDC sdc;
	int xd = 8, yd = 6, wd = SW, hd = SH, xs = 0, ys = 0, ws = SW, hs = SH;
	if (!dib_new(&d, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-34s -> no target DIB section\n", g_bpps[t], label);
		dib_free(&d);
		return;
	}
	dib_new(&s, SW, SH, c == 17 ? 24 : c == 19 ? 8 : 32);
	background(&d);
	if (c == 17 || c == 19)
		source_any(&s);
	else
		source32(&s);
	sdc = s.dc;
	bf.BlendOp = AC_SRC_OVER;
	bf.BlendFlags = 0;
	bf.SourceConstantAlpha = 128;
	bf.AlphaFormat = 0;
	switch (c)
	{
	case 1: bf.SourceConstantAlpha = 255; break;
	case 2: bf.SourceConstantAlpha = 0; break;
	case 3: bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA; break;
	case 4: bf.SourceConstantAlpha = 100; bf.AlphaFormat = AC_SRC_ALPHA; break;
	case 5: bf.SourceConstantAlpha = 200; xd = 0; yd = 0; wd = DW; hd = DH; break;
	case 6: bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA; wd = 16; hd = 12; break;
	case 7: sdc = d.dc; xs = 2; ys = 1; break;
	case 8: xs = 20; break;
	case 9: wd = -SW; break;
	case 10: ws = -SW; break;
	case 11: bf.BlendOp = 1; break;
	case 12: bf.BlendFlags = 1; break;
	case 13: bf.AlphaFormat = 2; break;
	case 14: break;
	case 15: sdc = NULL; break;
	case 16: wd = 0; break;
	case 17: bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA; break;
	case 18: SetMapMode(d.dc, MM_ANISOTROPIC); SetWindowExtEx(d.dc, 1, 1, NULL); SetViewportExtEx(d.dc, 2, 2, NULL);
		xd = 4; yd = 3; break;
	case 19: bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA; break;
	case 20: IntersectClipRect(d.dc, 10, 10, 30, 20); break;
	case 21: xs = -4; ys = -3; break;
	}
	PRE();
	if (fill >= 0)
		stack_fill(fill);
	r = AlphaBlend(c == 14 ? NULL : d.dc, xd, yd, wd, hd, sdc, xs, ys, ws, hs, bf);
	LOG("  dib%-2d %-34s -> %d (%lu) sum %08lx\n", g_bpps[t], label, r, LE(), sum(&d));
	dib_free(&s);
	dib_free(&d);
}

static void alpha_case(unsigned t, unsigned c)
{
	alpha_one(t, c, g_alpha_cases[c], -1);
}

/********************************* [transparent] *********************************/

static const char* const g_trans_cases[] = {
	"same size", "colour not present", "stretch x2", "shrink", "negative destination width",
	"negative source height", "NULL destination DC", "NULL source DC", "source past the bitmap", "8-bit source",
	"monochrome source, white transparent", "zero height", "destination MM_ANISOTROPIC x2", "colour 0x01ff00ff",
	"colour PALETTEINDEX(5)" };

static void trans_case(unsigned t, unsigned c)
{
	dib d, s;
	BOOL r;
	HDC sdc, ddc;
	UINT col = RGB(255, 0, 255);
	int xd = 8, yd = 6, wd = SW, hd = SH, xs = 0, ys = 0, ws = SW, hs = SH;
	if (!dib_new(&d, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-38s -> no target DIB section\n", g_bpps[t], g_trans_cases[c]);
		dib_free(&d);
		return;
	}
	dib_new(&s, SW, SH, c == 9 ? 8 : c == 10 ? 1 : 32);
	background(&d);
	source_any(&s);
	sdc = s.dc;
	ddc = d.dc;
	switch (c)
	{
	case 1: col = RGB(1, 2, 3); break;
	case 2: xd = 0; yd = 0; wd = DW; hd = DH; break;
	case 3: wd = 16; hd = 12; break;
	case 4: wd = -SW; break;
	case 5: hs = -SH; break;
	case 6: ddc = NULL; break;
	case 7: sdc = NULL; break;
	case 8: xs = 20; break;
	case 10: col = RGB(255, 255, 255); break;
	case 11: hd = 0; break;
	case 12: SetMapMode(d.dc, MM_ANISOTROPIC); SetWindowExtEx(d.dc, 1, 1, NULL); SetViewportExtEx(d.dc, 2, 2, NULL);
		xd = 4; yd = 3; break;
	case 13: col = 0x01ff00ff; break;
	case 14: col = PALETTEINDEX(5); break;
	}
	PRE();
	r = TransparentBlt(ddc, xd, yd, wd, hd, sdc, xs, ys, ws, hs, col);
	LOG("  dib%-2d %-38s -> %d (%lu) sum %08lx\n", g_bpps[t], g_trans_cases[c], r, LE(), sum(&d));
	dib_free(&s);
	dib_free(&d);
}

/********************************* [gradient] *********************************/

static const char* const g_grad_cases[] = {
	"RECT_H", "RECT_V", "TRIANGLE", "two RECT_H", "RECT_H upper-left below-right", "mode 3", "no vertices",
	"no meshes", "NULL vertices", "NULL meshes", "TRIANGLE partly outside", "RECT_V with alpha",
	"RECT_H low colour bits 0x80", "TRIANGLE degenerate (a line)", "RECT_H MM_ANISOTROPIC x2", "NULL DC",
	"RECT_H width 1" };

static void grad_case(unsigned t, unsigned c)
{
	dib d;
	BOOL r;
	TRIVERTEX v[4];
	GRADIENT_RECT gr[2] = { { 0, 1 }, { 2, 3 } };
	GRADIENT_TRIANGLE gt = { 0, 1, 2 };
	void* mesh = gr;
	ULONG nv = 2, nm = 1, mode = GRADIENT_FILL_RECT_H;
	HDC dc;
	if (!dib_new(&d, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-30s -> no target DIB section\n", g_bpps[t], g_grad_cases[c]);
		dib_free(&d);
		return;
	}
	background(&d);
	dc = d.dc;
	ZeroMemory(v, sizeof(v));
	v[0].x = 4; v[0].y = 3; v[0].Red = 0xff00; v[0].Green = 0x2000; v[0].Blue = 0x0000; v[0].Alpha = 0;
	v[1].x = 60; v[1].y = 40; v[1].Red = 0x0000; v[1].Green = 0xc000; v[1].Blue = 0xff00; v[1].Alpha = 0;
	v[2].x = 10; v[2].y = 44; v[2].Red = 0x8000; v[2].Green = 0x8000; v[2].Blue = 0x1000;
	v[3].x = 50; v[3].y = 20; v[3].Red = 0x4000; v[3].Green = 0xff00; v[3].Blue = 0x4000;
	switch (c)
	{
	case 1: mode = GRADIENT_FILL_RECT_V; break;
	case 2: mode = GRADIENT_FILL_TRIANGLE; mesh = &gt; nv = 3; break;
	case 3: nv = 4; nm = 2; v[2].x = 20; v[2].y = 30; v[3].x = 63; v[3].y = 47; break;
	case 4: gr[0].UpperLeft = 1; gr[0].LowerRight = 0; break;
	case 5: mode = 3; break;
	case 6: nv = 0; break;
	case 7: nm = 0; break;
	case 8: break;
	case 9: mesh = NULL; break;
	case 10: mode = GRADIENT_FILL_TRIANGLE; mesh = &gt; nv = 3; v[0].x = -20; v[1].x = 90; break;
	case 11: mode = GRADIENT_FILL_RECT_V; v[0].Alpha = 0xff00; v[1].Alpha = 0x4000; break;
	case 12: v[0].Red = 0xff80; v[0].Green = 0x2080; v[1].Blue = 0xfe80; break;
	case 13: mode = GRADIENT_FILL_TRIANGLE; mesh = &gt; nv = 3; v[2].x = 32; v[2].y = 21; v[0].x = 4; v[0].y = 2;
		v[1].x = 60; v[1].y = 40; break;
	case 14: SetMapMode(dc, MM_ANISOTROPIC); SetWindowExtEx(dc, 2, 2, NULL); SetViewportExtEx(dc, 1, 1, NULL); break;
	case 15: dc = NULL; break;
	case 16: v[1].x = 5; break;
	}
	PRE();
	r = GradientFill(dc, c == 8 ? NULL : v, nv, mesh, nm, mode);
	LOG("  dib%-2d %-30s -> %d (%lu) sum %08lx\n", g_bpps[t], g_grad_cases[c], r, LE(), sum(&d));
	dib_free(&d);
}

/********************************* [stack] *********************************/

static const char* const g_stack_cases[] = { "SCA 128, stack filled 00", "SCA 128, stack filled CC",
	"SCA 128, stack filled 5A" };
static const int g_stack_fill[] = { 0x00, 0xCC, 0x5A };

static void stack_case(unsigned t, unsigned c)
{
	alpha_one(t, 0, g_stack_cases[c], g_stack_fill[c]);
}

/********************************* [img2] (added later) *********************************/

/* AlphaBlend's answer with a clipped destination (98: 24 for the 32x24 blend into 32/24/16-bit DIBs, 1 into 8-bit):
 * which number is it? The first case only takes the child's first-call side effect (98 leaves last error 0 there). */
static const char* const g_alpha2_cases[] = { "first call: zero width", "clipped, stretch 32x24 to 64x48",
	"clipped, shrink 32x24 to 16x12", "clip region that clips nothing", "clipped, destination at 0,0",
	"clipped, nothing visible", "clipped, per-pixel SCA 255" };

static void alpha2_case(unsigned t, unsigned c)
{
	dib d, s;
	BLENDFUNCTION bf;
	BOOL r;
	int xd = 8, yd = 6, wd = SW, hd = SH;
	if (!dib_new(&d, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-34s -> no target DIB section\n", g_bpps[t], g_alpha2_cases[c]);
		dib_free(&d);
		return;
	}
	dib_new(&s, SW, SH, 32);
	background(&d);
	source32(&s);
	bf.BlendOp = AC_SRC_OVER;
	bf.BlendFlags = 0;
	bf.SourceConstantAlpha = 128;
	bf.AlphaFormat = 0;
	switch (c)
	{
	case 0: wd = 0; break;
	case 1: xd = 0; yd = 0; wd = DW; hd = DH; IntersectClipRect(d.dc, 10, 10, 30, 20); break;
	case 2: wd = 16; hd = 12; IntersectClipRect(d.dc, 10, 10, 30, 14); break;
	case 3: IntersectClipRect(d.dc, 0, 0, DW, DH); break;
	case 4: xd = 0; yd = 0; IntersectClipRect(d.dc, 10, 10, 30, 20); break;
	case 5: IntersectClipRect(d.dc, 50, 40, 60, 46); break;
	case 6: bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA; IntersectClipRect(d.dc, 10, 10, 30, 20); break;
	}
	PRE();
	r = AlphaBlend(d.dc, xd, yd, wd, hd, s.dc, 0, 0, SW, SH, bf);
	LOG("  dib%-2d %-34s -> %d (%lu) sum %08lx\n", g_bpps[t], g_alpha2_cases[c], r, LE(), sum(&d));
	dib_free(&s);
	dib_free(&d);
}

/* TransparentBlt: the checks and the last error of a success, for sources and rectangles [transparent] did not try */
static const char* const g_trans2_cases[] = { "first call: zero height", "zero width", "zero source width",
	"source past the bottom", "source origin negative", "24-bit source", "16-bit source", "32-bit source again",
	"8-bit source, stretch x2" };

static void trans2_case(unsigned t, unsigned c)
{
	dib d, s;
	BOOL r;
	int xd = 8, yd = 6, wd = SW, hd = SH, xs = 0, ys = 0, ws = SW, hs = SH;
	if (!dib_new(&d, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-38s -> no target DIB section\n", g_bpps[t], g_trans2_cases[c]);
		dib_free(&d);
		return;
	}
	dib_new(&s, SW, SH, c == 5 ? 24 : c == 6 ? 16 : c == 8 ? 8 : 32);
	background(&d);
	source_any(&s);
	switch (c)
	{
	case 0: hd = 0; break;
	case 1: wd = 0; break;
	case 2: ws = 0; break;
	case 3: ys = 4; break;
	case 4: xs = -2; ys = -1; break;
	case 8: xd = 0; yd = 0; wd = DW; hd = DH; break;
	}
	PRE();
	r = TransparentBlt(d.dc, xd, yd, wd, hd, s.dc, xs, ys, ws, hs, RGB(255, 0, 255));
	LOG("  dib%-2d %-38s -> %d (%lu) sum %08lx\n", g_bpps[t], g_trans2_cases[c], r, LE(), sum(&d));
	dib_free(&s);
	dib_free(&d);
}

/* GradientFill: vertex indices out of range, a degenerate triangle after a good one */
static const char* const g_grad2_cases[] = { "first call: mode 3", "RECT_H one index out of range",
	"two RECT_H, the second out of range", "two TRIANGLEs, the second degenerate",
	"two TRIANGLEs, the first degenerate", "TRIANGLE one index out of range",
	/* round 5 review: RECT_V (95 takes it as RECT_H) */
	"RECT_V one index out of range", "two RECT_V, the second out of range" };

static void grad2_case(unsigned t, unsigned c)
{
	dib d;
	BOOL r;
	TRIVERTEX v[6];
	GRADIENT_RECT gr[2] = { { 0, 1 }, { 2, 3 } };
	GRADIENT_TRIANGLE gt[2] = { { 0, 1, 2 }, { 3, 4, 5 } };
	void* mesh = gr;
	ULONG nv = 4, nm = 1, mode = GRADIENT_FILL_RECT_H;
	if (!dib_new(&d, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-36s -> no target DIB section\n", g_bpps[t], g_grad2_cases[c]);
		dib_free(&d);
		return;
	}
	background(&d);
	ZeroMemory(v, sizeof(v));
	v[0].x = 4; v[0].y = 3; v[0].Red = 0xff00; v[0].Green = 0x2000;
	v[1].x = 60; v[1].y = 40; v[1].Green = 0xc000; v[1].Blue = 0xff00;
	v[2].x = 10; v[2].y = 44; v[2].Red = 0x8000; v[2].Green = 0x8000; v[2].Blue = 0x1000;
	v[3].x = 50; v[3].y = 20; v[3].Red = 0x4000; v[3].Green = 0xff00; v[3].Blue = 0x4000;
	v[4].x = 30; v[4].y = 25; v[4].Red = 0x2000; v[4].Blue = 0xff00;
	v[5].x = 10; v[5].y = 10; v[5].Green = 0x8000;
	switch (c)
	{
	case 0: mode = 3; break;
	case 1: gr[0].LowerRight = 7; break;
	case 2: nm = 2; gr[1].LowerRight = 9; break;
	case 3: case 4:
		/* the degenerate one: 4,2 - 60,40 - 32,21 (on one line, as [gradient]'s "TRIANGLE degenerate") */
		mode = GRADIENT_FILL_TRIANGLE; mesh = gt; nv = 6; nm = 2;
		v[c == 3 ? 3 : 0].x = 4; v[c == 3 ? 3 : 0].y = 2;
		v[c == 3 ? 4 : 1].x = 60; v[c == 3 ? 4 : 1].y = 40;
		v[c == 3 ? 5 : 2].x = 32; v[c == 3 ? 5 : 2].y = 21;
		if (c == 4)
		{
			v[3].x = 50; v[3].y = 5; v[4].x = 62; v[4].y = 45; v[5].x = 20; v[5].y = 40;
		}
		break;
	case 5: mode = GRADIENT_FILL_TRIANGLE; mesh = gt; nv = 3; gt[0].Vertex3 = 6; break;
	case 6: mode = GRADIENT_FILL_RECT_V; gr[0].LowerRight = 7; break;
	case 7: mode = GRADIENT_FILL_RECT_V; nm = 2; gr[1].LowerRight = 9; break;
	}
	PRE();
	r = GradientFill(d.dc, v, nv, mesh, nm, mode);
	LOG("  dib%-2d %-36s -> %d (%lu) sum %08lx\n", g_bpps[t], g_grad2_cases[c], r, LE(), sum(&d));
	dib_free(&d);
}

/* the first-call side effect (98: the first AlphaBlend / TransparentBlt / GradientFill of a process leaves last error
 * 0): one per process, or one per function? Each case is a child's first calls: one function, then another one that
 * fails with the last error unchanged; logged as "first, second" */
static const char* const g_first_cases[] = { "GradientFill, then AlphaBlend(NULL src)",
	"AlphaBlend, then TransparentBlt(NULL src)", "TransparentBlt, then GradientFill(mode 3)",
	"AlphaBlend, then AlphaBlend(NULL src)" };

static void first_case(unsigned t, unsigned c)
{
	dib d, s;
	BLENDFUNCTION bf;
	TRIVERTEX v[2];
	GRADIENT_RECT gr = { 0, 1 };
	BOOL r1 = 0, r2 = 0;
	DWORD e1, e2;
	if (!dib_new(&d, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-40s -> no target DIB section\n", g_bpps[t], g_first_cases[c]);
		dib_free(&d);
		return;
	}
	dib_new(&s, SW, SH, 32);
	background(&d);
	source32(&s);
	ZeroMemory(v, sizeof(v));
	v[0].x = 4; v[0].y = 3; v[0].Red = 0xff00;
	v[1].x = 60; v[1].y = 40; v[1].Blue = 0xff00;
	bf.BlendOp = AC_SRC_OVER;
	bf.BlendFlags = 0;
	bf.SourceConstantAlpha = 128;
	bf.AlphaFormat = 0;
	PRE();
	if (c == 0)
		r1 = GradientFill(d.dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_H);
	else if (c == 2)
		r1 = TransparentBlt(d.dc, 8, 6, SW, SH, s.dc, 0, 0, SW, SH, RGB(255, 0, 255));
	else
		r1 = AlphaBlend(d.dc, 8, 6, SW, SH, s.dc, 0, 0, SW, SH, bf);
	e1 = LE();
	PRE();
	if (c == 1)
		r2 = TransparentBlt(d.dc, 8, 6, SW, SH, NULL, 0, 0, SW, SH, RGB(255, 0, 255));
	else if (c == 2)
		r2 = GradientFill(d.dc, v, 2, &gr, 1, 3);
	else
		r2 = AlphaBlend(d.dc, 8, 6, SW, SH, NULL, 0, 0, SW, SH, bf);
	e2 = LE();
	LOG("  dib%-2d %-40s -> %d (%lu), %d (%lu)\n", g_bpps[t], g_first_cases[c], r1, e1, r2, e2);
	dib_free(&s);
	dib_free(&d);
}

/* [tpix] (round 5): which pixels TransparentBlt changes - 95's sums for "same size" and "colour not present" are
 * equal, 98's are not: a few destination pixels, read back with GetPixel, from a 24-bit source (98 SE's same-size
 * blends from a 32-bit source fault). (8,6) and (13,6) take a source pixel of the transparent colour ff00ff, (9,6)
 * and (10,8) an opaque one, (7,6) lies outside; "keep" = the background colour is still there */
static const char* const g_tpix_cases[] = { "24-bit source, ff00ff transparent", "24-bit source, 010203 transparent",
	"16-bit source, ff00ff transparent" };

static void tpix_case(unsigned t, unsigned c)
{
	static const int px[][2] = { { 8, 6 }, { 13, 6 }, { 9, 6 }, { 10, 8 }, { 7, 6 } };
	dib d, s;
	BOOL r;
	DWORD e;
	unsigned i;
	char line[256];
	if (!dib_new(&d, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-36s -> no target DIB section\n", g_bpps[t], g_tpix_cases[c]);
		dib_free(&d);
		return;
	}
	dib_new(&s, SW, SH, c == 2 ? 16 : 24);
	background(&d);
	source_any(&s);
	PRE();
	r = TransparentBlt(d.dc, 8, 6, SW, SH, s.dc, 0, 0, SW, SH, c == 1 ? RGB(1, 2, 3) : RGB(255, 0, 255));
	e = LE();
	line[0] = 0;
	for (i = 0 ; i < sizeof(px) / sizeof(px[0]) ; i++)
	{
		int x = px[i][0], y = px[i][1];
		COLORREF bgc = RGB((x * 4) & 255, (y * 5) & 255, ((x + y) * 3 + 60) & 255);
		COLORREF now = GetPixel(d.dc, x, y);
		COLORREF bgnow;
		/* the background colour as this depth stores it: drawn into a 1x1 DIB section of the same depth */
		dib one;
		if (dib_new(&one, 1, 1, g_bpps[t]))
		{
			SetPixelV(one.dc, 0, 0, bgc);
			bgnow = GetPixel(one.dc, 0, 0);
		}
		else
			bgnow = CLR_INVALID;
		dib_free(&one);
		sprintf(line + strlen(line), " (%d,%d) %06lx%s", x, y, (DWORD) now, now == bgnow ? " keep" : "");
	}
	LOG("  dib%-2d %-36s -> %d (%lu)%s\n", g_bpps[t], g_tpix_cases[c], r, e, line);
	dib_free(&s);
	dib_free(&d);
}

/* [r6pix] (round 6): raw data for what 98's checksums cannot settle - one line per case:
 *  "gfix": 16 RECT_H rectangles of pseudo-random colours and widths, 3 rows each, one checksum (separates the
 *    fixed-point forms that give 98's [gradient] checksums);
 *  "gtri rows": [gradient]'s TRIANGLE, for each row the first and last changed x and the raw pixels there (98's
 *    triangle rasterisation);
 *  "setpixel raw": the raw pixel values SetPixelV stores for 12 colours at 4 positions (16-bit DIB sections: 98's and
 *    95's colour conversion, dithered or not);
 *  "RECT_H row 10 raw": the raw pixels of row 10 after [gradient]'s RECT_H (dither of 16- and 8-bit targets);
 *  "mono source pixels": TransparentBlt from a monochrome source as [transparent] "monochrome source, white
 *    transparent", destination pixels (as [tpix]) and the source bits at 0..4,0 */
static const char* const g_r6_cases[] = { "gfix", "gtri rows", "setpixel raw", "RECT_H row 10 raw",
	"mono source pixels" };

static DWORD raw_px(const dib* d, int x, int y)
{
	const BYTE* p = d->px + y * d->stride;
	switch (d->bpp)
	{
	case 32: p += x * 4; return p[0] | (p[1] << 8) | (p[2] << 16) | ((DWORD) p[3] << 24);
	case 24: p += x * 3; return p[0] | (p[1] << 8) | (p[2] << 16);
	case 16: p += x * 2; return p[0] | (p[1] << 8);
	case 8: return p[x];
	case 1: return (p[x >> 3] >> (7 - (x & 7))) & 1;
	}
	return 0;
}

static void r6_case(unsigned t, unsigned c)
{
	dib d, bg;
	char line[4096];
	int x, y, i;
	BOOL r = 0;
	line[0] = 0;
	if (!dib_new(&d, DW, DH, g_bpps[t]) || !dib_new(&bg, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-20s -> no target DIB section\n", g_bpps[t], g_r6_cases[c]);
		dib_free(&d);
		dib_free(&bg);
		return;
	}
	background(&d);
	background(&bg);
	if (c == 0)
	{
		DWORD seed = 12345;
		TRIVERTEX v[2];
		GRADIENT_RECT gr = { 0, 1 };
		r = 1;
		for (i = 0 ; i < 16 ; i++)
		{
			int k;
			ZeroMemory(v, sizeof(v));
			for (k = 0 ; k < 2 ; k++)
			{
				seed = seed * 1103515245 + 12345; v[k].Red = (COLOR16) (seed >> 8);
				seed = seed * 1103515245 + 12345; v[k].Green = (COLOR16) (seed >> 8);
				seed = seed * 1103515245 + 12345; v[k].Blue = (COLOR16) (seed >> 8);
			}
			seed = seed * 1103515245 + 12345;
			v[0].x = (LONG) ((seed >> 16) % 8); v[1].x = DW - (LONG) ((seed >> 20) % 8);
			v[0].y = i * 3; v[1].y = i * 3 + 3;
			r &= GradientFill(d.dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_H);
		}
		sprintf(line, " sum %08lx", sum(&d));
	}
	else if (c == 1 || c == 3)
	{
		TRIVERTEX v[3];
		GRADIENT_TRIANGLE gt = { 0, 1, 2 };
		GRADIENT_RECT gr = { 0, 1 };
		ZeroMemory(v, sizeof(v));
		v[0].x = 4; v[0].y = 3; v[0].Red = 0xff00; v[0].Green = 0x2000;
		v[1].x = 60; v[1].y = 40; v[1].Green = 0xc000; v[1].Blue = 0xff00;
		v[2].x = 10; v[2].y = 44; v[2].Red = 0x8000; v[2].Green = 0x8000; v[2].Blue = 0x1000;
		r = c == 1 ? GradientFill(d.dc, v, 3, &gt, 1, GRADIENT_FILL_TRIANGLE)
			: GradientFill(d.dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_H);
		GdiFlush();
		if (c == 1)
			for (y = 0 ; y < DH ; y++)
			{
				int x1 = -1, x2 = -1;
				for (x = 0 ; x < DW ; x++)
					if (raw_px(&d, x, y) != raw_px(&bg, x, y))
					{
						if (x1 < 0)
							x1 = x;
						x2 = x;
					}
				if (x1 >= 0)
					sprintf(line + strlen(line), " %d:%d-%d %lx %lx", y, x1, x2, raw_px(&d, x1, y), raw_px(&d, x2, y));
			}
		else
			for (x = 0 ; x < DW ; x++)
				sprintf(line + strlen(line), " %lx", raw_px(&d, x, 10));
	}
	else if (c == 2)
	{
		static const COLORREF cols[] = { RGB(36, 30, 105), RGB(28, 30, 99), RGB(92, 106, 98), RGB(255, 255, 255),
			RGB(252, 4, 3), RGB(4, 252, 5), RGB(1, 2, 3), RGB(127, 128, 129), RGB(200, 100, 50), RGB(7, 15, 23),
			RGB(250, 251, 253), RGB(12, 20, 36) };
		static const int pos[][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 5, 3 } };
		unsigned k, j;
		r = 1;
		for (k = 0 ; k < sizeof(cols) / sizeof(cols[0]) ; k++)
		{
			sprintf(line + strlen(line), " %06lx:", (DWORD) cols[k]);
			for (j = 0 ; j < 4 ; j++)
			{
				SetPixelV(d.dc, pos[j][0], pos[j][1], cols[k]);
				GdiFlush();
				sprintf(line + strlen(line), "%s%lx", j ? "," : "", raw_px(&d, pos[j][0], pos[j][1]));
			}
		}
	}
	else if (c == 4)
	{
		static const int px[][2] = { { 8, 6 }, { 9, 6 }, { 10, 6 }, { 11, 6 }, { 12, 6 }, { 10, 8 }, { 7, 6 } };
		dib s;
		unsigned k;
		dib_new(&s, SW, SH, 1);
		source_any(&s);
		r = TransparentBlt(d.dc, 8, 6, SW, SH, s.dc, 0, 0, SW, SH, RGB(255, 255, 255));
		GdiFlush();
		for (k = 0 ; k < sizeof(px) / sizeof(px[0]) ; k++)
			sprintf(line + strlen(line), " (%d,%d) %06lx", px[k][0], px[k][1], (DWORD) GetPixel(d.dc, px[k][0], px[k][1]));
		strcat(line, " src");
		for (k = 0 ; k < 5 ; k++)
			sprintf(line + strlen(line), " %lu", raw_px(&s, (int) k, 0));
		dib_free(&s);
	}
	LOG("  dib%-2d %-20s -> %d%s\n", g_bpps[t], g_r6_cases[c], r, line);
	dib_free(&bg);
	dib_free(&d);
}

/* [r7pix] (round 7): what [r6pix] showed but could not pin down - one line per case:
 *  "dith y0".."dith y15": 98 SE draws GradientFill into 16- and 8-bit DIB sections dithered to the 6x6x6 cube
 *    ([r6pix] RECT_H row 10: 16-bit pixels are cube colours, the same cube entries as the 8-bit target). For each
 *    pixel x = 0..15 of row y of a 16x16 rectangle at 0,0, filled 256 times with one grey (all three channels c << 8,
 *    c = 0..255, both vertices the same colour), the five values of c where R, G and B step up a cube level
 *    (R:G:B, "-" = no step) - the dither threshold of each pixel;
 *  "dith shifted": the same for row 3 of a 16x16 rectangle at 5,3 (x 5..20): is the dither tied to the bitmap or to
 *    the rectangle?;
 *  "dith low ff": row 0 with the grey c << 8 | 0xff: do the low 8 bits of the colour count?;
 *  "mono rows": TransparentBlt from the monochrome source to 8,6 as [r6pix] "mono source pixels", destination rows 5-8
 *    and 29-30, x 6-42, one character per pixel (k = background kept, 0 = black, w = white, ? = other), then the
 *    source rows 0-1 (x 0-31);
 *  "mono rows at 0,0": the same blend to 0,0, destination rows 0-2 and 23-24, x 0-34;
 *  "tri alpha" (32-bit is the one that tells): the alpha byte of every pixel set to 0x77 first, then [r6pix] "gtri
 *    rows"' triangle with vertex alphas ff00, 8000, 0000; the raw pixels at four points inside it and one outside -
 *    does 98 write the alpha byte of a triangle, and mixed like the colours (KernelEx 95 round 7 does)? */
static const char* const g_r7_cases[] = { "dith y0", "dith y1", "dith y2", "dith y3", "dith y4", "dith y5", "dith y6",
	"dith y7", "dith y8", "dith y9", "dith y10", "dith y11", "dith y12", "dith y13", "dith y14", "dith y15",
	"dith shifted", "dith low ff", "mono rows", "mono rows at 0,0", "tri alpha" };

/* the cube level (0..5) of channel ch (0 R, 1 G, 2 B) of a raw pixel, -1 = not a cube value */
static int cube_level(int bpp, DWORD v, int ch)
{
	static const int l5[32] = { 0, -1, -1, -1, -1, -1, 1, -1, -1, -1, -1, -1, 2, -1, -1, -1, -1, -1, -1, 3, -1, -1,
		-1, -1, -1, 4, -1, -1, -1, -1, -1, 5 };
	unsigned c;
	switch (bpp)
	{
	case 16: return l5[(v >> (ch == 0 ? 10 : ch == 1 ? 5 : 0)) & 31];
	case 8: return v < 216 ? (int) (ch == 0 ? v % 6 : ch == 1 ? (v / 6) % 6 : v / 36) : -1;
	default:
		c = (v >> (ch == 0 ? 16 : ch == 1 ? 8 : 0)) & 255;
		return c % 51 ? -1 : (int) (c / 51);
	}
}

static void r7_case(unsigned t, unsigned c)
{
	dib d, bg;
	char line[4096];
	int x, y, i;
	BOOL r = 1;
	line[0] = 0;
	if (!dib_new(&d, DW, DH, g_bpps[t]) || !dib_new(&bg, DW, DH, g_bpps[t]))
	{
		LOG("  dib%-2d %-16s -> no target DIB section\n", g_bpps[t], g_r7_cases[c]);
		dib_free(&d);
		dib_free(&bg);
		return;
	}
	background(&d);
	background(&bg);
	if (c <= 17)
	{
		/* thr[x][ch][k]: the first c where channel ch of pixel x reaches level k + 1 (256 = never) */
		int thr[16][3][5], lev[16][3];
		int x0 = c == 16 ? 5 : 0, y0 = c == 16 ? 3 : 0, row = c < 16 ? (int) c : y0;
		int g, ch, k;
		TRIVERTEX v[2];
		GRADIENT_RECT gr = { 0, 1 };
		for (x = 0 ; x < 16 ; x++)
			for (ch = 0 ; ch < 3 ; ch++)
			{
				lev[x][ch] = 0;
				for (k = 0 ; k < 5 ; k++)
					thr[x][ch][k] = 256;
			}
		for (g = 0 ; g < 256 ; g++)
		{
			COLOR16 cv = (COLOR16) (g << 8 | (c == 17 ? 0xff : 0));
			ZeroMemory(v, sizeof(v));
			v[0].x = x0; v[0].y = y0; v[1].x = x0 + 16; v[1].y = y0 + 16;
			v[0].Red = v[0].Green = v[0].Blue = v[1].Red = v[1].Green = v[1].Blue = cv;
			r &= GradientFill(d.dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_H);
			GdiFlush();
			for (x = 0 ; x < 16 ; x++)
				for (ch = 0 ; ch < 3 ; ch++)
				{
					int l = cube_level(g_bpps[t], raw_px(&d, x0 + x, row), ch);
					if (l < 0)
						l = -100;
					while (lev[x][ch] < l && lev[x][ch] < 5)
						thr[x][ch][lev[x][ch]++] = g;
					if (l == -100)
						lev[x][ch] = 99;   /* not a cube value: logged as "?" below */
				}
		}
		for (x = 0 ; x < 16 ; x++)
		{
			strcat(line, " ");
			for (ch = 0 ; ch < 3 ; ch++)
			{
				if (lev[x][ch] == 99)
				{
					strcat(line, ch ? ":?" : "?");
					continue;
				}
				if (ch)
					strcat(line, ":");
				for (k = 0 ; k < 5 ; k++)
					if (thr[x][ch][k] < 256)
						sprintf(line + strlen(line), "%s%d", k ? "," : "", thr[x][ch][k]);
					else
						strcat(line, k ? ",-" : "-");
			}
		}
	}
	else if (c == 20)
	{
		static const int pts[][2] = { { 6, 6 }, { 20, 25 }, { 40, 38 }, { 12, 42 }, { 2, 2 } };
		TRIVERTEX v[3];
		GRADIENT_TRIANGLE gt = { 0, 1, 2 };
		unsigned k;
		if (d.bpp == 32)
		{
			GdiFlush();
			for (y = 0 ; y < d.h ; y++)
				for (x = 0 ; x < d.w ; x++)
					d.px[y * d.stride + x * 4 + 3] = 0x77;
		}
		ZeroMemory(v, sizeof(v));
		v[0].x = 4; v[0].y = 3; v[0].Red = 0xff00; v[0].Green = 0x2000; v[0].Alpha = 0xff00;
		v[1].x = 60; v[1].y = 40; v[1].Green = 0xc000; v[1].Blue = 0xff00; v[1].Alpha = 0x8000;
		v[2].x = 10; v[2].y = 44; v[2].Red = 0x8000; v[2].Green = 0x8000; v[2].Blue = 0x1000;
		r = GradientFill(d.dc, v, 3, &gt, 1, GRADIENT_FILL_TRIANGLE);
		GdiFlush();
		for (k = 0 ; k < sizeof(pts) / sizeof(pts[0]) ; k++)
			sprintf(line + strlen(line), " (%d,%d) %lx", pts[k][0], pts[k][1], raw_px(&d, pts[k][0], pts[k][1]));
	}
	else
	{
		/* c 18: blend to 8,6; c 19: to 0,0 */
		static const int rows18[] = { 5, 6, 7, 8, 29, 30 }, rows19[] = { 0, 1, 2, 23, 24 };
		const int* rows = c == 18 ? rows18 : rows19;
		int nrows = c == 18 ? 6 : 5, xa = c == 18 ? 6 : 0, xb = c == 18 ? 42 : 34;
		dib s;
		dib_new(&s, SW, SH, 1);
		source_any(&s);
		r = TransparentBlt(d.dc, c == 18 ? 8 : 0, c == 18 ? 6 : 0, SW, SH, s.dc, 0, 0, SW, SH, RGB(255, 255, 255));
		GdiFlush();
		for (i = 0 ; i < nrows ; i++)
		{
			y = rows[i];
			sprintf(line + strlen(line), " %d:", y);
			for (x = xa ; x <= xb ; x++)
			{
				DWORD now = raw_px(&d, x, y);
				COLORREF cr = GetPixel(d.dc, x, y);
				char* e = line + strlen(line);
				e[0] = now == raw_px(&bg, x, y) ? 'k' : cr == 0 ? '0' : cr == 0xFFFFFF ? 'w' : '?';
				e[1] = 0;
			}
		}
		strcat(line, " src");
		for (y = 0 ; y < 2 ; y++)
		{
			sprintf(line + strlen(line), " %d:", y);
			for (x = 0 ; x < SW ; x++)
				sprintf(line + strlen(line), "%lu", raw_px(&s, x, y));
		}
		dib_free(&s);
	}
	LOG("  dib%-2d %-16s -> %d%s\n", g_bpps[t], g_r7_cases[c], r, line);
	dib_free(&bg);
	dib_free(&d);
}

/* [r8pix] (round 8): 98 SE's TransparentBlt from a monochrome source ([r7pix] "mono rows") is not the plain
 * "white transparent, black drawn": its output looks shifted one pixel to the right, early white runs leave two
 * pixels (and the black one before) unchanged, later ones are drawn white - the rule needs more than two known source
 * rows. One line per case, 32-bit target (and the others, the same cases), destination at 0,0 unless stated, the
 * destination row printed x 0..33 as in [r7pix] (k kept, 0 black, w white, ? other):
 *  "mono src rows": the source bits of rows 0..23 of [r7pix]'s source (source_any into a 1-bit DIB section);
 *  "mono one white": for sx = 0..31 a source all black but (sx, 0) white - destination row 0;
 *  "mono one black": for sx = 0..31 a source all white but (sx, 0) black - destination row 0;
 *  "mono white runs": a white run of length 1..8 at x 10 of an all-black row 0 - destination row 0;
 *  "mono one white at 8,6": as "mono one white" to 8,6 - destination row 6, x 6..42;
 *  "mono one white row 5": as "mono one white" with the white pixel on source row 5 - destination row 5. */
static const char* const g_r8_cases[] = { "mono src rows", "mono one white", "mono one black", "mono white runs",
	"mono one white at 8,6", "mono one white row 5" };

static void mono_set(dib* s, int x, int y, int v)
{
	BYTE* p = s->px + y * s->stride + (x >> 3);
	if (v)
		*p |= (BYTE) (0x80 >> (x & 7));
	else
		*p &= (BYTE) ~(0x80 >> (x & 7));
}

static void r8_case(unsigned t, unsigned c)
{
	dib d, bg, s;
	char line[4096];
	int x, y, k, n;
	BOOL r = 1;
	line[0] = 0;
	if (!dib_new(&d, DW, DH, g_bpps[t]) || !dib_new(&bg, DW, DH, g_bpps[t]) || !dib_new(&s, SW, SH, 1))
	{
		LOG("  dib%-2d %-21s -> no DIB section\n", g_bpps[t], g_r8_cases[c]);
		dib_free(&d);
		dib_free(&bg);
		dib_free(&s);
		return;
	}
	background(&bg);
	if (c == 0)
	{
		source_any(&s);
		for (y = 0 ; y < SH ; y++)
		{
			sprintf(line + strlen(line), " %d:", y);
			for (x = 0 ; x < SW ; x++)
				sprintf(line + strlen(line), "%lu", raw_px(&s, x, y));
		}
	}
	else
	{
		n = c == 3 ? 8 : SW;
		for (k = 0 ; k < n ; k++)
		{
			int sy = c == 5 ? 5 : 0, dx = c == 4 ? 8 : 0, dy = c == 4 ? 6 : 0;
			int row = dy + sy, xa = c == 4 ? 6 : 0, xb = c == 4 ? 42 : 33;
			GdiFlush();
			for (y = 0 ; y < SH ; y++)
				for (x = 0 ; x < SW ; x++)
					mono_set(&s, x, y, c == 2);
			if (c == 3)
				for (x = 10 ; x < 10 + k + 1 ; x++)
					mono_set(&s, x, 0, 1);
			else
				mono_set(&s, k, sy, c != 2);
			memcpy(d.px, bg.px, d.stride * d.h);   /* the background, as background() draws it */
			r &= TransparentBlt(d.dc, dx, dy, SW, SH, s.dc, 0, 0, SW, SH, RGB(255, 255, 255));
			GdiFlush();
			sprintf(line + strlen(line), " %d:", c == 3 ? k + 1 : k);
			for (x = xa ; x <= xb ; x++)
			{
				DWORD now = raw_px(&d, x, row);
				COLORREF cr = GetPixel(d.dc, x, row);
				char* e = line + strlen(line);
				e[0] = now == raw_px(&bg, x, row) ? 'k' : cr == 0 ? '0' : cr == 0xFFFFFF ? 'w' : '?';
				e[1] = 0;
			}
		}
	}
	LOG("  dib%-2d %-21s -> %d%s\n", g_bpps[t], g_r8_cases[c], r, line);
	dib_free(&s);
	dib_free(&bg);
	dib_free(&d);
}

/* [r10pix] (round 10): raw data for 98 SE answers that are repeatable but not derived yet - one line per case:
 *  "tb aniso rows": [transparent] "destination MM_ANISOTROPIC x2" (98's sums repeat on 32 bits in every run): the
 *    destination rows 5, 6, 7, 8, 30 and 47, x 0..63, one token per pixel: k = background kept, sx.sy = the source
 *    pixel whose colour it has (source_any's colours give x from red and y from green; exact on 32 and 24 bits),
 *    0 = black, ? = other;
 *  "ab aniso rows": [alpha] "destination MM_ANISOTROPIC x2" with a source of alpha 255 everywhere, AC_SRC_ALPHA and
 *    SCA 255 (the blend copies the source), tokens as "tb aniso rows": the geometry of 98's mapped AlphaBlend;
 *  "ab aniso raw": [alpha] "destination MM_ANISOTROPIC x2" itself (98's 8-bit sum repeats), the raw pixels of rows
 *    6, 7, 30 and 47, x 0..63 (k = background kept);
 *  "ab sca0 changes", "ab overlap changes": [alpha] "SCA 0" and "source = destination, overlapping" (98 changes the
 *    8-bit target in both, the same sum): the number of changed pixels, their bounding box and the first 24 changes
 *    x,y:old>new (raw values). */
static const char* const g_r10_cases[] = { "tb aniso rows", "ab aniso rows", "ab aniso raw", "ab sca0 changes",
	"ab overlap changes" };

/* the source_any pixel a destination colour is, as "sx.sy" (k kept, 0 black, ? other) */
static void r10_token(char* e, const dib* d, const dib* bg, int x, int y)
{
	COLORREF cr;
	int sx, sy;
	if (raw_px(d, x, y) == raw_px(bg, x, y))
	{
		strcpy(e, " k");
		return;
	}
	cr = GetPixel(d->dc, x, y);
	if (cr == 0)
	{
		strcpy(e, " 0");
		return;
	}
	for (sy = 0 ; sy < SH ; sy++)
		for (sx = 0 ; sx < SW ; sx++)
			if ((sx + sy) % 5 != 0 && cr == RGB((sx * 9 + 20) & 255, (sy * 11 + 40) & 255, ((sx ^ sy) * 7) & 255))
			{
				sprintf(e, " %d.%d", sx, sy);
				return;
			}
	strcpy(e, " ?");
}

static void r10_case(unsigned t, unsigned c)
{
	static const int rows_tb[] = { 5, 6, 7, 8, 30, 47 }, rows_raw[] = { 6, 7, 30, 47 };
	dib d, bg, s;
	char line[8192];
	int x, y, i, n = 0, x1 = DW, y1 = DH, x2 = -1, y2 = -1;
	BOOL r = 0;
	BLENDFUNCTION bf;
	line[0] = 0;
	if (!dib_new(&d, DW, DH, g_bpps[t]) || !dib_new(&bg, DW, DH, g_bpps[t]) || !dib_new(&s, SW, SH, 32))
	{
		LOG("  dib%-2d %-18s -> no DIB section\n", g_bpps[t], g_r10_cases[c]);
		dib_free(&d);
		dib_free(&bg);
		dib_free(&s);
		return;
	}
	background(&d);
	background(&bg);
	bf.BlendOp = AC_SRC_OVER;
	bf.BlendFlags = 0;
	bf.SourceConstantAlpha = 128;
	bf.AlphaFormat = 0;
	if (c <= 2)
	{
		SetMapMode(d.dc, MM_ANISOTROPIC);
		SetWindowExtEx(d.dc, 1, 1, NULL);
		SetViewportExtEx(d.dc, 2, 2, NULL);
	}
	if (c == 0)
	{
		source_any(&s);
		PRE();
		r = TransparentBlt(d.dc, 4, 3, SW, SH, s.dc, 0, 0, SW, SH, RGB(255, 0, 255));
	}
	else if (c == 1)
	{
		source_any(&s);
		GdiFlush();
		for (y = 0 ; y < SH ; y++)
			for (x = 0 ; x < SW ; x++)
				s.px[y * s.stride + x * 4 + 3] = 255;
		bf.SourceConstantAlpha = 255;
		bf.AlphaFormat = AC_SRC_ALPHA;
		PRE();
		r = AlphaBlend(d.dc, 4, 3, SW, SH, s.dc, 0, 0, SW, SH, bf);
	}
	else if (c == 2)
	{
		source32(&s);
		PRE();
		r = AlphaBlend(d.dc, 4, 3, SW, SH, s.dc, 0, 0, SW, SH, bf);
	}
	else
	{
		source32(&s);
		if (c == 3)
			bf.SourceConstantAlpha = 0;
		PRE();
		r = AlphaBlend(d.dc, 8, 6, SW, SH, c == 4 ? d.dc : s.dc, c == 4 ? 2 : 0, c == 4 ? 1 : 0, SW, SH, bf);
	}
	sprintf(line, " (%lu)", LE());
	GdiFlush();
	if (c <= 1)
		for (i = 0 ; i < 6 ; i++)
		{
			y = rows_tb[i];
			sprintf(line + strlen(line), " %d:", y);
			for (x = 0 ; x < DW ; x++)
				r10_token(line + strlen(line), &d, &bg, x, y);
		}
	else if (c == 2)
		for (i = 0 ; i < 4 ; i++)
		{
			y = rows_raw[i];
			sprintf(line + strlen(line), " %d:", y);
			for (x = 0 ; x < DW ; x++)
				if (raw_px(&d, x, y) == raw_px(&bg, x, y))
					strcat(line, " k");
				else
					sprintf(line + strlen(line), " %lx", raw_px(&d, x, y));
		}
	else
	{
		char first[1024];
		first[0] = 0;
		for (y = 0 ; y < DH ; y++)
			for (x = 0 ; x < DW ; x++)
				if (raw_px(&d, x, y) != raw_px(&bg, x, y))
				{
					if (n < 24)
						sprintf(first + strlen(first), " %d,%d:%lx>%lx", x, y, raw_px(&bg, x, y), raw_px(&d, x, y));
					n++;
					x1 = min(x1, x);
					y1 = min(y1, y);
					x2 = max(x2, x);
					y2 = max(y2, y);
				}
		sprintf(line + strlen(line), " changed %d box %d,%d-%d,%d%s", n, x1, y1, x2, y2, first);
	}
	LOG("  dib%-2d %-18s -> %d%s\n", g_bpps[t], g_r10_cases[c], r, line);
	dib_free(&s);
	dib_free(&bg);
	dib_free(&d);
}

/* [r11pix] (round 11): 98 SE's TransparentBlt from a monochrome source ([r8pix]) shows the source shifted one pixel
 * right and a transparency that depends on whole source bytes, not on single pixels: a white pixel among black ones
 * is transparent (with the pixel before it) only in the first byte of a row (x 0..7) and drawn white in later bytes;
 * among white ones, a black pixel is not drawn at all, and only byte value 0xbf (x = 9, 17, 25) leaves one white
 * pixel. One line per case: byte b (0 or 1) of source row 0 set to every value 0..255, the rest of the 32x24 source
 * all black (0) or all white (1), white transparent, blend to 0,0; for each value "vv:" and destination row 0 from
 * x 8b-1 to 8b+9 (k kept, 0 black, w white, ? other; x -1 printed as '-'): the full byte table settles the rule. */
static const char* const g_r11_cases[] = { "mono byte0 on black", "mono byte0 on white", "mono byte1 on black",
	"mono byte1 on white" };

static void r11_case(unsigned t, unsigned c)
{
	static char line[12000];
	dib d, bg, s;
	int x, y, k, b = c >= 2, v = c & 1;
	BOOL r = 1;
	line[0] = 0;
	if (!dib_new(&d, DW, DH, g_bpps[t]) || !dib_new(&bg, DW, DH, g_bpps[t]) || !dib_new(&s, SW, SH, 1))
	{
		LOG("  dib%-2d %-19s -> no DIB section\n", g_bpps[t], g_r11_cases[c]);
		dib_free(&d);
		dib_free(&bg);
		dib_free(&s);
		return;
	}
	background(&bg);
	for (k = 0 ; k < 256 ; k++)
	{
		GdiFlush();
		for (y = 0 ; y < SH ; y++)
			for (x = 0 ; x < SW ; x++)
				mono_set(&s, x, y, v);
		s.px[b] = (BYTE) k;                   /* row 0 (the section is top-down), byte b */
		memcpy(d.px, bg.px, d.stride * d.h);
		r &= TransparentBlt(d.dc, 0, 0, SW, SH, s.dc, 0, 0, SW, SH, RGB(255, 255, 255));
		GdiFlush();
		sprintf(line + strlen(line), " %02x:", k);
		for (x = 8 * b - 1 ; x <= 8 * b + 9 ; x++)
		{
			char* e = line + strlen(line);
			if (x < 0)
				e[0] = '-';
			else
			{
				COLORREF cr = GetPixel(d.dc, x, 0);
				e[0] = raw_px(&d, x, 0) == raw_px(&bg, x, 0) ? 'k' : cr == 0 ? '0' : cr == 0xFFFFFF ? 'w' : '?';
			}
			e[1] = 0;
		}
	}
	LOG("  dib%-2d %-19s -> %d%s\n", g_bpps[t], g_r11_cases[c], r, line);
	dib_free(&s);
	dib_free(&bg);
	dib_free(&d);
}

/********************************* children *********************************/

struct sec_t { char id; const char* const* names; unsigned n; int width; void (*run)(unsigned t, unsigned c); };
static const struct sec_t g_secs[] = {
	{ 'a', g_alpha_cases, sizeof(g_alpha_cases) / sizeof(g_alpha_cases[0]), 34, alpha_case },
	{ 't', g_trans_cases, sizeof(g_trans_cases) / sizeof(g_trans_cases[0]), 38, trans_case },
	{ 'g', g_grad_cases, sizeof(g_grad_cases) / sizeof(g_grad_cases[0]), 30, grad_case },
	{ 's', g_stack_cases, sizeof(g_stack_cases) / sizeof(g_stack_cases[0]), 34, stack_case },
	{ 'b', g_alpha2_cases, sizeof(g_alpha2_cases) / sizeof(g_alpha2_cases[0]), 34, alpha2_case },
	{ 'u', g_trans2_cases, sizeof(g_trans2_cases) / sizeof(g_trans2_cases[0]), 38, trans2_case },
	{ 'h', g_grad2_cases, sizeof(g_grad2_cases) / sizeof(g_grad2_cases[0]), 36, grad2_case },
	{ 'f', g_first_cases, sizeof(g_first_cases) / sizeof(g_first_cases[0]), 40, first_case },
	{ 'p', g_tpix_cases, sizeof(g_tpix_cases) / sizeof(g_tpix_cases[0]), 36, tpix_case },
	{ 'r', g_r6_cases, sizeof(g_r6_cases) / sizeof(g_r6_cases[0]), 20, r6_case },
	{ 'q', g_r7_cases, sizeof(g_r7_cases) / sizeof(g_r7_cases[0]), 16, r7_case },
	{ 'w', g_r8_cases, sizeof(g_r8_cases) / sizeof(g_r8_cases[0]), 21, r8_case },
	{ 'x', g_r10_cases, sizeof(g_r10_cases) / sizeof(g_r10_cases[0]), 18, r10_case },
	{ 'y', g_r11_cases, sizeof(g_r11_cases) / sizeof(g_r11_cases[0]), 19, r11_case },
};
#define FAULT_LOGGED 0x0BADF417   /* a child's exit code: it logged its fault line itself */
#define CHILD_WAIT 30000

static const struct sec_t* sec_find(char id)
{
	unsigned i;
	for (i = 0 ; i < sizeof(g_secs) / sizeof(g_secs[0]) ; i++)
		if (g_secs[i].id == id)
			return &g_secs[i];
	return NULL;
}

/* child: a fault logs the case, the exception, where it happened and ends the process (no error box on 9x) */
static LONG WINAPI child_filter(EXCEPTION_POINTERS* e)
{
	MEMORY_BASIC_INFORMATION mbi;
	char mod[MAX_PATH], *b;
	DWORD at = (DWORD) e->ExceptionRecord->ExceptionAddress, base = 0;
	mod[0] = 0;
	if (VirtualQuery((void*) at, &mbi, sizeof(mbi)) && mbi.AllocationBase)
	{
		base = (DWORD) mbi.AllocationBase;
		if (!GetModuleFileNameA((HMODULE) mbi.AllocationBase, mod, sizeof(mod)))
			mod[0] = 0;
	}
	b = strrchr(mod, '\\');
	if (g && g_cur.sec)
	{
		LOG("  dib%-2d %-*s -> fault %08lx at %s+%lx", g_bpps[g_cur.t], g_cur.sec->width, g_cur.sec->names[g_cur.c],
			e->ExceptionRecord->ExceptionCode, mod[0] ? (b ? b + 1 : mod) : "?", mod[0] ? at - base : at);
		if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2)
			LOG(" (%s %08lx)", e->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
				e->ExceptionRecord->ExceptionInformation[1]);
		LOG("\n");
		fclose(g);
		g = NULL;
		ExitProcess(FAULT_LOGGED);
	}
	ExitProcess(e->ExceptionRecord->ExceptionCode);
	return EXCEPTION_EXECUTE_HANDLER;
}

static unsigned count_lines(void)
{
	FILE* f = fopen(g_log, "rb");
	unsigned n = 0;
	int ch;
	if (!f)
		return 0;
	while ((ch = getc(f)) != EOF)
		if (ch == '\n')
			n++;
	fclose(f);
	return n;
}

/* parent: cases first..end-1 of depth t of a section in child processes, each case one log line; after a fault or a
   hang the next child starts at the case after it */
static void run_cases(char id, unsigned t, unsigned first, unsigned end)
{
	const struct sec_t* sec = sec_find(id);
	unsigned next = first;
	while (next < end)
	{
		char self[MAX_PATH], cmd[MAX_PATH * 2 + 64];
		STARTUPINFOA si;
		PROCESS_INFORMATION pi;
		DWORD code = 0;
		unsigned before, done;
		GetModuleFileNameA(NULL, self, sizeof(self));
		sprintf(cmd, "\"%s\" \"%s\" %c %u %u %u", self, g_log, id, t, next, end);
		ZeroMemory(&si, sizeof(si));
		si.cb = sizeof(si);
		fclose(g);
		before = count_lines();
		if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
		{
			if (WaitForSingleObject(pi.hProcess, CHILD_WAIT) != WAIT_OBJECT_0)
			{
				TerminateProcess(pi.hProcess, 0xDEADDEAD);   /* hung: never leave it behind */
				WaitForSingleObject(pi.hProcess, 5000);
			}
			GetExitCodeProcess(pi.hProcess, &code);
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
		}
		else
			code = 0xFFFFFFFF;
		done = count_lines() - before;
		g = fopen(g_log, "a");
		if (!g)
			ExitProcess(1);
		next += done;
		if (next < end && !(code == FAULT_LOGGED && done))
		{
			/* the child logged nothing for this case: a hang, a fault it could not log or a failed start */
			LOG("  dib%-2d %-*s -> child ended with %08lx\n", g_bpps[t], sec->width, sec->names[next], code);
			next++;
		}
	}
}

static int child_main(char** argv)
{
	const struct sec_t* sec = sec_find(argv[2][0]);
	unsigned t = (unsigned) atoi(argv[3]), c = (unsigned) atoi(argv[4]), end = (unsigned) atoi(argv[5]);
	HMODULE h = GetModuleHandleA("MSIMG32.DLL");
	SetUnhandledExceptionFilter(child_filter);
	SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
	if (!sec || t >= sizeof(g_bpps) / sizeof(g_bpps[0]) || end > sec->n)
		return 3;
	g = fopen(g_log, "a");
	if (!g)
		return 2;
	if (h)
	{
		/* the first probe's single process had called it before its first case */
		typedef void (WINAPI* vs_t)(void);
		vs_t v = (vs_t) GetProcAddress(h, "vSetDdrawflag");
		if (v)
			v();
	}
	g_cur.sec = sec;
	g_cur.t = t;
	for ( ; c < end ; c++)
	{
		g_cur.c = c;
		sec->run(t, c);
	}
	fclose(g);
	g = NULL;
	return 0;
}

/********************************* [load] *********************************/

static void sec_load(void)
{
	static const char* const names[] = { "vSetDdrawflag", "AlphaBlend", "DllInitialize", "GradientFill",
		"TransparentBlt" };
	HMODULE h = GetModuleHandleA("MSIMG32.DLL");
	char path[MAX_PATH], sys[MAX_PATH], *b;
	unsigned i;
	DWORD vs, dummy;
	LOG("[load]\n");
	if (!h)
	{
		LOG("  MSIMG32 not loaded\n");
		return;
	}
	path[0] = sys[0] = 0;
	GetModuleFileNameA(h, path, sizeof(path));
	GetSystemDirectoryA(sys, sizeof(sys));
	b = strrchr(path, '\\');
	if (b)
		*b = 0;
	LOG("  loaded from %s folder, file name %s\n", !lstrcmpiA(path, sys) ? "the system" : "another", b ? b + 1 : path);
	if (b)
		*b = '\\';
	vs = GetFileVersionInfoSizeA(path, &dummy);
	LOG("  version resource %s\n", vs ? "present" : "absent");
	for (i = 0 ; i < sizeof(names) / sizeof(names[0]) ; i++)
	{
		FARPROC f = GetProcAddress(h, names[i]);
		FARPROC o = GetProcAddress(h, MAKEINTRESOURCEA(i + 1));
		LOG("  %-15s %s, ordinal %u %s\n", names[i], f ? "exported" : "missing", i + 1,
			!o ? "missing" : o == f ? "= this name" : "another function");
	}
	{
		typedef void (WINAPI* vs_t)(void);
		vs_t v = (vs_t) GetProcAddress(h, "vSetDdrawflag");
		if (v)
		{
			v();
			LOG("  vSetDdrawflag() returned\n");
		}
	}
}

int main(int argc, char** argv)
{
	unsigned t, c;
	strcpy(g_log, argc >= 2 ? argv[1] : "C:\\K98IMG.LOG");
	if (argc >= 6)
		return child_main(argv);
	g = fopen(g_log, "w");
	if (!g)
		return 1;
	LOG("k98img: version %s\n", (GetVersion() & 0xffff) == 0x0004 ? "4.0" : (GetVersion() & 0xffff) == 0x0a04 ? "4.10" :
		"other");
	sec_load();
	LOG("[alpha] AlphaBlend into %dx%d DIB sections from a %dx%d 32-bit source\n", DW, DH, SW, SH);
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		if (g_bpps[t] == 8)
			for (c = 0 ; c < sec_find('a')->n ; c++)
				run_cases('a', t, c, c + 1);
		else
			run_cases('a', t, 0, sec_find('a')->n);
	LOG("[transparent] TransparentBlt into %dx%d DIB sections, transparent colour ff00ff unless stated\n", DW, DH);
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		run_cases('t', t, 0, sec_find('t')->n);
	LOG("[gradient] GradientFill into %dx%d DIB sections\n", DW, DH);
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
	{
		run_cases('g', t, 0, 8);
		run_cases('g', t, 8, 9);      /* NULL vertices and NULL meshes: a child each */
		run_cases('g', t, 9, 10);
		run_cases('g', t, 10, sec_find('g')->n);
	}
	LOG("[stack] the first AlphaBlend of a child, 16 KB of stack below the call filled first\n");
	for (c = 0 ; c < sec_find('s')->n ; c++)
		run_cases('s', 0, c, c + 1);
	/* added later, after the old lines: one child per depth (the 8-bit AlphaBlends one child each, as in [alpha]),
	 * the first case of each child takes the first-call side effect */
	LOG("[alpha2] AlphaBlend with a clipped destination: the answer\n");
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		if (g_bpps[t] == 8)
			for (c = 0 ; c < sec_find('b')->n ; c++)
				run_cases('b', t, c, c + 1);
		else
			run_cases('b', t, 0, sec_find('b')->n);
	LOG("[transparent2] TransparentBlt: more checks, sources of other depths\n");
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		run_cases('u', t, 0, sec_find('u')->n);
	LOG("[gradient2] GradientFill: vertex indices out of range, degenerate triangles\n");
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		run_cases('h', t, 0, sec_find('h')->n);
	LOG("[first] a child's first two calls: is the first-call last error 0 per process or per function?\n");
	for (c = 0 ; c < sec_find('f')->n ; c++)
		run_cases('f', 0, c, c + 1);
	LOG("[tpix] TransparentBlt: destination pixels after a same-size blend (added in round 5)\n");
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		run_cases('p', t, 0, sec_find('p')->n);
	LOG("[r6pix] raw pixels for what the checksums cannot settle (added in round 6)\n");
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		run_cases('r', t, 0, sec_find('r')->n);
	LOG("[r7pix] dither thresholds of GradientFill, TransparentBlt from a monochrome source (added in round 7)\n");
	/* round 8: one child per case - on 98 SE a child running several 256-fill "dith" cases hit CHILD_WAIT ("child
	 * ended with deaddead" for dib32 y15, dib24 y13, dib16/dib8 y7 and "shifted" in s98h); the lines are the same */
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		for (c = 0 ; c < sec_find('q')->n ; c++)
			run_cases('q', t, c, c + 1);
	LOG("[r8pix] TransparentBlt from a monochrome source, single pixels (added in round 8)\n");
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		run_cases('w', t, 0, sec_find('w')->n);
	LOG("[r10pix] mapped TransparentBlt/AlphaBlend pixels, 8-bit AlphaBlend changes (added in round 10)\n");
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		for (c = 0 ; c < sec_find('x')->n ; c++)
			run_cases('x', t, c, c + 1);
	LOG("[r11pix] TransparentBlt from a monochrome source, byte tables (added in round 11)\n");
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		for (c = 0 ; c < sec_find('y')->n ; c++)
			run_cases('y', t, c, c + 1);
	LOG("done\n");
	fclose(g);
	return 0;
}
