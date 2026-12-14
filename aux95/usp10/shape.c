/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USP10.DLL for Windows 95: the font side of Uniscribe as Windows 98 SE's version 1.0175 answers it -
 *  ScriptShape, ScriptPlace, ScriptTextOut, ScriptGetCMap, ScriptGetGlyphABCWidth, ScriptGetFontProperties,
 *  ScriptCacheGetHeight, ScriptFreeCache. Measured (verify/k98usp.c):
 *  - Glyphs come from the font's own 'cmap' table (GetFontData); a symbol font maps U+00xx to U+F0xx; a font
 *    without TrueType outlines uses the ANSI code of the character, its default character when there is none.
 *  - One glyph per character: right-to-left items in visual order with mirrored brackets; Arabic letters take
 *    their contextual presentation forms; a Latin letter with combining marks becomes the precomposed letter;
 *    a surrogate pair and control characters become one glyph (the blank one, zero width, for controls).
 *  - A complex script (Hebrew, Arabic, Thai, Indic) the font has no glyphs for fails with
 *    USP_E_SCRIPT_NOT_IN_FONT; other characters the font lacks get glyph 0.
 *  - Widths are the font's (GetGlyphOutline metrics with A at zero or more, GetCharWidth without outlines), kept in
 *    the SCRIPT_CACHE, which then answers without a DC as long as it knows the glyphs (E_PENDING otherwise).
 *  - ScriptTextOut draws the glyphs with ExtTextOutW(ETO_GLYPH_INDEX), or ExtTextOutA without outlines.
 *  - With fDigitSubstitute, '0'..'9' in an item of a national digit script (ScriptItemize gives it) are drawn as
 *    that script's digits, and ',' '.' '%' in an Arabic, Farsi or Urdu digit item as U+066C (U+060C when the font
 *    lacks it), U+066B, U+066A (verify/k98uspd.c); a font without them fails as for any complex script it lacks.
 *  - The kashida glyph of ScriptGetFontProperties is the narrowest of the extender glyphs the font's OpenType JSTF
 *    table lists for 'arab' (Arial and Times New Roman of Windows 98 SE: 0x467 of 0x2f0, 0x31b, 0x467, 0x468,
 *    0x469, at 11 to 48 pixels), the 'cmap' glyph of U+0640 for a font without them (Tahoma, Courier New); a font
 *    without outlines that cannot show U+0640 has none (0xFFFF, width 0) and its default character is wgDefault
 *    (verify/k98uspk.c, MS Serif and MS Sans Serif).
 */
#include "usp_int.h"

#define USP_E_SCRIPT_NOT_IN_FONT_ ((HRESULT) 0x80040200)
#define CACHE_SIG 0x31505355                    /* 'USP1' */

typedef struct
{
	DWORD sig;
	TEXTMETRICA tm;
	BOOL outline;                               /* TrueType: glyph indices */
	BOOL symbol;                                /* the font maps (3,0): symbol code points */
	BYTE* cmap;                                 /* format 4 subtable */
	DWORD cmaplen;
	int nglyphs;
	ABC* abc;
	BYTE* known;
	WORD blank, kashida;
	UINT codepage;
} USP_FONT;

static WORD be16(const BYTE* p)
{
	return (WORD) ((p[0] << 8) | p[1]);
}

static DWORD be32(const BYTE* p)
{
	return ((DWORD) p[0] << 24) | ((DWORD) p[1] << 16) | ((DWORD) p[2] << 8) | p[3];
}

#define TAG(a, b, c, d) ((DWORD) (a) | ((DWORD) (b) << 8) | ((DWORD) (c) << 16) | ((DWORD) (d) << 24))

