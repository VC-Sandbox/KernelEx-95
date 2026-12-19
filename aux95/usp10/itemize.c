/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USP10.DLL for Windows 95: ScriptItemize, ScriptIsComplex, ScriptBreak, ScriptGetProperties and digit
 *  substitution, answering as Windows 98 SE's Uniscribe 1.0175 does. Measured (verify/k98usp*.c):
 *  - Each UTF-16 code unit has a script number and a direction class (usp_chars.h, generated from measurements).
 *  - With no SCRIPT_CONTROL or no SCRIPT_STATE, or a left-to-right paragraph whose text has no character that
 *    needs the bidirectional algorithm, items follow scripts only: spaces join the item before them, every control
 *    character is an item of its own, zero-width characters join items of the same script and class or else
 *    become a control item, combining marks turn Latin letters before them into a "combining" item. Right-to-left
 *    letters get level 1, Arabic-Indic digits level 2, everything else the paragraph's level 0.
 *  - Otherwise the bidirectional algorithm of that time runs (explicit embeddings, weak and neutral rules) with
 *    its differences from today's Unicode algorithm: European numbers keep level 2 in a left-to-right run,
 *    neutrals between a number and a right-to-left letter take the paragraph direction unless a right-to-left
 *    letter comes before the number, plus and hyphen-minus are number terminators, Thai and Indic digits are
 *    left-to-right. Then each run of one level is itemized as above.
 */
#include "usp_int.h"
#include "usp_chars.h"

const USP_RANGE* usp_char(WCHAR c)
{
	int lo = 0, hi = USP_NRANGES - 1;
	while (lo < hi)
	{
		int mid = (lo + hi + 1) >> 1;
		if (usp_ranges[mid].first <= c)
			lo = mid;
		else
			hi = mid - 1;
	}
	return &usp_ranges[lo];
}

