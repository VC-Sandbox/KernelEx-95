/*
 *  k98gdi - GDI32 answers of the "gdi" parity items (GPL v2). Run the same EXE on Windows 98 SE and on Windows 95
 *  with KernelEx 95 and diff the logs; no handle or address is printed.
 *    [magic]    SetMagicColors with several DCs, colours and indexes, twice (98's and 95's answer is what 16-bit
 *               GDI.EXE's SETMAGICCOLORS leaves in AX - is 98's a fixed number at all?)
 *    [ccpal]    ColorCorrectPalette with ICM switched on (SetICMMode ICM_ON): the profile, the answer and the
 *               palette entries afterwards (98 corrects through its ICM 2 transform; KernelEx 95 leaves them)
 *    [stubs]    GDI32 exports KernelEx 95 adds as 98's own stubs (GetLayout, SetLayout, EnableEUDC): answer and
 *               last error
 *    [dclayout] the DC fields Gdi32/TextOut.c reads and writes inside 16-bit GDI's DC (map mode +94h, window
 *               extent +84h, viewport extent +8Ch): SetWorldTransform (KernelEx's NT-mode emulation, when the
 *               program runs in such a mode), SetMapMode afterwards, GetTextMetricsA and ExtTextOutW under
 *               scaled extents - the public answers and the bounding boxes of what is drawn
 *    [icm2]     SetICMMode(ICM_ON) as the first ICM call of a new process (a child process each): screen DC first,
 *               memory DC first, MSCMS.DLL loaded first - 98 SE's first SetICMMode of [ccpal] (the screen) leaves
 *               last error 126, its second (the memory DC) 0; which call, and whether a module not yet loaded
 *               is the cause; "info:" lines name the ICM modules loaded afterwards (installed components);
 *               added later (after the first three children): ICM_OFF first, ICM_ON with a NULL DC first
 *  The last error is set to 57005 (0xDEAD) before every call and logged after it. "info:" lines are machine state
 *  (installed profiles and modules), not answers to compare.
 *  Usage: k98gdi [log]      (default C:\K98GDI.LOG)
 *         (child: k98gdi log icm N - one [icm2] variant, appended to the log)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98gdi.exe k98gdi.c -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifndef GM_ADVANCED
#define GM_ADVANCED 2
#endif
#ifndef ICM_ON
#define ICM_OFF 1
#define ICM_ON 2
#endif

static FILE* g;
#define LOG(...) do { fprintf(g, __VA_ARGS__); fflush(g); } while (0)
#define PRE() SetLastError(0xDEAD)
#define LE() GetLastError()

static FARPROC fn(const char* name)
{
	return GetProcAddress(GetModuleHandleA("GDI32.DLL"), name);
}

/* a 32-bit top-down DIB section in a memory DC, white */
typedef struct { HDC dc; HBITMAP bm; HGDIOBJ old; DWORD* px; int w, h; } dib32;

static BOOL dib_new(dib32* d, int w, int h, int bpp)
{
	struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi;
	void* p = NULL;
	int i;
	ZeroMemory(&bi, sizeof(bi));
	bi.h.biSize = sizeof(BITMAPINFOHEADER);
	bi.h.biWidth = w;
	bi.h.biHeight = -h;
	bi.h.biPlanes = 1;
	bi.h.biBitCount = (WORD) bpp;
	for (i = 0 ; i < 256 ; i++)
		bi.c[i].rgbRed = bi.c[i].rgbGreen = bi.c[i].rgbBlue = (BYTE) i;
	d->dc = CreateCompatibleDC(NULL);
	d->bm = CreateDIBSection(NULL, (BITMAPINFO*) &bi, DIB_RGB_COLORS, &p, NULL, 0);
	if (!d->dc || !d->bm)
		return FALSE;
	d->old = SelectObject(d->dc, d->bm);
	d->px = (DWORD*) p;
	d->w = w;
	d->h = h;
	PatBlt(d->dc, 0, 0, w, h, WHITENESS);
	GdiFlush();
	return TRUE;
}

