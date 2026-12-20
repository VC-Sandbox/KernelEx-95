/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USER32 functions Windows 98 added, for programs on Windows 95 (see k95.h). They are computed from what
 *  Windows 95 USER32 can tell: window and client rectangles, styles, system metrics, scroll and menu queries.
 *
 *  GetMenuInfo/SetMenuInfo: 95 menus have no MENUINFO; the help id goes to 95's own Get/SetMenuContextHelpId,
 *  the other fields are remembered per menu (so a program reads back what it set). MNS_NOTIFYBYPOS works: the
 *  thread's menu commands of such menus arrive as WM_MENUCOMMAND. 95 does not draw the background brush or limit
 *  the height (that would mean drawing the menus) - see WIN95.md.
 */

#include "k95.h"
#include "kexcoresdk.h"
#include <dbt.h>
#include <string.h>
#include <stdlib.h>

#ifndef OBJID_WINDOW
#define OBJID_WINDOW 0
#define OBJID_SYSMENU ((LONG)0xFFFFFFFF)
#define OBJID_TITLEBAR ((LONG)0xFFFFFFFE)
#define OBJID_MENU ((LONG)0xFFFFFFFD)
#define OBJID_CLIENT ((LONG)0xFFFFFFFC)
#define OBJID_VSCROLL ((LONG)0xFFFFFFFB)
#define OBJID_HSCROLL ((LONG)0xFFFFFFFA)
#endif
#ifndef STATE_SYSTEM_UNAVAILABLE
#define STATE_SYSTEM_UNAVAILABLE 0x00000001
#define STATE_SYSTEM_PRESSED 0x00000008
#define STATE_SYSTEM_INVISIBLE 0x00008000
#define STATE_SYSTEM_OFFSCREEN 0x00010000
#define STATE_SYSTEM_FOCUSABLE 0x00100000
#endif
#ifndef MN_GETHMENU
#define MN_GETHMENU 0x01E1
#endif

/********************************* windows *********************************/

extern "C" UINT WINAPI GetWindowModuleFileNameA(HWND, LPSTR, UINT);

K95API("USER32", UINT, GetWindowModuleFileNameW, 12, (HWND hwnd, LPWSTR pszFileName, UINT cchFileNameMax))
{
	char a[MAX_PATH];
	UINT n;
	if (!pszFileName || !cchFileNameMax)
		return 0;
	n = GetWindowModuleFileNameA(hwnd, a, sizeof(a));
	if (!n)
		return 0;
	n = MultiByteToWideChar(CP_ACP, 0, a, n, pszFileName, cchFileNameMax);
	if (n == cchFileNameMax)
		pszFileName[--n] = 0;
	else
		pszFileName[n] = 0;
	return n;
}

/* frame thickness of a window as Windows 95 draws it */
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

K95API("USER32", BOOL, GetTitleBarInfo, 8, (HWND hwnd, PTITLEBARINFO pti))
{
	RECT wr;
	LONG st, ex;
	int cx, cy, cap;
	HMENU sys;
	if (!pti || pti->cbSize != sizeof(TITLEBARINFO) || !IsWindow(hwnd))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	st = GetWindowLongA(hwnd, GWL_STYLE);
	ex = GetWindowLongA(hwnd, GWL_EXSTYLE);
	GetWindowRect(hwnd, &wr);
	frame_size(hwnd, &cx, &cy);
	cap = GetSystemMetrics((ex & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION);
	/* as Windows 98 reports it (measured): inside the frame, without the window icon, one caption high */
	pti->rcTitleBar.left = wr.left + cx;
	if ((st & WS_SYSMENU) && !(ex & WS_EX_TOOLWINDOW))
		pti->rcTitleBar.left += GetSystemMetrics(SM_CXSIZE);
	pti->rcTitleBar.right = wr.right - cx;
	pti->rcTitleBar.top = wr.top + cy;
	pti->rcTitleBar.bottom = pti->rcTitleBar.top + cap;
	memset(pti->rgstate, 0, sizeof(pti->rgstate));
	pti->rgstate[0] = STATE_SYSTEM_FOCUSABLE;
	pti->rgstate[1] = STATE_SYSTEM_INVISIBLE;     /* the reserved element */
	if ((st & WS_CAPTION) != WS_CAPTION)
	{
		pti->rgstate[0] |= STATE_SYSTEM_INVISIBLE;
		SetRectEmpty(&pti->rcTitleBar);
	}
	if (!(st & WS_SYSMENU) || (ex & WS_EX_TOOLWINDOW) || !(st & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)))
		pti->rgstate[2] = pti->rgstate[3] = STATE_SYSTEM_INVISIBLE;
	else
	{
		if (!(st & WS_MINIMIZEBOX))
			pti->rgstate[2] = STATE_SYSTEM_UNAVAILABLE;
		if (!(st & WS_MAXIMIZEBOX))
			pti->rgstate[3] = STATE_SYSTEM_UNAVAILABLE;
	}
	if (!(ex & WS_EX_CONTEXTHELP) || (st & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) || !(st & WS_SYSMENU))
		pti->rgstate[4] = STATE_SYSTEM_INVISIBLE;
	if (!(st & WS_SYSMENU))
		pti->rgstate[5] = STATE_SYSTEM_INVISIBLE;
	else if ((GetClassLongA(hwnd, GCL_STYLE) & CS_NOCLOSE) ||
			((sys = GetSystemMenu(hwnd, FALSE)) && (GetMenuState(sys, SC_CLOSE, MF_BYCOMMAND) & (MF_GRAYED | MF_DISABLED))))
		pti->rgstate[5] = STATE_SYSTEM_UNAVAILABLE;
	return TRUE;
}

/******************************** scroll bars ********************************/

K95API("USER32", BOOL, GetScrollBarInfo, 12, (HWND hwnd, LONG idObject, PSCROLLBARINFO psbi))
{
	SCROLLINFO si;
	RECT cr, r;
	POINT o = { 0, 0 };
	LONG st;
	int bar, len, arrow, pixels, thumb, pos, range;
	BOOL vert;
	if (!psbi || psbi->cbSize != sizeof(SCROLLBARINFO) || !IsWindow(hwnd))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	st = GetWindowLongA(hwnd, GWL_STYLE);
	memset((BYTE*) psbi + sizeof(DWORD), 0, sizeof(SCROLLBARINFO) - sizeof(DWORD));
	if (idObject == OBJID_CLIENT)
	{
		char cls[16];
		if (!GetClassNameA(hwnd, cls, sizeof(cls)) || lstrcmpiA(cls, "ScrollBar"))
		{
			SetLastError(ERROR_INVALID_PARAMETER);   /* not a scroll bar control */
			return FALSE;
		}
		bar = SB_CTL;
		vert = (st & SBS_VERT) != 0;
		GetWindowRect(hwnd, &r);
	}
	else if (idObject == OBJID_VSCROLL || idObject == OBJID_HSCROLL)
	{
		vert = idObject == OBJID_VSCROLL;
		bar = vert ? SB_VERT : SB_HORZ;
		GetClientRect(hwnd, &cr);
		ClientToScreen(hwnd, &o);
		OffsetRect(&cr, o.x, o.y);
		/* Windows 95 puts window scroll bars right next to the client area, inside the client edge */
		if (vert)
			SetRect(&r, cr.right, cr.top, cr.right + GetSystemMetrics(SM_CXVSCROLL), cr.bottom);
		else
			SetRect(&r, cr.left, cr.bottom, cr.right, cr.bottom + GetSystemMetrics(SM_CYHSCROLL));
		if (GetWindowLongA(hwnd, GWL_EXSTYLE) & WS_EX_LEFTSCROLLBAR && vert)
			OffsetRect(&r, -(cr.right - cr.left) - (r.right - r.left), 0);
		if (!(st & (vert ? WS_VSCROLL : WS_HSCROLL)))
		{
			psbi->rcScrollBar = r;
			psbi->rgstate[0] = STATE_SYSTEM_INVISIBLE;
			return TRUE;
		}
	}
	else
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	psbi->rcScrollBar = r;
	si.cbSize = sizeof(si);
	si.fMask = SIF_ALL;
	if (!GetScrollInfo(hwnd, bar, &si))
		si.nMin = si.nMax = si.nPage = si.nPos = 0;
	len = vert ? r.bottom - r.top : r.right - r.left;
	arrow = GetSystemMetrics(vert ? SM_CYVSCROLL : SM_CXHSCROLL);
	if (2 * arrow > len)
		arrow = len / 2;
	psbi->dxyLineButton = arrow;
	pixels = len - 2 * arrow;
	range = si.nMax - si.nMin + 1;
	if (si.nPage)
		thumb = range > 0 ? MulDiv(pixels, si.nPage, range) : pixels;
	else
		thumb = GetSystemMetrics(vert ? SM_CYVTHUMB : SM_CXHTHUMB);
	if (thumb < 6)                        /* the shortest thumb 95 draws */
		thumb = 6;
	if (pixels < thumb || range <= 1 || (int) si.nPage >= range)
	{
		psbi->xyThumbTop = psbi->xyThumbBottom = 0;
		psbi->rgstate[2] = STATE_SYSTEM_INVISIBLE;     /* no thumb */
	}
	else
	{
		int span = range - (si.nPage ? (int) si.nPage : 1);
		pos = arrow + (span > 0 ? MulDiv(pixels - thumb, si.nPos - si.nMin, span) : 0);
		psbi->xyThumbTop = pos;
		psbi->xyThumbBottom = pos + thumb;
	}
	if (!IsWindowEnabled(hwnd))
		psbi->rgstate[0] |= STATE_SYSTEM_UNAVAILABLE;
	if (!IsWindowVisible(hwnd))
		psbi->rgstate[0] |= STATE_SYSTEM_INVISIBLE;
	return TRUE;
}

