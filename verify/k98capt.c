/*
 *  k98capt - Windows 98's system colours 26-28, user interface effect settings and caption drawing (GPL v2).
 *  Inventory item GRADCAP. Windows 98 added COLOR_HOTLIGHT (26), COLOR_GRADIENTACTIVECAPTION (27),
 *  COLOR_GRADIENTINACTIVECAPTION (28), the SPI_GET/SET pairs 0x1000-0x100F and 0x2000-0x2003, and gradient title
 *  bars (DrawCaption DC_GRADIENT). KernelEx-95 answers the colours and settings for its programs
 *  (apilibs/kexbases/k95/k95_syscolor.c); 95's own drawing of title bars stays solid. Run on 98 SE and on 95 with
 *  KernelEx and diff:
 *    [reg]      the registry values the answers come from (informational: they differ between machines)
 *    [color]    GetSysColor(0..31) and the colour of GetSysColorBrush(0..31)
 *    [spi]      every SPI_GET in 0x1000-0x101F and 0x2000-0x2005: result, last error, value; NULL pvParam
 *    [spiset]   SET then GET of gradient captions, menu animation and the foreground lock timeout (restored after)
 *    [setsys]   SetSysColors(27) and (26, 5) then GetSysColor (restored after)
 *    [draw]     DrawCaption into a 32-bit DIB with DC_ACTIVE/DC_TEXT/DC_ICON/DC_SMALLCAP/DC_GRADIENT combinations:
 *               checksum, first/middle/last pixel of the middle row. 95's DrawCaption ignores DC_GRADIENT - these
 *               lines are expected to differ (documented in WIN95.md, not closed); they record 98's exact pixels.
 *    [drawa]    (round 6, after every older line) DrawCaption flags 000d and 002d again (200x18, 0x77 fill): checksum
 *               of the RGB bytes only, then per row of the first 24 columns the alpha bytes and the RGB pixels
 *               (run-length), the alpha of every row and the RGB of every row (run-length, whole width) - settles
 *               where [draw] 002d's checksum differs when left/middle/right are equal
 *    [drawb]    (round 8b, after every older line) the alpha of the icon's last column in 95's own DrawCaption 000d
 *               alone, after DrawCaption into another DIB over 00/ff fills (with and without the icon), and after
 *               BitBlt row runs beginning next to it
 *    [title]    the probe's own active title bar: left, middle and right pixel (gradient on 98, solid on 95)
 *  The colour depth is printed first: 98 draws no gradient at 256 colours or fewer.
 *    k98capt > k98capt.log
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98capt.exe k98capt.c -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifndef DC_GRADIENT
#define DC_GRADIENT 0x0020
#endif
#ifndef DC_INBUTTON
#define DC_INBUTTON 0x0010
#endif

static DWORD crc32(const BYTE* p, DWORD n)
{
	DWORD c = 0xFFFFFFFF, i, k;
	for (i = 0; i < n; i++)
	{
		c ^= p[i];
		for (k = 0; k < 8; k++)
			c = (c >> 1) ^ (0xEDB88320 & (0 - (c & 1)));
	}
	return ~c;
}

static void reg_values(void)
{
	static const char* const names[] = { "HotTrackingColor", "GradientActiveTitle", "GradientInactiveTitle",
		"ActiveTitle", "InactiveTitle" };
	static const char* const dnames[] = { "UserPreferencemask", "ForegroundLockTimeout", "ActiveWndTrkTimeout" };
	HKEY k;
	int i;
	if (!RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Colors", 0, KEY_QUERY_VALUE, &k))
	{
		for (i = 0; i < 5; i++)
		{
			char b[64];
			DWORD t = 0, n = sizeof(b) - 1;
			LONG r = RegQueryValueExA(k, names[i], NULL, &t, (BYTE*) b, &n);
			if (r)
				printf("[reg] Colors %s: missing (%ld)\n", names[i], r);
			else
			{
				b[n < sizeof(b) ? n : sizeof(b) - 1] = 0;
				printf("[reg] Colors %s: type %lu \"%s\"\n", names[i], t, b);
			}
		}
		RegCloseKey(k);
	}
	else
		printf("[reg] Colors key missing\n");
	if (!RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Desktop", 0, KEY_QUERY_VALUE, &k))
	{
		for (i = 0; i < 3; i++)
		{
			BYTE b[16];
			DWORD t = 0, n = sizeof(b), j;
			LONG r = RegQueryValueExA(k, dnames[i], NULL, &t, b, &n);
			if (r)
				printf("[reg] Desktop %s: missing (%ld)\n", dnames[i], r);
			else
			{
				printf("[reg] Desktop %s: type %lu len %lu:", dnames[i], t, n);
				for (j = 0; j < n && j < 16; j++)
					printf(" %02x", b[j]);
				printf("\n");
			}
		}
		RegCloseKey(k);
	}
}

static void colors(void)
{
	int i;
	for (i = 0; i < 32; i++)
	{
		DWORD c;
		HBRUSH b;
		LOGBRUSH lb;
		SetLastError(0xABCD);
		c = GetSysColor(i);
		printf("[color] %2d GetSysColor %06lx err %lx", i, c, GetLastError());
		SetLastError(0xABCD);
		b = GetSysColorBrush(i);
		if (!b)
			printf(" brush NULL err %lx\n", GetLastError());
		else
		{
			memset(&lb, 0x55, sizeof(lb));
			int n = GetObjectA(b, sizeof(lb), &lb);
			printf(" brush %d style %u colour %06lx%s; again %s\n", n, lb.lbStyle, lb.lbColor,
				lb.lbColor == c ? " (=)" : "", GetSysColorBrush(i) == b ? "same" : "other");
		}
	}
}

static void spi(void)
{
	UINT a;
	for (a = 0x1000; a <= 0x2005; a += 2)
	{
		DWORD v = 0xDEADBEEF;
		BOOL r;
		if (a == 0x1020)
			a = 0x2000;
		SetLastError(0xABCD);
		r = SystemParametersInfoA(a, 0, &v, 0);
		printf("[spi] %04x A ret %d err %lx value %lx\n", a, r, GetLastError(), v);
	}
	{
		DWORD v = 0xDEADBEEF;
		BOOL r;
		SetLastError(0xABCD);
		r = SystemParametersInfoW(0x1008, 0, &v, 0);
		printf("[spi] 1008 W ret %d err %lx value %lx\n", r, GetLastError(), v);
		SetLastError(0xABCD);
		r = SystemParametersInfoA(0x1008, 0, NULL, 0);
		printf("[spi] 1008 A NULL ret %d err %lx\n", r, GetLastError());
		SetLastError(0xABCD);
		r = SystemParametersInfoA(0x2000, 0, NULL, 0);
		printf("[spi] 2000 A NULL ret %d err %lx\n", r, GetLastError());
	}
}

static void spi_set(UINT get, UINT set, DWORD newval)
{
	DWORD old = 0xDEADBEEF, now = 0xDEADBEEF;
	BOOL r1, r2, r3;
	r1 = SystemParametersInfoA(get, 0, &old, 0);
	SetLastError(0xABCD);
	r2 = SystemParametersInfoA(set, 0, (PVOID) newval, 0);
	printf("[spiset] %04x set %lx ret %d err %lx", set, newval, r2, GetLastError());
	r3 = SystemParametersInfoA(get, 0, &now, 0);
	printf("; get ret %d value %lx (before: ret %d value %lx)\n", r3, now, r1, old);
	if (r1)
		SystemParametersInfoA(set, 0, (PVOID) old, 0);
}

static void setsys(void)
{
	INT e1[1] = { 27 }, e2[2] = { 26, 5 };
	COLORREF v1[1] = { RGB(1, 2, 3) }, v2[2], o26 = GetSysColor(26), o27 = GetSysColor(27), o5 = GetSysColor(5);
	BOOL r;
	SetLastError(0xABCD);
	r = SetSysColors(1, e1, v1);
	printf("[setsys] SetSysColors(27=RGB(1,2,3)) ret %d err %lx; GetSysColor(27) %06lx\n", r, GetLastError(),
		GetSysColor(27));
	v2[0] = RGB(4, 5, 6);
	v2[1] = o5;
	SetLastError(0xABCD);
	r = SetSysColors(2, e2, v2);
	printf("[setsys] SetSysColors(26=RGB(4,5,6), 5 unchanged) ret %d err %lx; GetSysColor(26) %06lx (5) %s\n", r,
		GetLastError(), GetSysColor(26), GetSysColor(5) == o5 ? "same" : "changed");
	v1[0] = o27;
	SetSysColors(1, e1, v1);
	v2[0] = o26;
	SetSysColors(2, e2, v2);
	printf("[setsys] restored: 26 %s, 27 %s\n", GetSysColor(26) == o26 ? "yes" : "no", GetSysColor(27) == o27 ? "yes" : "no");
}

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
	return DefWindowProcA(h, m, w, l);
}

static void pixline(const char* tag, const DWORD* bits, int w, int h, int stride)
{
	const DWORD* row = bits + (h / 2) * stride;
	printf("%s crc %08lx left %06lx mid %06lx right %06lx\n", tag, crc32((const BYTE*) bits, stride * 4 * h),
		row[1] & 0xFFFFFF, row[w / 2] & 0xFFFFFF, row[w - 2] & 0xFFFFFF);
}

static void draw(HWND hwnd)
{
	static const UINT flags[] = {
		DC_ACTIVE, DC_ACTIVE | DC_TEXT, DC_ACTIVE | DC_TEXT | DC_ICON, DC_ACTIVE | DC_GRADIENT,
		DC_ACTIVE | DC_TEXT | DC_GRADIENT, DC_ACTIVE | DC_TEXT | DC_ICON | DC_GRADIENT,
		DC_ACTIVE | DC_SMALLCAP | DC_TEXT | DC_GRADIENT, 0, DC_TEXT, DC_GRADIENT, DC_TEXT | DC_GRADIENT,
		DC_INBUTTON | DC_ACTIVE | DC_TEXT | DC_GRADIENT };
	BITMAPINFO bi;
	DWORD* bits;
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bmp, old;
	int i, w = 200, h = 18;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**) &bits, NULL, 0);
	if (!bmp)
	{
		printf("[draw] no DIB section\n");
		DeleteDC(dc);
		return;
	}
	old = (HBITMAP) SelectObject(dc, bmp);
	for (i = 0; i < (int) (sizeof(flags) / sizeof(flags[0])); i++)
	{
		fflush(stdout);
		RECT r = { 0, 0, w, h };
		BOOL ret;
		char tag[64];
		memset(bits, 0x77, w * h * 4);
		GdiFlush();
		ret = DrawCaption(hwnd, dc, &r, flags[i]);
		GdiFlush();
		sprintf(tag, "[draw] flags %04x ret %d", flags[i], ret);
		pixline(tag, bits, w, h, w);
	}
	SelectObject(dc, old);
	DeleteObject(bmp);
	DeleteDC(dc);
}

static void rle24(const char* what, const DWORD* p, int n, int alpha)
{
	int x = 0;
	printf(" %s", what);
	while (x < n)
	{
		DWORD v = alpha ? p[x] >> 24 : p[x] & 0xFFFFFF;
		int e = x + 1;
		while (e < n && (alpha ? p[e] >> 24 : p[e] & 0xFFFFFF) == v)
			e++;
		if (alpha)
			printf(" %02lx", v);
		else
			printf(" %06lx", v);
		if (e - x > 1)
			printf("*%d", e - x);
		x = e;
	}
}

/* round 6: where 98's DC_ICON | DC_GRADIENT caption differs from 95 + KernelEx ([draw] 002d crc only) */
static void draw_alpha(HWND hwnd)
{
	static const UINT flags[] = { DC_ACTIVE | DC_TEXT | DC_ICON, DC_ACTIVE | DC_TEXT | DC_ICON | DC_GRADIENT };
	BITMAPINFO bi;
	DWORD* bits;
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bmp, old;
	int i, y, w = 200, h = 18;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**) &bits, NULL, 0);
	if (!bmp)
	{
		printf("[drawa] no DIB section\n");
		DeleteDC(dc);
		return;
	}
	old = (HBITMAP) SelectObject(dc, bmp);
	for (i = 0; i < (int) (sizeof(flags) / sizeof(flags[0])); i++)
	{
		RECT r = { 0, 0, w, h };
		DWORD c = 0xFFFFFFFF, k;
		int n, j;
		BOOL ret;
		memset(bits, 0x77, w * h * 4);
		GdiFlush();
		ret = DrawCaption(hwnd, dc, &r, flags[i]);
		GdiFlush();
		for (n = 0; n < w * h; n++)   /* crc32 of the RGB bytes (B, G, R of each pixel) */
			for (j = 0; j < 3; j++)
			{
				c ^= ((const BYTE*) bits)[n * 4 + j];
				for (k = 0; k < 8; k++)
					c = (c >> 1) ^ (0xEDB88320 & (0 - (c & 1)));
			}
		printf("[drawa] flags %04x ret %d rgbcrc %08lx\n", flags[i], ret, ~c);
		for (y = 0; y < h; y++)
		{
			printf("[drawa] flags %04x row %d:", flags[i], y);
			rle24("alpha", bits + y * w, 24, 1);
			rle24("rgb", bits + y * w, 24, 0);
			printf("\n");
		}
		/* alpha of the whole row, run-length (columns 24 and on included) */
		for (y = 0; y < h; y++)
		{
			printf("[drawa] flags %04x arow %d:", flags[i], y);
			rle24("alpha", bits + y * w, w, 1);
			printf("\n");
		}
		/* RGB of the whole row, run-length: the caption text ("k98capt caption") differs from k98grad's, so its
		 * pixels (column 21 and on) are not covered by k98grad's rows */
		for (y = 0; y < h; y++)
		{
			printf("[drawa] flags %04x rrow %d:", flags[i], y);
			rle24("rgb", bits + y * w, w, 0);
			printf("\n");
		}
	}
	SelectObject(dc, old);
	DeleteObject(bmp);
	DeleteDC(dc);
}

