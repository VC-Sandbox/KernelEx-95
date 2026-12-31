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
	/* metafiles (see "metafile records" below) */
	int mfkind;             /* MF_NONE, or what 98 SE records for the brush: MF_DIBSEC, MF_DDB, MF_PACKED, MF_MONO */
	DWORD mfid;             /* tag written into the real brush's packed DIB (biYPelsPerMeter), 0: none */
	DWORD mfsum;            /* mf_bsum of the bits of the packed DIB 95 records (the real brush's) ... */
	int mfcw, mfch, mfcbpp; /* ... and its size and depth */
	BITMAPINFO* mf;         /* the whole pattern as 98 records it (heap); NULL: cropmem (MF_DDB of full size) or
	                         * worked out from the sheet (MF_DIBSEC of 32 or 24 bits) */
	int mfbpp;              /* MF_DIBSEC: the section's depth */
	UINT mfusage;           /* MF_PACKED: the program's colour use */
	DWORD mfdead;           /* deleted, kept for metafiles still to be closed: order of deletion (0: alive) */
} k95_pbrush;

enum { MF_NONE, MF_DIBSEC, MF_DDB, MF_PACKED, MF_MONO };

#define PB_HOOKS 16                /* threads with a static-control hook (ctl_hook_install) */

/* the brush origin an EMF playback has set (porg_record) */
struct k95_porg
{
	const void* ht;            /* NULL: free */
	DWORD tid, seq;
	int depth;                 /* EMR_SAVEDC level; org[depth] is the current one */
	BYTE set[8];
	POINT org[8];
};

typedef struct
{
	CRITICAL_SECTION cs;
	int n, max;
	k95_pbrush* b;
	struct { DWORD tid; HHOOK h; } hk[PB_HOOKS];
	/* metafiles */
	DWORD mfnext;              /* last tag number given */
	DWORD deadseq;             /* last deletion order number */
	int ndead;                 /* deleted brushes kept (mfdead) */
	int npo, maxpo;            /* brushes made for metafile playback */
	struct k95_pobj* po;
	int nmf;                   /* metafile DCs made with a file name (CreateEnhMetaFileA / CreateMetaFileA) */
	struct { HDC dc; char* file; } mfn[8];
	struct k95_porg porg[8];   /* EMR_SETBRUSHORGEX of EMF playbacks (see "metafile playback"), per handle table */
	LONG borg;                 /* brush origins SetBrushOrgEx left in EMFs as comments (see k95_borg) */
} k95_pbtab;

/* a brush KernelEx made while a metafile record was played (handle table slot ht->objectHandle[...]) */
struct k95_pobj
{
	const void* ht;
	HGDIOBJ h;
	DWORD serial;
	DWORD tid;
	DWORD seq;
	void* mem;             /* the packed DIB it was made from (heap) */
	HBITMAP bm;            /* the bitmap it was made from */
};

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
	if (b->mf)
		HeapFree(GetProcessHeap(), 0, b->mf);
}

static void pb_retire(k95_pbtab* t, int i);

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
			pb_retire(t, i);            /* deleted behind our back; the handle is another object now */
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
			pb_retire(t, i);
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
			pb_retire(t, i);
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

/* a w x h 1-bit packed DIB (heap, bottom-up, black and white colour table) of a monochrome DDB, or NULL */
static BITMAPINFO* packed_mono(HBITMAP bm, int w, int h)
{
	DWORD head = sizeof(BITMAPINFOHEADER) + 2 * sizeof(RGBQUAD);
	BITMAPINFO* bi;
	HDC scr;
	int got;
	if (!px_fit(w, h, 1))
		return NULL;
	/* room for 256 colours: what some GetDIBits write for any depth up to 8 */
	bi = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
			sizeof(BITMAPINFOHEADER) + 256 * sizeof(RGBQUAD) + dib_stride(w, 1) * h);
	if (!bi)
		return NULL;
	bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi->bmiHeader.biWidth = w;
	bi->bmiHeader.biHeight = h;
	bi->bmiHeader.biPlanes = 1;
	bi->bmiHeader.biBitCount = 1;
	scr = GetDC(NULL);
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
 * ones, [pklimit] playback). NULL when it is too large or 95 refuses it (pk is the caller's either way): the caller
 * makes the 8x8 one. */
static HBRUSH full_packed_brush(BITMAPINFO* pk, int w, int h)
{
	if (pk)
	{
		int bpp = pk->bmiHeader.biBitCount;
		DWORD size = sizeof(BITMAPINFOHEADER) + (bpp <= 8 ? (1 << bpp) * sizeof(RGBQUAD) : 0)
				+ (DWORD) dib_stride(w, bpp) * h;
		if (size <= PB_PACKED_MAX)
			return CreateDIBPatternBrushPt(pk, DIB_RGB_COLORS);
	}
	return NULL;
}

static DWORD mf_bsum(const BYTE* p, DWORD n)
{
	DWORD s = 0;
	while (n--)
		s = s * 31 + *p++;
	return s;
}

/* the tag value KernelEx writes into biXPelsPerMeter of a real brush's packed DIB (see "metafile records") */
static LONG mf_tagx(void)
{
	return (LONG) (0x4B584D46 ^ GetCurrentProcessId());
}

/* tag the packed DIB pk (header and head bytes of header + colours) that the real brush of r is about to be made
 * from, as the record 95 writes of r's brush: the two pixels-per-metre fields (no effect on drawing; 98 SE records
 * them as given - 0 in every measured record - and KernelEx clears them in every record it rewrites) */
static void mf_tag(k95_pbrush* r, int kind, BITMAPINFO* pk, DWORD head)
{
	k95_pbtab* t = pb_table(TRUE);
	BITMAPINFOHEADER* h = &pk->bmiHeader;
	int ah = h->biHeight < 0 ? -h->biHeight : h->biHeight;
	if (!t)
		return;
	EnterCriticalSection(&t->cs);
	r->mfid = ++t->mfnext;
	if (!r->mfid)
		r->mfid = ++t->mfnext;
	LeaveCriticalSection(&t->cs);
	r->mfkind = kind;
	h->biXPelsPerMeter = mf_tagx();
	h->biYPelsPerMeter = (LONG) r->mfid;
	r->mfcw = h->biWidth;
	r->mfch = ah;
	r->mfcbpp = h->biBitCount;
	r->mfsum = mf_bsum((const BYTE*) pk + head, (DWORD) dib_stride(h->biWidth, h->biBitCount) * ah);
}

/* a w x h 32-bit packed DIB (heap) of the top-left corner of the 32-bit packed DIB pk (bottom-up, pw x ph) */
static BITMAPINFO* packed32_corner(const BITMAPINFO* pk, int pw, int ph, int w, int h)
{
	BITMAPINFO* c = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(BITMAPINFOHEADER) + 4 * w * h);
	int y;
	if (!c)
		return NULL;
	c->bmiHeader = pk->bmiHeader;
	c->bmiHeader.biWidth = w;
	c->bmiHeader.biHeight = h;
	c->bmiHeader.biSizeImage = 0;
	for (y = 0 ; y < h ; y++)        /* the corner's row y from the bottom is pk's row ph - h + y */
		memcpy((BYTE*) c + sizeof(BITMAPINFOHEADER) + 4 * w * y,
			(const BYTE*) pk + sizeof(BITMAPINFOHEADER) + (DWORD) 4 * pw * (ph - h + y), 4 * w);
	return c;
}