/******************************** combo / list boxes ********************************/

/* The list of a CBS_DROPDOWN / CBS_DROPDOWNLIST combo box: on Windows 95 a "ComboLBox" window that is a child of
 * the desktop, with no parent, owner or window-word link back to the combo box (measured). It belongs to the
 * combo box's thread, has the combo box's item count and the width of its dropped-down rectangle, and USER
 * creates it right after the combo box (the next window handle). A CBS_SIMPLE list is the combo box's child. */
static HWND find_combo_list(HWND combo)
{
	HWND w = NULL, best = NULL;
	DWORD tid = GetWindowThreadProcessId(combo, NULL), bestd = 0xffffffff;
	LRESULT count = SendMessageA(combo, CB_GETCOUNT, 0, 0);
	RECT dr;
	int width = -1;
	char cls[16];
	for (w = GetWindow(combo, GW_CHILD) ; w ; w = GetWindow(w, GW_HWNDNEXT))
		if (GetClassNameA(w, cls, sizeof(cls)) && !lstrcmpiA(cls, "ComboLBox"))
			return w;
	if (SendMessageA(combo, CB_GETDROPPEDCONTROLRECT, 0, (LPARAM) &dr))
		width = dr.right - dr.left;
	w = NULL;
	while ((w = FindWindowExA(NULL, w, "ComboLBox", NULL)) != NULL)
	{
		RECT r;
		DWORD d;
		if (GetWindowThreadProcessId(w, NULL) != tid || SendMessageA(w, LB_GETCOUNT, 0, 0) != count)
			continue;
		GetWindowRect(w, &r);
		if (width >= 0 && r.right - r.left != width)
			continue;
		d = (DWORD) (ULONG_PTR) w - (DWORD) (ULONG_PTR) combo;   /* created after the combo box: small positive */
		if (d < bestd)
		{
			bestd = d;
			best = w;
		}
	}
	return best;
}

K95API("USER32", BOOL, GetComboBoxInfo, 8, (HWND hwndCombo, PCOMBOBOXINFO pcbi))
{
	char cls[16];
	LONG st;
	RECT cr;
	if (!pcbi || pcbi->cbSize != sizeof(COMBOBOXINFO) || !IsWindow(hwndCombo) ||
			!GetClassNameA(hwndCombo, cls, sizeof(cls)) || lstrcmpiA(cls, "ComboBox"))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	st = GetWindowLongA(hwndCombo, GWL_STYLE);
	GetClientRect(hwndCombo, &cr);
	pcbi->hwndCombo = hwndCombo;
	pcbi->hwndItem = NULL;
	pcbi->hwndList = NULL;
	pcbi->stateButton = 0;
	pcbi->rcButton = cr;
	if ((st & 3) == CBS_SIMPLE)
	{
		SetRectEmpty(&pcbi->rcButton);
		pcbi->stateButton = STATE_SYSTEM_INVISIBLE;
	}
	else
	{
		/* the button sits inside the combo box's own 3D edge (Windows 98: (132,2)-(148,22) in a 150x24 client) */
		int ex = GetSystemMetrics(SM_CXEDGE), ey = GetSystemMetrics(SM_CYEDGE);
		SetRect(&pcbi->rcButton, cr.right - ex - GetSystemMetrics(SM_CXVSCROLL), cr.top + ey, cr.right - ex, cr.bottom - ey);
		if (SendMessageA(hwndCombo, CB_GETDROPPEDSTATE, 0, 0))
			pcbi->stateButton = STATE_SYSTEM_PRESSED;
	}
	/* the edit control of CBS_SIMPLE / CBS_DROPDOWN is a child; its rectangle is the item rectangle */
	{
		HWND c;
		for (c = GetWindow(hwndCombo, GW_CHILD) ; c ; c = GetWindow(c, GW_HWNDNEXT))
			if (GetClassNameA(c, cls, sizeof(cls)) && !lstrcmpiA(cls, "Edit"))
				pcbi->hwndItem = c;
	}
	if (pcbi->hwndItem)
	{
		RECT er;
		GetWindowRect(pcbi->hwndItem, &er);
		MapWindowPoints(NULL, hwndCombo, (POINT*) &er, 2);
		pcbi->rcItem = er;
	}
	else
	{
		pcbi->rcItem = cr;
		if ((st & 3) != CBS_SIMPLE)
			pcbi->rcItem.right = cr.right - GetSystemMetrics(SM_CXVSCROLL);
		InflateRect(&pcbi->rcItem, -3, -3);
		pcbi->hwndItem = NULL;         /* CBS_DROPDOWNLIST: no item window (Windows 98 returns NULL) */
	}
	pcbi->hwndList = find_combo_list(hwndCombo);
	return TRUE;
}

K95API("USER32", DWORD, GetListBoxInfo, 4, (HWND hwnd))
{
	RECT cr;
	LRESULT h;
	if (!IsWindow(hwnd))
		return 0;
	/* items per column: a single-column list box has them all in one column (Windows 98: 20 for 20 items) */
	if (!(GetWindowLongA(hwnd, GWL_STYLE) & LBS_MULTICOLUMN))
	{
		h = SendMessageA(hwnd, LB_GETCOUNT, 0, 0);
		return h == LB_ERR ? 0 : (DWORD) h;
	}
	GetClientRect(hwnd, &cr);
	h = SendMessageA(hwnd, LB_GETITEMHEIGHT, 0, 0);
	if (h <= 0 || h == LB_ERR)
		return 0;
	return (DWORD) ((cr.bottom - cr.top) / h);    /* items that fit in one column */
}

/********************************* menus *********************************/

K95API("USER32", BOOL, EndMenu, 0, (void))
{
	/* the thread's menu loop holds the capture on its owner window; WM_CANCELMODE ends it there */
	HWND cap = GetCapture();
	if (cap && GetWindowThreadProcessId(cap, NULL) == GetCurrentThreadId())
		SendMessageA(cap, WM_CANCELMODE, 0, 0);
	return TRUE;
}

#define MAX_MENUS 256
static struct menuinfo_slot { HMENU h; DWORD style; UINT cyMax; HBRUSH hbrBack; ULONG_PTR data; } menus[MAX_MENUS];
static LONG menus_lock;

static void mlock(void)   { while (InterlockedExchange(&menus_lock, 1)) Sleep(1); }
static void munlock(void) { InterlockedExchange(&menus_lock, 0); }

