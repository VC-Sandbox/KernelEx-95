/*
 *  k98brush - pattern brushes (GPL v2): what the brush constructors accept and what every call that fills with a
 *  brush draws. Windows 98 SE makes pattern brushes from DIB sections and from bitmaps of any size and fills with the
 *  whole bitmap as the tile in FillRect and PatBlt (other calls: its top-left 8x8 pixels); Windows 95's 16-bit GDI
 *  refuses DIB sections and tiles only the top-left 8x8 pixels
 *  (KernelEx-95: apilibs/kexbases/k95/k95_brush.c). Run it on both and diff the logs: no handle or address is
 *  printed, only results and pixel counts.
 *
 *  Pixel lines: "tile" counts the pixels that are what the whole pattern (tiled from the brush origin, with the ROP)
 *  gives, "8x8" the ones that are what a tile of the pattern's top-left 8x8 pixels gives, "bg" the untouched ones,
 *  "other" the rest (pen outlines, rasterization), "sum" a checksum of the whole target. "solid" is the number of
 *  pixels the same call changes with a solid brush (the shape 95's GDI rasterizes, to tell its own differences apart).
 *
 *  Sections: [create] every constructor x bitmap kind x size (the program's bitmap deleted / its DIB freed before
 *  the fill), GetObject's LOGBRUSH; [fill] FillRect, PatBlt (pattern ROPs), Rectangle, RoundRect, Ellipse, Pie,
 *  Chord, Polygon, PolyPolygon, FillRgn, PaintRgn, ExtFloodFill, FloodFill with the brush selected, brush origin,
 *  clip region, viewport origin, MM_ANISOTROPIC, ROP2; [targets] 8-bit DIB and screen DDB targets; [window] class
 *  background brushes erased by DefWindowProcA/W, a window procedure's FillRect, a static control's
 *  WM_CTLCOLORSTATIC brush, all read back from the screen (tile alignment to the client area or to the screen);
 *  [invalid] bad arguments, each in a child process (a fault is logged, not fatal). Added later, after these so the
 *  older lines keep their places: [small] patterns of 4x4 to 64x3 pixels (98 fills a 3x5 one white); [window2] the
 *  static control and a DefWindowProcW class background scanned for their commonest colours and the best-matching
 *  8x8 / whole-pattern offsets (98 fills the static control with the whole pattern aligned to the parent's client
 *  area: offset 20,20); then [invalid2] (ExtFloodFill fill types, the CreateBrushIndirect(NULL) brush drawn,
 *  FillRect with NULL / bad rectangles), [dib8brush] (the large pattern's 8x8 corner as DDB, packed DIB and DIB
 *  section brushes on the 8-bit target), [diag] (the DC answers the old 8-bit expectation code relied on) and
 *  [invalid3] (what a new CreateCompatibleBitmap holds: [invalid] 31 fills from 1,1 of one). Then [small2]
 *  (8x7, 7x8, 7x9, 9x7, 9x9, 7x7: is "a side below 8 fills white" the rule?), [dib8ddb] (the 8x8 DDB through
 *  GetDIBits at 32..1 bits as packed DIB brushes on the 8-bit target: which gives 98's "dib8 ddb32 8x8" sums),
 *  [path] (FillPath, StrokeAndFillPath, SelectClipPath + PatBlt), [emf]/[wmf] (FillRect, PatBlt, Rectangle,
 *  FillRgn recorded into an enhanced and a Windows metafile: the brush records - whole bitmap or 8x8 corner - and
 *  the played-back pixels), [pklimit] (32-bit packed DIB brushes from 64x64 to 753x489, a FillRect recorded into
 *  both metafiles: where 95 stops making the brush and recording the whole pattern), [mfbrush] (the records of 24-,
 *  8- and 32-bit DIB sections and DDBs around that limit, and two shapes on the 8-bit target), [window3] (static
 *  controls of other styles, inside a child window, in a dialog, after SetWindowText) and, only with a printer name
 *  as second argument, [printer] (one page per brush printed
 *  into K98PRN.PRN beside the log: size and checksum; needs the same driver on both systems).
 *  Last, after every older line: [getobj], [wmfhdr] (round 7, the WMF dibpattern record's header fields) and
 *  [wmfbits] (round 8, that record's bits area: pixel part and the 24 bytes after it), then (round 10) [emfhdr]
 *  (the EMF brush record's fields and header), [wmfsize] (WMF dibpattern DIB area of 32-bit packed brushes from
 *  256x256 to 700x700: where the rounding to 32 bytes becomes 4096), [wmfpad] (the row padding of 24-bit style-3
 *  records of DDBs) and [mfplay] (metafiles of large brushes played back scaled, offset and through the
 *  EnumEnhMetaFile / EnumMetaFile callbacks).
 *  FillRect's return value is logged as "nonzero" / "0" (98's is 16-bit junk).
 *
 *  Usage: k98brush [log [printer]]       (default C:\K98BRUSH.LOG; [printer] only with a printer name)
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98brush.exe k98brush.c -lgdi32
 *  tools/k95brushtest.c builds it around KernelEx-95's functions for a run under wine.
 */
#ifndef WINVER
#define WINVER 0x0400
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TW 800
#define TH 600
#define TXT RGB(200, 30, 10)       /* text / background colours of the targets: monochrome patterns use them */
#define BKC RGB(20, 40, 220)

static FILE* g;
static char g_log[MAX_PATH], g_self[MAX_PATH];

#define LOG(...) do { fprintf(g, __VA_ARGS__); fflush(g); } while (0)

/********************************* 32-bit pixel buffers *********************************/

typedef struct { HDC dc; HBITMAP bm; HGDIOBJ old; DWORD* px; int w, h; } dib32;

static BOOL dib_new(dib32* d, int w, int h)
{
	BITMAPINFO bi;
	void* p = NULL;
	ZeroMemory(&bi, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	d->dc = CreateCompatibleDC(NULL);
	d->bm = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &p, NULL, 0);
	if (!d->dc || !d->bm)
		return FALSE;
	d->old = SelectObject(d->dc, d->bm);
	d->px = (DWORD*) p;
	d->w = w;
	d->h = h;
	SetTextColor(d->dc, TXT);
	SetBkColor(d->dc, BKC);
	return TRUE;
}

static void dib_free(dib32* d)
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

static DWORD px_rgb(COLORREF c)
{
	return (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c);
}

/********************************* patterns *********************************/

static COLORREF pat(int x, int y)
{
	return RGB((x * 7 + y) & 255, (y * 5 + x / 3) & 255, ((x + y) * 3 + 40) & 255);
}

static int pat_index(int x, int y, int n)
{
	return (x * 3 + y * 7 + (x * y) / 5) % n;
}

static RGBQUAD pal_colour(int i)
{
	RGBQUAD q;
	q.rgbRed = (BYTE) (i * 37 + 11);
	q.rgbGreen = (BYTE) (i * 91 + 60);
	q.rgbBlue = (BYTE) (i * 53 + 130);
	q.rgbReserved = 0;
	return q;
}

static int stride(int w, int bpp)
{
	return ((w * bpp + 31) / 32) * 4;
}

/* a packed DIB (header, colour table, bits) of the test pattern; usage DIB_PAL_COLORS: indices 0..19 */
static BITMAPINFO* make_packed(int w, int h, int bpp, BOOL topdown, UINT usage, DWORD* size)
{
	int ncol = bpp <= 8 ? 1 << bpp : 0, ent = usage == DIB_PAL_COLORS ? 2 : 4, s = stride(w, bpp), x, y;
	DWORD head = sizeof(BITMAPINFOHEADER) + ncol * ent;
	BYTE* p = (BYTE*) calloc(1, head + s * h + 16);
	BITMAPINFOHEADER* bh = (BITMAPINFOHEADER*) p;
	BYTE* bits = p + head;
	bh->biSize = sizeof(BITMAPINFOHEADER);
	bh->biWidth = w;
	bh->biHeight = topdown ? -h : h;
	bh->biPlanes = 1;
	bh->biBitCount = (WORD) bpp;
	for (x = 0 ; x < ncol ; x++)
	{
		if (usage == DIB_PAL_COLORS)
			((WORD*) (p + sizeof(BITMAPINFOHEADER)))[x] = (WORD) (x % 20);
		else
			((RGBQUAD*) (p + sizeof(BITMAPINFOHEADER)))[x] = pal_colour(x);
	}
	for (y = 0 ; y < h ; y++)
	{
		BYTE* row = bits + s * (topdown ? y : h - 1 - y);
		for (x = 0 ; x < w ; x++)
		{
			COLORREF c = pat(x, y);
			int i = ncol ? pat_index(x, y, ncol) : 0;
			switch (bpp)
			{
			case 1: if (i) row[x >> 3] |= 0x80 >> (x & 7); break;
			case 4: row[x >> 1] |= (BYTE) ((x & 1) ? i : i << 4); break;
			case 8: row[x] = (BYTE) i; break;
			case 16: *(WORD*) (row + 2 * x) = (WORD) (((GetRValue(c) >> 3) << 10) | ((GetGValue(c) >> 3) << 5) | (GetBValue(c) >> 3)); break;
			case 24: row[3 * x] = GetBValue(c); row[3 * x + 1] = GetGValue(c); row[3 * x + 2] = GetRValue(c); break;
			default: *(DWORD*) (row + 4 * x) = px_rgb(c);
			}
		}
	}
	if (size)
		*size = head + s * h;
	return (BITMAPINFO*) p;
}

enum { K_DIBSEC, K_DDB, K_MONO, K_PACKED, K_GLOBAL, K_IND_PATTERN, K_IND_DIBPT, K_IND_DIB, K_PALCOL, K_TOPDOWN };
static const char* const kind_name[] = { "dibsection", "ddb", "monoddb", "packedpt", "hglobal", "ind-pattern",
	"ind-dibpt", "ind-dib", "palcolors", "topdown" };

typedef struct
{
	HBRUSH br;
	DWORD err;
	int w, h;
	dib32 tile;          /* the pattern as drawn into a 32-bit DIB with TXT/BKC: what a fill should show */
	ULONG_PTR app;       /* what the program passed (lbHatch should name it) */
	char got[160];       /* GetObject's answer */
} pbrush;

/* make a brush of the kind from a w x h pattern of bpp bits; the program's bitmap / DIB is deleted / freed before
 * returning, as SUPERAntiSpyware may do */
static BOOL make_brush(pbrush* b, int kind, int w, int h, int bpp)
{
	HDC scr = GetDC(NULL);
	HBITMAP bm = NULL;
	BITMAPINFO* pk = NULL;
	HGLOBAL hg = NULL;
	DWORD size = 0;
	UINT usage = kind == K_PALCOL ? DIB_PAL_COLORS : DIB_RGB_COLORS;
	LOGBRUSH lb;
	int ret;
	ZeroMemory(b, sizeof(*b));
	b->w = w;
	b->h = h;
	if (!dib_new(&b->tile, w, h))
		return FALSE;
	if (kind == K_DIBSEC || kind == K_IND_PATTERN)
	{
		void* bits;
		pk = make_packed(w, h, bpp, FALSE, DIB_RGB_COLORS, &size);
		bm = CreateDIBSection(scr, pk, DIB_RGB_COLORS, &bits, NULL, 0);
		if (bm)
			memcpy(bits, (BYTE*) pk + (size - stride(w, bpp) * h), stride(w, bpp) * h);
		GdiFlush();
	}
	else if (kind == K_DDB || kind == K_MONO)
	{
		pk = make_packed(w, h, kind == K_MONO ? 1 : 32, FALSE, DIB_RGB_COLORS, &size);
		if (kind == K_MONO)
		{
			RGBQUAD* q = (RGBQUAD*) ((BYTE*) pk + sizeof(BITMAPINFOHEADER));
			q[0].rgbRed = q[0].rgbGreen = q[0].rgbBlue = 0;
			q[1].rgbRed = q[1].rgbGreen = q[1].rgbBlue = 255;
			bm = CreateBitmap(w, h, 1, 1, NULL);
		}
		else
			bm = CreateCompatibleBitmap(scr, w, h);
		if (bm)
			SetDIBits(scr, bm, 0, h, (BYTE*) pk + (size - stride(w, kind == K_MONO ? 1 : 32) * h), pk, DIB_RGB_COLORS);
	}
	else
		pk = make_packed(w, h, bpp, kind == K_TOPDOWN, usage, &size);
	/* the tile as it should be drawn */
	if (bm)
	{
		HDC s = CreateCompatibleDC(scr);
		HGDIOBJ o = SelectObject(s, bm);
		BitBlt(b->tile.dc, 0, 0, w, h, s, 0, 0, SRCCOPY);
		SelectObject(s, o);
		DeleteDC(s);
	}
	else
		StretchDIBits(b->tile.dc, 0, 0, w, h, 0, 0, w, h, (BYTE*) pk + (size - stride(w, bpp) * h), pk, usage, SRCCOPY);
	GdiFlush();
	SetLastError(0);
	switch (kind)
	{
	case K_DIBSEC: case K_DDB: case K_MONO:
		b->br = CreatePatternBrush(bm);
		b->app = (ULONG_PTR) bm;
		break;
	case K_PACKED: case K_PALCOL: case K_TOPDOWN:
		b->br = CreateDIBPatternBrushPt(pk, usage);
		b->app = (ULONG_PTR) pk;
		break;
	case K_GLOBAL: case K_IND_DIB:
		hg = GlobalAlloc(GMEM_MOVEABLE, size);
		memcpy(GlobalLock(hg), pk, size);
		GlobalUnlock(hg);
		if (kind == K_GLOBAL)
			b->br = CreateDIBPatternBrush(hg, usage);
		else
		{
			lb.lbStyle = BS_DIBPATTERN;
			lb.lbColor = usage;
			lb.lbHatch = (ULONG_PTR) hg;
			b->br = CreateBrushIndirect(&lb);
		}
		b->app = (ULONG_PTR) hg;
		break;
	case K_IND_PATTERN:
		lb.lbStyle = BS_PATTERN;
		lb.lbColor = 0;
		lb.lbHatch = (ULONG_PTR) bm;
		b->br = CreateBrushIndirect(&lb);
		b->app = (ULONG_PTR) bm;
		break;
	case K_IND_DIBPT:
		lb.lbStyle = BS_DIBPATTERNPT;
		lb.lbColor = usage;
		lb.lbHatch = (ULONG_PTR) pk;
		b->br = CreateBrushIndirect(&lb);
		b->app = (ULONG_PTR) pk;
		break;
	}
	b->err = GetLastError();
	if (b->br)
	{
		LOGBRUSH l;
		char wbuf[32];
		int rw;
		ZeroMemory(&l, sizeof(l));
		ret = GetObjectA(b->br, sizeof(l), &l);
		memset(wbuf, 0, sizeof(wbuf));
		rw = GetObjectW(b->br, sizeof(wbuf), wbuf);
		sprintf(b->got, "GetObject=%d/%d(null)/%d(W) style %u color %06lx hatch %s", ret, GetObjectA(b->br, 0, NULL), rw,
			l.lbStyle, l.lbColor, l.lbHatch == b->app ? "=app" : !l.lbHatch ? "0" : "other");
	}
	if (bm)
		DeleteObject(bm);
	if (hg)
		GlobalFree(hg);
	free(pk);
	ReleaseDC(NULL, scr);
	return TRUE;
}

static void free_brush(pbrush* b)
{
	if (b->br)
		DeleteObject(b->br);
	dib_free(&b->tile);
}

/********************************* targets and pixel checks *********************************/

enum { T_DIB32, T_DIB8, T_DDB };
static const char* const target_name[] = { "dib32", "dib8", "screenddb" };

typedef struct
{
	int kind;
	HDC dc;
	HBITMAP bm;
	HGDIOBJ old;
} target;

static dib32 g_bg, g_pre, g_out, g_exp, g_exp8;   /* background, before, after, expectations */
static RGBQUAD g_tab8[256];                       /* the colour table of the 8-bit DIB targets */

static BOOL target_new(target* t, int kind)
{
	HDC scr = GetDC(NULL);
	ZeroMemory(t, sizeof(*t));
	t->kind = kind;
	t->dc = CreateCompatibleDC(scr);
	if (kind == T_DDB)
		t->bm = CreateCompatibleBitmap(scr, TW, TH);
	else
	{
		struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi;
		void* p;
		int i;
		ZeroMemory(&bi, sizeof(bi));
		bi.h.biSize = sizeof(BITMAPINFOHEADER);
		bi.h.biWidth = TW;
		bi.h.biHeight = -TH;
		bi.h.biPlanes = 1;
		bi.h.biBitCount = kind == T_DIB8 ? 8 : 32;
		for (i = 0 ; i < 216 ; i++)
		{
			bi.c[i].rgbRed = (BYTE) ((i % 6) * 51);
			bi.c[i].rgbGreen = (BYTE) (((i / 6) % 6) * 51);
			bi.c[i].rgbBlue = (BYTE) ((i / 36) * 51);
		}
		for ( ; i < 256 ; i++)
			bi.c[i].rgbRed = bi.c[i].rgbGreen = bi.c[i].rgbBlue = (BYTE) ((i - 216) * 6 + 8);
		memcpy(g_tab8, bi.c, sizeof(g_tab8));
		t->bm = CreateDIBSection(scr, (BITMAPINFO*) &bi, DIB_RGB_COLORS, &p, NULL, 0);
	}
	ReleaseDC(NULL, scr);
	if (!t->dc || !t->bm)
		return FALSE;
	t->old = SelectObject(t->dc, t->bm);
	SetTextColor(t->dc, TXT);
	SetBkColor(t->dc, BKC);
	return TRUE;
}

static void target_free(target* t)
{
	SelectObject(t->dc, t->old);
	DeleteDC(t->dc);
	DeleteObject(t->bm);
}

static void read_dc(HDC dc, dib32* d)
{
	BitBlt(d->dc, 0, 0, d->w, d->h, dc, 0, 0, SRCCOPY);
	GdiFlush();
}

