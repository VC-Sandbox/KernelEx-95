/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Rebar bands of Internet Explorer 4's size on COMCTL32 4.70 (Windows 95 OSR2), for the programs KernelEx runs.
 *
 *  REBARBANDINFO grew with COMCTL32 4.71 (Internet Explorer 4): cyChild, cyMaxChild, cyIntegral, cxIdeal, lParam
 *  and cxHeader follow wID, so a program built with _WIN32_IE >= 0x400 sends cbSize 50h (Windows Vista headers:
 *  64h) where COMCTL32 4.70 knows 38h (REBARBANDINFO_V3_SIZE). 4.70 refuses the bigger structure, and the
 *  RB_GETBANDINFOA/W messages (WM_USER+29/+28) came with 4.71 too - 4.70 has only the old RB_GETBANDINFO
 *  (WM_USER+5, Internet Explorer 3's commctrl.h). MFC 7.1 inserts its rebar bands with the IE4 size, so FileZilla
 *  2.2.22 never got its main window on a plain Windows 95 (inventory item REBAR); Windows 98 SE has COMCTL32 5.80.
 *
 *  While the COMCTL32 in the process is older than 4.71 (its DllGetVersion says so, or it has none), every
 *  ReBarWindow32 window a program KernelEx runs creates with CreateWindowExA/W (k95_user32.c, User32/thuni_layer.c)
 *  is subclassed here:
 *    - RB_INSERTBANDA/W and RB_SETBANDINFOA/W with a cbSize above 38h: the V3 part goes to 4.70 as an ANSI
 *      structure of 38h (W text converted), mask bits and band styles 4.70 does not know taken out; the IE4
 *      fields (and IE4 styles) are kept per band here;
 *    - RB_GETBANDINFOA/W (WM_USER+29/+28), and the old WM_USER+5 with a cbSize above 38h: 4.70's WM_USER+5 is
 *      asked for the V3 part, and the IE4 fields come from what the program set (0 when never set);
 *    - RB_INSERTBAND with the V3 size and RB_DELETEBAND go to 4.70 unchanged; the per-band list follows them.
 *  Every other message, and every band structure of 38h or less, goes to 4.70 as it is: a program written for
 *  Windows 95 (which never sends the IE4 size - 4.70 refuses it - nor messages 4.70 lacks) sees 95's COMCTL32.
 *  With COMCTL32 4.71 or later (Internet Explorer 4/5, Microsoft's COMCTL32 update) nothing is subclassed.
 *
 *  Reasoned, not measured on 98 SE yet (verify/k98rbb.c decides): which cbSize values 5.80 accepts (here anything
 *  above 38h is taken, the IE4 fields only from 50h on); what 5.80 answers for IE4 fields never set (here 0) and for
 *  cyChild of a band without RBBS_VARIABLEHEIGHT (here what was set). Limits: 4.70 lays the band out with the V3
 *  fields only (cxIdeal, cxHeader, cyChild/cyMaxChild/cyIntegral and the IE4 styles - no gripper, chevron, ... -
 *  are remembered and answered, not drawn); bands are matched to their entries by child window and ID, so two
 *  bands with the same child and ID that the user reorders by dragging may swap their IE4 fields; rebars created
 *  from a dialog template are not subclassed.
 */

#include "k95.h"
#include <commctrl.h>

#define RB_INSERTBANDA_    (WM_USER + 1)
#define RB_DELETEBAND_     (WM_USER + 2)
#define RB_GETBANDINFO_OLD (WM_USER + 5)   /* Internet Explorer 3's RB_GETBANDINFO, ANSI */
#define RB_SETBANDINFOA_   (WM_USER + 6)
#define RB_INSERTBANDW_    (WM_USER + 10)
#define RB_SETBANDINFOW_   (WM_USER + 11)
#define RB_GETBANDCOUNT_   (WM_USER + 12)
#define RB_GETBANDINFOW_   (WM_USER + 28)
#define RB_GETBANDINFOA_   (WM_USER + 29)

#define V3_SIZE  0x38      /* REBARBANDINFO_V3_SIZE: what COMCTL32 4.70 knows */
#define IE4_SIZE 0x50      /* with cyChild .. cxHeader */
#define V3_MASK  0x1ff     /* RBBIM_STYLE .. RBBIM_ID */
#define IE4_STYLES (RBBS_VARIABLEHEIGHT | RBBS_GRIPPERALWAYS | RBBS_NOGRIPPER | RBBS_USECHEVRON | RBBS_HIDETITLE \
		| RBBS_TOPALIGN)

/* REBARBANDINFOA/W up to cxHeader; lpText is LPSTR or LPWSTR */
typedef struct
{
	UINT cbSize, fMask, fStyle;
	COLORREF clrFore, clrBack;
	void* lpText;
	int cch, iImage;
	HWND hwndChild;
	UINT cxMinChild, cyMinChild, cx;
	HBITMAP hbmBack;
	UINT wID;
	/* Internet Explorer 4 */
	UINT cyChild, cyMaxChild, cyIntegral, cxIdeal;
	LPARAM lParam;
	UINT cxHeader;
} k95_rbbi;

/* what 4.70 cannot keep, per band */
typedef struct
{
	HWND child;
	UINT id, styles, cyChild, cyMaxChild, cyIntegral, cxIdeal, cxHeader;
	LPARAM lParam;
} k95_band;

typedef struct
{
	WNDPROC old;
	int count, cap;
	k95_band* b;
} k95_rebar;

static const char rebar_prop[] = "KernelEx.K95Rebar";

#ifndef K95_REBAR_CLASS      /* tools/k95rbbtest.c tests this code on a stand-in class */
#define K95_REBAR_CLASS "ReBarWindow32"
#define K95_REBAR_FORCE 0
#endif

static k95_rebar* rebar_of(HWND h)
{
	return (k95_rebar*) GetPropA(h, rebar_prop);
}

/* the band list as long as the rebar's: 4.70 answers RB_GETBANDCOUNT (Internet Explorer 3's commctrl.h has it) */
static void sync_count(HWND h, k95_rebar* x)
{
	int n = (int) CallWindowProcA(x->old, h, RB_GETBANDCOUNT_, 0, 0);
	if (n < 0)
		n = 0;
	if (n > x->cap)
	{
		int cap = n + 8;
		k95_band* b = (k95_band*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cap * sizeof(k95_band));
		if (!b)
			return;
		if (x->b)
		{
			memcpy(b, x->b, x->count * sizeof(k95_band));
			HeapFree(GetProcessHeap(), 0, x->b);
		}
		x->b = b;
		x->cap = cap;
	}
	if (n > x->count)
		memset(x->b + x->count, 0, (n - x->count) * sizeof(k95_band));
	x->count = n;
}

/* a new entry at index i (the band 4.70 just inserted there) */
static void band_insert(HWND h, k95_rebar* x, int i)
{
	int before = x->count;
	sync_count(h, x);
	if (x->count != before + 1 || i < 0 || i > before)
		return;   /* already in step (or out of step: sync_count made room) */
	memmove(x->b + i + 1, x->b + i, (before - i) * sizeof(k95_band));
	memset(x->b + i, 0, sizeof(k95_band));
}

static void band_delete(HWND h, k95_rebar* x, int i)
{
	if (i >= 0 && i < x->count)
	{
		memmove(x->b + i, x->b + i + 1, (x->count - i - 1) * sizeof(k95_band));
		x->count--;
	}
	sync_count(h, x);
}

/* the entry of band i: matched by child window and ID (a band the user dragged elsewhere keeps its fields) */
static k95_band* band_at(HWND h, k95_rebar* x, int i, HWND child, UINT id)
{
	int j;
	sync_count(h, x);
	if (i < 0 || i >= x->count)
		return NULL;
	if (x->b[i].child == child && x->b[i].id == id)
		return x->b + i;
	for (j = 0 ; j < x->count ; j++)
		if (x->b[j].child == child && x->b[j].id == id)
		{
			k95_band t = x->b[j];
			if (j < i)
				memmove(x->b + j, x->b + j + 1, (i - j) * sizeof(k95_band));
			else
				memmove(x->b + i + 1, x->b + i, (j - i) * sizeof(k95_band));
			x->b[i] = t;
			return x->b + i;
		}
	x->b[i].child = child;   /* not known yet: this band's entry from now on */
	x->b[i].id = id;
	return x->b + i;
}

/* the ANSI V3 structure 4.70 gets for a band structure of the program (W text converted into buf) */
static void to_v3(const k95_rbbi* in, BOOL wide, k95_rbbi* v, char* buf, int bufsize)
{
	memset(v, 0, sizeof(*v));
	memcpy(v, in, in->cbSize < V3_SIZE ? in->cbSize : V3_SIZE);
	v->cbSize = V3_SIZE;
	v->fMask &= V3_MASK;
	v->fStyle &= ~IE4_STYLES;
	if (wide && (v->fMask & RBBIM_TEXT) && in->lpText)
	{
		buf[0] = 0;
		WideCharToMultiByte(CP_ACP, 0, (LPCWSTR) in->lpText, -1, buf, bufsize, NULL, NULL);
		buf[bufsize - 1] = 0;
		v->lpText = buf;
		v->cch = lstrlenA(buf);
	}
}

/* what the program set that 4.70 cannot keep */
static void remember(k95_band* b, const k95_rbbi* in)
{
	if (in->fMask & RBBIM_CHILD)
		b->child = in->hwndChild;
	if (in->fMask & RBBIM_ID)
		b->id = in->wID;
	if (in->fMask & RBBIM_STYLE)
		b->styles = in->fStyle & IE4_STYLES;
	if (in->cbSize < IE4_SIZE)
		return;
	if (in->fMask & RBBIM_CHILDSIZE)
	{
		b->cyChild = in->cyChild;
		b->cyMaxChild = in->cyMaxChild;
		b->cyIntegral = in->cyIntegral;
	}
	if (in->fMask & RBBIM_IDEALSIZE)
		b->cxIdeal = in->cxIdeal;
	if (in->fMask & RBBIM_LPARAM)
		b->lParam = in->lParam;
	if (in->fMask & RBBIM_HEADERSIZE)
		b->cxHeader = in->cxHeader;
}

static LRESULT set_band(HWND h, k95_rebar* x, UINT msg, WPARAM wp, k95_rbbi* in, BOOL wide, BOOL insert)
{
	char buf[1024];
	k95_rbbi v;
	LRESULT r;
	int n, i = -1;
	to_v3(in, wide, &v, buf, sizeof(buf));
	if (!insert)
	{
		/* the band's entry, found by the child and ID 4.70 has for it before the change */
		k95_rbbi q;
		memset(&q, 0, sizeof(q));
		q.cbSize = V3_SIZE;
		q.fMask = RBBIM_CHILD | RBBIM_ID;
		if (CallWindowProcA(x->old, h, RB_GETBANDINFO_OLD, wp, (LPARAM) &q) && band_at(h, x, (int) wp, q.hwndChild, q.wID))
			i = (int) wp;
	}
	n = x->count;
	r = CallWindowProcA(x->old, h, insert ? RB_INSERTBANDA_ : RB_SETBANDINFOA_, wp, (LPARAM) &v);
	if (!r)
		return r;
	if (insert)
	{
		i = (int) wp < 0 || (int) wp > n ? n : (int) wp;
		band_insert(h, x, i);
		if (i < x->count)
		{
			x->b[i].child = (in->fMask & RBBIM_CHILD) ? in->hwndChild : NULL;
			x->b[i].id = (in->fMask & RBBIM_ID) ? in->wID : 0;
		}
	}
	if (i >= 0 && i < x->count)
		remember(x->b + i, in);
	return r;
}

static LRESULT get_band(HWND h, k95_rebar* x, WPARAM wp, k95_rbbi* out, BOOL wide)
{
	char buf[1024];
	k95_rbbi v;
	k95_band* b;
	LRESULT r;
	UINT m = out->fMask;
	memset(&v, 0, sizeof(v));
	v.cbSize = V3_SIZE;
	v.fMask = (m & V3_MASK) | RBBIM_CHILD | RBBIM_ID;
	if (m & RBBIM_TEXT)
	{
		if (wide)
		{
			int cch = out->cch > 0 ? out->cch : 0;
			v.lpText = buf;
			v.cch = cch * 2 < (int) sizeof(buf) ? cch * 2 : (int) sizeof(buf);
			if (v.cch)
				buf[0] = 0;
		}
		else
		{
			v.lpText = out->lpText;
			v.cch = out->cch;
		}
	}
	r = CallWindowProcA(x->old, h, RB_GETBANDINFO_OLD, wp, (LPARAM) &v);
	if (!r)
		return r;
	b = band_at(h, x, (int) wp, v.hwndChild, v.wID);
	if (m & RBBIM_STYLE)
		out->fStyle = v.fStyle | (b ? b->styles : 0);
	if (m & RBBIM_COLORS)
	{
		out->clrFore = v.clrFore;
		out->clrBack = v.clrBack;
	}
	if ((m & RBBIM_TEXT) && wide && out->lpText && out->cch > 0)
	{
		LPWSTR w = (LPWSTR) out->lpText;
		if (!MultiByteToWideChar(CP_ACP, 0, buf, -1, w, out->cch))
			w[out->cch - 1] = 0;
	}
	if (m & RBBIM_IMAGE)
		out->iImage = v.iImage;
	if (m & RBBIM_CHILD)
		out->hwndChild = v.hwndChild;
	if (m & RBBIM_CHILDSIZE)
	{
		out->cxMinChild = v.cxMinChild;
		out->cyMinChild = v.cyMinChild;
	}
	if (m & RBBIM_SIZE)
		out->cx = v.cx;
	if (m & RBBIM_BACKGROUND)
		out->hbmBack = v.hbmBack;
	if (m & RBBIM_ID)
		out->wID = v.wID;
	if (out->cbSize >= IE4_SIZE)
	{
		if (m & RBBIM_CHILDSIZE)
		{
			out->cyChild = b ? b->cyChild : 0;
			out->cyMaxChild = b ? b->cyMaxChild : 0;
			out->cyIntegral = b ? b->cyIntegral : 0;
		}
		if (m & RBBIM_IDEALSIZE)
			out->cxIdeal = b ? b->cxIdeal : 0;
		if (m & RBBIM_LPARAM)
			out->lParam = b ? b->lParam : 0;
		if (m & RBBIM_HEADERSIZE)
			out->cxHeader = b ? b->cxHeader : 0;
	}
	return r;
}

static LRESULT CALLBACK rebar_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	k95_rebar* x = rebar_of(h);
	k95_rbbi* p = (k95_rbbi*) lp;
	WNDPROC old;
	LRESULT r;
	if (!x)
		return DefWindowProcA(h, msg, wp, lp);
	switch (msg)
	{
	case RB_INSERTBANDA_:
	case RB_INSERTBANDW_:
	case RB_SETBANDINFOA_:
	case RB_SETBANDINFOW_:
	{
		BOOL insert = msg == RB_INSERTBANDA_ || msg == RB_INSERTBANDW_;
		if (p && !IsBadReadPtr(p, sizeof(UINT)) && p->cbSize > V3_SIZE && !IsBadReadPtr(p, V3_SIZE))
		{
			k95_rbbi in;
			memset(&in, 0, sizeof(in));
			memcpy(&in, p, p->cbSize < sizeof(in) ? p->cbSize : sizeof(in));
			return set_band(h, x, msg, wp, &in, msg == RB_INSERTBANDW_ || msg == RB_SETBANDINFOW_, insert);
		}
		if (!insert)
			break;
		{
			int n = x->count, i = (int) wp < 0 || (int) wp > n ? n : (int) wp;
			r = CallWindowProcA(x->old, h, msg, wp, lp);
			if (r)
			{
				band_insert(h, x, i);
				if (i < x->count && p)
				{
					x->b[i].child = (p->fMask & RBBIM_CHILD) ? p->hwndChild : NULL;
					x->b[i].id = (p->fMask & RBBIM_ID) ? p->wID : 0;
				}
			}
			return r;
		}
	}
	case RB_GETBANDINFOA_:
	case RB_GETBANDINFOW_:
	case RB_GETBANDINFO_OLD:
		if (msg == RB_GETBANDINFO_OLD && (!p || IsBadReadPtr(p, sizeof(UINT)) || p->cbSize <= V3_SIZE))
			break;   /* 4.70's own message with a structure it knows */
		if (!p || IsBadWritePtr(p, sizeof(UINT) * 2) || p->cbSize < V3_SIZE || IsBadWritePtr(p, p->cbSize < sizeof(k95_rbbi) ? p->cbSize : sizeof(k95_rbbi)))
			return 0;
		if (p->cbSize >= sizeof(k95_rbbi))
			return get_band(h, x, wp, p, msg == RB_GETBANDINFOW_);
		{
			k95_rbbi out;
			memset(&out, 0, sizeof(out));
			memcpy(&out, p, p->cbSize);
			r = get_band(h, x, wp, &out, msg == RB_GETBANDINFOW_);
			if (r)
				memcpy(p, &out, p->cbSize);
			return r;
		}
	case RB_DELETEBAND_:
		r = CallWindowProcA(x->old, h, msg, wp, lp);
		if (r)
			band_delete(h, x, (int) wp);
		return r;
	case WM_NCDESTROY:
		old = x->old;
		RemovePropA(h, rebar_prop);
		if (x->b)
			HeapFree(GetProcessHeap(), 0, x->b);
		HeapFree(GetProcessHeap(), 0, x);
		return CallWindowProcA(old, h, msg, wp, lp);
	}
	return CallWindowProcA(x->old, h, msg, wp, lp);
}

