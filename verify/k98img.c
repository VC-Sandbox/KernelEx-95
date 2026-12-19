/*
 *  k98img - MSIMG32.DLL (AlphaBlend, TransparentBlt, GradientFill, vSetDdrawflag, DllInitialize) (GPL v2).
 *  The EXE imports MSIMG32 statically: on plain Windows 95 (no MSIMG32.DLL) it does not load at all; with
 *  KernelEx it loads only if KernelEx serves its own MSIMG32 (HKLM\Software\KernelEx\KnownDLLs). Run it
 *    - on Windows 98 SE with KernelEx disabled for the EXE (98's own MSIMG32 from SYSTEM: the reference),
 *    - on Windows 98 SE with KernelEx enabled (KernelEx's MSIMG32: 4.5.2's code),
 *    - on Windows 95 with KernelEx-95, enabled and disabled for the EXE,
 *  and diff the logs. [load] names the folder the DLL came from (system / other) and the exports; [alpha],
 *  [transparent] and [gradient] draw into 32-, 24-, 16- (5-5-5) and 8-bit (6x6x6 cube + greys) DIB sections and log
 *  each call's answer, its last error (set to 57005 before the call) and a checksum of the target's bits.
 *  GradientFill with NULL vertex or mesh arrays and every AlphaBlend into the 8-bit DIB section run in a child
 *  process each (a fault there is logged, not fatal: 98 SE's AlphaBlend faults into an 8-bit DIB section).
 *  Usage: k98img [log]      (default C:\K98IMG.LOG)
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
static int g_only_t = -1, g_only_c = -1;     /* child process: the one case to run ... */
static char g_only_sec = 0;                  /* ... of [alpha] ('a') or [gradient] ('g') */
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

/* one case in a child process, which appends its line to the log; a fault or hang is logged here (the exit code) */
static void run_child(char sec, unsigned t, unsigned c, const char* label, int width)
{
	char self[MAX_PATH], cmd[MAX_PATH * 2 + 32];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	DWORD code = 0;
	GetModuleFileNameA(NULL, self, sizeof(self));
	sprintf(cmd, "\"%s\" \"%s\" %u %u %c", self, g_log, t, c, sec);
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(si);
	fclose(g);
	if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
	{
		if (WaitForSingleObject(pi.hProcess, 60000) != WAIT_OBJECT_0)
			TerminateProcess(pi.hProcess, 0xDEADDEAD);   /* hung: never leave it behind */
		GetExitCodeProcess(pi.hProcess, &code);
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);
	}
	else
		code = 0xFFFFFFFF;
	g = fopen(g_log, "a");
	if (!g)
		ExitProcess(1);
	if (code)
		LOG("  dib%-2d %-*s -> child ended with %08lx (fault)\n", g_bpps[t], width, label, code);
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

/********************************* [alpha] *********************************/

static void sec_alpha(void)
{
	static const char* const cases[] = {
		"SCA 128", "SCA 255", "SCA 0", "per-pixel SCA 255", "per-pixel SCA 100", "stretch x2 SCA 200",
		"shrink per-pixel", "source = destination, overlapping", "source rectangle past the bitmap",
		"negative destination width", "negative source width", "BlendOp 1", "BlendFlags 1", "AlphaFormat 2",
		"NULL destination DC", "NULL source DC", "zero width", "per-pixel, 24-bit source", "destination MM_ANISOTROPIC x2",
		"per-pixel, 8-bit source", "destination clipped", "source origin negative" };
	unsigned t, c;
	if (g_only_t < 0)
		LOG("[alpha] AlphaBlend into %dx%d DIB sections from a %dx%d 32-bit source\n", DW, DH, SW, SH);
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		for (c = 0 ; c < sizeof(cases) / sizeof(cases[0]) ; c++)
		{
			if (g_only_t >= 0 && ((int) t != g_only_t || (int) c != g_only_c))
				continue;
			if (g_only_t < 0 && g_bpps[t] == 8)
			{
				/* 98 SE's AlphaBlend faults into the 8-bit DIB section: each case in a child process */
				run_child('a', t, c, cases[c], 34);
				continue;
			}
			dib d, s;
			BLENDFUNCTION bf;
			BOOL r;
			HDC sdc;
			int xd = 8, yd = 6, wd = SW, hd = SH, xs = 0, ys = 0, ws = SW, hs = SH;
			if (!dib_new(&d, DW, DH, g_bpps[t]))
				return;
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
			r = AlphaBlend(c == 14 ? NULL : d.dc, xd, yd, wd, hd, sdc, xs, ys, ws, hs, bf);
			LOG("  dib%-2d %-34s -> %d (%lu) sum %08lx\n", g_bpps[t], cases[c], r, LE(), sum(&d));
			dib_free(&s);
			dib_free(&d);
		}
}