static WORD cmap_lookup(const USP_FONT* f, DWORD c)
{
	const BYTE* t = f->cmap;
	int segs, lo, hi;
	if (!t || f->cmaplen < 16)
		return 0;
	segs = be16(t + 6) / 2;
	if (16 + 8 * (DWORD) segs > f->cmaplen)
		return 0;
	lo = 0;
	hi = segs - 1;
	while (lo < hi)
	{
		int mid = (lo + hi) / 2;
		if (be16(t + 14 + 2 * mid) < c)
			lo = mid + 1;
		else
			hi = mid;
	}
	{
		WORD end = be16(t + 14 + 2 * lo), start = be16(t + 16 + 2 * segs + 2 * lo);
		short delta = (short) be16(t + 16 + 4 * segs + 2 * lo);
		DWORD ro_at = 16 + 6 * segs + 2 * lo;
		WORD ro = be16(t + ro_at);
		if (c < start || c > end)
			return 0;
		if (!ro)
			return (WORD) (c + delta);
		{
			DWORD a = ro_at + ro + 2 * (c - start);
			WORD g;
			if (a + 2 > f->cmaplen)
				return 0;
			g = be16(t + a);
			return g ? (WORD) (g + delta) : 0;
		}
	}
}

/* the one-byte code of c in the code page, -1 when it has none (no best-fit replacements) */
static int ansi_byte(UINT cp, WCHAR c)
{
	char b[4];
	WCHAR back = 0;
	BOOL used = FALSE;
	int n = WideCharToMultiByte(cp, 0, &c, 1, b, sizeof(b), NULL, &used);
	if (n != 1 || used || MultiByteToWideChar(cp, 0, b, 1, &back, 1) != 1 || back != c)
		return -1;
	return (BYTE) b[0];
}

static WORD glyph_of(const USP_FONT* f, WCHAR c)
{
	if (f->outline)
	{
		if (f->symbol)
		{
			/* symbol fonts: the ANSI code of the character in U+F0xx */
			int b = c < 0x100 ? c : ansi_byte(1252, c);
			return b >= 0 ? cmap_lookup(f, 0xf000 | b) : cmap_lookup(f, c);
		}
		return cmap_lookup(f, c);
	}
	else
	{
		int b = ansi_byte(f->codepage, c);
		return (WORD) (b < 0 ? (BYTE) f->tm.tmDefaultChar : b);
	}
}

/* does the font have a glyph of its own for the character (without outlines: an ANSI code) */
static BOOL glyph_known(const USP_FONT* f, WCHAR c)
{
	if (f->outline)
		return glyph_of(f, c) != 0;
	return ansi_byte(f->codepage, c) >= 0;
}

static void font_free(USP_FONT* f)
{
	if (f && f->sig == CACHE_SIG)
	{
		f->sig = 0;
		usp_free(f->cmap);
		usp_free(f->abc);
		usp_free(f->known);
		usp_free(f);
	}
}

static HRESULT glyph_abc(USP_FONT* f, HDC hdc, WORD g, ABC* abc);

/* the narrowest extender glyph of the 'arab' script in the font's JSTF table, 0 when it lists none */
static WORD jstf_kashida(USP_FONT* f, HDC hdc)
{
	DWORD len = GetFontData(hdc, TAG('J','S','T','F'), 0, NULL, 0);
	BYTE* t;
	WORD best = 0;
	int bestw = 0x7fffffff;
	if (len == GDI_ERROR || len < 6 || len > 0x100000 || !(t = (BYTE*) usp_alloc(len)))
		return 0;
	if (GetFontData(hdc, TAG('J','S','T','F'), 0, t, len) == len && be32(t) == 0x00010000)
	{
		int i, n = be16(t + 4);
		for (i = 0; i < n && 6 + 6 * (DWORD) i + 6 <= len; i++)
		{
			DWORD so = be16(t + 10 + 6 * i), eo;
			if (memcmp(t + 6 + 6 * i, "arab", 4) || so + 2 > len || !(eo = be16(t + so)))
				continue;
			eo += so;
			if (eo + 2 <= len)
			{
				int k, c = be16(t + eo);
				for (k = 0; k < c && eo + 4 + 2 * (DWORD) k <= len; k++)
				{
					WORD g = be16(t + eo + 2 + 2 * k);
					ABC a;
					int w;
					if (!g || g >= f->nglyphs || glyph_abc(f, hdc, g, &a) != S_OK)
						continue;
					w = a.abcA + (int) a.abcB + a.abcC;
					if (w < bestw)
						bestw = w, best = g;
				}
			}
			break;
		}
	}
	usp_free(t);
	return best;
}