static void dib_free(dib32* d)
{
	SelectObject(d->dc, d->old);
	DeleteDC(d->dc);
	DeleteObject(d->bm);
}

/* the bounding box of the non-white pixels of a 32-bit dib (then white again) */
static void bbox(dib32* d, char* s)
{
	int x, y, x0 = d->w, y0 = d->h, x1 = -1, y1 = -1, n = 0;
	GdiFlush();
	for (y = 0 ; y < d->h ; y++)
		for (x = 0 ; x < d->w ; x++)
			if ((d->px[y * d->w + x] & 0xffffff) != 0xffffff)
			{
				n++;
				if (x < x0) x0 = x;
				if (y < y0) y0 = y;
				if (x > x1) x1 = x;
				if (y > y1) y1 = y;
			}
	if (n)
		sprintf(s, "%d,%d-%d,%d (%d px)", x0, y0, x1, y1, n);
	else
		strcpy(s, "nothing");
	SaveDC(d->dc);
	SetMapMode(d->dc, MM_TEXT);
	SetViewportOrgEx(d->dc, 0, 0, NULL);
	SetWindowOrgEx(d->dc, 0, 0, NULL);
	PatBlt(d->dc, 0, 0, d->w, d->h, WHITENESS);
	RestoreDC(d->dc, -1);
	GdiFlush();
}

static void state(HDC dc, const char* label)
{
	SIZE w, v;
	POINT o;
	w.cx = w.cy = v.cx = v.cy = o.x = o.y = -999;
	GetWindowExtEx(dc, &w);
	GetViewportExtEx(dc, &v);
	GetViewportOrgEx(dc, &o);
	LOG("  %-34s map mode %d, window ext %ld,%ld, viewport ext %ld,%ld, viewport org %ld,%ld\n", label, GetMapMode(dc),
		w.cx, w.cy, v.cx, v.cy, o.x, o.y);
}

/********************************* [magic] *********************************/

static void sec_magic(void)
{
	typedef BOOL (WINAPI* smc_t)(HDC, DWORD, ULONG);
	smc_t smc = (smc_t) fn("SetMagicColors");
	HDC scr = GetDC(NULL), m1 = CreateCompatibleDC(scr), m2 = CreateCompatibleDC(scr);
	HBITMAP bm = CreateCompatibleBitmap(scr, 16, 16);
	HGDIOBJ old = SelectObject(m2, bm);
	dib32 d8;
	static const DWORD col[] = { 0x00ff00ff, 0x00000000, 0x0080ff40, 0x01000005 };
	static const ULONG idx[] = { 0, 1, 9, 10, 19, 300 };
	struct { HDC dc; const char* name; } dcs[4];
	unsigned i, j, k, pass;
	LOG("[magic] SetMagicColors %s\n", smc ? "exported" : "not exported");
	if (!smc)
		return;
	dib_new(&d8, 16, 16, 8);
	dcs[0].dc = scr; dcs[0].name = "screen";
	dcs[1].dc = m1; dcs[1].name = "memDC";
	dcs[2].dc = m2; dcs[2].name = "memDC+DDB";
	dcs[3].dc = d8.dc; dcs[3].name = "memDC+8-bit DIB";
	for (pass = 0 ; pass < 2 ; pass++)
		for (i = 0 ; i < 4 ; i++)
			for (j = 0 ; j < sizeof(col) / sizeof(col[0]) ; j++)
				for (k = 0 ; k < sizeof(idx) / sizeof(idx[0]) ; k++)
				{
					BOOL r;
					if ((j && k) || (pass && (j || k > 1)))
						continue;           /* every colour with index 0, every index with the first colour */
					PRE();
					r = smc(dcs[i].dc, col[j], idx[k]);
					LOG("  pass %u %-16s colour %08lx index %3lu -> %ld (%04lx, %s) (%lu)\n", pass, dcs[i].name, col[j],
						idx[k], (long) r, (unsigned long) (r & 0xffff), r ? "nonzero" : "0", LE());
				}
	{
		BOOL r;
		PRE();
		r = smc(NULL, 0x00ff00ff, 0);
		LOG("  NULL DC -> %ld (%lu)\n", (long) r, LE());
		PRE();
		r = smc((HDC) GetStockObject(BLACK_BRUSH), 0x00ff00ff, 0);
		LOG("  brush handle -> %ld (%lu)\n", (long) r, LE());
	}
	SelectObject(m2, old);
	DeleteObject(bm);
	DeleteDC(m1);
	DeleteDC(m2);
	dib_free(&d8);
	ReleaseDC(NULL, scr);
}