/********************************* [transparent] *********************************/

static void sec_transparent(void)
{
	static const char* const cases[] = {
		"same size", "colour not present", "stretch x2", "shrink", "negative destination width",
		"negative source height", "NULL destination DC", "NULL source DC", "source past the bitmap", "8-bit source",
		"monochrome source, white transparent", "zero height", "destination MM_ANISOTROPIC x2", "colour 0x01ff00ff",
		"colour PALETTEINDEX(5)" };
	unsigned t, c;
	LOG("[transparent] TransparentBlt into %dx%d DIB sections, transparent colour ff00ff unless stated\n", DW, DH);
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		for (c = 0 ; c < sizeof(cases) / sizeof(cases[0]) ; c++)
		{
			dib d, s;
			BOOL r;
			HDC sdc, ddc;
			UINT col = RGB(255, 0, 255);
			int xd = 8, yd = 6, wd = SW, hd = SH, xs = 0, ys = 0, ws = SW, hs = SH;
			if (!dib_new(&d, DW, DH, g_bpps[t]))
				return;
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
			LOG("  dib%-2d %-38s -> %d (%lu) sum %08lx\n", g_bpps[t], cases[c], r, LE(), sum(&d));
			dib_free(&s);
			dib_free(&d);
		}
}

/********************************* [gradient] *********************************/

static void sec_gradient(void)
{
	static const char* const cases[] = {
		"RECT_H", "RECT_V", "TRIANGLE", "two RECT_H", "RECT_H upper-left below-right", "mode 3", "no vertices",
		"no meshes", "NULL vertices", "NULL meshes", "TRIANGLE partly outside", "RECT_V with alpha",
		"RECT_H low colour bits 0x80", "TRIANGLE degenerate (a line)", "RECT_H MM_ANISOTROPIC x2", "NULL DC",
		"RECT_H width 1" };
	unsigned t, c;
	if (g_only_t < 0)
		LOG("[gradient] GradientFill into %dx%d DIB sections\n", DW, DH);
	for (t = 0 ; t < sizeof(g_bpps) / sizeof(g_bpps[0]) ; t++)
		for (c = 0 ; c < sizeof(cases) / sizeof(cases[0]) ; c++)
		{
			if (g_only_t >= 0 && ((int) t != g_only_t || (int) c != g_only_c))
				continue;
			if (g_only_t < 0 && (c == 8 || c == 9))
			{
				/* NULL arrays: in a child process */
				run_child('g', t, c, cases[c], 30);
				continue;
			}
			dib d;
			BOOL r;
			TRIVERTEX v[4];
			GRADIENT_RECT gr[2] = { { 0, 1 }, { 2, 3 } };
			GRADIENT_TRIANGLE gt = { 0, 1, 2 };
			void* mesh = gr;
			ULONG nv = 2, nm = 1, mode = GRADIENT_FILL_RECT_H;
			HDC dc;
			if (!dib_new(&d, DW, DH, g_bpps[t]))
				return;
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
			LOG("  dib%-2d %-30s -> %d (%lu) sum %08lx\n", g_bpps[t], cases[c], r, LE(), sum(&d));
			dib_free(&d);
		}
}

/* child: a fault ends the process with the exception code (no error box waiting for a click on 9x) */
static LONG WINAPI child_filter(EXCEPTION_POINTERS* e)
{
	ExitProcess(e->ExceptionRecord->ExceptionCode);
	return EXCEPTION_EXECUTE_HANDLER;
}

int main(int argc, char** argv)
{
	strcpy(g_log, argc >= 2 ? argv[1] : "C:\\K98IMG.LOG");
	if (argc >= 4)
	{
		/* child: one AlphaBlend or GradientFill case, appended to the log */
		SetUnhandledExceptionFilter(child_filter);
		SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
		g_only_t = atoi(argv[2]);
		g_only_c = atoi(argv[3]);
		g_only_sec = argc >= 5 ? argv[4][0] : 'g';
		g = fopen(g_log, "a");
		if (!g)
			return 2;
		if (g_only_sec == 'a')
			sec_alpha();
		else
			sec_gradient();
		fclose(g);
		return 0;
	}
	g = fopen(g_log, "w");
	if (!g)
		return 1;
	LOG("k98img: version %s\n", (GetVersion() & 0xffff) == 0x0004 ? "4.0" : (GetVersion() & 0xffff) == 0x0a04 ? "4.10" :
		"other");
	sec_load();
	sec_alpha();
	sec_transparent();
	sec_gradient();
	LOG("done\n");
	fclose(g);
	return 0;
}
