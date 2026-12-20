/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Gradient title bars for the programs KernelEx runs on Windows 95 (inventory item GRADCAP).
 *
 *  Windows 98 paints a caption from COLOR_(IN)ACTIVECAPTION to COLOR_GRADIENT(IN)ACTIVECAPTION (27/28) when
 *  SPI_GETGRADIENTCAPTIONS is on (98's default) and the display has more than 256 colours; Windows 95 paints it solid,
 *  inside 16-bit USER, for every process. No 95 code is changed here: for the windows of a KernelEx process only,
 *  the caption 95 has just painted is painted over again.
 *
 *  How. Every GUI thread of a KernelEx process gets a WH_CALLWNDPROCRET hook (thread-local, installed the first time
 *  the thread creates a window - CreateWindowExA/W, CreateDialog*, DialogBox*, MessageBox* - or reads its message
 *  queue; k95_gradcap_thread). After the window procedure has handled WM_NCPAINT, WM_NCACTIVATE, WM_SETTEXT or
 *  WM_SETICON of a visible top-level window with a caption, the caption box (inside the frame, SM_CY(SM)CAPTION - 1
 *  rows) is read back from the screen; the pixels 95 painted in the caption colour (compared in the screen's own
 *  format: both caption brushes are drawn into a bitmap of that format and read back the same way) are replaced by
 *  the gradient colour of their column, the caption buttons (95's layout, gc_buttons) are left out, and the box is
 *  written back (k98grad: with 95's own pixels from its KernelEx-off run this gives 98's rows exactly).
 *  Text and icon stay as 95 drew them. No window procedure is subclassed, so GWL_WNDPROC and the Unicode window
 *  layer's thunks are untouched. Which state (active/inactive) 95 drew is read from the pixels (the colour that
 *  covers more of the box); only when both caption colours are the same the message (WM_NCACTIVATE's wParam) or
 *  GetActiveWindow decides. A box with less than a quarter of its pixels in the caption colour (a program that draws
 *  its own caption) and a box the client area reaches into are left alone.
 *  DrawCaption(DC_GRADIENT) (95's ignores the flag): 95's DrawCaption into two 32-bit DIB sections over different
 *  fills shows which pixels it paints; those in the caption colour become the gradient, the rest is copied, and what
 *  95 does not paint stays as the target had it. DC_INBUTTON stays 95's (98 draws no gradient there, k98capt).
 *
 *  When: Windows 95 only (KernelEx's API tables and k95_is_win95), SPI_GETGRADIENTCAPTIONS on (k95_syscolor.c:
 *  UserPreferencemask, 98's default on), the two colours of the state different, more than 8 bits per pixel. A
 *  change through KernelEx's SystemParametersInfo(SPI_SETGRADIENTCAPTIONS) or SetSysColors(27/28) repaints every
 *  caption (k95_gradcap_changed); a thread that found the gradient off checks again after such a change.
 *
 *  The gradient: Windows 98 SE's, derived from verify/k98grad.c's whole caption rows (parity round 5: 4 widths, 9
 *  window shapes, active/inactive, 3 colour pairs, DrawCaption at 4 widths, 2 offsets and 2 heights) and exact for
 *  every logged pixel. A caption box (or DrawCaption rectangle) w wide and h high has three parts, the same in every
 *  row: [0, xs) is c0 (the caption colour; the icon area), [xe, w) is c1 (the gradient colour; under the buttons),
 *  and [xs, xe) the gradient. The gradient's length R = xe - xs is rounded up to a multiple of 16 (R') when h is 18 or
 *  less, to a multiple of 2 (the next even number) when h is 19 or more (k98grad [dc] bwx, round 6: DrawCaption
 *  200 px wide at heights 12-18 rounds to 16, at 19-40 to 2 - R 181 -> 182, 171 -> 172, 169 -> 170; parameters
 *  Unit / UnitMaxHeight / UnitTall below) and centred over it: it starts at x0 = xs - (R' - R) / 2. It is painted in 2-pixel bands from x0: column x lies in band
 *  n = (x - x0) / 2, and each channel is c0 + floor(2 n * step / 256), step = (c1 - c0) * 256 / R' truncated toward
 *  zero (C division). The parts:
 *    window, with a system menu and not a tool window: xs = h (SM_CYCAPTION - 1 = 18; also with WS_EX_DLGMODALFRAME);
 *      otherwise 0. xe = w without a system menu; tool window: w - SM_CXSMSIZE; with a minimize or maximize box:
 *      w - 3 SM_CXSIZE; with WS_EX_CONTEXTHELP: w - 2 SM_CXSIZE; close button only: w - SM_CXSIZE - 2. Maximized
 *      windows the same (measured).
 *    DrawCaption: xs = h (the rectangle's height; with or without DC_ICON - without, 98 leaves [0, h) unpainted, as
 *      95 does), with DC_SMALLCAP 0 (with and without DC_ICON: k98grad [dc] bwx 002f at 15 and 18 rows); xe = w.
 *  Measured: the whole box of window captions at 104, 242, 392, 632 and 640 (maximized) px, every shape below at
 *  392/394 px; DrawCaption at 60, 200, 333, 640 px, offsets 0 and 7, flags 29/2d/2b/2c (normal, icon, small,
 *  inactive), heights 15, 18, 30 (round 6: 12-40 with DC_ICON, 12-30 with DC_SMALLCAP); k98capt's [title]/[draw] pixels. Shapes (the bits of the Shapes parameter):
 *    1  normal window captions (not minimized, not a tool window): measured
 *    2  minimized windows: the same rule, not measured - off by default
 *    4  tool windows (small caption): measured
 *    8  DrawCaption(DC_GRADIENT): measured
 *  Parameters, read once per process from HKLM\Software\KernelEx\GradientCaptions95 (REG_DWORD, all optional):
 *  Enable (1 = on by default - opt-in; 0 = never; none = off by default), Shapes (default 13), Unit (the rounding of R up to UnitMaxHeight, default 16; 0 or 1: none),
 *  UnitMaxHeight (the largest caption height rounded by Unit, default 18), UnitTall (the rounding of R above it,
 *  default 2).
 *
 *  Still solid, or flickering: 95 paints solid first and the gradient follows (a short flash on activation, title
 *  changes and repaints); USER paints captions without one of these messages in places not measured on 95 - the
 *  minimize/restore animation, FlashWindowEx (FlashWindow itself is followed here), a caption button pressed and
 *  released (the buttons are left out anyway) - those show 95's solid caption until the next WM_NCPAINT; MDI child
 *  windows (not top-level) and DrawCaptionTempA/W stay solid; at 16 bits per pixel the gradient is truncated to the
 *  screen format (98's way there is not measured); a thread that never creates a window or reads messages through
 *  KernelEx (a MessageBoxIndirectW-only thread) gets no hook.
 */

#include "k95.h"
#include "kexcoresdk.h"
#include <string.h>

extern "C" BOOL k95_spi(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni, BOOL* ret);
extern "C" DWORD WINAPI k95_GetSysColor(int nIndex) __asm__("_k95_GetSysColor@4");

#define GC_SHAPE_WINDOW   1
#define GC_SHAPE_MIN      2
#define GC_SHAPE_TOOL     4
#define GC_SHAPE_DRAW     8

enum { P_ENABLE, P_SHAPES, P_UNIT, P_UNITMAXH, P_UNITTALL, P_COUNT };   /* at most 8 (k95_proc.gc_prm) */
static const char* const prm_name[P_COUNT] = { "Enable", "Shapes", "Unit", "UnitMaxHeight", "UnitTall" };
/* the defaults: see the gradient above */
/* Enable: 1 = gradient captions on by default (98 SE's default, opt-in), 0 = never, anything else (the default 2, no
 * value) = off by default: the effect mask's default (k95_syscolor.c) has SPI_GETGRADIENTCAPTIONS off, so KernelEx
 * programs get Windows 95's solid captions unless the user opts in or a program turns them on with SPI 0x1009 */
static const LONG prm_default[P_COUNT] = { 2, GC_SHAPE_WINDOW | GC_SHAPE_TOOL | GC_SHAPE_DRAW, 16, 18, 2 };

static LONG gc_gen = 1;   /* shared by every process: bumped by k95_gradcap_changed */

static const LONG* gc_params(k95_proc* p)
{
	if (!p->gc_loaded)
	{
		HKEY k;
		int i;
		EnterCriticalSection(&p->cs);
		if (!p->gc_loaded)
		{
			for (i = 0 ; i < P_COUNT ; i++)
				p->gc_prm[i] = prm_default[i];
			if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\KernelEx\\GradientCaptions95", 0, KEY_QUERY_VALUE, &k))
			{
				for (i = 0 ; i < P_COUNT ; i++)
				{
					DWORD type, v, size = sizeof(v);
					if (!RegQueryValueExA(k, prm_name[i], NULL, &type, (BYTE*) &v, &size) && type == REG_DWORD
							&& size == 4)
						p->gc_prm[i] = (LONG) v;
				}
				RegCloseKey(k);
			}
			p->gc_loaded = TRUE;
		}
		LeaveCriticalSection(&p->cs);
	}
	return p->gc_prm;
}

/* k95_syscolor.c: whether the effect mask's default has gradient captions on (only with Enable = 1, the opt-in) */
extern "C" BOOL k95_gradcap_default_on(void)
{
	k95_proc* p = k95_get_proc();
	return p && gc_params(p)[P_ENABLE] == 1;
}

static BOOL gc_spi_on(void)
{
	DWORD v = 0;
	BOOL ret = FALSE;
	return k95_spi(0x1008 /* SPI_GETGRADIENTCAPTIONS */, 0, &v, 0, &ret) && ret && v;
}

static int gc_bpp(HDC dc)
{
	return GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES);
}

/* the caption colours of columns 0..w-1 as 32-bit DIB pixels (0x00RRGGBB), Windows 98 SE's way (see the top): c0 in
 * [0, xs), c1 in [xe, w), between them the gradient in 2-pixel bands; h is the caption's height */
static void gc_columns(DWORD* out, int w, COLORREF c0, COLORREF c1, int xs, int xe, int h, const LONG* prm)
{
	int len = xe - xs, len2 = len, x0, x, k, a[3], step[3];
	DWORD v0 = 0, v1 = 0;
	LONG unit = h <= prm[P_UNITMAXH] ? prm[P_UNIT] : prm[P_UNITTALL];
	if (len > 0 && unit > 1 && unit <= 4096)
		len2 = (len + unit - 1) / unit * unit;
	x0 = xs - (len2 - len) / 2;
	for (k = 0 ; k < 3 ; k++)   /* COLORREF: R, G, B from the low byte up */
	{
		int b = (c1 >> (8 * k)) & 0xFF;
		a[k] = (c0 >> (8 * k)) & 0xFF;
		step[k] = len2 > 0 ? (b - a[k]) * 256 / len2 : 0;   /* truncated toward zero */
		v0 |= (DWORD) a[k] << (16 - 8 * k);
		v1 |= (DWORD) b << (16 - 8 * k);
	}
	for (x = 0 ; x < w ; x++)
	{
		DWORD v = 0;
		int n;
		if (x < xs || len <= 0)
		{
			out[x] = x < xs ? v0 : v1;
			continue;
		}
		if (x >= xe)
		{
			out[x] = v1;
			continue;
		}
		n = (x - x0) / 2 * 2;   /* x >= xs >= x0 */
		for (k = 0 ; k < 3 ; k++)
		{
			int t = n * step[k], c;
			c = a[k] + (t >= 0 ? t / 256 : -((-t + 255) / 256));   /* floor */
			if (c < 0)
				c = 0;
			else if (c > 255)
				c = 255;
			v |= (DWORD) c << (16 - 8 * k);
		}
		out[x] = v;
	}
}

static int gc_shape(LONG st, LONG ex)
{
	if (st & WS_MINIMIZE)
		return GC_SHAPE_MIN;
	if (ex & WS_EX_TOOLWINDOW)
		return GC_SHAPE_TOOL;
	return GC_SHAPE_WINDOW;
}

/* frame thickness as Windows 95 draws it (as k95_user32.c's GetTitleBarInfo) */
static void gc_frame(LONG st, LONG ex, int* cx, int* cy)
{
	*cx = *cy = 0;
	if ((st & WS_THICKFRAME) && !(st & WS_MINIMIZE))
	{
		*cx = GetSystemMetrics(SM_CXFRAME);
		*cy = GetSystemMetrics(SM_CYFRAME);
	}
	else if ((st & WS_DLGFRAME) || (ex & WS_EX_DLGMODALFRAME) || (st & WS_CAPTION) == WS_CAPTION)
	{
		*cx = GetSystemMetrics(SM_CXDLGFRAME);
		*cy = GetSystemMetrics(SM_CYDLGFRAME);
	}
	else if (st & WS_BORDER)
	{
		*cx = GetSystemMetrics(SM_CXBORDER);
		*cy = GetSystemMetrics(SM_CYBORDER);
	}
}

/* the caption buttons in box coordinates (box w wide), Windows 95's layout: close 2 from the right edge, then (2 px
 * apart) maximize or help, minimize next to maximize; each (SM_CXSIZE - 2) x (SM_CYSIZE - 4), 2 below the top
 * (k98grad_off on 95: every caption pixel outside these rectangles in the caption colour, none inside) */
static int gc_buttons(LONG st, LONG ex, int w, RECT* r)
{
	BOOL tool = (ex & WS_EX_TOOLWINDOW) != 0;
	int cx = GetSystemMetrics(tool ? SM_CXSMSIZE : SM_CXSIZE), cy = GetSystemMetrics(tool ? SM_CYSMSIZE : SM_CYSIZE);
	int n = 0, right = w;
	if (!(st & WS_SYSMENU))
		return 0;
	SetRect(&r[n++], right - cx, 2, right - 2, cy - 2);
	if (tool)
		return n;
	right -= cx;
	if (st & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))
	{
		SetRect(&r[n++], right - cx, 2, right - 2, cy - 2);
		right -= cx - 2;
		SetRect(&r[n++], right - cx, 2, right - 2, cy - 2);
	}
	else if (ex & WS_EX_CONTEXTHELP)
		SetRect(&r[n++], right - cx, 2, right - 2, cy - 2);
	return n;
}

/* the two caption brushes as they read back from a bitmap of dc's format into a 32-bit DIB section */
static BOOL gc_refs(HDC dc, DWORD* ref)
{
	HDC m = CreateCompatibleDC(dc), d = CreateCompatibleDC(dc);
	HBITMAP cb = CreateCompatibleBitmap(dc, 2, 1), db = NULL, om = NULL, od = NULL;
	BITMAPINFO bi;
	DWORD* px = NULL;
	BOOL ok = FALSE;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = 2;
	bi.bmiHeader.biHeight = -1;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	if (m && d && cb)
		db = CreateDIBSection(d, &bi, DIB_RGB_COLORS, (void**) &px, NULL, 0);
	if (db)
	{
		RECT a = { 0, 0, 1, 1 }, b = { 1, 0, 2, 1 };
		om = (HBITMAP) SelectObject(m, cb);
		od = (HBITMAP) SelectObject(d, db);
		FillRect(m, &a, GetSysColorBrush(COLOR_ACTIVECAPTION));
		FillRect(m, &b, GetSysColorBrush(COLOR_INACTIVECAPTION));
		BitBlt(d, 0, 0, 2, 1, m, 0, 0, SRCCOPY);
		GdiFlush();
		ref[0] = px[0] & 0xFFFFFF;
		ref[1] = px[1] & 0xFFFFFF;
		ok = TRUE;
		SelectObject(m, om);
		SelectObject(d, od);
	}
	if (db)
		DeleteObject(db);
	if (cb)
		DeleteObject(cb);
	if (d)
		DeleteDC(d);
	if (m)
		DeleteDC(m);
	return ok;
}

/* repaints the caption of hwnd with the gradient; hint: the active state the message gave (-1: none) */
static void gc_paint(HWND hwnd, int hint)
{
	k95_proc* p;
	const LONG* prm;
	LONG st = GetWindowLongA(hwnd, GWL_STYLE), ex;
	RECT wr, btn[4], cr;
	POINT org = { 0, 0 };
	int cx, cy, w, h, x, y, nbtn, shape, act, xs, xe;
	BOOL tool;
	HDC wdc, mdc;
	HBITMAP bmp, old;
	BITMAPINFO bi;
	DWORD *bits = NULL, ref[2], bg;
	DWORD* grad;
	long na = 0, ni = 0;
	COLORREF c0, c1;
	if ((st & WS_CAPTION) != WS_CAPTION || (st & WS_CHILD) || !(st & WS_VISIBLE))
		return;
	if (!(p = k95_peek_proc()))
		return;
	prm = gc_params(p);
	ex = GetWindowLongA(hwnd, GWL_EXSTYLE);
	shape = gc_shape(st, ex);
	if (!prm[P_ENABLE] || !(prm[P_SHAPES] & shape) || !gc_spi_on())
		return;
	GetWindowRect(hwnd, &wr);
	gc_frame(st, ex, &cx, &cy);
	w = wr.right - wr.left - 2 * cx;
	h = GetSystemMetrics((ex & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION) - 1;
	if (w <= 0 || h <= 0 || w > 4096)
		return;
	/* the client area must not reach into the box (a program drawing its own caption there) */
	GetClientRect(hwnd, &cr);
	ClientToScreen(hwnd, &org);
	if (cr.right > 0 && cr.bottom > 0 && org.y < wr.top + cy + h && org.y + cr.bottom > wr.top + cy
			&& org.x < wr.right - cx && org.x + cr.right > wr.left + cx)
		return;
	if (!(wdc = GetWindowDC(hwnd)))
		return;
	if (gc_bpp(wdc) <= 8 || !gc_refs(wdc, ref))
	{
		ReleaseDC(hwnd, wdc);
		return;
	}
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	mdc = CreateCompatibleDC(wdc);
	bmp = mdc ? CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, (void**) &bits, NULL, 0) : NULL;
	grad = (DWORD*) HeapAlloc(GetProcessHeap(), 0, w * sizeof(DWORD));
	if (!bmp || !grad)
		goto out;
	old = (HBITMAP) SelectObject(mdc, bmp);
	BitBlt(mdc, 0, 0, w, h, wdc, cx, cy, SRCCOPY);
	GdiFlush();
	for (x = 0 ; x < w * h ; x++)
	{
		DWORD v = bits[x] & 0xFFFFFF;
		if (v == ref[0])
			na++;
		else if (v == ref[1])
			ni++;
	}
	if (ref[0] == ref[1])
		act = hint >= 0 ? hint : GetActiveWindow() == hwnd;
	else
		act = na >= ni;
	if ((act ? na : ni) * 4 < (long) w * h)
		goto done;   /* not a caption 95 painted */
	bg = ref[act ? 0 : 1];
	c0 = GetSysColor(act ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION) & 0xFFFFFF;
	c1 = k95_GetSysColor(act ? 27 : 28) & 0xFFFFFF;
	if (c0 == c1)
		goto done;
	nbtn = gc_buttons(st, ex, w, btn);
	/* 98 SE's parts (see the top): the icon area, the gradient, under the buttons */
	tool = (ex & WS_EX_TOOLWINDOW) != 0;
	xs = (st & WS_SYSMENU) && !tool ? h : 0;
	if (!(st & WS_SYSMENU))
		xe = w;
	else if (tool)
		xe = w - GetSystemMetrics(SM_CXSMSIZE);
	else if (st & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))
		xe = w - 3 * GetSystemMetrics(SM_CXSIZE);
	else if (ex & WS_EX_CONTEXTHELP)
		xe = w - 2 * GetSystemMetrics(SM_CXSIZE);
	else
		xe = w - GetSystemMetrics(SM_CXSIZE) - 2;
	if (xe < xs)
		xe = xs;
	gc_columns(grad, w, c0, c1, xs, xe, h, prm);
	for (y = 0 ; y < h ; y++)
	{
		DWORD* row = bits + y * w;
		for (x = 0 ; x < w ; x++)
		{
			int b;
			if ((row[x] & 0xFFFFFF) != bg)
				continue;
			for (b = 0 ; b < nbtn ; b++)
				if (x >= btn[b].left && x < btn[b].right && y >= btn[b].top && y < btn[b].bottom)
					break;
			if (b == nbtn)
				row[x] = grad[x];
		}
	}
	GdiFlush();
	BitBlt(wdc, cx, cy, w, h, mdc, 0, 0, SRCCOPY);
done:
	SelectObject(mdc, old);
out:
	if (grad)
		HeapFree(GetProcessHeap(), 0, grad);
	if (bmp)
		DeleteObject(bmp);
	if (mdc)
		DeleteDC(mdc);
	ReleaseDC(hwnd, wdc);
}

static LRESULT CALLBACK gc_hook(int code, WPARAM wp, LPARAM lp)
{
	/* the hook is KernelEx's, not the program's: the caller's last error stays as it was (TlsGetValue sets it to 0
	 * on 95 - k98tlsc - so every SendMessage of a thread with this hook left 0: k98c3d's COMBOBOX WM_GETTEXTLENGTH
	 * lines, where 98 SE, which has no such hook, leaves the last error alone) */
	DWORD e = GetLastError();
	k95_proc* p = k95_peek_proc();
	HHOOK hook = p && p->gc_tls_hook ? (HHOOK) TlsGetValue(p->gc_tls_hook - 1) : NULL;
	if (code == HC_ACTION && lp)
	{
		const CWPRETSTRUCT* c = (const CWPRETSTRUCT*) lp;
		switch (c->message)
		{
		case WM_NCPAINT:
		case WM_SETTEXT:
		case WM_SETICON:
			gc_paint(c->hwnd, -1);
			break;
		case WM_NCACTIVATE:
			gc_paint(c->hwnd, c->wParam ? 1 : 0);
			break;
		}
	}
	SetLastError(e);
	return CallNextHookEx(hook, code, wp, lp);
}

/* the calling thread's hook: installed once while gradient captions are on; when they were off, checked again only
 * after k95_gradcap_changed */
static void gc_thread(void);

/* the caller's last error stays as it was (TlsGetValue sets it to 0 on 95; 98 SE's dialog and message box calls
 * have nothing in front of them) */
extern "C" void k95_gradcap_thread(void)
{
	DWORD e;
	if (!k95_is_win95())
		return;
	e = GetLastError();
	gc_thread();
	SetLastError(e);
}

static void gc_thread(void)
{
	k95_proc* p;
	HDC sdc;
	HHOOK h;
	int bpp;
	if (!(p = k95_get_proc()))
		return;
	if (!p->gc_tls_gen)
	{
		DWORD a, b;
		EnterCriticalSection(&p->cs);
		if (!p->gc_tls_gen)
		{
			a = TlsAlloc();
			b = a != 0xFFFFFFFF ? TlsAlloc() : 0xFFFFFFFF;
			if (b == 0xFFFFFFFF)
			{
				if (a != 0xFFFFFFFF)
					TlsFree(a);
				p->gc_tls_gen = (DWORD) -1;   /* no TLS: never */
			}
			else
			{
				p->gc_tls_hook = a + 1;
				p->gc_tls_gen = b + 1;
			}
		}
		LeaveCriticalSection(&p->cs);
	}
	if (p->gc_tls_gen == (DWORD) -1 || TlsGetValue(p->gc_tls_hook - 1)
			|| (LONG) TlsGetValue(p->gc_tls_gen - 1) == gc_gen)
		return;
	TlsSetValue(p->gc_tls_gen - 1, (LPVOID) gc_gen);
	if (!gc_params(p)[P_ENABLE] || !gc_spi_on())
		return;
	sdc = GetDC(NULL);
	bpp = sdc ? gc_bpp(sdc) : 0;
	if (sdc)
		ReleaseDC(NULL, sdc);
	if (bpp <= 8)
		return;
	h = SetWindowsHookExA(WH_CALLWNDPROCRET, gc_hook, NULL, GetCurrentThreadId());
	if (h)
		TlsSetValue(p->gc_tls_hook - 1, h);
}

static BOOL CALLBACK gc_redraw(HWND hwnd, LPARAM lp)
{
	LONG st = GetWindowLongA(hwnd, GWL_STYLE);
	if ((st & WS_CAPTION) == WS_CAPTION && (st & WS_VISIBLE))
		RedrawWindow(hwnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE);
	return TRUE;
}

/* SPI_SETGRADIENTCAPTIONS or colour 27/28 changed (k95_syscolor.c): threads check again, every caption repaints
 * (95 paints it solid on WM_NCPAINT, the hooks of KernelEx programs paint the gradient over it) */
extern "C" void k95_gradcap_changed(void)
{
	InterlockedIncrement(&gc_gen);
	EnumWindows(gc_redraw, 0);
}

/******************************** DrawCaption(DC_GRADIENT) ********************************/

K95API("USER32", BOOL, DrawCaption, 16, (HWND hwnd, HDC hdc, LPCRECT lprc, UINT uFlags))
{
	k95_proc* p;
	const LONG* prm;
	int w, h, x, y, n, act, xs, bpp;
	DWORD c0dib;
	DWORD type;
	HDC mdc = NULL;
	HBITMAP bt = NULL, bo = NULL, bc = NULL, o1 = NULL;
	DWORD *pt = NULL, *po = NULL, *pc = NULL, *grad = NULL;
	BITMAPINFO bi;
	COLORREF c0, c1;
	RECT r;
	BOOL ret;
	if (!(uFlags & DC_GRADIENT) || (uFlags & 0x0010 /* DC_INBUTTON */) || !lprc || IsBadReadPtr(lprc, sizeof(RECT))
			|| !(p = k95_get_proc()))
		return DrawCaption(hwnd, hdc, lprc, uFlags);
	prm = gc_params(p);
	w = lprc->right - lprc->left;
	h = lprc->bottom - lprc->top;
	type = GetObjectType(hdc);
	act = (uFlags & DC_ACTIVE) != 0;
	c0 = GetSysColor(act ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION) & 0xFFFFFF;
	c1 = k95_GetSysColor(act ? 27 : 28) & 0xFFFFFF;
	/* only a screen or memory DC in MM_TEXT whose pixels can be read back (not a printer: its pixels cannot be read,
	 * and the unpainted ones would be written back black) */
	if (!prm[P_ENABLE] || !(prm[P_SHAPES] & GC_SHAPE_DRAW) || w <= 0 || h <= 0 || w > 4096 || h > 512 || c0 == c1
			|| (type != OBJ_DC && type != OBJ_MEMDC) || GetDeviceCaps(hdc, TECHNOLOGY) != DT_RASDISPLAY
			|| GetMapMode(hdc) != MM_TEXT || !gc_spi_on())
		return DrawCaption(hwnd, hdc, lprc, uFlags);
	bpp = gc_bpp(hdc);
	if (type == OBJ_MEMDC)
	{
		BITMAP bm;
		HGDIOBJ cur = GetCurrentObject(hdc, OBJ_BITMAP);
		if (cur && GetObjectA(cur, sizeof(bm), &bm))
			bpp = bm.bmBitsPixel * bm.bmPlanes;
	}
	if (bpp <= 8)
		return DrawCaption(hwnd, hdc, lprc, uFlags);
	/* 95's DrawCaption on the target itself, first: the target gets exactly what 95's DrawCaption gives it (k98capt
	 * [drawa] 000d on 95 = 98 SE's 002d apart from the gradient, alpha bytes included); the gradient then goes, run
	 * by run, only into the pixels it painted in the caption colour (found from the two drawings over the 00 and ff
	 * fills), keeping each pixel's top byte (below), and every other pixel stays exactly as 95 wrote it. 95's
	 * DrawCaption ignores DC_GRADIENT (k98capt, u95c: the same pixels with and without it); left out all the same.
	 * When anything below fails, the solid caption stays: 95's own */
	ret = DrawCaption(hwnd, hdc, lprc, uFlags & ~DC_GRADIENT);
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	mdc = CreateCompatibleDC(hdc);
	grad = (DWORD*) HeapAlloc(GetProcessHeap(), 0, w * sizeof(DWORD));
	if (mdc && grad)
	{
		bt = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, (void**) &pt, NULL, 0);   /* the gradient */
		bo = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, (void**) &po, NULL, 0);   /* 95's caption over 00 */
		bc = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, (void**) &pc, NULL, 0);   /* 95's caption over ff */
	}
	if (!bt || !bo || !bc)
	{
		if (grad) HeapFree(GetProcessHeap(), 0, grad);
		if (bt) DeleteObject(bt);
		if (bo) DeleteObject(bo);
		if (bc) DeleteObject(bc);
		if (mdc) DeleteDC(mdc);
		return ret;
	}
	n = w * h;
	SetRect(&r, 0, 0, w, h);
	/* the target's pixels must be readable (checked as before: not a printer or other device without them) */
	o1 = (HBITMAP) SelectObject(mdc, bt);
	if (!BitBlt(mdc, 0, 0, w, h, hdc, lprc->left, lprc->top, SRCCOPY))
	{
		SelectObject(mdc, o1);
		HeapFree(GetProcessHeap(), 0, grad);
		DeleteObject(bt);
		DeleteObject(bo);
		DeleteObject(bc);
		DeleteDC(mdc);
		return ret;
	}
	SelectObject(mdc, bo);
	memset(po, 0x00, n * 4);
	GdiFlush();
	DrawCaption(hwnd, mdc, &r, uFlags & ~DC_GRADIENT);
	SelectObject(mdc, bc);
	memset(pc, 0xFF, n * 4);
	GdiFlush();
	DrawCaption(hwnd, mdc, &r, uFlags & ~DC_GRADIENT);
	GdiFlush();
	/* 98 SE: the icon area is the rectangle's height wide (with or without DC_ICON), none with DC_SMALLCAP; the
	 * gradient runs to the right edge */
	xs = (uFlags & DC_SMALLCAP) ? 0 : h;
	gc_columns(grad, w, c0, c1, xs, w, h, prm);
	c0dib = (c0 & 0xFF) << 16 | (c0 & 0xFF00) | (c0 >> 16 & 0xFF);
	/* the gradient keeps the target's top byte (bt holds the target's pixels, read back above): 95's DrawCaption
	 * DC_ICON leaves the icon's last colour byte in the top byte of the pixel right of the icon (column 17 at
	 * height 18; its RGB is the caption colour), and 98 SE keeps it there with DC_GRADIENT -
	 * k98capt [drawa] 002d rows 3-14 alpha 50/40/20 there on 98 (s98j) and 00 on 95 (u95j) when the run of
	 * caption-colour pixels from column 17 on was written back with the gradient's 00. The [drawb] cases (95's own
	 * DrawCaption 000d, BitBlt runs from column 18) all keep it, so only this copy wrote it. On targets without a
	 * top byte (not 32 bits per pixel) the byte read back is not written anywhere */
	SelectObject(mdc, bt);
	for (x = 0 ; x < n ; x++)
		pt[x] = grad[x % w] | (pt[x] & 0xFF000000);
	GdiFlush();
	for (y = 0 ; y < h ; y++)
	{
		const DWORD* ro = po + y * w;
		const DWORD* rc = pc + y * w;
		for (x = 0 ; x < w ; )
		{
			int e;
			/* painted by DrawCaption (the same over both fills) in the caption colour */
			if (ro[x] != rc[x] || (ro[x] & 0xFFFFFF) != c0dib)
			{
				x++;
				continue;
			}
			for (e = x + 1 ; e < w && ro[e] == rc[e] && (ro[e] & 0xFFFFFF) == c0dib ; e++)
				;
			BitBlt(hdc, lprc->left + x, lprc->top + y, e - x, 1, mdc, x, y, SRCCOPY);
			x = e;
		}
	}
	SelectObject(mdc, o1);
	HeapFree(GetProcessHeap(), 0, grad);
	DeleteObject(bt);
	DeleteObject(bo);
	DeleteObject(bc);
	DeleteDC(mdc);
	return ret;
}

