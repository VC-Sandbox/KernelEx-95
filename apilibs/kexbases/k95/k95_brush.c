/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Pattern brushes larger than 8x8 and from DIB sections, as Windows 98 SE draws them (Windows 95 only).
 *
 *  Measured (verify/k98brush.c, 98 SE and 95 logs of the same probe): on 98 SE CreatePatternBrush takes DIB sections
 *  and bitmaps of any size, and CreateDIBPatternBrushPt any packed DIB. 98 then fills with the whole bitmap as the
 *  tile only in FillRect, PatBlt and DefWindowProc's class-background erase; Rectangle, RoundRect, Ellipse, Pie,
 *  Chord, Polygon, PolyPolygon, FillRgn, PaintRgn, ExtFloodFill and FloodFill tile only the top-left 8x8 pixels (the
 *  16-bit GDI brush, with the brush origin of the time the brush was selected), on 32-bit and 8-bit DIBs and on the
 *  screen. A pattern narrower or lower than 8 pixels (3x5, 4x4, 8x4, 16x5, 5x16, 64x3 measured; DDB, DIB section or
 *  packed DIB) fills white everywhere, on 95 too for DDBs and packed DIBs. Windows 95's brushes are
 *  16-bit GDI's 8x8 ones: CreatePatternBrush returns NULL (last error 0) for every DIB section; a DDB or packed DIB
 *  larger than 8x8 gives a brush that tiles only its top-left 8x8 pixels; a 753x489 packed DIB is refused (NULL).
 *  SUPERAntiSpyware 2013 loads a 753x489 background with LoadImage(LR_CREATEDIBSECTION) and calls
 *  CreatePatternBrush: a grey window on 95.
 *
 *  Here, for programs on 95:
 *  - the four brush constructors (CreatePatternBrush, CreateDIBPatternBrush, CreateDIBPatternBrushPt and
 *    CreateBrushIndirect with BS_PATTERN/BS_DIBPATTERN/BS_DIBPATTERNPT) first ask 95. When 95 makes the brush
 *    from a bitmap that fits 8x8 or has a side below 8 pixels, nothing else happens. A DIB section of such a size
 *    gets the brush 95 makes from a 32-bit packed DIB copy of it (what 98 answers: a 3x5 or 16x5 one fills white,
 *    as such a packed DIB does). Otherwise the brush 95 makes - or, when 95 refuses (DIB sections, very large
 *    packed DIBs), a brush 95 makes from an 8x8 copy of the top-left corner (a 32-bit packed DIB for DIB sections:
 *    95 then draws it on 8-bit DIBs in 98's colours) - is the real GDI brush the program gets: it is what every
 *    call but FillRect and PatBlt draws, as on 98.
 *    KernelEx keeps a copy of the whole pattern (a "sheet": the pattern repeated to at least 256x256 pixels, a DDB
 *    in the bitmap's own format for DDBs, a 32-bit DIB section for DIBs), so the program may delete its bitmap at
 *    once, as on 98. BS_DIBPATTERN(PT) with a colour use other than DIB_RGB_COLORS / DIB_PAL_COLORS: NULL, as 98;
 *    CreateBrushIndirect(NULL or unreadable): a black solid brush (98 makes a black brush; 95 answers NULL);
 *  - USER32 FillRect and GDI32 PatBlt (every ROP that uses the pattern and not a source) draw the whole pattern
 *    when the brush is one of these: the sheet is tiled with BitBlt into the rectangle, clipped by the DC's clip
 *    region, the DC's current brush origin (GetBrushOrgEx, device units) respected. A rectangle given right to left
 *    or bottom to top (negative PatBlt extents) is drawn by 95's own FillRect / PatBlt into a monochrome mask, so
 *    the area is 95's. Monochrome DDB patterns take the DC's text and background colours, as pattern brushes do.
 *    The last error is left as 95's own call leaves it. FillRect with a NULL or unreadable rectangle answers 1 and
 *    draws nothing, as 98 (95: 0);
 *  - DeleteObject (Gdi32/GdiObjects.c) frees the copy; GetObject answers LOGBRUSH as 95 does for the real brush,
 *    with lbHatch the program's own bitmap/DIB when 95's answer names KernelEx's copy, and as 98 (BS_PATTERN,
 *    colour 0, the DIB section) for a DIB section's brush;
 *  - DefWindowProcA/W answer WM_ERASEBKGND for a window whose class background brush is such a brush by filling
 *    the client area with the whole pattern (as 98's DefWindowProc fills it with the brush); a class registered
 *    with DefWindowProcW as its procedure reaches this DefWindowProcA (User32/thuni_layer.c).
 *  - the real brush of a 32-bit DIB section or a colour DDB (more than 8 bits) larger than 8x8 is a full-size
 *    32-bit packed DIB copy when 95 makes that brush (up to 0xFFFF bytes, k98brush [pklimit]): metafiles then
 *    record the whole pattern as 98 does (full_packed_brush); for a 24- or 8-bit DIB section larger than 8x8 it is
 *    a full-size packed copy at the section's own depth (98's records, k98brush [mfbrush]);
 *  - a static text control (SS_LEFT, SS_CENTER, SS_RIGHT, SS_LEFTNOWORDWRAP) whose parent answers
 *    WM_CTLCOLORSTATIC with such a brush is filled with the whole pattern, aligned to the parent's client area, as on
 *    98 (the parent, top-level or child, is subclassed; see "static controls").
 *  Only DCs of the display and memory DCs are filled here; metafile and printer DCs get 95's brush (recorded whole
 *  where it is the full-size copy above). Other fills done inside 16-bit USER keep 95's 8x8 brush: other control
 *  backgrounds from WM_CTLCOLOR* brushes, the class background of dialogs (DefDlgProc) and of windows whose
 *  procedure is not DefWindowProcA/W, and anything else USER.EXE paints itself (WM_ICONERASEBKGND, menus, scroll
 *  bars).
 *  Build-machine test: tools/k95brushtest.c (verify/k98brush.c around these functions, under wine, with wine's
 *  brush constructors answering as 95's).
 *  Records are per process (kexbases' data is shared by all processes) and checked against the GDI object's serial
 *  number, so a handle GDI reused for another object is never taken for a pattern brush.
 */

#include "k95.h"
#include "kexcoresdk.h"
#include "../Gdi32/GdiObjects.h"

#define PB_SHEET_MIN 256          /* sheets are at least this wide and high (fewer BitBlts) */
#define PB_MASK_MAX (4096 * 4096) /* largest area (pixels) a mask may cover; larger: 95's own fill */
#define PB_BYTES_MAX 0x10000000   /* largest pixel buffer (bytes) made or read here; larger: 95's own brush */
#define PB_PACKED_MAX 0xFFFF       /* largest packed DIB (header + bits) a full-size real brush is tried with: 95
                                   * made the brush of a 127x127 32-bit one (64556 bytes) and refused 128x128 and every
                                   * larger one (65576 bytes on) - k98brush [pklimit] */

enum { API_PATTERN, API_DIBPAT, API_DIBPATPT, API_INDIRECT };

typedef struct
{
	HBRUSH hbr;
	DWORD serial;           /* GDIOBJ16 dwNumber of the brush at creation */
	BOOL exact;             /* the real brush is all there is (a DIB section that fits 8x8; out of memory) */
	ULONG_PTR hatch_ours;   /* what 95's GetObject names (the 8x8 copy) ... */
	ULONG_PTR hatch_app;    /* ... and what the program passed, answered instead */
	HBITMAP crop;           /* DDB the real brush was made from (a DIB section, when 95 refused the packed DIB) */
	BOOL as_pattern;        /* real brush: a DIB pattern brush of a DIB section's 32-bit packed copy (cropmem);
	                         * GetObject answers BS_PATTERN, colour 0, the program's bitmap (98 SE) */
	void* cropmem;          /* 8x8 packed DIB (heap) or HGLOBAL (API_DIBPAT) the real brush was made from */
	BOOL cropglobal;
	int w, ht;              /* pattern size */
	HBITMAP sheet;          /* the pattern tiled to sw x sh (NULL for DIB_PAL_COLORS patterns) */
	int sw, sh;
	BOOL mono;              /* sheet is a monochrome DDB: drawn with the DC's text/background colours */
	BITMAPINFO* pal;        /* DIB_PAL_COLORS pattern: packed copy (heap), its sheet is made for each fill */
	const void* palbits;
} k95_pbrush;

#define PB_HOOKS 16                /* threads with a static-control hook (ctl_hook_install) */

typedef struct
{
	CRITICAL_SECTION cs;
	int n, max;
	k95_pbrush* b;
	struct { DWORD tid; HHOOK h; } hk[PB_HOOKS];
} k95_pbtab;

static int pb_index = -1;      /* shared by all processes: the same index everywhere */
static LONG pb_create_lock;

static k95_pbtab* pb_table(BOOL create)
{
	k95_pbtab* t;
	if (pb_index < 0)
	{
		int i;
		if (!create)
			return NULL;
		i = kexPsAllocIndex();
		if (i < 0)
			return NULL;
		InterlockedCompareExchange((LONG*) &pb_index, i, -1);
	}
	t = (k95_pbtab*) kexPsGetValue(pb_index);
	if (t || !create)
		return t;
	while (InterlockedExchange(&pb_create_lock, 1))
		Sleep(1);
	t = (k95_pbtab*) kexPsGetValue(pb_index);
	if (!t)
	{
		t = (k95_pbtab*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(k95_pbtab));
		if (t)
		{
			InitializeCriticalSection(&t->cs);
			kexPsSetValue(pb_index, t);
		}
	}
	InterlockedExchange(&pb_create_lock, 0);
	return t;
}

static DWORD gdi_serial(HGDIOBJ h)
{
	PGDIOBJ16 o;
	DWORD n = 0;
	GrabWin16Lock();
	o = GetGDIObjectPtr(h);
	if (o && (o->wType & GDI_TYPEMASK) == GDI_TYPE_BRUSH)
		n = o->dwNumber;
	ReleaseWin16Lock();
	return n;
}

static void pb_free(k95_pbrush* b)
{
	if (b->sheet)
		DeleteObject(b->sheet);
	if (b->crop)
		DeleteObject(b->crop);
	if (b->cropmem)
	{
		if (b->cropglobal)
			GlobalFree((HGLOBAL) b->cropmem);
		else
			HeapFree(GetProcessHeap(), 0, b->cropmem);
	}
	if (b->pal)
		HeapFree(GetProcessHeap(), 0, b->pal);
}

/* the record of brush h with the table locked (pb_unlock), or NULL (table unlocked) */
static k95_pbrush* pb_lock(HBRUSH h)
{
	k95_pbtab* t = pb_table(FALSE);
	int i;
	if (!t || !t->n || !h)
		return NULL;
	EnterCriticalSection(&t->cs);
	for (i = 0 ; i < t->n ; i++)
		if (t->b[i].hbr == h)
		{
			if (gdi_serial(h) == t->b[i].serial)
				return t->b + i;
			pb_free(t->b + i);          /* deleted behind our back; the handle is another object now */
			t->b[i] = t->b[--t->n];
			break;
		}
	LeaveCriticalSection(&t->cs);
	return NULL;
}

static void pb_unlock(void)
{
	LeaveCriticalSection(&pb_table(FALSE)->cs);
}

static BOOL pb_add(k95_pbrush* r)
{
	k95_pbtab* t = pb_table(TRUE);
	int i;
	if (!t || !(r->serial = gdi_serial(r->hbr)))
		return FALSE;
	EnterCriticalSection(&t->cs);
	for (i = 0 ; i < t->n ; i++)
		if (t->b[i].hbr == r->hbr)          /* stale record of a reused handle */
		{
			pb_free(t->b + i);
			t->b[i] = t->b[--t->n];
			break;
		}
	if (t->n == t->max)
	{
		int m = t->max ? t->max * 2 : 16;
		k95_pbrush* nb = (k95_pbrush*) (t->b ? HeapReAlloc(GetProcessHeap(), 0, t->b, m * sizeof(k95_pbrush))
				: HeapAlloc(GetProcessHeap(), 0, m * sizeof(k95_pbrush)));
		if (!nb)
		{
			LeaveCriticalSection(&t->cs);
			return FALSE;
		}
		t->b = nb;
		t->max = m;
	}
	t->b[t->n++] = *r;
	LeaveCriticalSection(&t->cs);
	return TRUE;
}

/* DeleteObject (Gdi32/GdiObjects.c) deleted h */
extern "C" void k95_brush_deleted(HGDIOBJ h)
{
	k95_pbtab* t = pb_table(FALSE);
	int i;
	if (!t || !t->n)
		return;
	EnterCriticalSection(&t->cs);
	for (i = 0 ; i < t->n ; i++)
		if (t->b[i].hbr == (HBRUSH) h)
		{
			pb_free(t->b + i);
			t->b[i] = t->b[--t->n];
			break;
		}
	LeaveCriticalSection(&t->cs);
}

/********************************* packed DIBs *********************************/

static int dib_colors(const BITMAPINFOHEADER* h)
{
	if (h->biBitCount <= 8)
		return h->biClrUsed && h->biClrUsed < (1u << h->biBitCount) ? (int) h->biClrUsed : 1 << h->biBitCount;
	if (h->biCompression == BI_BITFIELDS)
		return h->biSize == sizeof(BITMAPINFOHEADER) ? 3 : 0;
	return h->biClrUsed <= 256 ? (int) h->biClrUsed : 256;
}

static int dib_stride(int w, int bpp)
{
	return ((w * bpp + 31) >> 5) << 2;
}

/* w x h pixels of bpp bits fit in PB_BYTES_MAX (no 32-bit overflow in the sizes worked out from them) */
static BOOL px_fit(int w, int h, int bpp)
{
	return w > 0 && h > 0 && (unsigned __int64) dib_stride(w, bpp) * (unsigned) h <= PB_BYTES_MAX;
}

/* bytes of header and colour table, and of the whole packed DIB; FALSE when it is not one this file handles */
static BOOL dib_layout(const BITMAPINFO* bi, UINT usage, DWORD* head, DWORD* total)
{
	const BITMAPINFOHEADER* h = &bi->bmiHeader;
	int bpp, ent;
	if (IsBadReadPtr(bi, sizeof(BITMAPINFOHEADER)) || h->biSize < sizeof(BITMAPINFOHEADER) || h->biSize > 4096
			|| h->biPlanes != 1 || h->biWidth <= 0 || h->biWidth > 32767 || !h->biHeight || h->biHeight > 32767
			|| h->biHeight < -32767 || (usage != DIB_RGB_COLORS && usage != DIB_PAL_COLORS))
		return FALSE;
	bpp = h->biBitCount;
	if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)
		return FALSE;
	if (!(h->biCompression == BI_RGB || (h->biCompression == BI_BITFIELDS && (bpp == 16 || bpp == 32))))
		return FALSE;
	if (usage == DIB_PAL_COLORS && bpp > 8)
		return FALSE;
	ent = usage == DIB_PAL_COLORS && bpp <= 8 ? 2 : 4;
	if (!px_fit(h->biWidth, h->biHeight < 0 ? -h->biHeight : h->biHeight, bpp))
		return FALSE;
	*head = h->biSize + dib_colors(h) * ent;
	*total = *head + (DWORD) dib_stride(h->biWidth, bpp) * (DWORD) (h->biHeight < 0 ? -h->biHeight : h->biHeight);
	return !IsBadReadPtr(bi, *total);
}

static DWORD px_get(const BYTE* row, int bpp, int x)
{
	switch (bpp)
	{
	case 1: return (row[x >> 3] >> (7 - (x & 7))) & 1;
	case 4: return (row[x >> 1] >> ((x & 1) ? 0 : 4)) & 15;
	case 8: return row[x];
	case 16: return *(const WORD*) (row + 2 * x);
	case 24: return row[3 * x] | (row[3 * x + 1] << 8) | (row[3 * x + 2] << 16);
	default: return *(const DWORD*) (row + 4 * x);
	}
}

static void px_set(BYTE* row, int bpp, int x, DWORD v)
{
	switch (bpp)
	{
	case 1: row[x >> 3] = (BYTE) ((row[x >> 3] & ~(0x80 >> (x & 7))) | (v << (7 - (x & 7)))); break;
	case 4: row[x >> 1] = (BYTE) ((x & 1) ? ((row[x >> 1] & 0xf0) | v) : ((row[x >> 1] & 0x0f) | (v << 4))); break;
	case 8: row[x] = (BYTE) v; break;
	case 16: *(WORD*) (row + 2 * x) = (WORD) v; break;
	case 24: row[3 * x] = (BYTE) v; row[3 * x + 1] = (BYTE) (v >> 8); row[3 * x + 2] = (BYTE) (v >> 16); break;
	default: *(DWORD*) (row + 4 * x) = v;
	}
}

/* a cw x ch packed DIB of the top-left corner of bi (cw, ch at most its size), into dst (room for head + ch rows) */
static void dib_crop(const BITMAPINFO* bi, DWORD head, BYTE* dst, int cw, int ch)
{
	const BITMAPINFOHEADER* h = &bi->bmiHeader;
	BITMAPINFOHEADER* c = (BITMAPINFOHEADER*) dst;
	int bpp = h->biBitCount, ah = h->biHeight < 0 ? -h->biHeight : h->biHeight;
	int ss = dib_stride(h->biWidth, bpp), cs = dib_stride(cw, bpp), x, y;
	const BYTE* sb = (const BYTE*) bi + head;
	BYTE* cb = dst + head;
	memcpy(dst, bi, head);
	c->biWidth = cw;
	c->biHeight = h->biHeight < 0 ? -ch : ch;
	c->biSizeImage = 0;
	ZeroMemory(cb, cs * ch);
	for (y = 0 ; y < ch ; y++)
	{
		int sy = y % ah;   /* rows from the top */
		const BYTE* sr = sb + ss * (h->biHeight < 0 ? sy : ah - 1 - sy);
		BYTE* cr = cb + cs * (h->biHeight < 0 ? y : ch - 1 - y);
		for (x = 0 ; x < cw ; x++)
			px_set(cr, bpp, x, px_get(sr, bpp, x % h->biWidth));
	}
}

/********************************* sheets *********************************/

static int sheet_dim(int n)
{
	return n >= PB_SHEET_MIN ? n : n * ((PB_SHEET_MIN + n - 1) / n);
}

/* repeat the tile at (0,0) of the bitmap selected into dc over sw x sh */
static void sheet_double(HDC dc, int w, int h, int sw, int sh)
{
	int c;
	for (c = w ; c < sw ; c *= 2)
		BitBlt(dc, c, 0, c < sw - c ? c : sw - c, h, dc, 0, 0, SRCCOPY);
	for (c = h ; c < sh ; c *= 2)
		BitBlt(dc, 0, c, sw, c < sh - c ? c : sh - c, dc, 0, 0, SRCCOPY);
}

/* a 32-bit DIB section sheet of the packed DIB (DIB_RGB_COLORS) */
static HBITMAP sheet_from_dib(const BITMAPINFO* bi, const void* bits, int sw, int sh)
{
	BITMAPINFO s;
	void* p;
	HBITMAP bm;
	HDC dc;
	int w = bi->bmiHeader.biWidth, h = bi->bmiHeader.biHeight < 0 ? -bi->bmiHeader.biHeight : bi->bmiHeader.biHeight;
	ZeroMemory(&s, sizeof(s));
	s.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	s.bmiHeader.biWidth = sw;
	s.bmiHeader.biHeight = sh;
	s.bmiHeader.biPlanes = 1;
	s.bmiHeader.biBitCount = 32;
	bm = CreateDIBSection(NULL, &s, DIB_RGB_COLORS, &p, NULL, 0);
	if (!bm)
		return NULL;
	dc = CreateCompatibleDC(NULL);
	if (!dc)
	{
		DeleteObject(bm);
		return NULL;
	}
	HGDIOBJ o = SelectObject(dc, bm);
	StretchDIBits(dc, 0, 0, w, h, 0, 0, w, h, bits, bi, DIB_RGB_COLORS, SRCCOPY);
	sheet_double(dc, w, h, sw, sh);
	SelectObject(dc, o);
	DeleteDC(dc);
	GdiFlush();
	return bm;
}

/* the sheet of a DDB: the program's bitmap copied (same format: monochrome stays monochrome) */
static HBITMAP sheet_from_ddb(HBITMAP src, const BITMAP* b, int sw, int sh)
{
	BOOL mono = b->bmBitsPixel == 1 && b->bmPlanes == 1;
	HDC scr = GetDC(NULL), d = CreateCompatibleDC(scr), s = CreateCompatibleDC(scr);
	HBITMAP bm = NULL;
	if (d && s)
		bm = mono ? CreateBitmap(sw, sh, 1, 1, NULL) : CreateCompatibleBitmap(scr, sw, sh);
	if (bm)
	{
		HGDIOBJ od = SelectObject(d, bm), os = SelectObject(s, src);
		BOOL ok = FALSE;
		if (os)
		{
			ok = BitBlt(d, 0, 0, b->bmWidth, b->bmHeight, s, 0, 0, SRCCOPY);
			SelectObject(s, os);
		}
		else
		{
			/* the program's bitmap is selected into one of its DCs: read it with GetDIBits instead */
			int n = mono ? 2 : 0, bpp = mono ? 1 : 32;
			BITMAPINFO* bi = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(BITMAPINFOHEADER)
				+ n * sizeof(RGBQUAD) + dib_stride(b->bmWidth, bpp) * b->bmHeight);
			if (bi)
			{
				bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
				bi->bmiHeader.biWidth = b->bmWidth;
				bi->bmiHeader.biHeight = b->bmHeight;
				bi->bmiHeader.biPlanes = 1;
				bi->bmiHeader.biBitCount = (WORD) bpp;
				BYTE* bits = (BYTE*) bi + sizeof(BITMAPINFOHEADER) + n * sizeof(RGBQUAD);
				if (GetDIBits(scr, src, 0, b->bmHeight, bits, bi, DIB_RGB_COLORS) == b->bmHeight)
					ok = StretchDIBits(d, 0, 0, b->bmWidth, b->bmHeight, 0, 0, b->bmWidth, b->bmHeight, bits, bi,
						DIB_RGB_COLORS, SRCCOPY) != 0;
				HeapFree(GetProcessHeap(), 0, bi);
			}
		}
		if (ok)
			sheet_double(d, b->bmWidth, b->bmHeight, sw, sh);
		SelectObject(d, od);
		if (!ok)
		{
			DeleteObject(bm);
			bm = NULL;
		}
	}
	if (d)
		DeleteDC(d);
	if (s)
		DeleteDC(s);
	ReleaseDC(NULL, scr);
	return bm;
}