/* the header fields 98 SE writes into the WMF dibpattern record (style 5) of a full-size DIB section brush (k98brush
 * [wmfhdr], s98h: biSizeImage the size of the bits - 16384 for 64x64/32, 12288 for 64x64/24, 4096 for 64x64/8,
 * 64516 for 127x127/32 - and biClrUsed 256 for the 8-bit one, where KernelEx 95's packed copy had 0 and 0; the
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
	if (!dib && h && ds.dsBm.bmWidth == 8 && ds.dsBm.bmHeight == 8 && ds.dsBm.bmBitsPixel * ds.dsBm.bmPlanes == 32)
	{
		/* an 8x8 32-bit DDB: 95's own brush draws it whole, but 95's WMF record of it (META_DIBCREATEPATTERNBRUSH
		 * style 3, 24 bits) has its rows shifted and 12 bytes of other memory in them (k98brush [wmfbits] ddb8x8;
		 * played back in other colours, [wmf] ddb8x8 play), where 98 SE records the 8x8 pixels as they are. The real
		 * brush is a 32-bit packed copy of it (tagged: the metafile writer below records 98's style 3 record); 95
		 * draws it as its own (the probe's dib32 and screen lines; on an 8-bit DIB neither 95 brush gives 98's
		 * colours of DDB brushes, [dib8brush] ddb32 8x8). GetObject: BS_PATTERN, colour 0, the program's bitmap */
		BITMAPINFO* pk = packed_from_ddb(bm, 8, 8);
		HBRUSH f = NULL;
		if (pk)
		{
			ZeroMemory(&r, sizeof(r));
			mf_tag(&r, MF_DDB, pk, sizeof(BITMAPINFOHEADER));
			if ((f = CreateDIBPatternBrushPt(pk, DIB_RGB_COLORS)) == NULL)
				HeapFree(GetProcessHeap(), 0, pk);
		}
		if (!f)
			return h;
		DeleteObject(h);
		r.w = r.ht = 8;
		r.exact = TRUE;
		r.as_pattern = TRUE;
		r.cropmem = pk;
		r.hatch_ours = (ULONG_PTR) pk;
		r.hatch_app = (ULONG_PTR) bm;
		pb_store(&r, f);
		return f;
	}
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
		if (!r.mono && ds.dsBm.bmBitsPixel * ds.dsBm.bmPlanes == 32)
		{
			/* a 32-bit DDB (98's EMF record of a 64x64 32-bit one, 32-bit screen: the whole bitmap as a 32-bit DIB,
			 * measured; 95's own brush of it records its 8x8 corner): the real brush becomes a full-size 32-bit
			 * packed copy when 95 makes it, else (over 0xFFFF bytes: 95 refuses it, [pklimit]) a 32-bit packed copy
			 * of the 8x8 corner, which 95 draws as its own brush of the DDB (its 8x8 corner; 128x128 [mfbrush]) and
			 * records as 8x8. Either is tagged: the metafile writer below records the whole bitmap as 98 does - EMF
			 * 32 bits, WMF style 3 at 24 bits ([emf]/[mfbrush] ddb64, ddb 127, ddb 128). GetObject still answers
			 * BS_PATTERN, colour 0, the program's bitmap. Monochrome (below), palette, 16- and 24-bit DDBs keep 95's
			 * own brush (98's records of them are not measured: the test screen has 32 bits) */
			BITMAPINFO* pk = packed_from_ddb(bm, r.w, r.ht);
			HBRUSH f = NULL;
			if (pk && sizeof(BITMAPINFOHEADER) + 4 * (DWORD) r.w * r.ht <= PB_PACKED_MAX)
			{
				mf_tag(&r, MF_DDB, pk, sizeof(BITMAPINFOHEADER));
				if ((f = full_packed_brush(pk, r.w, r.ht)) != NULL)
				{
					r.cropmem = pk;               /* also what is recorded (mf NULL) */
					pk = NULL;
				}
			}
			if (pk && !f)
			{
				BITMAPINFO* c = packed32_corner(pk, r.w, r.ht, 8, 8);
				if (c)
				{
					mf_tag(&r, MF_DDB, c, sizeof(BITMAPINFOHEADER));
					if ((f = CreateDIBPatternBrushPt(c, DIB_RGB_COLORS)) != NULL)
					{
						r.cropmem = c;
						r.mf = pk;                /* the whole bitmap, recorded instead of the corner */
						pk->bmiHeader.biXPelsPerMeter = pk->bmiHeader.biYPelsPerMeter = 0;
						pk = NULL;
					}
					else
						HeapFree(GetProcessHeap(), 0, c);
				}
			}
			if (pk)
				HeapFree(GetProcessHeap(), 0, pk);
			if (f)
			{
				DeleteObject(h);
				h = f;
				r.as_pattern = TRUE;
				r.hatch_ours = (ULONG_PTR) r.cropmem;
				r.hatch_app = (ULONG_PTR) bm;
			}
			else
				r.mfkind = MF_NONE;
		}
		else if (r.mono && !thin)
		{
			/* a monochrome DDB larger than 8x8: 95's own brush (drawn with the DC's text and background colours, as
			 * 98's) records its 8x8 corner in an EMF (EMR_CREATEMONOBRUSH 8x8/1), 98 SE the whole bitmap (mono16:
			 * 16x16/1, [emf]); 95's WMF record is 98's already (16x16/1 style 3). The writer below finds 95's EMF
			 * record by its pixels and records the whole bitmap kept here */
			if ((r.mf = packed_mono(bm, r.w, r.ht)) != NULL)
				r.mfkind = MF_MONO;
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
	BITMAPINFO* whole = NULL;                     /* the whole section at its depth, when 95 refused its brush */
	BOOL tagit = FALSE;
	if (r.sheet && !fits8 && ds.dsBmih.biBitCount == 32)
	{
		/* a 32-bit DIB section: the whole pattern, where 95 makes that brush (full_packed_brush) */
		if (sizeof(BITMAPINFOHEADER) + 4 * (DWORD) r.w * r.ht <= PB_PACKED_MAX)
		{
			BITMAPINFO* pk = packed_from_sheet(r.sheet, r.sw, r.sh, r.w, r.ht);
			dibsec_record_header(pk);
			if ((h = full_packed_brush(pk, r.w, r.ht)) != NULL)
			{
				r.cropmem = pk;
				r.as_pattern = TRUE;
			}
			else if (pk)
				HeapFree(GetProcessHeap(), 0, pk);
		}
		tagit = !h;                               /* 95 refused it: the 8x8 corner below, recorded whole from the
		                                           * sheet (98 SE: dibsec753 [emf], dibsec32 128 [mfbrush]) */
	}
	else if (r.sheet && !fits8 && (ds.dsBmih.biBitCount == 24 || ds.dsBmih.biBitCount == 8))
	{
		/* 24- and 8-bit DIB sections: 98 SE records the whole bitmap at its own depth (k98brush [mfbrush], 64x64:
		 * EMR_CREATEDIBPATTERNBRUSHPT 64x64/24 bmi 40 and 64x64/8 bmi 1064, WMF dibpattern style 5 at the same depth),
		 * so the real brush is a full-size packed copy at that depth where 95 makes it; where 95 refuses it the copy
		 * is kept and recorded instead of the 8x8 corner below. 1-, 4- and 16-bit ones are not measured: the 8x8
		 * corner below, recorded as it is */
		BITMAPINFO* pk = packed_from_dibsec(bm, r.w, r.ht, ds.dsBmih.biBitCount);
		dibsec_record_header(pk);
		if ((h = full_packed_brush(pk, r.w, r.ht)) != NULL)
		{
			r.cropmem = pk;
			r.as_pattern = TRUE;
		}
		else if (pk)
		{
			whole = pk;
			tagit = TRUE;
		}
	}
	if (r.sheet && !h)
	{
		BITMAPINFO* pk = packed_from_sheet(r.sheet, r.sw, r.sh, fits8 ? r.w : 8, fits8 ? r.ht : 8);
		if (pk)
		{
			if (tagit)
			{
				mf_tag(&r, MF_DIBSEC, pk, sizeof(BITMAPINFOHEADER));
				r.mfbpp = ds.dsBmih.biBitCount;
			}
			h = CreateDIBPatternBrushPt(pk, DIB_RGB_COLORS);
			if (h)
			{
				r.cropmem = pk;
				r.as_pattern = TRUE;
			}
			else
			{
				HeapFree(GetProcessHeap(), 0, pk);
				r.mfkind = MF_NONE;
			}
		}
		if (!h && (r.crop = crop_from_sheet(r.sheet, fits8 ? r.w : 8, fits8 ? r.ht : 8)) != NULL)
			h = real_create(api, BS_PATTERN, (ULONG_PTR) r.crop, 0);
	}
	if (r.mfkind == MF_DIBSEC)
		r.mf = whole;                             /* NULL for 32 bits: from the sheet */
	else if (whole)
		HeapFree(GetProcessHeap(), 0, whole);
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
		/* 98 SE records the whole packed DIB ([emf]/[pklimit] dibpt 128x128 ... 753x489/32, WMF style 5): kept, and
		 * the corner tagged, so that the metafile writer below records the whole DIB instead of the corner */
		if ((r.mf = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), 0, total)) != NULL)
		{
			memcpy(r.mf, bi, total);
			r.mfusage = u;
			mf_tag(&r, MF_PACKED, (BITMAPINFO*) c, head);
		}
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
	/* a world transform (not on 95, whose GetGraphicsMode answers GM_COMPATIBLE; wine's metafile playback sets one
	 * in the build-machine test) is undone as well */
	if (GetGraphicsMode(dc) == GM_ADVANCED)
		ModifyWorldTransform(dc, NULL, MWT_IDENTITY);
	SetMapMode(dc, MM_TEXT);
	SetWindowOrgEx(dc, 0, 0, NULL);
	SetViewportOrgEx(dc, 0, 0, NULL);
}

/* tile the brush's pattern into rgn (device units; changed: clipped) of dc with the ROP3 function f, from the DC's
 * brush origin or (porg) from that one */
static BOOL fill_region(HDC dc, HRGN rgn, k95_pbrush* b, BYTE f, const POINT* porg)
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
	if (porg)
		org = *porg;
	else if (!GetBrushOrgEx(dc, &org))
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
	ok = fill_region(dc, rgn, b, f, NULL);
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
		ok = fill_region(dc, rgn, b, f, NULL);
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

/********************************* metafile records *********************************/

/* Large pattern brushes in metafiles (programs on 95 only; native programs and 95's own metafile code are not
 * touched: everything below runs only in the K95API functions of KernelEx programs).
 * Measured, verify/k98brush.c [emf] [wmf] [pklimit] [mfbrush] [wmfhdr] [wmfbits] (98 SE: s98r7; 95: u95i):
 *  - 98 SE records the whole pattern of every brush: EMR_CREATEDIBPATTERNBRUSHPT usage 0 of the whole bitmap (DIB
 *    sections at their depth - 753x489/32, 64x64/24, 64x64/8 bmi 1064 -, 32-bit DDBs as 32-bit DIBs, packed DIBs as
 *    given: 128x128 ... 753x489/32), EMR_CREATEMONOBRUSH of a 16x16 monochrome DDB 16x16/1 bmi 48; in a WMF
 *    META_DIBCREATEPATTERNBRUSH style 5 (BS_DIBPATTERN) usage 0 for DIB sections and packed DIBs, the record's DIB
 *    area being the size of the brush's copy of the packed DIB rounded up as the memory block holding it (to 32
 *    bytes: 16424 -> 16448, 64556 -> 64576, ... 262184 -> 262208; to 4096: 1472908 -> 1474560), and style 3
 *    (BS_PATTERN) at 24 bits, no rounding, for 32-bit DDBs (64x64/24 record 12338, 127x127/24 48818, 8x8/24 242) and
 *    at 1 bit for monochrome DDBs (16x16/1 record 122). The header fields are the copy's ([wmfhdr]: biSizeImage the
 *    bits' size and biClrUsed 256 for DIB sections, 0 and 0 for packed DIBs and DDBs; pixels per metre 0).
 *  - Playing such a record back, 98 SE draws FillRect and PatBlt records (EMR_STRETCHBLT, META_PATBLT) with the whole
 *    pattern, as its FillRect and PatBlt do, and shapes and regions with the top-left 8x8 pixels ([emf] play lines).
 *  - 95 records its 16-bit brush: the 8x8 corner KernelEx's real brush is made of where 95 refuses the whole packed
 *    DIB (over 0xFFFF bytes), an 8x8 EMR_CREATEMONOBRUSH for a 16x16 monochrome DDB, a style 5 32-bit record for a
 *    32-bit DDB (KernelEx's full-size packed copy) and, for 95's own brushes of 32-bit DDBs, a style 3 record whose
 *    rows are shifted with 12 bytes of other memory in them; and it plays every pattern brush record back as an 8x8
 *    tile (even 98's own records and its own 128x96 one).
 * Here:
 *  - the real brushes whose 95 record differs from 98's carry a tag: KernelEx's packed DIB they are made from gets
 *    biXPelsPerMeter = a value of the process and biYPelsPerMeter = a number of the brush (mf_tag; 95 copies the
 *    header into its records as it is - the [wmfhdr] fields KernelEx set appeared there). CloseEnhMetaFile and
 *    CloseMetaFile then read the metafile's records and replace each tagged record whose pixels are the tagged
 *    brush's with 98's record of the whole pattern (EMF: same handle index; WMF: style, usage, header, colours, bits
 *    and 98's rounding of the DIB area, the extra bytes zero - 98's are left-over memory); a tag without its brush is
 *    cleared (pixels per metre 0, as 98's). A monochrome DDB's 8x8 EMF record carries no tag: it is the brush's when
 *    its pixels are those of exactly one large monochrome brush of the process (the colour table as 95 wrote it).
 *    The metafile is made again from the new records (SetEnhMetaFileBits / SetMetaFileBitsEx) and returned instead;
 *    a metafile made with CreateEnhMetaFileA / CreateMetaFileA and a file name is written to that file again and
 *    opened from it. Brushes deleted before the metafile is closed are kept (only their pattern) - the last
 *    PB_DEAD_MAX of them.
 *  - PlayEnhMetaFile, PlayMetaFile and PlayEnhMetaFileRecord / PlayMetaFileRecord (the records an EnumEnhMetaFile or
 *    EnumMetaFile callback plays) make a brush record larger than 8x8 with KernelEx's brush constructors (into the
 *    handle table slot 95 would use) for a display, memory or metafile DC, and draw a FillRect / PatBlt record whose
 *    ROP uses the pattern and no source with the whole pattern through the fill above, on the area 95 itself draws:
 *    the record is played twice with DSTINVERT (the second restores every pixel), the pixels that changed are the
 *    area - whatever mapping 95's playback applies. Other records, shapes and regions included, are 95's.
 *    PlayEnhMetaFile / PlayMetaFile are taken over only for metafiles with such a brush record and such a DC; the
 *    brushes made are deleted when their record says so, at the end-of-file record, and after the enumeration.
 */

