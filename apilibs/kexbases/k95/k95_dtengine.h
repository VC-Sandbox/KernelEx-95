/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  The DrawText layout of KernelEx-95 (k95_drawtext.c): lines, word breaks, tabs, prefixes, ellipses, alignment and
 *  the returned height/rectangle, written after the model of Wine's user32 DrawTextExW (dlls/user32/text.c, LGPL 2.1
 *  or later, by Alexandre Julliard, Bill Medland and others; the algorithm is followed, the code is KernelEx's own).
 *  It works on a string of 16-bit units and leaves the text itself to the caller's two functions (dt_ctx): measure
 *  and draw. For DrawTextW a unit is a UTF-16 code unit; for DrawTextA a unit is one byte, or a lead and trail byte of
 *  a double-byte character packed as (lead << 8) | trail, so the A text is laid out and drawn byte for byte, as 98's
 *  16-bit USER lays out A text - no code page conversion happens here (the special characters TAB, LF, CR, space,
 *  '&', '/', '\\' and '.' are below 80h and the same unit in both).
 *  The file is included by k95_drawtext.c and by the Wine test harness tools/dtexttest.c; it uses no KernelEx
 *  function and stays C and C++.
 */
#ifndef K95_DTENGINE_H
#define K95_DTENGINE_H

#include <windows.h>
#include <string.h>

#ifndef DT_HIDEPREFIX
#define DT_HIDEPREFIX 0x00100000
#endif
#ifndef DT_PREFIXONLY
#define DT_PREFIXONLY 0x00200000
#endif

#define DTE_TAB 9
#define DTE_LF 10
#define DTE_CR 13
#define DTE_SPACE 32
#define DTE_PREFIX 38           /* '&' */
#define DTE_ALPHA_PREFIX 30     /* Win16's alphabet prefix */
#define DTE_KANA_PREFIX 31      /* Win16's katakana prefix */

typedef struct dte_ctx dte_ctx;
struct dte_ctx
{
	HDC hdc;
	/* the extent of n units (n may be 0); FALSE on failure */
	BOOL (*extent)(dte_ctx* c, const WCHAR* s, int n, SIZE* size);
	/* ExtTextOut of n units at x, y with the ETO_ options and rectangle */
	BOOL (*draw)(dte_ctx* c, int x, int y, UINT eto, const RECT* rc, const WCHAR* s, int n);
	void* user;
	int height;                 /* tmHeight: the extent of 0 units */
};

typedef struct { int before, len, under, after; } dte_ellip;

static const WCHAR dte_ellipsis[] = { '.', '.', '.', 0 };

static BOOL dte_extent(dte_ctx* c, const WCHAR* s, int n, SIZE* size)
{
	if (n <= 0)
	{
		size->cx = 0;
		size->cy = c->height;
		return TRUE;
	}
	if (!c->extent(c, s, n, size))
	{
		size->cx = size->cy = 0;
		return FALSE;
	}
	return TRUE;
}

/* the extent of all n units and how many of them fit into width (GetTextExtentExPoint's nFit) */
static BOOL dte_fit(dte_ctx* c, const WCHAR* s, int n, int width, int* fit, SIZE* size)
{
	int lo, hi;
	SIZE t;
	if (!dte_extent(c, s, n, size))
	{
		*fit = 0;
		return FALSE;
	}
	if (size->cx <= width)
	{
		*fit = n;
		return TRUE;
	}
	/* the largest k with extent(k) <= width; extent(0) = 0 */
	lo = 0;
	hi = n - 1;
	while (lo < hi)
	{
		int mid = (lo + hi + 1) / 2;
		if (dte_extent(c, s, mid, &t) && t.cx <= width)
			lo = mid;
		else
			hi = mid - 1;
	}
	*fit = width < 0 ? 0 : lo;
	return TRUE;
}

/* nothing left of the line, or only one line end (CR, LF, CR LF or LF CR) */
static int dte_rest_is_newline(int n, const WCHAR* s)
{
	if (!n)
		return 1;
	if (*s != DTE_LF && *s != DTE_CR)
		return 0;
	if (!--n)
		return 1;
	if (s[0] == s[1])
		return 0;
	s++;
	if (*s != DTE_CR && *s != DTE_LF)
		return 0;
	return --n == 0;
}

