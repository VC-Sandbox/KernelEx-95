/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USP10.DLL for Windows 95 (Windows 98 SE has Uniscribe 1.0175, Windows 95 has none): the DLL entry and the
 *  ScriptString functions, which itemize, shape and place a whole string for a DC and draw, measure and hit-test
 *  it. As measured on Windows 98 SE: tab stops every eight average character widths, SSA_CLIP keeps the characters
 *  that fit, SSA_FIT gives every character half of an even share of the missing width and the rest to the blanks,
 *  SSA_HOTKEY hides '&' and underlines the next character, SSA_PASSWORD repeats the first character, and without
 *  SSA_GLYPHS there is
 *  nothing to draw or order.
 */
#include "usp_int.h"

extern HRESULT WINAPI x95_ScriptItemize(const WCHAR*, int, int, const SCRIPT_CONTROL*, const SCRIPT_STATE*,
	SCRIPT_ITEM*, int*);
extern HRESULT WINAPI x95_ScriptShape(HDC, SCRIPT_CACHE*, const WCHAR*, int, int, SCRIPT_ANALYSIS*, WORD*, WORD*,
	SCRIPT_VISATTR*, int*);
extern HRESULT WINAPI x95_ScriptPlace(HDC, SCRIPT_CACHE*, const WORD*, int, const SCRIPT_VISATTR*, SCRIPT_ANALYSIS*,
	int*, GOFFSET*, ABC*);
extern HRESULT WINAPI x95_ScriptTextOut(const HDC, SCRIPT_CACHE*, int, int, UINT, const RECT*,
	const SCRIPT_ANALYSIS*, const WCHAR*, int, const WORD*, int, const int*, const int*, const GOFFSET*);
extern HRESULT WINAPI x95_ScriptFreeCache(SCRIPT_CACHE*);
extern HRESULT WINAPI x95_ScriptCacheGetHeight(HDC, SCRIPT_CACHE*, long*);
extern HRESULT WINAPI x95_ScriptGetLogicalWidths(const SCRIPT_ANALYSIS*, int, int, const int*, const WORD*,
	const SCRIPT_VISATTR*, int*);
extern HRESULT WINAPI x95_ScriptLayout(int, const BYTE*, int*, int*);
extern HRESULT WINAPI x95_ScriptGetCMap(HDC, SCRIPT_CACHE*, const WCHAR*, int, DWORD, WORD*);

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(inst);
	return TRUE;
}

#define SSA_SIG 0x41535355                      /* 'USSA' */

typedef struct
{
	SCRIPT_ANALYSIS a;
	int first;                                  /* first character */
	int nch;
	int glyph;                                  /* first glyph */
	int ngl;
} SSA_ITEM;

typedef struct
{
	DWORD sig;
	HDC hdc;
	DWORD flags;
	SCRIPT_CACHE sc;
	int n;                                      /* characters kept (pcOutChars) */
	WCHAR* text;
	int nitems;
	SSA_ITEM* items;
	WORD* glyphs;
	WORD* clust;
	SCRIPT_VISATTR* va;
	int* adv;
	GOFFSET* go;
	int* lw;                                    /* logical widths */
	int* x;                                     /* left edge of each character */
	BYTE* rtl;
	int* order;                                 /* visual position of each character */
	int hotkey;                                 /* character to underline, -1 */
	SIZE size;
} SSA;

static void ssa_free(SSA* s)
{
	if (!s)
		return;
	s->sig = 0;
	x95_ScriptFreeCache(&s->sc);
	usp_free(s->text);
	usp_free(s->items);
	usp_free(s->glyphs);
	usp_free(s->clust);
	usp_free(s->va);
	usp_free(s->adv);
	usp_free(s->go);
	usp_free(s->lw);
	usp_free(s->x);
	usp_free(s->rtl);
	usp_free(s->order);
	usp_free(s);
}