static struct menuinfo_slot* menu_slot(HMENU h, BOOL create)
{
	int i, freei = -1;
	for (i = 0 ; i < MAX_MENUS ; i++)
	{
		if (menus[i].h == h)
			return &menus[i];
		if (freei < 0 && (!menus[i].h || !IsMenu(menus[i].h)))
			freei = i;
	}
	if (!create || freei < 0)
		return NULL;
	memset(&menus[freei], 0, sizeof(menus[freei]));
	menus[freei].h = h;
	return &menus[freei];
}

static BOOL set_menu_info(HMENU h, LPCMENUINFO mi, int depth)
{
	struct menuinfo_slot* s;
	if (mi->fMask & MIM_HELPID)
		SetMenuContextHelpId(h, mi->dwContextHelpID);
	if (mi->fMask & (MIM_STYLE | MIM_MAXHEIGHT | MIM_BACKGROUND | MIM_MENUDATA))
	{
		mlock();
		s = menu_slot(h, TRUE);
		if (s)
		{
			if (mi->fMask & MIM_STYLE)
				s->style = mi->dwStyle;
			if (mi->fMask & MIM_MAXHEIGHT)
				s->cyMax = mi->cyMax;
			if (mi->fMask & MIM_BACKGROUND)
				s->hbrBack = mi->hbrBack;
			if (mi->fMask & MIM_MENUDATA)
				s->data = mi->dwMenuData;
		}
		munlock();
		if (!s)
		{
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return FALSE;
		}
	}
	if ((mi->fMask & MIM_APPLYTOSUBMENUS) && depth < 16)
	{
		int i, n = GetMenuItemCount(h);
		for (i = 0 ; i < n ; i++)
		{
			HMENU sub = GetSubMenu(h, i);
			if (sub)
				set_menu_info(sub, mi, depth + 1);
		}
	}
	return TRUE;
}

/* MNS_NOTIFYBYPOS: a menu choice comes as WM_MENUCOMMAND (wParam = item position, lParam = menu) instead of
 * WM_COMMAND. Windows 95's menu loop posts WM_COMMAND with the item id only, so for a thread that set the style two
 * thread hooks do it: the last item highlighted (WM_MENUSELECT, sent during the menu loop) gives menu and
 * position, and the menu's WM_COMMAND for that id is rewritten as it is taken from the queue. */
#ifndef MNS_NOTIFYBYPOS
#define MNS_NOTIFYBYPOS 0x08000000
#endif
#ifndef WM_MENUCOMMAND
#define WM_MENUCOMMAND 0x0126
#endif

static int nbp_find(k95_proc* p, DWORD tid)
{
	int i;
	for (i = 0 ; i < 8 ; i++)
		if (p->nbp[i].tid == tid)
			return i;
	return -1;
}

static BOOL menu_notifies_by_pos(HMENU m)
{
	struct menuinfo_slot* s;
	BOOL r;
	mlock();
	s = menu_slot(m, FALSE);
	r = s && (s->style & MNS_NOTIFYBYPOS);
	munlock();
	return r;
}

static LRESULT CALLBACK nbp_call(int code, WPARAM wp, LPARAM lp)
{
	k95_proc* p = k95_get_proc();
	int i = p ? nbp_find(p, GetCurrentThreadId()) : -1;
	if (code == HC_ACTION && i >= 0)
	{
		CWPSTRUCT* c = (CWPSTRUCT*) lp;
		if (c->message == WM_MENUSELECT && c->lParam && HIWORD(c->wParam) != 0xFFFF && !(HIWORD(c->wParam) & MF_POPUP))
		{
			p->nbp[i].menu = (HMENU) c->lParam;
			p->nbp[i].id = LOWORD(c->wParam);
		}
	}
	return CallNextHookEx(i >= 0 ? p->nbp[i].call : NULL, code, wp, lp);
}

static LRESULT CALLBACK nbp_get(int code, WPARAM wp, LPARAM lp)
{
	k95_proc* p = k95_get_proc();
	int i = p ? nbp_find(p, GetCurrentThreadId()) : -1;
	if (code == HC_ACTION && i >= 0)
	{
		MSG* m = (MSG*) lp;
		/* a menu's command: HIWORD(wParam) 0 and no control window */
		if (m->message == WM_COMMAND && HIWORD(m->wParam) == 0 && !m->lParam && p->nbp[i].menu &&
				LOWORD(m->wParam) == p->nbp[i].id && IsMenu(p->nbp[i].menu) && menu_notifies_by_pos(p->nbp[i].menu))
		{
			int n = GetMenuItemCount(p->nbp[i].menu), k;
			for (k = 0 ; k < n ; k++)
				if (GetMenuItemID(p->nbp[i].menu, k) == p->nbp[i].id)
				{
					/* Windows 98/ME layout (measured, and in Microsoft's documentation): position in the high
					 * word, item id in the low word; lParam the menu (98 itself passes an unusable value there) */
					m->message = WM_MENUCOMMAND;
					m->wParam = MAKELONG(p->nbp[i].id, k);
					m->lParam = (LPARAM) p->nbp[i].menu;
					break;
				}
			if (wp == PM_REMOVE)
				p->nbp[i].menu = NULL;
		}
	}
	return CallNextHookEx(i >= 0 ? p->nbp[i].get : NULL, code, wp, lp);
}

/* the hooks for the calling thread, once */
static void nbp_install(void)
{
	k95_proc* p = k95_get_proc();
	DWORD tid = GetCurrentThreadId();
	int i;
	if (!p)
		return;
	EnterCriticalSection(&p->cs);
	if (nbp_find(p, tid) < 0 && (i = nbp_find(p, 0)) >= 0)
	{
		p->nbp[i].tid = tid;
		p->nbp[i].menu = NULL;
		p->nbp[i].call = SetWindowsHookExA(WH_CALLWNDPROC, nbp_call, NULL, tid);
		p->nbp[i].get = SetWindowsHookExA(WH_GETMESSAGE, nbp_get, NULL, tid);
	}
	LeaveCriticalSection(&p->cs);
}

/* a thread's hooks end with the thread (kexbases' thread detach would be better; the slot is reused when the
 * thread id is free again - checked here) */
static void nbp_cleanup(void)
{
	k95_proc* p = k95_get_proc();
	int i;
	if (!p)
		return;
	EnterCriticalSection(&p->cs);
	for (i = 0 ; i < 8 ; i++)
		if (p->nbp[i].tid && p->nbp[i].tid != GetCurrentThreadId())
		{
			HANDLE t = kexOpenThread(SYNCHRONIZE, FALSE, p->nbp[i].tid);   /* KernelEx core: 95 has no OpenThread */
			if (t)
				CloseHandle(t);
			else
				memset(&p->nbp[i], 0, sizeof(p->nbp[i]));      /* that thread is gone (and its hooks with it) */
		}
	LeaveCriticalSection(&p->cs);
}

K95API("USER32", BOOL, SetMenuInfo, 8, (HMENU hmenu, LPCMENUINFO lpcmi))
{
	BOOL r;
	if (!lpcmi || lpcmi->cbSize != sizeof(MENUINFO) || !IsMenu(hmenu))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	r = set_menu_info(hmenu, lpcmi, 0);
	if (r && (lpcmi->fMask & MIM_STYLE) && (lpcmi->dwStyle & MNS_NOTIFYBYPOS))
	{
		nbp_cleanup();
		nbp_install();
	}
	return r;
}

K95API("USER32", BOOL, GetMenuInfo, 8, (HMENU hmenu, LPMENUINFO lpmi))
{
	struct menuinfo_slot* s;
	if (!lpmi || lpmi->cbSize != sizeof(MENUINFO) || !IsMenu(hmenu))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	mlock();
	s = menu_slot(hmenu, FALSE);
	if (lpmi->fMask & MIM_STYLE)
		lpmi->dwStyle = s ? s->style : 0;
	if (lpmi->fMask & MIM_MAXHEIGHT)
		lpmi->cyMax = s ? s->cyMax : 0;
	if (lpmi->fMask & MIM_BACKGROUND)
		lpmi->hbrBack = s ? s->hbrBack : NULL;
	if (lpmi->fMask & MIM_MENUDATA)
		lpmi->dwMenuData = s ? s->data : 0;
	munlock();
	if (lpmi->fMask & MIM_HELPID)
		lpmi->dwContextHelpID = GetMenuContextHelpId(hmenu);
	return TRUE;
}

