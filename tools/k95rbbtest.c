/*
 *  k95rbbtest - build-machine test of KernelEx 95's rebar conversion (apilibs/kexbases/k95/k95_rebar.c, GPL v2):
 *  the probe verify/k98rbb.c run against a stand-in for COMCTL32 4.70's rebar, under wine. The stand-in is a model
 *  written from Internet Explorer 3's commctrl.h, not 4.70's code: it keeps bands of the V3 structure (38h), refuses
 *  a bigger cbSize and mask bits above RBBIM_ID, answers WM_USER+1/+2/+5/+6/+12 and nothing of 4.71 (+10/+11/+28/+29
 *  give 0). It checks that the conversion reaches the model in its V3 form and gives the IE4 fields back; the
 *  reference for the answers is the probe's log on 98 SE (COMCTL32 5.80).
 *    L=/path/to/llvm-mingw/bin
 *    $L/i686-w64-mingw32-clang++ -x c++ -O1 -march=i486 -mno-sse -Iapilibs/kexbases/k95 -o k95rbbtest.exe \
 *        tools/k95rbbtest.c -luser32 -lgdi32 -lcomctl32 && xvfb-run -a wine k95rbbtest.exe
 *  (log k98rbb.log beside the EXE)
 */
#include <windows.h>
#include <commctrl.h>

#define K95_REBAR_CLASS "K95Fake470"
#define K95_REBAR_FORCE 1
#include "../apilibs/kexbases/k95/k95_rebar.c"

typedef struct { UINT cbSize, fMask, fStyle; COLORREF fg, bg; LPSTR text; int cch, image; HWND child;
	UINT cxMin, cyMin, cx; HBITMAP bmp; UINT id; char buf[64]; } fake_band;
static fake_band fb[32];
static int fbn;

static void fake_apply(fake_band* b, const fake_band* in)
{
	UINT m = in->fMask;
	if (m & RBBIM_STYLE) b->fStyle = in->fStyle;
	if (m & RBBIM_COLORS) { b->fg = in->fg; b->bg = in->bg; }
	if (m & RBBIM_TEXT) lstrcpynA(b->buf, in->text ? in->text : "", 64);
	if (m & RBBIM_IMAGE) b->image = in->image;
	if (m & RBBIM_CHILD) b->child = in->child;
	if (m & RBBIM_CHILDSIZE) { b->cxMin = in->cxMin; b->cyMin = in->cyMin; }
	if (m & RBBIM_SIZE) b->cx = in->cx;
	if (m & RBBIM_BACKGROUND) b->bmp = in->bmp;
	if (m & RBBIM_ID) b->id = in->id;
}

static LRESULT CALLBACK fake470(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	fake_band* in = (fake_band*) lp;
	int i = (int) wp;
	switch (msg)
	{
	case WM_USER + 1:   /* RB_INSERTBANDA */
		if (!in || in->cbSize != 0x38 || (in->fMask & ~0x1ff) || fbn == 32)
			return 0;
		if (i < 0 || i > fbn) i = fbn;
		memmove(fb + i + 1, fb + i, (fbn - i) * sizeof(fake_band));
		memset(fb + i, 0, sizeof(fake_band));
		fake_apply(fb + i, in);
		fbn++;
		return 1;
	case WM_USER + 2:   /* RB_DELETEBAND */
		if (i < 0 || i >= fbn) return 0;
		memmove(fb + i, fb + i + 1, (fbn - i - 1) * sizeof(fake_band));
		fbn--;
		return 1;
	case WM_USER + 6:   /* RB_SETBANDINFOA */
		if (!in || in->cbSize != 0x38 || (in->fMask & ~0x1ff) || i < 0 || i >= fbn) return 0;
		fake_apply(fb + i, in);
		return 1;
	case WM_USER + 5:   /* RB_GETBANDINFO (Internet Explorer 3) */
	{
		fake_band* o = in;
		UINT m;
		if (!o || o->cbSize != 0x38 || i < 0 || i >= fbn) return 0;
		m = o->fMask;
		if (m & RBBIM_STYLE) o->fStyle = fb[i].fStyle;
		if (m & RBBIM_COLORS) { o->fg = fb[i].fg; o->bg = fb[i].bg; }
		if ((m & RBBIM_TEXT) && o->text && o->cch > 0) lstrcpynA(o->text, fb[i].buf, o->cch);
		if (m & RBBIM_IMAGE) o->image = fb[i].image;
		if (m & RBBIM_CHILD) o->child = fb[i].child;
		if (m & RBBIM_CHILDSIZE) { o->cxMin = fb[i].cxMin; o->cyMin = fb[i].cyMin; }
		if (m & RBBIM_SIZE) o->cx = fb[i].cx;
		if (m & RBBIM_BACKGROUND) o->bmp = fb[i].bmp;
		if (m & RBBIM_ID) o->id = fb[i].id;
		return 1;
	}
	case WM_USER + 12:  /* RB_GETBANDCOUNT */
		return fbn;
	case WM_USER + 10: case WM_USER + 11: case WM_USER + 28: case WM_USER + 29:
		return 0;
	}
	return DefWindowProcA(h, msg, wp, lp);
}

static HWND test_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD st, int x, int y, int w, int hh, HWND p,
	HMENU m, HINSTANCE hi, LPVOID lp)
{
	HWND h;
	if (HIWORD(cls) && !lstrcmpiA(cls, "ReBarWindow32"))
	{
		WNDCLASSA wc;
		memset(&wc, 0, sizeof(wc));
		wc.lpfnWndProc = fake470;
		wc.hInstance = GetModuleHandleA(NULL);
		wc.lpszClassName = K95_REBAR_CLASS;
		RegisterClassA(&wc);
		fbn = 0;
		h = CreateWindowExA(ex, K95_REBAR_CLASS, title, st, x, y, w, hh, p, m, GetModuleHandleA(NULL), lp);
		k95_rebar_created(h);
		return h;
	}
	return CreateWindowExA(ex, cls, title, st, x, y, w, hh, p, m, hi, lp);
}

static HWND test_CreateWindowExW(DWORD ex, LPCWSTR cls, LPCWSTR title, DWORD st, int x, int y, int w, int hh, HWND p,
	HMENU m, HINSTANCE hi, LPVOID lp)
{
	return test_CreateWindowExA(ex, "ReBarWindow32", NULL, st, x, y, w, hh, p, m, hi, lp);
}

#define CreateWindowExA test_CreateWindowExA
#define CreateWindowExW test_CreateWindowExW
#include "../verify/k98rbb.c"
