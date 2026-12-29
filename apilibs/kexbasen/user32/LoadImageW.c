/*
 *  KernelEx
 *  Copyright (C) 2026, the KernelEx-95 authors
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

/*
 * Pictures from a module loaded as data (LOAD_LIBRARY_AS_DATAFILE: the handle has its low bits set)
 *
 * NT's LoadImage, LoadIcon, LoadCursor and LoadBitmap take such a handle, Windows 95's and 98's USER32 answers NULL,
 * although KERNEL32 finds the resources. InfoPath 2003 loads its icon from its language file this way and stopped with
 * "Insufficient Memory". For these handles the picture is made here from the resource; every other call goes to
 * unicows.dll as before. The bitmap part is taken over from KernelEx-NG.
 */

#include <windows.h>
#include <string.h>
#include "common.h"
#include "unifwd.h"
#include "_user32_apilist.h"

static BOOL is_datafile(HINSTANCE h)
{
	return ((DWORD) h & 3) && (DWORD) h > 0xFFFF;
}

static BYTE* res_data(HINSTANCE h, LPCSTR type, LPCSTR name, DWORD* size)
{
	HRSRC r = FindResourceA(h, name, type);
	HGLOBAL g = r ? LoadResource(h, r) : NULL;
	*size = r ? SizeofResource(h, r) : 0;
	return g ? (BYTE*) LockResource(g) : NULL;
}

/* a device-independent bitmap in the file -> a DIB section (LR_CREATEDIBSECTION) or a bitmap for the screen */
static HBITMAP res_dib(const BYTE *d, DWORD size, int cx, int cy, UINT fl)
{
    BYTE hb[124 + 12 + 1024]; BITMAPINFOHEADER *bh = (BITMAPINFOHEADER *)hb; const BYTE *bits; void *sec = NULL;
    DWORD hs, np, ps, masks = 0, bpp, comp, stride, i; int w, ht, neg = 0; BOOL core, sect = (fl & LR_CREATEDIBSECTION) != 0, mono; HBITMAP b = NULL; HDC s, m;
    if (size < 16) return NULL;
    hs = *(const DWORD *)d; core = hs == 12;
    if (core) { w = ((const WORD *)d)[2]; ht = ((const WORD *)d)[3]; bpp = ((const WORD *)d)[5]; comp = BI_RGB; }
    else {
        if (hs < 40 || hs > 124 || size < hs) return NULL;
        w = ((const LONG *)d)[1]; ht = ((const LONG *)d)[2]; bpp = ((const WORD *)d)[7]; comp = ((const DWORD *)d)[4];
        if (ht < 0) { neg = 1; ht = -ht; }
    }
    if (w <= 0 || ht <= 0 || w > 0x7FFF || ht > 0x7FFF || comp > BI_BITFIELDS || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)) return NULL;
    np = bpp <= 8 ? 1UL << bpp : 0;
    if (!core) { DWORD u = ((const DWORD *)d)[8]; if (u && (u < np || !np)) np = u; if (np > 256) return NULL; if (comp == BI_BITFIELDS && hs == 40) masks = 12; }
    ps = np * (core ? 3 : 4);
    if (size <= hs + masks + ps) return NULL;
    bits = d + hs + masks + ps;
    stride = (((DWORD)w * bpp + 31) & ~31UL) / 8;
    if (comp != BI_RLE8 && comp != BI_RLE4 && size - (hs + masks + ps) < stride * (DWORD)ht) return NULL;
    ZeroMemory(hb, sizeof(hb));
    if (core) {
        bh->biSize = 40; bh->biWidth = w; bh->biHeight = ht; bh->biPlanes = 1; bh->biBitCount = (WORD)bpp;
        for (i = 0; i < np; i++) CopyMemory(hb + 40 + 4 * i, d + 12 + 3 * i, 3);
    } else CopyMemory(hb, d, hs + masks + ps);
    if (np && bpp <= 8) {                                        /* the colour-changing flags work on the colour table */
        RGBQUAD *q = (RGBQUAD *)(hb + bh->biSize); COLORREF c;
        if ((fl & LR_LOADTRANSPARENT) && comp == BI_RGB) {
            i = bpp == 1 ? bits[0] >> 7 : bpp == 4 ? bits[0] >> 4 : bits[0]; c = GetSysColor(COLOR_WINDOW);
            if (i < np) { q[i].rgbRed = GetRValue(c); q[i].rgbGreen = GetGValue(c); q[i].rgbBlue = GetBValue(c); }
        } else if (fl & LR_LOADMAP3DCOLORS)
            for (i = 0; i < np; i++) {
                BYTE v = q[i].rgbRed; if (v != q[i].rgbGreen || v != q[i].rgbBlue) continue;
                if (v == 128) c = GetSysColor(COLOR_3DSHADOW); else if (v == 192) c = GetSysColor(COLOR_3DFACE); else if (v == 223) c = GetSysColor(COLOR_3DLIGHT); else continue;
                q[i].rgbRed = GetRValue(c); q[i].rgbGreen = GetGValue(c); q[i].rgbBlue = GetBValue(c);
            }
    }
    if (!cx) cx = w;
    if (!cy) cy = ht;
    if (cx < 0) cx = -cx;
    if (cy < 0) cy = -cy;
    mono = (fl & LR_MONOCHROME) != 0;
    if (!mono && !sect && bpp == 1 && np == 2) {
        DWORD a = ((DWORD *)(hb + bh->biSize))[0] & 0xFFFFFF, z = ((DWORD *)(hb + bh->biSize))[1] & 0xFFFFFF;
        mono = (!a && z == 0xFFFFFF) || (!z && a == 0xFFFFFF);
    }
    if (!(s = GetDC(NULL))) return NULL;
    if (sect && !mono) {
        BYTE ob[sizeof(hb)]; BITMAPINFOHEADER *o = (BITMAPINFOHEADER *)ob; BOOL same = cx == w && cy == ht && comp != BI_RLE8 && comp != BI_RLE4;
        CopyMemory(ob, hb, sizeof(hb));
        o->biWidth = cx; o->biHeight = neg ? -cy : cy; o->biSizeImage = 0;
        if (comp == BI_RLE8 || comp == BI_RLE4) o->biCompression = BI_RGB;
        b = CreateDIBSection(s, (BITMAPINFO *)ob, DIB_RGB_COLORS, &sec, NULL, 0);
        if (b && same && sec) { CopyMemory(sec, bits, stride * (DWORD)ht); ReleaseDC(NULL, s); return b; }
    } else b = mono ? CreateBitmap(cx, cy, 1, 1, NULL) : CreateCompatibleBitmap(s, cx, cy);
    if (b && (m = CreateCompatibleDC(s))) {
        HGDIOBJ old = SelectObject(m, b);
        SetStretchBltMode(m, COLORONCOLOR);
        i = (DWORD)StretchDIBits(m, 0, 0, cx, cy, 0, 0, w, ht, bits, (BITMAPINFO *)hb, DIB_RGB_COLORS, SRCCOPY);
        SelectObject(m, old); DeleteDC(m);
        if (i == (DWORD)GDI_ERROR) { DeleteObject(b); b = NULL; }
    }
    ReleaseDC(NULL, s);
    return b;
}