K95API("USER32", BOOL, GetMenuBarInfo, 16, (HWND hwnd, LONG idObject, LONG idItem, PMENUBARINFO pmbi))
{
	HMENU menu;
	RECT r;
	int i, n;
	if (!pmbi || pmbi->cbSize != sizeof(MENUBARINFO) || !IsWindow(hwnd) || idItem < 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	memset((BYTE*) pmbi + sizeof(DWORD), 0, sizeof(MENUBARINFO) - sizeof(DWORD));
	if (idObject == OBJID_MENU)
	{
		LONG st = GetWindowLongA(hwnd, GWL_STYLE);
		menu = (st & WS_CHILD) ? NULL : GetMenu(hwnd);
		if (!menu || !IsMenu(menu))
		{
			SetLastError(ERROR_INVALID_MENU_HANDLE);
			return FALSE;
		}
		n = GetMenuItemCount(menu);
		if (idItem > n)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		if (idItem)
			GetMenuItemRect(hwnd, menu, idItem - 1, &pmbi->rcBar);
		else
		{
			/* the whole bar: across the window inside the frame, from the first item row to the last */
			RECT wr;
			int cx, cy;
			SetRectEmpty(&r);
			for (i = 0 ; i < n ; i++)
			{
				RECT ir;
				if (GetMenuItemRect(hwnd, menu, i, &ir))
					UnionRect(&r, &r, &ir);
			}
			GetWindowRect(hwnd, &wr);
			frame_size(hwnd, &cx, &cy);
			r.left = wr.left + cx;
			r.right = wr.right - cx;
			pmbi->rcBar = r;
		}
	}
	else if (idObject == OBJID_SYSMENU)
	{
		RECT wr;
		int cx, cy;
		menu = GetSystemMenu(hwnd, FALSE);
		if (!menu)
		{
			SetLastError(ERROR_INVALID_MENU_HANDLE);
			return FALSE;
		}
		/* the window icon at the top left inside the frame, one caption button in size (Windows 98: (4,4)-(22,22)) */
		GetWindowRect(hwnd, &wr);
		frame_size(hwnd, &cx, &cy);
		SetRect(&pmbi->rcBar, wr.left + cx, wr.top + cy, wr.left + cx + GetSystemMetrics(SM_CXSIZE),
				wr.top + cy + GetSystemMetrics(SM_CYSIZE));
	}
	else if (idObject == OBJID_CLIENT)
	{
		/* hwnd is a popup menu window (#32768) */
		menu = (HMENU) SendMessageA(hwnd, MN_GETHMENU, 0, 0);
		if (!menu)
		{
			SetLastError(ERROR_INVALID_MENU_HANDLE);
			return FALSE;
		}
		if (idItem)
			GetMenuItemRect(NULL, menu, idItem - 1, &pmbi->rcBar);
		else
			GetWindowRect(hwnd, &pmbi->rcBar);
		pmbi->hwndMenu = hwnd;
	}
	else
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	pmbi->hMenu = menu;
	return TRUE;
}

/******************************* system metrics *******************************/

/* The wheel on Windows 95: 95's USER knows no wheel. Microsoft's IntelliPoint driver for 95 runs a window of class
 * "MouseZ", title "Magellan MSWHEEL", which answers the registered messages "MSH_WHEELSUPPORT_MSG" (wheel present)
 * and "MSH_SCROLL_LINES_MSG" (lines per notch) - the public zmouse.h interface. 98's USER answers
 * SM_MOUSEWHEELPRESENT and SPI_GETWHEELSCROLLLINES itself (default 3 lines, HKCU\Control Panel\Desktop\
 * WheelScrollLines). */
static HWND mswheel_window(void)
{
	return FindWindowA("MouseZ", "Magellan MSWHEEL");
}

static BOOL mswheel_ask(const char* msg, DWORD* out)
{
	HWND w = mswheel_window();
	UINT m;
	DWORD r = 0;
	if (!w || !(m = RegisterWindowMessageA(msg)))
		return FALSE;
	if (!SendMessageTimeoutA(w, m, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &r))
		return FALSE;
	*out = r;
	return TRUE;
}

static LONG wheel_lines_set = -1;      /* kexbases is shared: one value for the session, as USER's own */

/* SPI_GETWHEELSCROLLLINES for 95 (SystemParametersInfo_fix.c): the value set this session, else the registry,
 * else IntelliPoint's, else 98's default 3 - reasoned, verify/k98mon.c */
extern "C" UINT k95_wheel_scroll_lines(void)
{
	char buf[16];
	DWORD type, n = sizeof(buf), v;
	HKEY k;
	if (wheel_lines_set >= 0)
		return (UINT) wheel_lines_set;
	if (RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Desktop", 0, KEY_READ, &k) == ERROR_SUCCESS)
	{
		LONG r = RegQueryValueExA(k, "WheelScrollLines", NULL, &type, (BYTE*) buf, &n);
		RegCloseKey(k);
		if (r == ERROR_SUCCESS && type == REG_SZ && n && buf[0] >= '0' && buf[0] <= '9')
		{
			buf[sizeof(buf) - 1] = 0;
			/* strtoul, not atoi: "4294967295" is WHEEL_PAGESCROLL, which atoi would clip to 7FFFFFFFh */
			return (UINT) strtoul(buf, NULL, 10);
		}
	}
	if (mswheel_ask("MSH_SCROLL_LINES_MSG", &v))
		return v;
	return 3;
}

/* SPI_SETWHEELSCROLLLINES for 95: kept for the session, written as 98 writes it with SPIF_UPDATEINIFILE */
extern "C" BOOL k95_set_wheel_scroll_lines(UINT lines, UINT fWinIni)
{
	wheel_lines_set = (LONG) lines;
	if (fWinIni & SPIF_UPDATEINIFILE)
	{
		HKEY k;
		char buf[16];
		wsprintfA(buf, "%u", lines);
		if (RegCreateKeyA(HKEY_CURRENT_USER, "Control Panel\\Desktop", &k) == ERROR_SUCCESS)
		{
			RegSetValueExA(k, "WheelScrollLines", 0, REG_SZ, (const BYTE*) buf, lstrlenA(buf) + 1);
			RegCloseKey(k);
		}
	}
	if (fWinIni & SPIF_SENDCHANGE)
		SendMessageTimeoutA(HWND_BROADCAST, WM_SETTINGCHANGE, SPI_SETWHEELSCROLLLINES, 0, SMTO_ABORTIFHUNG, 1000, NULL);
	return TRUE;
}

/* GetSystemMetrics: Windows 95 answers 0 for the indices Windows 98 added (75-81). For programs KernelEx runs, they
 * answer as on a one-display 98 (the values multimon.h's own stubs give): SM_XVIRTUALSCREEN/SM_YVIRTUALSCREEN 0,
 * SM_CXVIRTUALSCREEN/SM_CYVIRTUALSCREEN the screen size, SM_CMONITORS 1, SM_SAMEDISPLAYFORMAT TRUE;
 * SM_MOUSEWHEELPRESENT from IntelliPoint's wheel window (0 without it, as 95's mouse driver reports no wheel).
 * Every other index - and any of these, should 95's USER ever answer it - is 95's own. Before, multimon.h-built
 * programs saw the monitor functions (KernelEx fills them in) and then 0 monitors. verify/k98mon.c */
K95API("USER32", int, GetSystemMetrics, 4, (int nIndex))
{
	int r = GetSystemMetrics(nIndex);
	DWORD v;
	if (r || nIndex < SM_MOUSEWHEELPRESENT || nIndex > SM_SAMEDISPLAYFORMAT)
		return r;
	switch (nIndex)
	{
	case SM_MOUSEWHEELPRESENT:
		return mswheel_ask("MSH_WHEELSUPPORT_MSG", &v) && v ? TRUE : FALSE;
	case SM_CXVIRTUALSCREEN:
		return GetSystemMetrics(SM_CXSCREEN);
	case SM_CYVIRTUALSCREEN:
		return GetSystemMetrics(SM_CYSCREEN);
	case SM_CMONITORS:
	case SM_SAMEDISPLAYFORMAT:
		return 1;
	default:                    /* SM_XVIRTUALSCREEN, SM_YVIRTUALSCREEN */
		return 0;
	}
}

/* EnumDisplaySettingsA: Windows 95's takes no device name and answers ENUM_CURRENT_SETTINGS / ENUM_REGISTRY_SETTINGS
 * with TRUE and garbage (measured, verify/k98mon.c: "0x15829x16248"); 98 SE takes "\\.\Display1" in any case and
 * gives the mode in use. Programs get the same answers as from EnumDisplaySettingsExA (common/k95imp.c). */
K95API("USER32", BOOL, EnumDisplaySettingsA, 12, (LPCSTR lpszDeviceName, DWORD iModeNum, LPDEVMODEA lpDevMode))
{
	return EnumDisplaySettingsExA(lpszDeviceName, iModeNum, lpDevMode, 0);
}

/******************************** mouse points ********************************/

/* GetMouseMovePoints: 98's USER32 exports it (5 arguments; KernelEx's GetMouseMovePointsEx calls it on 98). 98 keeps
 * a history of the last 64 mouse positions; 95's USER keeps none and gives a program no way to see the mouse
 * moves of other windows, so no history can be built. Measured on 98 SE (verify/k98u32n.c), whose history held no
 * point the probe asked for: a point that is not in the history gives -1, any buffer count (0, 64, 65, -1); a cbSize
 * other than sizeof(MOUSEMOVEPOINT) and any resolution other than GMMP_USE_DISPLAY_POINTS (high resolution too)
 * give 87 as the return value; the last error is never changed. Here every valid call is "not in the history". */
#ifndef GMMP_USE_DISPLAY_POINTS
#define GMMP_USE_DISPLAY_POINTS 1
#define GMMP_USE_HIGH_RESOLUTION_POINTS 2
#endif
#ifndef ERROR_POINT_NOT_FOUND
#define ERROR_POINT_NOT_FOUND 1171
#endif
K95API("USER32", int, GetMouseMovePoints, 20, (UINT cbSize, LPMOUSEMOVEPOINT lppt, LPMOUSEMOVEPOINT lpptBuf,
		int nBufPoints, DWORD resolution))
{
	if (cbSize != sizeof(MOUSEMOVEPOINT) || resolution != GMMP_USE_DISPLAY_POINTS)
		return ERROR_INVALID_PARAMETER;
	return -1;
}

/********************************* power thunks *********************************/

/* 98's USER32 exports four thunks into 16-bit USER's OnNow power code (argument counts from their export entries:
 * 0, 0, 2 and 1). Windows 95 has no OnNow power management: no sleep has started, no resume was automatic, and
 * there is no idle timer to touch. Measured on 98 SE (verify/k98u32n.c): HasSystemSleepStarted and
 * UserIsSystemResumeAutomatic 0, as here. UserSetDeviceHoldState answers 5863 (16E7h) for (0, 0) and (0, 1) in
 * every 98 SE run (two fresh boots), again after Sleep(1000), from a 4 KB deeper stack and on a new thread - a
 * repeatable answer, so it is given here for every argument (other arguments not measured). UserTickleTimer(0) and
 * (1) answer a millisecond clock on 98 SE (16120/16124 in one boot, 30181/30186 in another, 1010 more after
 * Sleep(1000), the same value for 0 and 1 a moment apart) and 0 for 2 and 3. The probe's "clock:" lines (s98g, one
 * boot) show GetTickCount minus exactly 131072 (20000h), twice 0.9 s apart, growing 501 ms over Sleep(500) and not
 * reset by a mouse move or a key press - not an idle timer. Parity round 14 (s98z, the probe's "clock late:" line at
 * an uptime of 231235 ms): the value was 34627 = GetTickCount - 196608, the low 16 bits of GetTickCount (in every
 * earlier boot the uptime lay between 131072 and 196607 ms, where both readings agree). So UserTickleTimer(0) and
 * (1) answer GetTickCount's low word, 2 and 3 answer 0, as measured; other arguments are not measured and answer 0.
 * None of them changes the last error. */
K95API("USER32", BOOL, HasSystemSleepStarted, 0, (void))
{
	return FALSE;
}

K95API("USER32", BOOL, UserIsSystemResumeAutomatic, 0, (void))
{
	return FALSE;
}

K95API("USER32", DWORD, UserSetDeviceHoldState, 8, (DWORD a, DWORD b))
{
	return 5863;
}

K95API("USER32", DWORD, UserTickleTimer, 4, (DWORD a))
{
	return a <= 1 ? (GetTickCount() & 0xFFFF) : 0;
}

/******************************** clipboard ********************************/

/* the change count KernelEx's clipboard viewer in MPREXE keeps (core/main.cpp); 0 if it is not running */
K95API("USER32", DWORD, GetClipboardSequenceNumber, 0, (void))
{
	return kexK95ClipboardSequence();
}

/******************************** BlockInput ********************************/

/* Windows 95 has no BlockInput. While a journal playback hook is installed, Windows ignores the keyboard and the
 * mouse (documented journal behaviour); Ctrl+Esc and Ctrl+Alt+Del cancel the hook (WM_CANCELJOURNAL), and it goes
 * away with the process - so input can never stay locked. A thread of the calling process holds the hook; it
 * plays back only a mouse move to where the cursor already is, once a second, and ends when BlockInput(FALSE)
 * is called or the thread that blocked input ends (as on Windows 98/NT). */
static LRESULT CALLBACK block_proc(int code, WPARAM wp, LPARAM lp)
{
	k95_proc* p = k95_get_proc();          /* the hook runs in this process's hook thread */
	if (!p)
		return 0;
	if (code == HC_GETNEXT)
	{
		EVENTMSG* e = (EVENTMSG*) lp;
		POINT pt;
		DWORD now = GetTickCount();
		GetCursorPos(&pt);
		e->message = WM_MOUSEMOVE;
		e->paramL = pt.x;
		e->paramH = pt.y;
		e->time = now;
		e->hwnd = NULL;
		if (!p->block_next)
			p->block_next = now + 1000;
		return (LONG) (p->block_next - now) > 0 ? (LRESULT) (p->block_next - now) : 0;
	}
	if (code == HC_SKIP)
		p->block_next = 0;
	return 0;
}

static DWORD WINAPI block_thread_proc(LPVOID param)
{
	HANDLE caller = (HANDLE) param;
	HHOOK hook;
	MSG m;
	HMODULE self;
	m.message = 0;
	self = GetModuleHandleA("KEXBASES.DLL");
	PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE);         /* a message queue for the quit message */
	hook = SetWindowsHookExA(WH_JOURNALPLAYBACK, block_proc, self, 0);
	if (hook)
	{
		for (;;)
		{
			DWORD r = MsgWaitForMultipleObjects(caller ? 1 : 0, &caller, FALSE, INFINITE, QS_ALLINPUT);
			if (caller && r == WAIT_OBJECT_0)
				break;                                     /* the thread that blocked input ended */
			while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
			{
				if (m.message == WM_QUIT || m.message == WM_CANCELJOURNAL)
					goto done;
				DispatchMessageA(&m);
			}
		}
done:
		if (m.message != WM_CANCELJOURNAL)
			UnhookWindowsHookEx(hook);
	}
	if (caller)
		CloseHandle(caller);
	return 0;
}

K95API("USER32", BOOL, BlockInput, 4, (BOOL fBlockIt))
{
	k95_proc* p = k95_get_proc();
	DWORD code = STILL_ACTIVE;
	if (!p)
		return FALSE;
	EnterCriticalSection(&p->cs);
	/* a hook thread that ended (journal cancelled, caller gone) no longer blocks */
	if (p->block_thread && GetExitCodeThread(p->block_thread, &code) && code != STILL_ACTIVE)
	{
		CloseHandle(p->block_thread);
		p->block_thread = NULL;
	}
	if (fBlockIt)
	{
		HANDLE caller = NULL;
		if (p->block_thread)
		{
			LeaveCriticalSection(&p->cs);
			return p->block_caller == GetCurrentThreadId();   /* already blocked */
		}
		DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &caller, SYNCHRONIZE, FALSE, 0);
		p->block_thread = CreateThread(NULL, 0, block_thread_proc, caller, 0, &p->block_tid);
		p->block_caller = GetCurrentThreadId();
		if (!p->block_thread && caller)
			CloseHandle(caller);
	}
	else if (p->block_thread)
	{
		PostThreadMessageA(p->block_tid, WM_QUIT, 0, 0);
		WaitForSingleObject(p->block_thread, 5000);
		CloseHandle(p->block_thread);
		p->block_thread = NULL;
	}
	LeaveCriticalSection(&p->cs);
	return fBlockIt ? p->block_thread != NULL : TRUE;
}