/* end ellipsis: cut str (length *len, room max) until it and "..." fit into width */
static void dte_ellipsify(dte_ctx* c, WCHAR* str, int max, int* len, int width, SIZE* size, WCHAR* modstr,
	int* before, int* elen)
{
	int le = 3;
	if (le > max)
		le = max;
	if (*len > max - le)
		*len = max - le;
	for (;;)
	{
		memcpy(str + *len, dte_ellipsis, le * sizeof(WCHAR));
		if (!dte_extent(c, str, *len + le, size))
			break;
		if (!*len || size->cx <= width)
			break;
		(*len)--;
	}
	*elen = le;
	*before = *len;
	*len += le;
	if (modstr)
	{
		memcpy(modstr, str, *len * sizeof(WCHAR));
		modstr[*len] = 0;
	}
}

/* path ellipsis: "..." before the last '\' or '/', eating characters before it until the line fits */
static void dte_path_ellipsify(dte_ctx* c, WCHAR* str, int max, int* len, int width, SIZE* size, WCHAR* modstr,
	dte_ellip* pe)
{
	int le = 3, trailing, under, i;
	WCHAR* slash;
	if (!max)
		return;
	if (le >= max)
		le = max - 1;
	if (*len + le >= max)
		*len = max - le - 1;
	str[*len] = 0;
	slash = NULL;
	for (i = 0 ; i < *len ; i++)
		if (str[i] == '\\' || str[i] == '/')
			slash = str + i;
	if (!slash)
		slash = str;
	trailing = *len - (int) (slash - str);
	memmove(slash + le, slash, trailing * sizeof(WCHAR));
	memcpy(slash, dte_ellipsis, le * sizeof(WCHAR));
	trailing += le;
	under = 0;
	for (;;)
	{
		if (!dte_extent(c, str, *len + le, size))
			break;
		if (slash == str || size->cx <= width)
			break;
		memmove(slash - 1, slash, trailing * sizeof(WCHAR));
		slash--;
		under++;
		(*len)--;
	}
	pe->before = (int) (slash - str);
	pe->len = le;
	pe->under = under;
	pe->after = trailing - le;
	*len += le;
	if (modstr)
	{
		memcpy(modstr, str, *len * sizeof(WCHAR));
		modstr[*len] = 0;
	}
}

/* word break: str (length *len) does not fit, fit units do; shorten *len to the last word that fits and say in
 * *used how many units of the line that consumes (a space after the break is consumed too) */
static void dte_word_break(dte_ctx* c, WCHAR* str, int* len, int format, int fit, int* used, SIZE* size)
{
	WCHAR* p = str + fit;           /* the first unit that does not fit */
	int word_fits = 1;
	if (!fit)
		;                           /* not even the first unit fits: as if it did */
	else if (*p == DTE_SPACE)
		p--;                        /* the word just fitted */
	else
	{
		while (p > str && *(--p) != DTE_SPACE)
			;
		word_fits = (p != str || *p == DTE_SPACE);
	}
	if (word_fits)
	{
		int next_space;
		if (!(format & (DT_RIGHT | DT_CENTER)) || *p != DTE_SPACE)
			p++;
		next_space = (p - str) < *len && *p == DTE_SPACE;
		*len = (int) (p - str);
		*used = *len;
		if (next_space)
			(*used)++;
	}
	else if ((format & (DT_EDITCONTROL | DT_WORD_ELLIPSIS | DT_PATH_ELLIPSIS)) == DT_EDITCONTROL)
	{
		/* an edit control breaks the word after the last unit that fits */
		*len = fit;
		*used = fit;
	}
	else
	{
		/* the whole first word, overhanging */
		p = str + fit;
		while (p - str < *len && *p != DTE_SPACE)
			p++;
		*used = (int) (p - str);
		if (p - str < *len)
			(*used)++;
		*len = (int) (p - str);
	}
	dte_extent(c, str, *len, size);
}

/* skip n output units of the source (whose prefixes were removed from the output) */
static void dte_skip(int* new_count, const WCHAR** new_str, int start_count, const WCHAR* start, int max, int n,
	int prefix)
{
	if (prefix)
	{
		const WCHAR* s = start;
		max -= n;
		while (n--)
		{
			if ((*s == DTE_PREFIX || *s == DTE_ALPHA_PREFIX) && max--)
				s++;
			else if (*s == DTE_KANA_PREFIX)
			{
				s += 2;
				max--;
			}
			s++;
		}
		start_count -= (int) (s - start);
		start = s;
	}
	else
	{
		start += n;
		start_count -= n;
	}
	*new_str = start;
	*new_count = start_count;
}