/* the colours d gets in a target of the kind (T_DIB32: unchanged; T_DIB8: an 8-bit DIB section with the targets'
 * colour table; T_DDB: the screen's format). The kind is given, not found out from the target DC: on Windows 95 the
 * DC questions this used (GetObjectType / GetCurrentObject(OBJ_BITMAP) / GetObject) did not lead to the 8-bit branch,
 * so 95's expectations stayed unquantized and 98's pixels on 95 were counted as "other" ([diag] logs the answers) */
static void quantize(dib32* d, int kind)
{
	HBITMAP bm;
	HDC m;
	HGDIOBJ o;
	if (kind == T_DIB32)
		return;
	m = CreateCompatibleDC(NULL);
	if (kind == T_DIB8)
	{
		struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi;
		void* p;
		ZeroMemory(&bi, sizeof(bi));
		bi.h.biSize = sizeof(BITMAPINFOHEADER);
		bi.h.biWidth = d->w;
		bi.h.biHeight = -d->h;
		bi.h.biPlanes = 1;
		bi.h.biBitCount = 8;
		memcpy(bi.c, g_tab8, sizeof(bi.c));
		bm = CreateDIBSection(m, (BITMAPINFO*) &bi, DIB_RGB_COLORS, &p, NULL, 0);
	}
	else
	{
		HDC scr = GetDC(NULL);
		bm = CreateCompatibleBitmap(scr, d->w, d->h);
		ReleaseDC(NULL, scr);
	}
	o = SelectObject(m, bm);
	BitBlt(m, 0, 0, d->w, d->h, d->dc, 0, 0, SRCCOPY);
	BitBlt(d->dc, 0, 0, d->w, d->h, m, 0, 0, SRCCOPY);
	GdiFlush();
	SelectObject(m, o);
	DeleteObject(bm);
	DeleteDC(m);
}

static DWORD rop_pd(BYTE f, DWORD p, DWORD d)
{
	DWORD r = 0;
	if (f & 0x01) r |= ~p & ~d;
	if (f & 0x02) r |= ~p & d;
	if (f & 0x10) r |= p & ~d;
	if (f & 0x20) r |= p & d;
	return r & 0xffffff;
}

static int mod(int a, int b)
{
	a %= b;
	return a < 0 ? a + b : a;
}

/* g_exp / g_exp8: g_pre with the whole pattern / its top-left 8x8 tiled from org (device), ROP3 function f */
static void expect(const pbrush* b, BYTE f, int ox, int oy, int kind)
{
	int x, y, w = b->w, h = b->h, w8 = w < 8 ? w : 8, h8 = h < 8 ? h : 8;
	for (y = 0 ; y < g_pre.h ; y++)
		for (x = 0 ; x < g_pre.w ; x++)
		{
			DWORD d = g_pre.px[y * g_pre.w + x] & 0xffffff;
			int tx = mod(x - ox, w), ty = mod(y - oy, h);
			g_exp.px[y * g_pre.w + x] = rop_pd(f, b->tile.px[ty * w + tx], d);
			tx = mod(x - ox, 8) % w8;
			ty = mod(y - oy, 8) % h8;
			g_exp8.px[y * g_pre.w + x] = rop_pd(f, b->tile.px[ty * w + tx], d);
		}
	quantize(&g_exp, kind);
	quantize(&g_exp8, kind);
}

/* compare g_out with the expectations; also the count of pixels that changed */
static void classify(char* s, const dib32* exp, const dib32* exp8)
{
	int i, n = g_out.w * g_out.h, t = 0, t8 = 0, bg = 0, o = 0;
	DWORD sum = 0;
	for (i = 0 ; i < n ; i++)
	{
		DWORD v = g_out.px[i] & 0xffffff, e = exp->px[i] & 0xffffff, e8 = exp8->px[i] & 0xffffff, p = g_pre.px[i] & 0xffffff;
		sum = sum * 31 + v;
		if (v == e && v != p)
			t++;
		else if (v == e8 && v != p)
			t8++;
		else if (v == p)
			bg++;
		else
			o++;
	}
	sprintf(s, "tile=%d 8x8=%d bg=%d other=%d sum=%08lx", t, t8, bg, o, sum);
}

static int changed(void)
{
	int i, n = g_out.w * g_out.h, c = 0;
	for (i = 0 ; i < n ; i++)
		if ((g_out.px[i] & 0xffffff) != (g_pre.px[i] & 0xffffff))
			c++;
	return c;
}

static void background(void)
{
	int x, y;
	for (y = 0 ; y < TH ; y++)
		for (x = 0 ; x < TW ; x++)
			g_bg.px[y * TW + x] = ((x / 4 + 9) & 255) << 16 | 0x5000 | ((y / 3 + 17) & 255);
}

/********************************* fills *********************************/

static const POINT star[5] = { { 400, 40 }, { 640, 560 }, { 60, 220 }, { 740, 220 }, { 160, 560 } };
static const POINT twosq[8] = { { 40, 40 }, { 380, 40 }, { 380, 300 }, { 40, 300 }, { 300, 200 }, { 760, 200 },
	{ 760, 560 }, { 300, 560 } };
static const INT twocnt[2] = { 4, 4 };

#define NOPS 38
#define NOPS2 44      /* [path] ops 38..43 (logged last) */

/* frame for the flood fills: a light grey square with a black frame */
static void flood_setup(HDC dc)
{
	RECT r = { 150, 100, 650, 500 };
	HBRUSH s = CreateSolidBrush(RGB(204, 204, 204));
	HGDIOBJ op, ob;
	FillRect(dc, &r, s);
	DeleteObject(s);
	op = SelectObject(dc, GetStockObject(BLACK_PEN));
	ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
	Rectangle(dc, 200, 150, 600, 450);
	SelectObject(dc, op);
	SelectObject(dc, ob);
}

/* op i on dc with brush br selected; *f the ROP3 function the fill uses, *org the brush origin (device units) */
static const char* do_op(int i, HDC dc, HBRUSH br, BYTE* f, POINT* org, int* ret, BOOL setup)
{
	static const char* const names[NOPS] = {
		"FillRect full", "FillRect part", "FillRect brushorg 5,7", "FillRect clip", "FillRect vporg 30,20",
		"FillRect aniso x2", "FillRect empty", "PatBlt PATCOPY", "PatBlt PATINVERT", "PatBlt DPa", "PatBlt Pn",
		"PatBlt DSTINVERT", "PatBlt negative w", "PatBlt brushorg 3,11", "Rectangle nullpen", "Rectangle blackpen",
		"Rectangle widepen", "Rectangle R2_XORPEN", "Rectangle R2_NOT", "RoundRect", "Ellipse nullpen",
		"Ellipse pen brushorg 9,2", "Pie", "Chord", "Polygon alternate", "Polygon winding", "PolyPolygon",
		"FillRgn ellipse", "FillRgn rect clip", "PaintRgn ellipse", "FillRgn vporg 30,20", "ExtFloodFill border",
		"ExtFloodFill surface", "FloodFill", "Rectangle aniso x2", "FillRect other brush selected",
		"Rectangle dashpen transparent", "Rectangle blackpen R2_XORPEN" };
	/* ops after NOPS: [path] only (the loops above stop at NOPS, so the older lines keep their places) */
	static const char* const names2[NOPS2 - NOPS] = {
		"FillPath rectangle", "FillPath ellipse", "StrokeAndFillPath rect blackpen", "FillPath polygon winding",
		"SelectClipPath + PatBlt PATCOPY", "FillPath aniso x2" };
	const char* nm = i < NOPS ? names[i] : names2[i - NOPS];
	RECT r;
	HRGN rg;
	HPEN pen = NULL;
	int sd;
	*f = 0xF0;
	org->x = org->y = 0;
	if (setup)
	{
		if (i >= 31 && i <= 33)
			flood_setup(dc);
		return nm;
	}
	sd = SaveDC(dc);
	SelectObject(dc, br);
	SelectObject(dc, GetStockObject(NULL_PEN));
	switch (i)
	{
	case 0: SetRect(&r, 0, 0, TW, TH); *ret = FillRect(dc, &r, br); break;
	case 1: SetRect(&r, 33, 17, 700, 555); *ret = FillRect(dc, &r, br); break;
	case 2: SetBrushOrgEx(dc, 5, 7, NULL); org->x = 5; org->y = 7; SetRect(&r, 0, 0, TW, TH); *ret = FillRect(dc, &r, br); break;
	case 3: IntersectClipRect(dc, 100, 90, 600, 500); SetRect(&r, 0, 0, TW, TH); *ret = FillRect(dc, &r, br); break;
	case 4: SetViewportOrgEx(dc, 30, 20, NULL); SetRect(&r, 0, 0, 400, 300); *ret = FillRect(dc, &r, br); break;
	case 5: SetMapMode(dc, MM_ANISOTROPIC); SetWindowExtEx(dc, 1, 1, NULL); SetViewportExtEx(dc, 2, 2, NULL);
		SetRect(&r, 10, 10, 300, 200); *ret = FillRect(dc, &r, br); break;
	case 6: SetRect(&r, 300, 300, 100, 100); *ret = FillRect(dc, &r, br); break;
	case 7: *ret = PatBlt(dc, 20, 30, 700, 500, PATCOPY); break;
	case 8: *f = 0x5A; *ret = PatBlt(dc, 20, 30, 700, 500, PATINVERT); break;
	case 9: *f = 0xA0; *ret = PatBlt(dc, 20, 30, 700, 500, 0x00A000C9); break;
	case 10: *f = 0x0F; *ret = PatBlt(dc, 20, 30, 700, 500, 0x000F0001); break;
	case 11: *f = 0x55; *ret = PatBlt(dc, 20, 30, 700, 500, DSTINVERT); break;
	case 12: *ret = PatBlt(dc, 700, 30, -600, 500, PATCOPY); break;
	case 13: SetBrushOrgEx(dc, 3, 11, NULL); org->x = 3; org->y = 11; *ret = PatBlt(dc, 20, 30, 700, 500, PATCOPY); break;
	case 14: *ret = Rectangle(dc, 50, 40, 750, 560); break;
	case 15: SelectObject(dc, GetStockObject(BLACK_PEN)); *ret = Rectangle(dc, 50, 40, 750, 560); break;
	case 16: pen = CreatePen(PS_SOLID, 5, RGB(255, 0, 0)); SelectObject(dc, pen); *ret = Rectangle(dc, 50, 40, 750, 560); break;
	case 17: *f = 0x5A; SetROP2(dc, R2_XORPEN); *ret = Rectangle(dc, 50, 40, 750, 560); break;
	case 18: *f = 0x55; SetROP2(dc, R2_NOT); *ret = Rectangle(dc, 50, 40, 750, 560); break;
	case 19: SelectObject(dc, GetStockObject(BLACK_PEN)); *ret = RoundRect(dc, 50, 40, 750, 560, 80, 60); break;
	case 20: *ret = Ellipse(dc, 50, 40, 750, 560); break;
	case 21: SelectObject(dc, GetStockObject(BLACK_PEN)); SetBrushOrgEx(dc, 9, 2, NULL); org->x = 9; org->y = 2;
		*ret = Ellipse(dc, 50, 40, 750, 560); break;
	case 22: SelectObject(dc, GetStockObject(BLACK_PEN)); *ret = Pie(dc, 50, 40, 750, 560, 700, 100, 100, 500); break;
	case 23: SelectObject(dc, GetStockObject(BLACK_PEN)); *ret = Chord(dc, 50, 40, 750, 560, 700, 100, 100, 500); break;
	case 24: SetPolyFillMode(dc, ALTERNATE); *ret = Polygon(dc, star, 5); break;
	case 25: SetPolyFillMode(dc, WINDING); *ret = Polygon(dc, star, 5); break;
	case 26: SelectObject(dc, GetStockObject(BLACK_PEN)); *ret = PolyPolygon(dc, twosq, twocnt, 2); break;
	case 27: rg = CreateEllipticRgn(50, 40, 750, 560); *ret = FillRgn(dc, rg, br); DeleteObject(rg); break;
	case 28: IntersectClipRect(dc, 100, 90, 600, 500); rg = CreateRectRgn(20, 30, 720, 530); *ret = FillRgn(dc, rg, br);
		DeleteObject(rg); break;
	case 29: rg = CreateEllipticRgn(50, 40, 750, 560); *ret = PaintRgn(dc, rg); DeleteObject(rg); break;
	case 30: SetViewportOrgEx(dc, 30, 20, NULL); rg = CreateEllipticRgn(0, 0, 600, 500); *ret = FillRgn(dc, rg, br);
		DeleteObject(rg); break;
	case 31: *ret = ExtFloodFill(dc, 300, 300, RGB(0, 0, 0), FLOODFILLBORDER); break;
	case 32: *ret = ExtFloodFill(dc, 300, 300, GetPixel(dc, 300, 300), FLOODFILLSURFACE); break;
	case 33: *ret = FloodFill(dc, 300, 300, RGB(0, 0, 0)); break;
	case 34: SetMapMode(dc, MM_ANISOTROPIC); SetWindowExtEx(dc, 1, 1, NULL); SetViewportExtEx(dc, 2, 2, NULL);
		*ret = Rectangle(dc, 10, 10, 300, 200); break;
	case 35: SelectObject(dc, GetStockObject(GRAY_BRUSH)); SetRect(&r, 0, 0, TW, TH); *ret = FillRect(dc, &r, br); break;
	case 36: pen = CreatePen(PS_DASH, 1, RGB(0, 0, 0)); SelectObject(dc, pen); SetBkMode(dc, TRANSPARENT);
		*ret = Rectangle(dc, 50, 40, 750, 560); break;
	case 37: *f = 0x5A; SelectObject(dc, GetStockObject(BLACK_PEN)); SetROP2(dc, R2_XORPEN);
		*ret = Rectangle(dc, 50, 40, 750, 560); break;
	/* [path]: the shape is drawn into a path (nothing drawn), then the path filled with the selected brush */
	case 38: BeginPath(dc); Rectangle(dc, 50, 40, 750, 560); EndPath(dc); *ret = FillPath(dc); break;
	case 39: BeginPath(dc); Ellipse(dc, 50, 40, 750, 560); EndPath(dc); *ret = FillPath(dc); break;
	case 40: SelectObject(dc, GetStockObject(BLACK_PEN)); BeginPath(dc); Rectangle(dc, 50, 40, 750, 560); EndPath(dc);
		*ret = StrokeAndFillPath(dc); break;
	case 41: SetPolyFillMode(dc, WINDING); BeginPath(dc); Polygon(dc, star, 5); EndPath(dc); *ret = FillPath(dc); break;
	case 42: BeginPath(dc); Ellipse(dc, 50, 40, 750, 560); EndPath(dc); SelectClipPath(dc, RGN_COPY);
		*ret = PatBlt(dc, 20, 30, 700, 500, PATCOPY); break;
	case 43: SetMapMode(dc, MM_ANISOTROPIC); SetWindowExtEx(dc, 1, 1, NULL); SetViewportExtEx(dc, 2, 2, NULL);
		BeginPath(dc); Rectangle(dc, 10, 10, 300, 200); EndPath(dc); *ret = FillPath(dc); break;
	}
	RestoreDC(dc, sd);
	if (pen)
		DeleteObject(pen);
	return nm;
}

