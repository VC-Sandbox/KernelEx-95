/*
 *  k98grad - Windows 98's gradient title bars, pixel by pixel (GPL v2). Inventory item GRADCAP.
 *  Windows 98 paints the caption of a window from COLOR_(IN)ACTIVECAPTION to COLOR_GRADIENT(IN)ACTIVECAPTION when
 *  SPI_GETGRADIENTCAPTIONS is on; Windows 95 paints it solid. KernelEx-95 paints the gradient over 95's caption for
 *  the windows of programs it runs (apilibs/kexbases/k95/k95_gradcap.c) with a formula fitted to k98capt's three
 *  pixels; this probe records the whole caption so the formula can be made exact. Run on 98 SE (KernelEx off: the
 *  reference) and on 95 with KernelEx, and diff.
 *    [info]     version, colour depth, the metrics the layout depends on, SPI_GETGRADIENTCAPTIONS, colours 2/3/9/19/27/28
 *    [pair]     a colour pair set with SetSysColors(2, 3, 27, 28) (restored at the end): def = the machine's own,
 *               bw = active 000000->ffffff and inactive ffffff->000000 (every pixel a new value: start, end and
 *               rounding show exactly), mix = channels running both ways
 *    [win]      one caption: shape, window width, active/inactive (drawn by sending WM_NCACTIVATE), window rect,
 *               frame, the caption box read (inside the frame, SM_CY(SM)CAPTION rows: the last one is the line below
 *               the caption). Followed by
 *    [row]      row 0 of the box, run-length coded: rrggbb or rrggbb*n, left to right
 *    [rowd]     each other row: "=" when it equals row 0, else the differing pixels as x:run-length (text, icon,
 *               buttons, the line below)
 *    [dc]       DrawCaption into a 32-bit DIB section, rectangle at x offset ox inside the bitmap; drawn twice over
 *               77/5a fills, "untouched" lists the x ranges of row h/2 DrawCaption did not paint; [row]/[rowd] as above
 *    [flash]    FlashWindow(TRUE) twice: WM_NCACTIVATE/WM_NCPAINT the window got, caption pixel at x 1/2 and 3/4
 *    [settext]  SetWindowText: the same, and whether row 0 changed
 *    [dc] bwx   (round 5, after every older line) DrawCaption with the bw pair at other heights: DC_ICON|DC_TEXT at
 *               12-40 rows (98 rounds the gradient's length up to 16 at heights 15 and 18, not at 30), DC_SMALLCAP at
 *               12-30 rows, DC_SMALLCAP|DC_ICON at 15 and 18 rows (where the gradient starts); then [pair] restored2
 *  Shapes: ovl (WS_OVERLAPPEDWINDOW: icon, 3 buttons), ovl0 (the same, empty title: every row without text), close
 *  (caption, system menu, sizing frame: icon and the close button), capt (caption only: no icon, no buttons), dlg
 *  (WS_EX_DLGMODALFRAME + system menu), help (dlg + WS_EX_CONTEXTHELP), minbox (minimize box only), tool
 *  (WS_EX_TOOLWINDOW overlapped: small caption, close), toolc (tool window, caption only), max (ovl maximized).
 *    k98grad > k98grad.log
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98grad.exe k98grad.c -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifndef DC_GRADIENT
#define DC_GRADIENT 0x0020
#endif
#ifndef SPI_GETGRADIENTCAPTIONS
#define SPI_GETGRADIENTCAPTIONS 0x1008
#endif
#ifndef WS_EX_TOOLWINDOW
#define WS_EX_TOOLWINDOW 0x80
#endif

static LONG g_ncact, g_ncpaint;

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_NCACTIVATE)
		g_ncact++;
	else if (m == WM_NCPAINT)
		g_ncpaint++;
	return DefWindowProcA(h, m, w, l);
}

static void pump(int rounds)
{
	MSG msg;
	int i;
	for (i = 0; i < rounds; i++)
	{
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
			DispatchMessageA(&msg);
		Sleep(20);
	}
}

/* run-length code of n pixels */
static void rle(const DWORD* p, int n)
{
	int i = 0;
	while (i < n)
	{
		DWORD c = p[i] & 0xFFFFFF;
		int k = 1;
		while (i + k < n && (p[i + k] & 0xFFFFFF) == c)
			k++;
		if (k > 1)
			printf(" %06lx*%d", c, k);
		else
			printf(" %06lx", c);
		i += k;
	}
}

