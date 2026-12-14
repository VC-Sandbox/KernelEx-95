/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  COMCTL32, IMM32 and RASAPI32 functions Windows 98 has and Windows 95 lacks, for programs on Windows 95
 *  (see k95.h). kexbases imports none of these DLLs (on 98 that would load them into every process): the
 *  program that calls these functions has its DLL loaded, and the functions are looked up there.
 *
 *  Flat scroll bars: COMCTL32 4.71 draws them in flat style after InitializeFlatSB; without it every FlatSB_
 *  function works on the standard scroll bars - that is what 95's COMCTL32 4.70 gets: standard scroll bars.
 */

#include "k95.h"
#include <objidl.h>
#include <commctrl.h>
#include <imm.h>
#include <string.h>

static FARPROC fn(const char* dll, const char* name)
{
	HMODULE h = GetModuleHandleA(dll);
	return h ? GetProcAddress(h, name) : NULL;
}

/******************************** flat scroll bars ********************************/

K95API("COMCTL32", BOOL, InitializeFlatSB, 4, (HWND hwnd))
{
	return IsWindow(hwnd);
}

K95API("COMCTL32", HRESULT, UninitializeFlatSB, 4, (HWND hwnd))
{
	return S_OK;
}

K95API("COMCTL32", BOOL, FlatSB_EnableScrollBar, 12, (HWND hwnd, int wSBflags, UINT wArrows))
{
	return EnableScrollBar(hwnd, wSBflags, wArrows);
}

K95API("COMCTL32", BOOL, FlatSB_ShowScrollBar, 12, (HWND hwnd, int code, BOOL fShow))
{
	return ShowScrollBar(hwnd, code, fShow);
}

K95API("COMCTL32", BOOL, FlatSB_GetScrollRange, 16, (HWND hwnd, int code, LPINT lpMin, LPINT lpMax))
{
	return GetScrollRange(hwnd, code, lpMin, lpMax);
}

K95API("COMCTL32", BOOL, FlatSB_GetScrollInfo, 12, (HWND hwnd, int code, LPSCROLLINFO lpsi))
{
	return GetScrollInfo(hwnd, code, lpsi);
}

K95API("COMCTL32", int, FlatSB_GetScrollPos, 8, (HWND hwnd, int code))
{
	return GetScrollPos(hwnd, code);
}

K95API("COMCTL32", int, FlatSB_SetScrollPos, 16, (HWND hwnd, int code, int pos, BOOL fRedraw))
{
	return SetScrollPos(hwnd, code, pos, fRedraw);
}

K95API("COMCTL32", int, FlatSB_SetScrollInfo, 16, (HWND hwnd, int code, LPSCROLLINFO psi, BOOL fRedraw))
{
	return SetScrollInfo(hwnd, code, psi, fRedraw);
}

K95API("COMCTL32", int, FlatSB_SetScrollRange, 20, (HWND hwnd, int code, int min, int max, BOOL fRedraw))
{
	return SetScrollRange(hwnd, code, min, max, fRedraw);
}

#ifndef WSB_PROP_CYVSCROLL
#define WSB_PROP_CYVSCROLL 0x00000001
#define WSB_PROP_CXHSCROLL 0x00000002
#define WSB_PROP_CYHSCROLL 0x00000004
#define WSB_PROP_CXVSCROLL 0x00000008
#define WSB_PROP_CXHTHUMB 0x00000010
#define WSB_PROP_CYVTHUMB 0x00000020
#define WSB_PROP_VBKGCOLOR 0x00000040
#define WSB_PROP_HBKGCOLOR 0x00000080
#define WSB_PROP_VSTYLE 0x00000100
#define WSB_PROP_HSTYLE 0x00000200
#define WSB_PROP_WINSTYLE 0x00000400
#define WSB_PROP_PALETTE 0x00000800
#define FSB_REGULAR_MODE 0
#endif