/* one op on target t with brush b and with a solid brush; a log line */
static void run_op(target* t, const pbrush* b, const char* bname, int i)
{
	HBRUSH solid = CreateSolidBrush(RGB(255, 0, 255));
	BYTE f;
	POINT org;
	int ret = -7, sret = -7, sch;
	const char* name;
	char s[128];
	/* the solid brush: the shape the system rasterizes */
	BitBlt(t->dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
	do_op(i, t->dc, solid, &f, &org, &sret, TRUE);
	read_dc(t->dc, &g_pre);
	do_op(i, t->dc, solid, &f, &org, &sret, FALSE);
	read_dc(t->dc, &g_out);
	sch = changed();
	DeleteObject(solid);
	/* the pattern brush */
	BitBlt(t->dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
	name = do_op(i, t->dc, b->br, &f, &org, &ret, TRUE);
	read_dc(t->dc, &g_pre);
	SetLastError(0);
	do_op(i, t->dc, b->br, &f, &org, &ret, FALSE);
	read_dc(t->dc, &g_out);
	expect(b, f, org.x, org.y, t->kind);
	classify(s, &g_exp, &g_exp8);
	if (!strncmp(name, "FillRect", 8))
		/* 98's FillRect returns 16-bit USER's junk (varying, nonzero): programs only test it for 0 */
		LOG("  %-10s %-12s %-30s ret %s (solid %s, solid changed %d) %s\n", target_name[t->kind], bname, name,
			ret ? "nonzero" : "0", sret ? "nonzero" : "0", sch, s);
	else
		LOG("  %-10s %-12s %-30s ret %d (solid %d, solid changed %d) %s\n", target_name[t->kind], bname, name, ret, sret, sch, s);
}

/********************************* sections *********************************/

static void sec_create(void)
{
	static const int sz[][2] = { { 3, 5 }, { 8, 8 }, { 16, 16 }, { 64, 64 }, { 128, 96 }, { 753, 489 } };
	static const struct { int kind, bpp; } kinds[] = {
		{ K_DIBSEC, 1 }, { K_DIBSEC, 4 }, { K_DIBSEC, 8 }, { K_DIBSEC, 16 }, { K_DIBSEC, 24 }, { K_DIBSEC, 32 },
		{ K_DDB, 32 }, { K_MONO, 1 },
		{ K_PACKED, 1 }, { K_PACKED, 4 }, { K_PACKED, 8 }, { K_PACKED, 16 }, { K_PACKED, 24 }, { K_PACKED, 32 },
		{ K_TOPDOWN, 32 }, { K_PALCOL, 8 }, { K_GLOBAL, 8 }, { K_IND_PATTERN, 32 }, { K_IND_DIBPT, 24 }, { K_IND_DIB, 4 } };
	target t;
	unsigned k, i;
	LOG("[create] brush, GetObject, FillRect of the whole 800x600 32-bit target after the bitmap/DIB is gone\n");
	if (!target_new(&t, T_DIB32))
		return;
	for (k = 0 ; k < sizeof(kinds) / sizeof(kinds[0]) ; k++)
		for (i = 0 ; i < sizeof(sz) / sizeof(sz[0]) ; i++)
		{
			pbrush b;
			char nm[40];
			make_brush(&b, kinds[k].kind, sz[i][0], sz[i][1], kinds[k].bpp);
			sprintf(nm, "%s/%d %dx%d", kind_name[kinds[k].kind], kinds[k].bpp, sz[i][0], sz[i][1]);
			LOG(" %-26s brush %s err %lu %s\n", nm, b.br ? "ok" : "NULL", b.err, b.got);
			if (b.br)
				run_op(&t, &b, "", 0);
			if (b.br)
			{
				BOOL d1, d2;
				HBRUSH h = b.br;
				d1 = DeleteObject(h);
				LOG("    DeleteObject %d type after %lu\n", d1, GetObjectType(h));
				d2 = DeleteObject(h);
				(void) d2;
				b.br = NULL;
			}
			free_brush(&b);
		}
	target_free(&t);
}

static void sec_fill(void)
{
	static const struct { int kind, bpp, w, h; const char* name; } br[] = {
		{ K_DIBSEC, 32, 753, 489, "dibsec753" }, { K_DDB, 32, 64, 64, "ddb64" }, { K_PACKED, 8, 128, 96, "packed8" },
		{ K_MONO, 1, 16, 16, "mono16" }, { K_GLOBAL, 24, 40, 24, "global24" }, { K_PALCOL, 8, 16, 16, "palcol16" },
		{ K_IND_PATTERN, 4, 16, 16, "indpat4" }, { K_DIBSEC, 32, 8, 8, "dibsec8" }, { K_DDB, 32, 3, 5, "ddb3x5" } };
	target t;
	unsigned k;
	int i;
	LOG("[fill] each call with the brush selected (32-bit DIB target)\n");
	if (!target_new(&t, T_DIB32))
		return;
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
	{
		pbrush b;
		make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
		if (!b.br)
			LOG("  %s: no brush\n", br[k].name);
		else
			for (i = 0 ; i < NOPS ; i++)
				if (k < 4 || i == 0 || i == 7 || i == 8 || i == 15 || i == 20 || i == 27 || i == 31)
					run_op(&t, &b, br[k].name, i);
		free_brush(&b);
	}
	target_free(&t);
}

static void sec_targets(void)
{
	int tk, i;
	static const int ops[] = { 0, 2, 8, 15, 20, 27, 31 };
	LOG("[targets] 8-bit DIB section and screen DDB targets\n");
	for (tk = T_DIB8 ; tk <= T_DDB ; tk++)
	{
		target t;
		pbrush b, m;
		if (!target_new(&t, tk))
			continue;
		make_brush(&b, K_DIBSEC, 753, 489, 32);
		make_brush(&m, K_MONO, 16, 16, 1);
		for (i = 0 ; i < (int) (sizeof(ops) / sizeof(ops[0])) ; i++)
		{
			if (b.br)
				run_op(&t, &b, "dibsec753", ops[i]);
			if (m.br)
				run_op(&t, &m, "mono16", ops[i]);
		}
		free_brush(&b);
		free_brush(&m);
		target_free(&t);
	}
}

/********************************* windows *********************************/

#define WX 37
#define WY 23
#define WW 400
#define WH 300

static HBRUSH g_ctl_brush;

static LRESULT CALLBACK proc_fill(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
	if (m == WM_ERASEBKGND)
	{
		RECT r;
		GetClientRect(w, &r);
		FillRect((HDC) wp, &r, (HBRUSH) GetClassLongA(w, GCL_HBRBACKGROUND));
		return 1;
	}
	return DefWindowProcA(w, m, wp, lp);
}

static LRESULT CALLBACK proc_ctl(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
	if (m == WM_CTLCOLORSTATIC)
	{
		SetBkMode((HDC) wp, TRANSPARENT);
		return (LRESULT) g_ctl_brush;
	}
	return DefWindowProcA(w, m, wp, lp);
}

static void pump(void)
{
	MSG msg;
	DWORD t = GetTickCount();
	while (GetTickCount() - t < 400)
	{
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessageA(&msg);
		}
		Sleep(20);
	}
}

/* the client area of hwnd (or of its child) compared with the pattern tiled from the client origin and from the
 * screen origin */
static void window_check(HWND hwnd, const pbrush* b, const char* what, int cx, int cy, int cw, int ch)
{
	HDC dc = GetDC(hwnd);
	dib32 out, pre, e, e8;
	char s1[128], s2[128];
	int i;
	POINT sp = { cx, cy };
	ClientToScreen(hwnd, &sp);
	if (!dib_new(&out, cw, ch) || !dib_new(&pre, cw, ch) || !dib_new(&e, cw, ch) || !dib_new(&e8, cw, ch))
	{
		ReleaseDC(hwnd, dc);
		return;
	}
	BitBlt(out.dc, 0, 0, cw, ch, dc, cx, cy, SRCCOPY);
	GdiFlush();
	/* g_* are TW x TH: use the top-left part */
	for (i = 0 ; i < 2 ; i++)
	{
		int x, y, ox = i ? -sp.x : 0, oy = i ? -sp.y : 0;
		for (y = 0 ; y < ch ; y++)
			for (x = 0 ; x < cw ; x++)
			{
				int tx = mod(x - ox, b->w), ty = mod(y - oy, b->h);
				e.px[y * cw + x] = b->tile.px[ty * b->w + tx];
				tx = mod(x - ox, 8) % (b->w < 8 ? b->w : 8);
				ty = mod(y - oy, 8) % (b->h < 8 ? b->h : 8);
				e8.px[y * cw + x] = b->tile.px[ty * b->w + tx];
				pre.px[y * cw + x] = 0x00fefdfc;      /* nothing is "untouched" here */
			}
		quantize(&e, T_DDB);
		quantize(&e8, T_DDB);
		{
			/* classify against e / e8 with pre = an impossible colour */
			int n = cw * ch, t = 0, t8 = 0, o = 0;
			for (x = 0 ; x < n ; x++)
			{
				DWORD v = out.px[x] & 0xffffff;
				if (v == (e.px[x] & 0xffffff))
					t++;
				else if (v == (e8.px[x] & 0xffffff))
					t8++;
				else
					o++;
			}
			sprintf(i ? s2 : s1, "tile=%d 8x8=%d other=%d", t, t8, o);
		}
	}
	LOG("  %-34s %dx%d client-aligned: %s | screen-aligned: %s\n", what, cw, ch, s1, s2);
	dib_free(&out);
	dib_free(&pre);
	dib_free(&e);
	dib_free(&e8);
	ReleaseDC(hwnd, dc);
}

static void sec_window(void)
{
	static const struct { int kind, bpp, w, h; const char* name; } br[] = {
		{ K_DIBSEC, 32, 753, 489, "dibsec753" }, { K_DDB, 32, 64, 64, "ddb64" }, { K_PACKED, 8, 37, 29, "packed37x29" } };
	static const char* const vname[4] = { "class brush, DefWindowProcA", "WM_ERASEBKGND FillRect(class brush)",
		"class brush, DefWindowProcW", "static WM_CTLCOLORSTATIC" };
	unsigned k;
	int v;
	HINSTANCE hi = GetModuleHandleA(NULL);
	LOG("[window] client area at screen %d,%d, %dx%d (a new brush for each window: UnregisterClass deletes it)\n",
		WX, WY, WW, WH);
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
		for (v = 0 ; v < 4 ; v++)
		{
			pbrush b;
			HWND w = NULL, st = NULL;
			char cn[32], line[96];
			WCHAR cnw[32];
			make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
			sprintf(line, "%s %s", br[k].name, vname[v]);
			if (!b.br)
			{
				LOG("  %s: no brush\n", line);
				free_brush(&b);
				continue;
			}
			sprintf(cn, "k98brush%u_%d", k, v);
			MultiByteToWideChar(CP_ACP, 0, cn, -1, cnw, 32);
			if (v == 2)
			{
				WNDCLASSW wc;
				ZeroMemory(&wc, sizeof(wc));
				wc.lpfnWndProc = DefWindowProcW;
				wc.hInstance = hi;
				wc.hbrBackground = b.br;
				wc.lpszClassName = cnw;
				if (RegisterClassW(&wc))
					w = CreateWindowExW(WS_EX_TOPMOST, cnw, L"", WS_POPUP | WS_VISIBLE, WX, WY, WW, WH, NULL, NULL, hi, NULL);
			}
			else
			{
				WNDCLASSA wc;
				ZeroMemory(&wc, sizeof(wc));
				wc.lpfnWndProc = v == 0 ? DefWindowProcA : v == 1 ? proc_fill : proc_ctl;
				wc.hInstance = hi;
				wc.hbrBackground = v == 3 ? (HBRUSH) GetStockObject(WHITE_BRUSH) : b.br;
				wc.lpszClassName = cn;
				g_ctl_brush = b.br;
				if (RegisterClassA(&wc))
					w = CreateWindowExA(WS_EX_TOPMOST, cn, "", WS_POPUP | WS_VISIBLE, WX, WY, WW, WH, NULL, NULL, hi, NULL);
				if (w && v == 3)
					st = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT, 20, 20, 300, 200, w, NULL, hi, NULL);
			}
			if (!w || (v == 3 && !st))
				LOG("  %s: no window (%lu)\n", line, GetLastError());
			else
			{
				UpdateWindow(w);
				pump();
				if (v == 3)
					window_check(st, &b, line, 0, 0, 300, 200);
				else
					window_check(w, &b, line, 0, 0, WW, WH);
			}
			if (w)
				DestroyWindow(w);
			if (v == 2)
				UnregisterClassW(cnw, hi);
			else
				UnregisterClassA(cn, hi);
			if (v != 3)
				b.br = NULL;      /* the class owned it */
			free_brush(&b);
		}
}

/********************************* invalid arguments *********************************/

#define NINV 39        /* [invalid]: 0..38 */
#define NINV2 53       /* [invalid2]: 39..52 */
#define NINV3 54       /* [invalid3] (logged last): 53 */

static const char* volatile g_what = "?";   /* volatile: set before each call that may fault */
static const char* g_inv_out;

/* a fault in the call is logged (no system fault dialog: the parent would wait for it) */
static LONG WINAPI inv_fault(EXCEPTION_POINTERS* ep)
{
	FILE* o = fopen(g_inv_out, "w");
	if (o)
	{
		fprintf(o, "%-46s fault %08lx\n", g_what, ep->ExceptionRecord->ExceptionCode);
		fclose(o);
	}
	ExitProcess(3);
	return EXCEPTION_EXECUTE_HANDLER;
}

static void inv_child(int n, const char* out)
{
	FILE* o;
	HDC scr = GetDC(NULL), dc = CreateCompatibleDC(scr);
	HBITMAP bm = CreateCompatibleBitmap(scr, 16, 16), area = CreateCompatibleBitmap(scr, 64, 64);
	DWORD pk_size = 0;
	BITMAPINFO* pk = make_packed(16, 16, 32, FALSE, DIB_RGB_COLORS, &pk_size);
	BITMAPINFO* pk8 = make_packed(16, 16, 8, FALSE, DIB_RGB_COLORS, NULL);
	HGLOBAL hg = NULL;
	pbrush pb;
	LOGBRUSH lb;
	LONG_PTR r = 0;
	int kind = 0;   /* 0: brush (ok/NULL), 1: number */
	BYTE buf[64];
	RECT rc = { 0, 0, 32, 32 };
	HRGN rg = CreateRectRgn(0, 0, 10, 10);
	SelectObject(dc, area);
	make_brush(&pb, K_DIBSEC, 64, 64, 32);
	g_inv_out = out;
	SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
	SetUnhandledExceptionFilter(inv_fault);
	ZeroMemory(&lb, sizeof(lb));
	memset(buf, 0xcc, sizeof(buf));
	SetLastError(0);
	switch (n)
	{
	case 0: g_what = "CreatePatternBrush(NULL)"; r = (LONG_PTR) CreatePatternBrush(NULL); break;
	case 1: g_what = "CreatePatternBrush(0x1234)"; r = (LONG_PTR) CreatePatternBrush((HBITMAP) 0x1234); break;
	case 2: g_what = "CreatePatternBrush(stock brush)"; r = (LONG_PTR) CreatePatternBrush((HBITMAP) GetStockObject(BLACK_BRUSH)); break;
	case 3: g_what = "CreatePatternBrush(deleted bitmap)"; DeleteObject(bm); r = (LONG_PTR) CreatePatternBrush(bm); break;
	case 4: g_what = "CreatePatternBrush(bitmap selected in a DC)"; SelectObject(dc, bm); r = (LONG_PTR) CreatePatternBrush(bm); break;
	case 5: g_what = "CreateDIBPatternBrushPt(NULL)"; r = (LONG_PTR) CreateDIBPatternBrushPt(NULL, DIB_RGB_COLORS); break;
	case 6: g_what = "CreateDIBPatternBrushPt(usage 2)"; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, 2); break;
	case 7: g_what = "CreateDIBPatternBrushPt(usage 7)"; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, 7); break;
	case 8: g_what = "CreateDIBPatternBrushPt(32 bpp PAL_COLORS)"; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, DIB_PAL_COLORS); break;
	case 9: g_what = "CreateDIBPatternBrushPt(biSize 0)"; pk->bmiHeader.biSize = 0; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, 0); break;
	case 10: g_what = "CreateDIBPatternBrushPt(biBitCount 3)"; pk->bmiHeader.biBitCount = 3; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, 0); break;
	case 11: g_what = "CreateDIBPatternBrushPt(biWidth 0)"; pk->bmiHeader.biWidth = 0; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, 0); break;
	case 12: g_what = "CreateDIBPatternBrushPt(biHeight 0)"; pk->bmiHeader.biHeight = 0; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, 0); break;
	case 13: g_what = "CreateDIBPatternBrushPt(biPlanes 2)"; pk->bmiHeader.biPlanes = 2; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, 0); break;
	case 14: g_what = "CreateDIBPatternBrushPt(8 bpp BI_RLE8)"; pk8->bmiHeader.biCompression = BI_RLE8; r = (LONG_PTR) CreateDIBPatternBrushPt(pk8, 0); break;
	case 15: g_what = "CreateDIBPatternBrushPt(biWidth -16)"; pk->bmiHeader.biWidth = -16; r = (LONG_PTR) CreateDIBPatternBrushPt(pk, 0); break;
	case 16: g_what = "CreateDIBPatternBrush(NULL)"; r = (LONG_PTR) CreateDIBPatternBrush(NULL, 0); break;
	case 17: g_what = "CreateDIBPatternBrush(0x1234)"; r = (LONG_PTR) CreateDIBPatternBrush((HGLOBAL) 0x1234, 0); break;
	case 18: g_what = "CreateBrushIndirect(NULL)"; r = (LONG_PTR) CreateBrushIndirect(NULL); break;
	case 19: g_what = "CreateBrushIndirect(BS_PATTERN 0)"; lb.lbStyle = BS_PATTERN; r = (LONG_PTR) CreateBrushIndirect(&lb); break;
	case 20: g_what = "CreateBrushIndirect(BS_DIBPATTERNPT 0)"; lb.lbStyle = BS_DIBPATTERNPT; r = (LONG_PTR) CreateBrushIndirect(&lb); break;
	case 21: g_what = "CreateBrushIndirect(BS_DIBPATTERN 0)"; lb.lbStyle = BS_DIBPATTERN; r = (LONG_PTR) CreateBrushIndirect(&lb); break;
	case 22: g_what = "CreateBrushIndirect(style 99)"; lb.lbStyle = 99; r = (LONG_PTR) CreateBrushIndirect(&lb); break;
	case 23: g_what = "CreateBrushIndirect(BS_DIBPATTERNPT usage 2)"; lb.lbStyle = BS_DIBPATTERNPT; lb.lbColor = 2;
		lb.lbHatch = (ULONG_PTR) pk; r = (LONG_PTR) CreateBrushIndirect(&lb); break;
	case 24: g_what = "GetObjectA(pattern brush, 4)"; kind = 1; r = GetObjectA(pb.br, 4, buf); break;
	case 25: g_what = "GetObjectA(pattern brush, 64)"; kind = 1; r = GetObjectA(pb.br, 64, buf); break;
	case 26: g_what = "FillRect(dc, NULL, pattern brush)"; kind = 3; r = FillRect(dc, NULL, pb.br); break;
	case 27: g_what = "FillRect(NULL, rect, pattern brush)"; kind = 3; r = FillRect(NULL, &rc, pb.br); break;
	case 28: g_what = "PatBlt(NULL dc) pattern"; kind = 1; r = PatBlt(NULL, 0, 0, 8, 8, PATCOPY); break;
	case 29: g_what = "FillRgn(dc, NULL, pattern brush)"; kind = 1; r = FillRgn(dc, NULL, pb.br); break;
	case 30: g_what = "FillRgn(dc, rgn, NULL)"; kind = 1; r = FillRgn(dc, rg, NULL); break;
	case 31: g_what = "ExtFloodFill(type 5) pattern"; kind = 1; SelectObject(dc, pb.br); r = ExtFloodFill(dc, 1, 1, 0, 5); break;
	case 32: g_what = "Polygon(1 point) pattern"; kind = 1; { POINT p = { 3, 3 }; SelectObject(dc, pb.br); r = Polygon(dc, &p, 1); } break;
	case 33: g_what = "DeleteObject(pattern brush) twice"; kind = 1; DeleteObject(pb.br); r = DeleteObject(pb.br); pb.br = NULL; break;
	/* later additions (logged after the first 34) */
	case 34: g_what = "CreateBrushIndirect(NULL), its LOGBRUSH"; kind = 2; r = (LONG_PTR) CreateBrushIndirect(NULL); break;
	case 35: g_what = "CreateBrushIndirect(BS_DIBPATTERN usage 2)"; lb.lbStyle = BS_DIBPATTERN; lb.lbColor = 2;
		hg = GlobalAlloc(GMEM_MOVEABLE, pk_size); memcpy(GlobalLock(hg), pk, pk_size); GlobalUnlock(hg);
		lb.lbHatch = (ULONG_PTR) hg; r = (LONG_PTR) CreateBrushIndirect(&lb); break;
	case 36: g_what = "CreateBrushIndirect(BS_DIBPATTERNPT 0x10000)"; lb.lbStyle = BS_DIBPATTERNPT; lb.lbColor = 0x10000;
		lb.lbHatch = (ULONG_PTR) pk; r = (LONG_PTR) CreateBrushIndirect(&lb); break;
	case 37: g_what = "FillRect(dc, NULL, solid brush)"; kind = 3; r = FillRect(dc, NULL, (HBRUSH) GetStockObject(GRAY_BRUSH)); break;
	case 38: g_what = "FillRect(dc, NULL, pattern brush), pixels"; kind = 4; PatBlt(dc, 0, 0, 64, 64, WHITENESS);
		r = FillRect(dc, NULL, pb.br); break;
	/* [invalid2]: ExtFloodFill's fill type (31: 98 answers 1 for type 5 with a pattern brush, 95 0) on a black
	 * area from a black pixel with colour 0 - a surface fill fills it all (1, 4096 changed), a border fill nothing
	 * (0) -, with a solid brush and with the pattern brush; the type is a UINT and 98's GDI is 16-bit */
	case 39: g_what = "ExtFloodFill(type 2) solid, pixels"; kind = 5; break;
	case 40: g_what = "ExtFloodFill(type 3) solid, pixels"; kind = 5; break;
	case 41: g_what = "ExtFloodFill(type 5) solid, pixels"; kind = 5; break;
	case 42: g_what = "ExtFloodFill(type 0x10000) solid, pixels"; kind = 5; break;
	case 43: g_what = "ExtFloodFill(type 0x10001) solid, pixels"; kind = 5; break;
	case 44: g_what = "ExtFloodFill(type 5) pattern, pixels"; kind = 5; break;
	case 45: g_what = "ExtFloodFill(type 0) solid, pixels"; kind = 5; break;
	case 46: g_what = "ExtFloodFill(type 1) solid, pixels"; kind = 5; break;
	/* the brush CreateBrushIndirect(NULL) makes on 98 (34: style 0x1000), drawn: PatBlt PATCOPY on white */
	case 47: g_what = "CreateBrushIndirect(NULL), PatBlt pixels"; kind = 6; r = (LONG_PTR) CreateBrushIndirect(NULL); break;
	case 48: g_what = "CreateDIBPatternBrush(usage 2)"; hg = GlobalAlloc(GMEM_MOVEABLE, pk_size);
		memcpy(GlobalLock(hg), pk, pk_size); GlobalUnlock(hg); r = (LONG_PTR) CreateDIBPatternBrush(hg, 2); break;
	case 49: g_what = "FillRect(dc, NULL, NULL brush)"; kind = 3; r = FillRect(dc, NULL, NULL); break;
	case 50: g_what = "FillRect(NULL, NULL, solid brush)"; kind = 3; r = FillRect(NULL, NULL, (HBRUSH) GetStockObject(GRAY_BRUSH)); break;
	case 51: g_what = "FillRect(dc, bad pointer, solid brush)"; kind = 3; r = FillRect(dc, (const RECT*) 0x10, (HBRUSH) GetStockObject(GRAY_BRUSH)); break;
	case 52: g_what = "CreateBrushIndirect(bad pointer)"; r = (LONG_PTR) CreateBrushIndirect((const LOGBRUSH*) 0x10); break;
	/* [invalid3]: 31 fills from 1,1 of a new 64x64 CreateCompatibleBitmap nothing else drew in (98 1, 95 0) while
	 * 39-46 (the same fill on a BLACKNESS area) match: what is in such a new bitmap - pixels not black, 1,1's colour */
	case 53: g_what = "new CreateCompatibleBitmap 64x64, pixels"; kind = 7; break;
	}
	if (kind == 5)
	{
		/* ExtFloodFill: n 39-46 */
		static const UINT ty[8] = { 2, 3, 5, 0x10000, 0x10001, 5, 0, 1 };
		PatBlt(dc, 0, 0, 64, 64, BLACKNESS);
		SelectObject(dc, n == 44 ? (HGDIOBJ) pb.br : GetStockObject(WHITE_BRUSH));
		SetLastError(0);
		r = ExtFloodFill(dc, 1, 1, 0, ty[n - 39]);
	}
	else if (kind == 6 && r)
	{
		PatBlt(dc, 0, 0, 64, 64, WHITENESS);
		SelectObject(dc, (HGDIOBJ) r);
		SetLastError(0);
		PatBlt(dc, 0, 0, 64, 64, PATCOPY);
		SelectObject(dc, GetStockObject(WHITE_BRUSH));
	}
	o = fopen(out, "w");
	if (kind == 0)
		fprintf(o, "%-46s %s err %lu", g_what, r ? "brush" : "NULL", GetLastError());
	else if (kind == 2)
	{
		/* the brush's LOGBRUSH; lbHatch only as 0 / small / handle-like */
		LOGBRUSH l;
		int n;
		DWORD e = GetLastError();
		ZeroMemory(&l, sizeof(l));
		n = r ? GetObjectA((HGDIOBJ) r, sizeof(l), &l) : 0;
		fprintf(o, "%-46s %s err %lu GetObject=%d style %u color %06lx hatch %s", g_what, r ? "brush" : "NULL", e, n,
			l.lbStyle, l.lbColor, !l.lbHatch ? "0" : l.lbHatch < 0x100 ? "small" : "other");
	}
	else if (kind == 3 || kind == 4)
	{
		/* FillRect: 98 returns 16-bit USER's junk (nonzero); kind 4 also counts the pixels it changed */
		DWORD e = GetLastError();
		fprintf(o, "%-46s %s err %lu", g_what, r ? "nonzero" : "0", e);
		if (kind == 4)
		{
			int x, y, c = 0;
			for (y = 0 ; y < 64 ; y++)
				for (x = 0 ; x < 64 ; x++)
					if ((GetPixel(dc, x, y) & 0xffffff) != 0xffffff)
						c++;
			fprintf(o, " changed %d", c);
		}
	}
	else if (kind == 7)
	{
		int x, y, c = 0;
		for (y = 0 ; y < 64 ; y++)
			for (x = 0 ; x < 64 ; x++)
				if ((GetPixel(dc, x, y) & 0xffffff) != 0)
					c++;
		fprintf(o, "%-46s not black %d at 1,1 %06lx", g_what, c, GetPixel(dc, 1, 1) & 0xffffff);
	}
	else if (kind == 5 || kind == 6)
	{
		/* pixels changed from black (5) / white (6), and the colour at 0,0 */
		DWORD e = GetLastError();
		int x, y, c = 0;
		COLORREF from = kind == 5 ? 0 : 0xffffff, c0 = GetPixel(dc, 0, 0) & 0xffffff;
		for (y = 0 ; y < 64 ; y++)
			for (x = 0 ; x < 64 ; x++)
				if ((GetPixel(dc, x, y) & 0xffffff) != from)
					c++;
		if (kind == 6)
			fprintf(o, "%-46s %s err %lu changed %d at 0,0 %06lx", g_what, r ? "brush" : "NULL", e, c, r ? c0 : 0);
		else
			fprintf(o, "%-46s %ld err %lu changed %d", g_what, (long) r, e, c);
	}
	else
		fprintf(o, "%-46s %ld err %lu", g_what, (long) r, GetLastError());
	if (n == 24 || n == 25)
	{
		int i;
		fprintf(o, " bytes");
		for (i = 0 ; i < 16 ; i++)
			fprintf(o, " %02x", (i >= 8 && i < 12) ? 0 : buf[i]);   /* lbHatch (a handle) not printed */
	}
	fprintf(o, "\n");
	fclose(o);
}