static USP_FONT* font_new(HDC hdc)
{
	USP_FONT* f = (USP_FONT*) usp_alloc(sizeof(USP_FONT));
	CHARSETINFO csi;
	if (!f)
		return NULL;
	f->sig = CACHE_SIG;
	GetTextMetricsA(hdc, &f->tm);
	f->codepage = TranslateCharsetInfo((DWORD*) (DWORD_PTR) GetTextCharset(hdc), &csi, TCI_SRCCHARSET) ?
		csi.ciACP : CP_ACP;
	if (f->tm.tmPitchAndFamily & TMPF_TRUETYPE)
	{
		DWORD len = GetFontData(hdc, TAG('c','m','a','p'), 0, NULL, 0);
		BYTE* all = (len != GDI_ERROR && len >= 4) ? (BYTE*) usp_alloc(len) : NULL;
		BYTE maxp[6];
		if (all && GetFontData(hdc, TAG('c','m','a','p'), 0, all, len) == len)
		{
			int n = be16(all + 2), i, best = -1;
			for (i = 0; i < n && 4 + 8 * (DWORD) i + 8 <= len; i++)
			{
				WORD pid = be16(all + 4 + 8 * i), eid = be16(all + 6 + 8 * i);
				DWORD off = be32(all + 8 + 8 * i);
				if (pid == 3 && (eid == 1 || eid == 0) && off + 4 <= len && be16(all + off) == 4)
					if (best < 0 || eid == 1)
						best = i, f->symbol = eid == 0;
			}
			if (best >= 0)
			{
				DWORD off = be32(all + 8 + 8 * best), sub = be16(all + off + 2);
				if (off + sub > len)
					sub = len - off;
				f->cmap = (BYTE*) usp_alloc(sub);
				if (f->cmap)
				{
					memcpy(f->cmap, all + off, sub);
					f->cmaplen = sub;
					f->outline = TRUE;
				}
			}
		}
		usp_free(all);
		if (f->outline && GetFontData(hdc, TAG('m','a','x','p'), 4, maxp, 2) == 2)
			f->nglyphs = be16(maxp);
	}
	if (!f->outline)
		f->nglyphs = 256;
	if (f->nglyphs <= 0)
		f->nglyphs = 0x10000;
	f->abc = (ABC*) usp_alloc(sizeof(ABC) * f->nglyphs);
	f->known = (BYTE*) usp_alloc(f->nglyphs);
	if (!f->abc || !f->known)
	{
		font_free(f);
		return NULL;
	}
	f->blank = glyph_of(f, ' ');
	f->kashida = f->outline ? jstf_kashida(f, hdc) : 0;
	if (!f->kashida)
		f->kashida = glyph_of(f, 0x640);
	if (!f->outline && !glyph_known(f, 0x640))
		f->kashida = 0xffff;            /* measured on 98: MS Serif, MS Sans Serif (width 0) */
	return f;
}

/* the font of the cache, made from the DC when the cache is empty */
static HRESULT font_get(HDC hdc, SCRIPT_CACHE* psc, USP_FONT** pf)
{
	USP_FONT* f = (USP_FONT*) *psc;
	if (f && f->sig == CACHE_SIG)
	{
		*pf = f;
		return S_OK;
	}
	if (!hdc)
		return E_PENDING;
	f = font_new(hdc);
	if (!f)
		return E_OUTOFMEMORY;
	*psc = f;
	*pf = f;
	return S_OK;
}