static HANDLE datafile_image(HINSTANCE h, LPCWSTR nameW, UINT type, int cx, int cy, UINT fl)
{
	LPSTR name;
	DWORD size;
	BYTE* p;
	int id;
	BOOL icon = type == IMAGE_ICON;

	STACK_WtoA(nameW, name);
	if (type == IMAGE_BITMAP)
	{
		p = res_data(h, (LPCSTR) RT_BITMAP, name, &size);
		return p ? (HANDLE) res_dib(p, size, cx, cy, fl) : NULL;
	}
	if (fl & LR_DEFAULTSIZE)
	{
		if (!cx) cx = GetSystemMetrics(icon ? SM_CXICON : SM_CXCURSOR);
		if (!cy) cy = GetSystemMetrics(icon ? SM_CYICON : SM_CYCURSOR);
	}
	p = res_data(h, icon ? (LPCSTR) RT_GROUP_ICON : (LPCSTR) RT_GROUP_CURSOR, name, &size);
	if (!p)
		return NULL;
	id = LookupIconIdFromDirectoryEx(p, icon, cx, cy, fl & LR_MONOCHROME);
	if (!id)
	{
		SetLastError(ERROR_RESOURCE_NAME_NOT_FOUND);
		return NULL;
	}
	p = res_data(h, icon ? (LPCSTR) RT_ICON : (LPCSTR) RT_CURSOR, MAKEINTRESOURCEA(id), &size);
	return p ? (HANDLE) CreateIconFromResourceEx(p, size, icon, 0x00030000, cx, cy, fl & LR_MONOCHROME) : NULL;
}

/* size and sum of a resource */
static DWORD res_sum(HINSTANCE h, LPCSTR type, LPCSTR name)
{
	DWORD size, i, s;
	BYTE* p = res_data(h, type, name, &size);
	if (!p)
		return 0;
	for (s = size, i = 0; i < size; i++)
		s = (s << 5 | s >> 27) ^ p[i];
	return s;
}

/* what the group and its picture are made of. The handle alone does not tell: after FreeLibrary another file can be at
 * the same address. */
