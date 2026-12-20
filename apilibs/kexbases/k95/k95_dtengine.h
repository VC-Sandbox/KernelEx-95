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
 *  Parity round 5 held the layout against 98 SE's own DrawTextA (verify/k98dtxt.c, log s98r3; with Arial and
 *  Courier New widths from the font files the layout reproduces 98's return values, rectangles, DT_MODIFYSTRING
 *  buffers and uiLengthDrawn in 7072 of 7074 cases) and departs from Wine where 98 does:
 *  - a count of 0 answers 1 and draws nothing; an empty text is no line (answer 1) or, with DT_SINGLELINE, one
 *    empty line placed by DT_VCENTER/DT_BOTTOM; DT_VCENTER puts the line at top + (height - line height) / 2;
 *  - the prefix underline covers the whole character; a '&' that ends the text draws nothing and underlines the
 *    width of the terminator; DT_INTERNAL takes the line height from the system font;
 *  - DT_WORDBREAK also breaks at a tab that DT_EXPANDTABS does not expand; with DT_EXPANDTABS a tab that would pass
 *    the right edge ends the line, and a word after a tab that does not fit starts the next one; DT_TABSTOP with a
 *    tab length of 0 expands tabs to nothing; DT_CALCRECT with DT_WORDBREAK lays the text out again in the width
 *    of a word wider than the rectangle;
 *  - DT_END_ELLIPSIS works on the source text: units (a '&' counts) go from the end, at least one stays; the last
 *    line runs to the end of the text (line ends drawn as characters, no word break); DT_WORD_ELLIPSIS only cuts a
 *    line that does not fit; DT_PATH_ELLIPSIS separates at '\' and ':' only, puts "..." in front of a line without
 *    a separator (not with DT_MODIFYSTRING);
 *  - DT_MODIFYSTRING writes in place: the text before the line stays, "..." and a terminator follow the kept units;
 *  - uiLengthDrawn counts the source units consumed (prefixes and line ends included), on a single or last line
 *    with an end ellipsis up to and with the "...".
 *  Parity round 6 replayed the probe offline with each font's measured byte widths (k98dtxt [wid], log s98r4; MS Sans
 *  Serif and System as well) and took these rules from 98 SE's lines:
 *  - DT_CENTER rounds a negative half down (a line wider than the rectangle); a word-broken centred line consumes
 *    what a left-aligned one does; DT_RIGHT keeps a tab that is the first unit not fitting for the next line;
 *  - DT_EXPANDTABS counts in USER's system font character width when the stock system font is selected;
 *  - the prefix underline after a "..." put in front of a path moves with the text.
 *  Parity round 7 (log s98g, [rows2] and [msw]): DT_RIGHT keeps a space that does not fit, and the space after a
 *  word wider than the rectangle, for the next line; with DT_MODIFYSTRING an end ellipsis does not reach past the
 *  end of the text (it cuts one unit more where "..." would end beyond it, also when that fits exactly).
 *  Parity round 11 (log s98h/s98r8, [pe7]: DT_PATH_ELLIPSIS with DT_END_ELLIPSIS or DT_WORD_ELLIPSIS and DT_WORDBREAK,
 *  160 cases; every value equals 98's, every drawing is confirmed by a 95 pixel hash of the same segments or by the
 *  drawn rows' extents):
 *  - a word-broken line without a separator gets the path "..." in front only when an end or word ellipsis also
 *    cuts it: then "..." + the kept source units + "..." (units go until both fit); else the line stays as it is
 *    (with DT_RIGHT such a line ends at the right edge either way, so its pixels do not tell);
 *  - with a path and a word ellipsis the last line runs to the end of the text, as with an end ellipsis;
 *  - DT_MODIFYSTRING writes every line's ellipsis (each "..." and terminator), a word-broken line's break unit
 *    becomes a terminator too, and the "..." does not reach past the end of a word-broken line.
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

/* end ellipsis: cut str (length *len, room max) until it and "..." fit into width; *before: the units kept */
static void dte_ellipsify(dte_ctx* c, WCHAR* str, int max, int* len, int width, SIZE* size, int* before, int* elen)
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
}

static BOOL dte_has_sep(const WCHAR* s, int n)
{
	int i;
	for (i = 0 ; i < n ; i++)
		if (s[i] == '\\' || s[i] == ':')
			return TRUE;
	return FALSE;
}

/* path ellipsis: "..." before the last '\' or ':' (98 SE: a '/' is no separator), eating the units before it until
 * the line fits; a line without a separator gets "..." in front of it and loses nothing (FALSE: no separator - 98 SE
 * then leaves a DT_MODIFYSTRING text as it is) */