/******************************** devices ********************************/

/* Windows 95 sends WM_DEVICECHANGE for volumes and ports to all top-level windows without registration; device
 * interface notifications (DBT_DEVTYP_DEVICEINTERFACE / DBT_DEVTYP_HANDLE) do not exist there. Registration
 * succeeds so programs start; the broadcast notifications arrive as before. */
typedef struct { DWORD magic; HANDLE recipient; } devnotify;

K95API("USER32", HANDLE, RegisterDeviceNotificationA, 12, (HANDLE hRecipient, LPVOID NotificationFilter, DWORD Flags))
{
	DEV_BROADCAST_HDR* h = (DEV_BROADCAST_HDR*) NotificationFilter;
	devnotify* d;
	if (!hRecipient || !h || h->dbch_size < sizeof(DEV_BROADCAST_HDR) || (Flags & ~5))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	if (!(Flags & 1) && !IsWindow((HWND) hRecipient))    /* DEVICE_NOTIFY_WINDOW_HANDLE = 0 */
	{
		SetLastError(ERROR_INVALID_WINDOW_HANDLE);
		return NULL;
	}
	d = (devnotify*) HeapAlloc(GetProcessHeap(), 0, sizeof(devnotify));
	if (!d)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	d->magic = 0x4B393544;   /* "D59K" */
	d->recipient = hRecipient;
	return (HANDLE) d;
}