#define PB_DEAD_MAX 8               /* deleted tagged brushes kept for metafiles still to be closed */
#define MF_PAGE_ROUND 0x100000      /* 98's DIB area of a style 5 WMF record: rounded to 32 bytes below this size,
                                     * to 4096 from it on - measured 262184 -> 262208 (32) and 1472908 -> 1474560
                                     * (4096); where between the two the memory block's rounding changes is not
                                     * measured (k98brush [wmfsize]) */

/* the size of 98's DIB area of a style 5 WMF record for a packed DIB of n bytes */
static DWORD mf_garea(DWORD n)
{
	return n >= MF_PAGE_ROUND ? (n + 4095) & ~4095u : (n + 31) & ~31u;
}

/* a 24-bit copy (heap) of a 32-bit packed DIB (header kept but the depth; biSizeImage 0) */
static BITMAPINFO* packed_24(const BITMAPINFO* pk)
{
	int w = pk->bmiHeader.biWidth, h = pk->bmiHeader.biHeight < 0 ? -pk->bmiHeader.biHeight : pk->bmiHeader.biHeight;
	int ds = dib_stride(w, 24), x, y;
	BITMAPINFO* c = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(BITMAPINFOHEADER) + ds * h);
	if (!c)
		return NULL;
	c->bmiHeader = pk->bmiHeader;
	c->bmiHeader.biBitCount = 24;
	c->bmiHeader.biCompression = BI_RGB;
	c->bmiHeader.biSizeImage = 0;
	c->bmiHeader.biClrUsed = 0;
	c->bmiHeader.biClrImportant = 0;
	for (y = 0 ; y < h ; y++)
	{
		const BYTE* s = (const BYTE*) pk + sizeof(BITMAPINFOHEADER) + 4 * w * y;
		BYTE* d = (BYTE*) c + sizeof(BITMAPINFOHEADER) + ds * y;
		for (x = 0 ; x < w ; x++)
		{
			d[3 * x] = s[4 * x];
			d[3 * x + 1] = s[4 * x + 1];
			d[3 * x + 2] = s[4 * x + 2];
		}
	}
	return c;
}

/* the whole pattern of b as 98 records it, a new heap copy, or NULL */
static BITMAPINFO* mf_build(const k95_pbrush* b)
{
	BITMAPINFO* pk = NULL;
	if (b->mf)
	{
		DWORD head, total;
		if (dib_layout(b->mf, b->mfkind == MF_PACKED ? b->mfusage : DIB_RGB_COLORS, &head, &total)
				&& (pk = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), 0, total)) != NULL)
			memcpy(pk, b->mf, total);
		return pk;
	}
	if (b->mfkind == MF_DDB && b->cropmem && !b->cropglobal)
	{
		DWORD n = sizeof(BITMAPINFOHEADER) + 4 * (DWORD) b->w * b->ht;
		if ((pk = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), 0, n)) != NULL)
			memcpy(pk, b->cropmem, n);
	}
	else if (b->mfkind == MF_DIBSEC && b->sheet && (b->mfbpp == 32 || b->mfbpp == 24))
	{
		pk = packed_from_sheet(b->sheet, b->sw, b->sh, b->w, b->ht);
		if (pk && b->mfbpp == 24)
		{
			BITMAPINFO* c = packed_24(pk);
			HeapFree(GetProcessHeap(), 0, pk);
			pk = c;
		}
		dibsec_record_header(pk);
	}
	if (pk)
		pk->bmiHeader.biXPelsPerMeter = pk->bmiHeader.biYPelsPerMeter = 0;
	return pk;
}

/* the whole pattern of b as 98 records it; *own: the caller frees it */
static const BITMAPINFO* mf_get(const k95_pbrush* b, BOOL* own)
{
	*own = FALSE;
	if (b->mf)
		return b->mf;
	*own = TRUE;
	return mf_build(b);
}

/* brush record i is gone (deleted, or its handle is another object now; table locked): kept as its pattern only
 * while it may still be in a metafile that is not closed yet, else freed */
static void pb_retire(k95_pbtab* t, int i)
{
	k95_pbrush* b = t->b + i;
	BITMAPINFO* keep;
	if (b->mfkind != MF_NONE && !b->mf)
		b->mf = mf_build(b);
	if (b->mfkind == MF_NONE || !b->mf)
	{
		pb_free(b);
		t->b[i] = t->b[--t->n];
		return;
	}
	keep = b->mf;
	b->mf = NULL;
	pb_free(b);
	b->mf = keep;
	b->hbr = NULL;
	b->serial = 0;
	b->sheet = NULL;
	b->crop = NULL;
	b->cropmem = NULL;
	b->pal = NULL;
	b->palbits = NULL;
	b->exact = TRUE;
	b->mfdead = ++t->deadseq;
	t->ndead++;
	while (t->ndead > PB_DEAD_MAX)
	{
		int j, old = -1;
		for (j = 0 ; j < t->n ; j++)
			if (t->b[j].mfdead && (old < 0 || t->b[j].mfdead < t->b[old].mfdead))
				old = j;
		if (old < 0)
			break;
		pb_free(t->b + old);
		t->b[old] = t->b[--t->n];
		t->ndead--;
	}
}

/* the tagged brush whose real brush made a record with header bh and bits (n bytes there), table locked; NULL */
static k95_pbrush* mf_tagged(k95_pbtab* t, const BITMAPINFOHEADER* bh, const BYTE* bits, DWORD n)
{
	int i, ah = bh->biHeight < 0 ? -bh->biHeight : bh->biHeight;
	DWORD need;
	if (bh->biXPelsPerMeter != mf_tagx() || !bh->biYPelsPerMeter || bh->biWidth <= 0 || !ah)
		return NULL;
	if (!px_fit(bh->biWidth, ah, bh->biBitCount))
		return NULL;
	need = (DWORD) dib_stride(bh->biWidth, bh->biBitCount) * ah;
	if (need > n)
		return NULL;
	for (i = 0 ; i < t->n ; i++)
	{
		k95_pbrush* b = t->b + i;
		if (b->mfkind != MF_NONE && b->mfkind != MF_MONO && b->mfid == (DWORD) bh->biYPelsPerMeter)
			return b->mfcw == bh->biWidth && b->mfch == ah && b->mfcbpp == bh->biBitCount
					&& b->mfsum == mf_bsum(bits, need) ? b : NULL;
	}
	return NULL;
}

/* the large monochrome brush whose 8x8 corner 95 recorded (header bh, bits), table locked: the one pattern of the
 * live brushes of the process that matches (*inv: with 0 and 1 swapped) - when none does, the one deleted last that
 * matches; NULL (none, or two live ones with other patterns) */
static k95_pbrush* mf_mono(k95_pbtab* t, const BITMAPINFOHEADER* bh, const BYTE* bits, DWORD n, BOOL* inv)
{
	k95_pbrush* found = NULL;
	int i, y;
	if (bh->biBitCount != 1 || bh->biWidth != 8 || (bh->biHeight != 8 && bh->biHeight != -8) || n < 32)
		return NULL;
	for (i = 0 ; i < t->n ; i++)
	{
		k95_pbrush* b = t->b + i;
		const BYTE* mb;
		int ms, mh, mw;
		BOOL eq = TRUE, ieq = TRUE;
		if (b->mfkind != MF_MONO || !b->mf)
			continue;
		mw = b->mf->bmiHeader.biWidth;
		mh = b->mf->bmiHeader.biHeight;
		if (mw < 8 || mh < 8)
			continue;
		ms = dib_stride(mw, 1);
		mb = (const BYTE*) b->mf + sizeof(BITMAPINFOHEADER) + 2 * sizeof(RGBQUAD);
		for (y = 0 ; y < 8 ; y++)
		{
			BYTE r = bits[4 * (bh->biHeight > 0 ? 7 - y : y)], m = mb[ms * (mh - 1 - y)];
			eq = eq && r == m;
			ieq = ieq && r == (BYTE) ~m;
		}
		if (!eq && !ieq)
			continue;
		if (found && (found->mfdead != 0) != (b->mfdead != 0))
		{
			/* a live brush before a deleted one */
			if (b->mfdead)
				continue;
			found = NULL;
		}
		else if (found && found->mfdead)
		{
			/* two deleted ones: the one deleted last */
			if (b->mfdead > found->mfdead)
			{
				found = b;
				*inv = !eq;
			}
			continue;
		}
		if (found)
		{
			/* two candidates: the same only when they are the same pattern */
			DWORD sz = (DWORD) ms * mh;
			if (found->mf->bmiHeader.biWidth != mw || found->mf->bmiHeader.biHeight != mh || *inv != !eq
					|| memcmp((const BYTE*) found->mf + sizeof(BITMAPINFOHEADER) + 2 * sizeof(RGBQUAD), mb, sz))
				return NULL;
			continue;
		}
		found = b;
		*inv = !eq;
	}
	return found;
}

/* 98's EMR_CREATEDIBPATTERNBRUSHPT of packed DIB pk (colour use u) for handle index ih (heap; *size) */
static BYTE* emr_dibpt(const BITMAPINFO* pk, UINT u, DWORD ih, DWORD* size)
{
	DWORD head, total, ob, n;
	EMRCREATEDIBPATTERNBRUSHPT* e;
	if (!dib_layout(pk, u, &head, &total))
		return NULL;
	ob = sizeof(EMRCREATEDIBPATTERNBRUSHPT) + ((head + 3) & ~3u);
	n = ob + (((total - head) + 3) & ~3u);
	if ((e = (EMRCREATEDIBPATTERNBRUSHPT*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n)) == NULL)
		return NULL;
	e->emr.iType = EMR_CREATEDIBPATTERNBRUSHPT;
	e->emr.nSize = n;
	e->ihBrush = ih;
	e->iUsage = u;
	e->offBmi = sizeof(EMRCREATEDIBPATTERNBRUSHPT);
	e->cbBmi = head;
	e->offBits = ob;
	e->cbBits = total - head;
	memcpy((BYTE*) e + e->offBmi, pk, head);
	memcpy((BYTE*) e + ob, (const BYTE*) pk + head, total - head);
	((BITMAPINFOHEADER*) ((BYTE*) e + e->offBmi))->biXPelsPerMeter = 0;
	((BITMAPINFOHEADER*) ((BYTE*) e + e->offBmi))->biYPelsPerMeter = 0;
	*size = n;
	return (BYTE*) e;
}