/* rows of a box (w x h, stride in pixels): row 0 in full, the others as differences from row 0 */
static void rows(const DWORD* bits, int stride, int w, int h)
{
	int y, x;
	printf("[row] 0:");
	rle(bits, w);
	printf("\n");
	for (y = 1; y < h; y++)
	{
		const DWORD* r = bits + y * stride;
		int same = 1;
		for (x = 0; x < w; x++)
			if ((r[x] ^ bits[x]) & 0xFFFFFF)
			{
				same = 0;
				break;
			}
		printf("[rowd] %d:", y);
		if (same)
		{
			printf(" =\n");
			continue;
		}
		x = 0;
		while (x < w)
		{
			int e;
			if (!((r[x] ^ bits[x]) & 0xFFFFFF))
			{
				x++;
				continue;
			}
			e = x;
			while (e < w && ((r[e] ^ bits[e]) & 0xFFFFFF))
				e++;
			printf(" %d:", x);
			rle(r + x, e - x);
			x = e;
		}
		printf("\n");
	}
}

typedef struct { const char* name; DWORD style, ex; int max; const char* title; } shape;

static const shape shapes[] = {
	{ "ovl", WS_OVERLAPPEDWINDOW, 0, 0, "k98grad Wg" },
	{ "ovl0", WS_OVERLAPPEDWINDOW, 0, 0, "" },
	{ "close", WS_CAPTION | WS_SYSMENU | WS_THICKFRAME, 0, 0, "k98grad Wg" },
	{ "capt", WS_CAPTION | WS_THICKFRAME, 0, 0, "k98grad Wg" },
	{ "dlg", WS_CAPTION | WS_SYSMENU, WS_EX_DLGMODALFRAME, 0, "k98grad Wg" },
	{ "help", WS_CAPTION | WS_SYSMENU, WS_EX_DLGMODALFRAME | WS_EX_CONTEXTHELP, 0, "k98grad Wg" },
	{ "minbox", WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX, 0, 0, "k98grad Wg" },
	{ "tool", WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW, 0, "k98grad Wg" },
	{ "toolc", WS_CAPTION | WS_THICKFRAME, WS_EX_TOOLWINDOW, 0, "k98grad Wg" },
	{ "max", WS_OVERLAPPEDWINDOW, 0, 1, "k98grad Wg" },
};