static BOOL dte_path_ellipsify(dte_ctx* c, WCHAR* str, int max, int* len, int width, SIZE* size, dte_ellip* pe)
{
	int le = 3, trailing, under, i, sep;
	WCHAR* slash;
	if (!max)
		return FALSE;
	slash = NULL;
	for (i = 0 ; i < *len ; i++)
		if (str[i] == '\\' || str[i] == ':')
			slash = str + i;
	if (le >= max)
		le = max - 1;
	if (*len + le >= max)
		*len = max - le - 1;
	sep = slash != NULL;
	if (!slash)
		slash = str;
	if (slash - str > *len)
		return FALSE;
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
	return sep;
}

/* a break point of DT_WORDBREAK: a space, and a tab that DT_EXPANDTABS does not expand (98 SE) */
static int dte_brk(WCHAR ch, int format)
{
	return ch == DTE_SPACE || (ch == DTE_TAB && !(format & DT_EXPANDTABS));
}
#define DTE_BRK(ch) dte_brk(ch, format)

/* word break: str (length *len) does not fit, fit units do; shorten *len to the last word that fits and say in
 * *used how many units of the line that consumes (a space after the break is consumed too).
 * Parity round 6 (k98dtxt with each font's [wid] widths, replayed offline): DT_CENTER leaves the break unit out of
 * the line as Wine does, but consumes what a left-aligned line consumes (the break unit and one more space or tab
 * after it: Arial "   spaces   around   " in 60 pixels centres " around   "); DT_RIGHT keeps a tab that is itself
 * the first unit that does not fit for the next line (Arial and System "Tab\there\tand\tthere" in 60 pixels: the
 * second line is "\tand", the third "there"). A tab that is the only unit of the line is consumed: the line must
 * take at least one unit ("\tx" in 0 pixels would loop for ever).
 * Parity round 7 (k98dtxt [rows2], s98g): the same holds for a space - DT_RIGHT consumes a break unit only when it
 * fits, and never the space after a word wider than the rectangle. The kept space starts the next line, which
 * becomes an empty line when the following word does not fit after it: Courier New "...text for wrapping" in 64
 * pixels draws "text for", an empty line and "wrapping" (98: 9 lines, left-aligned 8), and the path
 * "C:\Program Files\Some Folder\Sub\file name.txt" in 60 pixels has an empty line after each word wider than
 * the rectangle (Arial and System 6 lines, the last " name.txt" fits; Courier New 7). */
static void dte_word_break(dte_ctx* c, WCHAR* str, int* len, int format, int fit, int* used, SIZE* size)
{
	WCHAR* p = str + fit;           /* the first unit that does not fit */
	int word_fits = 1;
	if (!fit)
		;                           /* not even the first unit fits: as if it did */
	else if (DTE_BRK(*p))
		p--;                        /* the word just fitted */
	else
	{
		while (p > str && !DTE_BRK(*(--p)))
			;
		word_fits = (p != str || DTE_BRK(*p));
	}
	if (word_fits)
	{
		int next_space, used_left = -1;
		if (format & DT_CENTER)
		{
			const WCHAR* q = p + 1;
			used_left = (int) (q - str) + ((q - str) < *len && DTE_BRK(*q));
		}
		if (!(format & (DT_RIGHT | DT_CENTER)) || !DTE_BRK(*p))
			p++;
		next_space = (p - str) < *len && DTE_BRK(*p);
		if ((format & DT_RIGHT) && p == str + fit && p > str)
			next_space = 0;
		*len = (int) (p - str);
		*used = *len;
		if (next_space)
			(*used)++;
		if (used_left >= 0)
			*used = used_left;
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
		while (p - str < *len && !DTE_BRK(*p))
			p++;
		*used = (int) (p - str);
		if (p - str < *len && !(format & DT_RIGHT))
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

/* where the prefix underline goes after an ellipsis took part of the line (-1: none); a unit after the ellipsis
 * moves by its length less the units it replaced, also when it replaced none (98 SE's "..." in front of a path
 * without a separator: k98dtxt "PE|SL r1" of "Save &As..." underlines the 'A', not the unit three to its left) */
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
				result = i < pe->before ? i : i - pe->under + pe->len;
			ns--;
		}
	}
	return result;
}

/* the units of n source units s (at source offset off) and "..." after them as drawn: prefixes processed as in a
 * line (a '&' before the "..." underlines the first '.'); *prefix: the underlined unit (-1 none); returns the count */
