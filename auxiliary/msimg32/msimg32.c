/*
 *  KernelEx
 *  Copyright (C) 2008, Tihiy
 *  Copyright 1993, 1994 Alexandre Julliard
 *  Copyright 1997 Bertho A. Stultiens
 *            1999 Huw D M Davies
 * 
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 *
 *  KernelEx is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

#include <windows.h>
#include "kexcoresdk.h"
#define INITBITMAPINFO(bInfo,cx,cy) \
	ZeroMemory(&bInfo,sizeof(BITMAPINFO)); \
	bInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); \
	bInfo.bmiHeader.biWidth = cx; \
	bInfo.bmiHeader.biHeight = cy; \
	bInfo.bmiHeader.biPlanes = 1; \
	bInfo.bmiHeader.biBitCount = 32;

#ifndef GRADIENT_FILL_RECT_H
#define GRADIENT_FILL_RECT_H 0x00
#define GRADIENT_FILL_RECT_V 0x01
#define GRADIENT_FILL_TRIANGLE 0x02
#define GRADIENT_FILL_OP_FLAG 0xff
#endif

#ifndef AC_SRC_ALPHA
#define AC_SRC_ALPHA 0x01
#endif
	
BOOL WINAPI DllMain (HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
	if (fdwReason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(hinstDLL);
	return TRUE;
}


/* win95 port: the bitmap selected into a memory DC (DIB section or DDB): its size and depth, FALSE for other DCs */
static BOOL dc_bitmap(HDC dc, BITMAP* bm)
{
	HGDIOBJ h;
	if ( GetObjectType(dc) != OBJ_MEMDC || (h = GetCurrentObject(dc, OBJ_BITMAP)) == NULL )
		return FALSE;
	ZeroMemory(bm, sizeof(*bm));
	return GetObject(h, sizeof(*bm), bm) == (int) sizeof(BITMAP);
}

/* win95 port: Windows 95 (KernelEx-95); 98/ME with KernelEx keep 4.5.2's code */
static BOOL is_w95(void)
{
	return (kexGetVersion() & 0x8000ffff) == 0x80000004;
}

/* win95 port: the first AlphaBlend, TransparentBlt or GradientFill of a process leaves last error 0 on 98 SE before
 * its checks set one (measured with verify/k98img.c, 98 SE's own MSIMG32, every case in a child process: each
 * child's first call - AlphaBlend SCA 128 of every depth and every 8-bit AlphaBlend, which runs alone, the first
 * GradientFill of a child (RECT_H, NULL vertices, NULL meshes, TRIANGLE partly outside) and the first TransparentBlt
 * (NULL source DC after the fault) - shows 0 where the same call later in a child leaves 57005; checks that set an
 * error (87, 6) still do). One flag for the three functions: whether 98's is per process or per function is not
 * measured yet ([first] in verify/k98img.c). This DLL's data is per process (private base address). */
static LONG first_done;

static void first_call(void)
{
	if ( !InterlockedExchange(&first_done, 1) )
		SetLastError(0);
}

/* win95 port: the bits per pixel of the DIB section selected into dc (a memory DC), else 0 */
static int dc_dib_bpp(HDC dc)
{
	HGDIOBJ h;
	DIBSECTION ds;
	if ( GetObjectType(dc) != OBJ_MEMDC || (h = GetCurrentObject(dc, OBJ_BITMAP)) == NULL )
		return 0;
	ZeroMemory(&ds, sizeof(ds));
	if ( GetObject(h, sizeof(ds), &ds) != (int) sizeof(ds) || !ds.dsBm.bmBits )
		return 0;
	return ds.dsBmih.biBitCount;
}

/* win95 port (round 6): direct access to the bits of a BI_RGB DIB section of 8, 24 or 32 bits per pixel selected
 * into a memory DC, for the cases where 98 SE's MSIMG32 output is known exactly (verify/k98img.c, checksums of 98's
 * repeatable answers reproduced offline); everything else keeps drawing through GDI */
typedef struct
{
	BYTE* bits;
	int w, h, bpp;
	LONG stride;
	BOOL topdown;
	int npal;
	BITMAPINFOHEADER bih;   /* right before pal: a BITMAPINFO of this format for k95dib_order */
	RGBQUAD pal[256];
	HRGN clip;          /* the DC's clip region (device units), NULL = none */
	RECT clipbox;
	BOOL cliprect;      /* the clip region is the rectangle clipbox */
} k95dib;

/* RGB of pixel x of a row of d's format (8-bit: through d's colour table) */
static DWORD k95dib_rowrgb(const k95dib* d, const BYTE* row, int x)
{
	if ( d->bpp == 16 )
	{
		unsigned v = row[x * 2] | (row[x * 2 + 1] << 8);
		return RGB((v >> 10 & 31) << 3, (v >> 5 & 31) << 3, (v & 31) << 3);
	}
	if ( d->bpp <= 8 )
	{
		int i = d->bpp == 1 ? (row[x >> 3] >> (7 - (x & 7))) & 1 : row[x];
		const RGBQUAD* q = &d->pal[i < d->npal ? i : 0];
		return RGB(q->rgbRed, q->rgbGreen, q->rgbBlue);
	}
	row += x * (d->bpp / 8);
	return RGB(row[2], row[1], row[0]);
}

static BOOL k95dib_rows_equal(const k95dib* d, const BYTE* a, const BYTE* b)
{
	int x;
	for (x = 0 ; x < d->w ; x++)
		if ( k95dib_rowrgb(d, a, x) != k95dib_rowrgb(d, b, x) )
			return FALSE;
	return TRUE;
}

/* the row order of the bits: GetObject's biHeight is negative only for some top-down DIB sections (Wine, at least,
 * answers a positive one for them, and 95's answer is not known), so with a positive one the order is found out:
 * one device row whose memory row r differs from row h-1-r is copied with BitBlt into a 1-row DIB section of the same
 * format and compared with both. FALSE = not known (a picture that reads the same upside down, or a failure). */
static BOOL k95dib_order(HDC dc, k95dib* d)
{
	BYTE* tmp = NULL;
	HBITMAP bm;
	HDC tdc;
	int r;
	BOOL ok = FALSE;
	if ( d->h == 1 )
	{
		d->topdown = TRUE;
		return TRUE;
	}
	for (r = 0 ; r < d->h / 2 ; r++)
		if ( !k95dib_rows_equal(d, d->bits + (LONG) r * d->stride, d->bits + (LONG) (d->h - 1 - r) * d->stride) )
			break;
	if ( r >= d->h / 2 )
		return FALSE;
	d->bih.biSize = sizeof(BITMAPINFOHEADER);
	d->bih.biWidth = d->w;
	d->bih.biHeight = -1;
	d->bih.biPlanes = 1;
	d->bih.biBitCount = (WORD) d->bpp;
	d->bih.biCompression = BI_RGB;
	d->bih.biSizeImage = 0;
	d->bih.biXPelsPerMeter = d->bih.biYPelsPerMeter = 0;
	d->bih.biClrUsed = d->bpp <= 8 ? (DWORD) d->npal : 0;
	d->bih.biClrImportant = 0;
	bm = CreateDIBSection(dc, (BITMAPINFO*) &d->bih, DIB_RGB_COLORS, (void**) &tmp, NULL, 0);
	tdc = bm ? CreateCompatibleDC(dc) : NULL;
	if ( bm && tdc && tmp && SaveDC(dc) )
	{
		HGDIOBJ old = SelectObject(tdc, bm);
		SetMapMode(dc, MM_TEXT);
		SetWindowOrgEx(dc, 0, 0, NULL);
		SetViewportOrgEx(dc, 0, 0, NULL);
		if ( BitBlt(tdc, 0, 0, d->w, 1, dc, 0, r, SRCCOPY) )
		{
			BOOL top, bottom;
			GdiFlush();
			top = k95dib_rows_equal(d, tmp, d->bits + (LONG) r * d->stride);
			bottom = k95dib_rows_equal(d, tmp, d->bits + (LONG) (d->h - 1 - r) * d->stride);
			if ( top != bottom )
			{
				d->topdown = top;
				ok = TRUE;
			}
		}
		RestoreDC(dc, -1);
		SelectObject(tdc, old);
	}
	if ( tdc )
		DeleteDC(tdc);
	if ( bm )
		DeleteObject(bm);
	return ok;
}

/* mono: a 1-bit DIB section is taken as well (a TransparentBlt source only: k95dib_get reads it, nothing writes it);
 * K95DIB_16: a BI_RGB 16-bit (5-5-5) one as well (a destination only: GradientFill's k95dib_put_dither, round 10
 * TransparentBlt's k95dib_put and AlphaBlend write it; k95dib_get does not read it) */