static HRESULT glyph_abc(USP_FONT* f, HDC hdc, WORD g, ABC* abc)
{
	int i = g < f->nglyphs ? g : -1;
	if (i >= 0 && f->known[i])
	{
		*abc = f->abc[i];
		return S_OK;
	}
	if (!hdc)
		return E_PENDING;
	memset(abc, 0, sizeof(*abc));
	if (f->outline)
	{
		GLYPHMETRICS gm;
		static const MAT2 m = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
		if (GetGlyphOutlineA(hdc, g, GGO_METRICS | GGO_GLYPH_INDEX, &gm, 0, NULL, &m) != GDI_ERROR)
		{
			DWORD sz = GetGlyphOutlineA(hdc, g, GGO_NATIVE | GGO_GLYPH_INDEX, &gm, 0, NULL, &m);
			if (sz == 0 || sz == GDI_ERROR)
			{
				/* a glyph without outline (space): all of its width is after it */
				abc->abcA = 0;
				abc->abcB = 0;
				abc->abcC = gm.gmCellIncX;
			}
			else
			{
				/* Windows 98 keeps A at zero or more: an overhang on the left counts in B; C stays as it is
				   (verify/k98uspk.c: Arial 48's extenders are 0,11,-1 on 98) */
				int a = gm.gmptGlyphOrigin.x, b = gm.gmBlackBoxX, c = gm.gmCellIncX - a - b;
				if (a < 0)
					b += a, a = 0;
				abc->abcA = a;
				abc->abcB = b;
				abc->abcC = c;
			}
		}
	}
	else
	{
		INT w = 0;
		GetCharWidthA(hdc, g, g, &w);
		abc->abcB = w;
	}
	if (i >= 0)
	{
		f->abc[i] = *abc;
		f->known[i] = 1;
	}
	return S_OK;
}

/* script number -> complex (props fComplex), from ScriptGetProperties */
static BOOL script_complex(int script)
{
	const SCRIPT_PROPERTIES** pp;
	int n;
	extern HRESULT WINAPI x95_ScriptGetProperties(const SCRIPT_PROPERTIES***, int*);
	x95_ScriptGetProperties(&pp, &n);
	if (script < 0 || script >= n)
		return FALSE;
	return pp[script]->fComplex;
}

static WCHAR mirror(WCHAR c)
{
	static const WCHAR pairs[] = { '(', ')', '<', '>', '[', ']', '{', '}', 0xab, 0xbb, 0x2039, 0x203a, 0x2045, 0x2046,
		0x207d, 0x207e, 0x208d, 0x208e, 0x2264, 0x2265, 0x2329, 0x232a, 0x3008, 0x3009, 0x300a, 0x300b, 0x300c,
		0x300d, 0x300e, 0x300f, 0x3010, 0x3011 };
	int i;
	for (i = 0; i < (int) (sizeof(pairs) / sizeof(pairs[0])); i++)
		if (pairs[i] == c)
			return pairs[i ^ 1];
	return c;
}

/* Arabic letters U+0621..U+064A: joining (0 none, 1 right only, 2 dual) and the isolated presentation form */
static const struct { BYTE join; WORD iso; } arabic[] = {
	{ 0, 0xfe80 }, { 1, 0xfe81 }, { 1, 0xfe83 }, { 1, 0xfe85 }, { 1, 0xfe87 }, { 2, 0xfe89 }, { 1, 0xfe8d },
	{ 2, 0xfe8f }, { 1, 0xfe93 }, { 2, 0xfe95 }, { 2, 0xfe99 }, { 2, 0xfe9d }, { 2, 0xfea1 }, { 2, 0xfea5 },
	{ 1, 0xfea9 }, { 1, 0xfeab }, { 1, 0xfead }, { 1, 0xfeaf }, { 2, 0xfeb1 }, { 2, 0xfeb5 }, { 2, 0xfeb9 },
	{ 2, 0xfebd }, { 2, 0xfec1 }, { 2, 0xfec5 }, { 2, 0xfec9 }, { 2, 0xfecd }, { 0, 0 }, { 0, 0 }, { 0, 0 },
	{ 0, 0 }, { 0, 0 }, { 2, 0 }, { 2, 0xfed1 }, { 2, 0xfed5 }, { 2, 0xfed9 }, { 2, 0xfedd }, { 2, 0xfee1 },
	{ 2, 0xfee5 }, { 2, 0xfee9 }, { 1, 0xfeed }, { 2, 0xfeef }, { 2, 0xfef1 },
};