/* where the prefix underline goes after an ellipsis took part of the line (-1: none) */
static int dte_reprefix(const WCHAR* str, int ns, const dte_ellip* pe)
{
	int result = -1, i, n = pe->before + pe->under + pe->after;
	for (i = 0 ; i < n ; i++, str++)
	{
		if (i == pe->before)
		{
			if (ns < pe->under)
				break;
			str += pe->under;
			ns -= pe->under;
			i += pe->under;
			if (!pe->after)
				break;
		}
		if (!ns)
			break;
		ns--;
		if (*str == DTE_PREFIX || *str == DTE_ALPHA_PREFIX)
		{
			str++;
			if (!ns)
				break;
			if (*str != DTE_PREFIX)
				result = (i < pe->before || pe->under == 0) ? i : i - pe->under + pe->len;
			ns--;
		}
	}
	return result;
}

/* the next line of str (count units left) into dest; returns the rest (NULL at the end) */
static const WCHAR* dte_next_line(dte_ctx* c, const WCHAR* str, int* count, WCHAR* dest, int* len, int width,
	UINT format, SIZE* retsize, int last_line, WCHAR* retstr, int* modified, int tabwidth, int* prefix_offset,
	dte_ellip* pe)
{
	int i = 0, j = 0, plen = 0, maxl = *len;
	SIZE size;
	size.cx = size.cy = 0;
	*prefix_offset = -1;
	retsize->cy = 0;
	while (*count)
	{
		int seg_i, seg_count, seg_j, j_in_seg, max_seg_width, num_fit, word_broken, line_fits, ellipsified;
		/* leading tabs */
		if (str[i] == DTE_TAB && (format & DT_EXPANDTABS))
		{
			plen = ((plen / tabwidth) + 1) * tabwidth;
			(*count)--;
			if (j < maxl) dest[j++] = str[i++]; else i++;
			while (*count && str[i] == DTE_TAB)
			{
				plen += tabwidth;
				(*count)--;
				if (j < maxl) dest[j++] = str[i++]; else i++;
			}
		}
		/* up to the next tab, line end or the end */
		seg_i = i;
		seg_count = *count;
		seg_j = j;
		while (*count && (str[i] != DTE_TAB || !(format & DT_EXPANDTABS)) &&
				((str[i] != DTE_CR && str[i] != DTE_LF) || (format & DT_SINGLELINE)))
		{
			if ((format & DT_NOPREFIX) || *count <= 1)
			{
				(*count)--;
				if (j < maxl) dest[j++] = str[i++]; else i++;
				continue;
			}
			if (str[i] == DTE_PREFIX || str[i] == DTE_ALPHA_PREFIX)
			{
				(*count)--, i++;                /* the prefix itself goes */
				if (str[i] == DTE_PREFIX)
				{
					(*count)--;                 /* "&&": one '&' */
					if (j < maxl) dest[j++] = str[i++]; else i++;
				}
				else if (*prefix_offset == -1 || *prefix_offset >= seg_j)
					*prefix_offset = j;
			}
			else if (str[i] == DTE_KANA_PREFIX)
			{
				(*count)--, i++;
				if (*count)
					(*count)--, i++;
			}
			else
			{
				(*count)--;
				if (j < maxl) dest[j++] = str[i++]; else i++;
			}
		}
		/* measure the segment; word break and ellipses */
		j_in_seg = j - seg_j;
		max_seg_width = width - plen;
		dte_fit(c, dest + seg_j, j_in_seg, max_seg_width, &num_fit, &size);
		word_broken = 0;
		line_fits = num_fit >= j_in_seg;
		if (!line_fits && (format & DT_WORDBREAK))
		{
			const WCHAR* s;
			int used;
			dte_word_break(c, dest + seg_j, &j_in_seg, format, num_fit, &used, &size);
			line_fits = size.cx <= max_seg_width;
			dte_skip(count, &s, seg_count, str + seg_i, i - seg_i, used, !(format & DT_NOPREFIX));
			i = (int) (s - str);
			word_broken = 1;
		}
		pe->before = j_in_seg;
		pe->under = 0;
		pe->after = 0;
		pe->len = 0;
		ellipsified = 0;
		if (!line_fits && (format & DT_PATH_ELLIPSIS))
		{
			dte_path_ellipsify(c, dest + seg_j, maxl - seg_j, &j_in_seg, max_seg_width, &size, retstr, pe);
			if (retstr)
				*modified = 1;
			line_fits = size.cx <= max_seg_width;
			ellipsified = 1;
		}
		if ((!line_fits && (format & DT_WORD_ELLIPSIS)) ||
			((format & DT_END_ELLIPSIS) &&
				((last_line && *count) || (dte_rest_is_newline(*count, str + i) && !line_fits))))
		{
			int before, le;
			dte_ellipsify(c, dest + seg_j, maxl - seg_j, &j_in_seg, max_seg_width, &size, retstr, &before, &le);
			if (retstr)
				*modified = 1;
			if (before > pe->before)
				pe->after = before - pe->before - pe->len;     /* after a path ellipsis */
			else
			{
				pe->before = before;
				pe->len = le;
			}
			line_fits = size.cx <= max_seg_width;
			ellipsified = 1;
		}
		/* ellipsified with tabs expanded: the rest of the line goes */
		if ((format & DT_EXPANDTABS) && ellipsified)
		{
			if (format & DT_SINGLELINE)
				*count = 0;
			else
				while (*count && str[i] != DTE_CR && str[i] != DTE_LF)
					(*count)--, i++;
		}
		j = seg_j + j_in_seg;
		if (*prefix_offset >= seg_j + pe->before)
		{
			*prefix_offset = dte_reprefix(str + seg_i, i - seg_i, pe);
			if (*prefix_offset != -1)
				*prefix_offset += seg_j;
		}
		plen += size.cx;
		if (size.cy > retsize->cy)
			retsize->cy = size.cy;
		if (word_broken)
			break;
		else if (!*count)
			break;
		else if (str[i] == DTE_CR || str[i] == DTE_LF)
		{
			(*count)--, i++;
			if (*count && (str[i] == DTE_CR || str[i] == DTE_LF) && str[i] != str[i - 1])
				(*count)--, i++;
			break;
		}
		/* else a tab: the next segment */
	}
	retsize->cx = plen;
	*len = j;
	return *count ? str + i : NULL;
}