static void frame_size(HWND hwnd, int* cx, int* cy)
{
	LONG st = GetWindowLongA(hwnd, GWL_STYLE), ex = GetWindowLongA(hwnd, GWL_EXSTYLE);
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

/* reads the caption box of hwnd from the screen into a new DIB section; *pw, *ph its size */
static DWORD* grab(HWND hwnd, HBITMAP* pbmp, HDC* pdc, int* pw, int* ph, int* pcx, int* pcy)
{
	RECT wr;
	int cx, cy, w, h;
	HDC wdc, dc;
	HBITMAP bmp;
	BITMAPINFO bi;
	DWORD* bits = NULL;
	GetWindowRect(hwnd, &wr);
	frame_size(hwnd, &cx, &cy);
	w = wr.right - wr.left - 2 * cx;
	h = GetSystemMetrics((GetWindowLongA(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION);
	if (w <= 0 || h <= 0)
		return NULL;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	wdc = GetWindowDC(hwnd);
	dc = CreateCompatibleDC(wdc);
	bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**) &bits, NULL, 0);
	if (!bmp)
	{
		DeleteDC(dc);
		ReleaseDC(hwnd, wdc);
		return NULL;
	}
	SelectObject(dc, bmp);
	BitBlt(dc, 0, 0, w, h, wdc, cx, cy, SRCCOPY);
	GdiFlush();
	ReleaseDC(hwnd, wdc);
	*pbmp = bmp;
	*pdc = dc;
	*pw = w;
	*ph = h;
	*pcx = cx;
	*pcy = cy;
	return bits;
}

static void ungrab(HBITMAP bmp, HDC dc)
{
	DeleteDC(dc);
	DeleteObject(bmp);
}

static HWND make(const shape* s, int width)
{
	HWND hwnd = CreateWindowExA(s->ex, "K98Grad", s->title, s->style, 8, 40, width, 120, NULL, NULL,
		GetModuleHandleA(NULL), NULL);
	if (!hwnd)
		return NULL;
	if (s->max)
		ShowWindow(hwnd, SW_SHOWMAXIMIZED);
	SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
	UpdateWindow(hwnd);
	pump(8);
	return hwnd;
}

static void one_window(const char* pair, const shape* s, int width)
{
	int act;
	HWND hwnd = make(s, width);
	if (!hwnd)
	{
		printf("[win] %s %s %d: CreateWindowEx failed %lu\n", pair, s->name, width, GetLastError());
		return;
	}
	for (act = 1; act >= 0; act--)
	{
		RECT wr;
		HBITMAP bmp;
		HDC dc;
		DWORD* bits;
		int w, h, cx, cy;
		SendMessageA(hwnd, WM_NCACTIVATE, act, 0);
		pump(3);
		GetWindowRect(hwnd, &wr);
		bits = grab(hwnd, &bmp, &dc, &w, &h, &cx, &cy);
		if (!bits)
		{
			printf("[win] %s %s %d %s: no capture\n", pair, s->name, width, act ? "active" : "inactive");
			continue;
		}
		printf("[win] %s %s %d %s: rect %ld,%ld-%ld,%ld frame %d,%d box %dx%d\n", pair, s->name, width,
			act ? "active" : "inactive", wr.left, wr.top, wr.right, wr.bottom, cx, cy, w, h);
		rows(bits, w, w, h);
		ungrab(bmp, dc);
	}
	DestroyWindow(hwnd);
	pump(2);
}

/* DrawCaption into a DIB section: the rectangle at ox,0 of size w x h inside a bitmap (w + 2*ox + 8) wide */
static void one_dc(const char* pair, HWND hwnd, UINT flags, int w, int h, int ox)
{
	BITMAPINFO bi;
	DWORD *bits, *copy;
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bmp;
	int bw = w + 2 * ox + 8, x, n = bw * h, y = h / 2;
	BOOL ret;
	RECT r;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = bw;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**) &bits, NULL, 0);
	copy = (DWORD*) HeapAlloc(GetProcessHeap(), 0, n * 4);
	if (!bmp || !copy)
	{
		printf("[dc] %s no DIB section\n", pair);
		if (bmp)
			DeleteObject(bmp);
		DeleteDC(dc);
		return;
	}
	SelectObject(dc, bmp);
	SetRect(&r, ox, 0, ox + w, h);
	memset(bits, 0x5A, n * 4);
	GdiFlush();
	DrawCaption(hwnd, dc, &r, flags);
	GdiFlush();
	memcpy(copy, bits, n * 4);
	memset(bits, 0x77, n * 4);
	GdiFlush();
	ret = DrawCaption(hwnd, dc, &r, flags);
	GdiFlush();
	printf("[dc] %s flags %04x w %d h %d ox %d ret %d untouched:", pair, flags, w, h, ox, ret);
	x = 0;
	while (x < bw)
	{
		int e;
		if (bits[y * bw + x] != copy[y * bw + x])
		{
			e = x;
			while (e < bw && bits[y * bw + e] != copy[y * bw + e])
				e++;
			printf(" %d-%d", x, e - 1);
			x = e;
		}
		else
			x++;
	}
	printf("\n");
	rows(bits, bw, bw, h);
	HeapFree(GetProcessHeap(), 0, copy);
	DeleteObject(bmp);
	DeleteDC(dc);
}

static DWORD mid_pixel(HWND hwnd, int num, int den)
{
	HBITMAP bmp;
	HDC dc;
	int w, h, cx, cy;
	DWORD v;
	DWORD* bits = grab(hwnd, &bmp, &dc, &w, &h, &cx, &cy);
	if (!bits)
		return 0xFFFFFFFF;
	v = bits[(h / 2) * w + w * num / den] & 0xFFFFFF;
	ungrab(bmp, dc);
	return v;
}

static DWORD row0_crc(HWND hwnd)
{
	HBITMAP bmp;
	HDC dc;
	int w, h, cx, cy, x;
	DWORD c = 0;
	DWORD* bits = grab(hwnd, &bmp, &dc, &w, &h, &cx, &cy);
	if (!bits)
		return 0;
	for (x = 0; x < w; x++)
		c = c * 31 + (bits[x] & 0xFFFFFF);
	ungrab(bmp, dc);
	return c;
}