/* a cw x ch colour DDB of the sheet's top-left corner */
static HBITMAP crop_from_sheet(HBITMAP sheet, int cw, int ch)
{
	HDC scr = GetDC(NULL), d = CreateCompatibleDC(scr), s = CreateCompatibleDC(scr);
	HBITMAP bm = d && s ? CreateCompatibleBitmap(scr, cw, ch) : NULL;
	if (bm)
	{
		HGDIOBJ od = SelectObject(d, bm), os = SelectObject(s, sheet);
		BitBlt(d, 0, 0, cw, ch, s, 0, 0, SRCCOPY);
		SelectObject(s, os);
		SelectObject(d, od);
	}
	if (d)
		DeleteDC(d);
	if (s)
		DeleteDC(s);
	ReleaseDC(NULL, scr);
	return bm;
}

/* a cw x ch 32-bit packed DIB (heap, bottom-up) of the top-left corner of a 32-bit DIB section sheet (sw x sh) */
static BITMAPINFO* packed_from_sheet(HBITMAP sheet, int sw, int sh, int cw, int ch)
{
	DIBSECTION ds;
	BITMAPINFO* bi;
	int y;
	ZeroMemory(&ds, sizeof(ds));
	GdiFlush();
	if (GetObjectA(sheet, sizeof(ds), &ds) != sizeof(ds) || !ds.dsBm.bmBits || ds.dsBm.bmBitsPixel != 32
			|| ds.dsBm.bmWidth != sw || ds.dsBm.bmHeight != sh || cw > sw || ch > sh)
		return NULL;
	bi = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(BITMAPINFOHEADER) + 4 * cw * ch);
	if (!bi)
		return NULL;
	bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi->bmiHeader.biWidth = cw;
	bi->bmiHeader.biHeight = ch;
	bi->bmiHeader.biPlanes = 1;
	bi->bmiHeader.biBitCount = 32;
	/* both bottom-up: the corner's top row is the sheet's row sh - 1 */
	for (y = 0 ; y < ch ; y++)
		memcpy((BYTE*) bi + sizeof(BITMAPINFOHEADER) + 4 * cw * y,
			(const BYTE*) ds.dsBm.bmBits + (DWORD) 4 * sw * (sh - ch + y), 4 * cw);
	return bi;
}