#define K95DIB_MONO 1
#define K95DIB_16 2
static BOOL k95dib_open_any(HDC dc, k95dib* d, int mono)
{
	HGDIOBJ h;
	DIBSECTION ds;
	d->bits = NULL;
	d->npal = 0;
	d->clip = NULL;
	d->cliprect = FALSE;
	if ( !dc || GetObjectType(dc) != OBJ_MEMDC || (h = GetCurrentObject(dc, OBJ_BITMAP)) == NULL )
		return FALSE;
	ZeroMemory(&ds, sizeof(ds));
	if ( GetObject(h, sizeof(ds), &ds) != (int) sizeof(ds) || !ds.dsBm.bmBits || ds.dsBmih.biCompression != BI_RGB
		|| (ds.dsBmih.biBitCount != 8 && ds.dsBmih.biBitCount != 24 && ds.dsBmih.biBitCount != 32
			&& !((mono & K95DIB_MONO) && ds.dsBmih.biBitCount == 1)
			&& !((mono & K95DIB_16) && ds.dsBmih.biBitCount == 16))
		|| ds.dsBm.bmWidth <= 0 || ds.dsBm.bmHeight <= 0 )
		return FALSE;
	d->bits = (BYTE*) ds.dsBm.bmBits;
	d->w = ds.dsBm.bmWidth;
	d->h = ds.dsBm.bmHeight;
	d->bpp = ds.dsBmih.biBitCount;
	d->stride = ((d->w * d->bpp + 31) / 32) * 4;
	if ( d->bpp <= 8 && (d->npal = (int) GetDIBColorTable(dc, 0, 256, d->pal)) <= 0 )
		return FALSE;
	GdiFlush();
	d->topdown = ds.dsBmih.biHeight < 0;
	if ( !d->topdown && !k95dib_order(dc, d) )
		return FALSE;
	d->clip = CreateRectRgn(0, 0, 0, 0);
	if ( !d->clip )
		return FALSE;
	if ( GetClipRgn(dc, d->clip) != 1 )
	{
		DeleteObject(d->clip);
		d->clip = NULL;
	}
	else
		d->cliprect = GetRgnBox(d->clip, &d->clipbox) == SIMPLEREGION;
	return TRUE;
}

static BOOL k95dib_open(HDC dc, k95dib* d)
{
	return k95dib_open_any(dc, d, FALSE);
}

static void k95dib_close(k95dib* d)
{
	if ( d->clip )
		DeleteObject(d->clip);
	d->clip = NULL;
}

/* the pixel (x, y) (device units, inside the bitmap) is drawn: not cut by the clip region */
static BOOL k95dib_visible(const k95dib* d, int x, int y)
{
	if ( !d->clip )
		return TRUE;
	if ( d->cliprect )
		return x >= d->clipbox.left && x < d->clipbox.right && y >= d->clipbox.top && y < d->clipbox.bottom;
	return PtInRegion(d->clip, x, y);
}

static BYTE* k95dib_px(const k95dib* d, int x, int y)
{
	return d->bits + (LONG) (d->topdown ? y : d->h - 1 - y) * d->stride + x * (d->bpp / 8);
}

/* the colour of a pixel (inside the bitmap) as R, G, B (and the fourth byte of a 32-bit pixel) */
static void k95dib_get(const k95dib* d, int x, int y, BYTE* rgba)
{
	const BYTE* p;
	if ( d->bpp == 1 )
	{
		const BYTE* row = d->bits + (LONG) (d->topdown ? y : d->h - 1 - y) * d->stride;
		int i = (row[x >> 3] >> (7 - (x & 7))) & 1;
		const RGBQUAD* q = &d->pal[i < d->npal ? i : 0];
		rgba[0] = q->rgbRed; rgba[1] = q->rgbGreen; rgba[2] = q->rgbBlue; rgba[3] = 0;
		return;
	}
	p = k95dib_px(d, x, y);
	if ( d->bpp == 8 )
	{
		const RGBQUAD* q = &d->pal[*p < d->npal ? *p : 0];
		rgba[0] = q->rgbRed; rgba[1] = q->rgbGreen; rgba[2] = q->rgbBlue; rgba[3] = 0;
		return;
	}
	rgba[0] = p[2]; rgba[1] = p[1]; rgba[2] = p[0];
	rgba[3] = d->bpp == 32 ? p[3] : 0;
}

/* the colour table entry 98 SE's MSIMG32 picks for a colour drawn into an 8-bit DIB section: the colour cut to 5
 * bits per channel and taken at the middle of that step ((c >> 3) << 3 | 4), then the nearest entry (squared
 * distance, the first of equal ones) - reproduces 98's TransparentBlt stretch x2 from a 32-bit source into the 6x6x6
 * + greys DIB section of verify/k98img.c exactly (plain nearest colour does not); cache: 32768 entries, entry + 1, 0 = not yet.
 * cut FALSE: the nearest entry to the exact colour (98's "8-bit source, stretch x2" into an 8-bit DIB section - the
 * 5-bit cut would move some of its greys), no cache. */
static BYTE k95dib_index(const k95dib* d, const BYTE* rgb, short* cache, BOOL cut)
{
	int key = ((rgb[0] >> 3) << 10) | ((rgb[1] >> 3) << 5) | (rgb[2] >> 3);
	int r, g, b, i, best = 0;
	DWORD bestd = 0xffffffff;
	if ( !cut )
		cache = NULL;
	if ( cache && cache[key] )
		return (BYTE) (cache[key] - 1);
	r = cut ? ((rgb[0] >> 3) << 3) | 4 : rgb[0];
	g = cut ? ((rgb[1] >> 3) << 3) | 4 : rgb[1];
	b = cut ? ((rgb[2] >> 3) << 3) | 4 : rgb[2];
	for (i = 0 ; i < d->npal ; i++)
	{
		int dr = d->pal[i].rgbRed - r, dg = d->pal[i].rgbGreen - g, db = d->pal[i].rgbBlue - b;
		DWORD dist = (DWORD) (dr * dr + dg * dg + db * db);
		if ( dist < bestd )
		{
			bestd = dist;
			best = i;
		}
	}
	if ( cache )
		cache[key] = (short) (best + 1);
	return (BYTE) best;
}

/* writes R, G, B (and the fourth byte of a 32-bit pixel) to a pixel inside the bitmap. A 16-bit (5-5-5) pixel: each
 * channel cut to its top 5 bits (round 10: 98 SE's TransparentBlt "stretch x2" from a 32-bit source and
 * [transparent2] "8-bit source, stretch x2" into the 16-bit DIB section of verify/k98img.c, checksums recomputed
 * offline - rounding, or SetPixelV's max(c - 4, 0) >> 3, give other sums) */
static void k95dib_put(const k95dib* d, int x, int y, const BYTE* rgba, short* cache)
{
	BYTE* p = k95dib_px(d, x, y);
	if ( d->bpp == 8 )
	{
		*p = k95dib_index(d, rgba, cache, TRUE);
		return;
	}
	if ( d->bpp == 16 )
	{
		unsigned v = (unsigned) (rgba[0] >> 3) << 10 | (unsigned) (rgba[1] >> 3) << 5 | (rgba[2] >> 3);
		p[0] = (BYTE) v;
		p[1] = (BYTE) (v >> 8);
		return;
	}
	p[0] = rgba[2]; p[1] = rgba[1]; p[2] = rgba[0];
	if ( d->bpp == 32 )
		p[3] = rgba[3];
}

/* win95 port (round 8): a GradientFill pixel as 98 SE's MSIMG32 writes it. 16- and 8-bit DIB sections get an
 * ordered dither to the 6x6x6 cube (levels 0, 51, ..., 255 of each channel): level = (c + t) / 51, c the 8-bit
 * channel, t = M * 51 / 256 with M = 16 * D[y & 3][x & 3] + D[(y >> 2) & 3][(x >> 2) & 3] (bitmap coordinates)
 * and D the 4x4 Bayer matrix with its lowest bit flipped. Derived from verify/k98img.c [r7pix] "dith y0".."dith y15"
 * on 98 SE (s98h: one threshold per pixel, the same for R, G and B and for every level, 240 of the 256 pixels
 * measured - row 7's child died on 98 - all of them reproduced, the matrix leaves no freedom); "dith low ff": the
 * low 8 bits of the colour do not count. Checked against [r6pix] "RECT_H row 10 raw" (x 4..59: tied to the bitmap,
 * not the rectangle; the period 16 holds there), "gtri rows" (every row's ends) and [r7pix] "tri alpha", 16 and 8
 * bits. 16 bits: the cube level as 5 bits (0, 6, 12, 19, 25, 31). 8 bits: the colour table entry k95dib_index picks
 * for the cube colour (its 5-bit cut sends level 2 of a grey, 102, to the probe's grey 104 - 98's "dith" lines on
 * 8 bits show such a non-cube entry at every pixel; with the cube colour as is they would not); cc: 216 entries,
 * entry + 1, 0 = not yet. 24 and 32 bits: as k95dib_put (98: no dither there, [r7pix] 32/24 equal). */
static const BYTE k95_dith4[4][4] = { { 1, 9, 3, 11 }, { 13, 5, 15, 7 }, { 2, 10, 0, 8 }, { 14, 6, 12, 4 } };

static void k95dib_put_dither(const k95dib* d, int x, int y, const BYTE* rgba, short* cc)
{
	static const BYTE l5[6] = { 0, 6, 12, 19, 25, 31 };
	int t, ch, l[3];
	BYTE* p;
	if ( d->bpp != 16 && d->bpp != 8 )
	{
		k95dib_put(d, x, y, rgba, NULL);
		return;
	}
	t = (16 * k95_dith4[y & 3][x & 3] + k95_dith4[(y >> 2) & 3][(x >> 2) & 3]) * 51 / 256;
	for (ch = 0 ; ch < 3 ; ch++)
	{
		l[ch] = (rgba[ch] + t) / 51;
		if ( l[ch] > 5 )
			l[ch] = 5;
	}
	p = k95dib_px(d, x, y);
	if ( d->bpp == 16 )
	{
		unsigned v = (unsigned) l5[l[0]] << 10 | (unsigned) l5[l[1]] << 5 | l5[l[2]];
		p[0] = (BYTE) v;
		p[1] = (BYTE) (v >> 8);
	}
	else
	{
		int k = l[0] + 6 * l[1] + 36 * l[2];
		if ( !cc || !cc[k] )
		{
			BYTE c[3];
			c[0] = (BYTE) (l[0] * 51); c[1] = (BYTE) (l[1] * 51); c[2] = (BYTE) (l[2] * 51);
			*p = k95dib_index(d, c, NULL, TRUE);
			if ( cc )
				cc[k] = (short) (*p + 1);
		}
		else
			*p = (BYTE) (cc[k] - 1);
	}
}