static void flash_settext(void)
{
	HWND hwnd = make(&shapes[0], 400);
	int i;
	DWORD before;
	if (!hwnd)
		return;
	SendMessageA(hwnd, WM_NCACTIVATE, TRUE, 0);
	pump(3);
	for (i = 0; i < 2; i++)
	{
		BOOL r;
		g_ncact = g_ncpaint = 0;
		r = FlashWindow(hwnd, TRUE);
		printf("[flash] %d ret %d ncactivate %ld ncpaint %ld pixel 1/2 %06lx 3/4 %06lx\n", i, r, g_ncact, g_ncpaint,
			mid_pixel(hwnd, 1, 2), mid_pixel(hwnd, 3, 4));
		pump(3);
	}
	SendMessageA(hwnd, WM_NCACTIVATE, TRUE, 0);
	pump(3);
	before = row0_crc(hwnd);
	g_ncact = g_ncpaint = 0;
	SetWindowTextA(hwnd, "k98grad other title");
	printf("[settext] ncactivate %ld ncpaint %ld row 0 %s pixel 1/2 %06lx 3/4 %06lx\n", g_ncact, g_ncpaint,
		row0_crc(hwnd) == before ? "same" : "changed", mid_pixel(hwnd, 1, 2), mid_pixel(hwnd, 3, 4));
	DestroyWindow(hwnd);
	pump(2);
}

static const int idx[4] = { COLOR_ACTIVECAPTION, COLOR_INACTIVECAPTION, 27, 28 };

static void set_pair(const COLORREF* c)
{
	SetSysColors(4, idx, c);
	pump(10);
}

/* round 5: DrawCaption heights (see the top); hwnd: the K98Grad window to draw for */
static void dc_heights(HWND hwnd)
{
	static const int hn[] = { 12, 14, 16, 17, 19, 20, 22, 24, 26, 28, 29, 31, 32, 36, 40 };
	static const int hs[] = { 12, 14, 18, 22, 30 };
	int i;
	for (i = 0; i < (int) (sizeof(hn) / sizeof(hn[0])); i++)
	{
		one_dc("bwx", hwnd, DC_ACTIVE | DC_TEXT | DC_ICON | DC_GRADIENT, 200, hn[i], 0);
		fflush(stdout);
	}
	for (i = 0; i < (int) (sizeof(hs) / sizeof(hs[0])); i++)
	{
		one_dc("bwx", hwnd, DC_ACTIVE | DC_SMALLCAP | DC_TEXT | DC_GRADIENT, 200, hs[i], 0);
		fflush(stdout);
	}
	one_dc("bwx", hwnd, DC_ACTIVE | DC_SMALLCAP | DC_TEXT | DC_ICON | DC_GRADIENT, 200, 15, 0);
	one_dc("bwx", hwnd, DC_ACTIVE | DC_SMALLCAP | DC_TEXT | DC_ICON | DC_GRADIENT, 200, 18, 0);
	fflush(stdout);
}