static void sec_invalid_range(const char* head, int from, int to)
{
	char tmp[MAX_PATH], cmd[3 * MAX_PATH];
	int n;
	LOG("%s\n", head);
	sprintf(tmp, "%s.tmp", g_log);
	for (n = from ; n < to ; n++)
	{
		STARTUPINFOA si;
		PROCESS_INFORMATION pi;
		DWORD code = 0;
		FILE* r;
		char line[256];
		DeleteFileA(tmp);
		ZeroMemory(&si, sizeof(si));
		si.cb = sizeof(si);
		sprintf(cmd, "\"%s\" inv %d \"%s\"", g_self, n, tmp);
		if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
		{
			LOG("  %d: CreateProcess failed %lu\n", n, GetLastError());
			continue;
		}
		if (WaitForSingleObject(pi.hProcess, 60000) != WAIT_OBJECT_0)
			TerminateProcess(pi.hProcess, 0x7e);
		GetExitCodeProcess(pi.hProcess, &code);
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);
		r = fopen(tmp, "r");
		if (r && fgets(line, sizeof(line), r))
			LOG("  %2d: %s", n, line);
		else
			LOG("  %2d: no result, exit code %08lx\n", n, code);
		if (r)
			fclose(r);
	}
	DeleteFileA(tmp);
}

static void sec_invalid(void)
{
	sec_invalid_range("[invalid]", 0, NINV);
}


/********************************* later additions (logged after [invalid], so the lines above keep their places) *********************************/

/* [small] patterns that fit 8x8 or are narrower / lower than 8 (98 fills a 3x5 one white) */
static void sec_small(void)
{
	static const int sz[][2] = { { 4, 4 }, { 8, 4 }, { 16, 5 }, { 5, 16 }, { 64, 3 } };
	static const struct { int kind, bpp; } kinds[] = { { K_DIBSEC, 32 }, { K_DIBSEC, 8 }, { K_DDB, 32 }, { K_MONO, 1 },
		{ K_PACKED, 32 } };
	static const int ops[] = { 0, 7, 14 };
	target t;
	unsigned k, i, j;
	LOG("[small] patterns of 4x4 to 64x3 pixels: FillRect, PatBlt, Rectangle (32-bit DIB target)\n");
	if (!target_new(&t, T_DIB32))
		return;
	for (k = 0 ; k < sizeof(kinds) / sizeof(kinds[0]) ; k++)
		for (i = 0 ; i < sizeof(sz) / sizeof(sz[0]) ; i++)
		{
			pbrush b;
			char nm[40];
			make_brush(&b, kinds[k].kind, sz[i][0], sz[i][1], kinds[k].bpp);
			sprintf(nm, "%s/%d %dx%d", kind_name[kinds[k].kind], kinds[k].bpp, sz[i][0], sz[i][1]);
			LOG(" %-26s brush %s err %lu %s\n", nm, b.br ? "ok" : "NULL", b.err, b.got);
			if (b.br)
				for (j = 0 ; j < sizeof(ops) / sizeof(ops[0]) ; j++)
					run_op(&t, &b, "", ops[j]);
			free_brush(&b);
		}
	target_free(&t);
}

static int cmp_dword(const void* a, const void* b)
{
	DWORD x = *(const DWORD*) a, y = *(const DWORD*) b;
	return x < y ? -1 : x > y;
}

/* what a window shows: its two commonest colours, and the offsets (from the window's own origin) at which the
 * pattern's top-left 8x8 tile / the whole pattern (when it has at most 4096 pixels) match the most pixels */
static void window_scan(HWND hwnd, const pbrush* b, const char* what, int cw, int ch)
{
	HDC dc = GetDC(hwnd);
	dib32 out, tq;
	DWORD* v = (DWORD*) malloc(cw * ch * sizeof(DWORD));
	DWORD c1 = 0, c2 = 0;
	int n1 = 0, n2 = 0, i, x, y, ox, oy, best8 = -1, b8x = 0, b8y = 0, bestt = -1, btx = 0, bty = 0;
	char s[96];
	if (!v || !dib_new(&out, cw, ch))
	{
		free(v);
		ReleaseDC(hwnd, dc);
		return;
	}
	BitBlt(out.dc, 0, 0, cw, ch, dc, 0, 0, SRCCOPY);
	GdiFlush();
	for (i = 0 ; i < cw * ch ; i++)
		v[i] = out.px[i] & 0xffffff;
	qsort(v, cw * ch, sizeof(DWORD), cmp_dword);
	for (i = 0 ; i < cw * ch ; )
	{
		int j = i;
		while (j < cw * ch && v[j] == v[i])
			j++;
		if (j - i > n1)
		{
			n2 = n1; c2 = c1;
			n1 = j - i; c1 = v[i];
		}
		else if (j - i > n2)
		{
			n2 = j - i; c2 = v[i];
		}
		i = j;
	}
	strcpy(s, "");
	if (b && dib_new(&tq, b->w, b->h))
	{
		int w8 = b->w < 8 ? b->w : 8, h8 = b->h < 8 ? b->h : 8;
		BitBlt(tq.dc, 0, 0, b->w, b->h, b->tile.dc, 0, 0, SRCCOPY);
		GdiFlush();
		quantize(&tq, T_DDB);
		for (oy = 0 ; oy < 8 ; oy++)
			for (ox = 0 ; ox < 8 ; ox++)
			{
				int m = 0;
				for (y = 0 ; y < ch ; y++)
					for (x = 0 ; x < cw ; x++)
						if ((out.px[y * cw + x] & 0xffffff) == (tq.px[((y + oy) % 8 % h8) * b->w + (x + ox) % 8 % w8] & 0xffffff))
							m++;
				if (m > best8)
				{
					best8 = m; b8x = ox; b8y = oy;
				}
			}
		if (b->w * b->h <= 4096)
			for (oy = 0 ; oy < b->h ; oy++)
				for (ox = 0 ; ox < b->w ; ox++)
				{
					int m = 0;
					for (y = 0 ; y < ch ; y++)
						for (x = 0 ; x < cw ; x++)
							if ((out.px[y * cw + x] & 0xffffff) == (tq.px[((y + oy) % b->h) * b->w + (x + ox) % b->w] & 0xffffff))
								m++;
					if (m > bestt)
					{
						bestt = m; btx = ox; bty = oy;
					}
				}
		dib_free(&tq);
		sprintf(s, "; best 8x8 offset %d,%d: %d", b8x, b8y, best8);
		if (bestt >= 0)
			sprintf(s + strlen(s), ", best tile offset %d,%d: %d", btx, bty, bestt);
	}
	LOG("  %-34s %dx%d colours %06lx x%d, %06lx x%d%s\n", what, cw, ch, c1, n1, c2, n2, s);
	dib_free(&out);
	free(v);
	ReleaseDC(hwnd, dc);
}

/* [window2] the static control's WM_CTLCOLORSTATIC brush (and a solid one: does the control fill with it at all?),
 * and a DefWindowProcW class background, scanned for what they show */
static void sec_window2(void)
{
	static const struct { int kind, bpp, w, h; const char* name; } br[] = {
		{ K_DIBSEC, 32, 753, 489, "dibsec753" }, { K_DDB, 32, 64, 64, "ddb64" }, { K_PACKED, 8, 37, 29, "packed37x29" },
		{ -1, 0, 0, 0, "solid" } };
	unsigned k;
	int v;
	HINSTANCE hi = GetModuleHandleA(NULL);
	LOG("[window2] static control at 20,20 of a window whose client area is at screen %d,%d\n", WX, WY);
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
		for (v = 0 ; v < 2 ; v++)
		{
			pbrush b;
			HBRUSH solid = NULL;
			HWND w = NULL, st = NULL;
			char cn[32], line[96];
			WCHAR cnw[32];
			ZeroMemory(&b, sizeof(b));
			if (br[k].kind >= 0)
				make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
			else
				b.br = solid = CreateSolidBrush(RGB(255, 0, 255));
			sprintf(line, "%s %s", br[k].name, v ? "class brush, DefWindowProcW" : "static WM_CTLCOLORSTATIC");
			if (!b.br)
			{
				LOG("  %s: no brush\n", line);
				free_brush(&b);
				continue;
			}
			sprintf(cn, "k98brush2_%u_%d", k, v);
			MultiByteToWideChar(CP_ACP, 0, cn, -1, cnw, 32);
			if (v)
			{
				WNDCLASSW wc;
				ZeroMemory(&wc, sizeof(wc));
				wc.lpfnWndProc = DefWindowProcW;
				wc.hInstance = hi;
				wc.hbrBackground = b.br;
				wc.lpszClassName = cnw;
				if (RegisterClassW(&wc))
					w = CreateWindowExW(WS_EX_TOPMOST, cnw, L"", WS_POPUP | WS_VISIBLE, WX, WY, WW, WH, NULL, NULL, hi, NULL);
			}
			else
			{
				WNDCLASSA wc;
				ZeroMemory(&wc, sizeof(wc));
				wc.lpfnWndProc = proc_ctl;
				wc.hInstance = hi;
				wc.hbrBackground = (HBRUSH) GetStockObject(WHITE_BRUSH);
				wc.lpszClassName = cn;
				g_ctl_brush = b.br;
				if (RegisterClassA(&wc))
					w = CreateWindowExA(WS_EX_TOPMOST, cn, "", WS_POPUP | WS_VISIBLE, WX, WY, WW, WH, NULL, NULL, hi, NULL);
				if (w)
					st = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE | SS_LEFT, 20, 20, 300, 200, w, NULL, hi, NULL);
			}
			if (!w || (!v && !st))
				LOG("  %s: no window (%lu)\n", line, GetLastError());
			else
			{
				UpdateWindow(w);
				pump();
				if (v)
					window_scan(w, solid ? NULL : &b, line, WW, WH);
				else
					window_scan(st, solid ? NULL : &b, line, 300, 200);
			}
			if (w)
				DestroyWindow(w);
			if (v)
			{
				UnregisterClassW(cnw, hi);
				b.br = NULL;      /* the class owned it */
			}
			else
				UnregisterClassA(cn, hi);
			if (b.br == solid && solid)
			{
				DeleteObject(solid);
				b.br = NULL;
			}
			free_brush(&b);
		}
}

/* [dib8brush] the top-left 8x8 corner of the dibsec753 pattern as brushes of other kinds (all fit 8x8, so 95 and
 * 98 use them as they are), Rectangle / Ellipse on the 8-bit DIB target: which kind's 8-bit colours equal 98's for
 * the large DIB section ([targets] "dib8 dibsec753 Rectangle blackpen" / "Ellipse nullpen": the image is the same) */
