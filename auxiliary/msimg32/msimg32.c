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
	//create a copy of source image
	srcDC = CreateCompatibleDC(hdcSrc);
	dcBM = SelectObject(srcDC, srcBM);
	StretchBlt(srcDC, 0, 0, nWidthDest, nHeightDest, hdcSrc, nXOriginSrc, nYOriginSrc, nWidthSrc, nHeightSrc, SRCCOPY);
	SelectObject(srcDC, dcBM);
	DeleteDC(srcDC); //don't need no more
	//create a copy of dest image
	dstDC = CreateCompatibleDC(hdcDest);
	dcBM = SelectObject(dstDC, dstBM);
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
		srcalpha = blendFunction.SourceConstantAlpha;
		for (i = 0; i < (nWidthDest*nHeightDest); i++)
		{
			dstalpha = 255 - (srcPixel->rgbReserved * srcalpha / 255);
			tmp = ((srcPixel->rgbRed * srcalpha) + (dstPixel->rgbRed * dstalpha)) / 255;
			if (tmp > 255) tmp = 255;
			dstPixel->rgbRed = tmp;
			tmp = ((srcPixel->rgbGreen * srcalpha) + (dstPixel->rgbGreen * dstalpha)) / 255;
			if (tmp > 255) tmp = 255;
			dstPixel->rgbGreen = tmp;
			tmp = ((srcPixel->rgbBlue * srcalpha) + (dstPixel->rgbBlue * dstalpha)) / 255;
			if (tmp > 255) tmp = 255;
			dstPixel->rgbBlue = tmp;			
			tmp = ((srcPixel->rgbReserved * srcalpha) + (dstPixel->rgbReserved * dstalpha)) / 255;
			if (tmp > 255) tmp = 255;
			dstPixel->rgbReserved = tmp;
			srcPixel++;
			dstPixel++;
		}		
	}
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
       *    measure it). */
      if ( mode != GRADIENT_FILL_RECT_H && mode != GRADIENT_FILL_RECT_V && mode != GRADIENT_FILL_TRIANGLE )
        return FALSE;
      first_call();
      if ( !hdc )
        return FALSE;
      if ( !vert_array || !grad_array )
        return TRUE;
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