static int dte_prefix_line(const WCHAR* s, int n, int off, WCHAR* d, int* sm, int max, UINT format, int* prefix)
{
	int i = 0, j = 0, total = n + 3;
	*prefix = -1;
	while (i < total && j < max)
	{
		WCHAR ch = i < n ? s[i] : '.';
		if (!(format & DT_NOPREFIX) && (ch == DTE_PREFIX || ch == DTE_ALPHA_PREFIX) && i + 1 < total)
		{
			WCHAR nx = i + 1 < n ? s[i + 1] : '.';
			i++;
			if (nx == DTE_PREFIX)
			{
				sm[j] = off + i;
				d[j++] = nx;
				i++;
			}
			else
				*prefix = j;
			continue;
		}
		sm[j] = off + (i < n ? i : n);
		d[j++] = ch;
		i++;
	}
	return j;
}

/* how an ellipsis changed a line, for DT_MODIFYSTRING (source offsets; -1: no ellipsis) */
typedef struct
{
	int end_at;         /* end ellipsis: "..." and the terminator go at this source offset */
	int path_from;      /* path ellipsis: source units [path_from, path_to) become "..." */
	int path_to;
	int line_end;       /* the source offset after the line's last unit */
	int drawn_end;      /* uiLengthDrawn after this line (-1: the units consumed) */
	int brk;            /* the source offset of the break unit after a word-broken line (-1: none) */
} dte_mod;

#define DTE_PUT() do { if (j < maxl) { smap[j] = off + i; dest[j++] = str[i]; } i++; } while (0)

/* the next line of str (count units left, str at source offset off) into dest (smap: the source offset of each
 * dest unit); returns the rest (NULL at the end) */