/********************************* [ccpal] *********************************/

static DWORD pal_sum(HPALETTE hp, char* first)
{
	PALETTEENTRY e[16];
	DWORD s = 0;
	int i;
	ZeroMemory(e, sizeof(e));
	GetPaletteEntries(hp, 0, 16, e);
	for (i = 0 ; i < 16 ; i++)
		s = s * 31 + (e[i].peRed | (e[i].peGreen << 8) | (e[i].peBlue << 16) | (e[i].peFlags << 24));
	if (first)
		sprintf(first, "%02x%02x%02x %02x%02x%02x %02x%02x%02x %02x%02x%02x", e[0].peRed, e[0].peGreen, e[0].peBlue,
			e[1].peRed, e[1].peGreen, e[1].peBlue, e[7].peRed, e[7].peGreen, e[7].peBlue, e[15].peRed, e[15].peGreen,
			e[15].peBlue);
	return s;
}

static void sec_ccpal(void)
{
	typedef BOOL (WINAPI* ccp_t)(HDC, HPALETTE, DWORD, DWORD);
	typedef int (WINAPI* sim_t)(HDC, int);
	typedef BOOL (WINAPI* gip_t)(HDC, LPDWORD, LPSTR);
	ccp_t ccp = (ccp_t) fn("ColorCorrectPalette");
	HMODULE nt = GetModuleHandleA("NTDLL.DLL");
	sim_t sim = (sim_t) fn("SetICMMode");
	gip_t gip = (gip_t) fn("GetICMProfileA");
	HDC scr = GetDC(NULL), mem = CreateCompatibleDC(scr);
	static DWORD lpbuf[(sizeof(LOGPALETTE) + 15 * sizeof(PALETTEENTRY)) / 4 + 1];
	LOGPALETTE* lp = (LOGPALETTE*) lpbuf;
	PALETTEENTRY* pe = lp->palPalEntry;
	HPALETTE hp;
	int i, t;
	char first[64];
	LOG("[ccpal] ColorCorrectPalette %s, SetICMMode %s, GetICMProfileA %s\n", ccp ? "exported" : "not exported",
		sim ? "exported" : "not exported", gip ? "exported" : "not exported");
	if (nt && GetProcAddress(nt, "wine_get_version"))
		ccp = NULL;                 /* wine's is an unimplemented-function trap (build-machine runs only) */
	lp->palVersion = 0x300;
	lp->palNumEntries = 16;
	for (i = 0 ; i < 16 ; i++)
	{
		PALETTEENTRY* e = pe + i;
		e->peRed = (BYTE) (i * 16); e->peGreen = (BYTE) (255 - i * 16); e->peBlue = (BYTE) (i * 5); e->peFlags = 0;
	}
	for (t = 0 ; t < 2 ; t++)
	{
		HDC dc = t ? mem : scr;
		const char* nm = t ? "memDC" : "screen";
		int r;
		hp = CreatePalette(lp);
		if (sim)
		{
			PRE();
			r = sim(dc, ICM_ON);
			LOG("  %s SetICMMode(ICM_ON) -> %d (%lu)\n", nm, r, LE());
		}
		if (gip)
		{
			char buf[MAX_PATH], *b;
			DWORD n = sizeof(buf);
			BOOL ok;
			buf[0] = 0;
			PRE();
			ok = gip(dc, &n, buf);
			b = strrchr(buf, '\\');
			LOG("  %s GetICMProfileA -> %d (%lu)\n", nm, ok, LE());
			/* the installed default profile: machine state (98 SE: sRGB, 95: a monitor profile) */
			LOG("info: %s profile \"%s\"\n", nm, ok ? (b ? b + 1 : buf) : "");
		}
		LOG("  %s palette before %08lx (%s)\n", nm, pal_sum(hp, first), first);
		if (ccp)
		{
			BOOL b;
			PRE();
			b = ccp(dc, hp, 0, 16);
			LOG("  %s ColorCorrectPalette(0, 16) ICM on -> %d (%lu)\n", nm, b, LE());
			LOG("  %s palette after  %08lx (%s)\n", nm, pal_sum(hp, first), first);
			PRE();
			b = ccp(dc, hp, 4, 4);
			LOG("  %s ColorCorrectPalette(4, 4) ICM on -> %d (%lu), palette %08lx\n", nm, b, LE(), pal_sum(hp, NULL));
		}
		if (sim)
		{
			PRE();
			r = sim(dc, ICM_OFF);
			LOG("  %s SetICMMode(ICM_OFF) -> %d (%lu)\n", nm, r, LE());
		}
		DeleteObject(hp);
	}
	DeleteDC(mem);
	ReleaseDC(NULL, scr);
}