/* a w x h 32-bit packed DIB (heap, bottom-up) of a colour DDB, or NULL */
static BITMAPINFO* packed_from_ddb(HBITMAP bm, int w, int h)
{
	BITMAPINFO* bi = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(BITMAPINFOHEADER) + 4 * w * h);
	HDC scr;
	int got;
	if (!bi)
		return NULL;
	bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi->bmiHeader.biWidth = w;
	bi->bmiHeader.biHeight = h;
	bi->bmiHeader.biPlanes = 1;
	bi->bmiHeader.biBitCount = 32;
	scr = GetDC(NULL);
	got = GetDIBits(scr, bm, 0, h, (BYTE*) bi + sizeof(BITMAPINFOHEADER), bi, DIB_RGB_COLORS);
	ReleaseDC(NULL, scr);
	if (got != h)
	{
		HeapFree(GetProcessHeap(), 0, bi);
		return NULL;
	}
	bi->bmiHeader.biSizeImage = 0;
	bi->bmiHeader.biClrUsed = 0;
	return bi;
}

/* a w x h packed DIB (heap, bottom-up) of a DIB section at its own depth bpp (8 or 24; 8 with its whole 256-entry
 * colour table, as GetDIBits gives it - the colours the sheet is made from), or NULL */
static BITMAPINFO* packed_from_dibsec(HBITMAP bm, int w, int h, int bpp)
{
	DWORD head = sizeof(BITMAPINFOHEADER) + (bpp <= 8 ? (1 << bpp) * sizeof(RGBQUAD) : 0);
	BITMAPINFO* bi;
	HDC scr;
	int got;
	if (!px_fit(w, h, bpp))
		return NULL;
	/* GetDIBits writes 256 colours for any depth <= 8: room for them even where the header keeps fewer */
	bi = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
			sizeof(BITMAPINFOHEADER) + 256 * sizeof(RGBQUAD) + dib_stride(w, bpp) * h);
	if (!bi)
		return NULL;
	bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi->bmiHeader.biWidth = w;
	bi->bmiHeader.biHeight = h;
	bi->bmiHeader.biPlanes = 1;
	bi->bmiHeader.biBitCount = (WORD) bpp;
	scr = GetDC(NULL);
	GdiFlush();
	got = GetDIBits(scr, bm, 0, h, (BYTE*) bi + head, bi, DIB_RGB_COLORS);
	ReleaseDC(NULL, scr);
	if (got != h)
	{
		HeapFree(GetProcessHeap(), 0, bi);
		return NULL;
	}
	bi->bmiHeader.biSizeImage = 0;
	bi->bmiHeader.biClrUsed = 0;
	return bi;
}

/* the real brush of a large pattern as a full-size 32-bit packed DIB brush, where 95 makes one: metafiles then record
 * the whole pattern, as 98 SE records it (EMR_CREATEDIBPATTERNBRUSHPT usage 0, 32 bits, the whole bitmap, for a
 * 753x489 32-bit DIB section and a 64x64 32-bit DDB - k98brush [emf]), while every fill but FillRect and PatBlt still
 * tiles its top-left 8x8 pixels (95 draws a packed DIB brush larger than 8x8 so: its own 64x64 and 127x127 32-bit
 * ones, [pklimit] playback). NULL (pk freed) when it is too large or 95 refuses it: the caller makes the 8x8 one. */
static HBRUSH full_packed_brush(BITMAPINFO* pk, int w, int h)
{
	HBRUSH b = NULL;
	if (pk)
	{
		int bpp = pk->bmiHeader.biBitCount;
		DWORD size = sizeof(BITMAPINFOHEADER) + (bpp <= 8 ? (1 << bpp) * sizeof(RGBQUAD) : 0)
				+ (DWORD) dib_stride(w, bpp) * h;
		if (size <= PB_PACKED_MAX)
			b = CreateDIBPatternBrushPt(pk, DIB_RGB_COLORS);
	}
	if (!b && pk)
		HeapFree(GetProcessHeap(), 0, pk);
	return b;
}