/* 98's EMR_CREATEMONOBRUSH of mono pattern b: 95's 8x8 record e95 with the whole bitmap (heap; *size) */
static BYTE* emr_mono(const EMRCREATEMONOBRUSH* e95, const k95_pbrush* b, BOOL inv, DWORD* size)
{
	const BITMAPINFOHEADER* oh = (const BITMAPINFOHEADER*) ((const BYTE*) e95 + e95->offBmi);
	int mw = b->mf->bmiHeader.biWidth, mh = b->mf->bmiHeader.biHeight, ms = dib_stride(mw, 1), y, x;
	DWORD ob = sizeof(EMRCREATEMONOBRUSH) + ((e95->cbBmi + 3) & ~3u), n = ob + (DWORD) ms * mh;
	const BYTE* mb = (const BYTE*) b->mf + sizeof(BITMAPINFOHEADER) + 2 * sizeof(RGBQUAD);
	EMRCREATEMONOBRUSH* e = (EMRCREATEMONOBRUSH*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n);
	BITMAPINFOHEADER* nh;
	if (!e)
		return NULL;
	*e = *e95;
	e->emr.nSize = n;
	e->offBmi = sizeof(EMRCREATEMONOBRUSH);
	e->offBits = ob;
	e->cbBits = (DWORD) ms * mh;
	memcpy((BYTE*) e + e->offBmi, oh, e95->cbBmi);
	nh = (BITMAPINFOHEADER*) ((BYTE*) e + e->offBmi);
	nh->biWidth = mw;
	nh->biHeight = oh->biHeight < 0 ? -mh : mh;
	if (nh->biSizeImage)
		nh->biSizeImage = (DWORD) ms * mh;
	for (y = 0 ; y < mh ; y++)        /* y from the top */
	{
		const BYTE* s = mb + ms * (mh - 1 - y);
		BYTE* d = (BYTE*) e + ob + ms * (oh->biHeight < 0 ? y : mh - 1 - y);
		for (x = 0 ; x < ms ; x++)
			d[x] = inv ? (BYTE) ~s[x] : s[x];
	}
	*size = n;
	return (BYTE*) e;
}

/* 98's META_DIBCREATEPATTERNBRUSH of tagged brush b (heap; *size) */
static BYTE* wmr_dibpat(const k95_pbrush* b, const BITMAPINFO* pk, DWORD* size)
{
	const BITMAPINFO* src = pk;
	BITMAPINFO* p24 = NULL;
	DWORD head, total, area, n;
	UINT u = b->mfkind == MF_PACKED ? b->mfusage : DIB_RGB_COLORS;
	BYTE* r;
	if (b->mfkind == MF_DDB)
	{
		/* style 3 at 24 bits, header fields 0 (98: ddb64, ddb 127/128, ddb8x8 [wmfhdr]/[mfbrush]) */
		if (pk->bmiHeader.biBitCount != 32 || (p24 = packed_24(pk)) == NULL)
			return NULL;
		src = p24;
	}
	if (!dib_layout(src, u, &head, &total))
	{
		if (p24)
			HeapFree(GetProcessHeap(), 0, p24);
		return NULL;
	}
	area = b->mfkind == MF_DDB ? total : mf_garea(total);
	n = 10 + ((area + 1) & ~1u);
	if ((r = (BYTE*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n)) != NULL)
	{
		DWORD words = n / 2;
		BITMAPINFOHEADER* nh = (BITMAPINFOHEADER*) (r + 10);
		memcpy(r, &words, 4);
		*(WORD*) (r + 4) = META_DIBCREATEPATTERNBRUSH;
		*(WORD*) (r + 6) = (WORD) (b->mfkind == MF_DDB ? BS_PATTERN : BS_DIBPATTERN);
		*(WORD*) (r + 8) = (WORD) u;
		memcpy(r + 10, src, total);
		nh->biXPelsPerMeter = nh->biYPelsPerMeter = 0;
		if (b->mfkind == MF_DDB)
		{
			nh->biSizeImage = 0;
			nh->biClrUsed = 0;
		}
		*size = n;
	}
	if (p24)
		HeapFree(GetProcessHeap(), 0, p24);
	return r;
}

typedef struct
{
	DWORD off, len;      /* the record replaced */
	BYTE* rec;           /* its replacement (heap) */
	DWORD size;
} k95_mfedit;

#define MF_EDITS 64

/* the records of an EMF (p, n bytes) KernelEx replaces: e[], *ne; FALSE when the file is not walked to its end */
static BOOL emf_edits(BYTE* p, DWORD n, k95_mfedit* ed, int* ne)
{
	k95_pbtab* t = pb_table(FALSE);
	DWORD off = 0;
	*ne = 0;
	if (!t)
		return FALSE;
	EnterCriticalSection(&t->cs);
	while (off + 8 <= n && *ne < MF_EDITS)
	{
		ENHMETARECORD* r = (ENHMETARECORD*) (p + off);
		DWORD sz = r->nSize;
		if (sz < 8 || (sz & 3) || sz > n - off)
			break;
		if ((r->iType == EMR_CREATEDIBPATTERNBRUSHPT || r->iType == EMR_CREATEMONOBRUSH)
				&& sz >= sizeof(EMRCREATEDIBPATTERNBRUSHPT))
		{
			EMRCREATEDIBPATTERNBRUSHPT* e = (EMRCREATEDIBPATTERNBRUSHPT*) r;
			if (e->offBmi >= sizeof(EMRCREATEDIBPATTERNBRUSHPT) && e->cbBmi >= sizeof(BITMAPINFOHEADER)
					&& e->offBmi <= sz && e->cbBmi <= sz - e->offBmi && e->offBits <= sz && e->cbBits <= sz - e->offBits)
			{
				BITMAPINFOHEADER* bh = (BITMAPINFOHEADER*) ((BYTE*) r + e->offBmi);
				const BYTE* bits = (const BYTE*) r + e->offBits;
				k95_pbrush* b;
				BOOL inv = FALSE, own;
				BYTE* rec = NULL;
				DWORD rs = 0;
				if (r->iType == EMR_CREATEDIBPATTERNBRUSHPT && (b = mf_tagged(t, bh, bits, e->cbBits)) != NULL)
				{
					const BITMAPINFO* pk = mf_get(b, &own);
					if (pk)
					{
						rec = emr_dibpt(pk, b->mfkind == MF_PACKED ? b->mfusage : DIB_RGB_COLORS, e->ihBrush, &rs);
						if (own)
							HeapFree(GetProcessHeap(), 0, (void*) pk);
					}
				}
				else if (r->iType == EMR_CREATEMONOBRUSH && (b = mf_mono(t, bh, bits, e->cbBits, &inv)) != NULL)
					rec = emr_mono((const EMRCREATEMONOBRUSH*) e, b, inv, &rs);
				if (!rec && bh->biXPelsPerMeter == mf_tagx() && bh->biYPelsPerMeter
						&& (rec = (BYTE*) HeapAlloc(GetProcessHeap(), 0, sz)) != NULL)
				{
					/* a tag whose brush is gone: cleared (98's records have 0 there) */
					bh->biXPelsPerMeter = bh->biYPelsPerMeter = 0;
					memcpy(rec, r, sz);
					rs = sz;
				}
				if (rec)
				{
					ed[*ne].off = off;
					ed[*ne].len = sz;
					ed[*ne].rec = rec;
					ed[*ne].size = rs;
					(*ne)++;
				}
			}
		}
		off += sz;
		if (r->iType == EMR_EOF)
			break;
	}
	LeaveCriticalSection(&t->cs);
	return TRUE;
}

/* the records of a WMF (p, n bytes) KernelEx replaces, as emf_edits */
static BOOL wmf_edits(BYTE* p, DWORD n, k95_mfedit* ed, int* ne)
{
	k95_pbtab* t = pb_table(FALSE);
	DWORD off;
	*ne = 0;
	if (!t || n < 18)
		return FALSE;
	off = *(const WORD*) (p + 2) * 2;
	EnterCriticalSection(&t->cs);
	while (off + 6 <= n && *ne < MF_EDITS)
	{
		DWORD words, sz;
		WORD fn = *(const WORD*) (p + off + 4);
		memcpy(&words, p + off, 4);
		sz = words * 2;
		if (sz < 6 || sz > n - off)
			break;
		if (fn == META_DIBCREATEPATTERNBRUSH && sz >= 10 + sizeof(BITMAPINFOHEADER))
		{
			BITMAPINFOHEADER* bh = (BITMAPINFOHEADER*) (p + off + 10);
			DWORD head = bh->biSize + dib_colors(bh)
					* (bh->biBitCount <= 8 && *(WORD*) (p + off + 8) == DIB_PAL_COLORS ? 2 : 4);
			k95_pbrush* b = NULL;
			BYTE* rec = NULL;
			DWORD rs = 0;
			BOOL own;
			if (bh->biSize >= sizeof(BITMAPINFOHEADER) && bh->biSize < sz && head < sz - 10)
				b = mf_tagged(t, bh, p + off + 10 + head, sz - 10 - head);
			if (b)
			{
				const BITMAPINFO* pk = mf_get(b, &own);
				if (pk)
				{
					rec = wmr_dibpat(b, pk, &rs);
					if (own)
						HeapFree(GetProcessHeap(), 0, (void*) pk);
				}
			}
			if (!rec && bh->biXPelsPerMeter == mf_tagx() && bh->biYPelsPerMeter
					&& (rec = (BYTE*) HeapAlloc(GetProcessHeap(), 0, sz)) != NULL)
			{
				bh->biXPelsPerMeter = bh->biYPelsPerMeter = 0;
				memcpy(rec, p + off, sz);
				rs = sz;
			}
			if (rec)
			{
				ed[*ne].off = off;
				ed[*ne].len = sz;
				ed[*ne].rec = rec;
				ed[*ne].size = rs;
				(*ne)++;
			}
		}
		off += sz;
		if (fn == 0)
			break;
	}
	LeaveCriticalSection(&t->cs);
	return TRUE;
}