/******************************** where a thread gets its hook ********************************/

K95API("USER32", INT_PTR, DialogBoxParamA, 20, (HINSTANCE hInstance, LPCSTR lpTemplateName, HWND hWndParent,
	DLGPROC lpDialogFunc, LPARAM dwInitParam))
{
	k95_gradcap_thread();
	return DialogBoxParamA(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam);
}

K95API("USER32", INT_PTR, DialogBoxIndirectParamA, 20, (HINSTANCE hInstance, LPCDLGTEMPLATEA hDialogTemplate,
	HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam))
{
	k95_gradcap_thread();
	return DialogBoxIndirectParamA(hInstance, hDialogTemplate, hWndParent, lpDialogFunc, dwInitParam);
}

K95API("USER32", HWND, CreateDialogParamA, 20, (HINSTANCE hInstance, LPCSTR lpTemplateName, HWND hWndParent,
	DLGPROC lpDialogFunc, LPARAM dwInitParam))
{
	k95_gradcap_thread();
	return CreateDialogParamA(hInstance, lpTemplateName, hWndParent, lpDialogFunc, dwInitParam);
}

K95API("USER32", HWND, CreateDialogIndirectParamA, 20, (HINSTANCE hInstance, LPCDLGTEMPLATEA lpTemplate,
	HWND hWndParent, DLGPROC lpDialogFunc, LPARAM dwInitParam))
{
	k95_gradcap_thread();
	return CreateDialogIndirectParamA(hInstance, lpTemplate, hWndParent, lpDialogFunc, dwInitParam);
}