X95 HRESULT WINAPI x95_ScriptStringAnalyse(HDC hdc, const void* pString, int cString, int cGlyphs, int iCharset,
		DWORD dwFlags, int iReqWidth, SCRIPT_CONTROL* psControl, SCRIPT_STATE* psState, const int* piDx,
		SCRIPT_TABDEF* pTabdef, const BYTE* pbInClass, SCRIPT_STRING_ANALYSIS* pssa)
{
	SSA* s;
	SCRIPT_ITEM* it = NULL;
	SCRIPT_CONTROL ctl;
	SCRIPT_STATE st;
	HRESULT hr;
	int i, k, n, ni = 0, ng = 0, maxg, xpos, tabw;
	long height = 0;
	BYTE* levels = NULL;
	int* v2l = NULL;

	if (!hdc || !pString || cString <= 0 || !pssa)
		return E_INVALIDARG;
	*pssa = NULL;
	s = (SSA*) usp_alloc(sizeof(SSA));
	if (!s)
		return E_OUTOFMEMORY;
	s->sig = SSA_SIG;
	s->hdc = hdc;
	s->flags = dwFlags;
	s->hotkey = -1;
	n = cString;
	s->text = (WCHAR*) usp_alloc(sizeof(WCHAR) * (n + 1));
	if (!s->text)
	{
		ssa_free(s);
		return E_OUTOFMEMORY;
	}
	if (iCharset == -1)
		memcpy(s->text, pString, sizeof(WCHAR) * n);
	else
	{
		CHARSETINFO csi;
		UINT cp = TranslateCharsetInfo((DWORD*) (DWORD_PTR) iCharset, &csi, TCI_SRCCHARSET) ? csi.ciACP : CP_ACP;
		n = MultiByteToWideChar(cp, 0, (const char*) pString, cString, s->text, cString);
		if (n <= 0)
		{
			ssa_free(s);
			return E_INVALIDARG;
		}
	}
	if (dwFlags & SSA_PASSWORD)
		for (i = 1; i < n; i++)
			s->text[i] = s->text[0];            /* Windows 98 repeats the first character */
	if (!(dwFlags & SSA_GLYPHS))
	{
		/* nothing to draw: Windows 98 keeps no characters */
		s->n = 0;
		s->nitems = 0;
		*pssa = s;
		return S_OK;
	}
	x95_ScriptCacheGetHeight(hdc, &s->sc, &height);
	s->size.cy = height;
	/* the whole bidirectional algorithm always runs here, as if the caller gave both structures */
	memset(&ctl, 0, sizeof(ctl));
	memset(&st, 0, sizeof(st));
	if (psControl)
		ctl = *psControl;
	if (psState)
		st = *psState;
	if (dwFlags & SSA_RTL)
		st.uBidiLevel = 1;
	psControl = &ctl;
	psState = &st;
	it = (SCRIPT_ITEM*) usp_alloc(sizeof(SCRIPT_ITEM) * (n + 2));
	if (!it)
	{
		hr = E_OUTOFMEMORY;
		goto fail;
	}
	if ((hr = x95_ScriptItemize(s->text, n, n + 2, psControl, psState, it, &ni)) != S_OK)
		goto fail;
	maxg = n * 3 / 2 + 16;
	s->items = (SSA_ITEM*) usp_alloc(sizeof(SSA_ITEM) * ni);
	s->glyphs = (WORD*) usp_alloc(sizeof(WORD) * maxg);
	s->va = (SCRIPT_VISATTR*) usp_alloc(sizeof(SCRIPT_VISATTR) * maxg);
	s->adv = (int*) usp_alloc(sizeof(int) * maxg);
	s->go = (GOFFSET*) usp_alloc(sizeof(GOFFSET) * maxg);
	s->clust = (WORD*) usp_alloc(sizeof(WORD) * n);
	s->lw = (int*) usp_alloc(sizeof(int) * n);
	s->x = (int*) usp_alloc(sizeof(int) * n);
	s->rtl = (BYTE*) usp_alloc(n);
	s->order = (int*) usp_alloc(sizeof(int) * n);
	levels = (BYTE*) usp_alloc(ni);
	v2l = (int*) usp_alloc(sizeof(int) * ni);
	if (!s->items || !s->glyphs || !s->va || !s->adv || !s->go || !s->clust || !s->lw || !s->x || !s->rtl ||
			!s->order || !levels || !v2l)
	{
		hr = E_OUTOFMEMORY;
		goto fail;
	}
	s->nitems = ni;
	for (i = 0; i < ni; i++)
	{
		SSA_ITEM* p = &s->items[i];
		int got = 0;
		p->a = it[i].a;
		p->first = it[i].iCharPos;
		p->nch = it[i + 1].iCharPos - it[i].iCharPos;
		p->glyph = ng;
		hr = x95_ScriptShape(hdc, &s->sc, s->text + p->first, p->nch, maxg - ng, &p->a, s->glyphs + ng,
			s->clust + p->first, s->va + ng, &got);
		if (hr == (HRESULT) 0x80040200)
		{
			/* the font lacks the script: shape it as glyphs of no script */
			p->a.eScript = 0;
			hr = x95_ScriptShape(hdc, &s->sc, s->text + p->first, p->nch, maxg - ng, &p->a, s->glyphs + ng,
				s->clust + p->first, s->va + ng, &got);
		}
		if (hr != S_OK)
			goto fail;
		hr = x95_ScriptPlace(hdc, &s->sc, s->glyphs + ng, got, s->va + ng, &p->a, s->adv + ng, s->go + ng, NULL);
		if (hr != S_OK)
			goto fail;
		p->ngl = got;
		ng += got;
		levels[i] = (BYTE) p->a.s.uBidiLevel;
		x95_ScriptGetLogicalWidths(&p->a, p->nch, got, s->adv + p->glyph, s->clust + p->first, s->va + p->glyph,
			s->lw + p->first);
		for (k = 0; k < p->nch; k++)
			s->rtl[p->first + k] = (BYTE) p->a.fRTL;
	}
	/* hot key prefix: '&' is not drawn, takes no room and underlines what follows */
	if (dwFlags & SSA_HOTKEY)
		for (i = 0; i < n; i++)
			if (s->text[i] == '&')
			{
				int it2;
				for (it2 = 0; it2 < ni; it2++)
					if (i >= s->items[it2].first && i < s->items[it2].first + s->items[it2].nch)
					{
						int gi = s->items[it2].glyph + s->clust[i];
						WORD blank = 0;
						x95_ScriptGetCMap(hdc, &s->sc, L" ", 1, 0, &blank);
						s->glyphs[gi] = blank;
						s->adv[gi] = 0;
					}
				s->lw[i] = 0;
				if (i + 1 < n && s->hotkey < 0)
					s->hotkey = i + 1;
				if (i + 1 < n && s->text[i + 1] == '&')
					i++;
			}
	/* tabs */
	tabw = 0;
	if (dwFlags & SSA_TAB)
	{
		TEXTMETRICA tm;
		GetTextMetricsA(hdc, &tm);
		tabw = pTabdef && pTabdef->cTabStops == 1 && pTabdef->pTabStops ? pTabdef->pTabStops[0] : 8 * tm.tmAveCharWidth;
	}
	/* visual order of the items, then of the characters */
	x95_ScriptLayout(ni, levels, v2l, NULL);
	xpos = 0;
	s->n = n;
	{
		int vis = 0;
		for (k = 0; k < ni; k++)
		{
			SSA_ITEM* p = &s->items[v2l[k]];
			int c;
			for (c = 0; c < p->nch; c++)
			{
				int ch = p->a.fRTL ? p->first + p->nch - 1 - c : p->first + c;
				if (tabw && s->text[ch] == '\t')
					s->lw[ch] = tabw - xpos % tabw;
				s->x[ch] = xpos;
				s->order[ch] = vis++;
				xpos += s->lw[ch];
			}
		}
	}
	s->size.cx = xpos;
	if ((dwFlags & SSA_CLIP) && iReqWidth > 0 && xpos > iReqWidth)
	{
		int w = 0;
		for (i = 0; i < n && w + s->lw[i] <= iReqWidth; i++)
			w += s->lw[i];
		s->n = i;
		s->size.cx = w;
	}
	else if ((dwFlags & SSA_FIT) && iReqWidth > xpos && n > 0)
	{
		int extra = iReqWidth - xpos, per = extra / (2 * n), rest, blanks = 0;
		for (i = 0; i < n; i++)
			if (usp_char(s->text[i])->script == USC_SPACE)
				blanks++;
		rest = extra - per * n;
		for (i = 0; i < n; i++)
		{
			s->lw[i] += per;
			if (blanks && usp_char(s->text[i])->script == USC_SPACE)
			{
				int add = rest / blanks;
				s->lw[i] += add;
				rest -= add;
				blanks--;
			}
		}
		xpos = 0;
		for (k = 0; k < n; k++)
			for (i = 0; i < n; i++)
				if (s->order[i] == k)
				{
					s->x[i] = xpos;
					xpos += s->lw[i];
				}
		/* the size stays the one before fitting */
	}
	usp_free(it);
	usp_free(levels);
	usp_free(v2l);
	*pssa = s;
	return S_OK;
fail:
	usp_free(it);
	usp_free(levels);
	usp_free(v2l);
	ssa_free(s);
	return hr;
}