static void sec_dib8brush(void)
{
	static const struct { int kind, bpp; const char* name; } br[] = {
		{ K_DDB, 32, "ddb32 8x8" }, { K_PACKED, 32, "packed32 8x8" }, { K_PACKED, 24, "packed24 8x8" },
		{ K_DIBSEC, 32, "dibsec32 8x8" }, { K_DIBSEC, 24, "dibsec24 8x8" } };
	static const int ops[] = { 15, 20 };
	target t;
	unsigned k, i;
	LOG("[dib8brush] the 8x8 corner of the large pattern as other brushes, 8-bit DIB target\n");
	if (!target_new(&t, T_DIB8))
		return;
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
	{
		pbrush b;
		make_brush(&b, br[k].kind, 8, 8, br[k].bpp);
		if (!b.br)
			LOG("  %s: no brush\n", br[k].name);
		else
			for (i = 0 ; i < sizeof(ops) / sizeof(ops[0]) ; i++)
				run_op(&t, &b, br[k].name, ops[i]);
		free_brush(&b);
	}
	target_free(&t);
}

/* [diag] what the DC questions the first quantize() relied on answer for the 8-bit DIB target */
static void sec_diag(void)
{
	target t;
	DIBSECTION ds;
	HGDIOBJ cur;
	int n;
	LOG("[diag] 8-bit DIB section target (a memory DC)\n");
	if (!target_new(&t, T_DIB8))
		return;
	cur = GetCurrentObject(t.dc, OBJ_BITMAP);
	ZeroMemory(&ds, sizeof(ds));
	n = GetObjectA(t.bm, sizeof(ds), &ds);
	LOG("  GetObjectType(DC) %lu, GetCurrentObject(DC, OBJ_BITMAP) %s, GetObjectA(DIB section, %u) %d bits %s bpp %d\n",
		GetObjectType(t.dc), cur == (HGDIOBJ) t.bm ? "=selected" : !cur ? "NULL" : "other", (unsigned) sizeof(ds), n,
		ds.dsBm.bmBits ? "set" : "NULL", ds.dsBmih.biBitCount);
	target_free(&t);
}

/********************************* round 9 additions (logged after [invalid3]) *********************************/

/* [small2] the sizes between "a side below 8" (white on 98) and 8x8 (tiled) that were not measured: is the rule
 * really "either side < 8"? (KernelEx-95 leaves such patterns to 95's own brush) */
static void sec_small2(void)
{
	static const int sz[][2] = { { 8, 7 }, { 7, 8 }, { 7, 9 }, { 9, 7 }, { 9, 9 }, { 7, 7 } };
	static const struct { int kind, bpp; } kinds[] = { { K_DIBSEC, 32 }, { K_DDB, 32 }, { K_PACKED, 32 } };
	static const int ops[] = { 0, 7, 14 };
	target t;
	unsigned k, i, j;
	LOG("[small2] patterns of 8x7 to 9x9 pixels: FillRect, PatBlt, Rectangle (32-bit DIB target)\n");
	if (!target_new(&t, T_DIB32))
		return;
	for (k = 0 ; k < sizeof(kinds) / sizeof(kinds[0]) ; k++)
		for (i = 0 ; i < sizeof(sz) / sizeof(sz[0]) ; i++)
		{
			pbrush b;
			char nm[40];
			make_brush(&b, kinds[k].kind, sz[i][0], sz[i][1], kinds[k].bpp);
			sprintf(nm, "%s/%d %dx%d", kind_name[kinds[k].kind], kinds[k].bpp, sz[i][0], sz[i][1]);
			LOG(" %-26s brush %s err %lu %s\n", nm, b.br ? "ok" : "NULL", b.err, b.got);
			if (b.br)
				for (j = 0 ; j < sizeof(ops) / sizeof(ops[0]) ; j++)
					run_op(&t, &b, "", ops[j]);
			free_brush(&b);
		}
	target_free(&t);
}

/* a brush of an 8x8 32-bit DDB of the pattern, made from what GetDIBits answers for it at bpp bits (a packed DIB
 * with GetDIBits' colour table) */
static void make_brush_dibits(pbrush* b, int bpp)
{
	HDC scr = GetDC(NULL), s;
	DWORD size;
	BITMAPINFO* pk = make_packed(8, 8, 32, FALSE, DIB_RGB_COLORS, &size);
	HBITMAP bm = CreateCompatibleBitmap(scr, 8, 8);
	struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi;
	BYTE bits[8 * 8 * 4];
	int ncol = bpp <= 8 ? 1 << bpp : 0;
	BYTE* p;
	HGDIOBJ o;
	ZeroMemory(b, sizeof(*b));
	b->w = b->h = 8;
	dib_new(&b->tile, 8, 8);
	SetDIBits(scr, bm, 0, 8, (BYTE*) pk + (size - stride(8, 32) * 8), pk, DIB_RGB_COLORS);
	s = CreateCompatibleDC(scr);
	o = SelectObject(s, bm);
	BitBlt(b->tile.dc, 0, 0, 8, 8, s, 0, 0, SRCCOPY);
	SelectObject(s, o);
	DeleteDC(s);
	GdiFlush();
	ZeroMemory(&bi, sizeof(bi));
	ZeroMemory(bits, sizeof(bits));
	bi.h.biSize = sizeof(BITMAPINFOHEADER);
	bi.h.biWidth = 8;
	bi.h.biHeight = 8;
	bi.h.biPlanes = 1;
	bi.h.biBitCount = (WORD) bpp;
	GetDIBits(scr, bm, 0, 8, bits, (BITMAPINFO*) &bi, DIB_RGB_COLORS);
	bi.h.biClrUsed = 0;
	bi.h.biClrImportant = 0;
	bi.h.biCompression = BI_RGB;
	bi.h.biSizeImage = 0;
	p = (BYTE*) calloc(1, sizeof(BITMAPINFOHEADER) + ncol * 4 + sizeof(bits));
	memcpy(p, &bi.h, sizeof(BITMAPINFOHEADER));
	memcpy(p + sizeof(BITMAPINFOHEADER), bi.c, ncol * 4);
	memcpy(p + sizeof(BITMAPINFOHEADER) + ncol * 4, bits, stride(8, bpp) * 8);
	SetLastError(0);
	b->br = CreateDIBPatternBrushPt(p, DIB_RGB_COLORS);
	b->err = GetLastError();
	free(p);
	free(pk);
	DeleteObject(bm);
	ReleaseDC(NULL, scr);
}

/* [dib8ddb] "dib8 ddb32 8x8" (Rectangle blackpen / Ellipse nullpen on the 8-bit DIB target): 98 drew sums 87a42156
 * / 8a0f9676 with the brush of an 8x8 32-bit DDB, 95's own brush other colours, and 98's packed / DIB-section
 * brushes of the same pixels other sums again. Which construction gives 98's DDB colours on 95? The same 8x8 DDB as
 * packed DIBs at what GetDIBits answers for 32, 24, 16, 8, 4 and 1 bits, and as a 16-bit (5-5-5) packed DIB of the
 * pattern. A line whose sum equals 98's "dib8 ddb32 8x8" sum names the construction KernelEx-95 could use. */
static void sec_dib8ddb(void)
{
	static const int bpps[] = { 32, 24, 16, 8, 4, 1 };
	static const int ops[] = { 15, 20 };
	target t;
	unsigned k, i;
	LOG("[dib8ddb] the 8x8 DDB pattern through GetDIBits as packed DIB brushes, 8-bit DIB target\n");
	if (!target_new(&t, T_DIB8))
		return;
	for (k = 0 ; k < sizeof(bpps) / sizeof(bpps[0]) + 1 ; k++)
	{
		pbrush b;
		char nm[32];
		if (k < sizeof(bpps) / sizeof(bpps[0]))
		{
			make_brush_dibits(&b, bpps[k]);
			sprintf(nm, "getdibits%d", bpps[k]);
		}
		else
		{
			make_brush(&b, K_PACKED, 8, 8, 16);
			strcpy(nm, "packed16 8x8");
		}
		if (!b.br)
			LOG("  %s: no brush (err %lu)\n", nm, b.err);
		else
			for (i = 0 ; i < sizeof(ops) / sizeof(ops[0]) ; i++)
				run_op(&t, &b, nm, ops[i]);
		free_brush(&b);
	}
	target_free(&t);
}

/* the brushes of [path], [emf], [wmf] and [printer] */
static const struct { int kind, bpp, w, h; const char* name; } g_brs[] = {
	{ K_DIBSEC, 32, 753, 489, "dibsec753" }, { K_DDB, 32, 64, 64, "ddb64" }, { K_PACKED, 8, 128, 96, "packed8" },
	{ K_MONO, 1, 16, 16, "mono16" }, { K_DDB, 32, 8, 8, "ddb8x8" } };
#define NBRS (sizeof(g_brs) / sizeof(g_brs[0]))

/* [path] fills of a path (BeginPath/EndPath) with the pattern brush selected: 98 fills them with 16-bit GDI's
 * brush, like the shapes (8x8), or with the whole pattern? */
static void sec_path(void)
{
	target t;
	unsigned k;
	int i;
	LOG("[path] FillPath / StrokeAndFillPath / SelectClipPath with the brush selected (32-bit DIB target)\n");
	if (!target_new(&t, T_DIB32))
		return;
	for (k = 0 ; k < NBRS ; k++)
	{
		pbrush b;
		make_brush(&b, g_brs[k].kind, g_brs[k].w, g_brs[k].h, g_brs[k].bpp);
		if (!b.br)
			LOG("  %s: no brush\n", g_brs[k].name);
		else
			for (i = NOPS ; i < NOPS2 ; i++)
				run_op(&t, &b, g_brs[k].name, i);
		free_brush(&b);
	}
	target_free(&t);
}

static DWORD bytes_sum(const BYTE* p, DWORD n)
{
	DWORD s = 0;
	while (n--)
		s = s * 31 + *p++;
	return s;
}

/* the record types of an enhanced metafile; brush records with their bitmap */
static int CALLBACK emf_rec(HDC dc, HANDLETABLE* ht, const ENHMETARECORD* r, int n, LPARAM lp)
{
	char* s = (char*) lp;
	size_t l = strlen(s);
	(void) dc; (void) ht; (void) n;
	if (l > 900)
		return 1;
	if (r->iType == EMR_CREATEDIBPATTERNBRUSHPT || r->iType == EMR_CREATEMONOBRUSH)
	{
		/* EMRCREATEDIBPATTERNBRUSHPT and EMRCREATEMONOBRUSH have the same fields */
		const EMRCREATEDIBPATTERNBRUSHPT* e = (const EMRCREATEDIBPATTERNBRUSHPT*) r;
		const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*) ((const BYTE*) r + e->offBmi);
		sprintf(s + l, " %s(usage %lu, %ldx%ld/%u comp %lu, bmi %lu, bits %lu sum %08lx)",
			r->iType == EMR_CREATEMONOBRUSH ? "mono" : "dibpt", e->iUsage, bh->biWidth, bh->biHeight, bh->biBitCount,
			bh->biCompression, e->cbBmi, e->cbBits, bytes_sum((const BYTE*) r + e->offBits, e->cbBits));
	}
	else if (r->iType == EMR_CREATEBRUSHINDIRECT)
	{
		const EMRCREATEBRUSHINDIRECT* e = (const EMRCREATEBRUSHINDIRECT*) r;
		sprintf(s + l, " brushind(style %u color %06lx hatch %lu)", e->lb.lbStyle, e->lb.lbColor, (DWORD) e->lb.lbHatch);
	}
	else
		sprintf(s + l, " %lu", r->iType);
	return 1;
}

/* the record functions of a Windows metafile; brush records with their bitmap */
static void wmf_recs(HMETAFILE h, char* s)
{
	UINT n = GetMetaFileBitsEx(h, 0, NULL), off;
	BYTE* p;
	s[0] = 0;
	if (!n || !(p = (BYTE*) malloc(n)))
		return;
	GetMetaFileBitsEx(h, n, p);
	sprintf(s, "size %u:", n);
	for (off = ((METAHEADER*) p)->mtHeaderSize * 2 ; off + 6 <= n && strlen(s) < 900 ; )
	{
		DWORD sz = *(DWORD*) (p + off) * 2;
		WORD fn = *(WORD*) (p + off + 4);
		size_t l = strlen(s);
		if (sz < 6 || off + sz > n)
		{
			strcat(s, " bad record");
			break;
		}
		if (fn == 0x0142 && sz >= 10 + sizeof(BITMAPINFOHEADER))     /* META_DIBCREATEPATTERNBRUSH */
		{
			const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*) (p + off + 10);
			sprintf(s + l, " dibpattern(style %u usage %u, %ldx%ld/%u, record %lu sum %08lx)", *(WORD*) (p + off + 6),
				*(WORD*) (p + off + 8), bh->biWidth, bh->biHeight, bh->biBitCount, sz, bytes_sum(p + off + 10, sz - 10));
		}
		else if (fn == 0x01F9)                                           /* META_CREATEPATTERNBRUSH */
			sprintf(s + l, " pattern(record %lu sum %08lx)", sz, bytes_sum(p + off + 6, sz - 6));
		else if (fn == 0x02FC && sz >= 14)                                /* META_CREATEBRUSHINDIRECT */
			sprintf(s + l, " brushind(style %u color %06lx)", *(WORD*) (p + off + 6), *(DWORD*) (p + off + 8));
		else
			sprintf(s + l, " %03x", fn);
		if (fn == 0)
			break;
		off += sz;
	}
	free(p);
}

/* [emf] / [wmf] a FillRect, PatBlt, Rectangle and FillRgn with the brush recorded into an enhanced metafile (with
 * the screen as reference DC) and a Windows metafile: the records the brush became (whole bitmap or 8x8 corner?)
 * and what playing the metafile back into the 32-bit DIB target draws */
static void sec_meta(void)
{
	static const int ops[] = { 0, 7, 15, 27 };
	target t;
	unsigned k, i;
	HDC scr = GetDC(NULL);
	RECT fr, rc = { 0, 0, TW, TH };
	char* s = (char*) malloc(1024);
	char cl[128];
	fr.left = fr.top = 0;
	fr.right = MulDiv(TW, GetDeviceCaps(scr, HORZSIZE) * 100, GetDeviceCaps(scr, HORZRES));
	fr.bottom = MulDiv(TH, GetDeviceCaps(scr, VERTSIZE) * 100, GetDeviceCaps(scr, VERTRES));
	LOG("[emf] [wmf] calls recorded into metafiles, then played back into the 32-bit DIB target\n");
	if (!s || !target_new(&t, T_DIB32))
		return;
	for (k = 0 ; k < NBRS ; k++)
	{
		pbrush b;
		make_brush(&b, g_brs[k].kind, g_brs[k].w, g_brs[k].h, g_brs[k].bpp);
		if (!b.br)
		{
			LOG("  %s: no brush\n", g_brs[k].name);
			continue;
		}
		for (i = 0 ; i < sizeof(ops) / sizeof(ops[0]) ; i++)
		{
			BYTE f;
			POINT org;
			int ret = -7, pr;
			const char* nm;
			HDC m = CreateEnhMetaFileA(scr, NULL, &fr, NULL);
			HENHMETAFILE he;
			HMETAFILE hw;
			if (!m)
			{
				LOG("  emf %s: CreateEnhMetaFile failed (%lu)\n", g_brs[k].name, GetLastError());
				break;
			}
			nm = do_op(ops[i], m, b.br, &f, &org, &ret, TRUE);
			do_op(ops[i], m, b.br, &f, &org, &ret, FALSE);
			he = CloseEnhMetaFile(m);
			s[0] = 0;
			EnumEnhMetaFile(NULL, he, emf_rec, s, NULL);
			BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
			read_dc(t.dc, &g_pre);
			pr = PlayEnhMetaFile(t.dc, he, &rc);
			read_dc(t.dc, &g_out);
			expect(&b, f, 0, 0, T_DIB32);
			classify(cl, &g_exp, &g_exp8);
			LOG("  emf %-10s %-20s ret %s records%s\n", g_brs[k].name, nm, ret ? "nonzero" : "0", s);
			LOG("  emf %-10s %-20s play %d %s\n", g_brs[k].name, nm, pr, cl);
			DeleteEnhMetaFile(he);
			/* Windows metafile */
			m = CreateMetaFileA(NULL);
			if (!m)
			{
				LOG("  wmf %s: CreateMetaFile failed (%lu)\n", g_brs[k].name, GetLastError());
				break;
			}
			ret = -7;
			do_op(ops[i], m, b.br, &f, &org, &ret, FALSE);
			hw = CloseMetaFile(m);
			wmf_recs(hw, s);
			BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
			read_dc(t.dc, &g_pre);
			pr = PlayMetaFile(t.dc, hw);
			read_dc(t.dc, &g_out);
			classify(cl, &g_exp, &g_exp8);
			LOG("  wmf %-10s %-20s ret %s records %s\n", g_brs[k].name, nm, ret ? "nonzero" : "0", s);
			LOG("  wmf %-10s %-20s play %d %s\n", g_brs[k].name, nm, pr, cl);
			DeleteMetaFile(hw);
		}
		free_brush(&b);
	}
	target_free(&t);
	free(s);
	ReleaseDC(NULL, scr);
}

/* [pklimit] 32-bit packed DIB pattern brushes of growing size (CreateDIBPatternBrushPt), a FillRect recorded into an
 * enhanced and a Windows metafile: whether a brush is made, the size of the bitmap the brush record holds and what
 * playing back draws. 98 SE records the whole pattern ([emf]); 95 records its brush's bitmap, the whole packed DIB
 * for the 128x96 one of [emf] and the 8x8 corner KernelEx-95 makes where 95 refuses the packed DIB (753x489): where
 * between them 95's limit lies decides whether KernelEx-95 could give metafiles the whole pattern through 95's own
 * brush of a full-size packed copy. */