K95API("USER32", BOOL, UnregisterDeviceNotification, 4, (HANDLE Handle))
{
	devnotify* d = (devnotify*) Handle;
	if (!d || IsBadReadPtr(d, sizeof(*d)) || d->magic != 0x4B393544)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	d->magic = 0;
	HeapFree(GetProcessHeap(), 0, d);
	return TRUE;
}

/***************************** message-only windows *****************************/

/* Windows 98 USER takes HWND_MESSAGE as a parent and keeps such windows under a hidden message-window root; Windows
 * 95 USER rejects that parent, so CreateWindowEx fails (Opera 12 then quits silently, Pixelformer in Windows XP
 * mode reports "Clipboard handler creation failed"). Measured on Windows 98 SE + KernelEx 4.5.2 (verify/k98msgw.c),
 * for a window created with HWND_MESSAGE and a top-level style: never visible, also after ShowWindow; not listed
 * by EnumWindows or EnumChildWindows(desktop); found by FindWindow and by FindWindowEx(NULL, ...) by class; broadcasts
 * do not reach it; sent and posted messages do; GetParent is NULL; GetAncestor(GA_PARENT) is the root, GA_ROOT and
 * GA_ROOTOWNER the window itself; FindWindowEx(HWND_MESSAGE, ...) returns NULL. Its style is that of a top-level
 * window: WS_CLIPSIBLINGS added, WS_CAPTION added unless WS_POPUP, WS_EX_WINDOWEDGE with a caption or frame (style 0
 * -> 04C00000/00000100), WS_VISIBLE kept as given; its size is held to the minimum tracking size of a captioned
 * window (100x50 -> 112x50); the position is the one given. (98 itself faults in USER.EXE when a child of such a
 * window is destroyed or one is created with WS_CHILD.)
 * Here: each thread that creates one gets a hidden root window (class KexMessageRoot95, never shown, titled with the
 * thread id, at 0,0) and the window becomes its child - so it is invisible, not enumerated and gets no broadcasts.
 * It is created with the style 98 gives it, but WS_CHILD instead of WS_POPUP, and the size 98 gives it; a window
 * property (k95_msgwnd_atom) keeps what differs, so GetWindowLong/SetWindowLong (User32/thuni_layer.c) show and take
 * 98's style. SetParent(hwnd, HWND_MESSAGE) moves a window under the root the same way and SetParent back takes it
 * out (User32/SetParent_fix.c). GetParent, GetAncestor (User32/GetAncestor.c), FindWindowA and FindWindowExA give
 * 98's answers, and
 * EnumWindows, EnumThreadWindows, EnumChildWindows(desktop), FindWindow(Ex) never return the roots themselves.
 * Left different: GetWindow/GetTopWindow walks of the top-level list see the roots, GetWindowInfo (common/k95imp.c)
 * and the CREATESTRUCT of WM_NCCREATE/WM_CREATE show the real child style, hMenu is taken as a control id, and
 * EnumProps lists the window's KexMessageWindow95 property. */

#define K95_HWND_MESSAGE ((HWND) -3)
static const char msgroot_class[] = "KexMessageRoot95";

/* the property of a message-only window: K95_MW_ON | what 98 shows that the real (child) window cannot have */
#define K95_MW_ON 1
#define K95_MW_POPUP 2          /* WS_POPUP (the real window has WS_CHILD instead) */
#define K95_MW_APPWINDOW 4      /* WS_EX_APPWINDOW (dropped from the real window) */
#define K95_MW_CHILD 8          /* the program asked for WS_CHILD: shown as it is */

/* a global atom: windows and atoms are system-wide on 9x, like kexbases' data */
static ATOM msgwnd_atom;

static ATOM k95_msgwnd_atom(void)
{
	if (!msgwnd_atom)
		msgwnd_atom = GlobalAddAtomA("KexMessageWindow95");
	return msgwnd_atom;
}

extern "C" BOOL k95_is_message_root(HWND hwnd)
{
	char c[sizeof(msgroot_class) + 1];
	return hwnd && GetClassNameA(hwnd, c, sizeof(c)) == sizeof(msgroot_class) - 1 && !lstrcmpA(c, msgroot_class);
}

/* the property of a message-only window (still a child of a root), else 0 */
static DWORD msgwnd_kind(HWND hwnd)
{
	DWORD kind;
	if (!msgwnd_atom)
		return 0;   /* no message-only window yet */
	kind = (DWORD) GetPropA(hwnd, MAKEINTATOM(msgwnd_atom));
	if (!(kind & K95_MW_ON) || !k95_is_message_root(GetParent(hwnd)))
		return 0;
	return kind;
}

/* the window is a root or lies below one */
static BOOL under_message_root(HWND hwnd)
{
	int depth = 0;
	while (hwnd && depth++ < 256)
	{
		if (!(GetWindowLongA(hwnd, GWL_STYLE) & WS_CHILD))
			return k95_is_message_root(hwnd);
		hwnd = GetParent(hwnd);
	}
	return FALSE;
}

/* GWL_STYLE / GWL_EXSTYLE value of the real window -> what 98 shows */
static LONG msgwnd_virtual(int nIndex, LONG real, DWORD kind)
{
	if (nIndex == GWL_STYLE && !(kind & K95_MW_CHILD))
		return (real & ~WS_CHILD) | ((kind & K95_MW_POPUP) ? WS_POPUP : 0);
	if (nIndex == GWL_EXSTYLE && (kind & K95_MW_APPWINDOW))
		return real | WS_EX_APPWINDOW;
	return real;
}

/* GetWindowLongA (User32/thuni_layer.c) on Windows 95, for GWL_STYLE and GWL_EXSTYLE */
extern "C" LONG k95_msgwnd_get(HWND hwnd, int nIndex, LONG real)
{
	DWORD kind;
	if (!msgwnd_atom || (nIndex == GWL_STYLE && !(real & WS_CHILD)))
		return real;
	if (!(kind = msgwnd_kind(hwnd)))
		return real;
	return msgwnd_virtual(nIndex, real, kind);
}

/* SetWindowLongA (User32/thuni_layer.c) on Windows 95: *value becomes what the real window gets; returns the kind
 * the old value has to be shown with (0: not a message-only window, nothing changed) */