/********************************* [stubs] *********************************/

static void sec_stubs(void)
{
	typedef DWORD (WINAPI* gl_t)(HDC);
	typedef DWORD (WINAPI* sl_t)(HDC, DWORD);
	typedef BOOL (WINAPI* eu_t)(BOOL);
	gl_t gl = (gl_t) fn("GetLayout");
	sl_t sl = (sl_t) fn("SetLayout");
	eu_t eu = (eu_t) fn("EnableEUDC");
	HDC dc = CreateCompatibleDC(NULL);
	DWORD r;
	LOG("[stubs] GetLayout %s, SetLayout %s, EnableEUDC %s\n", gl ? "exported" : "not exported",
		sl ? "exported" : "not exported", eu ? "exported" : "not exported");
	if (gl)
	{
		PRE(); r = gl(dc); LOG("  GetLayout(memDC) -> %08lx (%lu)\n", r, LE());
		PRE(); r = gl(NULL); LOG("  GetLayout(NULL) -> %08lx (%lu)\n", r, LE());
	}
	if (sl)
	{
		PRE(); r = sl(dc, 0); LOG("  SetLayout(memDC, 0) -> %08lx (%lu)\n", r, LE());
		PRE(); r = sl(dc, 1); LOG("  SetLayout(memDC, LAYOUT_RTL) -> %08lx (%lu)\n", r, LE());
		PRE(); r = sl(NULL, 1); LOG("  SetLayout(NULL, LAYOUT_RTL) -> %08lx (%lu)\n", r, LE());
	}
	if (gl)
	{
		PRE(); r = gl(dc); LOG("  GetLayout(memDC) after -> %08lx (%lu)\n", r, LE());
	}
	if (eu)
	{
		PRE(); r = eu(TRUE); LOG("  EnableEUDC(TRUE) -> %ld (%lu)\n", (long) r, LE());
		PRE(); r = eu(FALSE); LOG("  EnableEUDC(FALSE) -> %ld (%lu)\n", (long) r, LE());
	}
	DeleteDC(dc);
}

/********************************* [dclayout] *********************************/