static SSA* ssa_of(SCRIPT_STRING_ANALYSIS ssa)
{
	SSA* s = (SSA*) ssa;
	return s && s->sig == SSA_SIG ? s : NULL;
}

X95 HRESULT WINAPI x95_ScriptStringFree(SCRIPT_STRING_ANALYSIS* pssa)
{
	SSA* s;
	BOOL glyphs;
	if (!pssa || !(s = ssa_of(*pssa)))
		return E_INVALIDARG;
	glyphs = (s->flags & SSA_GLYPHS) != 0;
	ssa_free(s);
	*pssa = NULL;
	return glyphs ? S_OK : E_FAIL;
}

X95 const SIZE* WINAPI x95_ScriptString_pSize(SCRIPT_STRING_ANALYSIS ssa)
{
	SSA* s = ssa_of(ssa);
	return s ? &s->size : NULL;
}

X95 const int* WINAPI x95_ScriptString_pcOutChars(SCRIPT_STRING_ANALYSIS ssa)
{
	SSA* s = ssa_of(ssa);
	return s ? &s->n : NULL;
}

X95 HRESULT WINAPI x95_ScriptStringGetLogicalWidths(SCRIPT_STRING_ANALYSIS ssa, int* piDx)
{
	SSA* s = ssa_of(ssa);
	if (!s || !piDx)
		return E_INVALIDARG;
	if (s->n)
		memcpy(piDx, s->lw, sizeof(int) * s->n);
	return S_OK;
}