/* round 8b: what decides the alpha byte of the icon's last column (column 17, rows 3-14) in 95's own DrawCaption
 * 000d over the 0x77 fill (the flags without DC_GRADIENT, so KernelEx passes them straight to 95's): case 0 alone;
 * case 1 right after the same DrawCaption into another 32-bit DIB over a 00 and then an ff fill; case 2 the same
 * with flags 0009 (no icon) in the other DIB; case 3 alone, then a BitBlt of one row run at column 18-199 of every
 * row from a zero-filled 32-bit DIB. Printed: the alpha of columns 16 and 17 for rows 3-14 */
static void draw_order(HWND hwnd)
{
	BITMAPINFO bi;
	DWORD *bits, *obits, *zbits;
	HDC dc = CreateCompatibleDC(NULL), odc = CreateCompatibleDC(NULL), zdc = CreateCompatibleDC(NULL);
	HBITMAP bmp, obmp, zbmp, old, oold, zold;
	int c, y, w = 200, h = 18;
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**) &bits, NULL, 0);
	obmp = CreateDIBSection(odc, &bi, DIB_RGB_COLORS, (void**) &obits, NULL, 0);
	zbmp = CreateDIBSection(zdc, &bi, DIB_RGB_COLORS, (void**) &zbits, NULL, 0);
	if (!bmp || !obmp || !zbmp)
	{
		printf("[drawb] no DIB section\n");
		if (bmp) DeleteObject(bmp);
		if (obmp) DeleteObject(obmp);
		if (zbmp) DeleteObject(zbmp);
		DeleteDC(dc);
		DeleteDC(odc);
		DeleteDC(zdc);
		return;
	}
	old = (HBITMAP) SelectObject(dc, bmp);
	oold = (HBITMAP) SelectObject(odc, obmp);
	zold = (HBITMAP) SelectObject(zdc, zbmp);
	memset(zbits, 0, w * h * 4);
	for (c = 0; c < 4; c++)
	{
		RECT r = { 0, 0, w, h };
		BOOL ret;
		if (c == 1 || c == 2)
		{
			UINT f = c == 1 ? DC_ACTIVE | DC_TEXT | DC_ICON : DC_ACTIVE | DC_TEXT;
			memset(obits, 0x00, w * h * 4);
			GdiFlush();
			DrawCaption(hwnd, odc, &r, f);
			memset(obits, 0xFF, w * h * 4);
			GdiFlush();
			DrawCaption(hwnd, odc, &r, f);
		}
		memset(bits, 0x77, w * h * 4);
		GdiFlush();
		ret = DrawCaption(hwnd, dc, &r, DC_ACTIVE | DC_TEXT | DC_ICON);
		GdiFlush();
		if (c == 3)
		{
			for (y = 0; y < h; y++)
				BitBlt(dc, 18, y, w - 18, 1, zdc, 18, y, SRCCOPY);
			GdiFlush();
		}
		printf("[drawb] case %d ret %d col16/17 alpha:", c, ret);
		for (y = 3; y <= 14; y++)
			printf(" %02lx/%02lx", bits[y * w + 16] >> 24, bits[y * w + 17] >> 24);
		printf("\n");
	}
	SelectObject(dc, old);
	SelectObject(odc, oold);
	SelectObject(zdc, zold);
	DeleteObject(bmp);
	DeleteObject(obmp);
	DeleteObject(zbmp);
	DeleteDC(dc);
	DeleteDC(odc);
	DeleteDC(zdc);
}