/* the header fields 98 SE writes into the WMF dibpattern record (style 5) of a full-size DIB section brush (k98brush
 * [wmfhdr], s98h: biSizeImage the size of the bits - 16384 for 64x64/32, 12288 for 64x64/24, 4096 for 64x64/8,
 * 64516 for 127x127/32 - and biClrUsed 256 for the 8-bit one, where KernelEx-95's packed copy had 0 and 0; the
 * probe's DIB sections were made with both 0). 95 writes the record from the real brush's packed DIB as it is, so the
 * copy carries them; the colour table keeps its 1 << bpp entries (0 meant the same). Packed DIB and DDB brushes keep
 * what they have (98: 0 there too, [wmfhdr] packed8, packed32 64, ddb64, ddb8x8) */
static void dibsec_record_header(BITMAPINFO* pk)
{
	if (!pk)
		return;
	pk->bmiHeader.biSizeImage = (DWORD) dib_stride(pk->bmiHeader.biWidth, pk->bmiHeader.biBitCount)
			* (DWORD) (pk->bmiHeader.biHeight < 0 ? -pk->bmiHeader.biHeight : pk->bmiHeader.biHeight);
	if (pk->bmiHeader.biBitCount <= 8)
		pk->bmiHeader.biClrUsed = 1u << pk->bmiHeader.biBitCount;
}

static HBRUSH real_create(int api, UINT style, ULONG_PTR hatch, UINT usage)
{
	switch (api)
	{
	case API_PATTERN: return CreatePatternBrush((HBITMAP) hatch);
	case API_DIBPAT: return CreateDIBPatternBrush((HGLOBAL) hatch, usage);
	case API_DIBPATPT: return CreateDIBPatternBrushPt((const void*) hatch, usage);
	default:
	{
		LOGBRUSH lb;
		lb.lbStyle = style;
		lb.lbColor = usage;
		lb.lbHatch = hatch;
		return CreateBrushIndirect(&lb);
	}
	}
}

static void ctl_hook_install(void);

static void pb_store(k95_pbrush* r, HBRUSH h)
{
	r->hbr = h;
	if (r->exact && r->sheet)
	{
		DeleteObject(r->sheet);                   /* the real brush is the whole pattern */
		r->sheet = NULL;
	}
	if (!pb_add(r))
		pb_free(r);
	else if (!r->exact)
		ctl_hook_install();                       /* static controls may get it from WM_CTLCOLORSTATIC */
}

/* CreatePatternBrush / BS_PATTERN; *err: the last error 95's own call left (the caller sets it again: KernelEx's
 * work here must not change it) */
static HBRUSH pb_from_bitmap(int api, HBITMAP bm, DWORD* err)
{
	DIBSECTION ds;
	k95_pbrush r;
	HBRUSH h = real_create(api, BS_PATTERN, (ULONG_PTR) bm, 0);
	int got;
	*err = GetLastError();
	BOOL dib, fits8, thin;
	if (!bm || GetObjectType(bm) != OBJ_BITMAP)
		return h;                                 /* 95's answer */
	ZeroMemory(&ds, sizeof(ds));
	got = GetObjectA(bm, sizeof(ds), &ds);
	dib = got == sizeof(DIBSECTION) && ds.dsBm.bmBits;
	if (!got || ds.dsBm.bmWidth <= 0 || ds.dsBm.bmHeight <= 0)
		return h;
	/* narrower or lower than 8 pixels: 98 fills white (measured with 3x5, 4x4, 8x4, 16x5, 5x16 and 64x3 DDBs, DIB
	 * sections and packed DIBs), and so does 95's own brush of such a DDB (measured: the same six sizes) */
	thin = ds.dsBm.bmWidth < 8 || ds.dsBm.bmHeight < 8;
	if (!dib && (!h || thin || (ds.dsBm.bmWidth <= 8 && ds.dsBm.bmHeight <= 8)))
		return h;                                 /* 95's own brush is the whole pattern (or 95 refused a DDB) */
	if (h && dib)                                 /* not seen on 95 (it refuses DIB sections): keep its brush */
		return h;
	ZeroMemory(&r, sizeof(r));
	r.w = ds.dsBm.bmWidth;
	r.ht = ds.dsBm.bmHeight;
	r.sw = sheet_dim(r.w);
	r.sh = sheet_dim(r.ht);
	if (!px_fit(r.sw, r.sh, 32) || !px_fit(r.w, r.ht, 32))
		return h;                                 /* too large to copy: 95's answer */
	if (!dib)
	{
		r.mono = ds.dsBm.bmBitsPixel == 1 && ds.dsBm.bmPlanes == 1;
		r.sheet = sheet_from_ddb(bm, &ds.dsBm, r.sw, r.sh);
		if (!r.sheet)
			return h;                             /* no copy: 95's brush as it is */
		if (!r.mono && ds.dsBm.bmBitsPixel * ds.dsBm.bmPlanes == 32
				&& sizeof(BITMAPINFOHEADER) + 4 * (DWORD) r.w * r.ht <= PB_PACKED_MAX)
		{
			/* a 32-bit DDB (98's EMF record of a 64x64 32-bit one, 32-bit screen: the whole bitmap as a 32-bit DIB,
			 * measured; 95's own brush of it records its 8x8 corner): the real brush becomes a full-size 32-bit
			 * packed copy when 95 makes it; GetObject still answers BS_PATTERN, colour 0, the program's bitmap.
			 * Monochrome, palette, 16- and 24-bit DDBs keep 95's own brush (98's records of them are not measured:
			 * mono16's EMF record is a monochrome brush there; [mfbrush] uses DDBs of the 32-bit test screen) */
			BITMAPINFO* pk = packed_from_ddb(bm, r.w, r.ht);
			HBRUSH f = full_packed_brush(pk, r.w, r.ht);
			if (f)
			{
				DeleteObject(h);
				h = f;
				r.cropmem = pk;
				r.as_pattern = TRUE;
				r.hatch_ours = (ULONG_PTR) pk;
				r.hatch_app = (ULONG_PTR) bm;
			}
		}
		pb_store(&r, h);
		return h;
	}
	/* a DIB section: its pixels and colours as a packed DIB at its depth (<= 8) or 32 bits */
	int bpp = ds.dsBmih.biBitCount <= 8 ? ds.dsBmih.biBitCount : 32;
	DWORD head = sizeof(BITMAPINFOHEADER) + 256 * sizeof(RGBQUAD);
	BITMAPINFO* bi = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, head + dib_stride(r.w, bpp) * r.ht);
	if (bi)
	{
		HDC scr = GetDC(NULL);
		BYTE* bits = (BYTE*) bi + head;
		bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bi->bmiHeader.biWidth = r.w;
		bi->bmiHeader.biHeight = r.ht;
		bi->bmiHeader.biPlanes = 1;
		bi->bmiHeader.biBitCount = (WORD) bpp;
		GdiFlush();
		if (GetDIBits(scr, bm, 0, r.ht, bits, bi, DIB_RGB_COLORS) == r.ht)
		{
			bi->bmiHeader.biClrUsed = 0;          /* GetDIBits wrote 1 << bpp colours (<= 8 bits) */
			r.sheet = sheet_from_dib(bi, bits, r.sw, r.sh);
		}
		ReleaseDC(NULL, scr);
		HeapFree(GetProcessHeap(), 0, bi);
	}
	/* the real brush: of the whole bitmap when it fits 8x8 or is narrower or lower than 8 (98 SE fills a 3x5 or 16x5
	 * DIB section white, as 95 and 98 fill such a DDB or packed DIB - measured), else of its 8x8 corner. Made by 95
	 * from a 32-bit packed DIB copy: drawn on an 8-bit DIB target 95 then maps it through the target's colour table
	 * as 98 SE maps the DIB section (measured, [dib8brush]: 95's 32- and 24-bit packed 8x8 brushes give 98's
	 * checksums on dib8, while 95's brushes of an 8x8 32-bit DDB or DIB-section copy give other colours). Only when
	 * 95 will not make that brush: a DDB copy (the colours of 95's DDB brushes) */
	fits8 = (r.w <= 8 && r.ht <= 8) || thin;
	if (r.sheet && !fits8 && ds.dsBmih.biBitCount == 32
			&& sizeof(BITMAPINFOHEADER) + 4 * (DWORD) r.w * r.ht <= PB_PACKED_MAX)
	{
		/* a 32-bit DIB section: the whole pattern, where 95 makes that brush (full_packed_brush) */
		BITMAPINFO* pk = packed_from_sheet(r.sheet, r.sw, r.sh, r.w, r.ht);
		dibsec_record_header(pk);
		if ((h = full_packed_brush(pk, r.w, r.ht)) != NULL)
		{
			r.cropmem = pk;
			r.as_pattern = TRUE;
		}
	}
	else if (r.sheet && !fits8 && (ds.dsBmih.biBitCount == 24 || ds.dsBmih.biBitCount == 8))
	{
		/* 24- and 8-bit DIB sections: 98 SE records the whole bitmap at its own depth (k98brush [mfbrush], 64x64:
		 * EMR_CREATEDIBPATTERNBRUSHPT 64x64/24 bmi 40 and 64x64/8 bmi 1064, WMF dibpattern style 5 at the same depth),
		 * so the real brush is a full-size packed copy at that depth where 95 makes it. 1-, 4- and 16-bit ones are
		 * not measured: the 8x8 corner below */
		BITMAPINFO* pk = packed_from_dibsec(bm, r.w, r.ht, ds.dsBmih.biBitCount);
		dibsec_record_header(pk);
		if ((h = full_packed_brush(pk, r.w, r.ht)) != NULL)
		{
			r.cropmem = pk;
			r.as_pattern = TRUE;
		}
	}
	if (r.sheet && !h)
	{
		BITMAPINFO* pk = packed_from_sheet(r.sheet, r.sw, r.sh, fits8 ? r.w : 8, fits8 ? r.ht : 8);
		if (pk)
		{
			h = CreateDIBPatternBrushPt(pk, DIB_RGB_COLORS);
			if (h)
			{
				r.cropmem = pk;
				r.as_pattern = TRUE;
			}
			else
				HeapFree(GetProcessHeap(), 0, pk);
		}
		if (!h && (r.crop = crop_from_sheet(r.sheet, fits8 ? r.w : 8, fits8 ? r.ht : 8)) != NULL)
			h = real_create(api, BS_PATTERN, (ULONG_PTR) r.crop, 0);
	}
	if (!h)
	{
		pb_free(&r);
		return NULL;                              /* 95's answer: NULL */
	}
	r.hatch_ours = r.as_pattern ? (ULONG_PTR) r.cropmem : (ULONG_PTR) r.crop;
	r.hatch_app = (ULONG_PTR) bm;
	r.exact = fits8;                              /* the real brush is all there is to it */
	pb_store(&r, h);
	return h;
}