/* the prefix underline under unit offset of the segment drawn at x */
static void dte_underscore(dte_ctx* c, int x, int y, const WCHAR* str, int offset, const RECT* rect)
{
	SIZE size;
	POINT cp;
	int px, pend;
	HPEN pen, old;
	dte_extent(c, str, offset, &size);
	px = x + size.cx;
	dte_extent(c, str, offset + 1, &size);
	pend = x + size.cx - 1;
	if (rect)
	{
		if (px > rect->right || pend < rect->left || y < rect->top || y > rect->bottom)
			return;
		if (px < rect->left)
			px = rect->left;
		if (pend > rect->right)
			pend = rect->right;
	}
	pen = CreatePen(PS_SOLID, 1, GetTextColor(c->hdc));
	old = (HPEN) SelectObject(c->hdc, pen);
	/* the line moves the DC's current position: put the caller's back (a program's own LineTo or TA_UPDATECP text
	 * after DrawText must not start at the underline; verify/k98dtxt.c [cp] logs 98's) */
	MoveToEx(c->hdc, px, y, &cp);
	LineTo(c->hdc, pend, y);
	MoveToEx(c->hdc, cp.x, cp.y, NULL);
	SelectObject(c->hdc, old);
	DeleteObject(pen);
}

/* DrawTextEx on units: str has count units (count >= 0; the caller resolved -1); with DT_MODIFYSTRING the line an
 * ellipsis changed is written to retstr (room for count + 8 units) and *modified set. line has room for count + 8
 * units. */