static void title(HWND hwnd)
{
	RECT wr;
	HDC wdc, dc;
	int w, h, i;
	BITMAPINFO bi;
	DWORD* bits;
	HBITMAP bmp, old;
	MSG msg;
	ShowWindow(hwnd, SW_SHOW);
	SetForegroundWindow(hwnd);
	UpdateWindow(hwnd);
	for (i = 0; i < 20; i++)
	{
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
			DispatchMessageA(&msg);
		Sleep(25);
	}
	GetWindowRect(hwnd, &wr);
	w = wr.right - wr.left - 2 * GetSystemMetrics(SM_CXFRAME);
	h = GetSystemMetrics(SM_CYCAPTION) - 1;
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
		printf("[title] no DIB section\n");
		DeleteDC(dc);
		ReleaseDC(hwnd, wdc);
		return;
	}
	old = (HBITMAP) SelectObject(dc, bmp);
	BitBlt(dc, 0, 0, w, h, wdc, GetSystemMetrics(SM_CXFRAME), GetSystemMetrics(SM_CYFRAME), SRCCOPY);
	GdiFlush();
	printf("[title] active %s: left %06lx mid %06lx right-60 %06lx (ActiveCaption %06lx, Gradient %06lx)\n",
		GetForegroundWindow() == hwnd ? "yes" : "no", bits[(h / 2) * w + 30] & 0xFFFFFF,
		bits[(h / 2) * w + w / 2] & 0xFFFFFF, bits[(h / 2) * w + w - 60] & 0xFFFFFF,
		GetSysColor(COLOR_ACTIVECAPTION), GetSysColor(27));
	SelectObject(dc, old);
	DeleteObject(bmp);
	DeleteDC(dc);
	ReleaseDC(hwnd, wdc);
}