/* a rectangle in logical units of dc to device units; FALSE when it turns into an empty or mirrored one */
static BOOL k95_rect_to_dev(HDC dc, int x, int y, int w, int h, RECT* r)
{
	POINT pt[2];
	pt[0].x = x; pt[0].y = y;
	pt[1].x = x + w; pt[1].y = y + h;
	if ( !LPtoDP(dc, pt, 2) || pt[1].x <= pt[0].x || pt[1].y <= pt[0].y )
		return FALSE;
	r->left = pt[0].x; r->top = pt[0].y;
	r->right = pt[1].x; r->bottom = pt[1].y;
	return TRUE;
}

/* 98 SE's MSIMG32 sampling when the source and destination sizes differ: destination pixel i takes source pixel
 * ((2i + 1) * source size) / (2 * destination size) (pixel centres) - measured with AlphaBlend, verify/k98img.c
 * [alpha2] "clipped, shrink 32x24 to 16x12" (32- and 24-bit DIB sections: floor sampling does not give 98's sums);
 * for a stretch by 2 it is the same as i / 2 (98's TransparentBlt stretch x2 sums) */
static int k95_sample(int i, int ssize, int dsize)
{
	return (int) (((DWORD) (2 * i + 1) * (DWORD) ssize) / (2 * (DWORD) dsize));
}

/* win95 port (round 6): AlphaBlend's copy of a source rectangle of another size into dst (a bottom-up 32-bit DIB
 * section of wd x hd selected into dstdc), sampled as 98 does (k95_sample) instead of StretchBlt (whose default
 * BLACKONWHITE mode ANDs the pixels of a shrink together): the source rectangle is copied 1:1 into a 32-bit DIB
 * section first (the alpha bytes of a 32-bit source stay), then each destination pixel takes its sample. */