static void sec_pklimit(void)
{
	static const int sz[][2] = { { 64, 64 }, { 127, 127 }, { 128, 128 }, { 129, 129 }, { 181, 181 }, { 256, 256 },
		{ 753, 489 } };
	target t;
	unsigned k;
	HDC scr = GetDC(NULL);
	RECT fr, rc = { 0, 0, TW, TH };
	char* s = (char*) malloc(1024);
	char cl[128], nm[32];
	fr.left = fr.top = 0;
	fr.right = MulDiv(TW, GetDeviceCaps(scr, HORZSIZE) * 100, GetDeviceCaps(scr, HORZRES));
	fr.bottom = MulDiv(TH, GetDeviceCaps(scr, VERTSIZE) * 100, GetDeviceCaps(scr, VERTRES));
	LOG("[pklimit] 32-bit packed DIB brushes of growing size: FillRect recorded into metafiles, played back\n");
	if (!s || !target_new(&t, T_DIB32))
	{
		free(s);
		ReleaseDC(NULL, scr);
		return;
	}
	for (k = 0 ; k < sizeof(sz) / sizeof(sz[0]) ; k++)
	{
		pbrush b;
		BYTE f;
		POINT org;
		int ret, pr;
		const char* op;
		HDC m;
		HENHMETAFILE he;
		HMETAFILE hw;
		sprintf(nm, "packed32 %dx%d", sz[k][0], sz[k][1]);
		make_brush(&b, K_PACKED, sz[k][0], sz[k][1], 32);
		if (!b.br)
		{
			LOG("  %s: no brush (err %lu)\n", nm, b.err);
			free_brush(&b);
			continue;
		}
		if ((m = CreateEnhMetaFileA(scr, NULL, &fr, NULL)) != NULL)
		{
			ret = -7;
			op = do_op(0, m, b.br, &f, &org, &ret, TRUE);
			do_op(0, m, b.br, &f, &org, &ret, FALSE);
			he = CloseEnhMetaFile(m);
			s[0] = 0;
			EnumEnhMetaFile(NULL, he, emf_rec, s, NULL);
			BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
			read_dc(t.dc, &g_pre);
			pr = PlayEnhMetaFile(t.dc, he, &rc);
			read_dc(t.dc, &g_out);
			expect(&b, f, 0, 0, T_DIB32);
			classify(cl, &g_exp, &g_exp8);
			LOG("  emf %-17s %-13s ret %s records%s\n", nm, op, ret ? "nonzero" : "0", s);
			LOG("  emf %-17s %-13s play %d %s\n", nm, op, pr, cl);
			DeleteEnhMetaFile(he);
		}
		else
			LOG("  emf %s: CreateEnhMetaFile failed (%lu)\n", nm, GetLastError());
		if ((m = CreateMetaFileA(NULL)) != NULL)
		{
			ret = -7;
			op = do_op(0, m, b.br, &f, &org, &ret, FALSE);
			hw = CloseMetaFile(m);
			wmf_recs(hw, s);
			BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
			read_dc(t.dc, &g_pre);
			pr = PlayMetaFile(t.dc, hw);
			read_dc(t.dc, &g_out);
			expect(&b, f, 0, 0, T_DIB32);
			classify(cl, &g_exp, &g_exp8);
			LOG("  wmf %-17s %-13s ret %s records %s\n", nm, op, ret ? "nonzero" : "0", s);
			LOG("  wmf %-17s %-13s play %d %s\n", nm, op, pr, cl);
			DeleteMetaFile(hw);
		}
		else
			LOG("  wmf %s: CreateMetaFile failed (%lu)\n", nm, GetLastError());
		free_brush(&b);
	}
	target_free(&t);
	free(s);
	ReleaseDC(NULL, scr);
}

/* [mfbrush] (added later) the brush records of more large brushes - DIB sections of 32, 24 and 8 bits, DDBs of
 * the screen's depth, around 95's packed DIB limit (a 127x127 32-bit packed DIB is the largest 95 took in
 * [pklimit]) - a FillRect recorded into an EMF and a WMF, and two shapes on the 8-bit DIB target: KernelEx-95 makes
 * the real brush of a 32-bit DIB section and of a colour DDB a full-size 32-bit packed DIB where 95 takes one, so 95
 * records the whole pattern as 98 does ([emf] dibsec753 / ddb64); do 98's records of 24- and 8-bit DIB sections
 * keep their depth, and do 98's 8-bit target colours of large DDB brushes ("dib8 ddb64") follow the DDB or the DIB? */
static void sec_mfbrush(void)
{
	static const struct { int kind, bpp, w, h; const char* name; } br[] = {
		{ K_DIBSEC, 32, 64, 64, "dibsec32 64" }, { K_DIBSEC, 24, 64, 64, "dibsec24 64" },
		{ K_DIBSEC, 8, 64, 64, "dibsec8 64" }, { K_DIBSEC, 32, 127, 127, "dibsec32 127" },
		{ K_DIBSEC, 32, 128, 128, "dibsec32 128" }, { K_DDB, 32, 127, 127, "ddb 127" }, { K_DDB, 32, 128, 128, "ddb 128" },
		{ K_DDB, 32, 64, 64, "ddb64" } };
	static const int ops[] = { 15, 20 };
	target t, t8;
	unsigned k, i;
	HDC scr = GetDC(NULL);
	RECT fr;
	char* s = (char*) malloc(1024);
	fr.left = fr.top = 0;
	fr.right = MulDiv(TW, GetDeviceCaps(scr, HORZSIZE) * 100, GetDeviceCaps(scr, HORZRES));
	fr.bottom = MulDiv(TH, GetDeviceCaps(scr, VERTSIZE) * 100, GetDeviceCaps(scr, VERTRES));
	LOG("[mfbrush] brush records of more large brushes (FillRect into an EMF and a WMF), shapes on the 8-bit target\n");
	if (!s || !target_new(&t, T_DIB32))
	{
		free(s);
		ReleaseDC(NULL, scr);
		return;
	}
	if (!target_new(&t8, T_DIB8))
	{
		target_free(&t);
		free(s);
		ReleaseDC(NULL, scr);
		return;
	}
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
	{
		pbrush b;
		BYTE f;
		POINT org;
		int ret;
		const char* op;
		HDC m;
		make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
		if (!b.br)
		{
			LOG("  %s: no brush (err %lu)\n", br[k].name, b.err);
			free_brush(&b);
			continue;
		}
		if ((m = CreateEnhMetaFileA(scr, NULL, &fr, NULL)) != NULL)
		{
			HENHMETAFILE he;
			ret = -7;
			op = do_op(0, m, b.br, &f, &org, &ret, TRUE);
			do_op(0, m, b.br, &f, &org, &ret, FALSE);
			he = CloseEnhMetaFile(m);
			s[0] = 0;
			EnumEnhMetaFile(NULL, he, emf_rec, s, NULL);
			LOG("  emf %-13s %-13s ret %s records%s\n", br[k].name, op, ret ? "nonzero" : "0", s);
			DeleteEnhMetaFile(he);
		}
		else
			LOG("  emf %s: CreateEnhMetaFile failed (%lu)\n", br[k].name, GetLastError());
		if ((m = CreateMetaFileA(NULL)) != NULL)
		{
			HMETAFILE hw;
			ret = -7;
			op = do_op(0, m, b.br, &f, &org, &ret, FALSE);
			hw = CloseMetaFile(m);
			wmf_recs(hw, s);
			LOG("  wmf %-13s %-13s ret %s records %s\n", br[k].name, op, ret ? "nonzero" : "0", s);
			DeleteMetaFile(hw);
		}
		else
			LOG("  wmf %s: CreateMetaFile failed (%lu)\n", br[k].name, GetLastError());
		for (i = 0 ; i < sizeof(ops) / sizeof(ops[0]) ; i++)
			run_op(&t8, &b, br[k].name, ops[i]);
		free_brush(&b);
	}
	target_free(&t8);
	target_free(&t);
	free(s);
	ReleaseDC(NULL, scr);
}

/* [window3] (added later) static controls beyond [window2]'s SS_LEFT one in a popup window, each scanned as
 * [window2] does (the 64x64 DDB brush: its best whole-pattern offset shows the alignment): other text styles, a
 * static control inside a child window (aligned to the child's or the top-level window's client area?), one in a
 * dialog made from a template, and one repainted after SetWindowText */
static HBRUSH g_dlg_brush;

static INT_PTR CALLBACK dlg_ctl(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
	if (m == WM_CTLCOLORSTATIC)
	{
		SetBkMode((HDC) wp, TRANSPARENT);
		return (INT_PTR) g_dlg_brush;
	}
	return m == WM_INITDIALOG;
}

/* a dialog template (DS_SETFONT-less, WS_POPUP | WS_VISIBLE, 200x140 dialog units) with one static control */
static void dlg_template(WORD* t, DWORD style)
{
	DLGTEMPLATE* d = (DLGTEMPLATE*) t;
	DLGITEMTEMPLATE* it;
	WORD* p;
	ZeroMemory(t, 256);
	d->style = WS_POPUP | WS_VISIBLE;
	d->dwExtendedStyle = WS_EX_TOPMOST;
	d->cdit = 1;
	d->x = 10; d->y = 10; d->cx = 200; d->cy = 140;
	p = (WORD*) (d + 1);
	*p++ = 0;              /* no menu */
	*p++ = 0;              /* the dialog class */
	*p++ = 0;              /* no title */
	p = (WORD*) (((ULONG_PTR) p + 3) & ~(ULONG_PTR) 3);
	it = (DLGITEMTEMPLATE*) p;
	it->style = WS_CHILD | WS_VISIBLE | style;
	it->x = 10; it->y = 10; it->cx = 150; it->cy = 100;
	it->id = 100;
	p = (WORD*) (it + 1);
	*p++ = 0xFFFF;
	*p++ = 0x0082;         /* STATIC */
	*p++ = 0;              /* no text */
	*p++ = 0;              /* no creation data */
}

static void sec_window3(void)
{
	static const struct { DWORD style; const char* name; } sty[] = { { SS_CENTER, "SS_CENTER" },
		{ SS_RIGHT, "SS_RIGHT" }, { SS_LEFTNOWORDWRAP, "SS_LEFTNOWORDWRAP" }, { SS_SIMPLE, "SS_SIMPLE" } };
	HINSTANCE hi = GetModuleHandleA(NULL);
	unsigned v;
	LOG("[window3] more static controls with the 64x64 DDB brush from WM_CTLCOLORSTATIC (added later)\n");
	for (v = 0 ; v < sizeof(sty) / sizeof(sty[0]) + 4 ; v++)
	{
		pbrush b;
		HWND w = NULL, mid = NULL, st = NULL;
		char cn[32], line[96];
		POINT at = { 0, 0 };
		WORD tmpl[128];
		make_brush(&b, K_DDB, 64, 64, 32);
		if (!b.br)
		{
			LOG("  window3 %u: no brush\n", v);
			continue;
		}
		g_ctl_brush = g_dlg_brush = b.br;
		if (v < sizeof(sty) / sizeof(sty[0]))
			sprintf(line, "ddb64 static %s", sty[v].name);
		else
			sprintf(line, "ddb64 static %s", v == 4 ? "SS_LEFT in a child window at 30,10" : v == 5 ? "SS_LEFT in a dialog"
				: v == 6 ? "SS_LEFT after SetWindowText" : "SS_LEFT (as [window2])");
		if (v == 5)
		{
			dlg_template(tmpl, SS_LEFT);
			w = CreateDialogIndirectParamA(hi, (DLGTEMPLATE*) tmpl, NULL, dlg_ctl, 0);
			if (w)
				st = GetDlgItem(w, 100);
		}
		else
		{
			WNDCLASSA wc;
			ZeroMemory(&wc, sizeof(wc));
			wc.lpfnWndProc = proc_ctl;
			wc.hInstance = hi;
			wc.hbrBackground = (HBRUSH) GetStockObject(WHITE_BRUSH);
			sprintf(cn, "k98brush3_%u", v);
			wc.lpszClassName = cn;
			if (RegisterClassA(&wc))
				w = CreateWindowExA(WS_EX_TOPMOST, cn, "", WS_POPUP | WS_VISIBLE, WX, WY, WW, WH, NULL, NULL, hi, NULL);
			if (w && v == 4)
				mid = CreateWindowExA(0, cn, "", WS_CHILD | WS_VISIBLE, 30, 10, 360, 280, w, NULL, hi, NULL);
			if (w && (v != 4 || mid))
				st = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE |
					(v < sizeof(sty) / sizeof(sty[0]) ? sty[v].style : SS_LEFT), 20, 20, 300, 200, mid ? mid : w, NULL, hi,
					NULL);
		}
		if (!w || !st)
			LOG("  %s: no window (%lu)\n", line, GetLastError());
		else
		{
			RECT rc;
			UpdateWindow(w);
			pump();
			if (v == 6)
			{
				SetWindowTextA(st, "");
				UpdateWindow(st);
				pump();
			}
			MapWindowPoints(st, GetParent(st), &at, 1);
			GetClientRect(st, &rc);
			sprintf(line + strlen(line), " (at %ld,%ld)", at.x, at.y);
			window_scan(st, &b, line, rc.right < 300 ? rc.right : 300, rc.bottom < 200 ? rc.bottom : 200);
		}
		if (w)
			DestroyWindow(w);
		if (v != 5)
			UnregisterClassA(cn, hi);
		free_brush(&b);
	}
}

/* [getobj] (round 5): GetObjectA/W of pattern brushes with other buffer sizes. The 98 SE reference runs without
 * KernelEx, where GDI32's GetObjectW is a stub (0 in [create]); KernelEx's GetObjectW of a brush is GetObjectA with
 * the caller's size (32 in [create]) - what 98 SE's GetObjectA answers for sizes above and below sizeof(LOGBRUSH)
 * tells what KernelEx's GetObjectW gives there */
static void sec_getobj(void)
{
	static const struct { int kind, w, h, bpp; const char* name; } k[] = { { K_DIBSEC, 64, 64, 32, "dibsec32 64" },
		{ K_DDB, 64, 64, 32, "ddb 64" }, { K_DDB, 8, 8, 32, "ddb 8x8" }, { K_PACKED, 64, 64, 32, "packed32 64" } };
	static const int sizes[] = { 0, 8, 12, 16, 32 };
	unsigned i, j;
	LOG("[getobj] GetObjectA (and GetObjectW) of pattern brushes with buffers of other sizes (added in round 5)\n");
	for (i = 0 ; i < sizeof(k) / sizeof(k[0]) ; i++)
	{
		pbrush b;
		char line[256];
		make_brush(&b, k[i].kind, k[i].w, k[i].h, k[i].bpp);
		if (!b.br)
		{
			LOG("  %-12s no brush\n", k[i].name);
			continue;
		}
		line[0] = 0;
		for (j = 0 ; j < sizeof(sizes) / sizeof(sizes[0]) ; j++)
		{
			BYTE buf[64];
			int r;
			memset(buf, 0xcc, sizeof(buf));
			SetLastError(0xDEAD);
			r = GetObjectA(b.br, sizes[j], sizes[j] ? buf : NULL);
			sprintf(line + strlen(line), " A%d=%d(%lu)", sizes[j], r, GetLastError());
		}
		{
			BYTE buf[64];
			int r;
			SetLastError(0xDEAD);
			r = GetObjectW(b.br, 32, buf);
			sprintf(line + strlen(line), " W32=%d(%lu)", r, GetLastError());
		}
		LOG("  %-12s%s\n", k[i].name, line);
		free_brush(&b);
	}
}

/* [wmfhdr] (added in round 7) the WMF dibpattern record of a FillRect field by field: [mfbrush]/[emf] show equal
 * EMF bits but different WMF record sums for 64x64 DIB section brushes (the WMF sum covers the header, the colour
 * table and the bits) - which part differs? Logs the record's style/usage, every BITMAPINFOHEADER field, then the
 * sums of the colour table and of the bits separately */
static void sec_wmfhdr(void)
{
	static const struct { int kind, bpp, w, h; const char* name; } br[] = {
		{ K_DIBSEC, 32, 64, 64, "dibsec32 64" }, { K_DIBSEC, 24, 64, 64, "dibsec24 64" },
		{ K_DIBSEC, 8, 64, 64, "dibsec8 64" }, { K_DIBSEC, 32, 127, 127, "dibsec32 127" },
		{ K_DDB, 32, 64, 64, "ddb64" }, { K_DDB, 32, 8, 8, "ddb8x8" }, { K_PACKED, 8, 128, 96, "packed8" },
		{ K_PACKED, 32, 64, 64, "packed32 64" }, { K_MONO, 1, 16, 16, "mono16" } };
	unsigned k;
	LOG("[wmfhdr] WMF dibpattern record fields of a FillRect (added in round 7)\n");
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
	{
		pbrush b;
		HDC m;
		HMETAFILE hw;
		RECT rc = { 0, 0, 40, 30 };
		UINT n, off;
		BYTE* p;
		int found = 0;
		make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
		if (!b.br)
		{
			LOG("  %-13s no brush (err %lu)\n", br[k].name, b.err);
			free_brush(&b);
			continue;
		}
		if ((m = CreateMetaFileA(NULL)) == NULL)
		{
			LOG("  %-13s CreateMetaFile failed (%lu)\n", br[k].name, GetLastError());
			free_brush(&b);
			continue;
		}
		FillRect(m, &rc, b.br);
		hw = CloseMetaFile(m);
		n = hw ? GetMetaFileBitsEx(hw, 0, NULL) : 0;
		p = n ? (BYTE*) malloc(n) : NULL;
		if (p && GetMetaFileBitsEx(hw, n, p))
			for (off = ((METAHEADER*) p)->mtHeaderSize * 2 ; off + 6 <= n ; )
			{
				DWORD sz = *(DWORD*) (p + off) * 2;
				WORD fn = *(WORD*) (p + off + 4);
				if (sz < 6 || off + sz > n || fn == 0)
					break;
				if (fn == 0x0142 && sz >= 10 + sizeof(BITMAPINFOHEADER))
				{
					const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*) (p + off + 10);
					DWORD ncol = bh->biBitCount <= 8 ? (bh->biClrUsed ? bh->biClrUsed : 1u << bh->biBitCount) : 0;
					DWORD hdr = bh->biSize + ncol * (*(WORD*) (p + off + 8) == DIB_PAL_COLORS ? 2 : 4);
					/* a header or colour table that does not fit the record: no sums (nothing is read past it) */
					int fits;
					if (bh->biCompression == BI_BITFIELDS)
						hdr += 12;
					fits = bh->biSize <= sz - 10 && ncol <= 256 && hdr <= sz - 10;
					LOG("  %-13s style %u usage %u size %lu %ldx%ld planes %u bpp %u comp %lu image %lu ppm %ld,%ld "
						"used %lu important %lu record %lu colours %lu sum %08lx bits %lu sum %08lx\n", br[k].name,
						*(WORD*) (p + off + 6), *(WORD*) (p + off + 8), bh->biSize, bh->biWidth, bh->biHeight,
						bh->biPlanes, bh->biBitCount, bh->biCompression, bh->biSizeImage, bh->biXPelsPerMeter,
						bh->biYPelsPerMeter, bh->biClrUsed, bh->biClrImportant, sz, ncol,
						fits ? bytes_sum(p + off + 10 + bh->biSize, hdr - bh->biSize) : 0,
						fits ? sz - 10 - hdr : 0, fits ? bytes_sum(p + off + 10 + hdr, sz - 10 - hdr) : 0);
					found = 1;
					break;
				}
				off += sz;
			}
		if (!found)
			LOG("  %-13s no dibpattern record (metafile %u bytes)\n", br[k].name, n);
		free(p);
		if (hw)
			DeleteMetaFile(hw);
		free_brush(&b);
	}
}