static int dte_draw(dte_ctx* c, WCHAR* str, int count, WCHAR* line, RECT* rect, UINT flags, DRAWTEXTPARAMS* dtp,
	WCHAR* retstr, int* modified)
{
	SIZE size;
	const WCHAR* p;
	TEXTMETRICA tm;
	int len, lh, lmargin = 0, rmargin = 0, x = rect->left, y = rect->top, width = rect->right - rect->left;
	int max_width = 0, last_line, tabwidth = 0, prefix_offset, invert_y = 0;
	dte_ellip ellip;
	*modified = 0;
	if (flags & DT_SINGLELINE)
		flags &= ~DT_WORDBREAK;
	memset(&tm, 0, sizeof(tm));
	GetTextMetricsA(c->hdc, &tm);
	c->height = tm.tmHeight;
	lh = (flags & DT_EXTERNALLEADING) ? tm.tmHeight + tm.tmExternalLeading : tm.tmHeight;
	if (GetGraphicsMode(c->hdc) == GM_COMPATIBLE)
	{
		SIZE we, ve;
		GetWindowExtEx(c->hdc, &we);
		GetViewportExtEx(c->hdc, &ve);
		if ((we.cy > 0) != (ve.cy > 0))
			invert_y = 1;
	}
	if (dtp)
	{
		lmargin = dtp->iLeftMargin;
		rmargin = dtp->iRightMargin;
		if (!(flags & (DT_CENTER | DT_RIGHT)))
			x += lmargin;
		width -= lmargin + rmargin;     /* the margins narrow the lines (Wine 10; the 98 log decides) */
		dtp->uiLengthDrawn = 0;
	}
	if (flags & DT_EXPANDTABS)
	{
		int tabstop = ((flags & DT_TABSTOP) && dtp && dtp->iTabLength) ? dtp->iTabLength : 8;
		tabwidth = tm.tmAveCharWidth * tabstop;
		if (tabwidth <= 0)
			tabwidth = 1;
	}
	if (flags & DT_CALCRECT)
		flags |= DT_NOCLIP;
	p = str;
	do
	{
		len = count + 8;
		if (invert_y)
			last_line = !(flags & DT_NOCLIP) && y - ((flags & DT_EDITCONTROL) ? 2 * lh - 1 : lh) < rect->bottom;
		else
			last_line = !(flags & DT_NOCLIP) && y + ((flags & DT_EDITCONTROL) ? 2 * lh - 1 : lh) > rect->bottom;
		{
			int left = count - (int) (p - str);
			p = dte_next_line(c, p, &left, line, &len, width, flags, &size, last_line,
				(flags & DT_MODIFYSTRING) ? retstr : NULL, modified, tabwidth, &prefix_offset, &ellip);
		}
		if (flags & DT_CENTER)
			x = (rect->left + lmargin + rect->right - rmargin - size.cx) / 2;
		else if (flags & DT_RIGHT)
			x = rect->right - rmargin - size.cx;
		if (flags & DT_SINGLELINE)
		{
			if (flags & DT_VCENTER)
				y = rect->top + (rect->bottom - rect->top) / 2 + (invert_y ? size.cy / 2 : -(size.cy / 2));
			else if (flags & DT_BOTTOM)
				y = rect->bottom + (invert_y ? size.cy : -size.cy);
		}
		if (!(flags & DT_CALCRECT))
		{
			const WCHAR* s = line;
			int xseg = x, n = len;
			while (n)
			{
				int len_seg;
				SIZE ss;
				ss.cx = 0;
				if (flags & DT_EXPANDTABS)
				{
					const WCHAR* q = s;
					while (q < s + n && *q != DTE_TAB)
						q++;
					len_seg = (int) (q - s);
					if (len_seg != n && !dte_extent(c, s, len_seg, &ss))
						return 0;
				}
				else
					len_seg = n;
				/* an empty segment (before a tab) draws nothing: no ExtTextOut call (Wine's ExtTextOutA sets
				 * ERROR_INVALID_PARAMETER for a zero length, its DrawText leaves the last error alone) */
				if (len_seg && !c->draw(c, xseg, y, ((flags & DT_NOCLIP) ? 0 : ETO_CLIPPED) |
						((flags & DT_RTLREADING) ? ETO_RTLREADING : 0), rect, s, len_seg))
					return 0;
				if (prefix_offset != -1 && prefix_offset < len_seg)
					dte_underscore(c, xseg, y + tm.tmAscent + 1, s, prefix_offset, (flags & DT_NOCLIP) ? NULL : rect);
				n -= len_seg;
				s += len_seg;
				if (n)
				{
					n--;
					s++;
					xseg += ((ss.cx / tabwidth) + 1) * tabwidth;
					if (prefix_offset != -1)
					{
						if (prefix_offset < len_seg)
							prefix_offset = -1;
						else
							prefix_offset -= len_seg + 1;
					}
				}
			}
		}
		else if (size.cx > max_width)
			max_width = size.cx;
		y += invert_y ? -lh : lh;
		if (dtp)
			dtp->uiLengthDrawn += len;
	}
	while (p && !last_line);
	if (flags & DT_CALCRECT)
	{
		rect->right = rect->left + max_width;
		rect->bottom = y;
		if (dtp)
			rect->right += lmargin + rmargin;
	}
	return y - rect->top;
}