static void draw_all(dib32* d, const char* label)
{
	typedef BOOL (WINAPI* etow_t)(HDC, int, int, UINT, const RECT*, LPCWSTR, UINT, const INT*);
	static const INT dx[2] = { 20, 20 };
	static const WCHAR hg[] = { 'H', 'g', 0 };
	char s[64];
	TEXTMETRICA tm;
	BOOL r;
	HGDIOBJ ob = SelectObject(d->dc, GetStockObject(BLACK_BRUSH));
	HGDIOBJ op = SelectObject(d->dc, GetStockObject(NULL_PEN));
	state(d->dc, label);
	r = Rectangle(d->dc, 0, 0, 50, 40);
	bbox(d, s);
	LOG("    Rectangle(0,0,50,40) -> %d: %s\n", r, s);
	SetBkMode(d->dc, TRANSPARENT);
	r = TextOutA(d->dc, 0, 0, "Hg", 2);
	bbox(d, s);
	LOG("    TextOutA(0,0,\"Hg\") -> %d: %s\n", r, s);
	r = ((etow_t) ExtTextOutW)(d->dc, 0, 0, 0, NULL, hg, 2, dx);
	bbox(d, s);
	LOG("    ExtTextOutW(0,0,\"Hg\", dx 20,20) -> %d: %s\n", r, s);
	ZeroMemory(&tm, sizeof(tm));
	PRE();
	r = GetTextMetricsA(d->dc, &tm);
	LOG("    GetTextMetricsA -> %d (%lu) height %ld ascent %ld avg width %ld\n", r, LE(), tm.tmHeight, tm.tmAscent,
		tm.tmAveCharWidth);
	SelectObject(d->dc, ob);
	SelectObject(d->dc, op);
}

static void sec_dclayout(void)
{
	typedef int (WINAPI* sgm_t)(HDC, int);
	typedef BOOL (WINAPI* swt_t)(HDC, const XFORM*);
	typedef BOOL (WINAPI* gwt_t)(HDC, XFORM*);
	sgm_t sgm = (sgm_t) fn("SetGraphicsMode");
	swt_t swt = (swt_t) fn("SetWorldTransform");
	gwt_t gwt = (gwt_t) fn("GetWorldTransform");
	dib32 d;
	XFORM x;
	int r;
	LOG("[dclayout] 400x300 32-bit DIB section, system font\n");
	if (!dib_new(&d, 400, 300, 32))
		return;
	draw_all(&d, "fresh DC (MM_TEXT)");
	if (sgm)
	{
		PRE();
		r = sgm(d.dc, GM_ADVANCED);
		LOG("  SetGraphicsMode(GM_ADVANCED) -> %d (%lu)\n", r, LE());
	}
	if (swt)
	{
		x.eM11 = 2; x.eM12 = 0; x.eM21 = 0; x.eM22 = 3; x.eDx = 10; x.eDy = 5;
		PRE();
		r = swt(d.dc, &x);
		LOG("  SetWorldTransform(2,0,0,3,10,5) -> %d (%lu)\n", r, LE());
		if (gwt)
		{
			ZeroMemory(&x, sizeof(x));
			r = gwt(d.dc, &x);
			LOG("  GetWorldTransform -> %d: %d %d %d %d %d %d (x1000)\n", r, (int) (x.eM11 * 1000), (int) (x.eM12 * 1000),
				(int) (x.eM21 * 1000), (int) (x.eM22 * 1000), (int) (x.eDx * 1000), (int) (x.eDy * 1000));
		}
		draw_all(&d, "after SetWorldTransform");
		x.eM11 = 1; x.eM12 = 0; x.eM21 = 0; x.eM22 = 1; x.eDx = 0; x.eDy = 0;
		PRE();
		r = swt(d.dc, &x);
		LOG("  SetWorldTransform(identity) -> %d (%lu)\n", r, LE());
		draw_all(&d, "after identity");
		x.eM11 = 0.5f; x.eM12 = 0; x.eM21 = 0; x.eM22 = 0.25f; x.eDx = 0; x.eDy = 0;
		PRE();
		r = swt(d.dc, &x);
		LOG("  SetWorldTransform(0.5,0,0,0.25,0,0) -> %d (%lu)\n", r, LE());
		draw_all(&d, "after shrink");
		PRE();
		r = SetMapMode(d.dc, MM_TEXT);
		LOG("  SetMapMode(MM_TEXT) -> %d (%lu)\n", r, LE());
		draw_all(&d, "after SetMapMode(MM_TEXT)");
		PRE();
		r = SetMapMode(d.dc, MM_LOENGLISH);
		LOG("  SetMapMode(MM_LOENGLISH) -> %d (%lu)\n", r, LE());
		r = SetMapMode(d.dc, MM_TEXT);
		LOG("  SetMapMode(MM_TEXT) -> %d\n", r);
		draw_all(&d, "after MM_LOENGLISH, MM_TEXT");
		x.eM11 = 1; x.eM12 = 1; x.eM21 = 0; x.eM22 = 1; x.eDx = 0; x.eDy = 0;
		PRE();
		r = swt(d.dc, &x);
		LOG("  SetWorldTransform(shear 1,1,0,1) -> %d (%lu)\n", r, LE());
		PRE();
		r = swt(d.dc, NULL);
		LOG("  SetWorldTransform(NULL) -> %d (%lu)\n", r, LE());
		PRE();
		r = swt(NULL, &x);
		LOG("  SetWorldTransform(NULL DC) -> %d (%lu)\n", r, LE());
	}
	dib_free(&d);
	/* scaled extents without a world transform */
	if (!dib_new(&d, 400, 300, 32))
		return;
	SetMapMode(d.dc, MM_ANISOTROPIC);
	SetWindowExtEx(d.dc, 1, 1, NULL);
	SetViewportExtEx(d.dc, 1, 3, NULL);
	draw_all(&d, "MM_ANISOTROPIC 1,1 -> 1,3");
	SetMapMode(d.dc, MM_ISOTROPIC);
	SetWindowExtEx(d.dc, 2, 2, NULL);
	SetViewportExtEx(d.dc, 3, 3, NULL);
	draw_all(&d, "MM_ISOTROPIC 2,2 -> 3,3");
	SaveDC(d.dc);
	SetMapMode(d.dc, MM_TEXT);
	draw_all(&d, "SaveDC, MM_TEXT");
	RestoreDC(d.dc, -1);
	draw_all(&d, "RestoreDC");
	dib_free(&d);
}