/* p (n bytes) with the edits made (heap; *size), the edits freed */
static BYTE* mf_apply(const BYTE* p, DWORD n, k95_mfedit* ed, int ne, DWORD* size)
{
	DWORD total = n, at = 0, o = 0;
	BYTE* q;
	int i;
	for (i = 0 ; i < ne ; i++)
		total = total - ed[i].len + ed[i].size;
	q = (BYTE*) HeapAlloc(GetProcessHeap(), 0, total);
	if (q)
		for (i = 0 ; i <= ne ; i++)
		{
			DWORD end = i < ne ? ed[i].off : n;
			memcpy(q + o, p + at, end - at);
			o += end - at;
			if (i < ne)
			{
				memcpy(q + o, ed[i].rec, ed[i].size);
				o += ed[i].size;
				at = ed[i].off + ed[i].len;
			}
		}
	for (i = 0 ; i < ne ; i++)
		HeapFree(GetProcessHeap(), 0, ed[i].rec);
	*size = total;
	return q;
}

/* the file name a metafile DC was made with (heap; the caller frees it), taken out of the list; NULL */
static char* mfn_take(HDC dc)
{
	k95_pbtab* t = pb_table(FALSE);
	char* f = NULL;
	int i;
	if (!t || !t->nmf)
		return NULL;
	EnterCriticalSection(&t->cs);
	for (i = 0 ; i < (int) (sizeof(t->mfn) / sizeof(t->mfn[0])) ; i++)
		if (t->mfn[i].dc == dc && t->mfn[i].file)
		{
			f = t->mfn[i].file;
			t->mfn[i].file = NULL;
			t->mfn[i].dc = NULL;
			t->nmf--;
			break;
		}
	LeaveCriticalSection(&t->cs);
	return f;
}

static void mfn_put(HDC dc, LPCSTR file)
{
	k95_pbtab* t;
	char full[MAX_PATH], *part, *f;
	DWORD n;
	int i, slot = -1;
	if (!dc || !file || IsBadStringPtrA(file, MAX_PATH))
		return;
	n = GetFullPathNameA(file, MAX_PATH, full, &part);
	if (!n || n >= MAX_PATH || (t = pb_table(TRUE)) == NULL)
		return;
	if ((f = (char*) HeapAlloc(GetProcessHeap(), 0, n + 1)) == NULL)
		return;
	memcpy(f, full, n + 1);
	EnterCriticalSection(&t->cs);
	for (i = 0 ; i < (int) (sizeof(t->mfn) / sizeof(t->mfn[0])) ; i++)
		if (t->mfn[i].dc == dc || (!t->mfn[i].file && slot < 0))
		{
			slot = i;
			if (t->mfn[i].dc == dc)
				break;
		}
	if (slot >= 0)
	{
		if (t->mfn[slot].file)
			HeapFree(GetProcessHeap(), 0, t->mfn[slot].file);
		else
			t->nmf++;
		t->mfn[slot].dc = dc;
		t->mfn[slot].file = f;
		f = NULL;
	}
	LeaveCriticalSection(&t->cs);
	if (f)
		HeapFree(GetProcessHeap(), 0, f);   /* more than 8 open: that file keeps 95's records */
}