/* ---- the API functions (Wine's DrawTextExA/W, DrawTextA/W argument handling) ---- */

/* the text functions behind A and W units: measure and draw A bytes, measure and draw W text */
typedef struct
{
	BOOL (WINAPI* extentA)(HDC, LPCSTR, int, LPSIZE);
	BOOL (WINAPI* drawA)(HDC, int, int, UINT, const RECT*, LPCSTR, UINT, const INT*);
	BOOL (WINAPI* extentW)(HDC, LPCWSTR, int, LPSIZE);
	BOOL (WINAPI* drawW)(HDC, int, int, UINT, const RECT*, LPCWSTR, UINT, const INT*);
} dte_gdi;

/* units -> A bytes (a unit above FFh is a lead and a trail byte); returns the byte count */
static int dte_u2a(const WCHAR* u, int n, char* a)
{
	int i, k = 0;
	for (i = 0 ; i < n ; i++)
	{
		if (u[i] > 0xff)
			a[k++] = (char) (u[i] >> 8);
		a[k++] = (char) u[i];
	}
	return k;
}

/* A bytes -> units: a lead byte with a trail byte after it makes one unit */
static int dte_a2u(const char* a, int n, WCHAR* u)
{
	int i = 0, k = 0;
	while (i < n)
	{
		BYTE b = (BYTE) a[i];
		if (i + 1 < n && IsDBCSLeadByte(b))
		{
			u[k++] = (WCHAR) ((b << 8) | (BYTE) a[i + 1]);
			i += 2;
		}
		else
		{
			u[k++] = b;
			i++;
		}
	}
	return k;
}

static BOOL dte_cbA_extent(dte_ctx* c, const WCHAR* s, int n, SIZE* size)
{
	char buf[512];
	char* a = n <= 256 ? buf : (char*) HeapAlloc(GetProcessHeap(), 0, n * 2);
	BOOL r;
	if (!a)
		return FALSE;
	r = ((const dte_gdi*) c->user)->extentA(c->hdc, a, dte_u2a(s, n, a), size);
	if (a != buf)
		HeapFree(GetProcessHeap(), 0, a);
	return r;
}

static BOOL dte_cbA_draw(dte_ctx* c, int x, int y, UINT eto, const RECT* rc, const WCHAR* s, int n)
{
	char buf[512];
	char* a = n <= 256 ? buf : (char*) HeapAlloc(GetProcessHeap(), 0, n * 2);
	BOOL r;
	if (!a)
		return FALSE;
	r = ((const dte_gdi*) c->user)->drawA(c->hdc, x, y, eto, rc, a, dte_u2a(s, n, a), NULL);
	if (a != buf)
		HeapFree(GetProcessHeap(), 0, a);
	return r;
}

static BOOL dte_cbW_extent(dte_ctx* c, const WCHAR* s, int n, SIZE* size)
{
	return ((const dte_gdi*) c->user)->extentW(c->hdc, s, n, size);
}

static BOOL dte_cbW_draw(dte_ctx* c, int x, int y, UINT eto, const RECT* rc, const WCHAR* s, int n)
{
	return ((const dte_gdi*) c->user)->drawW(c->hdc, x, y, eto, rc, s, n, NULL);
}

/* the line height for an empty text, and DT_CALCRECT's empty rectangle (one line high with DT_SINGLELINE) */
static int dte_empty(HDC hdc, RECT* rect, UINT flags)
{
	TEXTMETRICA tm;
	int lh;
	memset(&tm, 0, sizeof(tm));
	GetTextMetricsA(hdc, &tm);
	lh = (flags & DT_EXTERNALLEADING) ? tm.tmHeight + tm.tmExternalLeading : tm.tmHeight;
	if (flags & DT_CALCRECT)
	{
		rect->right = rect->left;
		rect->bottom = (flags & DT_SINGLELINE) ? rect->top + lh : rect->top;
	}
	return lh;
}