/* [wmfbits] (added in round 8) where the "bits" of [wmfhdr] differ: the record's bits area (after the header and
 * the colour table) is 24 bytes longer than the pixels for the style-5 (dibpattern) records on both systems (16408 =
 * 16384 + 24 for 64x64/32), and the probe's pattern alone matches neither sum - so per brush: the bits length, the
 * pixel bytes expected (stride x height), the sum of the first "pixel bytes" of the area and of the rest, and the
 * first and last 24 bytes of the area in hex. Only bytes inside the record are read. */
static void sec_wmfbits(void)
{
	static const struct { int kind, bpp, w, h; const char* name; } br[] = {
		{ K_DIBSEC, 32, 64, 64, "dibsec32 64" }, { K_DIBSEC, 24, 64, 64, "dibsec24 64" },
		{ K_DIBSEC, 8, 64, 64, "dibsec8 64" }, { K_DDB, 32, 64, 64, "ddb64" }, { K_DDB, 32, 8, 8, "ddb8x8" },
		{ K_PACKED, 8, 128, 96, "packed8" }, { K_PACKED, 32, 64, 64, "packed32 64" }, { K_MONO, 1, 16, 16, "mono16" } };
	unsigned k;
	LOG("[wmfbits] WMF dibpattern record bits area of a FillRect (added in round 8)\n");
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
	{
		pbrush b;
		HDC m;
		HMETAFILE hw;
		RECT rc = { 0, 0, 40, 30 };
		UINT n, off;
		BYTE* p;
		int found = 0;
		make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
		if (!b.br || (m = CreateMetaFileA(NULL)) == NULL)
		{
			LOG("  %-13s no brush or metafile\n", br[k].name);
			free_brush(&b);
			continue;
		}
		FillRect(m, &rc, b.br);
		hw = CloseMetaFile(m);
		n = hw ? GetMetaFileBitsEx(hw, 0, NULL) : 0;
		p = n ? (BYTE*) malloc(n) : NULL;
		if (p && GetMetaFileBitsEx(hw, n, p))
			for (off = ((METAHEADER*) p)->mtHeaderSize * 2 ; off + 6 <= n ; )
			{
				DWORD sz = *(DWORD*) (p + off) * 2;
				WORD fn = *(WORD*) (p + off + 4);
				if (sz < 6 || off + sz > n || fn == 0)
					break;
				if (fn == 0x0142 && sz >= 10 + sizeof(BITMAPINFOHEADER))
				{
					const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*) (p + off + 10);
					DWORD ncol = bh->biBitCount <= 8 ? (bh->biClrUsed ? bh->biClrUsed : 1u << bh->biBitCount) : 0;
					DWORD hdr = bh->biSize + ncol * (*(WORD*) (p + off + 8) == DIB_PAL_COLORS ? 2 : 4);
					DWORD len, pixb, i;
					const BYTE* a;
					char line[256];
					if (bh->biCompression == BI_BITFIELDS)
						hdr += 12;
					if (bh->biSize > sz - 10 || ncol > 256 || hdr > sz - 10 || bh->biWidth <= 0 || bh->biWidth > 4096
							|| bh->biHeight == 0 || bh->biHeight > 4096 || bh->biHeight < -4096 || bh->biBitCount > 32)
					{
						LOG("  %-13s header does not fit the record\n", br[k].name);
						found = 1;
						break;
					}
					a = p + off + 10 + hdr;
					len = sz - 10 - hdr;
					pixb = (DWORD) stride(bh->biWidth, bh->biBitCount)
						* (DWORD) (bh->biHeight < 0 ? -bh->biHeight : bh->biHeight);
					line[0] = 0;
					for (i = 0 ; i < 24 && i < len ; i++)
						sprintf(line + strlen(line), "%02x", a[i]);
					strcat(line, " last");
					for (i = len > 24 ? len - 24 : 0 ; i < len ; i++)
						sprintf(line + strlen(line), " %02x" + (i != (len > 24 ? len - 24 : 0) ? 0 : 1), a[i]);
					LOG("  %-13s bits %lu pixels %lu sum %08lx rest %lu sum %08lx first %s\n", br[k].name, len, pixb,
						bytes_sum(a, pixb <= len ? pixb : len), pixb <= len ? len - pixb : 0,
						pixb <= len ? bytes_sum(a + pixb, len - pixb) : 0, line);
					found = 1;
					break;
				}
				off += sz;
			}
		if (!found)
			LOG("  %-13s no dibpattern record (metafile %u bytes)\n", br[k].name, n);
		free(p);
		if (hw)
			DeleteMetaFile(hw);
		free_brush(&b);
	}
}

/* (added in round 10) the brush record of a FillRect recorded into an EMF with brush b: its fields, header and sums */
static void emf_brush_fields(const char* name, pbrush* b)
{
	HDC scr = GetDC(NULL), m;
	RECT fr = { 0, 0, 1000, 1000 }, rc = { 0, 0, 40, 30 };
	HENHMETAFILE he;
	UINT n, off;
	BYTE* p;
	int found = 0;
	m = CreateEnhMetaFileA(scr, NULL, &fr, NULL);
	ReleaseDC(NULL, scr);
	if (!m)
	{
		LOG("  %-13s no metafile\n", name);
		return;
	}
	FillRect(m, &rc, b->br);
	he = CloseEnhMetaFile(m);
	n = he ? GetEnhMetaFileBits(he, 0, NULL) : 0;
	p = n ? (BYTE*) malloc(n) : NULL;
	if (p && GetEnhMetaFileBits(he, n, p) == n)
		for (off = 0 ; off + 8 <= n ; )
		{
			const ENHMETARECORD* r = (const ENHMETARECORD*) (p + off);
			if (r->nSize < 8 || r->nSize > n - off)
				break;
			if ((r->iType == EMR_CREATEDIBPATTERNBRUSHPT || r->iType == EMR_CREATEMONOBRUSH)
					&& r->nSize >= sizeof(EMRCREATEDIBPATTERNBRUSHPT))
			{
				const EMRCREATEDIBPATTERNBRUSHPT* e = (const EMRCREATEDIBPATTERNBRUSHPT*) r;
				const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*) (p + off + e->offBmi);
				if (e->offBmi > r->nSize || e->cbBmi > r->nSize - e->offBmi || e->cbBmi < sizeof(BITMAPINFOHEADER)
						|| e->offBits > r->nSize || e->cbBits > r->nSize - e->offBits)
					LOG("  %-13s record fields do not fit (size %lu)\n", name, r->nSize);
				else
					LOG("  %-13s %s size %lu usage %lu bmi %lu+%lu bits %lu+%lu | size %lu %ldx%ld planes %u bpp %u "
						"comp %lu image %lu ppm %ld,%ld used %lu important %lu colours sum %08lx bits sum %08lx\n", name,
						r->iType == EMR_CREATEMONOBRUSH ? "mono" : "dibpt", r->nSize, e->iUsage, e->offBmi, e->cbBmi,
						e->offBits, e->cbBits, bh->biSize, bh->biWidth, bh->biHeight, bh->biPlanes, bh->biBitCount,
						bh->biCompression, bh->biSizeImage, bh->biXPelsPerMeter, bh->biYPelsPerMeter, bh->biClrUsed,
						bh->biClrImportant, bytes_sum((const BYTE*) bh + bh->biSize, e->cbBmi - bh->biSize),
						bytes_sum(p + off + e->offBits, e->cbBits));
				found = 1;
				break;
			}
			off += r->nSize;
			if (r->iType == EMR_EOF)
				break;
		}
	if (!found)
		LOG("  %-13s no brush record (metafile %u bytes)\n", name, n);
	free(p);
	if (he)
		DeleteEnhMetaFile(he);
}

/* (added in round 10) the size of the dibpattern record of a FillRect recorded into a WMF with brush b, and the
 * packed DIB's size (header, colours, pixels): where 98's rounding of the record's DIB area changes */
static void wmf_brush_size(const char* name, pbrush* b, DWORD packed)
{
	HDC m = CreateMetaFileA(NULL);
	RECT rc = { 0, 0, 40, 30 };
	HMETAFILE hw;
	UINT n, off;
	BYTE* p;
	int found = 0;
	if (!m)
	{
		LOG("  %-13s no metafile\n", name);
		return;
	}
	FillRect(m, &rc, b->br);
	hw = CloseMetaFile(m);
	n = hw ? GetMetaFileBitsEx(hw, 0, NULL) : 0;
	p = n ? (BYTE*) malloc(n) : NULL;
	if (p && GetMetaFileBitsEx(hw, n, p))
		for (off = ((METAHEADER*) p)->mtHeaderSize * 2 ; off + 6 <= n ; )
		{
			DWORD sz = *(DWORD*) (p + off) * 2;
			WORD fn = *(WORD*) (p + off + 4);
			if (sz < 6 || off + sz > n || fn == 0)
				break;
			if (fn == 0x0142 && sz >= 10 + sizeof(BITMAPINFOHEADER))
			{
				const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*) (p + off + 10);
				LOG("  %-13s style %u %ldx%ld/%u record %lu area %lu packed %lu (+%ld)\n", name, *(WORD*) (p + off + 6),
					bh->biWidth, bh->biHeight, bh->biBitCount, sz, sz - 10, packed, (long) (sz - 10) - (long) packed);
				found = 1;
				break;
			}
			off += sz;
		}
	if (!found)
		LOG("  %-13s no dibpattern record (metafile %u bytes)\n", name, n);
	free(p);
	if (hw)
		DeleteMetaFile(hw);
}

/* (added in round 10) the padding bytes of the 24-bit rows of a style-3 WMF record (127x127 DDB: 3 bytes a row) */
static void wmf_row_padding(const char* name, pbrush* b)
{
	HDC m = CreateMetaFileA(NULL);
	RECT rc = { 0, 0, 40, 30 };
	HMETAFILE hw;
	UINT n, off;
	BYTE* p;
	int found = 0;
	if (!m)
		return;
	FillRect(m, &rc, b->br);
	hw = CloseMetaFile(m);
	n = hw ? GetMetaFileBitsEx(hw, 0, NULL) : 0;
	p = n ? (BYTE*) malloc(n) : NULL;
	if (p && GetMetaFileBitsEx(hw, n, p))
		for (off = ((METAHEADER*) p)->mtHeaderSize * 2 ; off + 6 <= n ; )
		{
			DWORD sz = *(DWORD*) (p + off) * 2;
			WORD fn = *(WORD*) (p + off + 4);
			if (sz < 6 || off + sz > n || fn == 0)
				break;
			if (fn == 0x0142 && sz >= 10 + sizeof(BITMAPINFOHEADER))
			{
				const BITMAPINFOHEADER* bh = (const BITMAPINFOHEADER*) (p + off + 10);
				int w = bh->biWidth, h = bh->biHeight < 0 ? -bh->biHeight : bh->biHeight, st, y, pad;
				const BYTE* a = p + off + 10 + bh->biSize;
				DWORD ps = 0, xs = 0, nz = 0;
				char line[160];
				if (bh->biBitCount != 24 || w <= 0 || w > 4096 || h > 4096 || bh->biSize > 64
						|| 10 + bh->biSize + (DWORD) stride(w, 24) * h > sz)
				{
					LOG("  %-13s not a 24-bit record that fits (%ux%u/%u)\n", name, w, h, bh->biBitCount);
					found = 1;
					break;
				}
				st = stride(w, 24);
				pad = st - 3 * w;
				line[0] = 0;
				for (y = 0 ; y < h ; y++)
				{
					int i;
					xs = xs * 31 + bytes_sum(a + st * y, 3 * w);
					for (i = 0 ; i < pad ; i++)
					{
						BYTE v = a[st * y + 3 * w + i];
						ps = ps * 31 + v;
						nz += v != 0;
						if (y < 6)
							sprintf(line + strlen(line), "%02x", v);
					}
					if (y < 6)
						strcat(line, " ");
				}
				LOG("  %-13s %dx%d pad %d a row: pixels sum %08lx, padding sum %08lx (%lu nonzero) first rows %s\n",
					name, w, h, pad, xs, ps, nz, line);
				found = 1;
				break;
			}
			off += sz;
		}
	if (!found)
		LOG("  %-13s no dibpattern record (metafile %u bytes)\n", name, n);
	free(p);
	if (hw)
		DeleteMetaFile(hw);
}

/* (added in round 10) an EMF FillRect / PatBlt with the brush played back scaled (into the left half of the target,
 * half height) and through EnumEnhMetaFile with a callback that plays each record; a WMF the same with a viewport
 * offset: the played-back pixels' sums */
static int CALLBACK mfplay_cb(HDC dc, HANDLETABLE* ht, const ENHMETARECORD* r, int n, LPARAM lp)
{
	(void) lp;
	PlayEnhMetaFileRecord(dc, ht, r, n);
	return 1;
}

static int CALLBACK mfplay_wcb(HDC dc, HANDLETABLE* ht, METARECORD* r, int n, LPARAM lp)
{
	(void) lp;
	PlayMetaFileRecord(dc, ht, r, n);
	return 1;
}

static void mf_play_line(const char* name, const char* how, target* t)
{
	int i, changed = 0;
	read_dc(t->dc, &g_out);
	for (i = 0 ; i < TW * TH ; i++)
		changed += (g_out.px[i] & 0xffffff) != (g_pre.px[i] & 0xffffff);
	LOG("  %-13s %-28s changed %d sum %08lx\n", name, how, changed,
		bytes_sum((const BYTE*) g_out.px, (DWORD) TW * TH * 4));
}

static void sec_mfround10(void)
{
	static const struct { int kind, bpp, w, h; const char* name; } br[] = {
		{ K_DIBSEC, 32, 64, 64, "dibsec32 64" }, { K_DIBSEC, 32, 753, 489, "dibsec32 753" },
		{ K_DIBSEC, 24, 64, 64, "dibsec24 64" }, { K_DIBSEC, 24, 200, 200, "dibsec24 200" },
		{ K_DIBSEC, 8, 64, 64, "dibsec8 64" }, { K_DIBSEC, 8, 300, 300, "dibsec8 300" },
		{ K_DDB, 32, 64, 64, "ddb64" }, { K_DDB, 32, 128, 128, "ddb128" }, { K_DDB, 32, 8, 8, "ddb8x8" },
		{ K_PACKED, 8, 128, 96, "packed8" }, { K_PACKED, 32, 128, 128, "packed32 128" }, { K_MONO, 1, 16, 16, "mono16" },
		{ K_MONO, 1, 64, 64, "mono64" } };
	static const int sizes[] = { 256, 300, 362, 400, 450, 512, 600, 700 };
	unsigned k;
	target t;
	HDC scr = GetDC(NULL);
	RECT fr;
	fr.left = fr.top = 0;
	fr.right = MulDiv(TW, GetDeviceCaps(scr, HORZSIZE) * 100, GetDeviceCaps(scr, HORZRES));
	fr.bottom = MulDiv(TH, GetDeviceCaps(scr, VERTSIZE) * 100, GetDeviceCaps(scr, VERTRES));
	LOG("[emfhdr] EMF brush record fields of a FillRect (added in round 10)\n");
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
	{
		pbrush b;
		make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
		if (!b.br)
			LOG("  %-13s no brush\n", br[k].name);
		else
			emf_brush_fields(br[k].name, &b);
		free_brush(&b);
	}
	LOG("[wmfsize] WMF dibpattern record of 32-bit packed DIB brushes: DIB area and packed size (added in round 10)\n");
	for (k = 0 ; k < sizeof(sizes) / sizeof(sizes[0]) ; k++)
	{
		pbrush b;
		char nm[32];
		sprintf(nm, "packed32 %d", sizes[k]);
		make_brush(&b, K_PACKED, sizes[k], sizes[k], 32);
		if (!b.br)
			LOG("  %-13s no brush\n", nm);
		else
			wmf_brush_size(nm, &b, sizeof(BITMAPINFOHEADER) + 4u * sizes[k] * sizes[k]);
		free_brush(&b);
	}
	LOG("[wmfpad] row padding of 24-bit style-3 WMF records (added in round 10)\n");
	{
		pbrush b;
		make_brush(&b, K_DDB, 127, 127, 32);
		if (b.br)
			wmf_row_padding("ddb 127", &b);
		free_brush(&b);
		make_brush(&b, K_DDB, 63, 9, 32);
		if (b.br)
			wmf_row_padding("ddb 63x9", &b);
		free_brush(&b);
	}
	LOG("[mfplay] metafile playback scaled, through EnumEnhMetaFile / EnumMetaFile callbacks (added in round 10)\n");
	if (!target_new(&t, T_DIB32))
	{
		ReleaseDC(NULL, scr);
		return;
	}
	for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
	{
		pbrush b;
		HDC m;
		HENHMETAFILE he;
		HMETAFILE hw;
		RECT r = { 0, 0, TW, TH }, half = { 0, 0, TW / 2, TH / 2 }, off = { 37, 23, TW + 37, TH + 23 };
		if (br[k].kind == K_DIBSEC && br[k].bpp != 32 && br[k].w > 64)
			continue;
		make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
		if (!b.br || (m = CreateEnhMetaFileA(scr, NULL, &fr, NULL)) == NULL)
		{
			LOG("  %-13s no brush or metafile\n", br[k].name);
			free_brush(&b);
			continue;
		}
		FillRect(m, &r, b.br);
		SelectObject(m, b.br);
		SetBrushOrgEx(m, 5, 3, NULL);
		PatBlt(m, 100, 50, 300, 200, PATINVERT);
		SelectObject(m, GetStockObject(WHITE_BRUSH));
		he = CloseEnhMetaFile(m);
		BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
		read_dc(t.dc, &g_pre);
		PlayEnhMetaFile(t.dc, he, &half);
		mf_play_line(br[k].name, "emf PlayEnhMetaFile half", &t);
		BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
		EnumEnhMetaFile(t.dc, he, mfplay_cb, NULL, &off);
		mf_play_line(br[k].name, "emf EnumEnhMetaFile at 37,23", &t);
		DeleteEnhMetaFile(he);
		if ((m = CreateMetaFileA(NULL)) != NULL)
		{
			FillRect(m, &r, b.br);
			SelectObject(m, b.br);
			PatBlt(m, 100, 50, 300, 200, PATINVERT);
			SelectObject(m, GetStockObject(WHITE_BRUSH));
			hw = CloseMetaFile(m);
			BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
			SetViewportOrgEx(t.dc, 37, 23, NULL);
			PlayMetaFile(t.dc, hw);
			SetViewportOrgEx(t.dc, 0, 0, NULL);
			mf_play_line(br[k].name, "wmf PlayMetaFile vporg 37,23", &t);
			BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
			SetMapMode(t.dc, MM_ANISOTROPIC);
			SetWindowExtEx(t.dc, 2, 2, NULL);
			SetViewportExtEx(t.dc, 1, 1, NULL);
			EnumMetaFile(t.dc, hw, mfplay_wcb, 0);
			SetMapMode(t.dc, MM_TEXT);
			mf_play_line(br[k].name, "wmf EnumMetaFile aniso /2", &t);
			DeleteMetaFile(hw);
		}
		free_brush(&b);
	}
	target_free(&t);
	ReleaseDC(NULL, scr);
}