K95API("COMCTL32", BOOL, FlatSB_GetScrollProp, 12, (HWND hwnd, int propIndex, LPINT pValue))
{
	if (!pValue)
		return FALSE;
	switch (propIndex)
	{
	case WSB_PROP_CYVSCROLL: *pValue = GetSystemMetrics(SM_CYVSCROLL); break;
	case WSB_PROP_CXHSCROLL: *pValue = GetSystemMetrics(SM_CXHSCROLL); break;
	case WSB_PROP_CYHSCROLL: *pValue = GetSystemMetrics(SM_CYHSCROLL); break;
	case WSB_PROP_CXVSCROLL: *pValue = GetSystemMetrics(SM_CXVSCROLL); break;
	case WSB_PROP_CXHTHUMB: *pValue = GetSystemMetrics(SM_CXHTHUMB); break;
	case WSB_PROP_CYVTHUMB: *pValue = GetSystemMetrics(SM_CYVTHUMB); break;
	case WSB_PROP_VBKGCOLOR:
	case WSB_PROP_HBKGCOLOR: *pValue = GetSysColor(COLOR_SCROLLBAR); break;
	case WSB_PROP_VSTYLE:
	case WSB_PROP_HSTYLE: *pValue = FSB_REGULAR_MODE; break;
	case WSB_PROP_WINSTYLE: *pValue = GetWindowLongA(hwnd, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL); break;
	case WSB_PROP_PALETTE: *pValue = 0; break;
	default: return FALSE;
	}
	return TRUE;
}

K95API("COMCTL32", BOOL, FlatSB_SetScrollProp, 16, (HWND hwnd, UINT index, INT_PTR newValue, BOOL fRedraw))
{
	return TRUE;   /* standard scroll bars: nothing to change */
}

/******************************** MUI ********************************/

K95API("COMCTL32", void, InitMUILanguage, 4, (LANGID uiLang))
{
	k95_proc* p = k95_get_proc();
	if (p)
		p->mui_lang = uiLang;
}

K95API("COMCTL32", LANGID, GetMUILanguage, 0, (void))
{
	k95_proc* p = k95_get_proc();
	return p ? p->mui_lang : 0;
}

/******************************** image lists ********************************/

typedef BOOL (WINAPI* IL_DRAWEX)(HIMAGELIST, int, HDC, int, int, int, int, COLORREF, COLORREF, UINT);
typedef BOOL (WINAPI* IL_GETIMAGEINFO)(HIMAGELIST, int, IMAGEINFO*);
typedef int (WINAPI* IL_GETIMAGECOUNT)(HIMAGELIST);
typedef BOOL (WINAPI* IL_GETICONSIZE)(HIMAGELIST, int*, int*);
typedef HIMAGELIST (WINAPI* IL_CREATE)(int, int, UINT, int, int);
typedef int (WINAPI* IL_ADD)(HIMAGELIST, HBITMAP, HBITMAP);
typedef COLORREF (WINAPI* IL_GETBKCOLOR)(HIMAGELIST);
typedef COLORREF (WINAPI* IL_SETBKCOLOR)(HIMAGELIST, COLORREF);
typedef BOOL (WINAPI* IL_DESTROY)(HIMAGELIST);

/* IMAGELISTDRAWPARAMS up to dwRop (the 4.70 size; 5.x adds fState, Frame, crEffect) */
typedef struct
{
	DWORD cbSize; HIMAGELIST himl; int i; HDC hdcDst; int x, y, cx, cy, xBitmap, yBitmap;
	COLORREF rgbBk, rgbFg; UINT fStyle; DWORD dwRop;
} k95_ILDRAWPARAMS;

K95API("COMCTL32", BOOL, ImageList_DrawIndirect, 4, (k95_ILDRAWPARAMS* p))
{
	IL_DRAWEX drawex = (IL_DRAWEX) fn("COMCTL32.DLL", "ImageList_DrawEx");
	BOOL r;
	int cx, cy;
	if (!p || p->cbSize < sizeof(k95_ILDRAWPARAMS) || !drawex)
		return FALSE;
	cx = p->cx;
	cy = p->cy;
	if (!p->xBitmap && !p->yBitmap)
		return drawex(p->himl, p->i, p->hdcDst, p->x, p->y, cx, cy, p->rgbBk, p->rgbFg, p->fStyle);
	/* a part of the image starting at (xBitmap, yBitmap): draw it shifted, clipped to the target rectangle */
	if (!cx || !cy)
	{
		IL_GETICONSIZE gis = (IL_GETICONSIZE) fn("COMCTL32.DLL", "ImageList_GetIconSize");
		int w = 0, h = 0;
		if (gis)
			gis(p->himl, &w, &h);
		if (!cx)
			cx = w - p->xBitmap;
		if (!cy)
			cy = h - p->yBitmap;
	}
	SaveDC(p->hdcDst);
	IntersectClipRect(p->hdcDst, p->x, p->y, p->x + cx, p->y + cy);
	r = drawex(p->himl, p->i, p->hdcDst, p->x - p->xBitmap, p->y - p->yBitmap, 0, 0, p->rgbBk, p->rgbFg, p->fStyle);
	RestoreDC(p->hdcDst, -1);
	return r;
}