static BOOL write_file(const char* file, const BYTE* p, DWORD n)
{
	DWORD w = 0;
	HANDLE f = CreateFileA(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	BOOL ok;
	if (f == INVALID_HANDLE_VALUE)
		return FALSE;
	ok = WriteFile(f, p, n, &w, NULL) && w == n;
	CloseHandle(f);
	return ok;
}

/* EMR_SETBRUSHORGEX (parity round 14, verify/k98brush.c [mfrec]: FillRect, SelectObject, SetBrushOrgEx(5, 3),
 * PatBlt into an EMF): 98 SE's GDI records SetBrushOrgEx on an enhanced metafile DC - its records are 1 94 37 77 37
 * 13(5,3) 77 14 - and 95's GDI writes no record for it (1 94 37 77 37 77 14), so a played EMF never moves the brush
 * origin on 95 (the round-11 [mfplay] sums stayed those of origin 0,0). For programs KernelEx runs, a successful
 * SetBrushOrgEx on an EMF DC leaves a GdiComment holding the origin as given, in the place the record belongs, and
 * CloseEnhMetaFile turns each such comment into 98's EMR_SETBRUSHORGEX record (16 bytes, the origin; one record for
 * one, so the record count stays). A comment left in an EMF that some other code closes is ignored by every player.
 * 98's record for a failed call, or whether it also records an unchanged origin, is not measured (a call that
 * fails here records nothing). */
typedef struct { DWORD sig1, sig2; LONG x, y; } k95_borg;
#define BORG_SIG1 0x3539584B   /* "KX95" */
#define BORG_SIG2 0x47524F42   /* "BORG" */

K95API("GDI32", BOOL, SetBrushOrgEx, 16, (HDC hdc, int nXOrg, int nYOrg, LPPOINT lppt))
{
	BOOL r = SetBrushOrgEx(hdc, nXOrg, nYOrg, lppt);
	if (r && GetObjectType(hdc) == OBJ_ENHMETADC)
	{
		DWORD e = GetLastError();
		k95_pbtab* t = pb_table(TRUE);
		k95_borg d;
		d.sig1 = BORG_SIG1;
		d.sig2 = BORG_SIG2;
		d.x = nXOrg;
		d.y = nYOrg;
		if (t && GdiComment(hdc, sizeof(d), (const BYTE*) &d))
			InterlockedIncrement(&t->borg);
		SetLastError(e);
	}
	return r;
}

static BOOL borg_any(void)
{
	k95_pbtab* t = pb_table(FALSE);
	return t && t->borg;
}

/* the EMF p (n bytes) with every brush-origin comment replaced by EMR_SETBRUSHORGEX (heap, *size); NULL: none */
static BYTE* emf_borg(const BYTE* p, DWORD n, DWORD* size)
{
	DWORD off = 0, o = 0;
	BYTE* q = NULL;
	BOOL found = FALSE;
	while (off + 8 <= n)
	{
		const ENHMETARECORD* r = (const ENHMETARECORD*) (p + off);
		const EMRGDICOMMENT* c = (const EMRGDICOMMENT*) r;
		DWORD sz = r->nSize;
		if (sz < 8 || (sz & 3) || sz > n - off)
			break;
		if (r->iType == EMR_GDICOMMENT && sz >= 12 + sizeof(k95_borg) && c->cbData == sizeof(k95_borg)
				&& ((const k95_borg*) c->Data)->sig1 == BORG_SIG1 && ((const k95_borg*) c->Data)->sig2 == BORG_SIG2)
		{
			const k95_borg* d = (const k95_borg*) c->Data;
			EMRSETBRUSHORGEX* b;
			if (!q && (q = (BYTE*) HeapAlloc(GetProcessHeap(), 0, n)) == NULL)
				return NULL;
			if (!found)
			{
				memcpy(q, p, off);     /* everything before the first comment */
				o = off;
				found = TRUE;
			}
			b = (EMRSETBRUSHORGEX*) (q + o);
			b->emr.iType = EMR_SETBRUSHORGEX;
			b->emr.nSize = sizeof(EMRSETBRUSHORGEX);
			b->ptlOrigin.x = d->x;
			b->ptlOrigin.y = d->y;
			o += sizeof(EMRSETBRUSHORGEX);
		}
		else if (found)
		{
			memcpy(q + o, r, sz);
			o += sz;
		}
		off += sz;
		if (r->iType == EMR_EOF)
			break;
	}
	if (!found)
		return NULL;
	if (off < n)
	{
		memcpy(q + o, p + off, n - off);
		o += n - off;
	}
	((ENHMETAHEADER*) q)->nBytes = o;
	*size = o;
	return q;
}

K95API("GDI32", HDC, CreateEnhMetaFileA, 16, (HDC hdcRef, LPCSTR lpFilename, const RECT* lpRect, LPCSTR lpDescription))
{
	HDC h = CreateEnhMetaFileA(hdcRef, lpFilename, lpRect, lpDescription);
	DWORD e = GetLastError();
	if (h && lpFilename)
		mfn_put(h, lpFilename);
	SetLastError(e);
	return h;
}

K95API("GDI32", HDC, CreateMetaFileA, 4, (LPCSTR lpszFile))
{
	HDC h = CreateMetaFileA(lpszFile);
	DWORD e = GetLastError();
	if (h && lpszFile)
		mfn_put(h, lpszFile);
	SetLastError(e);
	return h;
}

K95API("GDI32", HENHMETAFILE, CloseEnhMetaFile, 4, (HDC hdc))
{
	char* file = mfn_take(hdc);
	HENHMETAFILE h = CloseEnhMetaFile(hdc);
	DWORD e = GetLastError(), n;
	BYTE* p;
	if (h && (pb_any() || borg_any()) && (n = GetEnhMetaFileBits(h, 0, NULL)) >= sizeof(ENHMETAHEADER)
			&& (p = (BYTE*) HeapAlloc(GetProcessHeap(), 0, n)) != NULL)
	{
		k95_mfedit ed[MF_EDITS];
		int ne = 0;
		BOOL changed = FALSE;
		if (GetEnhMetaFileBits(h, n, p) == n)
		{
			DWORD size;
			BYTE* q = borg_any() ? emf_borg(p, n, &size) : NULL;
			if (q)
			{
				HeapFree(GetProcessHeap(), 0, p);
				p = q;
				n = size;
				changed = TRUE;
			}
			if (pb_any() && emf_edits(p, n, ed, &ne) && ne && (q = mf_apply(p, n, ed, ne, &size)) != NULL)
			{
				HeapFree(GetProcessHeap(), 0, p);
				p = q;
				n = size;
				changed = TRUE;
			}
		}
		if (changed)
		{
			HENHMETAFILE nh;
			((ENHMETAHEADER*) p)->nBytes = n;
			if ((nh = SetEnhMetaFileBits(n, p)) != NULL)
			{
				if (file)
				{
					/* a disk metafile: its file written again and opened (the memory copy if that fails) */
					HENHMETAFILE fh;
					DeleteEnhMetaFile(h);
					if (write_file(file, p, n) && (fh = GetEnhMetaFileA(file)) != NULL)
					{
						DeleteEnhMetaFile(nh);
						nh = fh;
					}
				}
				else
					DeleteEnhMetaFile(h);
				h = nh;
			}
		}
		HeapFree(GetProcessHeap(), 0, p);
	}
	if (file)
		HeapFree(GetProcessHeap(), 0, file);
	SetLastError(e);
	return h;
}

K95API("GDI32", HMETAFILE, CloseMetaFile, 4, (HDC hdc))
{
	char* file = mfn_take(hdc);
	HMETAFILE h = CloseMetaFile(hdc);
	DWORD e = GetLastError(), n;
	BYTE* p;
	if (h && pb_any() && (n = GetMetaFileBitsEx(h, 0, NULL)) >= 18 && (p = (BYTE*) HeapAlloc(GetProcessHeap(), 0, n)) != NULL)
	{
		k95_mfedit ed[MF_EDITS];
		int ne = 0;
		if (GetMetaFileBitsEx(h, n, p) == n && wmf_edits(p, n, ed, &ne) && ne)
		{
			DWORD size, words, maxw = 0, off;
			BYTE* q = mf_apply(p, n, ed, ne, &size);
			HMETAFILE nh;
			if (q)
			{
				/* METAHEADER: mtSize (words) at 6, mtMaxRecord (words) at 12 */
				for (off = *(const WORD*) (q + 2) * 2 ; off + 6 <= size ; off += words * 2)
				{
					memcpy(&words, q + off, 4);
					if (words < 3 || words * 2 > size - off)
						break;
					if (words > maxw)
						maxw = words;
					if (*(const WORD*) (q + off + 4) == 0)
						break;
				}
				words = size / 2;
				memcpy(q + 6, &words, 4);
				memcpy(q + 12, &maxw, 4);
				if (file)
				{
					/* a disk metafile: its file written again and opened (95's own metafile if that fails) */
					DeleteMetaFile(h);
					h = NULL;
					if (write_file(file, q, size))
						h = GetMetaFileA(file);
					if (!h)
					{
						*(WORD*) q = 1;          /* mtType: a memory metafile */
						h = SetMetaFileBitsEx(size, q);
					}
				}
				else if ((nh = SetMetaFileBitsEx(size, q)) != NULL)
				{
					DeleteMetaFile(h);
					h = nh;
				}
				HeapFree(GetProcessHeap(), 0, q);
			}
		}
		HeapFree(GetProcessHeap(), 0, p);
	}
	if (file)
		HeapFree(GetProcessHeap(), 0, file);
	SetLastError(e);
	return h;
}

/********************************* metafile playback *********************************/

/* DCs brush records are made here for: the display's, memory DCs (filled here too) and metafile DCs (recorded) */
static BOOL mf_maker(HDC dc)
{
	DWORD t = dc ? GetObjectType(dc) : 0;
	return t == OBJ_MEMDC || t == OBJ_METADC || t == OBJ_ENHMETADC
		|| (t == OBJ_DC && GetDeviceCaps(dc, TECHNOLOGY) == DT_RASDISPLAY);
}

/* a packed DIB header of a pattern larger than 8x8 (the ones 95 draws or records as 8x8) */
static BOOL big_pattern(const BITMAPINFOHEADER* h)
{
	return h->biWidth > 8 || h->biHeight > 8 || h->biHeight < -8;
}

/* a META_DIBCREATEPATTERNBRUSH KernelEx makes the brush of: a pattern larger than 8x8, or a BS_PATTERN (style 3)
 * record of more than 1 bit at any size - 98 SE's record of a colour DDB brush (24 bits, KernelEx writes it since
 * round 10, "metafile records"), which 95 plays wrongly even at 8x8 (verify/k98brush.c [wmf] "wmf ddb8x8": 95
 * filled FillRect/PatBlt in other colours and FillRgn not at all, where 98 tiles the pattern) */
static BOOL wmf_pattern(WORD style, const BITMAPINFOHEADER* h)
{
	return big_pattern(h) || (style == BS_PATTERN && h->biBitCount > 1);
}

/* table locked: free playback brush i (deleted when it is still ours) */
static void po_free(k95_pbtab* t, int i)
{
	struct k95_pobj o = t->po[i];
	t->po[i] = t->po[--t->npo];
	if (o.h && gdi_serial(o.h) == o.serial)
	{
		DeleteObject(o.h);
		k95_brush_deleted(o.h);
	}
	else if (o.h)
	{
		k95_pbrush* b = pb_lock((HBRUSH) o.h);    /* 95 deleted it: its record is retired by the lookup */
		if (b)
			pb_unlock();
	}
	if (o.mem)
		HeapFree(GetProcessHeap(), 0, o.mem);
	if (o.bm)
		DeleteObject(o.bm);
}

static DWORD po_seq_now;           /* not per process: only compared within one thread's enumeration */

static void po_add(const void* ht, HGDIOBJ h, void* mem, HBITMAP bm)
{
	k95_pbtab* t = pb_table(TRUE);
	if (!t)
		return;
	EnterCriticalSection(&t->cs);
	if (t->npo == t->maxpo)
	{
		int m = t->maxpo ? t->maxpo * 2 : 8;
		struct k95_pobj* np = (struct k95_pobj*) (t->po ? HeapReAlloc(GetProcessHeap(), 0, t->po, m * sizeof(*np))
				: HeapAlloc(GetProcessHeap(), 0, m * sizeof(*np)));
		if (!np)
		{
			LeaveCriticalSection(&t->cs);
			DeleteObject(h);
			k95_brush_deleted(h);
			if (mem)
				HeapFree(GetProcessHeap(), 0, mem);
			if (bm)
				DeleteObject(bm);
			return;
		}
		t->po = np;
		t->maxpo = m;
	}
	t->po[t->npo].ht = ht;
	t->po[t->npo].h = h;
	t->po[t->npo].serial = gdi_serial(h);
	t->po[t->npo].tid = GetCurrentThreadId();
	t->po[t->npo].seq = (DWORD) InterlockedIncrement((LONG*) &po_seq_now);
	t->po[t->npo].mem = mem;
	t->po[t->npo].bm = bm;
	t->npo++;
	LeaveCriticalSection(&t->cs);
}

/* the playback brush h of handle table ht: deleted (TRUE), or not one (FALSE) */
static BOOL po_delete(const void* ht, HGDIOBJ h)
{
	k95_pbtab* t = pb_table(FALSE);
	int i;
	BOOL found = FALSE;
	if (!t || !t->npo || !h)
		return FALSE;
	EnterCriticalSection(&t->cs);
	for (i = 0 ; i < t->npo ; i++)
		if (t->po[i].ht == ht && t->po[i].h == h)
		{
			po_free(t, i);
			found = TRUE;
			break;
		}
	LeaveCriticalSection(&t->cs);
	return found;
}

/* the brush origin an EMF sets during its playback (EMR_SETBRUSHORGEX). Measured (verify/k98brush.c [mfplay], an
 * EMF with FillRect, SetBrushOrgEx(5, 3) and PatBlt PATINVERT of a large pattern brush): 98 SE draws the PatBlt's
 * whole pattern from brush origin 5,3 in device units - not scaled by PlayEnhMetaFile's rectangle (played into half
 * the size) nor moved by it (played at 37,23) - and the FillRect before it from the DC's own origin: the checksums of
 * all 18 such lines (9 brushes x 2 playbacks: DIB sections of 32 and 8 bits, DDBs, packed DIBs, monochrome DDBs)
 * are exactly those of a plain FillRect + PatBlt with these origins. On 95 KernelEx's fill (GetBrushOrgEx) did not see the record's origin (the
 * sums are those of origin 0,0), and 95's own 8x8 brushes keep 0,0 there as 98's do (ddb8x8: equal on both), so the
 * origin is kept here, per handle table, for KernelEx's whole-pattern fills only; EMR_SAVEDC / EMR_RESTOREDC save and
 * restore it as they do the DC's. Called with t->cs held. */
static struct k95_porg* porg_find(k95_pbtab* t, const void* ht, BOOL create)
{
	DWORD tid = GetCurrentThreadId();
	int i, old = 0;
	for (i = 0 ; i < 8 ; i++)
		if (t->porg[i].ht == ht && t->porg[i].tid == tid)
			return &t->porg[i];
	if (!create)
		return NULL;
	for (i = 0 ; i < 8 ; i++)
	{
		if (!t->porg[i].ht)
		{
			old = i;
			break;
		}
		if ((LONG) (t->porg[i].seq - t->porg[old].seq) < 0)
			old = i;
	}
	ZeroMemory(&t->porg[old], sizeof(t->porg[old]));
	t->porg[old].ht = ht;
	t->porg[old].tid = tid;
	t->porg[old].seq = (DWORD) InterlockedIncrement((LONG*) &po_seq_now);
	return &t->porg[old];
}

/* an EMF record that sets, saves or restores the brush origin, or starts or ends a playback */
static void porg_record(const void* ht, const ENHMETARECORD* r)
{
	k95_pbtab* t;
	struct k95_porg* o;
	BOOL create;
	if (r->iType != EMR_SETBRUSHORGEX && r->iType != EMR_SAVEDC && r->iType != EMR_RESTOREDC
			&& r->iType != EMR_HEADER && r->iType != EMR_EOF)
		return;
	create = r->iType == EMR_SETBRUSHORGEX || r->iType == EMR_SAVEDC || r->iType == EMR_RESTOREDC;
	if ((t = pb_table(create)) == NULL)
		return;
	EnterCriticalSection(&t->cs);
	o = porg_find(t, ht, create);
	if (o)
		switch (r->iType)
		{
		case EMR_SETBRUSHORGEX:
			if (r->nSize >= sizeof(EMRSETBRUSHORGEX) && o->depth <= 7)
			{
				o->org[o->depth].x = ((const EMRSETBRUSHORGEX*) r)->ptlOrigin.x;
				o->org[o->depth].y = ((const EMRSETBRUSHORGEX*) r)->ptlOrigin.y;
				o->set[o->depth] = 1;
			}
			break;
		case EMR_SAVEDC:
			if (o->depth < 7)
			{
				o->org[o->depth + 1] = o->org[o->depth];
				o->set[o->depth + 1] = o->set[o->depth];
			}
			o->depth++;              /* beyond 7: counted only */
			break;
		case EMR_RESTOREDC:
			if (r->nSize >= sizeof(EMRRESTOREDC) && ((const EMRRESTOREDC*) r)->iRelative < 0)
			{
				o->depth += ((const EMRRESTOREDC*) r)->iRelative;
				if (o->depth < 0)
					o->depth = 0;
			}
			break;
		default:                     /* EMR_HEADER, EMR_EOF */
			o->ht = NULL;
		}
	LeaveCriticalSection(&t->cs);
}

/* the origin the playback of ht has set, if any */
static BOOL porg_get(const void* ht, POINT* p)
{
	k95_pbtab* t = pb_table(FALSE);
	struct k95_porg* o;
	BOOL ok = FALSE;
	if (!t)
		return FALSE;
	EnterCriticalSection(&t->cs);
	o = porg_find(t, ht, FALSE);
	if (o && o->depth <= 7 && o->set[o->depth])
	{
		*p = o->org[o->depth];
		ok = TRUE;
	}
	LeaveCriticalSection(&t->cs);
	return ok;
}

/* the end of handle table ht (its slots cleared), or (ht NULL) of this thread's enumeration started at seq */
static void po_purge(HANDLETABLE* ht, UINT n, DWORD seq)
{
	k95_pbtab* t = pb_table(FALSE);
	DWORD tid = GetCurrentThreadId();
	int i;
	if (!t)
		return;
	EnterCriticalSection(&t->cs);
	for (i = 0 ; i < 8 ; i++)
		if (t->porg[i].ht && t->porg[i].tid == tid
				&& (ht ? t->porg[i].ht == ht : (LONG) (t->porg[i].seq - seq) > 0))
			t->porg[i].ht = NULL;
	if (!t->npo)
	{
		LeaveCriticalSection(&t->cs);
		return;
	}
	for (i = t->npo - 1 ; i >= 0 ; i--)
	{
		if (i >= t->npo)
			continue;
		if (ht ? t->po[i].ht == ht : t->po[i].tid == tid && (LONG) (t->po[i].seq - seq) > 0)
		{
			if (ht)
			{
				UINT k;
				for (k = 0 ; k < n ; k++)
					if (ht->objectHandle[k] == t->po[i].h)
						ht->objectHandle[k] = NULL;
			}
			po_free(t, i);
		}
	}
	LeaveCriticalSection(&t->cs);
}

/* a brush made with KernelEx's constructors from a packed DIB (copied: *mem) or the bitmap of one (*bm) */
static HBRUSH po_brush(const BITMAPINFOHEADER* bh, DWORD cbBmi, const BYTE* bits, DWORD cbBits, UINT usage, int how,
		void** mem, HBITMAP* bm)
{
	DWORD head, total, e = GetLastError();
	BITMAPINFO* pk;
	HBRUSH h = NULL;
	*mem = NULL;
	*bm = NULL;
	if (cbBmi < sizeof(BITMAPINFOHEADER) || cbBmi > 4096 + 1024 || usage > DIB_PAL_COLORS)
		return NULL;
	if (how == 1)
	{
		/* EMR_CREATEMONOBRUSH: its colour table (98 and 95 write two entries, bmi 48; other writers none, bmi 40)
		 * plays no part - a black and white one is put in front of the bits */
		if (bh->biBitCount != 1 || bh->biSize != sizeof(BITMAPINFOHEADER))
			return NULL;
		cbBmi = sizeof(BITMAPINFOHEADER) + 2 * sizeof(RGBQUAD);
	}
	if ((pk = (BITMAPINFO*) HeapAlloc(GetProcessHeap(), 0, cbBmi + cbBits)) == NULL)
		return NULL;
	if (how == 1)
	{
		pk->bmiHeader = *bh;
		pk->bmiHeader.biClrUsed = pk->bmiHeader.biClrImportant = 0;
		ZeroMemory(pk->bmiColors, 2 * sizeof(RGBQUAD));
		pk->bmiColors[1].rgbRed = pk->bmiColors[1].rgbGreen = pk->bmiColors[1].rgbBlue = 255;
	}
	else
		memcpy(pk, bh, cbBmi);
	memcpy((BYTE*) pk + cbBmi, bits, cbBits);
	if (!dib_layout(pk, usage, &head, &total) || head != cbBmi || total > cbBmi + cbBits)
	{
		HeapFree(GetProcessHeap(), 0, pk);
		return NULL;
	}
	if (how == 0)
	{
		/* a DIB pattern brush: EMR_CREATEDIBPATTERNBRUSHPT, META_DIBCREATEPATTERNBRUSH style 5 */
		DWORD err;
		h = pb_from_dib(API_DIBPATPT, BS_DIBPATTERNPT, (ULONG_PTR) pk, pk, usage, usage, &err);
		if (h)
			*mem = pk;
	}
	else
	{
		/* a bitmap's pattern brush: EMR_CREATEMONOBRUSH (a monochrome bitmap of the bits: 0 the text colour, 1 the
		 * background colour), META_DIBCREATEPATTERNBRUSH style 3 (a 1-bit DIB: a monochrome bitmap, drawn in the DC's
		 * text and background colours as 98 SE plays it - k98brush [wmf] mono16 play: the colours of [fill] mono16;
		 * else a bitmap of the screen's format, as BS_PATTERN brushes are DDBs) */
		HDC scr = GetDC(NULL);
		HBITMAP b = NULL;
		int ah = bh->biHeight < 0 ? -bh->biHeight : bh->biHeight;
		if (pk->bmiHeader.biBitCount == 1)
		{
			if ((b = CreateBitmap(pk->bmiHeader.biWidth, ah, 1, 1, NULL)) != NULL
					&& SetDIBits(scr, b, 0, ah, (BYTE*) pk + head, pk, usage) != ah)
			{
				DeleteObject(b);
				b = NULL;
			}
		}
		else if (how == 2)
			b = CreateDIBitmap(scr, &pk->bmiHeader, CBM_INIT, (BYTE*) pk + head, pk, usage);
		ReleaseDC(NULL, scr);
		HeapFree(GetProcessHeap(), 0, pk);
		if (b)
		{
			DWORD err;
			h = pb_from_bitmap(API_PATTERN, b, &err);
			if (h)
				*bm = b;
			else
				DeleteObject(b);
		}
	}
	if (!h && *mem == NULL && how == 0)
		HeapFree(GetProcessHeap(), 0, pk);
	SetLastError(e);
	return h;
}

/* dc's pixels in device units over box into the 32-bit top-down DIB section selected into m */
static void dc_read(HDC dc, HDC m, const RECT* box)
{
	int sd = SaveDC(dc);
	if (!sd)
		return;
	dc_device_units(dc);
	BitBlt(m, 0, 0, box->right - box->left, box->bottom - box->top, dc, box->left, box->top, SRCCOPY);
	RestoreDC(dc, sd);
}

typedef BOOL (*k95_playfn)(HDC dc, const void* ctx);

/* draw a pattern-fill record with the whole pattern of b and ROP3 function f: the area is found by playing the record
 * with DSTINVERT twice (play), the second time restoring every pixel; FALSE: not done (95 plays the record). porg:
 * the brush origin an EMF set (porg_get), else NULL */
static BOOL play_masked(HDC dc, k95_pbrush* b, BYTE f, k95_playfn play, const void* ctx, const POINT* porg)
{
	RECT box;
	BITMAPINFO bi;
	void *pa = NULL, *pb = NULL;
	HBITMAP ba = NULL, bb = NULL, mb = NULL;
	HDC m = NULL;
	HGDIOBJ om = NULL;
	BYTE* mask = NULL;
	HRGN rgn = NULL;
	BOOL ok = FALSE;
	int bw, bh, x, y, ms;
	if (!mask_box(dc, &box))
		return FALSE;
	bw = box.right - box.left;
	bh = box.bottom - box.top;
	ZeroMemory(&bi, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi.bmiHeader.biWidth = bw;
	bi.bmiHeader.biHeight = -bh;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	ba = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &pa, NULL, 0);
	bb = ba ? CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &pb, NULL, 0) : NULL;
	m = bb ? CreateCompatibleDC(NULL) : NULL;
	ms = ((bw + 15) >> 4) << 1;
	if (!m || (mask = (BYTE*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (DWORD) ms * bh)) == NULL)
		goto out;
	om = SelectObject(m, ba);
	dc_read(dc, m, &box);
	if (!play(dc, ctx))
		goto out;
	SelectObject(m, bb);
	dc_read(dc, m, &box);
	play(dc, ctx);                                /* the pixels back */
	SelectObject(m, om);
	om = NULL;
	GdiFlush();
	for (y = 0 ; y < bh ; y++)
	{
		const DWORD* ra = (const DWORD*) pa + (DWORD) bw * y;
		const DWORD* rb = (const DWORD*) pb + (DWORD) bw * y;
		BYTE* rm = mask + ms * y;
		for (x = 0 ; x < bw ; x++)
			if ((ra[x] ^ rb[x]) & 0xFFFFFF)
				rm[x >> 3] |= (BYTE) (0x80 >> (x & 7));
	}
	/* not filled (no memory): FALSE, and 95 plays the record (its 8x8 tile) - the two plays left every pixel as it was */
	if ((mb = CreateBitmap(bw, bh, 1, 1, mask)) != NULL
			&& (rgn = mask_region(mb, bw, bh, box.left, box.top, TRUE)) != NULL)
		ok = fill_region(dc, rgn, b, f, porg);
out:
	if (om)
		SelectObject(m, om);
	if (m)
		DeleteDC(m);
	if (ba)
		DeleteObject(ba);
	if (bb)
		DeleteObject(bb);
	if (mb)
		DeleteObject(mb);
	if (rgn)
		DeleteObject(rgn);
	if (mask)
		HeapFree(GetProcessHeap(), 0, mask);
	return ok;
}