X95 HRESULT WINAPI x95_ScriptStringGetOrder(SCRIPT_STRING_ANALYSIS ssa, UINT* puOrder)
{
	SSA* s = ssa_of(ssa);
	int i;
	if (!s || !puOrder || !(s->flags & SSA_GLYPHS))
		return E_INVALIDARG;
	for (i = 0; i < s->n; i++)
		puOrder[i] = s->order[i];
	return S_OK;
}

X95 HRESULT WINAPI x95_ScriptStringValidate(SCRIPT_STRING_ANALYSIS ssa)
{
	SSA* s = ssa_of(ssa);
	return s ? S_OK : E_INVALIDARG;
}

X95 HRESULT WINAPI x95_ScriptStringCPtoX(SCRIPT_STRING_ANALYSIS ssa, int icp, BOOL fTrailing, int* pX)
{
	SSA* s = ssa_of(ssa);
	if (!s || !pX || icp < 0 || icp >= s->n)
		return E_INVALIDARG;
	/* the leading edge of a right-to-left character is its right side */
	if (s->rtl[icp])
		*pX = s->x[icp] + (fTrailing ? 0 : s->lw[icp]);
	else
		*pX = s->x[icp] + (fTrailing ? s->lw[icp] : 0);
	return S_OK;
}

X95 HRESULT WINAPI x95_ScriptStringXtoCP(SCRIPT_STRING_ANALYSIS ssa, int iX, int* piCh, int* piTrailing)
{
	SSA* s = ssa_of(ssa);
	int i, left = -1, right = -1;
	if (!s || !piCh || !piTrailing)
		return E_INVALIDARG;
	if (!(s->flags & SSA_GLYPHS))
	{
		/* Windows 98 answers only left of the text, with the character before the end */
		if (iX >= 0)
			return E_INVALIDARG;
		*piCh = lstrlenW(s->text) - 1;
		*piTrailing = 1;
		return S_OK;
	}
	if (!s->n)
		return E_INVALIDARG;
	for (i = 0; i < s->n; i++)
	{
		if (s->order[i] == 0)
			left = i;
		if (s->order[i] == s->n - 1)
			right = i;
	}
	if (iX < 0)
	{
		*piCh = s->rtl[left] ? left + 1 : left - 1;
		*piTrailing = s->rtl[left] ? 0 : 1;
		return S_OK;
	}
	for (i = 0; i < s->n; i++)
		if (iX >= s->x[i] && iX < s->x[i] + s->lw[i])
		{
			int d = iX - s->x[i];
			*piCh = i;
			if (s->rtl[i])
				*piTrailing = 2 * d < s->lw[i];
			else
				*piTrailing = 2 * d >= s->lw[i];
			return S_OK;
		}
	*piCh = s->rtl[right] ? right - 1 : right + 1;
	*piTrailing = s->rtl[right] ? 1 : 0;
	return S_OK;
}