/* a copy of part of a bitmap */
static HBITMAP copy_part(HBITMAP src, const RECT* r)
{
	HDC dc = GetDC(NULL), s = CreateCompatibleDC(dc), d = CreateCompatibleDC(dc);
	BITMAP bm;
	HBITMAP out = NULL;
	if (s && d && GetObjectA(src, sizeof(bm), &bm))
	{
		int w = r->right - r->left, h = r->bottom - r->top;
		out = bm.bmBitsPixel == 1 ? CreateBitmap(w, h, 1, 1, NULL) : CreateCompatibleBitmap(dc, w, h);
		if (out)
		{
			HGDIOBJ os = SelectObject(s, src), od = SelectObject(d, out);
			BitBlt(d, 0, 0, w, h, s, r->left, r->top, SRCCOPY);
			SelectObject(s, os);
			SelectObject(d, od);
		}
	}
	if (s)
		DeleteDC(s);
	if (d)
		DeleteDC(d);
	ReleaseDC(NULL, dc);
	return out;
}

K95API("COMCTL32", HIMAGELIST, ImageList_Duplicate, 4, (HIMAGELIST himl))
{
	IL_GETIMAGECOUNT gic = (IL_GETIMAGECOUNT) fn("COMCTL32.DLL", "ImageList_GetImageCount");
	IL_GETIMAGEINFO gii = (IL_GETIMAGEINFO) fn("COMCTL32.DLL", "ImageList_GetImageInfo");
	IL_GETICONSIZE gis = (IL_GETICONSIZE) fn("COMCTL32.DLL", "ImageList_GetIconSize");
	IL_CREATE create = (IL_CREATE) fn("COMCTL32.DLL", "ImageList_Create");
	IL_ADD add = (IL_ADD) fn("COMCTL32.DLL", "ImageList_Add");
	IL_GETBKCOLOR gbk = (IL_GETBKCOLOR) fn("COMCTL32.DLL", "ImageList_GetBkColor");
	IL_SETBKCOLOR sbk = (IL_SETBKCOLOR) fn("COMCTL32.DLL", "ImageList_SetBkColor");
	IL_DESTROY destroy = (IL_DESTROY) fn("COMCTL32.DLL", "ImageList_Destroy");
	HIMAGELIST out;
	IMAGEINFO ii;
	BITMAP bm;
	UINT flags = 0;
	int n, i, cx = 0, cy = 0;
	if (!himl || !gic || !gii || !gis || !create || !add || !gbk || !sbk || !destroy)
		return NULL;
	n = gic(himl);
	if (!gis(himl, &cx, &cy))
		return NULL;
	if (n > 0 && gii(himl, 0, &ii))
	{
		if (ii.hbmMask)
			flags |= ILC_MASK;
		if (GetObjectA(ii.hbmImage, sizeof(bm), &bm))
			flags |= bm.bmBitsPixel >= 32 ? ILC_COLOR32 : bm.bmBitsPixel >= 24 ? ILC_COLOR24 :
					bm.bmBitsPixel >= 16 ? ILC_COLOR16 : bm.bmBitsPixel >= 8 ? ILC_COLOR8 :
					bm.bmBitsPixel >= 4 ? ILC_COLOR4 : ILC_COLOR;
	}
	out = create(cx, cy, flags, n > 0 ? n : 1, 4);
	if (!out)
		return NULL;
	for (i = 0 ; i < n ; i++)
	{
		HBITMAP img, mask = NULL;
		if (!gii(himl, i, &ii) || !(img = copy_part(ii.hbmImage, &ii.rcImage)))
			break;
		if (ii.hbmMask)
			mask = copy_part(ii.hbmMask, &ii.rcImage);
		add(out, img, mask);
		DeleteObject(img);
		if (mask)
			DeleteObject(mask);
	}
	if (i < n)
	{
		destroy(out);
		return NULL;
	}
	sbk(out, gbk(himl));
	return out;
}

/* ImageList_Read. A stream's header carries the list's flags; newer COMCTL32 versions write bits 0x1000 and 0x2000
 * there (Delphi 2009 and later keep such streams in their forms). Measured with verify/k98il.c for 8 colour formats:
 * Windows 98 SE's COMCTL32 5.80 reads 0x1000 for all of them, consuming the same bytes, except that for a list
 * without a mask it leaves the stream 2 bytes further on; it reads 0x2000 for the lists with a mask (ILC_MASK),
 * consuming the same bytes as without it, and refuses 0x2000 without a mask. Windows 95's 4.70 refuses both. Below
 * COMCTL32 5 the header goes to the installed ImageList_Read with 0x1000 cleared, and 0x2000 cleared when the list has
 * a mask, through a stream that serves the changed header first and the rest of the caller's stream after it;
 * 0x2000 without a mask stays, and 4.70 refuses it as 5.80 does. The other bits are left to the installed COMCTL32
 * (both versions read 0x0100 and 0x0800 and refuse 0x0200, 0x0400, 0x4000 and 0x8000). A newer COMCTL32 gets the
 * caller's stream unchanged. */
