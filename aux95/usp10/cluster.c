/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USP10.DLL cluster arithmetic, the part of Uniscribe that needs no font: ScriptCPtoX, ScriptXtoCP,
 *  ScriptGetLogicalWidths, ScriptJustify, ScriptApplyLogicalWidth and ScriptLayout. Each answers like
 *  Windows 98 SE's USP10.DLL 1.0175 as measured by verify/k98uspf.c on random input, odd results included
 *  (they are what programs written against that DLL saw). Integer arithmetic wraps at 32 bits like the
 *  original's; nothing here needs a C runtime beyond memset.
 */
#include "../aux95.h"
#include <usp10.h>

#define VA_CLASS(v)     ((v).uJustification)
#define VA_START(v)     ((v).fClusterStart)

/* 32-bit wrapping arithmetic without signed overflow in C */
static int add32(int a, int b) { return (int) ((unsigned) a + (unsigned) b); }
static int mul32(int a, int b) { return (int) ((unsigned) a * (unsigned) b); }
static int neg32(int a) { return (int) (0u - (unsigned) a); }

static int div32(int a, int b)
{
	if (b == -1)
		return neg32(a);       /* INT_MIN / -1 would fault */
	return a / b;
}

/* scripts whose clusters are one character for the caret (fNeedsCaretInfo: surrogate pairs, Latin with
   combining marks): Windows 98 neither splits their width nor stops inside them */
static BOOL whole_clusters(const SCRIPT_ANALYSIS* psa)
{
	const SCRIPT_PROPERTIES** pp;
	int n;
	extern HRESULT WINAPI x95_ScriptGetProperties(const SCRIPT_PROPERTIES***, int*);
	x95_ScriptGetProperties(&pp, &n);
	return psa->eScript < n && pp[psa->eScript]->fNeedsCaretInfo;
}

/* glyph order runs right to left: RTL item not already put in logical glyph order */
static BOOL rtl_order(const SCRIPT_ANALYSIS* psa)
{
	return psa->fRTL && !psa->fLogicalOrder;
}

static BOOL clusters_ok(int cChars, int cGlyphs, const WORD* pwLogClust)
{
	int i;
	if (cChars <= 0 || cGlyphs <= 0 || !pwLogClust)
		return FALSE;
	for (i = 0; i < cChars; i++)
		if (pwLogClust[i] >= cGlyphs)
			return FALSE;
	return TRUE;
}

/*
 * The caret functions see a cluster as a run of characters with the same glyph index. Its glyphs go from that
 * index up to the next cluster's index - 1 (right to left: down to the next index + 1), the last cluster to the
 * end of the glyphs. When the next index lies the wrong way the cluster still takes one glyph, the first of
 * that empty range: right to left that is next index + 1, which for the last glyph reads piAdvance[cGlyphs]
 * just as Windows 98 does. Positions are sums of cluster widths in character order, not glyph positions.
 */
static int cluster_end(int s, int cChars, const WORD* cl)
{
	int e = s + 1;
	while (e < cChars && cl[e] == cl[s])
		e++;
	return e;
}

static int cluster_width(int s, int e, int cChars, int cGlyphs, const WORD* cl, const int* adv, BOOL rtl)
{
	int lo, hi, g, w = 0;
	if (!rtl)
	{
		lo = cl[s];
		hi = e < cChars ? cl[e] - 1 : cGlyphs - 1;
	}
	else
	{
		hi = cl[s];
		lo = e < cChars ? cl[e] + 1 : 0;
	}
	g = lo;
	do
		w = add32(w, adv[g]);
	while (g++ < hi);
	return w;
}