static const WCHAR* dte_next_line(dte_ctx* c, const WCHAR* str, int off, int* count, WCHAR* dest, int* smap, int* len,
	int width, UINT format, SIZE* retsize, int last_line, dte_mod* mod, int tabwidth, int* prefix_offset, dte_ellip* pe)
{
	int i = 0, j = 0, plen = 0, maxl = *len - 1;
	/* 98 SE: the last line with an end ellipsis runs to the end of the text, line ends drawn as characters; with
	 * DT_WORDBREAK so does the last line with a path and a word ellipsis (k98dtxt [pe7], log s98h) */
	int one_line = (format & DT_SINGLELINE) || (last_line && ((format & DT_END_ELLIPSIS) ||
		(format & (DT_WORDBREAK | DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS)) ==
			(DT_WORDBREAK | DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS)));
	/* 98 SE, [pe7]: a word-broken line without a path separator (no DT_MODIFYSTRING) gets the "..." in front only
	 * together with an end or word ellipsis, which then cuts the line behind it; otherwise it stays as it is */
	int front_dots = 0, wordbreak = (format & DT_WORDBREAK) != 0;
	SIZE size;
	if (one_line)
		format &= ~DT_WORDBREAK;      /* ... and is not broken at words: the ellipsis cuts it */
	size.cx = size.cy = 0;
	*prefix_offset = -1;
	retsize->cy = 0;
	mod->end_at = mod->path_from = mod->path_to = mod->drawn_end = mod->brk = -1;
	while (*count)
	{
		int seg_i, seg_count, seg_j, j_in_seg, max_seg_width, num_fit, word_broken, line_fits, ellipsified, wb_end;
		/* leading tabs; with DT_WORDBREAK a tab that would pass the right edge ends the line (98 SE: the tab is
		 * consumed and not part of the line's width) */
		if (str[i] == DTE_TAB && (format & DT_EXPANDTABS))
		{
			do
			{
				int np = tabwidth ? ((plen / tabwidth) + 1) * tabwidth : plen;
				if ((format & DT_WORDBREAK) && j > 0 && np > width)
				{
					(*count)--, i++;
					mod->line_end = off + i - 1;
					retsize->cx = plen;
					*len = j;
					return *count ? str + i : NULL;
				}
				plen = np;
				(*count)--;
				DTE_PUT();
			}
			while (*count && str[i] == DTE_TAB);
		}
		/* up to the next tab, line end or the end */
		seg_i = i;
		seg_count = *count;
		seg_j = j;
		while (*count && (str[i] != DTE_TAB || !(format & DT_EXPANDTABS)) &&
				((str[i] != DTE_CR && str[i] != DTE_LF) || one_line))
		{
			if (format & DT_NOPREFIX)
			{
				(*count)--;
				DTE_PUT();
				continue;
			}
			if (str[i] == DTE_PREFIX && *count == 1)
			{
				/* a '&' that ends the text: 98 SE draws nothing for it and underlines the terminator's width */
				(*count)--, i++;
				*prefix_offset = j;
				continue;
			}
			if (*count <= 1)
			{
				(*count)--;
				DTE_PUT();
				continue;
			}
			if (str[i] == DTE_PREFIX || str[i] == DTE_ALPHA_PREFIX)
			{
				(*count)--, i++;                /* the prefix itself goes */
				if (str[i] == DTE_PREFIX)
				{
					(*count)--;                 /* "&&": one '&' */
					DTE_PUT();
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
				DTE_PUT();
			}
		}
		/* measure the segment; word break and ellipses */
		j_in_seg = j - seg_j;
		max_seg_width = width - plen;
		dte_fit(c, dest + seg_j, j_in_seg, max_seg_width, &num_fit, &size);
		word_broken = 0;
		wb_end = seg_i;
		line_fits = num_fit >= j_in_seg;
		if (!line_fits && (format & DT_WORDBREAK) && seg_j > 0)
		{
			/* 98 SE: a word after a tab that does not fit where the tab put it starts the next line */
			int w = 0;
			SIZE ws;
			while (w < j_in_seg && !dte_brk(dest[seg_j + w], format))
				w++;
			if (dte_extent(c, dest + seg_j, w, &ws) && ws.cx > max_seg_width)
			{
				mod->line_end = off + seg_i;
				*count = seg_count;
				retsize->cx = plen;
				*len = seg_j;
				return str + seg_i;
			}
		}
		if (!line_fits && (format & DT_WORDBREAK))
		{
			const WCHAR* s;
			int used;
			dte_word_break(c, dest + seg_j, &j_in_seg, format, num_fit, &used, &size);
			/* the source offset after the broken line, taken before a path ellipsis changes dest (a "..." put in
			 * front of a line without a separator has no smap entries) */
			wb_end = j_in_seg ? smap[seg_j + j_in_seg - 1] - off + 1 : seg_i;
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
		if (!line_fits && (format & DT_PATH_ELLIPSIS) && !(format & DT_MODIFYSTRING) &&
				wordbreak && (format & (DT_END_ELLIPSIS | DT_WORD_ELLIPSIS)) &&
				!dte_has_sep(dest + seg_j, j_in_seg))
			front_dots = 1;
		else if (!line_fits && (format & DT_PATH_ELLIPSIS) &&
				(!(format & DT_MODIFYSTRING) || dte_has_sep(dest + seg_j, j_in_seg)))
		{
			/* 98 SE: without a separator the line gets "..." in front, but not with DT_MODIFYSTRING */
			int sep_src;
			BOOL sep = dte_path_ellipsify(c, dest + seg_j, maxl - seg_j, &j_in_seg, max_seg_width, &size, pe);
			if (sep)
			{
				/* the source units the "..." replaced (smap still holds the line before the change) */
				sep_src = smap[seg_j + pe->before + pe->under];
				mod->path_from = smap[seg_j + pe->before];
				mod->path_to = sep_src;
			}
			line_fits = size.cx <= max_seg_width;
			ellipsified = 1;
		}
		/* 98 SE: DT_WORD_ELLIPSIS cuts a line that does not fit, as DT_END_ELLIPSIS does; only DT_END_ELLIPSIS
		 * also marks a last line that more text follows */
		if ((!line_fits && (format & DT_WORD_ELLIPSIS)) || ((format & DT_END_ELLIPSIS) &&
				((last_line && *count) || (dte_rest_is_newline(*count, str + i) && !line_fits))))
		{
			if (mod->path_from < 0)
			{
				/* 98 SE puts the ellipsis into the source text: units of the source (a prefix counts as one) go
				 * from the end, at least one stays, until the line with "..." after them fits */
				int src_end = word_broken ? wb_end : i;
				int k = src_end - seg_i, po;
				/* 98 SE: with DT_MODIFYSTRING the "..." does not reach past the end of the text (System font
				 * "andxthere" in 64 pixels: "andxthe..." fits exactly but 98 writes and draws "andxth..."), and
				 * on a word-broken line not past the line's end ([pe7], log s98h: System "andxthere andxthere
				 * andxthere" with DT_WORD_ELLIPSIS in 64 pixels, "andxth..." on every line) */
				int lim = word_broken ? wb_end : i + *count;
				if ((format & DT_MODIFYSTRING) && k > 1 && seg_i + k + 3 > lim)
				{
					k = lim - seg_i - 3;
					if (k < 1)
						k = 1;
				}
				/* [pe7]: "..." in front of the kept units and "..." after them (the units go until both fit) */
				int fd = front_dots ? 3 : 0, d;
				for (d = 0 ; d < fd ; d++)
				{
					dest[seg_j + d] = '.';
					smap[seg_j + d] = off + seg_i;
				}
				for (;;)
				{
					j_in_seg = fd + dte_prefix_line(str + seg_i, k, off + seg_i, dest + seg_j + fd, smap + seg_j + fd,
						maxl - seg_j - fd, format, &po);
					if (!dte_extent(c, dest + seg_j, j_in_seg, &size) || k <= 1 || size.cx <= max_seg_width)
						break;
					k--;
				}
				*prefix_offset = po < 0 ? -1 : seg_j + fd + po;
				mod->end_at = off + seg_i + k;
				if (word_broken && wb_end < i)
					mod->brk = off + wb_end;
				/* uiLengthDrawn: up to the "..." on a single or last line, else the units consumed (98 SE) */
				mod->drawn_end = ((format & DT_SINGLELINE) || one_line) ? mod->end_at + 3 : -1;
				pe->before = j_in_seg;
				pe->under = pe->after = pe->len = 0;
				ellipsified = 2;
			}
			else
			{
				int before, le;
				smap[seg_j + j_in_seg] = off + i;
				dte_ellipsify(c, dest + seg_j, maxl - seg_j, &j_in_seg, max_seg_width, &size, &before, &le);
				if (before > pe->before)
					pe->after = before - pe->before - pe->len;     /* after a path ellipsis */
				else
				{
					pe->before = before;
					pe->len = le;
				}
				ellipsified = 1;
			}
			line_fits = size.cx <= max_seg_width;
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
		if ((ellipsified == 1 || (word_broken && ellipsified != 2)) && *prefix_offset >= seg_j + pe->before)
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
			mod->line_end = off + i;
			(*count)--, i++;
			if (*count && (str[i] == DTE_CR || str[i] == DTE_LF) && str[i] != str[i - 1])
				(*count)--, i++;
			retsize->cx = plen;
			*len = j;
			return str + i;
		}
		/* else a tab: the next segment */
	}
	mod->line_end = off + i;
	retsize->cx = plen;
	*len = j;
	return *count ? str + i : NULL;
}

/* the prefix underline under unit offset of the segment drawn at x: from the unit's left edge for its whole width
 * (98 SE; for a '&' at the end of the text the width of the terminator after it) */
static void dte_underscore(dte_ctx* c, int x, int y, const WCHAR* str, int offset, const RECT* rect)
{
	SIZE size;
	POINT cp;
	int px, pend;
	HPEN pen, old;
	dte_extent(c, str, offset, &size);
	px = x + size.cx;
	dte_extent(c, str, offset + 1, &size);
	pend = x + size.cx;
	if (rect)
	{
		int lo = rect->top < rect->bottom ? rect->top : rect->bottom;
		int hi = rect->top < rect->bottom ? rect->bottom : rect->top;
		if (px >= rect->right || pend <= rect->left || y < lo || y >= hi)
			return;
		if (px < rect->left)
			px = rect->left;
		if (pend > rect->right)
			pend = rect->right;
	}
	pen = CreatePen(PS_SOLID, 1, GetTextColor(c->hdc));
	old = (HPEN) SelectObject(c->hdc, pen);
	/* the line moves the DC's current position: put the caller's back (98 SE keeps it, verify/k98dtxt.c [cp]) */
	MoveToEx(c->hdc, px, y, &cp);
	LineTo(c->hdc, pend, y);
	MoveToEx(c->hdc, cp.x, cp.y, NULL);
	SelectObject(c->hdc, old);
	DeleteObject(pen);
}

/* the line height DT_INTERNAL measures with: the system font's */
static int dte_system_height(HDC hdc, int ext)
{
	TEXTMETRICA tm;
	HGDIOBJ old = SelectObject(hdc, GetStockObject(SYSTEM_FONT));
	memset(&tm, 0, sizeof(tm));
	GetTextMetricsA(hdc, &tm);
	SelectObject(hdc, old);
	return ext ? tm.tmHeight + tm.tmExternalLeading : tm.tmHeight;
}

/* write an ellipsis DT_MODIFYSTRING asks for into the text (in place, as 98 SE: the units before the line stay;
 * "..." and a terminator; a path ellipsis keeps the rest of the line after it); returns the units written up to and
 * with the terminator */
static int dte_modify(WCHAR* str, const dte_mod* m)
{
	int k;
	if (m->path_from >= 0)
	{
		int n = m->line_end - m->path_to;
		memmove(str + m->path_from + 3, str + m->path_to, n * sizeof(WCHAR));
		memcpy(str + m->path_from, dte_ellipsis, 3 * sizeof(WCHAR));
		k = m->path_from + 3 + n;
	}
	else
	{
		k = m->end_at;
		memcpy(str + k, dte_ellipsis, 3 * sizeof(WCHAR));
		k += 3;
	}
	str[k++] = 0;
	/* 98 SE ([pe7], log s98h): a word-broken line with an ellipsis also ends at its break unit */
	if (m->brk >= k)
	{
		str[m->brk] = 0;
		k = m->brk + 1;
	}
	return k;
}

/* n / 2 rounded down: 98 SE centres a line wider than the rectangle one pixel further left than C's division
 * when the difference is odd (k98dtxt "SL|C r1": every odd negative difference in all four fonts, no even one) */
static int dte_half(int n)
{
	return n >= 0 ? n / 2 : -((1 - n) / 2);
}

/* the average character width DT_EXPANDTABS counts in: tmAveCharWidth, but for the stock system font USER's own
 * system font character width (98 SE, k98dtxt "ET": System 8 = the dialog base unit, tmAveCharWidth 7; MS Sans
 * Serif, Arial and Courier New tmAveCharWidth) */
static int dte_tab_ave(HDC hdc, const TEXTMETRICA* tm)
{
	if (GetCurrentObject(hdc, OBJ_FONT) == GetStockObject(SYSTEM_FONT))
	{
		int w = LOWORD(GetDialogBaseUnits());
		if (w > 0)
			return w;
	}
	return tm->tmAveCharWidth;
}

/* DrawTextEx on units: str has count units (count >= 0; the caller resolved -1) with room for count + 8; with
 * DT_MODIFYSTRING an ellipsis is written into str and *modified says how many units to copy back (0: none). line
 * and smap have room for count + 8. */
static int dte_draw(dte_ctx* c, WCHAR* str, int count, WCHAR* line, int* smap, RECT* rect, UINT flags,
	DRAWTEXTPARAMS* dtp, int* modified)
{
	SIZE size;
	const WCHAR* p;
	TEXTMETRICA tm;
	int len, lh, lmargin = 0, rmargin = 0, x, y, width, wrap;
	int max_width, last_line, tabwidth = 0, prefix_offset, invert_y = 0, pass;
	dte_ellip ellip;
	dte_mod mod;
	WCHAR* mout = NULL;     /* DT_MODIFYSTRING: the text with every line's ellipsis (98 SE writes each one) */
	int nmod = 0;
	*modified = 0;
	if (flags & DT_SINGLELINE)
		flags &= ~DT_WORDBREAK;
	memset(&tm, 0, sizeof(tm));
	GetTextMetricsA(c->hdc, &tm);
	c->height = tm.tmHeight;
	if (flags & DT_INTERNAL)
		lh = dte_system_height(c->hdc, flags & DT_EXTERNALLEADING);
	else
		lh = (flags & DT_EXTERNALLEADING) ? tm.tmHeight + tm.tmExternalLeading : tm.tmHeight;
	if (GetGraphicsMode(c->hdc) == GM_COMPATIBLE)
	{
		SIZE we, ve;
		GetWindowExtEx(c->hdc, &we);
		GetViewportExtEx(c->hdc, &ve);
		if ((we.cy > 0) != (ve.cy > 0))
			invert_y = 1;
	}
	width = rect->right - rect->left;
	if (dtp)
	{
		lmargin = dtp->iLeftMargin;
		rmargin = dtp->iRightMargin;
		width -= lmargin + rmargin;
		dtp->uiLengthDrawn = 0;
	}
	if (flags & DT_EXPANDTABS)
	{
		/* 98 SE: DT_TABSTOP with a tab length of 0 expands tabs to nothing */
		int tabstop = ((flags & DT_TABSTOP) && dtp) ? dtp->iTabLength : 8;
		tabwidth = dte_tab_ave(c->hdc, &tm) * tabstop;
		if (tabwidth < 0)
			tabwidth = 1;
	}
	if (flags & DT_CALCRECT)
		flags |= DT_NOCLIP;
	wrap = width;
	for (pass = 0 ; ; pass++)
	{
		max_width = 0;
		nmod = 0;
		if (mout)
			memcpy(mout, str, count * sizeof(WCHAR));
		y = rect->top;
		p = str;
		if (!count && !(flags & DT_SINGLELINE))
			p = NULL;                       /* an empty text has no line (98 SE: the result is 1) */
		while (p)
		{
			int left = count - (int) (p - str);
			x = rect->left;
			if (!(flags & (DT_CENTER | DT_RIGHT)))
				x += lmargin;
			len = count + 8;
			if (invert_y)
				last_line = !(flags & DT_NOCLIP) && y - ((flags & DT_EDITCONTROL) ? 2 * lh - 1 : lh) < rect->bottom;
			else
				last_line = !(flags & DT_NOCLIP) && y + ((flags & DT_EDITCONTROL) ? 2 * lh - 1 : lh) > rect->bottom;
			p = dte_next_line(c, p, (int) (p - str), &left, line, smap, &len, wrap, flags, &size, last_line,
				&mod, tabwidth, &prefix_offset, &ellip);
			if (prefix_offset >= len)
				line[len] = (mod.line_end < count) ? str[mod.line_end] : 0;   /* the unit the underline measures */
			if ((flags & DT_MODIFYSTRING) && (mod.end_at >= 0 || mod.path_from >= 0))
			{
				int k;
				if (!mout)
				{
					mout = (WCHAR*) HeapAlloc(GetProcessHeap(), 0, (count + 8) * sizeof(WCHAR));
					if (mout)
						memcpy(mout, str, count * sizeof(WCHAR));
				}
				if (mout)
				{
					k = dte_modify(mout, &mod);
					if (k > nmod)
						nmod = k;
				}
			}
			if (flags & DT_CENTER)
				x = dte_half(rect->left + lmargin + rect->right - rmargin - size.cx);
			else if (flags & DT_RIGHT)
				x = rect->right - rmargin - size.cx;
			if (flags & DT_SINGLELINE)
			{
				if (flags & DT_VCENTER)
					y = invert_y ? rect->top - (rect->top - rect->bottom - lh) / 2 :
						rect->top + (rect->bottom - rect->top - lh) / 2;
				else if (flags & DT_BOTTOM)
					y = rect->bottom + (invert_y ? lh : -lh);
			}
			if (!(flags & DT_CALCRECT))
			{
				const WCHAR* s = line;
				int xseg = x, n = len;
				if (!n && prefix_offset == 0)
					dte_underscore(c, xseg, y + tm.tmAscent + 1, s, 0, (flags & DT_NOCLIP) ? NULL : rect);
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
						{
							if (mout)
								HeapFree(GetProcessHeap(), 0, mout);
							return 0;
						}
					}
					else
						len_seg = n;
					if (len_seg && !c->draw(c, xseg, y, ((flags & DT_NOCLIP) ? 0 : ETO_CLIPPED) |
							((flags & DT_RTLREADING) ? ETO_RTLREADING : 0), rect, s, len_seg))
					{
						if (mout)
							HeapFree(GetProcessHeap(), 0, mout);
						return 0;
					}
					if (prefix_offset != -1 && prefix_offset <= len_seg && (prefix_offset < len_seg || len_seg == n))
						dte_underscore(c, xseg, y + tm.tmAscent + 1, s, prefix_offset,
							(flags & DT_NOCLIP) ? NULL : rect);
					n -= len_seg;
					s += len_seg;
					if (n)
					{
						n--;
						s++;
						xseg += tabwidth ? ((ss.cx / tabwidth) + 1) * tabwidth : ss.cx;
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
			if (size.cx > max_width)
				max_width = size.cx;
			y += invert_y ? -lh : lh;
			if (dtp)    /* 98 SE: the source units consumed; with an end ellipsis up to it and the "..." */
				dtp->uiLengthDrawn = mod.drawn_end >= 0 ? (UINT) mod.drawn_end : p ? (UINT) (p - str) : (UINT) count;
			if (last_line)
				break;
		}
		/* 98 SE's DT_CALCRECT with DT_WORDBREAK: a word wider than the rectangle widens it, and the text is laid
		 * out again in that width */
		if (pass || !(flags & DT_CALCRECT) || !(flags & DT_WORDBREAK) || max_width <= wrap)
			break;
		wrap = max_width;
	}
	if (mout)
	{
		if (nmod)
		{
			memcpy(str, mout, nmod * sizeof(WCHAR));
			*modified = nmod;
		}
		HeapFree(GetProcessHeap(), 0, mout);
	}
	if (flags & DT_CALCRECT)
	{
		rect->right = rect->left + max_width;
		rect->bottom = y;
		if (dtp)
			rect->right += lmargin + rmargin;
	}
	if (!count && !(flags & DT_SINGLELINE))
		return 1;
	return y - rect->top;          /* negative in a y-up mapping mode, as 98 SE */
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

/* DrawTextExW on units u (count units, count >= 0, room for count + 8): with DT_MODIFYSTRING an ellipsis is
 * written into u and *mod says how many units to copy back (0: nothing changed) */
static int dte_units(const dte_gdi* g, BOOL ansi, HDC hdc, WCHAR* u, int count, RECT* rect, UINT flags,
	DRAWTEXTPARAMS* dtp, int* mod)
{
	dte_ctx c;
	WCHAR lbuf[264];
	int mbuf[264];
	WCHAR* line = count + 8 <= 264 ? lbuf : (WCHAR*) HeapAlloc(GetProcessHeap(), 0, (count + 8) * sizeof(WCHAR));
	int* smap = count + 8 <= 264 ? mbuf : (int*) HeapAlloc(GetProcessHeap(), 0, (count + 8) * sizeof(int));
	int r;
	*mod = 0;
	if (!line || !smap)
	{
		if (line && line != lbuf)
			HeapFree(GetProcessHeap(), 0, line);
		if (smap && smap != mbuf)
			HeapFree(GetProcessHeap(), 0, smap);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return 0;
	}
	c.hdc = hdc;
	c.extent = ansi ? dte_cbA_extent : dte_cbW_extent;
	c.draw = ansi ? dte_cbA_draw : dte_cbW_draw;
	c.user = (void*) g;
	c.height = 0;
	r = dte_draw(&c, u, count, line, smap, rect, flags, dtp, mod);
	if (line != lbuf)
		HeapFree(GetProcessHeap(), 0, line);
	if (smap != mbuf)
		HeapFree(GetProcessHeap(), 0, smap);
	return r;
}

/* 98 SE: a count of 0 draws nothing and answers 1 (also with a NULL string); an empty text is laid out as no line
 * (DT_SINGLELINE: one empty line, placed by DT_VCENTER/DT_BOTTOM) */
static int dte_DrawTextExW(const dte_gdi* g, HDC hdc, LPWSTR str, int count, LPRECT rect, UINT flags,
	LPDRAWTEXTPARAMS dtp)
{
	WCHAR buf[264];
	WCHAR* u;
	int r, mod;
	if (!rect)
		return 0;
	if (!count)
		return 1;
	if (!str)
		return 0;
	if (dtp && dtp->cbSize != sizeof(DRAWTEXTPARAMS))
		return 0;
	if (count == -1)
		count = lstrlenW(str);
	if (count < 0)
		return 0;
	/* with DT_MODIFYSTRING the caller's string may grow by up to 4 units (an ellipsis) */
	u = count + 8 <= 264 ? buf : (WCHAR*) HeapAlloc(GetProcessHeap(), 0, (count + 8) * sizeof(WCHAR));
	if (!u)
		return 0;
	memcpy(u, str, count * sizeof(WCHAR));
	r = dte_units(g, FALSE, hdc, u, count, rect, flags, dtp, &mod);
	if (mod > count + 4)
		mod = count + 4;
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
	if (!rect)
		return 0;
	if (!count)
		return 1;
	if (!str)
		return 0;
	if (dtp && dtp->cbSize != sizeof(DRAWTEXTPARAMS))
		return 0;
	if (count == -1)
		count = lstrlenA(str);
	if (count < 0)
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

/* ---- TabbedTextOut of W text (Wine's TEXT_TabbedTextOut brought to 98 SE's measured rules) ----
 * Tabs to the given stops (one stop: every multiple of it; none: every deftab units, 0: 8 average character widths)
 * from org; a negative stop right-aligns the text after it. 98 SE (verify/k98dtxt.c [tab], log s98r3) takes each tab
 * on its own: the first stop beyond the current position; a negative stop only when the text after it fits between
 * the position and the stop (else the next stop); past the last stop the next multiple of the default tab width
 * (not of the last stop). Returns MAKELONG(width, height). draw: ExtTextOutW or the like; NULL only measures
 * (GetTabbedTextExtent). */
static LONG dte_tabbed(HDC hdc, int x, int y, LPCWSTR s, int count, int nstops, const INT* stops, int org,
	BOOL (WINAPI* draw)(HDC, int, int, UINT, const RECT*, LPCWSTR, UINT, const INT*), int deftab)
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
		defw = deftab > 0 ? deftab : 8 * tm.tmAveCharWidth;
	while (count > 0)
	{
		RECT r;
		int x0 = x, i, j, k;
		r.left = x0;
		for (i = 0 ; i < count && s[i] == '\t' ; i++)
			;
		for (j = i ; j < count && s[j] != '\t' ; j++)
			;
		ext.cx = 0;
		ext.cy = tm.tmHeight;
		if (j > i)
			GetTextExtentPoint32W(hdc, s + i, j - i, &ext);
		for (k = 0 ; k < i ; k++)
		{
			/* the text after this tab: the segment after the last of consecutive tabs, nothing after the others */
			int e = k == i - 1 ? ext.cx : 0, n, done = 0;
			for (n = 0 ; n < nstops ; n++)
			{
				int st = stops[n];
				if (org + (st < 0 ? -st : st) <= x)
					continue;
				if (st >= 0)
				{
					x0 = org + st;
					done = 1;
					break;
				}
				if (org - st - e > x)
				{
					x0 = org - st - e;
					done = 1;
					break;
				}
			}
			if (!done && defw > 0)
				x0 = org + ((x - org) / defw + 1) * defw;
			else if (!done && defw < 0)
				x0 = org + ((x - org + e) / -defw + 1) * -defw - e;
			else if (!done)
				x0 = x;
			x = x0 + e;
		}
		if (!i)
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