int main(void)
{
	WNDCLASSA wc;
	HWND hwnd;
	HDC sdc = GetDC(NULL);
	printf("k98capt version %08lx bpp %d\n", GetVersion(), GetDeviceCaps(sdc, BITSPIXEL) * GetDeviceCaps(sdc, PLANES));
	ReleaseDC(NULL, sdc);
	reg_values();
	colors();
	spi();
	spi_set(0x1008, 0x1009, 0);
	spi_set(0x1008, 0x1009, 1);
	spi_set(0x1002, 0x1003, 0);
	spi_set(0x100E, 0x100F, 0);
	spi_set(0x2000, 0x2001, 12345);
	setsys();
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = wp;
	wc.hInstance = GetModuleHandleA(NULL);
	wc.hIcon = LoadIconA(NULL, (LPCSTR) IDI_APPLICATION);
	wc.hCursor = LoadCursorA(NULL, (LPCSTR) IDC_ARROW);
	wc.hbrBackground = (HBRUSH) (COLOR_WINDOW + 1);
	wc.lpszClassName = "K98Capt";
	RegisterClassA(&wc);
	hwnd = CreateWindowExA(0, "K98Capt", "k98capt caption", WS_OVERLAPPEDWINDOW, 40, 40, 400, 120, NULL, NULL,
		wc.hInstance, NULL);
	title(hwnd);
	draw(hwnd);   /* last: Wine 9 faults in DrawCaption(DC_GRADIENT) of an inactive caption */
	draw_alpha(hwnd);   /* round 6: new lines after every older one */
	draw_order(hwnd);   /* round 8b: after every older line */
	DestroyWindow(hwnd);
	printf("done\n");
	return 0;
}