/* DrawTextExW on units u (count units, count >= 0), with modstr (or NULL) for DT_MODIFYSTRING: the units written
 * back are returned in *mod (-1: nothing changed) */
static int dte_units(const dte_gdi* g, BOOL ansi, HDC hdc, WCHAR* u, int count, RECT* rect, UINT flags,
	DRAWTEXTPARAMS* dtp, int* mod)
{
	dte_ctx c;
	WCHAR lbuf[264], rbuf[264];
	WCHAR* line = count + 8 <= 264 ? lbuf : (WCHAR*) HeapAlloc(GetProcessHeap(), 0, (count + 8) * sizeof(WCHAR));
	WCHAR* ret = !(flags & DT_MODIFYSTRING) ? NULL :
		count + 8 <= 264 ? rbuf : (WCHAR*) HeapAlloc(GetProcessHeap(), 0, (count + 8) * sizeof(WCHAR));
	int r, modified = 0;
	*mod = -1;
	if (!line || ((flags & DT_MODIFYSTRING) && !ret))
	{
		if (line && line != lbuf)
			HeapFree(GetProcessHeap(), 0, line);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return 0;
	}
	c.hdc = hdc;
	c.extent = ansi ? dte_cbA_extent : dte_cbW_extent;
	c.draw = ansi ? dte_cbA_draw : dte_cbW_draw;
	c.user = (void*) g;
	c.height = 0;
	r = dte_draw(&c, u, count, line, rect, flags, dtp, ret, &modified);
	if (modified)
	{
		int n = 0;
		while (n < count + 4 && ret[n])
			n++;
		memcpy(u, ret, n * sizeof(WCHAR));
		if (n < count + 4)
			u[n++] = 0;
		*mod = n;
	}
	if (line != lbuf)
		HeapFree(GetProcessHeap(), 0, line);
	if (ret && ret != rbuf)
		HeapFree(GetProcessHeap(), 0, ret);
	return r;
}

static int dte_DrawTextExW(const dte_gdi* g, HDC hdc, LPWSTR str, int count, LPRECT rect, UINT flags,
	LPDRAWTEXTPARAMS dtp)
{
	WCHAR buf[264];
	WCHAR* u;
	int r, mod;
	if (!str || !rect)
		return 0;
	if (dtp && dtp->cbSize != sizeof(DRAWTEXTPARAMS))
		return 0;
	if (count == 0 && str[0])
		return dte_empty(hdc, rect, flags & DT_EXTERNALLEADING);   /* the line height, nothing else */
	if (count == -1)
	{
		count = lstrlenW(str);
		if (!count)
			return dte_empty(hdc, rect, flags);
	}
	if (count < 0)
		return 0;
	/* with DT_MODIFYSTRING the caller's string may grow by up to 4 units (an ellipsis) */
	u = count + 8 <= 264 ? buf : (WCHAR*) HeapAlloc(GetProcessHeap(), 0, (count + 8) * sizeof(WCHAR));
	if (!u)
		return 0;
	memcpy(u, str, count * sizeof(WCHAR));
	r = dte_units(g, FALSE, hdc, u, count, rect, flags, dtp, &mod);
	if (mod > 0)
		memcpy(str, u, mod * sizeof(WCHAR));
	if (u != buf)
		HeapFree(GetProcessHeap(), 0, u);
	return r;
}