/* CreateDIBPatternBrush(Pt) / BS_DIBPATTERN(PT): bi is the packed DIB (locked when it came as an HGLOBAL), u the
 * colour use (DIB_RGB_COLORS / DIB_PAL_COLORS), usage what the program passed, *err as for pb_from_bitmap */
static HBRUSH pb_from_dib(int api, UINT style, ULONG_PTR hatch, const BITMAPINFO* bi, UINT u, UINT usage, DWORD* err)
{
	k95_pbrush r;
	DWORD head, total;
	BOOL thin;
	HBRUSH h = real_create(api, style, hatch, usage);
	*err = GetLastError();
	if (!bi || !dib_layout(bi, u, &head, &total))
		return h;                                 /* 95's answer */
	ZeroMemory(&r, sizeof(r));
	r.w = bi->bmiHeader.biWidth;
	r.ht = bi->bmiHeader.biHeight < 0 ? -bi->bmiHeader.biHeight : bi->bmiHeader.biHeight;
	thin = r.w < 8 || r.ht < 8;
	if ((r.w <= 8 && r.ht <= 8) || (thin && h))
		return h;                                 /* 95's own brush is the whole pattern (narrower or lower than 8:
	                                               * white, on 95 as on 98 - measured) */
	r.sw = sheet_dim(r.w);
	r.sh = sheet_dim(r.ht);
	if (!px_fit(r.sw, r.sh, 32))
		return h;                                 /* too large to copy: 95's answer */
	if (!h)
	{
		/* 95 refused it (too large for 16-bit GDI): the real brush from the 8x8 top-left corner (narrower or lower
		 * than 8: its first 8 columns / rows at most, which 95 fills white as 98 fills the whole one) */
		int cw = r.w < 8 ? r.w : 8, ch = r.ht < 8 ? r.ht : 8;
		DWORD csz = head + dib_stride(cw, bi->bmiHeader.biBitCount) * ch;
		BYTE* c;
		if (style == BS_DIBPATTERN)
		{
			r.cropglobal = TRUE;
			r.cropmem = GlobalAlloc(GMEM_MOVEABLE, csz);
			c = r.cropmem ? (BYTE*) GlobalLock((HGLOBAL) r.cropmem) : NULL;
		}
		else
			c = (BYTE*) (r.cropmem = HeapAlloc(GetProcessHeap(), 0, csz));
		if (!c)
		{
			pb_free(&r);
			return NULL;
		}
		dib_crop(bi, head, c, cw, ch);
		if (r.cropglobal)
			GlobalUnlock((HGLOBAL) r.cropmem);
		h = real_create(api, style, (ULONG_PTR) r.cropmem, usage);
		if (!h)
		{
			pb_free(&r);
			return NULL;
		}
		r.hatch_ours = (ULONG_PTR) r.cropmem;
		r.hatch_app = hatch;
		if (thin)
		{
			r.exact = TRUE;                       /* 95's brush is all there is: white, as 98 */
			pb_store(&r, h);
			return h;
		}
	}
	if (u == DIB_PAL_COLORS)
	{
		/* palette indices: the pattern is drawn against the target DC's palette at each fill */
		r.pal = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), 0, total);
		if (r.pal)
		{
			memcpy(r.pal, bi, total);
			r.palbits = (const BYTE*) r.pal + head;
		}
	}
	else
		r.sheet = sheet_from_dib(bi, (const BYTE*) bi + head, r.sw, r.sh);
	if (!r.sheet && !r.pal)
		r.exact = TRUE;                           /* no copy (out of memory): 95's brush as it is */
	pb_store(&r, h);
	return h;
}

K95API("GDI32", HBRUSH, CreatePatternBrush, 4, (HBITMAP hbm))
{
	DWORD e;
	HBRUSH h = pb_from_bitmap(API_PATTERN, hbm, &e);
	SetLastError(e);
	return h;
}

/* the packed DIB of an HGLOBAL, or NULL (not a valid global block) */
static const BITMAPINFO* global_dib(HGLOBAL g)
{
	return g && GlobalSize(g) >= sizeof(BITMAPINFOHEADER) ? (const BITMAPINFO*) GlobalLock(g) : NULL;
}

K95API("GDI32", HBRUSH, CreateDIBPatternBrush, 8, (HGLOBAL hglbDIBPacked, UINT fuColorSpec))
{
	DWORD e = GetLastError();
	const BITMAPINFO* bi = global_dib(hglbDIBPacked);
	HBRUSH h;
	SetLastError(e);
	h = pb_from_dib(API_DIBPAT, BS_DIBPATTERN, (ULONG_PTR) hglbDIBPacked, bi, fuColorSpec, fuColorSpec, &e);
	if (bi)
		GlobalUnlock(hglbDIBPacked);
	SetLastError(e);
	return h;
}

K95API("GDI32", HBRUSH, CreateDIBPatternBrushPt, 8, (const void* lpPackedDIB, UINT iUsage))
{
	DWORD e;
	HBRUSH h = pb_from_dib(API_DIBPATPT, BS_DIBPATTERNPT, (ULONG_PTR) lpPackedDIB, (const BITMAPINFO*) lpPackedDIB,
		iUsage, iUsage, &e);
	SetLastError(e);
	return h;
}

K95API("GDI32", HBRUSH, CreateBrushIndirect, 4, (const LOGBRUSH* lplb))
{
	DWORD e = GetLastError();
	HBRUSH h;
	if (!lplb || IsBadReadPtr(lplb, sizeof(LOGBRUSH)))
	{
		/* NULL and unreadable pointers (0x10): 98 SE makes a brush, last error unchanged; 95 answers NULL. 98's
		 * LOGBRUSH of it is colour 0, hatch 0 and a style that is not stable (0x1000 in one run of the probe, 0 in
		 * the next: whatever was in memory); it draws black (PatBlt, measured on 98 and on 95 with style 0x1000).
		 * Here: a black solid brush from 95 (style BS_SOLID, as 98's last run, and black) */
		LOGBRUSH z;
		z.lbStyle = BS_SOLID;
		z.lbColor = 0;
		z.lbHatch = 0;
		h = CreateBrushIndirect(&z);
		SetLastError(e);
		return h;
	}
	switch (lplb->lbStyle)
	{
	case BS_PATTERN:
		h = pb_from_bitmap(API_INDIRECT, (HBITMAP) lplb->lbHatch, &e);
		break;
	case BS_DIBPATTERN:
	{
		const BITMAPINFO* bi;
		if (LOWORD(lplb->lbColor) > DIB_PAL_COLORS)
			return NULL;                          /* 98 SE: NULL, last error unchanged (measured with 2; 95 made one) */
		bi = global_dib((HGLOBAL) lplb->lbHatch);
		SetLastError(e);
		h = pb_from_dib(API_INDIRECT, BS_DIBPATTERN, lplb->lbHatch, bi, LOWORD(lplb->lbColor), lplb->lbColor, &e);
		if (bi)
			GlobalUnlock((HGLOBAL) lplb->lbHatch);
		break;
	}
	case BS_DIBPATTERNPT:
		if (LOWORD(lplb->lbColor) > DIB_PAL_COLORS)
			return NULL;                          /* 98 SE: NULL, last error unchanged (measured with usage 2) */
		h = pb_from_dib(API_INDIRECT, BS_DIBPATTERNPT, lplb->lbHatch, (const BITMAPINFO*) lplb->lbHatch,
			LOWORD(lplb->lbColor), lplb->lbColor, &e);
		break;
	default:
		return CreateBrushIndirect(lplb);
	}
	SetLastError(e);
	return h;
}

/* GetObject of a brush made from an 8x8 copy names the program's bitmap or DIB, not the copy; a DIB section's brush
 * (95: a DIB pattern brush) answers BS_PATTERN, colour 0, the program's bitmap, as 98 SE (measured: style 3, colour
 * 0, lbHatch the DIB section) - as many of the three fields as 95 wrote (a 4-byte buffer: the style only) */