/* a Latin letter and a combining mark as one precomposed character, 0 when there is none */
WCHAR usp_compose_pair(WCHAR base, WCHAR mark)
{
	int lo = 0, hi = USP_NCOMPOSE - 1;
	DWORD key = ((DWORD) base << 16) | mark;
	while (lo <= hi)
	{
		int mid = (lo + hi) / 2;
		DWORD k = ((DWORD) usp_compose[mid][0] << 16) | usp_compose[mid][1];
		if (k == key)
			return usp_compose[mid][2];
		if (k < key)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return 0;
}

void* usp_alloc(DWORD size)
{
	return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
}

void usp_free(void* p)
{
	if (p)
		HeapFree(GetProcessHeap(), 0, p);
}

static BOOL is_zw(WCHAR c)
{
	return c == 0x200b || c == 0x200c || c == 0x200d || c == 0xfeff;
}

/* character kinds for item building */
enum { K_X, K_C, K_S, K_Z, K_M };

typedef struct
{
	int start;
	int script;
	int ctl;        /* a control item */
	int level;
} ITEM;

/* items by script over t[0..n) with scripts sc[] (the bidirectional pass may change some);
   bidi: inside one level run of the bidirectional algorithm (spaces after a control join what follows) */
static int segment(const WCHAR* t, int n, const BYTE* sc, BOOL bidi, ITEM* it)
{
	int cnt = 0, i = 0, q;
	BYTE* K = (BYTE*) usp_alloc(n);
	if (!K)
		return -1;
	for (q = 0; q < n; q++)
		K[q] = is_zw(t[q]) ? K_Z : sc[q] == USC_CONTROL ? K_C : sc[q] == USC_SPACE ? K_S :
			sc[q] == USC_COMBINING ? K_M : K_X;
#define ADD(st, s, c) (it[cnt].start = (st), it[cnt].script = (s), it[cnt].ctl = (c), cnt++)
#define PREV (cnt ? &it[cnt - 1] : NULL)
	while (i < n)
	{
		int k = K[i];
		if (k == K_C)
		{
			ADD(i, USC_CONTROL, 1);
			i++;
			continue;
		}
		if (k == K_S || k == K_Z)
		{
			int j = i, nxt, last_s = -1, has_s = 0, all_z = 1, s_only = 1;
			ITEM* prev = PREV;
			while (j < n && (K[j] == K_S || K[j] == K_Z))
			{
				if (K[j] == K_S)
					last_s = j, has_s = 1, all_z = 0;
				else
					s_only = 0;
				j++;
			}
			nxt = j < n ? K[j] : -1;
			if (prev && !prev->ctl)
			{
				if (k == K_Z && nxt == K_X && all_z)
				{
					if (sc[j] == prev->script && usp_char(t[i - 1])->fine == usp_char(t[j])->fine)
					{
						i = j;
						continue;
					}
					ADD(i, USC_CONTROL, 1);     /* zero-width between different scripts */
					i = j;
					continue;
				}
				if (nxt == K_X && K[j - 1] == K_Z && has_s && sc[j] != prev->script)
				{
					/* zero-width after the last space joins the item that follows */
					int s = sc[j];
					ADD(last_s + 1, s, 0);
					i = j + 1;
					while (i < n && K[i] == K_X && sc[i] == s)
						i++;
					continue;
				}
				i = j;
				continue;
			}
			/* at the start, or after a control */
			if (nxt == K_X || nxt == K_M)
			{
				BOOL after_ctl = prev && !bidi;
				int s = nxt == K_X ? sc[j] : USC_COMBINING;
				if ((after_ctl && has_s) || (!after_ctl && k == K_Z && has_s))
				{
					ADD(i, (after_ctl && k == K_S) ? USC_SPACE : (!after_ctl ? USC_OTHER : USC_OTHER), 0);
					if (after_ctl && k == K_S)
						it[cnt - 1].script = USC_SPACE;
					if (last_s < j - 1)
					{
						ADD(last_s + 1, s, 0);
						i = j + 1;
						while (i < n && K[i] == K_X && nxt == K_X && sc[i] == s)
							i++;
						continue;
					}
					i = j;
					continue;
				}
				if (nxt == K_M)
				{
					ADD(i, USC_COMBINING, 0);
					i = j + 1;
					continue;
				}
				ADD(i, s, 0);
				i = j + 1;
				while (i < n && K[i] == K_X && sc[i] == s)
					i++;
				continue;
			}
			/* followed by a control or the end */
			ADD(i, k == K_S && s_only ? USC_SPACE : (k == K_Z ? USC_OTHER : USC_SPACE), 0);
			i = j;
			continue;
		}
		if (k == K_M)
		{
			ITEM* prev = PREV;
			if (!prev || prev->ctl)
			{
				ADD(i, USC_COMBINING, 0);
				i++;
				continue;
			}
			if (prev->script == USC_LATIN)
			{
				/* the Latin letters right before the mark become a combining item */
				int b = i - 1;
				while (b > prev->start && usp_char(t[b - 1])->coarse == UCO_L && sc[b - 1] == USC_LATIN)
					b--;
				for (q = prev->start; q < b && K[q] == K_S; q++)
					;
				if (q == b)
					b = prev->start;
				if (b == prev->start)
					prev->script = USC_COMBINING;
				else
					ADD(b, USC_COMBINING, 0);
			}
			else if (prev->script == USC_PUNCT || prev->script == USC_DIGIT || prev->script == USC_OTHER ||
					prev->script == 7)
				prev->script = USC_COMBINING;
			else if (prev->script == USC_SPACE)
				prev->script = USC_OTHER;
			i++;
			continue;
		}
		{
			int s = sc[i];
			ITEM* prev = PREV;
			if (prev && !prev->ctl && (prev->script == s ||
					(prev->script == USC_COMBINING && s == USC_LATIN && i + 1 < n && K[i + 1] == K_M)))
			{
				i++;
				continue;
			}
			ADD(i, s, 0);
			i++;
		}
	}
#undef ADD
#undef PREV
	usp_free(K);
	return cnt;
}

/* ---- the bidirectional pass ---- */

static BOOL neutral(BYTE c)
{
	return c == UB_ON || c == UB_WS || c == UB_B || c == UB_S || c == UB_BN;
}

/* resolved levels lev[], resolved classes res[], original classes orig[]; num[i]: punctuation that became part of
   a number. Returns FALSE when out of memory. */
static BOOL bidi_levels(const WCHAR* t, int n, int p, BOOL override, BOOL arctx, BOOL nover, BYTE* lev, BYTE* res,
		BYTE* orig, BYTE* num)
{
	int i, j, k, m, cur = p, top = 0;
	BYTE ovr = override ? ((p & 1) ? UB_R : UB_L) : 0xff;
	struct { BYTE level, ovr; } stack[64];

	for (i = 0; i < n; i++)
	{
		BYTE c = usp_char(t[i])->fine;
		if (usp_char(t[i])->script == USC_COMBINING ||
				(i + 1 < n && usp_char(t[i + 1])->script == USC_COMBINING && usp_char(t[i])->script == USC_LATIN))
			c = UB_ON;
		orig[i] = c;
		num[i] = 0;
	}
	for (i = 0; i < n; i++)
	{
		BYTE c = orig[i];
		if (c == UB_RLE || c == UB_LRE || c == UB_RLO || c == UB_LRO)
		{
			int nl = (c == UB_RLE || c == UB_RLO) ? ((cur + 1) | 1) : ((cur + 2) & ~1);
			if (nl <= 61 && top < 64)
			{
				stack[top].level = (BYTE) cur;
				stack[top].ovr = ovr;
				top++;
				cur = nl;
				ovr = c == UB_RLO ? UB_R : c == UB_LRO ? UB_L : 0xff;
			}
			lev[i] = (BYTE) cur;
			res[i] = UB_BN;
			continue;
		}
		if (c == UB_PDF)
		{
			if (top)
			{
				top--;
				cur = stack[top].level;
				ovr = stack[top].ovr;
			}
			lev[i] = (BYTE) cur;
			res[i] = UB_BN;
			continue;
		}
		if (c == UB_B)
		{
			lev[i] = (BYTE) p;
			res[i] = c;
			continue;
		}
		lev[i] = (BYTE) cur;
		res[i] = (ovr != 0xff && c != UB_BN) ? ovr : c;
	}

	for (i = 0; i < n; i = j)
	{
		int prevl, nextl, lv = lev[i];
		BYTE sos, eos, last, prev;
		for (j = i; j < n && lev[j] == lv; j++)
			;
		prevl = i > 0 ? lev[i - 1] : p;
		nextl = j < n ? lev[j] : p;
		sos = ((prevl > lv ? prevl : lv) & 1) ? UB_R : UB_L;
		eos = ((nextl > lv ? nextl : lv) & 1) ? UB_R : UB_L;
		/* W1 */
		prev = sos;
		for (k = i; k < j; k++)
		{
			if (res[k] == UB_NSM)
				res[k] = prev;
			if (res[k] != UB_BN)
				prev = res[k];
		}
		/* W2, W3; fArabicNumContext (measured, verify/k98uspd.c and k98uspf.c): the digits 0..9 before the first
		   letter of the first paragraph are Arabic numbers - not other European digits, not after a separator */
		last = sos;
		for (k = i; k < j; k++)
		{
			if (res[k] == UB_R || res[k] == UB_L || res[k] == UB_AL || orig[k] == UB_B)
				arctx = FALSE;
			if (res[k] == UB_R || res[k] == UB_L || res[k] == UB_AL)
				last = res[k];
			if (res[k] == UB_EN && (last == UB_AL || (arctx && t[k] >= '0' && t[k] <= '9')))
				res[k] = UB_AN;
		}
		for (k = i; k < j; k++)
			if (res[k] == UB_AL)
				res[k] = UB_R;
		/* W4 */
		for (k = i + 1; k < j - 1; k++)
		{
			if (res[k] == UB_ES && res[k - 1] == UB_EN && res[k + 1] == UB_EN)
				res[k] = UB_EN;
			else if (res[k] == UB_CS && res[k - 1] == res[k + 1] && (res[k - 1] == UB_EN || res[k - 1] == UB_AN))
				res[k] = res[k - 1];
		}
		/* W5 */
		for (k = i; k < j; )
		{
			if (res[k] == UB_ET)
			{
				for (m = k; m < j && res[m] == UB_ET; m++)
					;
				if ((k > i && res[k - 1] == UB_EN) || (m < j && res[m] == UB_EN))
				{
					int q;
					for (q = k; q < m; q++)
						res[q] = UB_EN;
				}
				k = m;
			}
			else
				k++;
		}
		for (k = i; k < j; k++)
			if ((res[k] == UB_EN || res[k] == UB_AN) && (orig[k] == UB_ES || orig[k] == UB_ET || orig[k] == UB_CS))
				num[k] = 1;
		/* W6 */
		for (k = i; k < j; k++)
			if (res[k] == UB_ES || res[k] == UB_ET || res[k] == UB_CS)
				res[k] = UB_ON;
		/* W7 only in right-to-left runs */
		if (lv & 1)
		{
			last = sos;
			for (k = i; k < j; k++)
			{
				if (res[k] == UB_R || res[k] == UB_L)
					last = res[k];
				if (res[k] == UB_EN && last == UB_L)
					res[k] = UB_L;
			}
		}
		/* N1, N2: a number after the neutrals counts as right-to-left */
		for (k = i; k < j; )
		{
			if (neutral(res[k]))
			{
				BYTE a, b, d;
				for (m = k; m < j && neutral(res[m]); m++)
					;
				a = k > i ? ((res[k - 1] == UB_R || res[k - 1] == UB_L) ? res[k - 1] : 0xfe) : sos;
				if (a == 0xfe && (res[k - 1] == UB_AN || res[k - 1] == UB_EN) && !nover)
				{
					/* a number before them counts as right-to-left when a right-to-left letter comes before it
					   (not with fNeutralOverride: verify/k98uspf.c's log) */
					int q;
					for (q = k - 1; q >= i && res[q] != UB_R && res[q] != UB_L; q--)
						;
					if ((q >= i ? res[q] : sos) == UB_R)
						a = UB_R;
				}
				b = m < j ? ((res[m] == UB_R || res[m] == UB_L) ? res[m] :
					(res[m] == UB_EN || res[m] == UB_AN) ? UB_R : 0xfd) : eos;
				d = a == b ? a : ((lv & 1) ? UB_R : UB_L);
				for (; k < m; k++)
					res[k] = d;
			}
			else
				k++;
		}
	}
	/* under an override the classes are gone; punctuation still joins numbers as the text has them */
	if (override || ovr != 0xff)
		for (i = 0; i < n; i++)
		{
			if (orig[i] == UB_CS && i > 0 && i + 1 < n && orig[i - 1] == UB_EN && orig[i + 1] == UB_EN)
				num[i] = 1;
			else if (orig[i] == UB_ET)
			{
				for (k = i; k < n && orig[k] == UB_ET; k++)
					;
				if ((i > 0 && orig[i - 1] == UB_EN) || (k < n && orig[k] == UB_EN))
					for (m = i; m < k; m++)
						num[m] = 1;
			}
		}
	/* I1, I2 */
	for (i = 0; i < n; i++)
	{
		int l = lev[i];
		BYTE c = res[i];
		if (!(l & 1))
		{
			if (c == UB_R)
				l++;
			else if (c == UB_AN || c == UB_EN)
				l += 2;
		}
		else if (c == UB_L || c == UB_EN || c == UB_AN)
			l++;
		lev[i] = (BYTE) l;
	}
	/* L1 */
	for (i = n - 1; i >= 0 && (orig[i] == UB_WS || orig[i] == UB_BN); i--)
		lev[i] = (BYTE) p;
	for (i = 0; i < n; i++)
		if (orig[i] == UB_S || orig[i] == UB_B)
		{
			lev[i] = (BYTE) p;
			for (k = i - 1; k >= 0 && (orig[k] == UB_WS || orig[k] == UB_BN); k--)
				lev[k] = (BYTE) p;
		}
	return TRUE;
}

/* does the text make Windows 98 run the bidirectional algorithm in a left-to-right paragraph */
static BOOL needs_bidi(const WCHAR* t, int n)
{
	int i;
	for (i = 0; i < n; i++)
	{
		const USP_RANGE* r = usp_char(t[i]);
		if (r->script == USC_CONTROL || t[i] == 0x200c || t[i] == 0x200d || t[i] == 0x20aa || r->coarse == UCO_R ||
				r->coarse == UCO_AN)
			return TRUE;
	}
	return FALSE;
}

/* ---- digit substitution ----
   Measured on Windows 98 SE (verify/k98usp.c, k98uspf.c, k98uspd.c): European digits after Latin or Hebrew
   letters become script 6, after Arabic letters script 0x11 (Arabic-Indic digits, whatever the language), after
   Thai or Indic digits those digits; levels and fLayoutRTL stay those of the numbers. Without fContextDigits the
   digits take the national digits of uDefaultLanguage, and stay script 4 when that language has none (English,
   Hebrew, Bengali); with fContextDigits and no letter before them the national digits only when their script
   runs in the paragraph's direction. Left over: in the fuzz log, digits after a right-to-left override and a
   zero-width non-joiner take the national digits on 98 and script 6 here. */

static const DWORD props[USC_COUNT][2];

/* the digit script of a language: the numeric complex script with that language id, 6 when there is none */
int usp_digit_script(int lang)
{
	int i;
	if (lang)
		for (i = 0; i < USC_COUNT; i++)
			if ((int) (props[i][0] & 0xffff) == lang && (props[i][0] & 0x30000) == 0x30000)
				return i;
	return USC_DIGIT2;
}

/* the character ScriptShape draws for '0' in a substituted digit script, 0 for none */
WCHAR usp_digit_zero(int script)
{
	static const struct { BYTE script; WCHAR zero; } z[] = {
		{ 0x11, 0x0660 }, { 0x12, 0x06f0 }, { 0x13, 0x06f0 }, { 0x16, 0x0e50 }, { 24, 0x0966 }, { 26, 0x0be6 },
		{ 28, 0x09e6 }, { 30, 0x0a66 }, { 32, 0x0ae6 }, { 34, 0x0b66 }, { 36, 0x0c66 }, { 38, 0x0ce6 },
		{ 40, 0x0d66 }, { 42, 0x0f20 }, { 44, 0x0ed0 }, { 46, 0x17e0 }, { 48, 0x1040 }, { 50, 0x1810 },
	};
	int i;
	for (i = 0; i < (int) (sizeof(z) / sizeof(z[0])); i++)
		if (z[i].script == script)
			return z[i].zero;
	return 0;
}

/* the national digit script of a language for ScriptItemize: measured with verify/k98uspd.c, Windows 98 SE's
   Bengali has none (its digits stay script 4) although Hindi and Tamil have theirs */
static int national_digits(int lang)
{
	int ds = usp_digit_script(lang);
	if (ds == USC_DIGIT2 || lang == LANG_BENGALI)
		ds = USC_DIGIT;                 /* a language without digits of its own leaves them as they are */
	return ds;
}

static void substitute_digits(const WCHAR* t, const BYTE* orig, ITEM* it, int cnt, const SCRIPT_CONTROL* psc, int p)
{
	int i, k, natl = national_digits(psc->uDefaultLanguage);
	for (i = 0; i < cnt; i++)
	{
		int ds = natl;
		if (it[i].script != USC_DIGIT || it[i].ctl)
			continue;
		if (psc->fContextDigits)
		{
			/* the letters before the number decide */
			for (k = it[i].start - 1; k >= 0; k--)
				if (orig[k] == UB_L || orig[k] == UB_R || orig[k] == UB_AL || orig[k] == UB_B)
					break;
			if (k >= 0 && orig[k] == UB_AL)
				ds = USC_ARABICDIGIT;           /* measured: also with Farsi or Urdu as the language */
			else if (k >= 0 && orig[k] != UB_B)
			{
				int ls = usp_char(t[k])->script;
				ds = usp_digit_script(ls < USC_COUNT ? (int) (props[ls][0] & 0xffff) : 0);
				if (ds == ls)
					;                       /* after Thai or Indic digits: those digits (measured) */
				else if (ds != USC_DIGIT2 && ds != ls + 1)
					ds = USC_DIGIT2;        /* only the digits that belong to the letters' own script */
			}
			else if (natl != USC_DIGIT)
			{
				/* no letter before: the national digits when their script runs in the paragraph's direction
				   (measured: Arabic, Farsi and Urdu digits in a right-to-left paragraph, Thai, Devanagari and
				   Tamil digits in a left-to-right one; fArabicNumContext plays no part), else European */
				BOOL rtl_digits = natl >= USC_ARABICDIGIT && natl <= USC_ARABICDIGIT + 2;
				if (rtl_digits != ((p & 1) != 0))
					ds = USC_DIGIT;
			}
		}
		it[i].script = ds;
	}
}

static void set_item(SCRIPT_ITEM* out, int pos, int script, int level, BOOL layout, WORD stflags)
{
	WORD a = (WORD) (script & 0x3ff), s;
	if (level & 1)
		a |= 0x0c00;                    /* fRTL, fLayoutRTL */
	else if (level && layout)
		a |= 0x0800;                    /* fLayoutRTL */
	s = (WORD) ((level & 0x1f) | stflags);
	out->iCharPos = pos;
	*(WORD*) &out->a = a;
	*((WORD*) &out->a + 1) = s;
}

X95 HRESULT WINAPI x95_ScriptItemize(const WCHAR* pwcInChars, int cInChars, int cMaxItems,
		const SCRIPT_CONTROL* psControl, const SCRIPT_STATE* psState, SCRIPT_ITEM* pItems, int* pcItems)
{
	ITEM* it;
	BYTE *sc, *lev = NULL, *res = NULL, *orig = NULL, *num = NULL;
	int n = cInChars, cnt = 0, i, p = 0;
	BOOL bidi = FALSE;
	WORD stflags = 0;
	HRESULT hr = S_OK;

	if (pcItems)
		*pcItems = 0;
	if (!pwcInChars || n <= 0 || !pItems || cMaxItems < 2)
		return E_INVALIDARG;
	if (psControl && psState)
	{
		WORD s = *(const WORD*) psState;
		p = s & 0x1f;
		stflags = s & 0xffe0;
		/* digit substitution always takes the bidirectional path (measured: the state stays in every item) */
		bidi = (p & 1) || psState->fDigitSubstitute || needs_bidi(pwcInChars, n);
	}
	it = (ITEM*) usp_alloc(sizeof(ITEM) * (n + 1));
	sc = (BYTE*) usp_alloc(n);
	if (bidi)
	{
		lev = (BYTE*) usp_alloc(n);
		res = (BYTE*) usp_alloc(n);
		orig = (BYTE*) usp_alloc(n);
		num = (BYTE*) usp_alloc(n);
	}
	if (!it || !sc || (bidi && (!lev || !res || !orig || !num)))
	{
		hr = E_OUTOFMEMORY;
		goto done;
	}
	for (i = 0; i < n; i++)
		sc[i] = usp_char(pwcInChars[i])->script;
	/* Windows 98 first splits the text where the script changes (each control alone) and needs room for that */
	{
		int runs = 0;
		for (i = 0; i < n; i++)
			if (!i || sc[i] != sc[i - 1] || sc[i] == USC_CONTROL)
				runs++;
		if (runs + 1 > cMaxItems)
		{
			hr = E_OUTOFMEMORY;
			goto done;
		}
	}

	if (!bidi)
	{
		cnt = segment(pwcInChars, n, sc, FALSE, it);
		if (cnt < 0)
		{
			hr = E_OUTOFMEMORY;
			goto done;
		}
		if (cnt + 1 > cMaxItems)
		{
			hr = E_OUTOFMEMORY;
			goto done;
		}
		for (i = 0; i < cnt; i++)
		{
			/* the level of the item's first character that is not a space */
			int q = it[i].start, end = i + 1 < cnt ? it[i + 1].start : n, level = 0;
			while (q < end && sc[q] == USC_SPACE)
				q++;
			if (q < end && !it[i].ctl && it[i].script != USC_OTHER)
			{
				BYTE co = usp_char(pwcInChars[q])->coarse;
				if (co == UCO_R)
					level = 1;
				else if (co == UCO_AN)
					level = 2;
			}
			else if (q < end && !it[i].ctl)
			{
				BYTE co = usp_char(pwcInChars[q])->coarse;
				if (co == UCO_R)
					level = 1;
			}
			set_item(&pItems[i], it[i].start, it[i].script, level, TRUE, 0);
		}
		pItems[cnt].iCharPos = n;
		*(WORD*) &pItems[cnt].a = USC_CONTROL;     /* what Windows 98 leaves in the closing item */
		*((WORD*) &pItems[cnt].a + 1) = 0;
	}
	else
	{
		BYTE last;
		int r0;
		if (!bidi_levels(pwcInChars, n, p, (stflags & 0x20) != 0, psState->fArabicNumContext, psControl->fNeutralOverride,
				lev, res, orig, num))
		{
			hr = E_OUTOFMEMORY;
			goto done;
		}
		for (i = 0; i < n; i++)
			if (num[i])
				sc[i] = USC_DIGIT;
		/* fLayoutRTL for numbers: Arabic numbers, and European numbers after a right-to-left letter */
		last = (p & 1) ? UB_R : UB_L;
		for (i = 0; i < n; i++)
		{
			BYTE layout = 0;
			if (res[i] == UB_AN)
				layout = 1;
			/* Thai and Indic digits are left-to-right letters, but laid out right-to-left after a right-to-left
			   letter as numbers are (measured, verify/k98uspd.c) */
			if (orig[i] == UB_L && usp_char(pwcInChars[i])->coarse == UCO_EN && (last == UB_R || last == UB_AL))
				layout = 1;
			if (orig[i] == UB_R || orig[i] == UB_AL || orig[i] == UB_L)
				last = orig[i];
			if (res[i] == UB_EN && (last == UB_R || last == UB_AL))
				layout = 1;
			num[i] = layout;
		}
		for (r0 = 0; r0 < n; )
		{
			int r1 = r0, k, c;
			while (r1 < n && lev[r1] == lev[r0])
				r1++;
			c = segment(pwcInChars + r0, r1 - r0, sc + r0, TRUE, it + cnt);
			if (c < 0)
			{
				hr = E_OUTOFMEMORY;
				goto done;
			}
			for (k = cnt; k < cnt + c; k++)
			{
				it[k].start += r0;
				it[k].level = lev[r0];
			}
			cnt += c;
			r0 = r1;
		}
		/* Thai and Indic digits keep the spaces before them out of their item at the start of a level run,
		   and the spaces after them when they are laid out right-to-left (measured, verify/k98uspd.c) */
		for (i = 0; i < cnt; i++)
		{
			int s0 = it[i].start, e0 = i + 1 < cnt ? it[i + 1].start : n, q = s0, split = -1;
			while (q < e0 && sc[q] == USC_SPACE)
				q++;
			if (q > s0 && q < e0 && (s0 == 0 || lev[s0 - 1] != lev[s0]) && res[q] == UB_L &&
					usp_char(pwcInChars[q])->coarse == UCO_EN)
				split = q;
			else if (q == s0 && res[q] == UB_L && usp_char(pwcInChars[q])->coarse == UCO_EN && num[q])
			{
				int b = e0;
				while (b > s0 && sc[b - 1] == USC_SPACE)
					b--;
				if (b > s0 && b < e0)
					split = b;
			}
			if (split > 0)
			{
				memmove(&it[i + 2], &it[i + 1], sizeof(ITEM) * (cnt - i - 1));
				it[i + 1] = it[i];
				it[i + 1].start = split;
				if (split == q && q > s0)
					it[i].script = USC_SPACE;
				else
					it[i + 1].script = USC_SPACE;
				cnt++;
				i++;
			}
		}
		if (cnt + 1 > cMaxItems)
		{
			hr = E_OUTOFMEMORY;
			goto done;
		}
		{
			/* a paragraph separator ends the override of the state */
			int sep = n;
			for (i = 0; i < n; i++)
				if (orig[i] == UB_B)
				{
					sep = i;
					break;
				}
			if (psState->fDigitSubstitute)
			{
				int o = 0;
				substitute_digits(pwcInChars, orig, it, cnt, psControl, p);
				/* digits that now have the script of the item before them join it (measured: European digits
				   after Devanagari digits) */
				for (i = 0; i < cnt; i++)
					if (o && !it[i].ctl && !it[o - 1].ctl && it[i].script == it[o - 1].script &&
							it[i].level == it[o - 1].level && num[it[i].start] == num[it[o - 1].start] &&
							usp_char(pwcInChars[it[i].start])->script == USC_DIGIT)
						;
					else
						it[o++] = it[i];
				cnt = o;
			}
			for (i = 0; i < cnt; i++)
				set_item(&pItems[i], it[i].start, it[i].script, it[i].level, num[it[i].start],
					(WORD) (it[i].start > sep ? stflags & ~0x20 : stflags));
		}
		pItems[cnt].iCharPos = n;
		*(DWORD*) &pItems[cnt].a = 0;
	}
	/* fLinkStringBefore, fLinkStringAfter: the string continues one before or after it */
	if (bidi && cnt)
	{
		if (psControl->fLinkStringBefore)
			pItems[0].a.fLinkBefore = 1;
		if (psControl->fLinkStringAfter)
			pItems[cnt - 1].a.fLinkAfter = 1;
	}
	if (pcItems)
		*pcItems = cnt;
done:
	usp_free(it);
	usp_free(sc);
	usp_free(lev);
	usp_free(res);
	usp_free(orig);
	usp_free(num);
	return hr;
}

X95 HRESULT WINAPI x95_ScriptIsComplex(const WCHAR* pwcInChars, int cInChars, DWORD dwFlags)
{
	int i;
	if (!pwcInChars || cInChars <= 0)
		return E_INVALIDARG;
	for (i = 0; i < cInChars; i++)
	{
		WCHAR c = pwcInChars[i];
		const USP_RANGE* r = usp_char(c);
		if ((dwFlags & SIC_COMPLEX) && (r->complex & 1))
			return S_OK;
		if ((dwFlags & SIC_ASCIIDIGIT) && c >= '0' && c <= '9')
			return S_OK;
		if ((dwFlags & SIC_NEUTRAL) && (r->complex & 2) && !(r->complex & 1) && !(c >= '0' && c <= '9'))
			return S_OK;
	}
	return S_FALSE;
}

/*
 * Thai has no spaces between words. Windows 98 SE's Uniscribe 1.0175 breaks Thai words with a dictionary
 * (verify/k98uspt.c: "สวัสดี|ครับ", "ใจ|ดี|มาก", "การ|ทดสอบ|การ|ตัด|คำ|ภาษา|ไทย|ใน|คอมพิวเตอร์", no break inside
 * "ประเทศ", "โรงเรียน", "กรุงเทพ" or a nonsense "เเกไ"). Microsoft's word list cannot be used, so this one breaks
 * with libthai's (thaidict.h, LGPL 2.1 or later, THAIDICT_LICENCE.txt): each run of Thai characters is split by
 * maximal matching - the fewest characters outside known words, then the fewest words - and a known word starts a
 * word. The rules below apply as well, except the one for sara ai (the words decide there: 98 does not break
 * before the sara ai of a nonsense "เเกไ"), because libthai's list keeps compounds such as "ทำงาน" whole, which 98
 * splits after sara am. The rules break only where the 98 log
 * and the published Thai character cluster rules (Theeramunkong et al., "Character cluster based Thai
 * information retrieval", 2000) agree that a word starts: before the leading vowels sara ai maimuan and sara ai
 * maimalai (U+0E43, U+0E44) after a Thai letter (98 breaks before them in every real word of its log, not
 * before sara e, ae, o, which often stand inside words), and before a consonant after sara a (U+0E30), sara am (U+0E33), mai yamok
 * (U+0E46) or paiyannoi (U+0E2F). Measured too: after white space 98 marks a soft break without a word stop
 * (05) in a Thai item, nothing on a mark there; digits after a Thai character start a word; sara am is no
 * character stop; whatever starts an item of more than one character starts a word (a mark there is invalid,
 * 19), one character alone does not (04, a mark 10); a tone mark or a vowel mark after a tone mark, and a vowel
 * mark twice, are invalid (10).
 */
#include "thaidict.h"

/* is t[0..n) (code points minus 0x0E00) a word of thaidict.h: a binary search over the blocks' first words, then
   the block decoded */
static int thai_cmp(const BYTE* a, int an, const BYTE* b, int bn)
{
	int i;
	for (i = 0; i < an && i < bn; i++)
		if (a[i] != b[i])
			return a[i] < b[i] ? -1 : 1;
	return an - bn;
}

static BOOL thai_word(const BYTE* t, int n)
{
	int lo = 0, hi = THAI_NBLOCKS - 1, k;
	BYTE w[64];
	const BYTE* p;
	if (n > THAI_MAXWORD)
		return FALSE;
	while (lo < hi)
	{
		int mid = (lo + hi + 1) / 2;
		p = thai_words + thai_heads[mid];
		if (thai_cmp(p + 2, p[1], t, n) <= 0)
			lo = mid;
		else
			hi = mid - 1;
	}
	p = thai_words + thai_heads[lo];
	for (k = 0; k < 16 && p < thai_words + sizeof(thai_words); k++)
	{
		int c;
		memcpy(w + p[0], p + 2, p[1]);
		c = thai_cmp(w, p[0] + p[1], t, n);
		if (!c)
			return TRUE;
		if (c > 0)
			return FALSE;
		p += 2 + p[1];
	}
	return FALSE;
}

static BOOL thai_char(WCHAR c) { return c >= 0x0e01 && c <= 0x0e5b; }

/* a word may not end before a mark or sara am, or after a leading vowel */
static BOOL thai_cut_ok(const WCHAR* t, int k, int e)
{
	if (k < e && ((usp_char(t[k])->complex & 4) || t[k] == 0x0e33))
		return FALSE;
	return !(k > 0 && t[k - 1] >= 0x0e40 && t[k - 1] <= 0x0e44);
}

/* maximal matching of the Thai runs of t[0..n): seg[i] 1 where a known word starts (or a word ends before
   unknown text), 2 inside a known word, 0 elsewhere */
static void thai_segment(const WCHAR* t, int n, BYTE* seg)
{
	int s = 0;
	memset(seg, 0, n);
	while (s < n)
	{
		int e, i, L, len;
		DWORD* cost;            /* unknown characters << 16 | words */
		short* from;
		BYTE* isword;
		BYTE* run;
		if (!thai_char(t[s]))
		{
			s++;
			continue;
		}
		for (e = s; e < n && thai_char(t[e]); e++)
			;
		len = e - s;
		cost = (DWORD*) usp_alloc((len + 1) * sizeof(DWORD));
		from = (short*) usp_alloc((len + 1) * sizeof(short));
		isword = (BYTE*) usp_alloc(len + 1);
		run = (BYTE*) usp_alloc(len + 1);
		if (cost && from && isword && run && len < 32000)
		{
			for (i = 0; i < len; i++)
				run[i] = (BYTE) (t[s + i] - 0x0e00);
			for (i = 0; i <= len; i++)
				cost[i] = 0xffffffff;
			cost[0] = 0;
			for (i = 0; i < len; i++)
			{
				DWORD c;
				if (cost[i] == 0xffffffff)
					continue;
				for (L = 1; L <= THAI_MAXWORD && i + L <= len && (!i || thai_cut_ok(t, s + i, e)); L++)
					if (thai_cut_ok(t, s + i + L, e) && thai_word(run + i, L) && cost[i] + 1 < cost[i + L])
					{
						cost[i + L] = cost[i] + 1;
						from[i + L] = (short) i;
						isword[i + L] = 1;
					}
				c = cost[i] + 0x10000 + 1;
				if (c < cost[i + 1])
				{
					cost[i + 1] = c;
					from[i + 1] = (short) i;
					isword[i + 1] = 0;
				}
			}
			/* back from the end: a known word gets 1 at its start and 2 inside; unknown text keeps 0, except
			   that the first character after a known word starts a word. The start of the run is left to the
			   rules (98 starts no word after a zero width space), and mai yamok and paiyannoi stay with the
			   word before them (98 never breaks before them). */
			for (i = len; i > 0; i = from[i])
				if (isword[i])
				{
					int j;
					if (from[i])
						seg[s + from[i]] = 1;
					for (j = from[i] + 1; j < i; j++)
						seg[s + j] = 2;
					if (i < len && !seg[s + i] && t[s + i] != 0x0e46 && t[s + i] != 0x0e2f)
						seg[s + i] = 1;
				}
		}
		usp_free(cost);
		usp_free(from);
		usp_free(isword);
		usp_free(run);
		s = e;
	}
}

static BOOL thai_consonant(WCHAR c) { return c >= 0x0e01 && c <= 0x0e2e; }
static BOOL thai_leading(WCHAR c) { return c >= 0x0e40 && c <= 0x0e44; }
static BOOL thai_tone(WCHAR c) { return c >= 0x0e48 && c <= 0x0e4b; }
static BOOL thai_vowel_mark(WCHAR c) { return c == 0x0e31 || (c >= 0x0e34 && c <= 0x0e3a) || c == 0x0e47; }

static BOOL thai_break_before(const WCHAR* t, int i)
{
	WCHAR c = t[i], p = t[i - 1];
	if (c == 0x0e43 || c == 0x0e44)
		return usp_char(p)->script == USC_THAI && !thai_leading(p);
	if (thai_consonant(c))
		return p == 0x0e30 || p == 0x0e33 || p == 0x0e46 || p == 0x0e2f;
	return FALSE;
}

/* ScriptBreak: a space is a white space and a character stop, what follows spaces may break; the marks of a
   combining item, a low surrogate after a high one, and the marks of Thai and Indic scripts are no stops */
X95 HRESULT WINAPI x95_ScriptBreak(const WCHAR* pwcChars, int cChars, const SCRIPT_ANALYSIS* psa,
		SCRIPT_LOGATTR* psla)
{
	int i, script;
	BYTE* seg = NULL;
	if (!pwcChars || cChars <= 0 || !psla || !psa)
		return S_OK;
	script = psa->eScript;
	if (script == USC_THAI && (seg = (BYTE*) usp_alloc(cChars)) != NULL)
		thai_segment(pwcChars, cChars, seg);
	for (i = 0; i < cChars; i++)
	{
		WCHAR c = pwcChars[i];
		BYTE v;
		const USP_RANGE* r = usp_char(c);
		BOOL after_space = i > 0 && usp_char(pwcChars[i - 1])->script == USC_SPACE;
		if (r->script == USC_SPACE)
			v = 0x06;                                   /* fWhiteSpace | fCharStop */
		else if (after_space)
			v = script == USC_THAI ? 0x05 : 0x0d;       /* fSoftBreak | fCharStop (| fWordStop) */
		else
			v = 0x04;                                   /* fCharStop */
		if (script == USC_COMBINING && r->script == USC_COMBINING)
			v = 0;                                      /* also a mark that starts the item (verify/k98uspf.c) */
		if (script == USC_THAI && r->script == USC_THAI)
		{
			/* a Thai item starts a word; a mark is no stop, a mark that starts the item is invalid */
			if (i == 0 && cChars == 1)
				v = (r->complex & 4) ? 0x10 : 0x04;     /* one character alone is no word (measured) */
			else if (i == 0)
				v = (r->complex & 4) ? 0x19 : 0x0d;
			else if ((r->complex & 4) || c == 0x0e33)
			{
				WCHAR p = pwcChars[i - 1];
				v = ((thai_tone(p) && (thai_tone(c) || thai_vowel_mark(c))) || (thai_vowel_mark(p) && c == p)) ?
					0x10 : 0;
			}
			else if (!after_space && (seg ? seg[i] == 1 || (c != 0x0e43 && c != 0x0e44 && thai_break_before(pwcChars, i)) :
					thai_break_before(pwcChars, i)))
				v = 0x0d;                               /* fSoftBreak | fCharStop | fWordStop */
		}
		else if (script == USC_THAI && i > 0 && r->script == USC_DIGIT && !after_space &&
				usp_char(pwcChars[i - 1])->script == USC_THAI)
			v = 0x0d;                                   /* digits after Thai start a word */
		if (script == USC_THAI && i == 0 && cChars > 1 && r->script != USC_THAI)
			v |= 0x09;                                  /* the item starts a word whatever comes first (measured) */
		if (script >= USC_DEVANAGARI && script <= 0x27 && (script & 1) && i > 0 && r->script != USC_SPACE &&
				pwcChars[i - 1] != c &&
				pwcChars[i - 1] >= 0x0900 && pwcChars[i - 1] < 0x0d80 && (pwcChars[i - 1] & 0x7f) == 0x4d)
			v = 0;                                      /* after a virama: a conjunct, no stop (verify/k98uspf.c) */
		else if (script >= USC_DEVANAGARI && script <= 0x27 && (script & 1) && (r->complex & 4) && r->script == script)
		{
			/* Indic: a mark joins the letter before it; without one it is invalid */
			if (i == 0 || usp_char(pwcChars[i - 1])->script == USC_SPACE || pwcChars[i - 1] == c)
				v = 0x1d;                               /* also the same mark twice (verify/k98uspf.c) */
			else
				v = 0;
		}
		if (script == USC_SURROGATE && i > 0 && c >= 0xdc00 && c <= 0xdfff && pwcChars[i - 1] >= 0xd800 &&
				pwcChars[i - 1] <= 0xdbff)
			v = 0;
		*(BYTE*) &psla[i] = v;
	}
	usp_free(seg);
	return S_OK;
}

/* SCRIPT_PROPERTIES of Windows 98 SE's 53 scripts (two DWORDs each, as measured) */
static const DWORD props[USC_COUNT][2] = {
	{ 0x00000000, 0 }, { 0x00000000, 0 }, { 0x00000000, 0 }, { 0x00000009, 0 }, { 0x00010009, 0 },
	{ 0x00000009, 4 }, { 0x00010009, 4 }, { 0x0a100008, 0 }, { 0x0cc00019, 0 }, { 0x0a30002a, 0 },
	{ 0x001a0009, 4 }, { 0x20000009, 4 }, { 0x00000009, 4 }, { 0x10020009, 4 }, { 0x0b12000d, 0 },
	{ 0x0b12000d, 0 }, { 0x0b220001, 0x0c }, { 0x0b230001, 4 }, { 0x0b230029, 0 }, { 0x0b230020, 0 },
	{ 0x0012005a, 9 }, { 0x4dee001e, 0x11 }, { 0x0de3001e, 0 }, { 0x001a0039, 1 }, { 0x00130039, 0 },
	{ 0x001a0049, 1 }, { 0x00130049, 0 }, { 0x001a0045, 1 }, { 0x00130045, 0 }, { 0x001a0046, 1 },
	{ 0x00130046, 0 }, { 0x001a0047, 1 }, { 0x00130047, 0 }, { 0x001a0048, 1 }, { 0x00130048, 0 },
	{ 0x001a004a, 1 }, { 0x0013004a, 0 }, { 0x001a004b, 1 }, { 0x0013004b, 0 }, { 0x001a004c, 1 },
	{ 0x0013004c, 0 }, { 0x00120051, 0 }, { 0x00130051, 0 }, { 0x001e0054, 0 }, { 0x00130054, 0 },
	{ 0x001e0053, 0 }, { 0x00130053, 0 }, { 0x00120055, 0 }, { 0x00130055, 0 }, { 0x00120050, 0 },
	{ 0x00130050, 0 }, { 0x000a0009, 6 }, { 0x00010000, 0 },
};
static const SCRIPT_PROPERTIES* prop_ptrs[USC_COUNT];

X95 HRESULT WINAPI x95_ScriptGetProperties(const SCRIPT_PROPERTIES*** ppSp, int* piNumScripts)
{
	int i;
	if (!prop_ptrs[0])
		for (i = 0; i < USC_COUNT; i++)
			prop_ptrs[i] = (const SCRIPT_PROPERTIES*) props[i];
	if (ppSp)
		*ppSp = prop_ptrs;
	if (piNumScripts)
		*piNumScripts = USC_COUNT;
	return S_OK;
}

/* Windows 98 has no digit substitution settings: an installed locale gets English national digits, its own
   language as the traditional one and no substitution, another fails with English and context substitution
   (verify/k98uspd.c; LOCALE_NEUTRAL is the user's locale) */
X95 HRESULT WINAPI x95_ScriptRecordDigitSubstitution(LCID Locale, SCRIPT_DIGITSUBSTITUTE* psds)
{
	if (!psds)
		return E_POINTER;
	if (Locale == LOCALE_USER_DEFAULT || Locale == LOCALE_NEUTRAL)
		Locale = GetUserDefaultLCID();
	else if (Locale == LOCALE_SYSTEM_DEFAULT)
		Locale = GetSystemDefaultLCID();
	memset(psds, 0, sizeof(*psds));
	if (!IsValidLocale(Locale, LCID_INSTALLED) || PRIMARYLANGID(LANGIDFROMLCID(Locale)) == LANG_ARABIC ||
			PRIMARYLANGID(LANGIDFROMLCID(Locale)) == LANG_HEBREW || PRIMARYLANGID(LANGIDFROMLCID(Locale)) == LANG_THAI)
	{
		psds->NationalDigitLanguage = LANG_ENGLISH;
		psds->TraditionalDigitLanguage = LANG_ENGLISH;
		psds->DigitSubstitute = SCRIPT_DIGITSUBSTITUTE_CONTEXT;
		return E_INVALIDARG;
	}
	psds->NationalDigitLanguage = LANG_ENGLISH;
	psds->TraditionalDigitLanguage = PRIMARYLANGID(LANGIDFROMLCID(Locale));
	psds->DigitSubstitute = SCRIPT_DIGITSUBSTITUTE_NONE;
	return S_OK;
}

X95 HRESULT WINAPI x95_ScriptApplyDigitSubstitution(const SCRIPT_DIGITSUBSTITUTE* psds, SCRIPT_CONTROL* psc,
		SCRIPT_STATE* pss)
{
	SCRIPT_DIGITSUBSTITUTE def;
	if (!psds)
	{
		x95_ScriptRecordDigitSubstitution(LOCALE_USER_DEFAULT, &def);
		psds = &def;
	}
	/* measured (verify/k98uspd.c): the national language goes to uDefaultLanguage, CONTEXT sets fContextDigits and
	   fDigitSubstitute, NONE clears both, NATIONAL and TRADITIONAL substitute without context; TRADITIONAL takes
	   the traditional language; any other value fails and changes nothing */
	if (psds->DigitSubstitute > SCRIPT_DIGITSUBSTITUTE_TRADITIONAL)
		return E_INVALIDARG;
	if (psc)
		psc->uDefaultLanguage = psds->DigitSubstitute == SCRIPT_DIGITSUBSTITUTE_TRADITIONAL ?
			psds->TraditionalDigitLanguage : psds->NationalDigitLanguage;
	switch (psds->DigitSubstitute)
	{
	case SCRIPT_DIGITSUBSTITUTE_CONTEXT:
		if (psc)
			psc->fContextDigits = 1;
		if (pss)
			pss->fDigitSubstitute = 1;
		break;
	case SCRIPT_DIGITSUBSTITUTE_NONE:
		if (psc)
			psc->fContextDigits = 0;
		if (pss)
			pss->fDigitSubstitute = 0;
		break;
	case SCRIPT_DIGITSUBSTITUTE_NATIONAL:
	case SCRIPT_DIGITSUBSTITUTE_TRADITIONAL:
		if (psc)
			psc->fContextDigits = 0;
		if (pss)
			pss->fDigitSubstitute = 1;
		break;
	}
	return S_OK;
}