X95 HRESULT WINAPI x95_ScriptCPtoX(int iCP, BOOL fTrailing, int cChars, int cGlyphs, const WORD* pwLogClust,
	const SCRIPT_VISATTR* psva, const int* piAdvance, const SCRIPT_ANALYSIS* psa, int* piX)
{
	int s, e = 0, x = 0, w = 0, n, k, tr = fTrailing ? 1 : 0;
	BOOL rtl;
	(void) psva;
	if (!piX || !piAdvance || !psa || !clusters_ok(cChars, cGlyphs, pwLogClust) || iCP < 0 || iCP > cChars)
		return E_INVALIDARG;
	rtl = rtl_order(psa);
	if (iCP == cChars)
	{
		/* the end of the run: the right edge, or 0 right to left */
		if (!rtl)
			for (s = 0; s < cChars; s = e)
			{
				e = cluster_end(s, cChars, pwLogClust);
				x = add32(x, cluster_width(s, e, cChars, cGlyphs, pwLogClust, piAdvance, FALSE));
			}
		*piX = x;
		return S_OK;
	}
	/* left to right x is the width of the clusters before, right to left the width of those after */
	for (s = 0; s < cChars; s = e)
	{
		e = cluster_end(s, cChars, pwLogClust);
		w = cluster_width(s, e, cChars, cGlyphs, pwLogClust, piAdvance, rtl);
		if (iCP >= s && iCP < e)
			break;
		if (!rtl)
			x = add32(x, w);
	}
	if (rtl)
	{
		int s2, e2;
		for (s2 = e; s2 < cChars; s2 = e2)
		{
			e2 = cluster_end(s2, cChars, pwLogClust);
			x = add32(x, cluster_width(s2, e2, cChars, cGlyphs, pwLogClust, piAdvance, TRUE));
		}
	}
	/* the characters of a cluster share its width evenly, unless the script makes it one character */
	n = e - s;
	k = iCP - s;
	if (whole_clusters(psa))
	{
		*piX = add32(x, (rtl ? !tr : tr) ? w : 0);
		return S_OK;
	}
	*piX = add32(x, div32(mul32(w, rtl ? n - k - tr : k + tr), n));
	return S_OK;
}

X95 HRESULT WINAPI x95_ScriptXtoCP(int iX, int cChars, int cGlyphs, const WORD* pwLogClust,
	const SCRIPT_VISATTR* psva, const int* piAdvance, const SCRIPT_ANALYSIS* psa, int* piCP, int* piTrailing)
{
	int s, e, pos = 0, w, r, n, h;
	BOOL rtl;
	(void) psva;
	if (!piCP || !piTrailing || !piAdvance || !psa || !clusters_ok(cChars, cGlyphs, pwLogClust))
		return E_INVALIDARG;
	rtl = rtl_order(psa);
	if (iX < 0)
	{
		/* left of the run: before the first character, or after the last right to left */
		*piCP = rtl ? cChars : -1;
		*piTrailing = rtl ? 0 : 1;
		return S_OK;
	}
	/* clusters from the left; a point belongs to the first one whose far edge lies beyond it (right to left
	   the edge itself counts), and its distance from the cluster's leading edge picks the half character */
	if (!rtl)
		for (s = 0; s < cChars; s = e)
		{
			e = cluster_end(s, cChars, pwLogClust);
			w = cluster_width(s, e, cChars, cGlyphs, pwLogClust, piAdvance, FALSE);
			r = add32(pos, w);
			if (iX < r)
			{
				n = e - s;
				h = w ? div32(mul32(add32(iX, neg32(pos)), 2 * n), w) : 0;
				*piCP = s + h / 2;
				*piTrailing = h & 1;
				if (whole_clusters(psa))
				{
					/* one character: its start, trailing by the whole cluster past its middle */
					*piCP = s;
					*piTrailing = 2 * (iX - pos) > w ? n : 0;
				}
				return S_OK;
			}
			pos = r;
		}
	else
		for (e = cChars; e > 0; e = s)
		{
			s = e - 1;
			while (s > 0 && pwLogClust[s - 1] == pwLogClust[e - 1])
				s--;
			w = cluster_width(s, e, cChars, cGlyphs, pwLogClust, piAdvance, TRUE);
			r = add32(pos, w);
			if (iX <= r)
			{
				n = e - s;
				h = w ? div32(mul32(add32(r, neg32(iX)), 2 * n), w) : 0;
				*piCP = s + h / 2;
				*piTrailing = h & 1;
				return S_OK;
			}
			pos = r;
		}
	*piCP = rtl ? -1 : cChars;
	*piTrailing = rtl ? 1 : 0;
	return S_OK;
}

/*
 * Logical widths group glyphs by fClusterStart instead: a cluster takes the glyph its characters point at
 * and the following glyphs (right to left: the preceding ones) up to the next cluster start, whatever the
 * other characters point at. The width is shared evenly, the last characters taking what does not divide.
 */