/* (added in round 11) raw pixels for what [mfplay] and [mfbrush] could not settle:
 *  [mfplay24]: the [mfplay] WMF (FillRect, then PatBlt PATINVERT 100,50 300x200) played with the viewport origin at
 *  37,23 and the EMF (with SetBrushOrgEx 5,3 before the PatBlt) through EnumEnhMetaFile at 37,23, for 24-bit
 *  patterns (98 SE: the 24-bit DIB section's sums differ from the 32-bit one's, a 24-bit style-3 DDB record's sum
 *  from both; a FillRect + PatBlt of the same colours gives the 32-bit sums) and the 32-bit DIB section as the
 *  reference: the 32-bit target pixels (hex, the fourth byte included) of row 30 x 40..47 (FillRect only), row 73
 *  x 137..152 (the first PATINVERT row) and row 150 x 300..307;
 *  [dib8raw]: Rectangle with the NULL pen (16-bit GDI's 8x8 brush) of DDB brushes on the 8-bit DIB target (98 SE draws
 *  them in other colours than 95 and than its packed and DIB-section brushes of the same pixels: [dib8brush],
 *  [mfbrush]): the colours GetPixel answers for x 0..15 of rows 0..7, after the colours of the 8x8 corner of the
 *  pattern itself. */
static void mf24_line(const char* name, const char* how, target* t)
{
	static const int rows[3][2] = { { 30, 40 }, { 73, 137 }, { 150, 300 } };
	char line[1024];
	int i, x;
	line[0] = 0;
	read_dc(t->dc, &g_out);
	for (i = 0 ; i < 3 ; i++)
	{
		int n = i == 1 ? 16 : 8;
		sprintf(line + strlen(line), " %d:", rows[i][0]);
		for (x = 0 ; x < n ; x++)
			sprintf(line + strlen(line), " %08lx", g_out.px[rows[i][0] * TW + rows[i][1] + x]);
	}
	LOG("  %-13s %-28s%s\n", name, how, line);
}

static int CALLBACK mf24_cb(HDC dc, HANDLETABLE* ht, const ENHMETARECORD* r, int n, LPARAM lp)
{
	(void) lp;
	PlayEnhMetaFileRecord(dc, ht, r, n);
	return 1;
}

static void sec_round11(void)
{
	static const struct { int kind, bpp, w, h; const char* name; } br[] = {
		{ K_DIBSEC, 24, 64, 64, "dibsec24 64" }, { K_DDB, 32, 64, 64, "ddb64" }, { K_DIBSEC, 32, 64, 64, "dibsec32 64" },
		{ K_DDB, 32, 8, 8, "ddb8x8" } };
	static const struct { int kind, bpp, w, h; const char* name; } br8[] = {
		{ K_DDB, 32, 8, 8, "ddb32 8x8" }, { K_DDB, 32, 64, 64, "ddb64" }, { K_PACKED, 32, 8, 8, "packed32 8x8" } };
	unsigned k;
	target t;
	HDC scr = GetDC(NULL);
	RECT fr;
	fr.left = fr.top = 0;
	fr.right = MulDiv(TW, GetDeviceCaps(scr, HORZSIZE) * 100, GetDeviceCaps(scr, HORZRES));
	fr.bottom = MulDiv(TH, GetDeviceCaps(scr, VERTSIZE) * 100, GetDeviceCaps(scr, VERTRES));
	LOG("[mfplay24] metafile playback of 24-bit patterns, raw pixels (added in round 11)\n");
	if (target_new(&t, T_DIB32))
	{
		for (k = 0 ; k < sizeof(br) / sizeof(br[0]) ; k++)
		{
			pbrush b;
			HDC m;
			HENHMETAFILE he;
			HMETAFILE hw;
			RECT r = { 0, 0, TW, TH }, off = { 37, 23, TW + 37, TH + 23 };
			make_brush(&b, br[k].kind, br[k].w, br[k].h, br[k].bpp);
			if (!b.br)
			{
				LOG("  %-13s no brush\n", br[k].name);
				free_brush(&b);
				continue;
			}
			if ((m = CreateMetaFileA(NULL)) != NULL)
			{
				FillRect(m, &r, b.br);
				SelectObject(m, b.br);
				PatBlt(m, 100, 50, 300, 200, PATINVERT);
				SelectObject(m, GetStockObject(WHITE_BRUSH));
				hw = CloseMetaFile(m);
				BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
				SetViewportOrgEx(t.dc, 37, 23, NULL);
				PlayMetaFile(t.dc, hw);
				SetViewportOrgEx(t.dc, 0, 0, NULL);
				mf24_line(br[k].name, "wmf PlayMetaFile vporg 37,23", &t);
				DeleteMetaFile(hw);
			}
			if ((m = CreateEnhMetaFileA(scr, NULL, &fr, NULL)) != NULL)
			{
				FillRect(m, &r, b.br);
				SelectObject(m, b.br);
				SetBrushOrgEx(m, 5, 3, NULL);
				PatBlt(m, 100, 50, 300, 200, PATINVERT);
				SelectObject(m, GetStockObject(WHITE_BRUSH));
				he = CloseEnhMetaFile(m);
				BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
				EnumEnhMetaFile(t.dc, he, mf24_cb, NULL, &off);
				mf24_line(br[k].name, "emf EnumEnhMetaFile at 37,23", &t);
				DeleteEnhMetaFile(he);
			}
			free_brush(&b);
		}
		target_free(&t);
	}
	LOG("[dib8raw] Rectangle (NULL pen) with DDB brushes on the 8-bit DIB target, colours (added in round 11)\n");
	if (target_new(&t, T_DIB8))
	{
		for (k = 0 ; k < sizeof(br8) / sizeof(br8[0]) ; k++)
		{
			pbrush b;
			char line[2048];
			int x, y;
			HGDIOBJ op, ob;
			make_brush(&b, br8[k].kind, br8[k].w, br8[k].h, br8[k].bpp);
			if (!b.br)
			{
				LOG("  %-13s no brush\n", br8[k].name);
				free_brush(&b);
				continue;
			}
			strcpy(line, " pattern");
			for (y = 0 ; y < 8 ; y++)
				for (x = 0 ; x < 8 ; x++)
					sprintf(line + strlen(line), " %06lx", b.tile.px[y * b.w + x] & 0xffffff);
			LOG("  %-13s%s\n", br8[k].name, line);
			BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
			op = SelectObject(t.dc, GetStockObject(NULL_PEN));
			ob = SelectObject(t.dc, b.br);
			Rectangle(t.dc, 0, 0, 41, 25);
			SelectObject(t.dc, ob);
			SelectObject(t.dc, op);
			GdiFlush();
			line[0] = 0;
			for (y = 0 ; y < 8 ; y++)
			{
				sprintf(line + strlen(line), " %d:", y);
				for (x = 0 ; x < 16 ; x++)
					sprintf(line + strlen(line), " %06lx", px_rgb(GetPixel(t.dc, x, y)));
			}
			LOG("  %-13s%s\n", br8[k].name, line);
			free_brush(&b);
		}
		target_free(&t);
	}
	ReleaseDC(NULL, scr);
}

/* [printer] only with a printer name on the command line (k98brush log "printer name"): one page per brush with
 * FillRect, PatBlt and Rectangle, printed into a file beside the log (DOCINFO lpszOutput, so no port is used);
 * the file's size and checksum. Equal files need the same driver on both systems. */
static void sec_printer(const char* printer)
{
	HDC dc;
	DOCINFOA di;
	char out[MAX_PATH], *e;
	unsigned k;
	HANDLE fh;
	strcpy(out, g_log);
	e = strrchr(out, '\\');
	strcpy(e ? e + 1 : out, "K98PRN.PRN");
	LOG("[printer] \"%s\"\n", printer);
	dc = CreateDCA(NULL, printer, NULL, NULL);
	if (!dc)
	{
		LOG("  CreateDC failed (%lu)\n", GetLastError());
		return;
	}
	LOG("  technology %d, raster caps %04x, %dx%d dpi\n", GetDeviceCaps(dc, TECHNOLOGY), GetDeviceCaps(dc, RASTERCAPS),
		GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY));
	ZeroMemory(&di, sizeof(di));
	di.cbSize = sizeof(di);
	di.lpszDocName = "k98brush";
	di.lpszOutput = out;
	DeleteFileA(out);
	LOG("  StartDoc %d\n", StartDocA(dc, &di) > 0);
	for (k = 0 ; k < NBRS ; k++)
	{
		pbrush b;
		RECT r = { 100, 100, 1100, 700 };
		HGDIOBJ ob;
		int r1, r2, r3;
		make_brush(&b, g_brs[k].kind, g_brs[k].w, g_brs[k].h, g_brs[k].bpp);
		if (!b.br)
			continue;
		StartPage(dc);
		r1 = FillRect(dc, &r, b.br);
		ob = SelectObject(dc, b.br);
		r2 = PatBlt(dc, 100, 800, 1000, 600, PATCOPY);
		r3 = Rectangle(dc, 100, 1500, 1100, 2100);
		SelectObject(dc, ob);
		LOG("  %-10s FillRect %s PatBlt %d Rectangle %d EndPage %d\n", g_brs[k].name, r1 ? "nonzero" : "0", r2, r3,
			EndPage(dc) > 0);
		free_brush(&b);
	}
	LOG("  EndDoc %d\n", EndDoc(dc) > 0);
	DeleteDC(dc);
	fh = CreateFileA(out, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (fh == INVALID_HANDLE_VALUE)
		LOG("  no output file\n");
	else
	{
		DWORD n = GetFileSize(fh, NULL), got = 0;
		BYTE* p = (BYTE*) malloc(n + 1);
		if (p && ReadFile(fh, p, n, &got, NULL))
			LOG("  output %lu bytes, sum %08lx\n", got, bytes_sum(p, got));
		free(p);
		CloseHandle(fh);
	}
}

/* (added in round 12) [mfrec]: the [mfplay] EMF (FillRect, SetBrushOrgEx(5, 3), PatBlt PATINVERT) of a 64x64 32-bit DIB
 * section brush, record by record: the types (decimal) as CloseEnhMetaFile wrote them and, for EMR_SETBRUSHORGEX (13),
 * its origin. On 95 with the round-11 build the [mfplay] EMF sums stayed those of brush origin 0,0, as if the playback
 * never saw an EMR_SETBRUSHORGEX record - does 95's GDI write one? Then the same EMF through EnumEnhMetaFile: the
 * DC's brush origin (GetBrushOrgEx) after each record is played. */
static int CALLBACK mfrec_cb(HDC dc, HANDLETABLE* ht, const ENHMETARECORD* r, int n, LPARAM lp)
{
	char* line = (char*) lp;
	POINT o = { -1, -1 };
	PlayEnhMetaFileRecord(dc, ht, r, n);
	GetBrushOrgEx(dc, &o);
	if (strlen(line) < 900)
		sprintf(line + strlen(line), " %lu@%ld,%ld", r->iType, o.x, o.y);
	return 1;
}

static void sec_round12(void)
{
	pbrush b;
	HDC scr = GetDC(NULL), m;
	HENHMETAFILE he;
	RECT r = { 0, 0, TW, TH }, fr, off = { 37, 23, TW + 37, TH + 23 };
	target t;
	char line[1024];
	LOG("[mfrec] the [mfplay] EMF record by record (added in round 12)\n");
	fr.left = fr.top = 0;
	fr.right = MulDiv(TW, GetDeviceCaps(scr, HORZSIZE) * 100, GetDeviceCaps(scr, HORZRES));
	fr.bottom = MulDiv(TH, GetDeviceCaps(scr, VERTSIZE) * 100, GetDeviceCaps(scr, VERTRES));
	make_brush(&b, K_DIBSEC, 64, 64, 32);
	if (!b.br || (m = CreateEnhMetaFileA(scr, NULL, &fr, NULL)) == NULL)
	{
		LOG("  no brush or metafile\n");
		free_brush(&b);
		ReleaseDC(NULL, scr);
		return;
	}
	FillRect(m, &r, b.br);
	SelectObject(m, b.br);
	SetBrushOrgEx(m, 5, 3, NULL);
	PatBlt(m, 100, 50, 300, 200, PATINVERT);
	SelectObject(m, GetStockObject(WHITE_BRUSH));
	he = CloseEnhMetaFile(m);
	if (he)
	{
		UINT n = GetEnhMetaFileBits(he, 0, NULL), o;
		BYTE* p = n ? (BYTE*) malloc(n) : NULL;
		line[0] = 0;
		if (p && GetEnhMetaFileBits(he, n, p) == n)
			for (o = 0 ; o + 8 <= n ; )
			{
				const ENHMETARECORD* e = (const ENHMETARECORD*) (p + o);
				if (e->nSize < 8 || o + e->nSize > n || strlen(line) > 900)
					break;
				sprintf(line + strlen(line), " %lu", e->iType);
				if (e->iType == EMR_SETBRUSHORGEX && e->nSize >= sizeof(EMRSETBRUSHORGEX))
					sprintf(line + strlen(line), "(%ld,%ld)", ((const EMRSETBRUSHORGEX*) e)->ptlOrigin.x,
						((const EMRSETBRUSHORGEX*) e)->ptlOrigin.y);
				o += e->nSize;
			}
		free(p);
		LOG("  dibsec32 64  records%s\n", line);
		if (target_new(&t, T_DIB32))
		{
			line[0] = 0;
			BitBlt(t.dc, 0, 0, TW, TH, g_bg.dc, 0, 0, SRCCOPY);
			EnumEnhMetaFile(t.dc, he, mfrec_cb, line, &off);
			LOG("  dibsec32 64  EnumEnhMetaFile at 37,23: record@brush origin%s\n", line);
			target_free(&t);
		}
		DeleteEnhMetaFile(he);
	}
	free_brush(&b);
	ReleaseDC(NULL, scr);
}

int main(int argc, char** argv)
{
	GetModuleFileNameA(NULL, g_self, sizeof(g_self));
	if (argc >= 4 && !strcmp(argv[1], "inv"))
	{
		inv_child(atoi(argv[2]), argv[3]);
		return 0;
	}
	strcpy(g_log, argc >= 2 ? argv[1] : "C:\\K98BRUSH.LOG");
	g = fopen(g_log, "w");
	if (!g)
		return 1;
	{
		HDC scr = GetDC(NULL);
		LOG("k98brush: version %s, screen %d bpp\n", (GetVersion() & 0xffff) == 0x0004 ? "4.0" :
			(GetVersion() & 0xffff) == 0x0a04 ? "4.10" : "other", GetDeviceCaps(scr, BITSPIXEL) * GetDeviceCaps(scr, PLANES));
		ReleaseDC(NULL, scr);
	}
	if (!dib_new(&g_bg, TW, TH) || !dib_new(&g_pre, TW, TH) || !dib_new(&g_out, TW, TH) || !dib_new(&g_exp, TW, TH)
			|| !dib_new(&g_exp8, TW, TH))
	{
		LOG("no memory\n");
		return 1;
	}
	background();
	sec_create();
	sec_fill();
	sec_targets();
	sec_window();
	sec_invalid();
	sec_small();
	sec_window2();
	sec_invalid_range("[invalid2]", NINV, NINV2);
	sec_dib8brush();
	sec_diag();
	sec_invalid_range("[invalid3]", NINV2, NINV3);
	sec_small2();
	sec_dib8ddb();
	sec_path();
	sec_meta();
	sec_pklimit();
	sec_mfbrush();
	sec_window3();
	sec_getobj();
	if (argc >= 3)
		sec_printer(argv[2]);
	sec_wmfhdr();   /* added in round 7: after every older line */
	sec_wmfbits();  /* added in round 8: after every older line */
	sec_mfround10(); /* added in round 10: [emfhdr] [wmfsize] [wmfpad] [mfplay], after every older line */
	sec_round11();   /* added in round 11: [mfplay24] [dib8raw], after every older line */
	sec_round12();   /* added in round 12: [mfrec], after every older line */
	LOG("done\n");
	fclose(g);
	return 0;
}