static void k95_alpha_resample(HDC dstdc, RGBQUAD* dst, int wd, int hd, HDC hdcSrc, int xs, int ys, int ws, int hs)
{
	BITMAPINFO bi;
	RGBQUAD* tmp = NULL;
	HBITMAP bm;
	HDC dc;
	int i, j;
	ZeroMemory(&bi, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi.bmiHeader.biWidth = ws;
	bi.bmiHeader.biHeight = -hs;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bm = CreateDIBSection(hdcSrc, &bi, DIB_RGB_COLORS, (void**) &tmp, NULL, 0);
	dc = bm ? CreateCompatibleDC(hdcSrc) : NULL;
	if ( !bm || !dc || !tmp )
	{
		if ( dc )
			DeleteDC(dc);
		if ( bm )
			DeleteObject(bm);
		StretchBlt(dstdc, 0, 0, wd, hd, hdcSrc, xs, ys, ws, hs, SRCCOPY);
		return;
	}
	bm = (HBITMAP) SelectObject(dc, bm);
	BitBlt(dc, 0, 0, ws, hs, hdcSrc, xs, ys, SRCCOPY);
	GdiFlush();
	for (j = 0 ; j < hd ; j++)
	{
		const RGBQUAD* srow = tmp + (LONG) k95_sample(j, hs, hd) * ws;
		RGBQUAD* drow = dst + (LONG) (hd - 1 - j) * wd;
		for (i = 0 ; i < wd ; i++)
			drow[i] = srow[k95_sample(i, ws, wd)];
	}
	DeleteObject(SelectObject(dc, bm));
	DeleteDC(dc);
}

/* win95 port (round 6): TransparentBlt between two DIB sections (8, 24 or 32 bits per pixel; round 7: also from a
 * black and white 1-bit one; round 10: also into a 16-bit 5-5-5 one, k95dib_put) straight on the bits,
 * as 98 SE's MSIMG32 does: a source pixel whose R, G, B equal the transparent colour is left out, every other one
 * is written in its exact colour (an 8-bit destination: k95dib_index). 98's repeatable answers this reproduces
 * (verify/k98img.c, checksums recomputed offline): "stretch x2" into 32- and 24-bit DIB sections from a 32-bit
 * source, into an 8-bit one, and "8-bit source, stretch x2" into 32-, 24- and 8-bit ones. 4.5.2's GDI route on 95
 * goes through a bitmap compatible with the screen and a monochrome mask, which loses colours and on 95 does not
 * even honour the transparent colour (k98img: "same size" and "colour not present" gave the same bits). 98's same-size
 * and shrinking blends at a destination origin other than 0,0 read outside the source bitmap (different bits in each
 * run, page faults in some) - not copied: here every destination pixel takes its own source pixel. A shrink samples
 * as AlphaBlend does (k95_sample; TransparentBlt's own shrink is not repeatable on 98). Only a plain RGB transparent
 * colour (top byte 0) takes this route. FALSE = not handled, draw as before. */
static BOOL k95_transparent_dib(HDC hdcDest, int xd, int yd, int wd, int hd, HDC hdcSrc, int xs, int ys, int ws, int hs,
	UINT key)
{
	k95dib d, s;
	RECT dr, sr;
	short* cache = NULL;
	WORD* srcmap = NULL;    /* 8-bit to 8-bit: destination entry + 1 of each source entry, 0 = not yet */
	int i, j;
	BOOL ok = FALSE;
	if ( (key >> 24) || wd <= 0 || hd <= 0 || ws <= 0 || hs <= 0 )
		return FALSE;
	if ( !k95_rect_to_dev(hdcDest, xd, yd, wd, hd, &dr) || !k95_rect_to_dev(hdcSrc, xs, ys, ws, hs, &sr) )
		return FALSE;
	if ( sr.left < 0 || sr.top < 0 )
		return FALSE;
	if ( !k95dib_open_any(hdcDest, &d, K95DIB_16) )
		return FALSE;
	if ( !k95dib_open_any(hdcSrc, &s, K95DIB_MONO) )
	{
		k95dib_close(&d);
		return FALSE;
	}
	/* one bitmap as source and destination (overlapping copies): the GDI route below works on copies */
	if ( sr.right > s.w || sr.bottom > s.h || s.bits == d.bits )
		goto done;
	/* a 1-bit source only with a black (0) and white (1) colour table: there the colour table and the DC colours
	 * the GDI route maps the bits with (text colour black, background white) give the same colours; the GDI route
	 * into an 8-bit DIB section works on colour table indexes (SRCAND/SRCPAINT) and drew a white source pixel
	 * that is the transparent colour as 33ffff (k98img [r6pix] "dib8 mono source pixels", round 6 on 95) */
	if ( s.bpp == 1 && (s.npal != 2 || (*(DWORD*) &s.pal[0] & 0xFFFFFF) || (*(DWORD*) &s.pal[1] & 0xFFFFFF) != 0xFFFFFF) )
		goto done;
	if ( d.bpp == 8 )
	{
		cache = (short*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 32768 * sizeof(short) + 256 * sizeof(WORD));
		if ( !cache )
			goto done;
		srcmap = (WORD*) (cache + 32768);
	}
	GdiFlush();
	/* only the destination pixels inside the bitmap are visited */
	for (j = dr.top < 0 ? -dr.top : 0 ; j < min(dr.bottom, d.h) - dr.top ; j++)
	{
		int y = dr.top + j, sy;
		sy = sr.top + k95_sample(j, sr.bottom - sr.top, dr.bottom - dr.top);
		for (i = dr.left < 0 ? -dr.left : 0 ; i < min(dr.right, d.w) - dr.left ; i++)
		{
			int x = dr.left + i;
			BYTE c[4];
			if ( !k95dib_visible(&d, x, y) )
				continue;
			int sx = sr.left + k95_sample(i, sr.right - sr.left, dr.right - dr.left);
			k95dib_get(&s, sx, sy, c);
			if ( RGB(c[0], c[1], c[2]) == key )
				continue;
			if ( s.bpp != 32 )
				c[3] = 0;
			if ( s.bpp == 8 && d.bpp == 8 )
			{
				/* 8-bit to 8-bit: the entry nearest to the source entry's own colour (k95dib_index) */
				BYTE si = *k95dib_px(&s, sx, sy);
				if ( !srcmap[si] )
					srcmap[si] = (WORD) (k95dib_index(&d, c, NULL, FALSE) + 1);
				*k95dib_px(&d, x, y) = (BYTE) (srcmap[si] - 1);
			}
			else
				k95dib_put(&d, x, y, c, cache);
		}
	}
	ok = TRUE;
done:
	if ( cache )
		HeapFree(GetProcessHeap(), 0, cache);
	k95dib_close(&s);
	k95dib_close(&d);
	return ok;
}

/* win95 port: the checks Windows 98 SE's AlphaBlend makes, as measured with verify/k98img.c on 98 SE (its own
 * MSIMG32, KernelEx disabled): -1 = go on and draw, else the answer (last error set as 98 sets it).
 *  - NULL destination DC: FALSE, ERROR_INVALID_HANDLE; NULL source DC: FALSE, last error unchanged;
 *  - BlendOp other than AC_SRC_OVER, BlendFlags not 0, AlphaFormat other than 0 / AC_SRC_ALPHA, a negative width
 *    or height: FALSE, ERROR_INVALID_PARAMETER; a zero width or height: FALSE, last error unchanged;
 *  - AC_SRC_ALPHA with a source bitmap that is not 32 bits per pixel (24- and 8-bit measured): FALSE,
 *    ERROR_INVALID_PARAMETER;
 *  - a source rectangle not inside the source bitmap (origin negative, or past the right edge): FALSE, last error
 *    unchanged;
 *  - SourceConstantAlpha 0: TRUE, nothing drawn;
 *  - source DC = destination DC with overlapping rectangles: TRUE, nothing drawn (98 leaves the bits as they were).
 * An 8-bit DIB section as the destination is drawn as before: 98 SE's probe process died with an illegal operation
 * box at its first 8-bit case (SCA 128), with no fault details; where it faults and what 98 answers for the other
 * 8-bit cases is not measured (verify/k98img.c now runs each one in a child process), and a fault is not copied. */
static int alpha98_check(HDC hdcDest, int xd, int yd, int wd, int hd, HDC hdcSrc, int xs, int ys, int ws, int hs,
	BLENDFUNCTION bf)
{
	BITMAP bm;
	if ( !hdcDest )
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if ( !hdcSrc )
		return FALSE;
	if ( bf.BlendOp != AC_SRC_OVER || bf.BlendFlags || (bf.AlphaFormat & ~AC_SRC_ALPHA) || wd < 0 || hd < 0
		|| ws < 0 || hs < 0 )
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if ( !wd || !hd )
		return FALSE;
	if ( dc_bitmap(hdcSrc, &bm) )
	{
		if ( (bf.AlphaFormat & AC_SRC_ALPHA) && bm.bmBitsPixel != 32 )
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		if ( xs < 0 || ys < 0 || xs + ws > bm.bmWidth || ys + hs > bm.bmHeight )
			return FALSE;
	}
	if ( !bf.SourceConstantAlpha )
		return TRUE;
	if ( hdcSrc == hdcDest && xs < xd + wd && xd < xs + ws && ys < yd + hd && yd < ys + hs )
		return TRUE;
	return -1;
}

BOOL WINAPI AlphaBlend_NEW( HDC hdcDest,  // handle to destination DC
	int nXOriginDest,            // x-coord of upper-left corner
	int nYOriginDest,            // y-coord of upper-left corner
	int nWidthDest,              // destination width
	int nHeightDest,             // destination height
	HDC hdcSrc,                  // handle to source DC
	int nXOriginSrc,             // x-coord of upper-left corner
	int nYOriginSrc,             // y-coord of upper-left corner
	int nWidthSrc,               // source width
	int nHeightSrc,              // source height
	BLENDFUNCTION blendFunction  // alpha-blending function
)
{
	unsigned int srcalpha, dstalpha;
	BITMAPINFO bmi;
	HBITMAP srcBM, dstBM, dcBM;
	HDC srcDC, dstDC;
	RGBQUAD *srcPixel, *dstPixel;	
	BOOL w95 = is_w95();
	unsigned int rnd = 0;
	int clipped_answer = 0;
	BOOL clipped_stretch = FALSE;
	k95dib d16;
	RECT dr16;
	BOOL own16 = FALSE;
	RGBQUAD* dstBase;
	INITBITMAPINFO(bmi,nWidthDest,nHeightDest);

	if ( w95 )
	{
		/* win95 port: Windows 98 SE's own MSIMG32 answers (verify/k98img.c, 98 SE log against the 95 log) */
		int r;
		HRGN clip;
		first_call();
		r = alpha98_check(hdcDest, nXOriginDest, nYOriginDest, nWidthDest, nHeightDest, hdcSrc, nXOriginSrc,
			nYOriginSrc, nWidthSrc, nHeightSrc, blendFunction);
		if ( r >= 0 )
			return r;
		rnd = 127;    /* 98 rounds: (s * a + d * (255 - a) + 127) / 255 */
		/* a destination whose clip region cuts the blend: 98 SE answers the destination height (verify/k98img.c
		 * [alpha] and [alpha2], into 32-, 24- and 16-bit DIB sections: 24 for the 32x24 blend clipped to
		 * 10,10-30,20, also with nothing of it visible and per-pixel with SCA 255; 48 for the stretch to 64x48, 12
		 * for the shrink to 16x12) and 1 into an 8-bit one; a clip region that holds the whole destination
		 * rectangle gives 1 (16-bit DIB section; 98 faults in the others). A stretched or shrunk clipped blend
		 * leaves last error 87 (all four depths). A constant alpha of 255 without AC_SRC_ALPHA is not measured with
		 * a clip region: TRUE as before. */
		if ( ((blendFunction.AlphaFormat & AC_SRC_ALPHA) || blendFunction.SourceConstantAlpha != 0xFF)
			&& (clip = CreateRectRgn(0, 0, 0, 0)) != NULL )
		{
			if ( GetClipRgn(hdcDest, clip) == 1 )
			{
				POINT pt[2];
				HRGN rest;
				pt[0].x = nXOriginDest; pt[0].y = nYOriginDest;
				pt[1].x = nXOriginDest + nWidthDest; pt[1].y = nYOriginDest + nHeightDest;
				LPtoDP(hdcDest, pt, 2);
				if ( (rest = CreateRectRgn(pt[0].x, pt[0].y, pt[1].x, pt[1].y)) != NULL )
				{
					if ( CombineRgn(rest, rest, clip, RGN_DIFF) > NULLREGION )
					{
						/* only DIB sections are measured: another destination (a DDB, the screen) keeps TRUE and
						 * the last error as before */
						int dbpp = dc_dib_bpp(hdcDest);
						clipped_answer = dbpp >= 16 ? nHeightDest : 1;
						clipped_stretch = dbpp && (nWidthDest != nWidthSrc || nHeightDest != nHeightSrc);
					}
					DeleteObject(rest);
				}
			}
			DeleteObject(clip);
		}
	}
	if ( !hdcDest || !hdcSrc || blendFunction.BlendOp != AC_SRC_OVER 
		|| nWidthDest < 0 || nHeightDest < 0 || nWidthSrc < 0 || nHeightSrc < 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if ( !blendFunction.SourceConstantAlpha ) return TRUE; //nothing to do
	if ( !(blendFunction.AlphaFormat & AC_SRC_ALPHA) && blendFunction.SourceConstantAlpha == 0xFF ) //no alpha work
		return StretchBlt(hdcDest, nXOriginDest, nYOriginDest, nWidthDest, nHeightDest, hdcSrc, nXOriginSrc, nYOriginSrc, nWidthSrc, nHeightSrc, SRCCOPY );
		
	srcBM = CreateDIBSection(hdcSrc, &bmi, DIB_RGB_COLORS, (void*)&srcPixel, NULL, 0);
	dstBM = CreateDIBSection(hdcDest, &bmi, DIB_RGB_COLORS, (void*)&dstPixel, NULL, 0);
	
	if ( !srcBM || !dstBM )
	{
		DeleteObject(srcBM);
		DeleteObject(dstBM);
		return FALSE;
	}	
	dstBase = dstPixel;
	//create a copy of source image
	srcDC = CreateCompatibleDC(hdcSrc);
	dcBM = SelectObject(srcDC, srcBM);
	if ( w95 && (nWidthDest != nWidthSrc || nHeightDest != nHeightSrc) )
	{
		DWORD e = GetLastError();
		k95_alpha_resample(srcDC, srcPixel, nWidthDest, nHeightDest, hdcSrc, nXOriginSrc, nYOriginSrc, nWidthSrc,
			nHeightSrc);
		SetLastError(e);
	}
	else
		StretchBlt(srcDC, 0, 0, nWidthDest, nHeightDest, hdcSrc, nXOriginSrc, nYOriginSrc, nWidthSrc, nHeightSrc, SRCCOPY);
	SelectObject(srcDC, dcBM);
	DeleteDC(srcDC); //don't need no more
	//create a copy of dest image
	dstDC = CreateCompatibleDC(hdcDest);
	dcBM = SelectObject(dstDC, dstBM);
	/* win95 port (round 10): a 16-bit (BI_RGB 5-5-5) DIB section as the destination is read and written on its bits
	 * as 98 SE's MSIMG32 does: each 5-bit channel v read as v << 3, the blend written back cut to its top 5 bits (no
	 * dither). verify/k98img.c on 98 SE, checksums recomputed offline from the probe's drawing: [alpha] "destination
	 * clipped" and "stretch x2 SCA 200", [alpha2] "clipped, stretch", "clipped, shrink", "clipped, destination at
	 * 0,0" and "clipped, per-pixel SCA 255" (16-bit, every one of 98's repeatable answers); 95's GDI conversion of
	 * the BitBlt route gave other bits. Only where the destination rectangle is not scaled by the DC's mapping;
	 * otherwise (98's MM_ANISOTROPIC answer is not repeatable on 32-, 24- and 16-bit targets) as before. */
	/* only a 16-bit DIB section is opened: k95dib_open_any's row order test (SaveDC, BitBlt, RestoreDC on the
	 * destination DC) is not run for the other depths, which keep the BitBlt route; the last error stays as it was */
	if ( w95 && dc_dib_bpp(hdcDest) == 16 )
	{
		DWORD e = GetLastError();
		if ( k95dib_open_any(hdcDest, &d16, K95DIB_16) )
		{
			if ( d16.bpp == 16
				&& k95_rect_to_dev(hdcDest, nXOriginDest, nYOriginDest, nWidthDest, nHeightDest, &dr16)
				&& dr16.right - dr16.left == nWidthDest && dr16.bottom - dr16.top == nHeightDest )
				own16 = TRUE;
			else
				k95dib_close(&d16);
		}
		SetLastError(e);
	}
	if ( own16 )
	{
		int i, j;
		GdiFlush();
		for (j = 0 ; j < nHeightDest ; j++)
		{
			RGBQUAD* q = dstPixel + (LONG) (nHeightDest - 1 - j) * nWidthDest;
			int y = dr16.top + j;
			for (i = 0 ; i < nWidthDest ; i++)
			{
				int x = dr16.left + i;
				const BYTE* p;
				unsigned v;
				if ( x < 0 || y < 0 || x >= d16.w || y >= d16.h )
					continue;
				p = k95dib_px(&d16, x, y);
				v = p[0] | (p[1] << 8);
				q[i].rgbRed = (BYTE) ((v >> 10 & 31) << 3);
				q[i].rgbGreen = (BYTE) ((v >> 5 & 31) << 3);
				q[i].rgbBlue = (BYTE) ((v & 31) << 3);
				q[i].rgbReserved = 0;
			}
		}
	}
	else
		BitBlt(dstDC, 0, 0, nWidthDest, nHeightDest, hdcDest, nXOriginDest, nYOriginDest, SRCCOPY);		
	//workwork
	if ( !(blendFunction.AlphaFormat & AC_SRC_ALPHA) ) //no alpha channel
	{
		int i;
		srcalpha = blendFunction.SourceConstantAlpha;
		dstalpha = 255 - srcalpha;
		for (i = 0; i < (nWidthDest*nHeightDest); i++)
		{
			dstPixel->rgbBlue = ( (srcPixel->rgbBlue * srcalpha) + (dstPixel->rgbBlue * dstalpha) + rnd ) / 255;
			dstPixel->rgbGreen = ( (srcPixel->rgbGreen * srcalpha) + (dstPixel->rgbGreen * dstalpha) + rnd ) / 255;
			dstPixel->rgbRed = ( (srcPixel->rgbRed * srcalpha) + (dstPixel->rgbRed * dstalpha) + rnd ) / 255;
			dstPixel->rgbReserved = ( (srcPixel->rgbReserved * srcalpha) + (dstPixel->rgbReserved * dstalpha) + rnd ) / 255;
			srcPixel++;
			dstPixel++;
		}
	}
	else
	{
		int i;
		unsigned int tmp;
		/* win95 port (round 6): with SourceConstantAlpha 255, 98 SE gives s + (d * (255 - a) + 127) / 255 per
		 * channel, the alpha byte too (verify/k98img.c [alpha2] "clipped, per-pixel SCA 255", 32- and 24-bit DIB
		 * sections, checksums recomputed offline; 4.5.2's truncation does not match). Other constant alphas with
		 * AC_SRC_ALPHA are not repeatable on 98 (its unclipped blends read past the source): as before. */
		unsigned int prnd = (w95 && blendFunction.SourceConstantAlpha == 0xFF) ? 127 : 0;
		srcalpha = blendFunction.SourceConstantAlpha;
		for (i = 0; i < (nWidthDest*nHeightDest); i++)
		{
			dstalpha = 255 - (srcPixel->rgbReserved * srcalpha / 255);
			tmp = ((srcPixel->rgbRed * srcalpha) + (dstPixel->rgbRed * dstalpha) + prnd) / 255;
			if (tmp > 255) tmp = 255;
			dstPixel->rgbRed = tmp;
			tmp = ((srcPixel->rgbGreen * srcalpha) + (dstPixel->rgbGreen * dstalpha) + prnd) / 255;
			if (tmp > 255) tmp = 255;
			dstPixel->rgbGreen = tmp;
			tmp = ((srcPixel->rgbBlue * srcalpha) + (dstPixel->rgbBlue * dstalpha) + prnd) / 255;
			if (tmp > 255) tmp = 255;
			dstPixel->rgbBlue = tmp;			
			tmp = ((srcPixel->rgbReserved * srcalpha) + (dstPixel->rgbReserved * dstalpha) + prnd) / 255;
			if (tmp > 255) tmp = 255;
			dstPixel->rgbReserved = tmp;
			srcPixel++;
			dstPixel++;
		}		
	}
	if ( own16 )
	{
		int i, j;
		DWORD e = GetLastError();
		GdiFlush();
		for (j = 0 ; j < nHeightDest ; j++)
		{
			const RGBQUAD* q = dstBase + (LONG) (nHeightDest - 1 - j) * nWidthDest;
			int y = dr16.top + j;
			for (i = 0 ; i < nWidthDest ; i++)
			{
				int x = dr16.left + i;
				BYTE c[4];
				if ( x < 0 || y < 0 || x >= d16.w || y >= d16.h || !k95dib_visible(&d16, x, y) )
					continue;
				c[0] = q[i].rgbRed; c[1] = q[i].rgbGreen; c[2] = q[i].rgbBlue; c[3] = 0;
				k95dib_put(&d16, x, y, c, NULL);
			}
		}
		k95dib_close(&d16);
		SetLastError(e);
	}
	else
		BitBlt(hdcDest,nXOriginDest,nYOriginDest,nWidthDest,nHeightDest,dstDC,0,0,SRCCOPY);
	//destroy stuff we used
	SelectObject(dstDC, dcBM);
	DeleteDC(dstDC);
	DeleteObject(srcBM);
	DeleteObject(dstBM);

	if ( clipped_stretch )
		SetLastError(ERROR_INVALID_PARAMETER);
	return clipped_answer ? clipped_answer : TRUE;
}

/******************************************************************************
 *           GdiGradientFill   (GDI32.@)
 *
 *  FIXME: we don't support the Alpha channel properly
 */
/* win95 port (round 6): one channel of a GRADIENT_RECT column (or row) i of n, as 98 SE's MSIMG32 steps it: a step of
 * ((c2 - c1) << 16) / n (truncated) in 1/65536 of the 16-bit value, value (c1 << 16) + step * i, the top 8 of its 32
 * bits. Matches 98's repeatable checksums (verify/k98img.c [gradient] RECT_H, RECT_V, two RECT_H, upper-left
 * below-right, low colour bits 0x80, width 1, MM_ANISOTROPIC x2, RECT_V with alpha; [gradient2] two RECT_H, the second
 * out of range - 32- and 24-bit DIB sections, recomputed offline) and, round 7, [r6pix] "gfix" (16 rectangles of
 * pseudo-random colours and widths: 98's sums for 32 and 24 bits; round 6's 8 fraction bits gave other sums there).
 * A floored step gives the same sums in every measured case (not told apart). */
static BYTE k95_grad_step(COLOR16 c1, COLOR16 c2, int i, int n)
{
	LONGLONG step = ((LONGLONG) c2 - (LONGLONG) c1) * 65536 / n;
	return (BYTE) ((((LONGLONG) c1 << 16) + step * i) >> 24);
}

/* win95 port (round 6): one GRADIENT_RECT as 98 SE draws it: the two vertices go to device units first (98's
 * MM_ANISOTROPIC x2 checksums: LPtoDP's rounding), the rectangle spans [min, max) on both axes, colours run from the
 * vertex with the smaller x (RECT_H) or y (RECT_V). In a 24- or 32-bit DIB section the pixels are written on the
 * bits, in a 32-bit one the alpha byte too (98: "RECT_V with alpha"); round 8: in a BI_RGB 16-bit or an 8-bit one
 * dithered as 98 does (k95dib_put_dither); elsewhere through GDI as before. */
static void k95_grad_rect(HDC hdc, const TRIVERTEX* a, const TRIVERTEX* b, BOOL vertical)
{
	POINT pt[2];
	const TRIVERTEX *v1, *v2;
	int lo, hi, from, to, n, k, kfirst, klast;
	k95dib d;
	BOOL bits, saved = FALSE;
	short* cc;
	DWORD err = GetLastError();     /* the helper calls leave the last error as 98 leaves it */
	DWORD type = GetObjectType(hdc);
	/* a metafile DC (98 not measured there) is drawn in logical units as 4.5.2 did: no LPtoDP, no mapping change
	 * recorded into the metafile */
	BOOL meta = type == OBJ_METADC || type == OBJ_ENHMETADC;
	pt[0].x = a->x; pt[0].y = a->y;
	pt[1].x = b->x; pt[1].y = b->y;
	if ( !meta && !LPtoDP(hdc, pt, 2) )
	{
		SetLastError(err);
		return;
	}
	if ( !vertical )
	{
		BOOL sw = pt[0].x > pt[1].x;
		v1 = sw ? b : a; v2 = sw ? a : b;
		from = sw ? pt[1].x : pt[0].x; to = sw ? pt[0].x : pt[1].x;
		lo = min(pt[0].y, pt[1].y); hi = max(pt[0].y, pt[1].y);
	}
	else
	{
		BOOL sw = pt[0].y > pt[1].y;
		v1 = sw ? b : a; v2 = sw ? a : b;
		from = sw ? pt[1].y : pt[0].y; to = sw ? pt[0].y : pt[1].y;
		lo = min(pt[0].x, pt[1].x); hi = max(pt[0].x, pt[1].x);
	}
	n = to - from;
	if ( n <= 0 || hi <= lo )
	{
		SetLastError(err);
		return;
	}
	bits = k95dib_open_any(hdc, &d, K95DIB_16) && d.bpp >= 8;
	/* the 8-bit colour table entries of the 216 cube colours (NULL: looked up every time) */
	cc = bits && d.bpp == 8 ? (short*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 216 * sizeof(short)) : NULL;
	if ( bits )
		GdiFlush();
	else
	{
		POINT wo, vo;
		/* GDI draws in logical units: device units = logical ones unless the mapping says otherwise */
		saved = !meta && !(GetMapMode(hdc) == MM_TEXT && GetWindowOrgEx(hdc, &wo) && GetViewportOrgEx(hdc, &vo)
			&& !wo.x && !wo.y && !vo.x && !vo.y);
		if ( saved && SaveDC(hdc) )
		{
			SetMapMode(hdc, MM_TEXT);
			SetWindowOrgEx(hdc, 0, 0, NULL);
			SetViewportOrgEx(hdc, 0, 0, NULL);
		}
		else
		{
			if ( saved )
				meta = TRUE;    /* logical units are not device units: no clip box clamp below */
			saved = FALSE;
		}
	}
	kfirst = 0; klast = n;
	if ( !meta )
	{
		/* only the columns (rows) that can be drawn - inside the bitmap, or inside the clip box (device units
		 * here: the mapping is MM_TEXT at 0,0 or was set so above): a huge rectangle costs no more than the
		 * visible part */
		RECT cb;
		int r = ERROR;
		if ( bits )
		{
			cb.left = cb.top = 0;
			cb.right = d.w; cb.bottom = d.h;
		}
		else if ( (r = GetClipBox(hdc, &cb)) == ERROR )
		{
			cb.left = cb.top = -0x3fffffff;
			cb.right = cb.bottom = 0x3fffffff;
		}
		if ( (vertical ? cb.top : cb.left) > from )
			kfirst = (vertical ? cb.top : cb.left) - from;
		if ( (vertical ? cb.bottom : cb.right) < to )
			klast = (vertical ? cb.bottom : cb.right) - from;
		if ( lo < (vertical ? cb.left : cb.top) )
			lo = vertical ? cb.left : cb.top;
		if ( hi > (vertical ? cb.right : cb.bottom) )
			hi = vertical ? cb.right : cb.bottom;
		if ( hi <= lo || r == NULLREGION )
			klast = 0;
	}
	for (k = kfirst ; k < klast ; k++)
	{
		BYTE c[4];
		int m;
		c[0] = k95_grad_step(v1->Red, v2->Red, k, n);
		c[1] = k95_grad_step(v1->Green, v2->Green, k, n);
		c[2] = k95_grad_step(v1->Blue, v2->Blue, k, n);
		c[3] = k95_grad_step(v1->Alpha, v2->Alpha, k, n);
		if ( bits )
		{
			for (m = lo ; m < hi ; m++)
			{
				int x = vertical ? m : from + k, y = vertical ? from + k : m;
				if ( x >= 0 && x < d.w && y >= 0 && y < d.h && k95dib_visible(&d, x, y) )
					k95dib_put_dither(&d, x, y, c, cc);
			}
		}
		else
		{
			POINT p[2];
			HPEN pen = CreatePen(PS_SOLID, 1, RGB(c[0], c[1], c[2]));
			HGDIOBJ old = SelectObject(hdc, pen);
			p[0].x = vertical ? lo : from + k; p[0].y = vertical ? from + k : lo;
			p[1].x = vertical ? hi : from + k; p[1].y = vertical ? from + k : hi;
			Polyline(hdc, p, 2);
			DeleteObject(SelectObject(hdc, old));
		}
	}
	if ( cc )
		HeapFree(GetProcessHeap(), 0, cc);
	k95dib_close(&d);
	if ( saved )
		RestoreDC(hdc, -1);
	SetLastError(err);
}

/* win95 port (round 7): one GRADIENT_TRIANGLE as 98 SE draws it into a 24- or 32-bit DIB section, derived from
 * verify/k98img.c [r6pix] "gtri rows" (98's first and last pixel of every row and their colours) and checked against
 * 98's checksums of [gradient] TRIANGLE, TRIANGLE partly outside and [gradient2] "two TRIANGLEs, the first
 * degenerate" (32 and 24 bits, recomputed offline): row y (y from the top vertex to the bottom one, the bottom one's
 * row left out) covers the pixels x with xl <= x < xr, xl and xr the exact crossings of the row with the triangle's
 * edges (an edge counts for the rows top <= y < bottom of it), and each pixel takes the exact barycentric mix of the
 * three 16-bit vertex colours at (x, y), rounded to the nearest, top 8 bits. The alpha byte of a 32-bit pixel is
 * mixed the same way (98's triangles with an alpha are not measured; its rectangles write the alpha byte). Only an
 * MM_TEXT-like DC (device units = logical units at the vertices) and vertices within +-2^20 (exact 64-bit sums);
 * round 8: 16- and 8-bit DIB sections too, dithered (k95dib_put_dither; 98's "gtri rows" and "tri alpha" there);
 * FALSE = not drawn here (the caller draws it as before). The caller has rejected a degenerate triangle. */
static BOOL k95_grad_tri(HDC hdc, const TRIVERTEX* t0, const TRIVERTEX* t1, const TRIVERTEX* t2)
{
	const TRIVERTEX* v[3];
	POINT pt[3];
	k95dib d;
	LONGLONG den;
	LONG ymin, ymax, y;
	int k;
	short* cc;
	DWORD err = GetLastError();     /* the helper calls leave the last error as 98 leaves it */
	v[0] = t0; v[1] = t1; v[2] = t2;
	for (k = 0 ; k < 3 ; k++)
	{
		if ( v[k]->x > 0x100000 || v[k]->x < -0x100000 || v[k]->y > 0x100000 || v[k]->y < -0x100000 )
			return FALSE;
		pt[k].x = v[k]->x; pt[k].y = v[k]->y;
	}
	if ( GetObjectType(hdc) != OBJ_MEMDC || !LPtoDP(hdc, pt, 3) )
	{
		SetLastError(err);
		return FALSE;
	}
	for (k = 0 ; k < 3 ; k++)
		if ( pt[k].x != v[k]->x || pt[k].y != v[k]->y )
		{
			SetLastError(err);
			return FALSE;
		}
	if ( !k95dib_open_any(hdc, &d, K95DIB_16) || d.bpp < 8 )
	{
		k95dib_close(&d);
		SetLastError(err);
		return FALSE;
	}
	den = ((LONGLONG) v[1]->x - v[0]->x) * ((LONGLONG) v[2]->y - v[0]->y)
		- ((LONGLONG) v[2]->x - v[0]->x) * ((LONGLONG) v[1]->y - v[0]->y);
	if ( !den )
	{
		k95dib_close(&d);
		SetLastError(err);
		return FALSE;
	}
	GdiFlush();
	cc = d.bpp == 8 ? (short*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 216 * sizeof(short)) : NULL;
	ymin = min(min(v[0]->y, v[1]->y), v[2]->y);
	ymax = max(max(v[0]->y, v[1]->y), v[2]->y);
	for (y = max(ymin, 0) ; y < ymax && y < d.h ; y++)
	{
		LONG xs[3];
		int nx = 0, e;
		LONG xl, xr, x;
		for (e = 0 ; e < 3 ; e++)
		{
			const TRIVERTEX *p = v[e], *q = v[(e + 1) % 3];
			LONGLONG num, dy;
			if ( !((p->y <= y && y < q->y) || (q->y <= y && y < p->y)) )
				continue;
			/* x = p.x + (y - p.y) * (q.x - p.x) / (q.y - p.y), rounded up */
			dy = (LONGLONG) q->y - p->y;
			num = (LONGLONG) p->x * dy + ((LONGLONG) y - p->y) * ((LONGLONG) q->x - p->x);
			if ( dy < 0 )
			{
				dy = -dy;
				num = -num;
			}
			xs[nx++] = (LONG) (num >= 0 ? (num + dy - 1) / dy : -((-num) / dy));
		}
		if ( nx < 2 )
			continue;
		xl = min(xs[0], xs[1]);
		xr = max(xs[0], xs[1]);
		if ( xl < 0 )
			xl = 0;
		if ( xr > d.w )
			xr = d.w;
		for (x = xl ; x < xr ; x++)
		{
			LONGLONG n1, n2, n0, dd = den;
			BYTE c[4];
			int ch;
			if ( !k95dib_visible(&d, x, y) )
				continue;
			n1 = ((LONGLONG) x - v[0]->x) * ((LONGLONG) v[2]->y - v[0]->y)
				- ((LONGLONG) v[2]->x - v[0]->x) * ((LONGLONG) y - v[0]->y);
			n2 = ((LONGLONG) v[1]->x - v[0]->x) * ((LONGLONG) y - v[0]->y)
				- ((LONGLONG) x - v[0]->x) * ((LONGLONG) v[1]->y - v[0]->y);
			n0 = dd - n1 - n2;
			if ( dd < 0 )
			{
				dd = -dd; n0 = -n0; n1 = -n1; n2 = -n2;
			}
			for (ch = 0 ; ch < 4 ; ch++)
			{
				LONGLONG num, val;
				LONG c0 = ch == 0 ? v[0]->Red : ch == 1 ? v[0]->Green : ch == 2 ? v[0]->Blue : v[0]->Alpha;
				LONG c1 = ch == 0 ? v[1]->Red : ch == 1 ? v[1]->Green : ch == 2 ? v[1]->Blue : v[1]->Alpha;
				LONG c2 = ch == 0 ? v[2]->Red : ch == 1 ? v[2]->Green : ch == 2 ? v[2]->Blue : v[2]->Alpha;
				/* floor(num / dd + 1/2) = floor((2 num + dd) / (2 dd)); num >= 0 inside the triangle */
				num = n0 * c0 + n1 * c1 + n2 * c2;
				num = 2 * num + dd;
				val = num >= 0 ? num / (2 * dd) : 0;
				if ( val > 0xffff )
					val = 0xffff;
				c[ch] = (BYTE) (val >> 8);
			}
			k95dib_put_dither(&d, x, y, c, cc);
		}
	}
	if ( cc )
		HeapFree(GetProcessHeap(), 0, cc);
	k95dib_close(&d);
	SetLastError(err);
	return TRUE;
}

BOOL WINAPI GradientFill_NEW( HDC hdc, TRIVERTEX *vert_array, ULONG nvert,
                          void * grad_array, ULONG ngrad, ULONG mode )
{
  unsigned int i;
  BOOL w95 = is_w95();
  BOOL tri_answer = TRUE;

  if ( w95 )
    {
      /* win95 port: Windows 98 SE's own MSIMG32 answers (verify/k98img.c [gradient], two runs, the same answers):
       *  - a NULL DC: FALSE, last error unchanged;
       *  - NULL meshes: TRUE, nothing drawn; NULL vertices: TRUE (98 then draws from what it reads at address 0 -
       *    not copied: nothing is drawn here);
       *  - a mesh whose vertex index is not below nvert ("no vertices": nvert 0, RECT_H 0-1): 98 answers TRUE and
       *    draws nothing; here such a mesh is skipped (one index out of range among good ones is not measured yet:
       *    [gradient2]);
       *  - a triangle of zero area ("TRIANGLE degenerate (a line)", the only mesh): FALSE, last error unchanged,
       *    nothing drawn.
       *  [gradient2] (round 5): a mode other than the three: FALSE, last error unchanged - also as a child's first
       *    call, so the first-call side effect comes after that check; a rectangle with a vertex index not below
       *    nvert (nvert above 0): FALSE, last error unchanged, nothing drawn - when it is the second of two, the
       *    first is drawn and the last error is 0; triangles are drawn in turn, one with an index out of range is
       *    passed over, a degenerate one is not drawn, and the answer is that of the last triangle looked at
       *    (a good one, then a degenerate one: FALSE; a degenerate one, then a good one: TRUE; only one with an
       *    index out of range: TRUE). RECT_V is taken as RECT_H (reasoned; RECT_H measured, [gradient2]'s RECT_V cases
       *    measure it).
       *  Round 6 ([gradient2] measured on 98 with RECT_V): the first-call last error 0 comes with the first rectangle
       *    drawn, not before the index check: "RECT_H one index out of range" right after "first call: mode 3"
       *    leaves 57005 on 98, "two RECT_H, the second out of range" (the child's first drawing) leaves 0, and "two
       *    RECT_V, the second out of range" later in the same child leaves 57005 - so a rectangle out of range after
       *    a drawn one does not set 0 itself (4.5.2-95 did). RECT_V checks indices as RECT_H (98: same answers).
       *    Rectangles are drawn by k95_grad_rect (98's colour steps, device units, alpha byte). */
      if ( mode != GRADIENT_FILL_RECT_H && mode != GRADIENT_FILL_RECT_V && mode != GRADIENT_FILL_TRIANGLE )
        return FALSE;
      if ( !hdc )
        {
          first_call();
          return FALSE;
        }
      if ( !vert_array || !grad_array )
        {
          first_call();
          return TRUE;
        }
      if ( mode != GRADIENT_FILL_TRIANGLE )
        {
          for (i = 0; i < ngrad; i++)
            {
              GRADIENT_RECT *rect = ((GRADIENT_RECT *)grad_array) + i;
              if ( rect->UpperLeft >= nvert || rect->LowerRight >= nvert )
                {
                  /* 98 draws nothing for it; with nvert above 0 it stops there (above) */
                  if ( !nvert )
                    continue;
                  return FALSE;
                }
              first_call();
              k95_grad_rect(hdc, vert_array + rect->UpperLeft, vert_array + rect->LowerRight,
                mode == GRADIENT_FILL_RECT_V);
            }
          first_call();
          return TRUE;
        }
      first_call();
    }
  else if ( !hdc || !vert_array || ! grad_array )
    {
      SetLastError(ERROR_INVALID_PARAMETER);
      return FALSE;
    }

  switch(mode) 
    {
    case GRADIENT_FILL_RECT_H:
      for(i = 0; i < ngrad; i++) 
        {
          GRADIENT_RECT *rect = ((GRADIENT_RECT *)grad_array) + i;
          TRIVERTEX *v1, *v2;
          int y1, y2, x, dx;
          if ( w95 && (rect->UpperLeft >= nvert || rect->LowerRight >= nvert) )
            {
              /* win95 port: 98 draws nothing for it; with nvert above 0 it stops there (above) */
              if ( !nvert )
                continue;
              if ( i )
                SetLastError(0);
              return FALSE;
            }
          v1 = vert_array + rect->UpperLeft;
          v2 = vert_array + rect->LowerRight;
          y1 = v1->y < v2->y ? v1->y : v2->y;
          y2 = v2->y > v1->y ? v2->y : v1->y;
          if (v1->x > v2->x)
            {
              TRIVERTEX *t = v2;
              v2 = v1;
              v1 = t;
            }
          dx = v2->x - v1->x;
          for (x = 0; x < dx; x++)
            {
              POINT pts[2];
              HPEN hPen, hOldPen;
              
              hPen = CreatePen( PS_SOLID, 1, RGB(
                  (v1->Red   * (dx - x) + v2->Red   * x) / dx >> 8,
                  (v1->Green * (dx - x) + v2->Green * x) / dx >> 8,
                  (v1->Blue  * (dx - x) + v2->Blue  * x) / dx >> 8));
              hOldPen = SelectObject( hdc, hPen );
              pts[0].x = v1->x + x;
              pts[0].y = y1;
              pts[1].x = v1->x + x;
              pts[1].y = y2;
              Polyline( hdc, &pts[0], 2 );
              DeleteObject( SelectObject(hdc, hOldPen ) );
            }
        }
      break;
    case GRADIENT_FILL_RECT_V:
      for(i = 0; i < ngrad; i++) 
        {
          GRADIENT_RECT *rect = ((GRADIENT_RECT *)grad_array) + i;
          TRIVERTEX *v1, *v2;
          int x1, x2, y, dy;
          if ( w95 && (rect->UpperLeft >= nvert || rect->LowerRight >= nvert) )
            {
              /* win95 port: 98 draws nothing for it; with nvert above 0 it stops there (above) */
              if ( !nvert )
                continue;
              if ( i )
                SetLastError(0);
              return FALSE;
            }
          v1 = vert_array + rect->UpperLeft;
          v2 = vert_array + rect->LowerRight;
          x1 = v1->x < v2->x ? v1->x : v2->x;
          x2 = v2->x > v1->x ? v2->x : v1->x;
          if (v1->y > v2->y)
            {
              TRIVERTEX *t = v2;
              v2 = v1;
              v1 = t;
            }
          dy = v2->y - v1->y;
          for (y = 0; y < dy; y++)
            {
              POINT pts[2];
              HPEN hPen, hOldPen;
              
              hPen = CreatePen( PS_SOLID, 1, RGB(
                  (v1->Red   * (dy - y) + v2->Red   * y) / dy >> 8,
                  (v1->Green * (dy - y) + v2->Green * y) / dy >> 8,
                  (v1->Blue  * (dy - y) + v2->Blue  * y) / dy >> 8));
              hOldPen = SelectObject( hdc, hPen );
              pts[0].x = x1;
              pts[0].y = v1->y + y;
              pts[1].x = x2;
              pts[1].y = v1->y + y;
              Polyline( hdc, &pts[0], 2 );
              DeleteObject( SelectObject(hdc, hOldPen ) );
            }
        }
      break;
    case GRADIENT_FILL_TRIANGLE:
      for (i = 0; i < ngrad; i++)  
        {
          GRADIENT_TRIANGLE *tri = ((GRADIENT_TRIANGLE *)grad_array) + i;
          TRIVERTEX *v1, *v2, *v3;
          int y, dy;
          if ( w95 && (tri->Vertex1 >= nvert || tri->Vertex2 >= nvert || tri->Vertex3 >= nvert) )
            continue;                     /* win95 port: 98 draws nothing for it (above) */
          v1 = vert_array + tri->Vertex1;
          v2 = vert_array + tri->Vertex2;
          v3 = vert_array + tri->Vertex3;
          if ( w95 )
            {
              /* win95 port: a degenerate triangle is not drawn; the last one looked at gives the answer (above) */
              tri_answer = ((LONGLONG) v2->x - v1->x) * ((LONGLONG) v3->y - v1->y)
                != ((LONGLONG) v3->x - v1->x) * ((LONGLONG) v2->y - v1->y);
              if ( !tri_answer )
                continue;
              /* round 7: 98's rasterisation and colours on the bits of a 24- or 32-bit DIB section */
              if ( k95_grad_tri(hdc, v1, v2, v3) )
                continue;
            }
          
          if (v1->y > v2->y)
            { TRIVERTEX *t = v1; v1 = v2; v2 = t; }
          if (v2->y > v3->y)
            {
              TRIVERTEX *t = v2; v2 = v3; v3 = t;
              if (v1->y > v2->y)
                { t = v1; v1 = v2; v2 = t; }
            }
          /* v1->y <= v2->y <= v3->y */

          dy = v3->y - v1->y;
          for (y = 0; y < dy; y++)
            {
              /* v1->y <= y < v3->y */
              TRIVERTEX *v = y < (v2->y - v1->y) ? v1 : v3;
              /* (v->y <= y < v2->y) || (v2->y <= y < v->y) */
              int dy2 = v2->y - v->y;
              int y2 = y + v1->y - v->y;

              int x1 = (v3->x     * y  + v1->x     * (dy  - y )) / dy;
              int x2 = (v2->x     * y2 + v-> x     * (dy2 - y2)) / dy2;
              int r1 = (v3->Red   * y  + v1->Red   * (dy  - y )) / dy;
              int r2 = (v2->Red   * y2 + v-> Red   * (dy2 - y2)) / dy2;
              int g1 = (v3->Green * y  + v1->Green * (dy  - y )) / dy;
              int g2 = (v2->Green * y2 + v-> Green * (dy2 - y2)) / dy2;
              int b1 = (v3->Blue  * y  + v1->Blue  * (dy  - y )) / dy;
              int b2 = (v2->Blue  * y2 + v-> Blue  * (dy2 - y2)) / dy2;
               
              int x;
              if (x1 < x2)
                {
                  int dx = x2 - x1;
                  for (x = 0; x < dx; x++)
                    SetPixel (hdc, x + x1, y + v1->y, RGB(
                      (r1 * (dx - x) + r2 * x) / dx >> 8,
                      (g1 * (dx - x) + g2 * x) / dx >> 8,
                      (b1 * (dx - x) + b2 * x) / dx >> 8));
                }
              else
                {
                  int dx = x1 - x2;
                  for (x = 0; x < dx; x++)
                    SetPixel (hdc, x + x2, y + v1->y, RGB(
                      (r2 * (dx - x) + r1 * x) / dx >> 8,
                      (g2 * (dx - x) + g1 * x) / dx >> 8,
                      (b2 * (dx - x) + b1 * x) / dx >> 8));
                }
            }
        }
      break;
    default:
      return FALSE;
  }

  return mode == GRADIENT_FILL_TRIANGLE ? tri_answer : TRUE;
}

/******************************************************************************
 *           GdiTransparentBlt [GDI32.@]
 */
BOOL WINAPI TransparentBlt_NEW( HDC hdcDest, int xDest, int yDest, int widthDest, int heightDest,
                                HDC hdcSrc, int xSrc, int ySrc, int widthSrc, int heightSrc,
                                UINT crTransparent )
{
	BOOL ret = FALSE;
	HDC hdcWork;
	HBITMAP bmpWork;
	HGDIOBJ oldWork;
	HDC hdcMask = NULL;
	HBITMAP bmpMask = NULL;
	HBITMAP oldMask = NULL;
	COLORREF oldBackground;
	COLORREF oldForeground;
	int oldStretchMode;
	BOOL w95 = is_w95();

	if ( w95 )
	{
		/* win95 port: Windows 98 SE's own MSIMG32 answers (verify/k98img.c [transparent], two runs, the same
		 * answers): a NULL destination DC FALSE, ERROR_INVALID_HANDLE; a NULL source DC FALSE, last error unchanged;
		 * a zero destination height FALSE, last error unchanged; a source rectangle past the right edge of the
		 * source bitmap FALSE, last error unchanged. [transparent2] (round 5): a zero destination or source
		 * width, a source rectangle past the bottom of the source bitmap and a negative source origin: FALSE, last
		 * error unchanged, nothing drawn. */
		BITMAP bm;
		first_call();
		if ( !hdcDest )
		{
			SetLastError(ERROR_INVALID_HANDLE);
			return FALSE;
		}
		if ( !hdcSrc || !heightDest || !widthDest || !widthSrc )
			return FALSE;
		if ( dc_bitmap(hdcSrc, &bm) && widthSrc >= 0 && heightSrc >= 0
			&& (xSrc < 0 || ySrc < 0 || xSrc + widthSrc > bm.bmWidth || ySrc + heightSrc > bm.bmHeight) )
			return FALSE;
	}
	if ( !hdcDest || !hdcSrc )
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}

	if(widthDest < 0 || heightDest < 0 || widthSrc < 0 || heightSrc < 0) {
		return FALSE;
	}

	/* win95 port (round 6): DIB section to DIB section on the bits, as 98 (above) */
	if ( w95 )
	{
		DWORD e = GetLastError();
		BOOL done = k95_transparent_dib(hdcDest, xDest, yDest, widthDest, heightDest, hdcSrc, xSrc, ySrc, widthSrc,
			heightSrc, crTransparent);
		SetLastError(e);
		if ( done )
		{
			int sbpp = dc_dib_bpp(hdcSrc);
			if ( sbpp >= 16 || (sbpp == 8 && (widthDest != widthSrc || heightDest != heightSrc)) )
				SetLastError(ERROR_INVALID_PARAMETER);
			return TRUE;
		}
	}

	oldBackground = SetBkColor(hdcDest, RGB(255,255,255));
	oldForeground = SetTextColor(hdcDest, RGB(0,0,0));

	/* Stretch bitmap */
	oldStretchMode = GetStretchBltMode(hdcSrc);
	if(oldStretchMode == BLACKONWHITE || oldStretchMode == WHITEONBLACK)
		SetStretchBltMode(hdcSrc, COLORONCOLOR);
	hdcWork = CreateCompatibleDC(hdcDest);
	bmpWork = CreateCompatibleBitmap(hdcDest, widthDest, heightDest);
	oldWork = SelectObject(hdcWork, bmpWork);
	if(!StretchBlt(hdcWork, 0, 0, widthDest, heightDest, hdcSrc, xSrc, ySrc, widthSrc, heightSrc, SRCCOPY)) goto error;
	SetBkColor(hdcWork, crTransparent);

	/* Create mask */
	hdcMask = CreateCompatibleDC(hdcDest);
	bmpMask = CreateCompatibleBitmap(hdcMask, widthDest, heightDest);
	oldMask = SelectObject(hdcMask, bmpMask);
	if(!BitBlt(hdcMask, 0, 0, widthDest, heightDest, hdcWork, 0, 0, SRCCOPY)) goto error;

	/* Replace transparent color with black */
	SetBkColor(hdcWork, RGB(0,0,0));
	SetTextColor(hdcWork, RGB(255,255,255));
	if(!BitBlt(hdcWork, 0, 0, widthDest, heightDest, hdcMask, 0, 0, SRCAND)) goto error;

	/* Replace non-transparent area on destination with black */
	if(!BitBlt(hdcDest, xDest, yDest, widthDest, heightDest, hdcMask, 0, 0, SRCAND)) goto error;

	/* Draw the image */
	if(!BitBlt(hdcDest, xDest, yDest, widthDest, heightDest, hdcWork, 0, 0, SRCPAINT)) goto error;

	ret = TRUE;
	/* win95 port: 98 SE leaves last error 87 after every TransparentBlt it draws from a 32-bit DIB section (same size,
	 * stretched, shrunk, under MM_ANISOTROPIC, any transparent colour; into 32-, 24-, 16- and 8-bit DIB sections),
	 * and leaves it unchanged after one from an 8-bit or a monochrome DIB section (measured, [transparent]). The
	 * shrink into a 16-bit DIB section faults inside 98's MSIMG32 (reading past a buffer): not copied, it is drawn
	 * and answered as the other shrinks (TRUE, 87). [transparent2] (round 5): 24- and 16-bit sources leave 87 as
	 * well (same size), and so does an 8-bit source stretched x2; an 8-bit or monochrome one of the same size
	 * leaves it unchanged (a stretched monochrome one is not measured: unchanged). */
	if ( w95 )
	{
		int sbpp = dc_dib_bpp(hdcSrc);
		if ( sbpp >= 16 || (sbpp == 8 && (widthDest != widthSrc || heightDest != heightSrc)) )
			SetLastError(ERROR_INVALID_PARAMETER);
	}
error:
	SetStretchBltMode(hdcSrc, oldStretchMode);
	SetBkColor(hdcDest, oldBackground);
	SetTextColor(hdcDest, oldForeground);
	if(hdcWork) {
		SelectObject(hdcWork, oldWork);
		DeleteDC(hdcWork);
	}
	if(bmpWork) DeleteObject(bmpWork);
	if(hdcMask) {
		SelectObject(hdcMask, oldMask);
		DeleteDC(hdcMask);
	}
	if(bmpMask) DeleteObject(bmpMask);
	return ret;
}

void WINAPI vSetDdrawflag()
{
	return;
}