X95 HRESULT WINAPI x95_ScriptGetLogicalWidths(const SCRIPT_ANALYSIS* psa, int cChars, int cGlyphs,
	const int* piGlyphWidth, const WORD* pwLogClust, const SCRIPT_VISATTR* psva, int* piDx)
{
	int s, e, g, w, n, b, r, k;
	BOOL rtl;
	if (!psa || !piGlyphWidth || !psva || !piDx || !clusters_ok(cChars, cGlyphs, pwLogClust))
		return E_INVALIDARG;
	rtl = rtl_order(psa);
	for (s = 0; s < cChars; s = e)
	{
		e = cluster_end(s, cChars, pwLogClust);
		g = pwLogClust[s];
		w = piGlyphWidth[g];
		if (!rtl)
			while (g + 1 < cGlyphs && !VA_START(psva[g + 1]))
				w = add32(w, piGlyphWidth[++g]);
		else
			while (g > 0 && !VA_START(psva[g - 1]))
				w = add32(w, piGlyphWidth[--g]);
		n = e - s;
		b = w / n;
		r = w - b * n;
		for (k = 0; k < n; k++)
			piDx[s + k] = b + (r > 0 && k >= n - r ? 1 : r < 0 && k >= n + r ? -1 : 0);
	}
	return S_OK;
}

/*
 * Justification. Classes 0, 3, 5, 6 and 15 take nothing (all of them: S_FALSE). Characters (2) share the
 * amount; blanks (4) weigh 10 characters when widening and 1 when narrowing and take what the characters
 * leave; Arabic blanks (1) count as characters but their share is dropped. Leftovers go to the last of the
 * group only when smaller than one share, and always as a positive amount (a narrowing is reduced by it).
 * Arabic classes 7-14 (weights 1-8) widen by kashidas of iMinKashida: each class point is credited to the
 * next glyph (its own when last; Seen to itself, or to the start of the diacritics before it), shares are
 * rounded down to whole kashidas and what remains in whole kashidas goes to the last point. Less than one
 * kashida goes to characters/blanks when there are any, else to the last glyph. Narrowing with Arabic
 * classes and no character or blank spreads evenly over the Arabic glyphs.
 */
static void share_out(const SCRIPT_VISATTR* psva, int cGlyphs, int* piJustify, int m, BOOL narrow)
{
	int i, nc = 0, nb = 0, na = 0, per, rest, pb, r, last = -1;
	int sg = narrow ? -1 : 1;
	for (i = 0; i < cGlyphs; i++)
		switch (VA_CLASS(psva[i]))
		{
		case SCRIPT_JUSTIFY_CHARACTER: nc++; break;
		case SCRIPT_JUSTIFY_BLANK: nb++; break;
		case SCRIPT_JUSTIFY_ARABIC_BLANK: na++; break;
		}
	if (!nb && !na)
	{
		if (!nc)
			return;
		per = m / nc;
		r = m - per * nc;
		for (i = 0; i < cGlyphs; i++)
			if (VA_CLASS(psva[i]) == SCRIPT_JUSTIFY_CHARACTER)
			{
				piJustify[i] = add32(piJustify[i], mul32(sg, per));
				last = i;
			}
		if (r < per)
			piJustify[last] = add32(piJustify[last], r);
		return;
	}
	per = m / (nc + (narrow ? 1 : 10) * nb + na);
	for (i = 0; i < cGlyphs; i++)
		if (VA_CLASS(psva[i]) == SCRIPT_JUSTIFY_CHARACTER)
			piJustify[i] = add32(piJustify[i], mul32(sg, per));
	if (!nb)
		return;
	rest = add32(m, neg32(mul32(per, nc + na)));
	pb = rest / nb;
	r = rest - pb * nb;
	for (i = 0; i < cGlyphs; i++)
		if (VA_CLASS(psva[i]) == SCRIPT_JUSTIFY_BLANK)
		{
			piJustify[i] = add32(piJustify[i], mul32(sg, pb));
			last = i;
		}
	if (r < pb)
		piJustify[last] = add32(piJustify[last], r);
}

static BOOL is_arabic(SCRIPT_VISATTR v)
{
	return VA_CLASS(v) >= SCRIPT_JUSTIFY_ARABIC_NORMAL && VA_CLASS(v) <= SCRIPT_JUSTIFY_ARABIC_SEEN;
}

static int kashida_target(const SCRIPT_VISATTR* psva, int cGlyphs, int i)
{
	if (VA_CLASS(psva[i]) == SCRIPT_JUSTIFY_ARABIC_SEEN)
	{
		while (i > 1 && psva[i - 1].fDiacritic)
			i--;
		return i;
	}
	return i + 1 < cGlyphs ? i + 1 : i;
}