static DWORD image_sum(HINSTANCE h, LPCWSTR nameW, UINT type, int cx, int cy, UINT fl)
{
	LPSTR name;
	DWORD size;
	BYTE* p;
	BOOL icon = type == IMAGE_ICON;
	int id;

	STACK_WtoA(nameW, name);
	if (!(p = res_data(h, icon ? (LPCSTR) RT_GROUP_ICON : (LPCSTR) RT_GROUP_CURSOR, name, &size)))
		return 0;
	if (fl & LR_DEFAULTSIZE)
	{
		if (!cx) cx = GetSystemMetrics(icon ? SM_CXICON : SM_CXCURSOR);
		if (!cy) cy = GetSystemMetrics(icon ? SM_CYICON : SM_CYCURSOR);
	}
	id = LookupIconIdFromDirectoryEx(p, icon, cx, cy, fl & LR_MONOCHROME);
	return res_sum(h, icon ? (LPCSTR) RT_GROUP_ICON : (LPCSTR) RT_GROUP_CURSOR, name) * 31
		+ (id ? res_sum(h, icon ? (LPCSTR) RT_ICON : (LPCSTR) RT_CURSOR, MAKEINTRESOURCEA(id)) : 0);
}

/* LoadIcon, LoadCursor and LR_SHARED give the same handle at every call */
#define SHARED_MAX 128
static struct { HINSTANCE h; WCHAR name[32]; UINT type; int cx, cy; DWORD sum; HANDLE img; } shared[SHARED_MAX];
static LONG shared_lock;

static HANDLE datafile_shared(HINSTANCE h, LPCWSTR nameW, UINT type, int cx, int cy, UINT fl)
{
	WCHAR key[32];
	HANDLE img = NULL;
	DWORD sum;
	int i, n = 0;

	memset(key, 0, sizeof(key));
	if (!HIWORD(nameW))
	{
		key[1] = 1;
		key[2] = LOWORD(nameW);
	}
	else
	{
		while (n < 32 && nameW[n]) { key[n] = nameW[n]; n++; }
		if (n == 32)
			return datafile_image(h, nameW, type, cx, cy, fl);
	}
	sum = image_sum(h, nameW, type, cx, cy, fl);
	while (InterlockedExchange(&shared_lock, 1))
		Sleep(1);
	for (i = 0; i < SHARED_MAX && shared[i].img; i++)
		if (shared[i].h == h && shared[i].type == type && shared[i].cx == cx && shared[i].cy == cy
				&& !memcmp(shared[i].name, key, sizeof(key)))
		{
			if (shared[i].sum == sum)
				img = shared[i].img;
			break;		/* else: another file now; its picture takes the entry (the old one may still be in use) */
		}
	if (!img)
	{
		img = datafile_image(h, nameW, type, cx, cy, fl);
		if (img && i < SHARED_MAX)
		{
			shared[i].h = h; shared[i].type = type; shared[i].cx = cx; shared[i].cy = cy;
			memcpy(shared[i].name, key, sizeof(key));
			shared[i].sum = sum;
			shared[i].img = img;
		}
	}
	InterlockedExchange(&shared_lock, 0);
	return img;
}

/* MAKE_EXPORT LoadImageW_new=LoadImageW */
HANDLE WINAPI LoadImageW_new(HINSTANCE h, LPCWSTR name, UINT type, int cx, int cy, UINT fl)
{
	if (is_datafile(h) && !(fl & LR_LOADFROMFILE) && type <= IMAGE_CURSOR)
		return (fl & LR_SHARED) && type != IMAGE_BITMAP ? datafile_shared(h, name, type, cx, cy, fl)
			: datafile_image(h, name, type, cx, cy, fl);
	return ((HANDLE (WINAPI*)(HINSTANCE, LPCWSTR, UINT, int, int, UINT)) LoadImageW_fwd)(h, name, type, cx, cy, fl);
}

/* MAKE_EXPORT LoadIconW_new=LoadIconW */
HICON WINAPI LoadIconW_new(HINSTANCE h, LPCWSTR name)
{
	if (is_datafile(h))
		return (HICON) datafile_shared(h, name, IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
	return ((HICON (WINAPI*)(HINSTANCE, LPCWSTR)) LoadIconW_fwd)(h, name);
}

/* MAKE_EXPORT LoadCursorW_new=LoadCursorW */
HCURSOR WINAPI LoadCursorW_new(HINSTANCE h, LPCWSTR name)
{
	if (is_datafile(h))
		return (HCURSOR) datafile_shared(h, name, IMAGE_CURSOR, 0, 0, LR_DEFAULTSIZE);
	return ((HCURSOR (WINAPI*)(HINSTANCE, LPCWSTR)) LoadCursorW_fwd)(h, name);
}

/* MAKE_EXPORT LoadBitmapW_new=LoadBitmapW */
HBITMAP WINAPI LoadBitmapW_new(HINSTANCE h, LPCWSTR name)
{
	if (is_datafile(h))
		return (HBITMAP) datafile_image(h, name, IMAGE_BITMAP, 0, 0, 0);
	return ((HBITMAP (WINAPI*)(HINSTANCE, LPCWSTR)) LoadBitmapW_fwd)(h, name);
}