extern "C" DWORD k95_msgwnd_set(HWND hwnd, int nIndex, LONG* value)
{
	DWORD kind, nk;
	if ((nIndex != GWL_STYLE && nIndex != GWL_EXSTYLE) || !(kind = msgwnd_kind(hwnd)))
		return 0;
	nk = kind;
	if (nIndex == GWL_STYLE)
	{
		nk &= ~(K95_MW_POPUP | K95_MW_CHILD);
		if (*value & WS_CHILD)
			nk |= K95_MW_CHILD;
		else if (*value & WS_POPUP)
			nk |= K95_MW_POPUP;
		*value = (*value & ~WS_POPUP) | WS_CHILD;
	}
	else
	{
		nk &= ~K95_MW_APPWINDOW;
		if (*value & WS_EX_APPWINDOW)
			nk |= K95_MW_APPWINDOW;
		*value &= ~WS_EX_APPWINDOW;
	}
	if (nk != kind)
		SetPropA(hwnd, MAKEINTATOM(msgwnd_atom), (HANDLE) nk);
	return kind;
}

extern "C" LONG k95_msgwnd_shown(int nIndex, LONG real, DWORD kind)
{
	return msgwnd_virtual(nIndex, real, kind);
}

/* the calling thread's root (a window's children must belong to the parent's thread to keep input separate) */
static HWND message_root(void)
{
	char title[16];
	HWND root;
	WNDCLASSA wc;
	HINSTANCE self = GetModuleHandleA(NULL);
	wsprintfA(title, "%08lx", GetCurrentThreadId());
	root = FindWindowA(msgroot_class, title);
	if (root && GetWindowThreadProcessId(root, NULL) == GetCurrentThreadId())
		return root;
	if (!GetClassInfoA(self, msgroot_class, &wc))
	{
		memset(&wc, 0, sizeof(wc));
		wc.lpfnWndProc = DefWindowProcA;
		wc.hInstance = self;
		wc.lpszClassName = msgroot_class;
		if (!RegisterClassA(&wc) && !GetClassInfoA(self, msgroot_class, &wc))   /* another thread may have won */
			return NULL;
	}
	return CreateWindowExA(WS_EX_TOOLWINDOW, msgroot_class, title, WS_POPUP, 0, 0, 0, 0, NULL, NULL, self, NULL);
}

/* also used by CreateWindowExW (User32/thuni_layer.c) on Windows 95 */
extern "C" HWND k95_create_message_window(DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle,
	int x, int y, int nWidth, int nHeight, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam)
{
	HWND root = message_root(), h;
	DWORD kind = K95_MW_ON;
	if (!root || !k95_msgwnd_atom())
		return NULL;
	if (dwStyle & WS_CHILD)
		kind |= K95_MW_CHILD;   /* 98 faults on these; keep the style as asked */
	else
	{
		/* CW_USEDEFAULT: 98 places and sizes the window like a top-level one, from USER's one cascade counter,
		 * which it also advances (measured, verify/k98msgw.c: 480x321 on a 640x452 work area; 0,0 then 22,22 in one
		 * run, 88,88 then 0,0 and the next top-level windows 22,22 and 44,44 in another - y is ignored as for a
		 * top-level window). 95's USER has the same rule for top-level windows: a hidden top-level window of the
		 * same style, created and destroyed at once, gets the rectangle and advances the counter the same way. */
		if (x == (int) CW_USEDEFAULT || y == (int) CW_USEDEFAULT || nWidth == (int) CW_USEDEFAULT
			|| nHeight == (int) CW_USEDEFAULT)
		{
			RECT r;
			DWORD err = GetLastError();   /* the helper window leaves nothing of its own behind */
			HWND t = CreateWindowExA(dwExStyle & ~(WS_EX_APPWINDOW | WS_EX_TOPMOST), msgroot_class, NULL,
				dwStyle & ~WS_VISIBLE, x, y, nWidth, nHeight, NULL, NULL, GetModuleHandleA(NULL), NULL);
			if (t && GetWindowRect(t, &r))
			{
				x = r.left;
				y = r.top;
				nWidth = r.right - r.left;
				nHeight = r.bottom - r.top;
			}
			if (t)
				DestroyWindow(t);
			SetLastError(err);
		}
		/* a top-level window's style, as USER gives it (98 measured above) */
		dwStyle |= WS_CLIPSIBLINGS;
		if (dwStyle & WS_POPUP)
			kind |= K95_MW_POPUP;
		else
			dwStyle |= WS_CAPTION;
		if ((dwExStyle & WS_EX_DLGMODALFRAME) || (!(dwExStyle & WS_EX_STATICEDGE) && (dwStyle & (WS_DLGFRAME | WS_THICKFRAME))))
			dwExStyle |= WS_EX_WINDOWEDGE;
		else
			dwExStyle &= ~WS_EX_WINDOWEDGE;
		if (dwExStyle & WS_EX_APPWINDOW)
			kind |= K95_MW_APPWINDOW;
		/* a top-level window that is not a popup, or has a sizing frame, is held to the tracking size limits, as
		 * USER does at creation (98: 100 wide -> 112): with a caption the minimum tracking size, else twice the
		 * frame - the sizing border only, without the caption (the rule Wine documents); a tool window's small
		 * caption is not held to the minimum tracking size (98: WS_EX_TOOLWINDOW 10x10 stays 10x10, which twice
		 * its frame allows and twice the frame with the caption would not) */
		if (!(kind & K95_MW_POPUP) || (dwStyle & WS_THICKFRAME))
		{
			int minx, miny, maxx = GetSystemMetrics(SM_CXMAXTRACK), maxy = GetSystemMetrics(SM_CYMAXTRACK);
			if ((dwStyle & WS_CAPTION) && !(dwExStyle & WS_EX_TOOLWINDOW))
			{
				minx = GetSystemMetrics(SM_CXMINTRACK);
				miny = GetSystemMetrics(SM_CYMINTRACK);
			}
			else
			{
				RECT rc = { 0, 0, 0, 0 };
				AdjustWindowRectEx(&rc, (dwStyle & ~WS_CHILD) | WS_POPUP, FALSE, dwExStyle);
				minx = 2 * rc.right;
				miny = 2 * rc.bottom;
			}
			nWidth = nWidth < minx ? minx : nWidth > maxx ? maxx : nWidth;
			nHeight = nHeight < miny ? miny : nHeight > maxy ? maxy : nHeight;
		}
		dwStyle = (dwStyle & ~WS_POPUP) | WS_CHILD;
	}
	x = x == (int) CW_USEDEFAULT ? 0 : x;   /* a child (or no top-level answer): what USER gives a child */
	y = y == (int) CW_USEDEFAULT ? 0 : y;
	nWidth = nWidth == (int) CW_USEDEFAULT ? 0 : nWidth;
	nHeight = nHeight == (int) CW_USEDEFAULT ? 0 : nHeight;
	h = CreateWindowExA(dwExStyle & ~WS_EX_APPWINDOW, lpClassName, lpWindowName, dwStyle, x, y, nWidth, nHeight, root,
		hMenu, hInstance, lpParam);
	if (h)
		SetPropA(h, MAKEINTATOM(msgwnd_atom), (HANDLE) kind);
	return h;
}

extern "C" void k95_rebar_created(HWND h);
extern "C" void k95_static_created(HWND h);

K95API("USER32", HWND, CreateWindowExA, 48, (DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle,
	int x, int y, int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam))
{
	HWND h;
	if (hWndParent == K95_HWND_MESSAGE)
		return k95_create_message_window(dwExStyle, lpClassName, lpWindowName, dwStyle, x, y, nWidth, nHeight, hMenu,
			hInstance, lpParam);
	k95_gradcap_thread();   /* gradient title bars: this thread's hook (k95_gradcap.c) */
	h = CreateWindowExA(dwExStyle, lpClassName, lpWindowName, dwStyle, x, y, nWidth, nHeight, hWndParent, hMenu,
		hInstance, lpParam);
	k95_rebar_created(h);   /* IE4-size rebar bands on COMCTL32 4.70 (k95_rebar.c) */
	k95_static_created(h);  /* WM_CTLCOLORSTATIC pattern brushes (k95_brush.c) */
	return h;
}