K95API("GDI32", int, GetObjectA, 12, (HGDIOBJ h, int c, LPVOID pv))
{
	int r = GetObjectA(h, c, pv);
	DWORD e = GetLastError();
	k95_pbrush* b;
	if (r >= (int) sizeof(DWORD) && pv && (b = pb_lock((HBRUSH) h)) != NULL)
	{
		LOGBRUSH* lb = (LOGBRUSH*) pv;
		if (b->as_pattern)
		{
			lb->lbStyle = BS_PATTERN;
			if (r >= 2 * (int) sizeof(DWORD))
				lb->lbColor = 0;
			if (r >= (int) sizeof(LOGBRUSH))
				lb->lbHatch = b->hatch_app;
		}
		else if (r >= (int) sizeof(LOGBRUSH) && b->hatch_ours && lb->lbHatch == b->hatch_ours)
			lb->lbHatch = b->hatch_app;
		pb_unlock();
		SetLastError(e);
	}
	return r;
}

/********************************* filling *********************************/

static BOOL pb_any(void)
{
	k95_pbtab* t = pb_table(FALSE);
	return t && t->n;
}

/* does a ROP3 function use the pattern, the source? */
static BOOL uses_pattern(BYTE f)
{
	return ((f >> 4) & 0x0f) != (f & 0x0f);
}

static BOOL uses_source(BYTE f)
{
	return ((f >> 2) & 0x33) != (f & 0x33);
}

/* the BitBlt ROP that does with the source what f (a function of pattern and destination) does with the pattern */
static DWORD sd_rop(BYTE f)
{
	static const DWORD sd[16] =
	{
		0x00000042, 0x001100A6, 0x00220326, 0x00330008, 0x00440328, 0x00550009, 0x00660046, 0x007700E6,
		0x008800C6, 0x00990066, 0x00AA0029, 0x00BB0226, 0x00CC0020, 0x00DD0228, 0x00EE0086, 0x00FF0062
	};
	BYTE g = 0;
	int i;
	for (i = 0 ; i < 8 ; i++)
	{
		int s = (i >> 1) & 1, d = i & 1;
		g |= ((f >> ((s << 2) | d)) & 1) << i;
	}
	return sd[g & 15];
}

/* DCs filled here: the display's and memory DCs (metafiles and printers keep 95's brush) */
static BOOL dc_ok(HDC dc)
{
	DWORD t = GetObjectType(dc);
	return t == OBJ_MEMDC || (t == OBJ_DC && GetDeviceCaps(dc, TECHNOLOGY) == DT_RASDISPLAY);
}