#define K95_IL_HEADER 28              /* 'IL', version, counts, sizes, background, flags, 4 overlays */
#define K95_IL_FLAGS 18
#define K95_IL_NEWFLAG 0x1000
#define K95_IL_MASKFLAG 0x2000        /* read by 5.80 only with ILC_MASK */

struct k95_ilstream : public IStream
{
	IStream* in;
	BYTE hdr[K95_IL_HEADER];
	ULONG hlen, hpos;

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv)
	{
		if (!ppv)
			return E_POINTER;
		/* IUnknown, ISequentialStream, IStream: {0000000x-0000-0000-C000-000000000046} with x = 0, 0C, 0C30 */
		static const GUID ids[3] = {
			{ 0x00000000, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } },
			{ 0x0c733a30, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } },
			{ 0x0000000c, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } } };
		if (!memcmp(&riid, &ids[0], sizeof(GUID)) || !memcmp(&riid, &ids[1], sizeof(GUID)) || !memcmp(&riid, &ids[2], sizeof(GUID)))
		{
			*ppv = this;
			return S_OK;
		}
		*ppv = NULL;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() { return 2; }        /* lives on the caller's stack for one call */
	ULONG STDMETHODCALLTYPE Release() { return 1; }
	HRESULT STDMETHODCALLTYPE Read(void* pv, ULONG cb, ULONG* pcbRead)
	{
		ULONG n = 0, more = 0;
		HRESULT hr = S_OK;
		if (hpos < hlen)
		{
			n = hlen - hpos < cb ? hlen - hpos : cb;
			memcpy(pv, hdr + hpos, n);
			hpos += n;
		}
		if (n < cb)
			hr = in->Read((BYTE*) pv + n, cb - n, &more);
		if (pcbRead)
			*pcbRead = n + more;
		return hr;
	}
	HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* pos)
	{
		if (hpos < hlen)
		{
			/* the caller's stream is hlen - hpos bytes ahead of the position this stream reports */
			if (origin == STREAM_SEEK_CUR)
				move.QuadPart -= hlen - hpos;
			hpos = hlen;
		}
		return in->Seek(move, origin, pos);
	}
	HRESULT STDMETHODCALLTYPE Write(const void* pv, ULONG cb, ULONG* w) { return in->Write(pv, cb, w); }
	HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER n) { return in->SetSize(n); }
	HRESULT STDMETHODCALLTYPE CopyTo(IStream* to, ULARGE_INTEGER cb, ULARGE_INTEGER* r, ULARGE_INTEGER* w)
	{ return in->CopyTo(to, cb, r, w); }
	HRESULT STDMETHODCALLTYPE Commit(DWORD f) { return in->Commit(f); }
	HRESULT STDMETHODCALLTYPE Revert() { return in->Revert(); }
	HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER o, ULARGE_INTEGER cb, DWORD t) { return in->LockRegion(o, cb, t); }
	HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER o, ULARGE_INTEGER cb, DWORD t) { return in->UnlockRegion(o, cb, t); }
	HRESULT STDMETHODCALLTYPE Stat(STATSTG* st, DWORD f) { return in->Stat(st, f); }
	HRESULT STDMETHODCALLTYPE Clone(IStream** pp) { return in->Clone(pp); }
};

/* COMCTL32's major version, 0 when it has no DllGetVersion */
static DWORD comctl_major(HMODULE h)
{
	static DWORD major = (DWORD) -1;
	if (major == (DWORD) -1)
	{
		k95_dllversion v;
		HRESULT (WINAPI *ver)(k95_dllversion*) = (HRESULT (WINAPI*)(k95_dllversion*)) GetProcAddress(h, "DllGetVersion");
		ZeroMemory(&v, sizeof(v));
		v.cbSize = sizeof(v);
		major = ver && SUCCEEDED(ver(&v)) ? v.dwMajorVersion : 0;
	}
	return major;
}