/* SetParent(hwnd, HWND_MESSAGE) (User32/SetParent_fix.c, Windows 95): as on 98 (verify/k98msgw.c) the window
 * becomes message-only - hidden, not enumerated, no broadcasts, its style as it was (98: WS_VISIBLE kept, invisible
 * all the same) - and the old parent is returned (the desktop for a top-level window). Here it becomes a child of
 * the root of its thread (else of the calling thread's), with the real style made a child's as at creation. */
extern "C" HWND k95_msgwnd_to_root(HWND hwnd)
{
	char title[16];
	HWND root = NULL, old;
	DWORD tid = GetWindowThreadProcessId(hwnd, NULL), kind = K95_MW_ON;
	LONG st, ex;
	if (!tid || !k95_msgwnd_atom())
		return SetParent(hwnd, K95_HWND_MESSAGE);   /* not a window: 95's own answer */
	if (msgwnd_kind(hwnd))
		return GetParent(hwnd);   /* already message-only: stays under its root */
	if (tid != GetCurrentThreadId())
	{
		wsprintfA(title, "%08lx", tid);
		root = FindWindowA(msgroot_class, title);
	}
	if (!root && !(root = message_root()))
		return NULL;
	st = GetWindowLongA(hwnd, GWL_STYLE);
	ex = GetWindowLongA(hwnd, GWL_EXSTYLE);
	if (st & WS_CHILD)
		kind |= K95_MW_CHILD;
	else
	{
		if (st & WS_POPUP)
			kind |= K95_MW_POPUP;
		if (ex & WS_EX_APPWINDOW)
			kind |= K95_MW_APPWINDOW;
	}
	old = SetParent(hwnd, root);
	if (!old)
		return NULL;
	if (!(kind & K95_MW_CHILD))
	{
		SetWindowLongA(hwnd, GWL_STYLE, (st & ~WS_POPUP) | WS_CHILD);
		if (kind & K95_MW_APPWINDOW)
			SetWindowLongA(hwnd, GWL_EXSTYLE, ex & ~WS_EX_APPWINDOW);
	}
	SetPropA(hwnd, MAKEINTATOM(msgwnd_atom), (HANDLE) kind);
	return old;
}

/* SetParent of a message-only window to another parent (User32/SetParent_fix.c): its kind before the move, else 0 */
extern "C" DWORD k95_msgwnd_leaving(HWND hwnd)
{
	return msgwnd_kind(hwnd);
}

/* ... and after it: the window has its own style again, as on 98 (SetParent(hwnd, NULL) returns the root there too) */
extern "C" void k95_msgwnd_left(HWND hwnd, DWORD kind)
{
	RemovePropA(hwnd, MAKEINTATOM(msgwnd_atom));
	if (kind & K95_MW_CHILD)
		return;
	SetWindowLongA(hwnd, GWL_STYLE, msgwnd_virtual(GWL_STYLE, GetWindowLongA(hwnd, GWL_STYLE), kind));
	if (kind & K95_MW_APPWINDOW)
		SetWindowLongA(hwnd, GWL_EXSTYLE, GetWindowLongA(hwnd, GWL_EXSTYLE) | WS_EX_APPWINDOW);
}

K95API("USER32", HWND, GetParent, 4, (HWND hWnd))
{
	HWND p = GetParent(hWnd);
	if (p && !(GetWindowLongA(hWnd, GWL_STYLE) & WS_POPUP) && k95_is_message_root(p))
		return NULL;
	return p;
}

/* the next message-only window after 'after' (NULL: the first) that matches */
static HWND find_message_window(HWND after, LPCSTR lpszClass, LPCSTR lpszWindow)
{
	HWND root = after ? GetParent(after) : NULL, r = NULL;
	if (root)
		r = FindWindowExA(root, after, lpszClass, lpszWindow);
	while (!r && (root = FindWindowExA(NULL, root, msgroot_class, NULL)) != NULL)
		r = FindWindowExA(root, NULL, lpszClass, lpszWindow);
	return r;
}

/* FindWindowEx with no parent (or the desktop): the top-level windows first, then - as on 98, which finds them there -
 * the message-only windows; never the roots */
K95API("USER32", HWND, FindWindowExA, 16, (HWND hwndParent, HWND hwndChildAfter, LPCSTR lpszClass, LPCSTR lpszWindow))
{
	HWND r;
	DWORD err;
	if (hwndParent && hwndParent != GetDesktopWindow())
		return FindWindowExA(hwndParent, hwndChildAfter, lpszClass, lpszWindow);
	err = GetLastError();
	if (hwndChildAfter && (GetWindowLongA(hwndChildAfter, GWL_STYLE) & WS_CHILD) &&
			k95_is_message_root(GetParent(hwndChildAfter)))
		r = NULL;   /* continue among the message-only windows */
	else
	{
		r = FindWindowExA(hwndParent, hwndChildAfter, lpszClass, lpszWindow);
		while (r && k95_is_message_root(r))
			r = FindWindowExA(hwndParent, r, lpszClass, lpszWindow);
		/* 98 looks among the message-only windows only for a search from the start: after a top-level window
		 * that is the last match it answers NULL (verify/k98msgw.c, "both: FindWindowEx(NULL) first top-level,
		 * next NULL") */
		if (r || hwndChildAfter)
		{
			SetLastError(err);
			return r;
		}
	}
	r = find_message_window(hwndChildAfter, lpszClass, lpszWindow);
	SetLastError(err);
	return r;
}

K95API("USER32", HWND, FindWindowA, 8, (LPCSTR lpClassName, LPCSTR lpWindowName))
{
	HWND r = FindWindowA(lpClassName, lpWindowName);
	DWORD err;
	if (r && !k95_is_message_root(r))
		return r;
	err = GetLastError();
	while (r && k95_is_message_root(r))
		r = FindWindowExA(NULL, r, lpClassName, lpWindowName);
	if (!r)
		r = find_message_window(NULL, lpClassName, lpWindowName);
	SetLastError(err);
	return r;
}

/* the enumerations leave out the roots and, from the desktop, the message-only windows below them */
struct enum_ctx { WNDENUMPROC proc; LPARAM lp; };

static BOOL CALLBACK enum_skip_roots(HWND hwnd, LPARAM lp)
{
	struct enum_ctx* c = (struct enum_ctx*) lp;
	if (k95_is_message_root(hwnd))
		return TRUE;
	return c->proc(hwnd, c->lp);
}

static BOOL CALLBACK enum_skip_message(HWND hwnd, LPARAM lp)
{
	struct enum_ctx* c = (struct enum_ctx*) lp;
	if (under_message_root(hwnd))
		return TRUE;
	return c->proc(hwnd, c->lp);
}

K95API("USER32", BOOL, EnumWindows, 8, (WNDENUMPROC lpEnumFunc, LPARAM lParam))
{
	struct enum_ctx c;
	if (!lpEnumFunc || !msgwnd_atom)
		return EnumWindows(lpEnumFunc, lParam);
	c.proc = lpEnumFunc;
	c.lp = lParam;
	return EnumWindows(enum_skip_roots, (LPARAM) &c);
}

K95API("USER32", BOOL, EnumThreadWindows, 12, (DWORD dwThreadId, WNDENUMPROC lpfn, LPARAM lParam))
{
	struct enum_ctx c;
	if (!lpfn || !msgwnd_atom)
		return EnumThreadWindows(dwThreadId, lpfn, lParam);
	c.proc = lpfn;
	c.lp = lParam;
	return EnumThreadWindows(dwThreadId, enum_skip_roots, (LPARAM) &c);
}

K95API("USER32", BOOL, EnumChildWindows, 12, (HWND hWndParent, WNDENUMPROC lpEnumFunc, LPARAM lParam))
{
	struct enum_ctx c;
	if (!lpEnumFunc || !msgwnd_atom || (hWndParent && hWndParent != GetDesktopWindow()))
		return EnumChildWindows(hWndParent, lpEnumFunc, lParam);
	c.proc = lpEnumFunc;
	c.lp = lParam;
	return EnumChildWindows(hWndParent, enum_skip_message, (LPARAM) &c);
}