static int floor_div(int a, int b)
{
	return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static void dev_rect(HDC dc, int l, int t, int r, int b, RECT* d)
{
	POINT p[2];
	p[0].x = l; p[0].y = t; p[1].x = r; p[1].y = b;
	LPtoDP(dc, p, 2);
	d->left = p[0].x < p[1].x ? p[0].x : p[1].x;
	d->right = p[0].x < p[1].x ? p[1].x : p[0].x;
	d->top = p[0].y < p[1].y ? p[0].y : p[1].y;
	d->bottom = p[0].y < p[1].y ? p[1].y : p[0].y;
}

/* device units in dc's own coordinates for a while: SaveDC first */
static void dc_device_units(HDC dc)
{
	SetMapMode(dc, MM_TEXT);
	SetWindowOrgEx(dc, 0, 0, NULL);
	SetViewportOrgEx(dc, 0, 0, NULL);
}

/* tile the brush's pattern into rgn (device units; changed: clipped) of dc with the ROP3 function f */
static BOOL fill_region(HDC dc, HRGN rgn, k95_pbrush* b, BYTE f)
{
	DWORD rop = sd_rop(f);
	HRGN clip = CreateRectRgn(0, 0, 0, 0);
	RECT box;
	POINT org;
	HDC sdc;
	HBITMAP tmp = NULL;
	HGDIOBJ osel;
	HPALETTE opal = NULL;
	int sw = b->sw, sh = b->sh, x, y, x0, y0, sd;
	if (!clip)
		return FALSE;
	if (GetClipRgn(dc, clip) == 1)
		CombineRgn(rgn, rgn, clip, RGN_AND);
	DeleteObject(clip);
	switch (GetRgnBox(rgn, &box))
	{
	case ERROR: return FALSE;
	case NULLREGION: return TRUE;
	}
	if (!GetBrushOrgEx(dc, &org))
		org.x = org.y = 0;
	sdc = CreateCompatibleDC(dc);
	if (!sdc)
		return FALSE;
	if (b->pal)
	{
		/* DIB_PAL_COLORS: one tile, its indices into the target DC's palette */
		HDC scr = GetDC(NULL);
		sw = b->w;
		sh = b->ht;
		tmp = CreateCompatibleBitmap(scr, sw, sh);
		ReleaseDC(NULL, scr);
		if (!tmp)
		{
			DeleteDC(sdc);
			return FALSE;
		}
		osel = SelectObject(sdc, tmp);
		opal = SelectPalette(sdc, (HPALETTE) GetCurrentObject(dc, OBJ_PAL), TRUE);
		RealizePalette(sdc);
		StretchDIBits(sdc, 0, 0, sw, sh, 0, 0, sw, sh, b->palbits, b->pal, DIB_PAL_COLORS, SRCCOPY);
	}
	else
		osel = SelectObject(sdc, b->sheet);
	if (!osel)
	{
		DeleteDC(sdc);
		if (tmp)
			DeleteObject(tmp);
		return FALSE;                             /* 95's own fill */
	}
	x0 = org.x + floor_div(box.left - org.x, b->w) * b->w;
	y0 = org.y + floor_div(box.top - org.y, b->ht) * b->ht;
	sd = SaveDC(dc);
	if (sd)                                       /* never leave the program's DC in device units */
	{
		dc_device_units(dc);
		SelectClipRgn(dc, rgn);
		for (y = y0 ; y < box.bottom ; y += sh)
			for (x = x0 ; x < box.right ; x += sw)
				BitBlt(dc, x, y, sw, sh, sdc, 0, 0, rop);
		RestoreDC(dc, sd);
	}
	if (opal)
		SelectPalette(sdc, opal, TRUE);
	SelectObject(sdc, osel);
	DeleteDC(sdc);
	if (tmp)
		DeleteObject(tmp);
	return sd != 0;
}

/* the 1 bits (white) of a monochrome bitmap - or the 0 bits when !white - as a region at (ox, oy) */
static HRGN mask_region(HBITMAP mb, int bw, int bh, int ox, int oy, BOOL white)
{
	struct { BITMAPINFOHEADER h; RGBQUAD c[2]; } bi;
	int stride = dib_stride(bw, 1), x, y, n = 0, max = 256, prev = -1, pn = 0;
	BYTE* buf = (BYTE*) HeapAlloc(GetProcessHeap(), 0, stride * bh);
	RGNDATA* rd = (RGNDATA*) HeapAlloc(GetProcessHeap(), 0, sizeof(RGNDATAHEADER) + max * sizeof(RECT));
	HRGN r = NULL;
	HDC scr;
	BYTE on;
	if (!buf || !rd)
		goto out;
	ZeroMemory(&bi, sizeof(bi));
	bi.h.biSize = sizeof(BITMAPINFOHEADER);
	bi.h.biWidth = bw;
	bi.h.biHeight = bh;
	bi.h.biPlanes = 1;
	bi.h.biBitCount = 1;
	scr = GetDC(NULL);
	y = GetDIBits(scr, mb, 0, bh, buf, (BITMAPINFO*) &bi, DIB_RGB_COLORS);
	ReleaseDC(NULL, scr);
	if (y != bh)
		goto out;
	on = (BYTE) ((bi.c[1].rgbRed != 0) == (white != 0));    /* the bit value wanted */
	for (y = 0 ; y < bh ; y++)
	{
		const BYTE* row = buf + (bh - 1 - y) * stride;
		int first = n;
		x = 0;
		while (x < bw)
		{
			int s;
			while (x < bw && ((row[x >> 3] >> (7 - (x & 7))) & 1) != on)
				x++;
			if (x >= bw)
				break;
			s = x;
			while (x < bw && ((row[x >> 3] >> (7 - (x & 7))) & 1) == on)
				x++;
			if (n == max)
			{
				RGNDATA* nr = (RGNDATA*) HeapReAlloc(GetProcessHeap(), 0, rd, sizeof(RGNDATAHEADER) + 2 * max * sizeof(RECT));
				if (!nr)
					goto out;
				rd = nr;
				max *= 2;
			}
			RECT* rc = (RECT*) rd->Buffer + n++;
			rc->left = ox + s;
			rc->right = ox + x;
			rc->top = oy + y;
			rc->bottom = oy + y + 1;
		}
		/* a row like the one above makes the band above one row taller */
		if (prev >= 0 && n - first == pn && pn)
		{
			RECT* a = (RECT*) rd->Buffer + prev;
			RECT* c = (RECT*) rd->Buffer + first;
			int i;
			for (i = 0 ; i < pn ; i++)
				if (a[i].left != c[i].left || a[i].right != c[i].right || a[i].bottom != c[i].top)
					break;
			if (i == pn)
			{
				for (i = 0 ; i < pn ; i++)
					a[i].bottom++;
				n = first;
				continue;
			}
		}
		prev = first;
		pn = n - first;
	}
	rd->rdh.dwSize = sizeof(RGNDATAHEADER);
	rd->rdh.iType = RDH_RECTANGLES;
	rd->rdh.nCount = n;
	rd->rdh.nRgnSize = n * sizeof(RECT);
	rd->rdh.rcBound.left = ox;
	rd->rdh.rcBound.top = oy;
	rd->rdh.rcBound.right = ox + bw;
	rd->rdh.rcBound.bottom = oy + bh;
	if (!n)
		r = CreateRectRgn(0, 0, 0, 0);
	else if ((r = ExtCreateRegion(NULL, sizeof(RGNDATAHEADER) + n * sizeof(RECT), rd)) == NULL)
	{
		/* 95 could not take them in one go: one rectangle at a time */
		int i;
		HRGN t;
		r = CreateRectRgn(0, 0, 0, 0);
		for (i = 0 ; r && i < n ; i++)
		{
			const RECT* rc = (const RECT*) rd->Buffer + i;
			if ((t = CreateRectRgnIndirect(rc)) == NULL || CombineRgn(r, r, t, RGN_OR) == ERROR)
			{
				DeleteObject(r);
				r = NULL;
			}
			if (t)
				DeleteObject(t);
		}
	}
out:
	if (buf)
		HeapFree(GetProcessHeap(), 0, buf);
	if (rd)
		HeapFree(GetProcessHeap(), 0, rd);
	return r;
}

/* the device box masks cover: dc's clip box with a margin; FALSE when empty or too large */
static BOOL mask_box(HDC dc, RECT* box)
{
	RECT lr;
	int t = GetClipBox(dc, &lr);
	if (t == ERROR || t == NULLREGION)
		return FALSE;
	dev_rect(dc, lr.left, lr.top, lr.right, lr.bottom, box);
	InflateRect(box, 2, 2);
	return box->right > box->left && box->bottom > box->top
		&& box->right - box->left <= PB_MASK_MAX / (box->bottom - box->top);
}

/* dst draws in dc's logical units, its device (0,0) being dc's (dx,dy) */
static void copy_transform(HDC dc, HDC dst, int dx, int dy)
{
	int mm = GetMapMode(dc);
	SIZE e;
	POINT o;
	SetMapMode(dst, mm);
	if (mm == MM_ISOTROPIC || mm == MM_ANISOTROPIC)
	{
		GetWindowExtEx(dc, &e);
		SetWindowExtEx(dst, e.cx, e.cy, NULL);
		GetViewportExtEx(dc, &e);
		SetViewportExtEx(dst, e.cx, e.cy, NULL);
	}
	GetWindowOrgEx(dc, &o);
	SetWindowOrgEx(dst, o.x, o.y, NULL);
	GetViewportOrgEx(dc, &o);
	SetViewportOrgEx(dst, o.x - dx, o.y - dy, NULL);
}

/* the area 95's own FillRect / PatBlt cover for a rectangle given right to left or bottom to top */
enum { SH_FILLRECT, SH_PATBLT };

typedef struct
{
	int kind;
	int v[4];
} k95_shape;

static BOOL shape_draw(HDC dc, const k95_shape* s)
{
	const int* v = s->v;
	if (s->kind == SH_FILLRECT)
	{
		RECT r;
		SetRect(&r, v[0], v[1], v[2], v[3]);
		return FillRect(dc, &r, (HBRUSH) GetCurrentObject(dc, OBJ_BRUSH));
	}
	return PatBlt(dc, v[0], v[1], v[2], v[3], PATCOPY);
}

/* the pixels 95 fills when it draws s on dc, as a region in device units; NULL when it cannot be worked out */
static HRGN shape_region(HDC dc, const k95_shape* s)
{
	RECT box;
	HDC m;
	HBITMAP mb;
	HGDIOBJ ob, obr;
	HRGN r = NULL;
	int bw, bh;
	if (!mask_box(dc, &box))
		return NULL;
	bw = box.right - box.left;
	bh = box.bottom - box.top;
	m = CreateCompatibleDC(NULL);
	mb = m ? CreateBitmap(bw, bh, 1, 1, NULL) : NULL;
	if (!mb)
	{
		if (m)
			DeleteDC(m);
		return NULL;
	}
	ob = SelectObject(m, mb);
	PatBlt(m, 0, 0, bw, bh, BLACKNESS);
	copy_transform(dc, m, box.left, box.top);
	obr = SelectObject(m, GetStockObject(WHITE_BRUSH));
	BOOL ok = shape_draw(m, s);
	SelectObject(m, obr);
	SelectObject(m, ob);
	if (ok)
		r = mask_region(mb, bw, bh, box.left, box.top, TRUE);
	DeleteObject(mb);
	DeleteDC(m);
	return r;
}

/* the brush selected into dc when it is a pattern brush drawn here (table locked: pb_unlock), else NULL */
static k95_pbrush* dc_brush(HDC dc, HBRUSH hbr)
{
	k95_pbrush* b;
	if (!pb_any())
		return NULL;
	if (!hbr)
		hbr = (HBRUSH) GetCurrentObject(dc, OBJ_BRUSH);
	if ((ULONG_PTR) hbr < 0x100 || (b = pb_lock(hbr)) == NULL)
		return NULL;
	if (!b->exact && dc_ok(dc))
		return b;
	pb_unlock();
	return NULL;
}

/* a rectangle (logical units, any corner order) of dc with the pattern and ROP3 function f */
static BOOL fill_lrect(HDC dc, k95_pbrush* b, int l, int t, int r, int bt, BYTE f)
{
	RECT d;
	HRGN rgn;
	BOOL ok;
	dev_rect(dc, l, t, r, bt, &d);
	if ((rgn = CreateRectRgnIndirect(&d)) == NULL)
		return FALSE;
	ok = fill_region(dc, rgn, b, f);
	DeleteObject(rgn);
	return ok;
}

/* a rectangle given right to left or bottom to top: the area 95's own FillRect / PatBlt covers (kind) */
static BOOL fill_mrect(HDC dc, k95_pbrush* b, int kind, int l, int t, int r, int bt, BYTE f)
{
	k95_shape s;
	HRGN rgn;
	BOOL ok = FALSE;
	ZeroMemory(&s, sizeof(s));
	s.kind = kind;
	s.v[0] = l; s.v[1] = t; s.v[2] = r; s.v[3] = bt;
	if ((rgn = shape_region(dc, &s)) != NULL)
	{
		ok = fill_region(dc, rgn, b, f);
		DeleteObject(rgn);
	}
	return ok;
}

K95API("USER32", int, FillRect, 12, (HDC hdc, const RECT* lprc, HBRUSH hbr))
{
	k95_pbrush* b;
	DWORD e = GetLastError();
	if (!lprc || IsBadReadPtr(lprc, sizeof(RECT)))
	{
		/* no rectangle or an unreadable one: 98 SE answers nonzero (measured with a memory DC: NULL and a stock,
		 * pattern or NULL brush, 0x10 and a stock brush; last error unchanged; nothing drawn for NULL - measured -
		 * and for 0x10 there is nothing to draw), 95 answers 0; a NULL DC: 0 on both */
		DWORD t = GetObjectType(hdc);
		if (t == OBJ_DC || t == OBJ_MEMDC || t == OBJ_METADC || t == OBJ_ENHMETADC)
		{
			SetLastError(e);
			return 1;
		}
	}
	/* hbr NULL: 95's FillRect (dc_brush would take the DC's brush); a COLOR_* + 1 value is never a pattern brush */
	if ((ULONG_PTR) hbr >= 0x100 && pb_any() && lprc && (b = dc_brush(hdc, hbr)) != NULL)
	{
		BOOL ok = FALSE;
		if (!IsBadReadPtr(lprc, sizeof(RECT)) && lprc->right != lprc->left && lprc->bottom != lprc->top)
			ok = lprc->right > lprc->left && lprc->bottom > lprc->top
				? fill_lrect(hdc, b, lprc->left, lprc->top, lprc->right, lprc->bottom, 0xF0)
				: fill_mrect(hdc, b, SH_FILLRECT, lprc->left, lprc->top, lprc->right, lprc->bottom, 0xF0);
		pb_unlock();
		SetLastError(e);
		if (ok)
			return 1;
	}
	return FillRect(hdc, lprc, hbr);
}

K95API("GDI32", BOOL, PatBlt, 24, (HDC hdc, int x, int y, int w, int h, DWORD rop))
{
	BYTE f = (BYTE) (rop >> 16);
	k95_pbrush* b;
	DWORD e = GetLastError();
	if (pb_any() && w && h && uses_pattern(f) && !uses_source(f) && (b = dc_brush(hdc, NULL)) != NULL)
	{
		BOOL ok = w > 0 && h > 0 ? fill_lrect(hdc, b, x, y, x + w, y + h, f) : fill_mrect(hdc, b, SH_PATBLT, x, y, w, h, f);
		pb_unlock();
		SetLastError(e);
		if (ok)
			return TRUE;
	}
	return PatBlt(hdc, x, y, w, h, rop);
}

/* DefWindowProcA/W, WM_ERASEBKGND: a class background that is a pattern brush drawn here is filled like FillRect
 * fills the client rectangle; TRUE when done (the answer is then 1) */
extern "C" BOOL k95_erase_bkgnd(HWND hwnd, HDC dc)
{
	HBRUSH hbr;
	RECT rc;
	k95_pbrush* b;
	BOOL ok;
	if (!pb_any() || !dc)
		return FALSE;
	hbr = (HBRUSH) GetClassLongA(hwnd, GCL_HBRBACKGROUND);
	if (!hbr)
		return FALSE;                             /* no class brush (dc_brush would take the DC's own) */
	if (!GetClientRect(hwnd, &rc) || rc.right <= rc.left || rc.bottom <= rc.top || (b = dc_brush(dc, hbr)) == NULL)
		return FALSE;
	ok = fill_lrect(dc, b, rc.left, rc.top, rc.right, rc.bottom, 0xF0);
	pb_unlock();
	return ok;
}

/********************************* static controls *********************************/

/* WM_CTLCOLORSTATIC (measured, verify/k98brush.c [window] and [window2]: an SS_LEFT static control at 20,20 of a
 * popup window whose procedure answers WM_CTLCOLORSTATIC with the pattern brush): 98 SE fills the whole control with
 * the whole pattern, tiled from the parent's client origin (best whole-pattern offset 20,20: all 60000 pixels, for a
 * 64x64 DDB and a 37x29 8-bit packed DIB; the 753x489 DIB section shows the whole pattern too - no 8x8 tile, many
 * colours). 95 fills it inside 16-bit USER with the real brush (8x8 tile at offset 4,4: aligned to the parent's
 * client origin as well). For programs on 95 KernelEx now does that fill itself, without touching USER:
 *  - a parent window that sends - through the static control - WM_CTLCOLORSTATIC is subclassed (once, its own
 *    procedure chained; removed at WM_NCDESTROY). When its procedure answers with one of the pattern brushes here,
 *    for a "Static" control of a text style (SS_LEFT, SS_CENTER, SS_RIGHT, SS_LEFTNOWORDWRAP) and a display DC that maps the control's client area (the control's
 *    paint DC; not a DC a program sends the message with itself), the control's client rectangle is filled
 *    with the whole pattern as FillRect fills it (the parent's client origin as the brush origin), and USER gets the
 *    stock NULL_BRUSH instead, so its own fill draws nothing; the text is drawn by USER afterwards as before (with
 *    the DC's background mode and colours the procedure set). Any other answer, control or style: unchanged.
 *  - Parents are found two ways, only while this process has such a brush: a static control created with
 *    CreateWindowExA/W (k95_user32.c, User32/thuni_layer.c) gets its parent subclassed at once; for others (dialog
 *    templates) a WH_CALLWNDPROC hook of each thread that made such a brush sees the first WM_CTLCOLORSTATIC and
 *    subclasses then, and the control is invalidated so that it is painted again through the subclass.
 * Measured on 98 SE with k98brush [window3] (64x64 DDB brush): SS_CENTER, SS_RIGHT and SS_LEFTNOWORDWRAP controls
 * are filled as SS_LEFT ones; SS_SIMPLE is not filled with the brush (white, on 95 too); a control inside a child
 * window (at 20,20 of a child at 30,10) is filled with the pattern tiled from that child's client origin (best
 * offset 20,20), so any parent window - top-level or child - is subclassed and is the origin; a dialog and a repaint
 * after SetWindowText go through the subclass as well. Other static types (icons, bitmaps, frames, ...): not
 * measured, 95's own fill. */
static const char ctl_prop[] = "KernelEx95.CtlBrush";

static BOOL ctl_static(HWND ctl)
{
	char cls[16];
	DWORD t;
	if (!ctl || !GetClassNameA(ctl, cls, sizeof(cls)) || lstrcmpiA(cls, "Static"))
		return FALSE;
	/* the text styles 98 SE fills with the whole pattern (k98brush [window3]); SS_SIMPLE is not filled with the
	 * brush on 98 or 95 (white there), other types (icons, frames, ...) are not measured: 95's own fill */
	t = GetWindowLongA(ctl, GWL_STYLE) & SS_TYPEMASK;
	return t == SS_LEFT || t == SS_CENTER || t == SS_RIGHT || t == SS_LEFTNOWORDWRAP;
}

/* the control's client area of dc (the control's DC from WM_CTLCOLORSTATIC) with brush hbr's whole pattern, tiled
 * from parent's client origin; FALSE when hbr is not a pattern brush drawn here (nothing done) */
static BOOL ctl_fill(HWND parent, HWND ctl, HDC dc, HBRUSH hbr)
{
	k95_pbrush* b;
	RECT rc;
	POINT pc = { 0, 0 }, dco, old;
	POINT p[2], q[2];
	BOOL ok;
	if (!pb_any() || (ULONG_PTR) hbr < 0x100 || !GetClientRect(ctl, &rc) || rc.right <= rc.left || rc.bottom <= rc.top
			|| !ClientToScreen(parent, &pc) || !GetDCOrgEx(dc, &dco))
		return FALSE;
	/* only a DC whose logical units are the control's client coordinates (USER's paint DC of the control, measured
	 * case): a program may send WM_CTLCOLORSTATIC itself with another DC (its own window's, a memory DC) to get the
	 * brush - then nothing is filled here and its answer goes back unchanged */
	p[0].x = rc.left; p[0].y = rc.top; p[1].x = rc.right; p[1].y = rc.bottom;
	q[0] = p[0]; q[1] = p[1];
	if (!LPtoDP(dc, p, 2) || !ClientToScreen(ctl, &q[0]) || !ClientToScreen(ctl, &q[1])
			|| p[0].x + dco.x != q[0].x || p[0].y + dco.y != q[0].y || p[1].x + dco.x != q[1].x || p[1].y + dco.y != q[1].y
			|| (b = dc_brush(dc, hbr)) == NULL)
		return FALSE;
	if (!SetBrushOrgEx(dc, pc.x - dco.x, pc.y - dco.y, &old))
	{
		pb_unlock();
		return FALSE;
	}
	ok = fill_lrect(dc, b, rc.left, rc.top, rc.right, rc.bottom, 0xF0);
	SetBrushOrgEx(dc, old.x, old.y, NULL);
	pb_unlock();
	return ok;
}

static LRESULT CALLBACK ctl_parent_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
	WNDPROC old = (WNDPROC) GetPropA(w, ctl_prop);
	LRESULT r;
	if (!old)
		return DefWindowProcA(w, m, wp, lp);       /* not reached: the property is set before the procedure */
	if (m == WM_NCDESTROY)
	{
		RemovePropA(w, ctl_prop);
		if ((WNDPROC) GetWindowLongA(w, GWL_WNDPROC) == ctl_parent_proc)
			SetWindowLongA(w, GWL_WNDPROC, (LONG) old);
		return CallWindowProcA(old, w, m, wp, lp);
	}
	r = CallWindowProcA(old, w, m, wp, lp);
	if (m == WM_CTLCOLORSTATIC && r && wp && ctl_static((HWND) lp))
	{
		DWORD e = GetLastError();
		if (ctl_fill(w, (HWND) lp, (HDC) wp, (HBRUSH) r))
			r = (LRESULT) GetStockObject(NULL_BRUSH);
		SetLastError(e);
	}
	return r;
}