K95API("COMCTL32", HIMAGELIST, ImageList_Read, 4, (LPSTREAM pstm))
{
	typedef HIMAGELIST (WINAPI* IL_READ)(LPSTREAM);
	HMODULE h = GetModuleHandleA("COMCTL32.DLL");
	IL_READ read = h ? (IL_READ) GetProcAddress(h, "ImageList_Read") : NULL;
	k95_ilstream s;
	ULONG got = 0;
	if (!read)
		return NULL;
	if (!pstm || comctl_major(h) >= 5)
		return read(pstm);
	s.in = pstm;
	s.hpos = 0;
	if (FAILED(pstm->Read(s.hdr, K95_IL_HEADER, &got)) || got > K95_IL_HEADER)
		got = 0;
	s.hlen = got;
	if (got == K95_IL_HEADER && s.hdr[0] == 'I' && s.hdr[1] == 'L' && (s.hdr[K95_IL_FLAGS + 1] & (K95_IL_NEWFLAG >> 8)))
	{
		HIMAGELIST il;
		s.hdr[K95_IL_FLAGS + 1] &= ~(K95_IL_NEWFLAG >> 8);
		if (s.hdr[K95_IL_FLAGS] & ILC_MASK)
			s.hdr[K95_IL_FLAGS + 1] &= ~(K95_IL_MASKFLAG >> 8);
		il = read(&s);
		if (il && !(s.hdr[K95_IL_FLAGS] & ILC_MASK))
		{
			LARGE_INTEGER two;
			two.QuadPart = 2;
			pstm->Seek(two, STREAM_SEEK_CUR, NULL);
		}
		return il;
	}
	if (got == K95_IL_HEADER && s.hdr[0] == 'I' && s.hdr[1] == 'L' && (s.hdr[K95_IL_FLAGS + 1] & (K95_IL_MASKFLAG >> 8)) &&
			(s.hdr[K95_IL_FLAGS] & ILC_MASK))
		s.hdr[K95_IL_FLAGS + 1] &= ~(K95_IL_MASKFLAG >> 8);
	return read(&s);
}

/******************************** IMM32 ********************************/

/* Windows 95 IMM32 has ImmAssociateContext; the Ex form also covers the child windows */
typedef HIMC (WINAPI* IMMASSOC)(HWND, HIMC);
struct assoc_ctx { IMMASSOC f; HIMC himc; };

static BOOL CALLBACK assoc_child(HWND hwnd, LPARAM lp)
{
	struct assoc_ctx* c = (struct assoc_ctx*) lp;
	c->f(hwnd, c->himc);
	return TRUE;
}

#ifndef IACE_CHILDREN
#define IACE_CHILDREN 0x0001
#define IACE_DEFAULT 0x0010
#define IACE_IGNORENOCONTEXT 0x0020
#endif

K95API("IMM32", BOOL, ImmAssociateContextEx, 12, (HWND hwnd, HIMC himc, DWORD dwFlags))
{
	struct assoc_ctx c;
	/* Windows 98 without an IME (not a DBCS system) returns FALSE for all of these (measured) */
	if (!GetSystemMetrics(SM_DBCSENABLED))
		return FALSE;
	c.f = (IMMASSOC) fn("IMM32.DLL", "ImmAssociateContext");
	c.himc = himc;
	if (!c.f || !IsWindow(hwnd))
		return FALSE;
	if (dwFlags & IACE_DEFAULT)
		return TRUE;   /* 95 keeps no per-window default context to go back to: the window keeps its context */
	c.f(hwnd, himc);
	if (dwFlags & IACE_CHILDREN)
		EnumChildWindows(hwnd, assoc_child, (LPARAM) &c);
	return TRUE;
}

K95API("IMM32", BOOL, ImmDisableIME, 4, (DWORD idThread))
{
	return GetSystemMetrics(SM_DBCSENABLED) != 0;   /* nothing to disable without an IME: FALSE, as 98 returns */
}

K95API("IMM32", DWORD, ImmGetImeMenuItemsA, 24, (HIMC himc, DWORD dwFlags, DWORD dwType, LPVOID lpImeParentMenu, LPVOID lpImeMenu, DWORD dwSize))
{
	return 0;   /* 95's IMEs have no menu items */
}

K95API("IMM32", DWORD, ImmGetImeMenuItemsW, 24, (HIMC himc, DWORD dwFlags, DWORD dwType, LPVOID lpImeParentMenu, LPVOID lpImeMenu, DWORD dwSize))
{
	return 0;
}

K95API("IMM32", LRESULT, ImmRequestMessageA, 12, (HIMC himc, WPARAM wParam, LPARAM lParam))
{
	return 0;
}

K95API("IMM32", LRESULT, ImmRequestMessageW, 12, (HIMC himc, WPARAM wParam, LPARAM lParam))
{
	return 0;
}