static void draw_items(SSA* s, int x, int y, UINT opt, const RECT* prc)
{
	int k, i, xpos = x;
	BYTE* levels = (BYTE*) usp_alloc(s->nitems);
	int* v2l = (int*) usp_alloc(sizeof(int) * s->nitems);
	if (!levels || !v2l)
	{
		usp_free(levels);
		usp_free(v2l);
		return;
	}
	for (i = 0; i < s->nitems; i++)
		levels[i] = (BYTE) s->items[i].a.s.uBidiLevel;
	x95_ScriptLayout(s->nitems, levels, v2l, NULL);
	for (k = 0; k < s->nitems; k++)
	{
		SSA_ITEM* p = &s->items[v2l[k]];
		int w = 0, c, kept = 0;
		for (c = 0; c < p->nch; c++)
			if (p->first + c < s->n)
			{
				w += s->lw[p->first + c];
				kept++;
			}
		if (!kept)
			continue;
		if (p->ngl && kept < p->nch && !p->a.fRTL)
		{
			/* clipped: only the glyphs of the characters kept */
			int ngk = s->clust[p->first + kept];
			if (ngk > 0)
				x95_ScriptTextOut(s->hdc, &s->sc, xpos, y, opt, prc, &p->a, NULL, 0, s->glyphs + p->glyph, ngk,
					s->adv + p->glyph, NULL, s->go + p->glyph);
		}
		else if (p->ngl)
		{
			/* the logical widths (tabs, hot keys, fitting) decide where each glyph goes */
			int* dx = (int*) usp_alloc(sizeof(int) * p->ngl);
			if (dx)
			{
				int g;
				for (g = 0; g < p->ngl; g++)
					dx[g] = s->adv[p->glyph + g];
				for (c = 0; c < p->nch; c++)
				{
					int ch = p->first + c, gi = s->clust[ch];
					if (ch < s->n && gi < p->ngl && (s->text[ch] == '\t' || s->lw[ch] != s->adv[p->glyph + gi]))
						dx[gi] = s->lw[ch];
				}
				x95_ScriptTextOut(s->hdc, &s->sc, xpos, y, opt, prc, &p->a, NULL, 0, s->glyphs + p->glyph, p->ngl,
					s->adv + p->glyph, dx, s->go + p->glyph);
				usp_free(dx);
			}
		}
		xpos += w;
	}
	usp_free(levels);
	usp_free(v2l);
}

X95 HRESULT WINAPI x95_ScriptStringOut(SCRIPT_STRING_ANALYSIS ssa, int iX, int iY, UINT uOptions, const RECT* prc,
		int iMinSel, int iMaxSel, BOOL fDisabled)
{
	SSA* s = ssa_of(ssa);
	if (!s || !(s->flags & SSA_GLYPHS))
		return E_INVALIDARG;
	draw_items(s, iX, iY, uOptions & (ETO_CLIPPED | ETO_OPAQUE), prc);
	if (s->hotkey >= 0 && s->hotkey < s->n)
	{
		/* underline the hot key character */
		TEXTMETRICA tm;
		HPEN pen = CreatePen(PS_SOLID, 1, GetTextColor(s->hdc)), old;
		POINT pt;
		GetTextMetricsA(s->hdc, &tm);
		old = (HPEN) SelectObject(s->hdc, pen);
		MoveToEx(s->hdc, iX + s->x[s->hotkey], iY + tm.tmAscent + 1, &pt);
		LineTo(s->hdc, iX + s->x[s->hotkey] + s->lw[s->hotkey], iY + tm.tmAscent + 1);
		MoveToEx(s->hdc, pt.x, pt.y, NULL);
		SelectObject(s->hdc, old);
		DeleteObject(pen);
	}
	if (iMaxSel > iMinSel && iMinSel < s->n)
	{
		/* the selection again in the highlight colours, clipped to the selected characters. Measured with
		   verify/k98usps.c: Windows 98 takes one pixel more on the right of each selected character, but never
		   beyond the right end of the text ("llo" of "Hello world" 16 pixels wide for 3+3+9, all of it 76 for 76) */
		int i, end = 0;
		for (i = 0; i < s->n; i++)
			end += s->lw[i];
		COLORREF bk = SetBkColor(s->hdc, GetSysColor(COLOR_HIGHLIGHT));
		COLORREF fg = SetTextColor(s->hdc, GetSysColor(COLOR_HIGHLIGHTTEXT));
		int mode = SetBkMode(s->hdc, OPAQUE);
		for (i = iMinSel < 0 ? 0 : iMinSel; i < iMaxSel && i < s->n; i++)
		{
			RECT rc;
			rc.left = iX + s->x[i];
			rc.right = rc.left + s->lw[i] + 1;
			if (rc.right > iX + end)
				rc.right = iX + end;
			rc.top = iY;
			rc.bottom = iY + s->size.cy;
			draw_items(s, iX, iY, ETO_CLIPPED | ETO_OPAQUE, &rc);
		}
		SetBkMode(s->hdc, mode);
		SetTextColor(s->hdc, fg);
		SetBkColor(s->hdc, bk);
	}
	return S_OK;
}
