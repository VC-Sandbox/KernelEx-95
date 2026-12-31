/*
 *  k95brushtest - build-machine test of KernelEx 95's pattern brushes (apilibs/kexbases/k95/k95_brush.c) (GPL v2).
 *  The probe verify/k98brush.c is built around KernelEx 95's functions and run under wine, with wine's brush
 *  constructors made to answer as Windows 95's 16-bit GDI does (measured, verify/k98brush.c): NULL for every DIB
 *  section; for a DDB or packed DIB larger than 8x8 a brush of its top-left 8x8 pixels only; NULL for a packed DIB
 *  of more than 64 KB of pixels (95 refused 753x489 at 32 bits and took 128x96). Wine then draws these brushes as 95
 *  does (an 8x8 tile), so every pixel line that shows the whole pattern was drawn by KernelEx 95's code (FillRect,
 *  PatBlt, DefWindowProc; 98 SE draws the 8x8 tile in every other call too). Compare the log with 98 SE's; the
 *  plain probe under wine differs from 98 (wine draws whole patterns everywhere and tiles a 3x5 pattern).
 *    L=/path/to/llvm-mingw/bin
 *    $L/i686-w64-mingw32-clang++ -x c++ -O1 -march=i486 -mno-sse -Itools/k95test -Iapilibs/kexbases/k95 \
 *        -o k95brushtest.exe tools/k95brushtest.c -lgdi32 -luser32 && wine k95brushtest.exe k95brush.log
 *    i686-w64-mingw32-gcc -O1 -o k98brush.exe verify/k98brush.c -lgdi32 && wine k98brush.exe k98brush.log
 *  GDI object serial numbers (16-bit GDI's) are the handle here; no Win16Lock. Expected differences from the plain
 *  run: GetObject's lbHatch of brushes the simulated 95 made from an 8x8 copy ("other": real 95 makes them from the
 *  program's own bitmap or DIB). The static control's WM_CTLCOLORSTATIC brush goes through KernelEx 95's parent
 *  subclass (CreateWindowExA calls k95_static_created as k95_user32.c does): wine's static control then fills with
 *  the NULL brush and the whole pattern is KernelEx's. Metafile records show the simulated 8x8 brush (real 95
 *  records the whole packed DIB of a brush it accepted).
 */
#include <windows.h>
#include <stdlib.h>

static void* slots[8];
static int nslots;
extern "C" int kexPsAllocIndex(void) { return nslots < 8 ? nslots++ : -1; }
extern "C" void* kexPsGetValue(int index) { return slots[index]; }
extern "C" int kexPsSetValue(int index, void* value) { slots[index] = value; return 1; }

/* Windows 95's brush constructors (defined below) */
static HBRUSH WINAPI sim_CreatePatternBrush(HBITMAP);
static HBRUSH WINAPI sim_CreateDIBPatternBrush(HGLOBAL, UINT);
static HBRUSH WINAPI sim_CreateDIBPatternBrushPt(const void*, UINT);
static HBRUSH WINAPI sim_CreateBrushIndirect(const LOGBRUSH*);
#define CreatePatternBrush sim_CreatePatternBrush
#define CreateDIBPatternBrush sim_CreateDIBPatternBrush
#define CreateDIBPatternBrushPt sim_CreateDIBPatternBrushPt
#define CreateBrushIndirect sim_CreateBrushIndirect

#include "../apilibs/kexbases/k95/k95_brush.c"

#undef CreatePatternBrush
#undef CreateDIBPatternBrush
#undef CreateDIBPatternBrushPt
#undef CreateBrushIndirect

void GrabWin16Lock() {}
void ReleaseWin16Lock() {}
PGDIOBJ16 GetGDIObjectPtr(HGDIOBJ h)
{
	static GDIOBJ16 o;
	if (GetObjectType(h) != OBJ_BRUSH)
		return NULL;
	o.wType = GDI_TYPE_BRUSH;
	o.dwNumber = (DWORD) (ULONG_PTR) h;
	return &o;
}

static HBRUSH WINAPI sim_CreatePatternBrush(HBITMAP bm)
{
	DIBSECTION ds;
	int n;
	DWORD e = GetLastError();
	ZeroMemory(&ds, sizeof(ds));
	n = GetObjectA(bm, sizeof(ds), &ds);
	if (n == sizeof(DIBSECTION) && ds.dsBm.bmBits)
	{
		SetLastError(0);
		return NULL;                              /* 95: no DIB sections */
	}
	if (n && (ds.dsBm.bmWidth > 8 || ds.dsBm.bmHeight > 8))
	{
		HDC s = CreateCompatibleDC(NULL), d = CreateCompatibleDC(NULL), scr = GetDC(NULL);
		HBITMAP c = ds.dsBm.bmBitsPixel == 1 ? CreateBitmap(8, 8, 1, 1, NULL) : CreateCompatibleBitmap(scr, 8, 8);
		HGDIOBJ os = SelectObject(s, bm), od = SelectObject(d, c);
		HBRUSH h;
		BitBlt(d, 0, 0, 8, 8, s, 0, 0, SRCCOPY);
		SelectObject(s, os);
		SelectObject(d, od);
		DeleteDC(s);
		DeleteDC(d);
		ReleaseDC(NULL, scr);
		h = CreatePatternBrush(c);
		DeleteObject(c);
		SetLastError(e);
		return h;
	}
	SetLastError(e);
	return CreatePatternBrush(bm);
}