static int arabic_join(WCHAR c)
{
	if (c >= 0x621 && c <= 0x64a)
		return arabic[c - 0x621].join;
	if (c == 0x640)
		return 3;                               /* tatweel joins both ways, has no forms */
	return -1;
}

static BOOL arabic_mark(WCHAR c)
{
	return (c >= 0x64b && c <= 0x652) || c == 0x670;
}

/* the presentation form of t[i] in its context (logical order) */
static WCHAR arabic_form(const WCHAR* t, int n, int i)
{
	int j, prevj = 0, nextj = 0, form = 0;
	WCHAR c = t[i];
	if (c < 0x621 || c > 0x64a || !arabic[c - 0x621].iso)
		return c;
	for (j = i - 1; j >= 0 && arabic_mark(t[j]); j--)
		;
	if (j >= 0)
	{
		int jt = arabic_join(t[j]);
		prevj = jt == 2 || jt == 3;
	}
	for (j = i + 1; j < n && arabic_mark(t[j]); j++)
		;
	if (j < n)
	{
		int jt = arabic_join(t[j]);
		nextj = jt >= 1;
	}
	if (arabic[c - 0x621].join == 1)
		nextj = 0;
	if (arabic[c - 0x621].join == 0)
		prevj = nextj = 0;
	/* forms: 0 isolated, 1 final, 2 initial, 3 medial */
	if (prevj && nextj)
		form = 3;
	else if (prevj)
		form = 1;
	else if (nextj)
		form = 2;
	if (c == 0x621)
		form = 0;
	return (WCHAR) (arabic[c - 0x621].iso + form);
}

#define compose usp_compose_pair

/* Arabic justification class of t[i]: blanks, final alef, reh and heh, seen-like letters, medial beh-like letters */
static int arabic_justify(const WCHAR* t, int n, int i)
{
	WCHAR c = t[i], f;
	if (usp_char(c)->script == USC_SPACE)
		return SCRIPT_JUSTIFY_ARABIC_BLANK;
	if (c < 0x621 || c > 0x64a)
		return SCRIPT_JUSTIFY_NONE;
	f = arabic_form(t, n, i);
	if (!arabic[c - 0x621].iso)
		return SCRIPT_JUSTIFY_NONE;
	switch (f - arabic[c - 0x621].iso)
	{
	case 0:                                     /* isolated */
	case 1:                                     /* final */
		if (c == 0x627 || c == 0x622 || c == 0x623 || c == 0x625)
			return SCRIPT_JUSTIFY_ARABIC_ALEF;
		if (c == 0x631 || c == 0x632)
			return SCRIPT_JUSTIFY_ARABIC_RA;
		if (c == 0x647 || c == 0x629)
			return SCRIPT_JUSTIFY_ARABIC_HA;
		if (c >= 0x633 && c <= 0x636)
			return SCRIPT_JUSTIFY_ARABIC_SEEN;
		return SCRIPT_JUSTIFY_ARABIC_NORMAL;
	case 3:                                     /* medial */
		if (c == 0x628 || c == 0x62a || c == 0x62b || c == 0x646 || c == 0x64a || c == 0x626)
			return SCRIPT_JUSTIFY_ARABIC_BA;
		return SCRIPT_JUSTIFY_ARABIC_NORMAL;
	}
	return SCRIPT_JUSTIFY_NONE;                 /* initial */
}