X95 HRESULT WINAPI x95_ScriptJustify(const SCRIPT_VISATTR* psva, const int* piAdvance, int cGlyphs, int iDx,
	int iMinKashida, int* piJustify)
{
	int i, any = 0, arabic = 0, other = 0;
	if (!psva || !piAdvance || !piJustify || cGlyphs <= 0)
		return E_INVALIDARG;
	if (iMinKashida < 1)
		iMinKashida = 1;        /* not measured; avoids dividing by zero */
	for (i = 0; i < cGlyphs; i++)
	{
		int c = VA_CLASS(psva[i]);
		piJustify[i] = piAdvance[i];
		if (c == SCRIPT_JUSTIFY_ARABIC_BLANK || c == SCRIPT_JUSTIFY_CHARACTER || c == SCRIPT_JUSTIFY_BLANK)
			other = 1;
		else if (is_arabic(psva[i]))
			arabic = 1;
		else
			continue;
		any = 1;
	}
	if (!any)
		return S_FALSE;
	if (iDx > 0 && arabic && !(iDx < iMinKashida && other))
	{
		int wsum = 0, used = 0, x, t = 0;
		if (iDx < iMinKashida)
		{
			piJustify[cGlyphs - 1] = add32(piJustify[cGlyphs - 1], iDx);
			return S_OK;
		}
		for (i = 0; i < cGlyphs; i++)
			if (is_arabic(psva[i]))
				wsum += VA_CLASS(psva[i]) - (SCRIPT_JUSTIFY_ARABIC_NORMAL - 1);
		for (i = 0; i < cGlyphs; i++)
			if (is_arabic(psva[i]))
			{
				x = mul32(iDx, VA_CLASS(psva[i]) - (SCRIPT_JUSTIFY_ARABIC_NORMAL - 1)) / wsum;
				x -= x % iMinKashida;
				t = kashida_target(psva, cGlyphs, i);
				piJustify[t] = add32(piJustify[t], x);
				used = add32(used, x);
			}
		x = add32(iDx, neg32(used));
		piJustify[t] = add32(piJustify[t], x - x % iMinKashida);
		return S_OK;
	}
	if (iDx > 0)
	{
		share_out(psva, cGlyphs, piJustify, iDx, FALSE);
		return S_OK;
	}
	if (arabic && !other)
	{
		int n = 0, per, r, last = 0, m = neg32(iDx);
		for (i = 0; i < cGlyphs; i++)
			n += is_arabic(psva[i]);
		per = m / n;
		r = m - per * n;
		for (i = 0; i < cGlyphs; i++)
			if (is_arabic(psva[i]))
			{
				piJustify[i] = add32(piJustify[i], neg32(per));
				last = i;
			}
		if (r < per)
			piJustify[last] = add32(piJustify[last], neg32(r));
		return S_OK;
	}
	share_out(psva, cGlyphs, piJustify, neg32(iDx), TRUE);
	return S_OK;
}

/*
 * Applying logical widths groups characters differently again: a cluster starts at a character whose glyph
 * index exceeds every one before (right to left: is below every one before), so out-of-order characters join
 * the cluster they follow. Its glyphs reach to the next cluster's index - 1, and glyphs before the first
 * cluster (right to left: after it) are squeezed to nothing. Each cluster's change is spread evenly over its
 * glyphs except those of class 0 (the logically last glyph always takes part), the last ones taking what
 * does not divide.
 */
static void spread(const SCRIPT_VISATTR* psva, const int* piAdvance, int* piJustify, int lo, int hi, int width,
	BOOL rtl)
{
	int g, n = 0, j, delta = width, b, r, x;
	int last = rtl ? lo : hi, step = rtl ? -1 : 1, first = rtl ? hi : lo;
	for (g = lo; g <= hi; g++)
	{
		delta = add32(delta, neg32(piAdvance[g]));
		piJustify[g] = piAdvance[g];
		if (VA_CLASS(psva[g]) != SCRIPT_JUSTIFY_NONE || g == last)
			n++;
	}
	b = div32(delta, n);
	r = delta - b * n;
	for (g = first, j = 0; ; g += step)
	{
		if (VA_CLASS(psva[g]) != SCRIPT_JUSTIFY_NONE || g == last)
		{
			x = b + (r > 0 && j >= n - r ? 1 : r < 0 && j >= n + r ? -1 : 0);
			piJustify[g] = add32(piJustify[g], x);
			j++;
		}
		if (g == last)
			break;
	}
}