typedef struct { HANDLETABLE* ht; const void* rec; UINT n; } k95_mfplay;

static BOOL emr_invert(HDC dc, const void* ctx)
{
	const k95_mfplay* c = (const k95_mfplay*) ctx;
	return PlayEnhMetaFileRecord(dc, c->ht, (const ENHMETARECORD*) c->rec, c->n);
}

static BOOL wmr_invert(HDC dc, const void* ctx)
{
	const k95_mfplay* c = (const k95_mfplay*) ctx;
	return PlayMetaFileRecord(dc, c->ht, (METARECORD*) c->rec, c->n);
}

/* an EMF record KernelEx plays itself (*ret its answer), or FALSE */
static BOOL emr_play(HDC dc, HANDLETABLE* ht, const ENHMETARECORD* r, UINT n, BOOL* ret)
{
	if (!r || !ht || IsBadReadPtr(r, 8) || r->nSize < 8 || IsBadReadPtr(r, r->nSize))
		return FALSE;
	porg_record(ht, r);                          /* 95 plays these records as well */
	switch (r->iType)
	{
	case EMR_CREATEDIBPATTERNBRUSHPT:
	case EMR_CREATEMONOBRUSH:
	{
		const EMRCREATEDIBPATTERNBRUSHPT* e = (const EMRCREATEDIBPATTERNBRUSHPT*) r;
		const BITMAPINFOHEADER* bh;
		void* mem;
		HBITMAP bm;
		HBRUSH h;
		if (r->nSize < sizeof(*e) || e->ihBrush >= n || !mf_maker(dc) || e->cbBmi < sizeof(BITMAPINFOHEADER)
				|| e->offBmi > r->nSize || e->cbBmi > r->nSize - e->offBmi || e->offBits > r->nSize
				|| e->cbBits > r->nSize - e->offBits)
			return FALSE;
		bh = (const BITMAPINFOHEADER*) ((const BYTE*) r + e->offBmi);
		if (!big_pattern(bh) || (r->iType == EMR_CREATEMONOBRUSH && bh->biBitCount != 1))
			return FALSE;
		h = po_brush(bh, e->cbBmi, (const BYTE*) r + e->offBits, e->cbBits,
			r->iType == EMR_CREATEMONOBRUSH ? DIB_RGB_COLORS : e->iUsage, r->iType == EMR_CREATEMONOBRUSH ? 1 : 0,
			&mem, &bm);
		if (!h)
			return FALSE;
		ht->objectHandle[e->ihBrush] = h;
		po_add(ht, h, mem, bm);
		*ret = TRUE;
		return TRUE;
	}
	case EMR_BITBLT:
	case EMR_STRETCHBLT:
	{
		const EMRBITBLT* e = (const EMRBITBLT*) r;
		BYTE f;
		k95_pbrush* b;
		k95_mfplay c;
		EMRBITBLT* inv;
		POINT org;
		BOOL ok;
		if (r->nSize < sizeof(EMRBITBLT))
			return FALSE;
		f = (BYTE) (e->dwRop >> 16);
		if (!uses_pattern(f) || uses_source(f) || (b = dc_brush(dc, NULL)) == NULL)
			return FALSE;
		if ((inv = (EMRBITBLT*) HeapAlloc(GetProcessHeap(), 0, r->nSize)) == NULL)
		{
			pb_unlock();
			return FALSE;
		}
		memcpy(inv, r, r->nSize);
		inv->dwRop = DSTINVERT;
		c.ht = ht;
		c.rec = inv;
		c.n = n;
		ok = play_masked(dc, b, f, emr_invert, &c, porg_get(ht, &org) ? &org : NULL);
		pb_unlock();
		HeapFree(GetProcessHeap(), 0, inv);
		if (!ok)
			return FALSE;
		*ret = TRUE;
		return TRUE;
	}
	case EMR_DELETEOBJECT:
	{
		const EMRDELETEOBJECT* e = (const EMRDELETEOBJECT*) r;
		if (r->nSize < sizeof(*e) || e->ihObject >= n || !po_delete(ht, ht->objectHandle[e->ihObject]))
			return FALSE;
		ht->objectHandle[e->ihObject] = NULL;
		*ret = TRUE;
		return TRUE;
	}
	case EMR_EOF:
		po_purge(ht, n, 0);
		return FALSE;
	}
	return FALSE;
}

