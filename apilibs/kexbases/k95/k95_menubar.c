/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USER32 DrawMenuBarTemp for Windows 95 (see k95.h): draws a menu bar into any DC and rectangle - window frames
 *  drawn by the program itself use it (themed frames). Windows 98's USER32 export is a flat thunk to 16-bit
 *  USER.EXE's DRAWMENUBARTEMP. Windows 95's USER32 does not export it, but its USER.EXE (4.00.950) has the same
 *  16-bit export (ordinal 662, by name in its export table), so on Windows 95 the call goes there the same way:
 *  QT_Thunk with 16-bit handles, the RECT copied to a RECT16 (MapLS) and back. The result is what 98 gives.
 *  Only when that export cannot be reached (not Windows 95, e.g. the build-machine test under wine) the bar is laid
 *  out here as USER lays out menu bars (documented behaviour; Wine's menu code was the reference for the metrics):
 *  each item is its text without the '&' plus an average character width on both sides, items wrap to a new line
 *  when the rectangle is full, MFT_RIGHTJUSTIFY moves the rest of the line to the right edge, owner-drawn items are
 *  measured and drawn by the window (WM_MEASUREITEM, WM_DRAWITEM), lines are SM_CYMENU high. The answer is the
 *  bar's height, and lprect->bottom is set to its end. verify/k98stub.c logs the heights and a checksum of the
 *  drawing.
 */

#include "k95.h"
#include "k32ord.h"
#include <string.h>

#define K95_MB_MAX 64

typedef struct { RECT rc; UINT type, state, id; char text[128]; } k95_mbitem;

static int text_width(HDC dc, const char* s)
{
	RECT rc = { 0, 0, 0, 0 };
	DrawTextA(dc, s, -1, &rc, DT_SINGLELINE | DT_CALCRECT);
	return rc.right - rc.left;
}

static DWORD menubar_own(HWND hwnd, HDC hDC, LPRECT lprect, HMENU hMenu, HFONT hFont)
{
	NONCLIENTMETRICSA ncm;
	HFONT own = NULL, oldf;
	TEXTMETRICA tm;
	k95_mbitem* it;
	int n, i, line, cy = GetSystemMetrics(SM_CYMENU), x, y, height;
	COLORREF oldtc;
	int oldbk;
	if (!hMenu)
		hMenu = GetMenu(hwnd);
	if (!hDC || !lprect || !hMenu || !IsMenu(hMenu))
		return cy;
	if (!hFont)
	{
		ncm.cbSize = sizeof(ncm);
		if (SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
			hFont = own = CreateFontIndirectA(&ncm.lfMenuFont);
		if (!hFont)
			hFont = (HFONT) GetStockObject(SYSTEM_FONT);
	}
	n = GetMenuItemCount(hMenu);
	if (n < 0)
		n = 0;
	if (n > K95_MB_MAX)
		n = K95_MB_MAX;
	it = (k95_mbitem*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (n ? n : 1) * sizeof(k95_mbitem));
	if (!it)
	{
		if (own)
			DeleteObject(own);
		return cy;
	}
	oldf = (HFONT) SelectObject(hDC, hFont);
	if (!GetTextMetricsA(hDC, &tm))
		tm.tmAveCharWidth = 8;
	/* layout */
	x = lprect->left;
	y = lprect->top;
	for (i = 0 ; i < n ; i++)
	{
		MENUITEMINFOA mi;
		int w = 0, h = cy;
		memset(&mi, 0, sizeof(mi));
		mi.cbSize = sizeof(mi);
		mi.fMask = MIIM_TYPE | MIIM_STATE | MIIM_ID | MIIM_DATA;
		mi.dwTypeData = it[i].text;
		mi.cch = sizeof(it[i].text);
		if (!GetMenuItemInfoA(hMenu, i, TRUE, &mi))
			continue;
		it[i].type = mi.fType;
		it[i].state = mi.fState;
		it[i].id = mi.wID;
		if (mi.fType & MFT_OWNERDRAW)
		{
			MEASUREITEMSTRUCT ms;
			memset(&ms, 0, sizeof(ms));
			ms.CtlType = ODT_MENU;
			ms.itemID = mi.wID;
			ms.itemData = mi.dwItemData;
			ms.itemHeight = cy;
			if (hwnd)
				SendMessageA(hwnd, WM_MEASUREITEM, 0, (LPARAM) &ms);
			w = ms.itemWidth;
		}
		else if (mi.fType & MFT_BITMAP)
		{
			BITMAP bm;
			if (GetObjectA((HBITMAP) mi.dwTypeData, sizeof(bm), &bm))
				w = bm.bmWidth, h = bm.bmHeight > cy ? bm.bmHeight : cy;
		}
		else if (!(mi.fType & MFT_SEPARATOR))
		{
			char plain[128];
			int j, k = 0;
			for (j = 0 ; it[i].text[j] && k < (int) sizeof(plain) - 1 ; j++)
			{
				if (it[i].text[j] == '&')
				{
					if (it[i].text[j + 1] != '&')
						continue;   /* the mnemonic mark */
					j++;            /* "&&" is one '&' */
				}
				plain[k++] = it[i].text[j];
			}
			plain[k] = 0;
			w = text_width(hDC, plain) + 2 * tm.tmAveCharWidth;
		}
		if (x != lprect->left && x + w > lprect->right)
		{
			x = lprect->left;
			y += cy;
		}
		SetRect(&it[i].rc, x, y, x + w, y + h);
		x += w;
	}
	/* MFT_RIGHTJUSTIFY: this and the following items of the line go to the right edge */
	for (i = 0 ; i < n ; i++)
		if (it[i].type & MFT_RIGHTJUSTIFY)
		{
			int last = i, shift;
			while (last + 1 < n && it[last + 1].rc.top == it[i].rc.top)
				last++;
			shift = lprect->right - it[last].rc.right;
			if (shift > 0)
				for (line = i ; line <= last ; line++)
					OffsetRect(&it[line].rc, shift, 0);
			i = last;
		}
	height = y + cy - lprect->top;
	lprect->bottom = lprect->top + height;
	/* drawing */
	FillRect(hDC, lprect, GetSysColorBrush(COLOR_MENU));
	oldbk = SetBkMode(hDC, TRANSPARENT);
	oldtc = GetTextColor(hDC);
	for (i = 0 ; i < n ; i++)
	{
		if (it[i].type & MFT_OWNERDRAW)
		{
			MENUITEMINFOA mi;
			DRAWITEMSTRUCT di;
			memset(&mi, 0, sizeof(mi));
			mi.cbSize = sizeof(mi);
			mi.fMask = MIIM_DATA;
			GetMenuItemInfoA(hMenu, i, TRUE, &mi);
			memset(&di, 0, sizeof(di));
			di.CtlType = ODT_MENU;
			di.itemID = it[i].id;
			di.itemAction = ODA_DRAWENTIRE;
			di.itemState = ((it[i].state & MFS_GRAYED) ? ODS_GRAYED : 0) | ((it[i].state & MFS_CHECKED) ? ODS_CHECKED : 0);
			di.hwndItem = (HWND) hMenu;
			di.hDC = hDC;
			di.rcItem = it[i].rc;
			di.itemData = mi.dwItemData;
			if (hwnd)
				SendMessageA(hwnd, WM_DRAWITEM, 0, (LPARAM) &di);
		}
		else if (it[i].type & MFT_BITMAP)
		{
			HDC mem = CreateCompatibleDC(hDC);
			MENUITEMINFOA mi;
			memset(&mi, 0, sizeof(mi));
			mi.cbSize = sizeof(mi);
			mi.fMask = MIIM_TYPE;
			GetMenuItemInfoA(hMenu, i, TRUE, &mi);
			if (mem)
			{
				HGDIOBJ o = SelectObject(mem, (HBITMAP) mi.dwTypeData);
				BitBlt(hDC, it[i].rc.left, it[i].rc.top, it[i].rc.right - it[i].rc.left, it[i].rc.bottom - it[i].rc.top,
						mem, 0, 0, SRCCOPY);
				SelectObject(mem, o);
				DeleteDC(mem);
			}
		}
		else if (!(it[i].type & MFT_SEPARATOR) && it[i].text[0])
		{
			RECT rc = it[i].rc;
			if (it[i].state & MFS_GRAYED)
			{
				/* 9x draws disabled menu text embossed: highlight one pixel down-right, then the shadow */
				OffsetRect(&rc, 1, 1);
				SetTextColor(hDC, GetSysColor(COLOR_3DHILIGHT));
				DrawTextA(hDC, it[i].text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
				OffsetRect(&rc, -1, -1);
				SetTextColor(hDC, GetSysColor(COLOR_3DSHADOW));
			}
			else
				SetTextColor(hDC, GetSysColor(COLOR_MENUTEXT));
			DrawTextA(hDC, it[i].text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
	}
	SetTextColor(hDC, oldtc);
	SetBkMode(hDC, oldbk);
	SelectObject(hDC, oldf);
	if (own)
		DeleteObject(own);
	HeapFree(GetProcessHeap(), 0, it);
	return height;
}

/* the 16-bit function: k95_call16 (k95_stubs98.c) through QT_Thunk */
extern "C" DWORD k95_call16(void* qt, DWORD target, const WORD* args, int nwords);
typedef DWORD (WINAPI* MAPLS)(LPCVOID);
typedef void (WINAPI* UNMAPLS)(DWORD);

/* 16:16 address of USER.EXE's DRAWMENUBARTEMP; 16-bit modules are system-wide, so the value is the same in every
 * process (kexbases' data is shared) */
static DWORD user16_menubartemp(void)
{
	static DWORD target;
	DWORD h;
	if (!target)
	{
		h = LoadLibrary16((LPSTR) "USER.EXE");
		if (h >= 32)
		{
			target = GetProcAddress16(h, "DRAWMENUBARTEMP");
			FreeLibrary16(h);
		}
	}
	return target;
}

K95API("USER32", DWORD, DrawMenuBarTemp, 20, (HWND hwnd, HDC hDC, LPRECT lprect, HMENU hMenu, HFONT hFont))
{
	HMODULE k = GetModuleHandleA("KERNEL32.DLL");
	void* qt = k ? (void*) GetProcAddress(k, "QT_Thunk") : NULL;
	MAPLS mapls = k ? (MAPLS) GetProcAddress(k, "MapLS") : NULL;
	UNMAPLS unmapls = k ? (UNMAPLS) GetProcAddress(k, "UnMapLS") : NULL;
	DWORD target = (k95_is_win95() && qt && mapls && unmapls) ? user16_menubartemp() : 0, seg = 0, r;
	short rc16[4];
	WORD args[6];
	if (!target)
		return menubar_own(hwnd, hDC, lprect, hMenu, hFont);
	if (lprect)
	{
		rc16[0] = (short) lprect->left;
		rc16[1] = (short) lprect->top;
		rc16[2] = (short) lprect->right;
		rc16[3] = (short) lprect->bottom;
		seg = mapls(rc16);
		if (!seg)
			return menubar_own(hwnd, hDC, lprect, hMenu, hFont);
	}
	/* pascal order, first argument first; the far pointer as segment, then offset */
	args[0] = LOWORD((DWORD) hwnd);
	args[1] = LOWORD((DWORD) hDC);
	args[2] = HIWORD(seg);
	args[3] = LOWORD(seg);
	args[4] = LOWORD((DWORD) hMenu);
	args[5] = LOWORD((DWORD) hFont);
	r = LOWORD(k95_call16(qt, target, args, 6));
	if (lprect)
	{
		unmapls(seg);
		lprect->left = rc16[0];
		lprect->top = rc16[1];
		lprect->right = rc16[2];
		lprect->bottom = rc16[3];
	}
	return r;
}