X95 HRESULT WINAPI x95_ScriptShape(HDC hdc, SCRIPT_CACHE* psc, const WCHAR* pwcChars, int cChars, int cMaxGlyphs,
		SCRIPT_ANALYSIS* psa, WORD* pwOutGlyphs, WORD* pwLogClust, SCRIPT_VISATTR* psva, int* pcGlyphs)
{
	USP_FONT* f;
	HRESULT hr;
	int i, ng = 0, script, rtl;
	WORD* gl;
	WORD* cl;
	BYTE* va;
	BOOL missing = FALSE;

	if (!psc || !psa)
		return E_INVALIDARG;
	if (cChars <= 0)
		return S_OK;
	if (!pwcChars || !pwOutGlyphs || !pcGlyphs)
		return E_INVALIDARG;
	if ((hr = font_get(hdc, psc, &f)) != S_OK)
		return hr;
	script = psa->eScript;
	rtl = psa->fRTL;
	gl = (WORD*) usp_alloc(sizeof(WORD) * cChars);
	cl = (WORD*) usp_alloc(sizeof(WORD) * cChars);
	va = (BYTE*) usp_alloc(cChars);
	if (!gl || !cl || !va)
	{
		hr = E_OUTOFMEMORY;
		goto done;
	}
	/* logical order first */
	for (i = 0; i < cChars; i++)
	{
		WCHAR c = pwcChars[i];
		const USP_RANGE* r = usp_char(c);
		WORD g;
		BYTE v;
		if (c >= 0xd800 && c <= 0xdbff && i + 1 < cChars && pwcChars[i + 1] >= 0xdc00 && pwcChars[i + 1] <= 0xdfff)
		{
			gl[ng] = 0;                         /* no supplementary characters in Windows 98's fonts */
			va[ng] = 0x12;
			cl[i] = cl[i + 1] = (WORD) ng;
			ng++;
			i++;
			continue;
		}
		if (script == USC_COMBINING && i + 1 < cChars && usp_char(pwcChars[i + 1])->script == USC_COMBINING)
		{
			WCHAR cc = compose(c, pwcChars[i + 1]);
			if (cc)
			{
				int k = i + 2;
				while (k < cChars && usp_char(pwcChars[k])->script == USC_COMBINING)
				{
					WCHAR c3 = compose(cc, pwcChars[k]);
					if (!c3)
						break;
					cc = c3;
					k++;
				}
				gl[ng] = glyph_of(f, cc);
				va[ng] = 0x12;
				for (; i < k; i++)
					cl[i] = (WORD) ng;
				i--;
				ng++;
				continue;
			}
		}
		if (c == 0)
		{
			g = glyph_of(f, 0);                 /* NUL shows the font's glyph for it, at full width */
			v = 0x14;
		}
		else if (r->script == USC_CONTROL)
		{
			g = f->blank;
			v = 0x54;                           /* blank justification, zero width */
		}
		else if (c == 0x200b || c == 0x200c || c == 0x200d || c == 0xfeff)
		{
			g = f->blank;
			v = 0x50;                           /* zero width inside text */
		}
		else
		{
			WCHAR m = c;
			if (rtl && !psa->s.fInhibitSymSwap)
				m = mirror(c);
			if (script == USC_ARABIC)
				m = arabic_form(pwcChars, cChars, i);
			if (c >= '0' && c <= '9' && psa->s.fDigitSubstitute && usp_digit_zero(script))
			{
				/* substituted digits: the national digits of the item's digit script */
				m = (WCHAR) (usp_digit_zero(script) + (c - '0'));
				g = glyph_of(f, m);
				if (!g)
					missing = TRUE;
			}
			else if ((c == ',' || c == '.' || c == '%') && psa->s.fDigitSubstitute && script >= USC_ARABICDIGIT &&
					script <= USC_ARABICDIGIT + 2)
			{
				/* and in Arabic, Farsi and Urdu digit items the Arabic separators and percent sign (measured,
				   verify/k98uspd.c) */
				m = c == ',' ? 0x066c : c == '.' ? 0x066b : 0x066a;
				g = glyph_of(f, m);
				/* a font without U+066C gets the Arabic comma U+060C (98: Arial 0x2ec = U+060C, Tahoma, which has
				   both, 0x309 = U+066C) */
				if (!g && c == ',')
					g = glyph_of(f, 0x060c);
				if (!g)
					missing = TRUE;
			}
			else
				g = glyph_of(f, m);
			if (!g && r->script == script && script != USC_SURROGATE && script_complex(script))
				missing = TRUE;
			v = ((r->script == USC_SPACE || c == 0xa0) && script != USC_DIGIT) ? 0x14 : 0x12;
			if (script == USC_ARABIC)
				v = (BYTE) (0x10 | arabic_justify(pwcChars, cChars, i));
		}
		gl[ng] = g;
		va[ng] = v;
		cl[i] = (WORD) ng;
		ng++;
	}
	if (missing || (!f->outline && script != USC_CONTROL && script != USC_SURROGATE && script_complex(script)))
	{
		hr = USP_E_SCRIPT_NOT_IN_FONT_;
		*pcGlyphs = 0;
		goto done;
	}
	if (ng > cMaxGlyphs)
	{
		hr = script == USC_CONTROL && cMaxGlyphs <= 0 ? E_FAIL : E_OUTOFMEMORY;
		goto done;
	}
	for (i = 0; i < ng; i++)
	{
		int k = rtl ? ng - 1 - i : i;
		pwOutGlyphs[k] = gl[i];
		if (psva)
		{
			BYTE v = va[i];
			if (rtl)
				v |= 0x80;
			*(BYTE*) &psva[k] = v;
			/* the second byte: a blank in a right-to-left item has 2, Arabic letters leave it as it was */
			if (script == USC_ARABIC)
			{
				if ((va[i] & 0x0f) == SCRIPT_JUSTIFY_ARABIC_BLANK)
					((BYTE*) &psva[k])[1] = 0;
			}
			else if (rtl && va[i] == 0x14)
				((BYTE*) &psva[k])[1] = 0x02;
			else
				((BYTE*) &psva[k])[1] = 0;
		}
	}
	if (pwLogClust)
		for (i = 0; i < cChars; i++)
			pwLogClust[i] = (WORD) (rtl ? ng - 1 - cl[i] : cl[i]);
	*pcGlyphs = ng;
	hr = S_OK;
done:
	usp_free(gl);
	usp_free(cl);
	usp_free(va);
	return hr;
}