X95 HRESULT WINAPI x95_ScriptApplyLogicalWidth(const int* piDx, int cChars, int cGlyphs, const WORD* pwLogClust,
	const SCRIPT_VISATTR* psva, const int* piAdvance, const SCRIPT_ANALYSIS* psa, ABC* pABC, int* piJustify)
{
	int s, e, i, lo, hi, w, ext, total = 0;
	BOOL rtl;
	if (!piDx || !psva || !piAdvance || !psa || !piJustify || !clusters_ok(cChars, cGlyphs, pwLogClust))
		return E_INVALIDARG;
	rtl = rtl_order(psa);
	if (!rtl && pwLogClust[0] > 0)
		spread(psva, piAdvance, piJustify, 0, pwLogClust[0] - 1, 0, FALSE);
	if (rtl && pwLogClust[0] < cGlyphs - 1)
		spread(psva, piAdvance, piJustify, pwLogClust[0] + 1, cGlyphs - 1, 0, TRUE);
	for (s = 0; s < cChars; s = e)
	{
		ext = pwLogClust[s];
		w = piDx[s];
		for (e = s + 1; e < cChars && (rtl ? pwLogClust[e] >= ext : pwLogClust[e] <= ext); e++)
		{
			if (rtl ? pwLogClust[e] < ext : pwLogClust[e] > ext)
				ext = pwLogClust[e];
			w = add32(w, piDx[e]);
		}
		if (!rtl)
		{
			lo = pwLogClust[s];
			hi = e < cChars ? pwLogClust[e] - 1 : cGlyphs - 1;
		}
		else
		{
			hi = pwLogClust[s];
			lo = e < cChars ? pwLogClust[e] + 1 : 0;
		}
		spread(psva, piAdvance, piJustify, lo, hi, w, rtl);
	}
	if (pABC)
	{
		/* the run's B part grows by whatever the new widths add up to, A and C stay */
		for (i = 0; i < cChars; i++)
			total = add32(total, piDx[i]);
		pABC->abcB = (UINT) add32(add32(total, neg32(pABC->abcA)), neg32((int) pABC->abcC));
	}
	return S_OK;
}

/*
 * Visual order of runs from their embedding levels (Unicode bidirectional rule L2): from the highest level
 * down to the lowest odd one, every sequence at that level or higher is reversed.
 */
X95 HRESULT WINAPI x95_ScriptLayout(int cRuns, const BYTE* pbLevel, int* piVisualToLogical, int* piLogicalToVisual)
{
	int buf[64], *v2l = buf, i, j, k, lev, top = 0, low = 255;
	if (cRuns <= 0 || !pbLevel || (!piVisualToLogical && !piLogicalToVisual))
		return E_INVALIDARG;
	/* the size must not wrap: a smaller block would be overrun */
	if (cRuns > 64 && (cRuns > 0x0fffffff || !(v2l = (int*) HeapAlloc(GetProcessHeap(), 0, cRuns * sizeof(int)))))
		return E_OUTOFMEMORY;
	for (i = 0; i < cRuns; i++)
	{
		v2l[i] = i;
		if (pbLevel[i] > top)
			top = pbLevel[i];
		if (pbLevel[i] < low)
			low = pbLevel[i];
	}
	for (lev = top; lev >= (low | 1); lev--)
		for (i = 0; i < cRuns; i = j)
		{
			if (pbLevel[v2l[i]] < lev)
			{
				j = i + 1;
				continue;
			}
			for (j = i; j < cRuns && pbLevel[v2l[j]] >= lev; j++)
				;
			for (k = 0; k < (j - i) / 2; k++)
			{
				int t = v2l[i + k];
				v2l[i + k] = v2l[j - 1 - k];
				v2l[j - 1 - k] = t;
			}
		}
	for (i = 0; i < cRuns; i++)
	{
		if (piVisualToLogical)
			piVisualToLogical[i] = v2l[i];
		if (piLogicalToVisual)
			piLogicalToVisual[v2l[i]] = i;
	}
	if (v2l != buf)
		HeapFree(GetProcessHeap(), 0, v2l);
	return S_OK;
}