/* a WMF record KernelEx plays itself (*ret its answer), or FALSE */
static BOOL wmr_play(HDC dc, HANDLETABLE* ht, const METARECORD* r, UINT n, BOOL* ret)
{
	DWORD sz;
	if (!r || !ht || IsBadReadPtr(r, 6))
		return FALSE;
	sz = r->rdSize * 2;
	if (sz < 6 || IsBadReadPtr(r, sz))
		return FALSE;
	switch (r->rdFunction)
	{
	case META_DIBCREATEPATTERNBRUSH:
	{
		const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*) &r->rdParm[2];
		WORD style = r->rdParm[0], usage = r->rdParm[1];
		DWORD head, total;
		void* mem;
		HBITMAP bm;
		HBRUSH h;
		UINT k;
		if (sz < 10 + sizeof(BITMAPINFOHEADER) || !mf_maker(dc) || !wmf_pattern(style, bh)
				|| !dib_layout((const BITMAPINFO*) bh, usage, &head, &total) || total > sz - 10)
			return FALSE;
		for (k = 0 ; k < n && ht->objectHandle[k] ; k++)
			;
		if (k >= n)
			return FALSE;
		h = po_brush(bh, head, (const BYTE*) bh + head, total - head, usage, style == BS_PATTERN ? 2 : 0, &mem, &bm);
		if (!h)
			return FALSE;
		ht->objectHandle[k] = h;
		po_add(ht, h, mem, bm);
		*ret = TRUE;
		return TRUE;
	}
	case META_PATBLT:
	{
		DWORD rop;
		BYTE f;
		k95_pbrush* b;
		k95_mfplay c;
		METARECORD* inv;
		BOOL ok;
		if (sz < 18)
			return FALSE;
		rop = r->rdParm[0] | ((DWORD) r->rdParm[1] << 16);
		f = (BYTE) (rop >> 16);
		if (!uses_pattern(f) || uses_source(f) || (b = dc_brush(dc, NULL)) == NULL)
			return FALSE;
		if ((inv = (METARECORD*) HeapAlloc(GetProcessHeap(), 0, sz)) == NULL)
		{
			pb_unlock();
			return FALSE;
		}
		memcpy(inv, r, sz);
		inv->rdParm[0] = LOWORD(DSTINVERT);
		inv->rdParm[1] = HIWORD(DSTINVERT);
		c.ht = ht;
		c.rec = inv;
		c.n = n;
		ok = play_masked(dc, b, f, wmr_invert, &c, NULL);
		pb_unlock();
		HeapFree(GetProcessHeap(), 0, inv);
		if (!ok)
			return FALSE;
		*ret = TRUE;
		return TRUE;
	}
	case META_DELETEOBJECT:
		if (sz < 8 || r->rdParm[0] >= n || !po_delete(ht, ht->objectHandle[r->rdParm[0]]))
			return FALSE;
		ht->objectHandle[r->rdParm[0]] = NULL;
		*ret = TRUE;
		return TRUE;
	}
	return FALSE;
}

K95API("GDI32", BOOL, PlayEnhMetaFileRecord, 16, (HDC hdc, LPHANDLETABLE lpHandletable, const ENHMETARECORD* lpmr, UINT nHandles))
{
	BOOL r;
	if (emr_play(hdc, lpHandletable, lpmr, nHandles, &r))
		return r;
	return PlayEnhMetaFileRecord(hdc, lpHandletable, lpmr, nHandles);
}

K95API("GDI32", BOOL, PlayMetaFileRecord, 16, (HDC hdc, LPHANDLETABLE lpHandletable, LPMETARECORD lpMetaRecord, UINT nHandles))
{
	BOOL r;
	if (wmr_play(hdc, lpHandletable, lpMetaRecord, nHandles, &r))
		return r;
	return PlayMetaFileRecord(hdc, lpHandletable, lpMetaRecord, nHandles);
}

/* does the EMF have a brush record larger than 8x8? */
static int CALLBACK emf_scan(HDC dc, HANDLETABLE* ht, const ENHMETARECORD* r, int n, LPARAM lp)
{
	(void) dc; (void) ht; (void) n;
	if ((r->iType == EMR_CREATEDIBPATTERNBRUSHPT || r->iType == EMR_CREATEMONOBRUSH)
			&& r->nSize >= sizeof(EMRCREATEDIBPATTERNBRUSHPT))
	{
		const EMRCREATEDIBPATTERNBRUSHPT* e = (const EMRCREATEDIBPATTERNBRUSHPT*) r;
		if (e->cbBmi >= sizeof(BITMAPINFOHEADER) && r->nSize >= sizeof(BITMAPINFOHEADER)
				&& e->offBmi <= r->nSize - sizeof(BITMAPINFOHEADER)
				&& big_pattern((const BITMAPINFOHEADER*) ((const BYTE*) r + e->offBmi)))
		{
			*(BOOL*) lp = TRUE;
			return 0;
		}
	}
	return 1;
}

static int CALLBACK emf_player(HDC dc, HANDLETABLE* ht, const ENHMETARECORD* r, int n, LPARAM lp)
{
	BOOL ret;
	(void) lp;
	if (!emr_play(dc, ht, r, (UINT) n, &ret))
		PlayEnhMetaFileRecord(dc, ht, r, (UINT) n);
	return 1;
}

static int CALLBACK wmf_player(HDC dc, HANDLETABLE* ht, METARECORD* r, int n, LPARAM lp)
{
	BOOL ret;
	(void) lp;
	if (!wmr_play(dc, ht, r, (UINT) n, &ret))
		PlayMetaFileRecord(dc, ht, r, (UINT) n);
	return 1;
}

static DWORD po_start(void)
{
	return (DWORD) InterlockedExchangeAdd((LONG*) &po_seq_now, 0);
}

K95API("GDI32", BOOL, PlayEnhMetaFile, 12, (HDC hdc, HENHMETAFILE hemf, const RECT* lpRect))
{
	BOOL big = FALSE, r;
	DWORD seq, e;
	if (!hdc || !hemf || !mf_maker(hdc))
		return PlayEnhMetaFile(hdc, hemf, lpRect);
	e = GetLastError();
	EnumEnhMetaFile(NULL, hemf, emf_scan, &big, NULL);
	SetLastError(e);
	if (!big)
		return PlayEnhMetaFile(hdc, hemf, lpRect);
	seq = po_start();
	r = EnumEnhMetaFile(hdc, hemf, emf_player, NULL, lpRect);
	e = GetLastError();
	po_purge(NULL, 0, seq);
	SetLastError(e);
	return r;
}

K95API("GDI32", BOOL, EnumEnhMetaFile, 20, (HDC hdc, HENHMETAFILE hemf, ENHMFENUMPROC lpEnhMetaFunc, LPVOID lpData, const RECT* lpRect))
{
	DWORD seq = po_start(), e;
	BOOL r = EnumEnhMetaFile(hdc, hemf, lpEnhMetaFunc, lpData, lpRect);
	e = GetLastError();
	po_purge(NULL, 0, seq);
	SetLastError(e);
	return r;
}

/* does the WMF have a META_DIBCREATEPATTERNBRUSH KernelEx makes (wmf_pattern)? */
static BOOL wmf_big(HMETAFILE h)
{
	UINT n = GetMetaFileBitsEx(h, 0, NULL);
	BYTE* p;
	DWORD off, words;
	BOOL big = FALSE;
	if (n < 18 || (p = (BYTE*) HeapAlloc(GetProcessHeap(), 0, n)) == NULL)
		return FALSE;
	if (GetMetaFileBitsEx(h, n, p) == n)
		for (off = *(const WORD*) (p + 2) * 2 ; off + 6 <= n ; off += words * 2)
		{
			WORD fn = *(const WORD*) (p + off + 4);
			memcpy(&words, p + off, 4);
			if (words < 3 || words * 2 > n - off || fn == 0)
				break;
			if (fn == META_DIBCREATEPATTERNBRUSH && words * 2 >= 10 + sizeof(BITMAPINFOHEADER)
					&& wmf_pattern(*(const WORD*) (p + off + 6), (const BITMAPINFOHEADER*) (p + off + 10)))
			{
				big = TRUE;
				break;
			}
		}
	HeapFree(GetProcessHeap(), 0, p);
	return big;
}

K95API("GDI32", BOOL, PlayMetaFile, 8, (HDC hdc, HMETAFILE hmf))
{
	BOOL r;
	DWORD seq, e;
	if (!hdc || !hmf || !mf_maker(hdc))
		return PlayMetaFile(hdc, hmf);
	e = GetLastError();
	r = wmf_big(hmf);
	SetLastError(e);
	if (!r)
		return PlayMetaFile(hdc, hmf);
	seq = po_start();
	r = EnumMetaFile(hdc, hmf, wmf_player, 0);
	e = GetLastError();
	po_purge(NULL, 0, seq);
	SetLastError(e);
	return r;
}

K95API("GDI32", BOOL, EnumMetaFile, 16, (HDC hdc, HMETAFILE hmf, MFENUMPROC lpMetaFunc, LPARAM lParam))
{
	DWORD seq = po_start(), e;
	BOOL r = EnumMetaFile(hdc, hmf, lpMetaFunc, lParam);
	e = GetLastError();
	po_purge(NULL, 0, seq);
	SetLastError(e);
	return r;
}