X95 HRESULT WINAPI x95_ScriptPlace(HDC hdc, SCRIPT_CACHE* psc, const WORD* pwGlyphs, int cGlyphs,
		const SCRIPT_VISATTR* psva, SCRIPT_ANALYSIS* psa, int* piAdvance, GOFFSET* pGoffset, ABC* pABC)
{
	USP_FONT* f;
	HRESULT hr;
	int i, total = 0;
	ABC first, last;
	if (!psc || !psa || !psva || !piAdvance)
		return E_INVALIDARG;
	if (cGlyphs <= 0)
		return S_OK;
	if (!pwGlyphs)
		return E_INVALIDARG;
	if ((hr = font_get(hdc, psc, &f)) != S_OK)
		return hr;
	for (i = 0; i < cGlyphs; i++)
	{
		ABC a;
		if ((hr = glyph_abc(f, hdc, pwGlyphs[i], &a)) != S_OK)
			return hr;
		if (((const BYTE*) &psva[i])[0] & 0x40)       /* zero width */
			piAdvance[i] = 0;
		else
			piAdvance[i] = a.abcA + (int) a.abcB + a.abcC;
		total += piAdvance[i];
		if (i == 0)
			first = a;
		last = a;
		if (pGoffset)
			pGoffset[i].du = pGoffset[i].dv = 0;
	}
	if (pABC)
	{
		pABC->abcA = first.abcA;
		pABC->abcC = last.abcC;
		pABC->abcB = total - first.abcA - last.abcC;
	}
	return S_OK;
}

X95 HRESULT WINAPI x95_ScriptTextOut(const HDC hdc, SCRIPT_CACHE* psc, int x, int y, UINT fuOptions,
		const RECT* lprc, const SCRIPT_ANALYSIS* psa, const WCHAR* pwcReserved, int iReserved, const WORD* pwGlyphs,
		int cGlyphs, const int* piAdvance, const int* piJustify, const GOFFSET* pGoffset)
{
	USP_FONT* f;
	HRESULT hr;
	const int* dx;
	BOOL ok;
	if (!hdc || !psc || !psa)
		return E_INVALIDARG;
	if (cGlyphs <= 0)
		return S_OK;
	if (!pwGlyphs || !piAdvance)
		return E_INVALIDARG;
	if ((hr = font_get(hdc, psc, &f)) != S_OK)
		return hr;
	dx = piJustify ? piJustify : piAdvance;
	fuOptions &= ETO_CLIPPED | ETO_OPAQUE;
	if (f->outline)
		ok = ExtTextOutW(hdc, x, y, fuOptions | ETO_GLYPH_INDEX, lprc, (LPCWSTR) pwGlyphs, cGlyphs, (int*) dx);
	else
	{
		char* s = (char*) usp_alloc(cGlyphs);
		int i;
		if (!s)
			return E_OUTOFMEMORY;
		for (i = 0; i < cGlyphs; i++)
			s[i] = (char) pwGlyphs[i];
		ok = ExtTextOutA(hdc, x, y, fuOptions, lprc, s, cGlyphs, (int*) dx);
		usp_free(s);
	}
	return ok ? S_OK : E_FAIL;
}