static int dte_DrawTextExA(const dte_gdi* g, HDC hdc, LPSTR str, int count, LPRECT rect, UINT flags,
	LPDRAWTEXTPARAMS dtp)
{
	WCHAR buf[264];
	WCHAR* u;
	int r, mod, n;
	if (!count || !rect)
		return 0;
	if (!str && count > 0)
		return 0;
	if (!str || (count == -1 && !(count = lstrlenA(str))))
	{
		if (dtp && dtp->cbSize != sizeof(DRAWTEXTPARAMS))
			return 0;
		return dte_empty(hdc, rect, flags);
	}
	if (count < 0)
		return 0;
	if (dtp && dtp->cbSize != sizeof(DRAWTEXTPARAMS))
		return 0;
	u = count + 8 <= 264 ? buf : (WCHAR*) HeapAlloc(GetProcessHeap(), 0, (count + 8) * sizeof(WCHAR));
	if (!u)
		return 0;
	n = dte_a2u(str, count, u);
	r = dte_units(g, TRUE, hdc, u, n, rect, flags, dtp, &mod);
	if (mod > 0)
	{
		/* back to bytes, at most count + 4 of them (the room DT_MODIFYSTRING asks for) */
		char tmp[1040];
		char* a = mod * 2 <= (int) sizeof(tmp) ? tmp : (char*) HeapAlloc(GetProcessHeap(), 0, mod * 2);
		if (a)
		{
			int k = dte_u2a(u, mod, a);
			if (k > count + 4)
				k = count + 4;
			memcpy(str, a, k);
			if (a != tmp)
				HeapFree(GetProcessHeap(), 0, a);
		}
	}
	if (u != buf)
		HeapFree(GetProcessHeap(), 0, u);
	return r;
}

/* DrawTextA/W: DT_TABSTOP takes the tab length from bits 8-15, which then are no format flags */
static void dte_tabparams(UINT* flags, DRAWTEXTPARAMS* d)
{
	memset(d, 0, sizeof(*d));
	d->cbSize = sizeof(*d);
	if (*flags & DT_TABSTOP)
	{
		d->iTabLength = (*flags >> 8) & 0xff;
		*flags &= 0xffff00ff;
	}
}

/* ---- TabbedTextOut of W text (Wine's TEXT_TabbedTextOut algorithm) ----
 * Tabs to the given stops (one stop: every multiple of it; none: every 8 average character widths) from org; a
 * negative stop right-aligns the text after it. Returns MAKELONG(width, height). draw: ExtTextOutW or the like; NULL only measures (GetTabbedTextExtent). */
static LONG dte_tabbed(HDC hdc, int x, int y, LPCWSTR s, int count, int nstops, const INT* stops, int org,
	BOOL (WINAPI* draw)(HDC, int, int, UINT, const RECT*, LPCWSTR, UINT, const INT*))
{
	TEXTMETRICA tm;
	SIZE ext;
	int defw, start = x;
	ext.cx = ext.cy = 0;
	if (!stops)
		nstops = 0;
	memset(&tm, 0, sizeof(tm));
	GetTextMetricsA(hdc, &tm);
	if (nstops == 1)
	{
		defw = *stops;
		nstops = 0;
	}
	else
		defw = 8 * tm.tmAveCharWidth;
	while (count > 0)
	{
		RECT r;
		int x0 = x, i, j;
		r.left = x0;
		for (i = 0 ; i < count && s[i] == '\t' ; i++)
			;
		for (j = i ; j < count && s[j] != '\t' ; j++)
			;
		ext.cx = 0;
		ext.cy = tm.tmHeight;
		if (j > i)
			GetTextExtentPoint32W(hdc, s + i, j - i, &ext);
		if (i)
		{
			for ( ; nstops >= i ; stops++, nstops--)
			{
				if (org + (*stops < 0 ? -*stops : *stops) > x)
				{
					if (stops[i - 1] >= 0)
					{
						x0 = org + stops[i - 1];
						x = x0 + ext.cx;
						break;
					}
					else if (org - stops[i - 1] - ext.cx > x)
					{
						x = org - stops[i - 1];
						x0 = x - ext.cx;
						break;
					}
				}
			}
			if (nstops < i && defw > 0)
			{
				x0 = org + ((x - org) / defw + i) * defw;
				x = x0 + ext.cx;
			}
			else if (nstops < i && defw < 0)
			{
				x = org + ((x - org + ext.cx) / -defw + i) * -defw;
				x0 = x - ext.cx;
			}
		}
		else
			x += ext.cx;
		if (draw)
		{
			r.top = y;
			r.right = x;
			r.bottom = y + ext.cy;
			draw(hdc, x0, y, GetBkMode(hdc) == OPAQUE ? ETO_OPAQUE : 0, &r, s + i, j - i, NULL);
		}
		count -= j;
		s += j;
	}
	if (!ext.cy)
		ext.cy = tm.tmHeight;
	return MAKELONG(x - start, ext.cy);
}

#endif