int main(void)
{
	static const int widths[] = { 100, 250, 400, 640 };
	static const UINT dcflags[] = { DC_ACTIVE | DC_TEXT | DC_GRADIENT, DC_ACTIVE | DC_TEXT | DC_ICON | DC_GRADIENT,
		DC_ACTIVE | DC_SMALLCAP | DC_TEXT | DC_GRADIENT, DC_TEXT | DC_ICON | DC_GRADIENT,
		DC_ACTIVE | DC_ICON | DC_GRADIENT, DC_ACTIVE | DC_TEXT | DC_ICON };
	static const int dcw[] = { 60, 200, 333, 640 };
	COLORREF saved[4], bw[4] = { RGB(0, 0, 0), RGB(255, 255, 255), RGB(255, 255, 255), RGB(0, 0, 0) },
		mix[4] = { RGB(200, 40, 0), RGB(255, 128, 64), RGB(10, 240, 90), RGB(0, 64, 255) };
	struct { const char* name; const COLORREF* c; } pairs[3];
	WNDCLASSA wc;
	HDC sdc = GetDC(NULL);
	DWORD g = 0xDEADBEEF;
	int p, i, j, k;
	HWND dcw_hwnd;
	printf("k98grad version %08lx bpp %d\n", GetVersion(), GetDeviceCaps(sdc, BITSPIXEL) * GetDeviceCaps(sdc, PLANES));
	ReleaseDC(NULL, sdc);
	SystemParametersInfoA(SPI_GETGRADIENTCAPTIONS, 0, &g, 0);
	printf("[info] SM_CXSIZE %d SM_CYSIZE %d SM_CYCAPTION %d SM_CXSMSIZE %d SM_CYSMSIZE %d SM_CYSMCAPTION %d "
		"SM_CXSMICON %d SM_CXFRAME %d SM_CXDLGFRAME %d SM_CXEDGE %d gradient %lx\n", GetSystemMetrics(SM_CXSIZE),
		GetSystemMetrics(SM_CYSIZE), GetSystemMetrics(SM_CYCAPTION), GetSystemMetrics(SM_CXSMSIZE),
		GetSystemMetrics(SM_CYSMSIZE), GetSystemMetrics(SM_CYSMCAPTION), GetSystemMetrics(SM_CXSMICON),
		GetSystemMetrics(SM_CXFRAME), GetSystemMetrics(SM_CXDLGFRAME), GetSystemMetrics(SM_CXEDGE), g);
	printf("[info] colours 2 %06lx 3 %06lx 9 %06lx 19 %06lx 27 %06lx 28 %06lx\n", GetSysColor(2), GetSysColor(3),
		GetSysColor(9), GetSysColor(19), GetSysColor(27), GetSysColor(28));
	for (i = 0; i < 4; i++)
		saved[i] = GetSysColor(idx[i]);
	pairs[0].name = "def";
	pairs[0].c = saved;
	pairs[1].name = "bw";
	pairs[1].c = bw;
	pairs[2].name = "mix";
	pairs[2].c = mix;
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = wp;
	wc.hInstance = GetModuleHandleA(NULL);
	wc.hIcon = LoadIconA(NULL, (LPCSTR) IDI_APPLICATION);
	wc.hCursor = LoadCursorA(NULL, (LPCSTR) IDC_ARROW);
	wc.hbrBackground = (HBRUSH) (COLOR_WINDOW + 1);
	wc.lpszClassName = "K98Grad";
	RegisterClassA(&wc);
	for (p = 0; p < 3; p++)
	{
		set_pair(pairs[p].c);
		printf("[pair] %s: 2 %06lx 3 %06lx 27 %06lx 28 %06lx\n", pairs[p].name, GetSysColor(2), GetSysColor(3),
			GetSysColor(27), GetSysColor(28));
		fflush(stdout);
		/* the overlapped window at every width */
		for (i = 0; i < 4; i++)
		{
			one_window(pairs[p].name, &shapes[0], widths[i]);
			fflush(stdout);
		}
		/* the other shapes at 400 (not for mix) */
		if (p < 2)
			for (j = 1; j < (int) (sizeof(shapes) / sizeof(shapes[0])); j++)
			{
				one_window(pairs[p].name, &shapes[j], 400);
				fflush(stdout);
			}
		/* DrawCaption (not for mix) */
		if (p < 2)
		{
			dcw_hwnd = CreateWindowExA(0, "K98Grad", "k98grad Wg", WS_OVERLAPPEDWINDOW, 8, 40, 400, 120, NULL, NULL,
				wc.hInstance, NULL);
			for (j = 0; j < (int) (sizeof(dcflags) / sizeof(dcflags[0])); j++)
				for (i = 0; i < 4; i++)
					for (k = 0; k < 2; k++)
					{
						int h = GetSystemMetrics((dcflags[j] & DC_SMALLCAP) ? SM_CYSMCAPTION : SM_CYCAPTION) - 1;
						if (k && (dcw[i] == 60 || dcw[i] == 640))
							continue;   /* offset 7 only at 200 and 333 */
						one_dc(pairs[p].name, dcw_hwnd, dcflags[j], dcw[i], h, k ? 7 : 0);
						fflush(stdout);
					}
			one_dc(pairs[p].name, dcw_hwnd, DC_ACTIVE | DC_TEXT | DC_ICON | DC_GRADIENT, 200, 30, 0);
			DestroyWindow(dcw_hwnd);
		}
	}
	set_pair(saved);
	printf("[pair] restored: %s\n", GetSysColor(2) == saved[0] && GetSysColor(3) == saved[1] && GetSysColor(27) ==
		saved[2] && GetSysColor(28) == saved[3] ? "yes" : "no");
	flash_settext();
	/* round 5 (new lines only, after every older one) */
	set_pair(bw);
	dcw_hwnd = CreateWindowExA(0, "K98Grad", "k98grad Wg", WS_OVERLAPPEDWINDOW, 8, 40, 400, 120, NULL, NULL,
		wc.hInstance, NULL);
	dc_heights(dcw_hwnd);
	DestroyWindow(dcw_hwnd);
	set_pair(saved);
	printf("[pair] restored2: %s\n", GetSysColor(2) == saved[0] && GetSysColor(3) == saved[1] && GetSysColor(27) ==
		saved[2] && GetSysColor(28) == saved[3] ? "yes" : "no");
	printf("done\n");
	return 0;
}