/********************************* [icm2] *********************************/

static const char* const g_icm_vars[] = { "screen first", "memDC first", "MSCMS.DLL loaded first", "ICM_OFF first",
	"NULL DC first" };

/* one SetICMMode(ICM_ON) and its answer; ICM switched off again afterwards */
static void icm_on(const char* var, const char* nm, HDC dc)
{
	typedef int (WINAPI* sim_t)(HDC, int);
	sim_t sim = (sim_t) fn("SetICMMode");
	int r;
	if (!sim)
		return;
	PRE();
	r = sim(dc, ICM_ON);
	LOG("  %s: %s SetICMMode(ICM_ON) -> %d (%lu)\n", var, nm, r, LE());
	sim(dc, ICM_OFF);
}

static void icm_modules(const char* var)
{
	static const char* const mods[] = { "MSCMS.DLL", "ICM32.DLL", "ICMUI.DLL", "SETUPAPI.DLL", "STI.DLL" };
	char line[256];
	unsigned i;
	strcpy(line, "");
	for (i = 0 ; i < sizeof(mods) / sizeof(mods[0]) ; i++)
		if (GetModuleHandleA(mods[i]))
		{
			strcat(line, " ");
			strcat(line, mods[i]);
		}
	LOG("info: %s: loaded now:%s\n", var, line[0] ? line : " none of MSCMS ICM32 ICMUI SETUPAPI STI");
}