/* COMCTL32 in this process older than 4.71 (4.70 has DllGetVersion; an older one has none) */
static BOOL comctl32_before_471(void)
{
	typedef HRESULT (WINAPI* DLLGETVERSION)(k95_dllversion*);
	HMODULE m = GetModuleHandleA("COMCTL32.DLL");
	DLLGETVERSION f;
	k95_dllversion v;
	if (!m)
		return FALSE;
	f = (DLLGETVERSION) GetProcAddress(m, "DllGetVersion");
	if (!f)
		return TRUE;
	memset(&v, 0, sizeof(v));
	v.cbSize = sizeof(v);
	if (f(&v) != S_OK)
		return TRUE;
	return v.dwMajorVersion < 4 || (v.dwMajorVersion == 4 && v.dwMinorVersion < 71);
}

/* a window CreateWindowExA/W just created for a program (Windows 95 only) */
extern "C" void k95_rebar_created(HWND h)
{
	char cls[16];
	k95_rebar* x;
	DWORD err;
	if (!h)
		return;
	err = GetLastError();
	if (GetClassNameA(h, cls, sizeof(cls)) && !lstrcmpiA(cls, K95_REBAR_CLASS) && !rebar_of(h)
			&& (K95_REBAR_FORCE || comctl32_before_471()))
	{
		x = (k95_rebar*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(k95_rebar));
		if (x)
		{
			x->old = (WNDPROC) GetWindowLongA(h, GWL_WNDPROC);
			if (x->old && SetPropA(h, rebar_prop, (HANDLE) x))
			{
				if (!SetWindowLongA(h, GWL_WNDPROC, (LONG) rebar_proc))
					RemovePropA(h, rebar_prop), HeapFree(GetProcessHeap(), 0, x);
				else
					sync_count(h, x);
			}
			else
				HeapFree(GetProcessHeap(), 0, x);
		}
	}
	SetLastError(err);
}