K95API("USER32", int, MessageBoxA, 16, (HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType))
{
	k95_gradcap_thread();
	return MessageBoxA(hWnd, lpText, lpCaption, uType);
}

K95API("USER32", int, MessageBoxExA, 20, (HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType, WORD wLanguageId))
{
	k95_gradcap_thread();
	return MessageBoxExA(hWnd, lpText, lpCaption, uType, wLanguageId);
}

K95API("USER32", int, MessageBoxIndirectA, 4, (const MSGBOXPARAMSA* lpmbp))
{
	k95_gradcap_thread();
	return MessageBoxIndirectA(lpmbp);
}

/* FlashWindow: the caption is painted over afterwards (95's sends WM_NCACTIVATE, k98grad [flash]). 95 answers an
 * active caption before the call with 0x40 (u95d k98grad [flash] 0: ret 64), 98 SE with 1 (TRUE): 1 here */
K95API("USER32", BOOL, FlashWindow, 8, (HWND hWnd, BOOL bInvert))
{
	BOOL r;
	k95_gradcap_thread();
	r = FlashWindow(hWnd, bInvert);
	if (GetWindowThreadProcessId(hWnd, NULL) == GetCurrentThreadId())
		gc_paint(hWnd, -1);
	return r ? TRUE : FALSE;
}