/* subclass the parent of static control ctl (a window of this thread); TRUE when it is subclassed now */
static BOOL ctl_subclass_parent(HWND ctl)
{
	HWND parent = GetParent(ctl);
	WNDPROC old;
	if (!parent || GetWindowThreadProcessId(parent, NULL) != GetCurrentThreadId() || GetPropA(parent, ctl_prop))
		return FALSE;
	old = (WNDPROC) GetWindowLongA(parent, GWL_WNDPROC);
	if (!old || old == ctl_parent_proc || !SetPropA(parent, ctl_prop, (HANDLE) old))
		return FALSE;
	if (!SetWindowLongA(parent, GWL_WNDPROC, (LONG) ctl_parent_proc))
	{
		RemovePropA(parent, ctl_prop);
		return FALSE;
	}
	return TRUE;
}

/* CreateWindowExA/W created h for a program (Windows 95 only) */
extern "C" void k95_static_created(HWND h)
{
	DWORD e;
	if (!h || !pb_any())
		return;
	e = GetLastError();
	if ((GetWindowLongA(h, GWL_STYLE) & WS_CHILD) && ctl_static(h))
		ctl_subclass_parent(h);
	SetLastError(e);
}

static LRESULT CALLBACK ctl_hook(int code, WPARAM wp, LPARAM lp)
{
	k95_pbtab* t = pb_table(FALSE);
	DWORD tid = GetCurrentThreadId();
	HHOOK me = NULL;
	int i;
	if (t)
		for (i = 0 ; i < PB_HOOKS ; i++)
			if (t->hk[i].tid == tid)
				me = t->hk[i].h;
	if (code == HC_ACTION && t && t->n)
	{
		const CWPSTRUCT* c = (const CWPSTRUCT*) lp;
		if (c->message == WM_CTLCOLORSTATIC && c->lParam && !GetPropA(c->hwnd, ctl_prop))
		{
			DWORD e = GetLastError();
			HWND ctl = (HWND) c->lParam;
			if (GetParent(ctl) == c->hwnd && ctl_static(ctl) && ctl_subclass_parent(ctl))
				InvalidateRect(ctl, NULL, TRUE);  /* this message may already be on its way to the old procedure */
			SetLastError(e);
		}
	}
	return CallNextHookEx(me, code, wp, lp);
}

/* the hook for the calling thread, once (a thread's hook ends with the thread; its slot stays taken) */
static void ctl_hook_install(void)
{
	k95_pbtab* t = pb_table(FALSE);
	DWORD tid = GetCurrentThreadId(), e;
	int i, free_slot = -1;
	if (!t)
		return;
	e = GetLastError();
	EnterCriticalSection(&t->cs);
	for (i = 0 ; i < PB_HOOKS ; i++)
	{
		if (t->hk[i].tid == tid)
			break;
		if (!t->hk[i].tid && free_slot < 0)
			free_slot = i;
	}
	if (i == PB_HOOKS && free_slot >= 0)
	{
		HHOOK h = SetWindowsHookExA(WH_CALLWNDPROC, ctl_hook, NULL, tid);
		if (h)
		{
			t->hk[free_slot].h = h;
			t->hk[free_slot].tid = tid;
		}
	}
	LeaveCriticalSection(&t->cs);
	SetLastError(e);
}

K95API("USER32", LRESULT, DefWindowProcA, 16, (HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam))
{
	if (Msg == WM_ERASEBKGND && k95_erase_bkgnd(hWnd, (HDC) wParam))
		return 1;
	return DefWindowProcA(hWnd, Msg, wParam, lParam);
}