/* 95's answer for a packed DIB: NULL above 64 KB (header and pixels: 95 made a 127x127 32-bit one, 64556 bytes,
 * and refused 128x128, 65576 bytes - k98brush [pklimit]), else a brush of the top-left 8x8 (95 records the whole
 * DIB in metafiles, which this simulation does not show); -1: not a DIB the simulation handles (the system's
 * answer) */
static HBRUSH sim_dib(const void* p, UINT usage)
{
	const BITMAPINFO* bi = (const BITMAPINFO*) p;
	DWORD head, total;
	BYTE* c;
	HBRUSH h;
	if (!bi || !dib_layout(bi, usage, &head, &total))
		return (HBRUSH) -1;
	if (total > 0xFFFF)
	{
		SetLastError(0);
		return NULL;
	}
	if (bi->bmiHeader.biWidth <= 8 && abs(bi->bmiHeader.biHeight) <= 8)
		return CreateDIBPatternBrushPt(p, usage);
#ifdef K95SIM_WHOLE
	/* -DK95SIM_WHOLE: the whole packed DIB, as real 95 records it in metafiles (wine then also draws it whole in
	 * shapes, where 95 draws 8x8: only the metafile lines mean anything in this build) */
	return CreateDIBPatternBrushPt(p, usage);
#endif
	c = (BYTE*) malloc(head + dib_stride(8, bi->bmiHeader.biBitCount) * 8);
	dib_crop(bi, head, c, 8, 8);
	h = CreateDIBPatternBrushPt(c, usage);
	free(c);
	return h;
}

static HBRUSH WINAPI sim_CreateDIBPatternBrushPt(const void* p, UINT usage)
{
	HBRUSH h = sim_dib(p, usage);
	return h != (HBRUSH) -1 ? h : CreateDIBPatternBrushPt(p, usage);
}

static HBRUSH WINAPI sim_CreateDIBPatternBrush(HGLOBAL g, UINT usage)
{
	const void* p = g ? GlobalLock(g) : NULL;
	HBRUSH h = p ? sim_dib(p, usage) : (HBRUSH) -1;
	if (p)
		GlobalUnlock(g);
	return h != (HBRUSH) -1 ? h : CreateDIBPatternBrush(g, usage);
}

static HBRUSH WINAPI sim_CreateBrushIndirect(const LOGBRUSH* lb)
{
	if (!lb)
		return NULL;                              /* 95 (measured; wine faults) */
	if (lb)
		switch (lb->lbStyle)
		{
		case BS_PATTERN: return sim_CreatePatternBrush((HBITMAP) lb->lbHatch);
		case BS_DIBPATTERN: return sim_CreateDIBPatternBrush((HGLOBAL) lb->lbHatch, LOWORD(lb->lbColor));
		case BS_DIBPATTERNPT: return sim_CreateDIBPatternBrushPt((const void*) lb->lbHatch, LOWORD(lb->lbColor));
		}
	return CreateBrushIndirect(lb);
}

/* what a program's calls reach on Windows 95: kexbases' DeleteObject_fix and GetObjectW_new, DefWindowProcW_NEW,
 * and the K95API overrides (FillRect, PatBlt, DefWindowProcA, the constructors, GetObjectA); every other fill call is
 * the system's own, with the real (8x8) brush */
static BOOL WINAPI h_DeleteObject(HGDIOBJ h)
{
	if (!DeleteObject(h))
		return FALSE;
	k95_brush_deleted(h);
	return TRUE;
}

static int WINAPI h_GetObjectW(HGDIOBJ h, int c, LPVOID p)
{
	return GetObjectType(h) == OBJ_BRUSH ? k95_GetObjectA(h, c, p) : GetObjectW(h, c, p);
}

static LRESULT WINAPI h_DefWindowProcW(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
	if (m == WM_ERASEBKGND && k95_erase_bkgnd(w, (HDC) wp))
		return 1;
	return DefWindowProcW(w, m, wp, lp);
}

/* CreateWindowExA as programs get it on 95 (k95_user32.c): static controls subclass their parent */
static HWND WINAPI h_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD st, int x, int y, int w, int h, HWND p,
	HMENU m, HINSTANCE i, LPVOID l)
{
	HWND r = CreateWindowExA(ex, cls, name, st, x, y, w, h, p, m, i, l);
	k95_static_created(r);
	return r;
}

#define CreatePatternBrush k95_CreatePatternBrush
#define CreateDIBPatternBrush k95_CreateDIBPatternBrush
#define CreateDIBPatternBrushPt k95_CreateDIBPatternBrushPt
#define CreateBrushIndirect k95_CreateBrushIndirect
#define DeleteObject h_DeleteObject
#define GetObjectA k95_GetObjectA
#define GetObjectW h_GetObjectW
#define FillRect k95_FillRect
#define PatBlt k95_PatBlt
#define DefWindowProcA k95_DefWindowProcA
#define DefWindowProcW h_DefWindowProcW
#define CreateWindowExA h_CreateWindowExA
/* the metafile functions (k95_brush.c "metafile records" / "metafile playback") */
#define CreateEnhMetaFileA k95_CreateEnhMetaFileA
#define CreateMetaFileA k95_CreateMetaFileA
#define CloseEnhMetaFile k95_CloseEnhMetaFile
#define CloseMetaFile k95_CloseMetaFile
#define PlayEnhMetaFile k95_PlayEnhMetaFile
#define PlayMetaFile k95_PlayMetaFile
#define EnumEnhMetaFile k95_EnumEnhMetaFile
#define EnumMetaFile k95_EnumMetaFile
#define PlayEnhMetaFileRecord k95_PlayEnhMetaFileRecord
#define PlayMetaFileRecord k95_PlayMetaFileRecord

#include "../verify/k98brush.c"