X95 HRESULT WINAPI x95_ScriptFreeCache(SCRIPT_CACHE* psc)
{
	if (!psc)
		return E_INVALIDARG;
	font_free((USP_FONT*) *psc);
	*psc = NULL;
	return S_OK;
}

X95 HRESULT WINAPI x95_ScriptGetCMap(HDC hdc, SCRIPT_CACHE* psc, const WCHAR* pwcInChars, int cChars, DWORD dwFlags,
		WORD* pwOutGlyphs)
{
	USP_FONT* f;
	HRESULT hr;
	int i;
	BOOL all = TRUE;
	if (!psc || !pwcInChars || !pwOutGlyphs)
		return E_INVALIDARG;
	if ((hr = font_get(hdc, psc, &f)) != S_OK)
		return hr;
	for (i = 0; i < cChars; i++)
	{
		WCHAR c = pwcInChars[i];
		if (dwFlags & SGCM_RTL)
			c = mirror(c);
		pwOutGlyphs[i] = glyph_of(f, c);
		if (!glyph_known(f, c))
			all = FALSE;                /* without outlines the default character, S_FALSE (measured) */
	}
	return all ? S_OK : S_FALSE;
}

X95 HRESULT WINAPI x95_ScriptGetGlyphABCWidth(HDC hdc, SCRIPT_CACHE* psc, WORD wGlyph, ABC* pABC)
{
	USP_FONT* f;
	HRESULT hr;
	if (!psc || !pABC)
		return E_INVALIDARG;
	if ((hr = font_get(hdc, psc, &f)) != S_OK)
		return hr;
	if (f->outline && wGlyph >= f->nglyphs)
		wGlyph = f->blank;
	return glyph_abc(f, hdc, wGlyph, pABC);
}

/* Windows 98's SCRIPT_FONTPROPERTIES is 16 bytes and must be given with that size */
X95 HRESULT WINAPI x95_ScriptGetFontProperties(HDC hdc, SCRIPT_CACHE* psc, SCRIPT_FONTPROPERTIES* sfp)
{
	USP_FONT* f;
	HRESULT hr;
	ABC a;
	if (!psc || !sfp || sfp->cBytes != 16)
		return E_INVALIDARG;
	if ((hr = font_get(hdc, psc, &f)) != S_OK)
		return hr;
	sfp->wgBlank = f->blank;
	/* fonts without outlines: their default character (measured on 98 with MS Serif and MS Sans Serif) */
	sfp->wgDefault = f->outline ? 0 : (BYTE) f->tm.tmDefaultChar;
	sfp->wgInvalid = f->blank;
	sfp->wgKashida = f->kashida;
	memset(&a, 0, sizeof(a));
	if (f->kashida && f->kashida != 0xffff)
		glyph_abc(f, hdc, f->kashida, &a);
	sfp->iKashidaWidth = a.abcA + (int) a.abcB + a.abcC;
	return S_OK;
}

X95 HRESULT WINAPI x95_ScriptCacheGetHeight(HDC hdc, SCRIPT_CACHE* psc, long* tmHeight)
{
	USP_FONT* f;
	HRESULT hr;
	if (!psc || !tmHeight)
		return E_INVALIDARG;
	if ((hr = font_get(hdc, psc, &f)) != S_OK)
		return hr;
	*tmHeight = f->tm.tmHeight;
	return S_OK;
}