static void icm_child(unsigned v)
{
	const char* var = g_icm_vars[v];
	HDC scr = GetDC(NULL), mem = CreateCompatibleDC(scr);
	icm_modules(var);
	if (v == 2)
	{
		HMODULE h;
		PRE();
		h = LoadLibraryA("MSCMS.DLL");
		LOG("  %s: LoadLibraryA(MSCMS.DLL) -> %s (%lu)\n", var, h ? "loaded" : "NULL", LE());
	}
	if (v == 3 || v == 4)
	{
		/* added later: is it the first ICM_ON call, or the first SetICMMode call, or the first one that succeeds? */
		typedef int (WINAPI* sim_t)(HDC, int);
		sim_t sim = (sim_t) fn("SetICMMode");
		int r;
		if (sim)
		{
			PRE();
			r = sim(v == 3 ? scr : NULL, v == 3 ? ICM_OFF : ICM_ON);
			LOG("  %s: %s -> %d (%lu)\n", var, v == 3 ? "screen SetICMMode(ICM_OFF)" : "NULL DC SetICMMode(ICM_ON)", r,
				LE());
		}
	}
	if (v == 1)
		icm_on(var, "memDC", mem);
	icm_on(var, "screen", scr);
	icm_on(var, v == 1 ? "screen again" : "memDC", v == 1 ? scr : mem);
	icm_on(var, v == 1 ? "memDC again" : "screen again", v == 1 ? mem : scr);
	icm_modules(var);
	DeleteDC(mem);
	ReleaseDC(NULL, scr);
}

static void sec_icm2(const char* log)
{
	unsigned v;
	LOG("[icm2] SetICMMode(ICM_ON) as the first ICM call of a new process (a child process each)\n");
	for (v = 0 ; v < sizeof(g_icm_vars) / sizeof(g_icm_vars[0]) ; v++)
	{
		char self[MAX_PATH], cmd[MAX_PATH * 2 + 32];
		STARTUPINFOA si;
		PROCESS_INFORMATION pi;
		DWORD code = 0xFFFFFFFF;
		GetModuleFileNameA(NULL, self, sizeof(self));
		sprintf(cmd, "\"%s\" \"%s\" icm %u", self, log, v);
		ZeroMemory(&si, sizeof(si));
		si.cb = sizeof(si);
		fclose(g);
		if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
		{
			if (WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0)
			{
				TerminateProcess(pi.hProcess, 0xDEADDEAD);   /* hung: never leave it behind */
				WaitForSingleObject(pi.hProcess, 5000);
			}
			GetExitCodeProcess(pi.hProcess, &code);
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
		}
		g = fopen(log, "a");
		if (!g)
			ExitProcess(1);
		if (code)
			LOG("  %s: child ended with %08lx\n", g_icm_vars[v], code);
	}
}

int main(int argc, char** argv)
{
	const char* log = argc >= 2 ? argv[1] : "C:\\K98GDI.LOG";
	if (argc >= 4 && !strcmp(argv[2], "icm"))
	{
		/* child: one [icm2] variant */
		unsigned v = (unsigned) atoi(argv[3]);
		if (v >= sizeof(g_icm_vars) / sizeof(g_icm_vars[0]))
			return 3;
		g = fopen(log, "a");
		if (!g)
			return 2;
		icm_child(v);
		fclose(g);
		return 0;
	}
	g = fopen(log, "w");
	if (!g)
		return 1;
	{
		HDC scr = GetDC(NULL);
		LOG("k98gdi: version %s, screen %d bpp\n", (GetVersion() & 0xffff) == 0x0004 ? "4.0" :
			(GetVersion() & 0xffff) == 0x0a04 ? "4.10" : "other", GetDeviceCaps(scr, BITSPIXEL) * GetDeviceCaps(scr, PLANES));
		ReleaseDC(NULL, scr);
	}
	sec_magic();
	sec_ccpal();
	sec_stubs();
	sec_dclayout();
	sec_icm2(log);
	LOG("done\n");
	fclose(g);
	return 0;
}
