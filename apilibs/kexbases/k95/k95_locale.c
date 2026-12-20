/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  LOCALES: Windows 98 SE's locale data for the programs KernelEx runs on Windows 95.
 *
 *  Windows 98 SE's LOCALE.NLS has more than 95's: locales 95 lacks (English Zimbabwe 3009, English Philippines 3409,
 *  Chinese Macau 1404, French Monaco 180C - Macedonian 042F and Serbian Cyrillic 0C1A are valid on 98 SE too), the
 *  LCTYPEs 98 added
 *  (LOCALE_SISO639LANGNAME/SISO3166CTRYNAME 59h/5Ah, SYEARMONTH 1006h, SENGCURRNAME/SNATIVECURRNAME 1007h/1008h,
 *  the EBCDIC/Mac code pages 100Ah/1011h/1012h, ...) and newer values (Latin American Spanish date and time formats,
 *  "a.m."/"p.m.", currency symbols and ISO codes, AM/PM for English UK/Australia, ...). verify/k98loc.c measured
 *  every LCID x LCTYPE on stock 98 SE and on 95 (parity run 1); tools/k95locgen.py keeps 98's answers that 95's
 *  differ from (k95loctab.h - measured answers only, no Microsoft file). Here, on Windows 95 only (K95API tables):
 *  - GetLocaleInfoA answers those LCID/LCTYPE pairs with 98's string (for the locale's defaults and for a user
 *    locale whose value the user did not change - 95 answers a changed one from the registry, as 98 does); any
 *    other pair is 95's. LOCALE_RETURN_NUMBER and LOCALE_USE_CP_ACP work on these values as on 95's. A locale only
 *    98 has answers only what 98 answered. LOCALE_FONTSIGNATURE (binary, 32 bytes) is 98's where the probe logged
 *    it whole in hex (parity-1 rerun s98r: Arabic xx01, Hebrew 040D, Chinese Hong Kong 0C04 differ from 95's), else 95's
 *    (for a locale only 98 has: the locale of the same language 95 has). KernelEx's GetLocaleInfoW converts these.
 *  - IsValidLocale accepts the six locales 98 added (LCID_INSTALLED as for that same-language locale, 042F/0C1A
 *    as Russian 0419: the same code page; 180C as French 040C, LCID_INSTALLED 1 on 98 SE) and refuses Korean Johab
 *    0812, which 98 SE's LOCALE.NLS lacks (GetLocaleInfoA and the format functions: 0, ERROR_INVALID_PARAMETER).
 *    Serbian Latin 081A is in 98 SE's LOCALE.NLS; its refusal in the 98 logs was the full NLS heap (below) with no
 *    Nls\Locale name to fall back on, so IsValidLocale no longer refuses it (round 12); EnumSystemLocalesA still
 *    leaves it out, as 98 SE's lists (made from the registry) do.
 *  - EnumSystemLocalesA lists in 98 SE's order: 98's supported list (with 400A-500A, 042F, 0C1A, which 95's list
 *    lacks although 95 knows 400A-500A; without 081A; 1404/3009/3409/180C are valid but not listed, as on 98); for
 *    LCID_INSTALLED 95's own entries plus those of 98's that IsValidLocale reports installed.
 *  - GetNumberFormatA, GetCurrencyFormatA, GetDateFormatA and GetTimeFormatA without a caller's format use these
 *    values for the locales they change: numbers and currency are composed from them (98's negative and currency
 *    patterns; 95 formats the digits), dates and times use 98's format strings and AM/PM designators. Day and month
 *    names (round 13): GetDateFormatA, with or without a caller's format, puts in 98's names where 95's would differ
 *    - every name of a locale only 98 has (Macedonian 042F: 95 would use Russian ones), the day names and short month
 *    names k95loctab.h holds for a locale 95 has; full month names of those stay 95's (genitive after a day on both
 *    systems; see own_name).
 *  Measured: the k98loc log of 98 SE for every one of these values and the formatted lines (a model of the number
 *  and currency composition gives 98's 96 lines exactly). Reasoned: the buffer-too-small answer (0,
 *  ERROR_INSUFFICIENT_BUFFER, nothing written), the user-override test, the installed rule for the new locales.
 *  The shared NLS heap (parity round 12): KERNEL32 of Windows 95 and of 98 SE keeps every locale's node (44h bytes),
 *  every loaded code page's node and, for a locale with sort exceptions in its code page file (Danish, Norwegian,
 *  Finnish, Swedish, Icelandic, Spanish, ...), a 1 KB sort table in one system-wide heap that is never freed - 16 KB
 *  on 95, 32 KB on 98 SE. GetLocaleInfoA and the format functions need the node; IsValidLocale(LCID_INSTALLED) also
 *  needs the code page and the sort table, and when not even the node fits it answers from the Nls\Locale /
 *  AddLocales registry names. verify/k98loc's main mode asks every LCID in ascending order and so fills the heap:
 *  from that point on every later locale answers nothing (98 SE: from Japanese 0411 on, and from Hebrew 040D on in
 *  the run s98 that had loaded 20 code pages first; 95: from 0412/0413, or 041E) and the 1 KB tables of the last
 *  locales that still got a node fail (98 SE: Finnish 040B and Icelandic 040F after its 21 Spanish tables; 95:
 *  040B or 040F, or 0414/0814/041D). The heap is the whole system's, so every later process of that boot sees the
 *  same (child, range and Sleep runs). A model of these allocations with one free size per boot reproduces the
 *  measured cut-offs and the 040B/040F answers of u95h, u95i and u95m. Earlier rounds read this as fixed 98 SE
 *  answers and copied them (98 answering nothing for languages from 11h up; LCID_INSTALLED 0 for 040B and 040F) -
 *  that copied a full heap, not a rule; it is gone. Copied now is 98 SE's rule with room in its heap: GetLocaleInfoA
 *  and the format functions answer for every locale (95's data where k95loctab.h has no 98 value), and
 *  IsValidLocale(LCID_INSTALLED) is 95's own answer, or - where 95 said no while GetLocaleInfoA gives the ANSI code
 *  page, i.e. only heap room or the code page was missing - whether that code page's table is installed
 *  (Nls\Codepage names a file in the system folder). 95's own function always runs first and every table answer
 *  first lets 95 make the locale's node (nls_touch), so KernelEx programs fill the heap exactly as the same calls do
 *  natively: round 8/11 skipped 95's call for 040B/040F, which left 1 KB more room and flipped native programs'
 *  answers later in the boot (u95h -> u95i). A locale with table values answers from the table (and IsValidLocale
 *  by its code page) even when 95's heap had no room for its node; one without (languages from 11h up) then keeps
 *  95's answers: GetLocaleInfoA nothing, IsValidLocale the registry fallback (95's limit; 98 SE fails alike later). KernelEx itself does not depend on these answers: its
 *  code pages come from GetACP / GetOEMCP and the keyboard layout (User32/thuni_stuff.c GetCPFromLocale calls 95's
 *  own GetLocaleInfoA), the calendar functions (k95_kernel32.c) and SHLWAPI's decimal separator (k95_shlwapi.c)
 *  call 95's own GetLocaleInfoA, and KernelEx's GetLocaleInfoW (Kernel32/unikernel32.c) converts only after an
 *  answer. The measured 98 SE ran with system and user locale 0409.
 *  French Monaco 180C: valid (supported and installed) with the same answers in every fresh-boot run of the current
 *  probe (s98b, the range runs r01 of s98e and s98f, s98f's main run - main process, child and range process each);
 *  only the very first run (s98, round-1 probe, whose heap was full from 040D on: no node, and 98 SE's Nls\Locale has
 *  no 180C name for the registry fallback) refused it - its table rows now come from s98r + s98f. Its date,
 *  time, number and currency lines equal French 040C's on 98 SE, which is its donor here. Not listed by
 *  EnumSystemLocalesA on 98 SE (either list), so not here either.
 *  Finnish 040B / Icelandic 040F: the 0 measured on 98 SE is its full heap (above), not a rule; no longer copied.
 *  Parity round 13: k95loctab.h also takes 98 SE's values of the locales its main logs answered nothing for (its
 *  heap was full) from the fresh-boot runs s98n/s98r10, in which the heap probe had made their nodes first:
 *  Macedonian 042F in full (109 LCTYPEs - the heap log's 'Macedonian'), and the new LCTYPEs and changed values of
 *  Dutch, Norwegian, Polish, Russian, Swedish, Turkish and Serbian Cyrillic (95's values of these from u95n, KernelEx
 *  off). A host model (95's logged answers + the table) gives every GetLocaleInfoA line of s98n, s98r and s98f.
 *  'heap after-all 0418 / 041B' (98 SE 1, 95 0): IsValidLocale's registry fallback (no heap room for the node) on
 *  each system's own registry - 98 SE's Nls\Locale names Romanian and Slovak, 95's leaves both empty; 0411 0412 0401
 *  (empty on both) are 0 on both and 0810 0C0C 0416 0421 042D 0436 (named on both) 1 on both. KernelEx keeps 95's
 *  answer there, as 98 SE with this registry gives.
 *  The W functions MSLU serves (date, time, number, currency, EnumSystemLocalesW) keep 95's data.
 *  Windows 98/ME: none of this (Windows 95 tables only).
 */

#include "k95.h"
#include "k95loctab.h"
#include <string.h>

#ifndef LOCALE_RETURN_NUMBER
#define LOCALE_RETURN_NUMBER 0x20000000
#endif
#ifndef LOCALE_USE_CP_ACP
#define LOCALE_USE_CP_ACP 0x40000000
#endif
#define K95LOC_FONTSIG 0x58
#define K95LOC_NEGNUMBER 0x1010
#define K95LOC_TIMEFORMAT 0x1003

int WINAPI MultiByteToWideChar_new(UINT, DWORD, LPCSTR, int, LPWSTR, int);   /* Kernel32/widecharconv.c */
int WINAPI WideCharToMultiByte_new(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL);

/* the locale of the same language (and code page) Windows 95 has, for the locales only 98 SE has: its day and
 * month names, font signature and number formatting stand in where k95loctab.h has none. Serbian Cyrillic 0C1A is
 * not one of them (parity round 13): 95's LOCALE.NLS has it - native 95 answered all 100 of its LCTYPEs and the
 * same date, number and currency lines as 98 SE (u95n k98loc_off, heap first 0C1A: sup 1 inst 1) - so its data
 * stays 95's own (Russian names and numbers had given '29 <Feb. in Russian> 2000 g.' and '-1 234 568r.' where both
 * systems give '<Tuesday> 29, <Feb.> 2000' and '(Din.1.234.567,89)') */
static WORD donor(WORD id)
{
	switch (id)
	{
	case 0x1404: return 0x0404;
	case 0x3009: case 0x3409: return 0x0409;
	case 0x042f: return 0x0419;
	case 0x180c: return 0x040c;
	}
	return id;
}

/* for IsValidLocale(LCID_INSTALLED) of the locales 98 added: the locale whose code page decides it (0C1A: Russian,
 * code page 1251 as Serbian Cyrillic; 95's registry has no Nls\Locale name for 0C1A, so 95's own answer would be
 * 0 once its heap is full, while 98 SE's has one) */
static WORD inst_donor(WORD id)
{
	return id == 0x0c1a ? 0x0419 : donor(id);
}

static BOOL in_list(const unsigned short* l, int n, WORD id)
{
	int i;
	for (i = 0 ; i < n ; i++)
		if (l[i] == id)
			return TRUE;
	return FALSE;
}

static void nls_touch(LCID Locale);

static BOOL is_added(WORD id)
{
	return in_list(k95loc_added, K95LOC_NADDED, id);
}

/* the locales 98 SE does not know (IsValidLocale 0 for both flags, in neither EnumSystemLocalesA list). Korean
 * Johab 0812 (parity round 12): 98 SE refused it in every run (s98 ... s98m: no "valid 0812" line in any k98loc log),
 * while 95's own IsValidLocale(0x0812, LCID_SUPPORTED) answered 1 in some boots and 0 in others (u95m and p95: 1,
 * KernelEx on and off alike; u95l and earlier: 0) - 98's constant answer for the programs KernelEx runs; neither
 * system lists it, and 95 answers no GetLocaleInfoA value for it either. */
static BOOL is_removed(WORD id)
{
	return id == 0x0812 || in_list(k95loc_removed, K95LOC_NREMOVED, id);
}

/* a locale 95's LOCALE.NLS has and 98 SE's has not (Korean Johab 0812; 98's Nls\Locale has no name for it either):
 * 98 SE refuses it in any state, and GetLocaleInfoA and the format functions answer it 0 with
 * ERROR_INVALID_PARAMETER, as for any LCID it does not know */
static BOOL unknown98(WORD id)
{
	return id == 0x0812;
}

static int unknown_answer(LCID Locale)
{
	nls_touch(Locale);
	SetLastError(ERROR_INVALID_PARAMETER);
	return 0;
}

/* index of (id, type) in k95loc_vals, or -1 */
static int val_find(WORD id, DWORD type)
{
	int lo = 0, hi = K95LOC_NVALS - 1;
	DWORD key = ((DWORD) id << 16) | type;
	if (type > 0xffff)
		return -1;
	while (lo <= hi)
	{
		int mid = (lo + hi) / 2;
		DWORD k = ((DWORD) k95loc_vals[mid].lcid << 16) | k95loc_vals[mid].type;
		if (k == key)
			return mid;
		if (k < key)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return -1;
}

/* LOCALE_SYSTEM_DEFAULT / LOCALE_USER_DEFAULT as the LCID they stand for; 0 for an LCID with a sort id (95's) */
static WORD loc_id(LCID lc)
{
	if (lc == LOCALE_SYSTEM_DEFAULT)
		lc = GetSystemDefaultLCID();
	else if (lc == LOCALE_USER_DEFAULT)
		lc = GetUserDefaultLCID();
	return HIWORD(lc) ? 0 : LOWORD(lc);
}

/* does the locale use any of KernelEx's values of these types? (otherwise 95 formats; for a locale only 98 has, with
 * the same-language locale, which gives 98's answers for Chinese Macau 1404) */
static BOOL uses(WORD id, const WORD* types, int n)
{
	int i;
	if (!id)
		return FALSE;
	for (i = 0 ; i < n ; i++)
		if (val_find(id, types[i]) >= 0)
			return TRUE;
	return FALSE;
}

/* the user changed this value of the user's locale (95 answers it from the registry): 95's answer stands */
static BOOL user_changed(WORD id, DWORD type)
{
	char a[128], b[128];
	int ra, rb;
	if (id != LOWORD(GetUserDefaultLCID()) || is_added(id))
		return FALSE;
	ra = GetLocaleInfoA(id, type, a, sizeof(a));
	rb = GetLocaleInfoA(id, type | LOCALE_NOUSEROVERRIDE, b, sizeof(b));
	return ra && (ra != rb || memcmp(a, b, ra));
}

static UINT ansi_cp(WORD id);

/* Windows 95's GetLocaleInfoA for this locale, its answer thrown away and the last error kept: KERNEL32 makes the
 * locale's node in its system-wide NLS heap (16 KB, never shrinks) as it would for this call without KernelEx, so
 * answering from the table does not leave room in that heap a native program would not have had (see the top) */
static void nls_touch(LCID Locale)
{
	char b[16];
	DWORD e = GetLastError();
	GetLocaleInfoA(Locale, LOCALE_ILANGUAGE | LOCALE_NOUSEROVERRIDE, b, sizeof(b));
	SetLastError(e);
}

K95API("KERNEL32", int, GetLocaleInfoA, 16, (LCID Locale, LCTYPE LCType, LPSTR lpLCData, int cchData))
{
	WORD id = loc_id(Locale);
	DWORD type = LCType & ~(LOCALE_NOUSEROVERRIDE | LOCALE_USE_CP_ACP | LOCALE_RETURN_NUMBER);
	const k95loc_val* v;
	char conv[256];
	const char* s;
	int i, n, len;
	if (!id)
		return GetLocaleInfoA(Locale, LCType, lpLCData, cchData);
	if (unknown98(id))
		return unknown_answer(Locale);
	if (type == K95LOC_FONTSIG && (LCType & LOCALE_RETURN_NUMBER))
		return GetLocaleInfoA(Locale, LCType, lpLCData, cchData);   /* binary: not a number, 95 answers */
	i = val_find(id, type);
	if (i < 0 && is_added(id) && type == K95LOC_FONTSIG)
		return GetLocaleInfoA(donor(id), LCType, lpLCData, cchData);
	if (i < 0 || (!(LCType & LOCALE_NOUSEROVERRIDE) && user_changed(id, type)))
		return GetLocaleInfoA(Locale, LCType, lpLCData, cchData);
	nls_touch(Locale);
	v = &k95loc_vals[i];
	if (cchData > 0 && lpLCData && IsBadWritePtr(lpLCData, cchData))
		return GetLocaleInfoA(Locale, LCType, lpLCData, cchData);   /* 95's answer for a bad buffer, no fault here */
	if (cchData < 0 || (cchData && !lpLCData))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if (LCType & LOCALE_RETURN_NUMBER)
	{
		/* only where 95 gives a number for this LCTYPE (its own locale of that language decides) */
		DWORD num = 0, tmp;
		int r = GetLocaleInfoA(donor(id), LCType, (LPSTR) &tmp, sizeof(tmp));
		if (!r)
			return GetLocaleInfoA(Locale, LCType, lpLCData, cchData);
		for (s = v->s ; *s ; s++)
			if (type == LOCALE_ILANGUAGE || type == LOCALE_IDEFAULTLANGUAGE)
				num = num * 16 + (*s <= '9' ? *s - '0' : (*s | 0x20) - 'a' + 10);
			else
				num = num * 10 + (*s - '0');
		if (!cchData)
			return r;
		if (cchData < r)
		{
			SetLastError(ERROR_INSUFFICIENT_BUFFER);
			return 0;
		}
		memcpy(lpLCData, &num, sizeof(num) < (unsigned) r ? sizeof(num) : r);
		return r;
	}
	s = v->s;
	n = v->n;
	len = type == K95LOC_FONTSIG ? n : lstrlenA(s);    /* LOCALE_FONTSIGNATURE: n binary bytes, zeros included */
	if ((LCType & LOCALE_USE_CP_ACP) && type != K95LOC_FONTSIG && *s)
	{
		UINT cp = ansi_cp(id);
		WCHAR w[256];
		if (cp && cp != GetACP() && MultiByteToWideChar_new(cp, 0, s, -1, w, 256))
		{
			int c = WideCharToMultiByte_new(CP_ACP, 0, w, -1, conv, sizeof(conv), NULL, NULL);
			if (c)
			{
				n += c - 1 - len;
				s = conv;
				len = c - 1;
			}
		}
	}
	if (!cchData)
		return n;
	if (cchData < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	memcpy(lpLCData, s, len);
	memset(lpLCData + len, 0, n - len);
	return n;
}

static int get_val(WORD id, DWORD type, DWORD flags, char* buf, int size)
{
	buf[0] = 0;
	return k95_GetLocaleInfoA(id, type | (flags & LOCALE_NOUSEROVERRIDE), buf, size);
}

static UINT ansi_cp(WORD id)
{
	char b[16];
	UINT cp = 0;
	const char* p;
	if (!get_val(id, LOCALE_IDEFAULTANSICODEPAGE, LOCALE_NOUSEROVERRIDE, b, sizeof(b)))
		return 0;
	for (p = b ; *p >= '0' && *p <= '9' ; p++)
		cp = cp * 10 + (*p - '0');
	return cp;
}

static int get_int(WORD id, DWORD type, DWORD flags)
{
	char b[16];
	const char* p;
	int r = 0;
	get_val(id, type, flags, b, sizeof(b));
	for (p = b ; *p >= '0' && *p <= '9' ; p++)
		r = r * 10 + (*p - '0');
	return r;
}

/* the code page's table can be loaded: Nls\Codepage names a file for it and the system folder has that file */
static BOOL cp_installed(UINT cp)
{
	char name[16], file[MAX_PATH], path[2 * MAX_PATH];
	DWORD type = 0, cb = sizeof(file) - 1;
	HKEY k;
	LONG r;
	UINT n;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\Nls\\Codepage", 0, KEY_READ, &k)
			!= ERROR_SUCCESS)
		return FALSE;
	wsprintfA(name, "%u", cp);
	r = RegQueryValueExA(k, name, NULL, &type, (BYTE*) file, &cb);
	RegCloseKey(k);
	if (r != ERROR_SUCCESS || type != REG_SZ || !cb)
		return FALSE;
	file[cb < sizeof(file) ? cb : sizeof(file) - 1] = 0;
	if (!file[0])
		return FALSE;
	n = GetSystemDirectoryA(path, MAX_PATH);
	if (!n || n >= MAX_PATH)
		return FALSE;
	if (path[n - 1] != '\\')
		path[n++] = '\\';
	lstrcpynA(path + n, file, sizeof(path) - n);
	return GetFileAttributesA(path) != (DWORD) -1;
}

/* LCID_INSTALLED: Windows 95's and 98 SE's KERNEL32 answer it alike - TRUE once the locale's node, its code page
 * table and (for a locale with sort exceptions) its 1 KB sort table are in the system-wide NLS heap; when even the
 * node does not fit, from the Nls\Locale / AddLocales registry names. 95's heap is 16 KB, 98 SE's 32 KB, so 95 runs
 * out about twice as early. 95's own function is always called first (the heap fills as it would natively); where
 * it says no while GetLocaleInfoA gives the locale's ANSI code page, the only thing missing is heap room or the
 * code page, and 98 SE with room answers by the code page (see the top). */
K95API("KERNEL32", BOOL, IsValidLocale, 8, (LCID Locale, DWORD dwFlags))
{
	BOOL r = IsValidLocale(Locale, dwFlags);
	if (!HIWORD(Locale) && (dwFlags == LCID_SUPPORTED || dwFlags == LCID_INSTALLED))
	{
		WORD id = LOWORD(Locale);
		if (unknown98(id))
			return FALSE;
		if (is_added(id))
			return dwFlags == LCID_SUPPORTED || k95_IsValidLocale(inst_donor(id), LCID_INSTALLED);
		/* not for a language-neutral LCID (sublanguage 0, e.g. 0013, or language 0): 95's GetLocaleInfoA answers it
		 * with the language's default locale, but it is no locale - 98 SE and native 95 refuse it (no "valid 00xx"
		 * line in any k98loc log of either), while round 12's fallback had made 0002 ... 001F "inst 1" on 95 (u95n) */
		if (!r && dwFlags == LCID_INSTALLED && PRIMARYLANGID(id) && SUBLANGID(id))
		{
			DWORD e = GetLastError();
			UINT cp = ansi_cp(id);
			if (cp)
				r = cp_installed(cp);
			SetLastError(e);
		}
	}
	return r;
}

/* EnumSystemLocalesA: 95's list is collected first (under the process lock, no program code runs then) */
#define K95_ESL_MAX 512

static BOOL CALLBACK esl_collect(LPSTR s)
{
	k95_proc* p = k95_peek_proc();
	DWORD v = 0;
	if (!p || !p->esl_list || p->esl_n >= K95_ESL_MAX)
		return TRUE;
	for ( ; *s ; s++)
		v = v * 16 + (*s <= '9' ? *s - '0' : (*s | 0x20) - 'a' + 10);
	p->esl_list[p->esl_n++] = v;
	return TRUE;
}

K95API("KERNEL32", BOOL, EnumSystemLocalesA, 8, (LOCALE_ENUMPROCA lpLocaleEnumProc, DWORD dwFlags))
{
	k95_proc* p = k95_get_proc();
	DWORD* sys;
	DWORD* out;
	int n, m = 0, i, j;
	BOOL ok;
	char buf[12];
	if (!p || !lpLocaleEnumProc || (dwFlags != LCID_INSTALLED && dwFlags != LCID_SUPPORTED))
		return EnumSystemLocalesA(lpLocaleEnumProc, dwFlags);
	sys = (DWORD*) HeapAlloc(GetProcessHeap(), 0, (2 * K95_ESL_MAX + K95LOC_NORDER) * sizeof(DWORD));
	if (!sys)
		return EnumSystemLocalesA(lpLocaleEnumProc, dwFlags);
	out = sys + K95_ESL_MAX;
	EnterCriticalSection(&p->cs);
	p->esl_list = sys;
	p->esl_n = 0;
	ok = EnumSystemLocalesA(esl_collect, dwFlags);
	n = p->esl_n;
	p->esl_list = NULL;
	LeaveCriticalSection(&p->cs);
	if (!ok)
	{
		HeapFree(GetProcessHeap(), 0, sys);
		return FALSE;
	}
	/* 98 SE's order: its list, then whatever else this system lists */
	for (i = 0 ; i < K95LOC_NORDER ; i++)
	{
		WORD id = k95loc_order[i];
		BOOL has = FALSE;
		for (j = 0 ; j < n ; j++)
			if (sys[j] == id)
				has = TRUE;
		if ((has || (in_list(k95loc_enumadded, K95LOC_NENUMADDED, id) && k95_IsValidLocale(id, dwFlags)))
				&& !is_removed(id))
			out[m++] = id;
	}
	for (j = 0 ; j < n ; j++)
		if (!in_list(k95loc_order, K95LOC_NORDER, (WORD) sys[j]) && !is_removed((WORD) sys[j]) && m < K95_ESL_MAX)
			out[m++] = sys[j];
	for (i = 0 ; i < m ; i++)
	{
		wsprintfA(buf, "%08X", (unsigned) out[i]);
		if (!lpLocaleEnumProc(buf))
			break;
	}
	HeapFree(GetProcessHeap(), 0, sys);
	return TRUE;
}

/* the result string r (with its zero) into the caller's buffer, as the format functions answer */
static int put_result(const char* r, LPSTR dst, int cch)
{
	int n = lstrlenA(r) + 1;
	if (cch < 0 || (cch && !dst))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if (!cch)
		return n;
	if (cch < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	memcpy(dst, r, n);
	return n;
}

/* the digits of |value| as 95 formats them with these settings (0 and 95's error for a bad value) */
static int digits(WORD id, LPCSTR value, DWORD flags, BOOL money, char* out, int size, BOOL* neg)
{
	NUMBERFMTA f;
	char dec[8], th[8], grp[16];
	*neg = value && *value == '-';
	f.NumDigits = get_int(id, money ? LOCALE_ICURRDIGITS : LOCALE_IDIGITS, flags);
	f.LeadingZero = get_int(id, LOCALE_ILZERO, flags);
	get_val(id, money ? LOCALE_SMONGROUPING : LOCALE_SGROUPING, flags, grp, sizeof(grp));
	f.Grouping = grp[0] >= '0' && grp[0] <= '9' ? grp[0] - '0' : 0;   /* 9x: one group size, 0-9 */
	get_val(id, money ? LOCALE_SMONDECIMALSEP : LOCALE_SDECIMAL, flags, dec, sizeof(dec));
	get_val(id, money ? LOCALE_SMONTHOUSANDSEP : LOCALE_STHOUSAND, flags, th, sizeof(th));
	f.lpDecimalSep = dec;
	f.lpThousandSep = th;
	f.NegativeOrder = 1;
	return GetNumberFormatA(donor(id), 0, *neg ? value + 1 : value, &f, out, size);
}

/* pattern: '#' the number, '$' the currency symbol */
static void compose(const char* pat, const char* num, const char* sym, char* out, int size)
{
	int o = 0;
	for ( ; *pat && o < size - 1 ; pat++)
	{
		const char* ins = *pat == '#' ? num : *pat == '$' ? sym : NULL;
		if (!ins)
			out[o++] = *pat;
		else
			for ( ; *ins && o < size - 1 ; ins++)
				out[o++] = *ins;
	}
	out[o] = 0;
}

/* arguments KernelEx formats itself: readable value with at most one leading minus, writable output buffer; for
 * anything else Windows 95's own function answers (its error, as before) - a bad pointer must not fault here */
static BOOL own_args(LPCSTR value, LPSTR dst, int cch)
{
	if (!value || IsBadStringPtrA(value, 0x7fffffff) || (value[0] == '-' && value[1] == '-'))
		return FALSE;
	return cch <= 0 || (dst && !IsBadWritePtr(dst, cch));
}

static const WORD num_types[] = { LOCALE_SDECIMAL, LOCALE_STHOUSAND, LOCALE_SGROUPING, LOCALE_IDIGITS, LOCALE_ILZERO,
	K95LOC_NEGNUMBER };
static const WORD cur_types[] = { LOCALE_SCURRENCY, LOCALE_SMONDECIMALSEP, LOCALE_SMONTHOUSANDSEP, LOCALE_SMONGROUPING,
	LOCALE_ICURRDIGITS, LOCALE_ICURRENCY, LOCALE_INEGCURR, LOCALE_ILZERO };

K95API("KERNEL32", int, GetNumberFormatA, 24, (LCID Locale, DWORD dwFlags, LPCSTR lpValue, CONST NUMBERFMTA* lpFormat,
		LPSTR lpNumberStr, int cchNumber))
{
	static const char* const neg[5] = { "(#)", "-#", "- #", "#-", "# -" };
	WORD id = loc_id(Locale);
	char d[128], r[160];
	BOOL isneg;
	int o;
	if (!lpFormat && unknown98(id))
		return unknown_answer(Locale);
	if (lpFormat || (dwFlags & ~LOCALE_NOUSEROVERRIDE) || !uses(id, num_types, 6)
			|| !own_args(lpValue, lpNumberStr, cchNumber))
		return GetNumberFormatA(is_added(id) ? donor(id) : Locale, dwFlags, lpValue, lpFormat, lpNumberStr, cchNumber);
	if (!digits(id, lpValue, dwFlags, FALSE, d, sizeof(d), &isneg))
		return 0;
	o = get_int(id, K95LOC_NEGNUMBER, dwFlags);
	compose(isneg ? neg[o <= 4 ? o : 1] : "#", d, "", r, sizeof(r));
	return put_result(r, lpNumberStr, cchNumber);
}

K95API("KERNEL32", int, GetCurrencyFormatA, 24, (LCID Locale, DWORD dwFlags, LPCSTR lpValue,
		CONST CURRENCYFMTA* lpFormat, LPSTR lpCurrencyStr, int cchCurrency))
{
	static const char* const neg[16] = { "($#)", "-$#", "$-#", "$#-", "(#$)", "-#$", "#-$", "#$-", "-# $", "-$ #",
		"# $-", "$ #-", "$ -#", "#- $", "($ #)", "(# $)" };
	static const char* const pos[4] = { "$#", "#$", "$ #", "# $" };
	WORD id = loc_id(Locale);
	char d[128], sym[16], r[192];
	BOOL isneg;
	int o;
	if (!lpFormat && unknown98(id))
		return unknown_answer(Locale);
	if (lpFormat || (dwFlags & ~LOCALE_NOUSEROVERRIDE) || !uses(id, cur_types, 8)
			|| !own_args(lpValue, lpCurrencyStr, cchCurrency))
		return GetCurrencyFormatA(is_added(id) ? donor(id) : Locale, dwFlags, lpValue, lpFormat, lpCurrencyStr,
				cchCurrency);
	if (!digits(id, lpValue, dwFlags, TRUE, d, sizeof(d), &isneg))
		return 0;
	get_val(id, LOCALE_SCURRENCY, dwFlags, sym, sizeof(sym));
	o = get_int(id, isneg ? LOCALE_INEGCURR : LOCALE_ICURRENCY, dwFlags);
	compose(isneg ? neg[o & 15] : pos[o & 3], d, sym, r, sizeof(r));
	return put_result(r, lpCurrencyStr, cchCurrency);
}

static const WORD date_types[] = { LOCALE_SSHORTDATE, LOCALE_SLONGDATE };

/* is this day or month name put in here rather than by 95's GetDateFormatA? For a locale only 98 has, every name
 * (95 would put in the donor's: Russian, with its genitive month names, for Macedonian 042F, where 98 SE wrote
 * 'dddd, dd MMMM yyyy' as '<Tuesday>, 29 <February> 2000' with the nominative LOCALE_SMONTHNAME2 - s98n/s98r10
 * k98loc). For a locale 95 has, the day names and abbreviated month names k95loctab.h holds 98's own of (Bulgarian
 * 0402 Thursday, Polish 0415 abbreviations); its full month names (MMMM) stay 95's: 95 and 98 SE both write the
 * genitive there after a day ('29 lutego 2000' for Polish 0415, Greek 0408 alike, while LOCALE_SMONTHNAME2 is
 * 'luty'), which GetLocaleInfoA does not give - Greek's May (0408 3Ch, the one full month name 98 changed) was never
 * measured in a date and stays 95's */
static BOOL own_name(WORD id, DWORD type)
{
	if (is_added(id))
		return TRUE;
	return (type < LOCALE_SMONTHNAME1 || type > LOCALE_SMONTHNAME12) && val_find(id, type) >= 0;
}

static BOOL has_names(WORD id)
{
	DWORD t;
	if (!id)
		return FALSE;
	for (t = LOCALE_SDAYNAME1 ; t <= LOCALE_SABBREVMONTHNAME12 ; t++)
		if (own_name(id, t) && val_find(id, t) >= 0)
			return TRUE;
	return FALSE;
}

static BOOL same_str(const char* a, const char* b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

/* the weekday 95 gives this date (0 = LOCALE_SDAYNAME1): its own "dddd" found among its own day names, so the day
 * is the one 95 (and 98 SE, the same code) picks; -2 when 95 refuses the date or flags (its error stays), -1 when
 * the name is not found */
static int weekday95(LCID base, DWORD flags, const SYSTEMTIME* t)
{
	char d[96], n[96];
	int i;
	if (!GetDateFormatA(base, flags, t, "dddd", d, sizeof(d)))
		return -2;
	for (i = 0 ; i < 7 ; i++)
		if (GetLocaleInfoA(base, (LOCALE_SDAYNAME1 + i) | LOCALE_NOUSEROVERRIDE, n, sizeof(n)) && same_str(d, n))
			return i;
	return -1;
}

/* a letter: a picture element for 95's GetDateFormatA (d M y g) or one it may treat as such - never moved into quotes */
static BOOL date_letter(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* the literal text a part of a date format stands for: a quote starts or ends a quoted part, two quotes are one */
static int lit_text(const char* f, int a, int b, char* out, int o, int size)
{
	for ( ; a < b ; a++)
	{
		if (f[a] == '\'' && !(a + 1 < b && f[a + 1] == '\''))
			continue;
		if (o >= size - 1)
			return -1;
		out[o++] = f[a];
		if (f[a] == '\'')
			a++;
	}
	return o;
}

#define K95_DITEMS 64

/* the date in format f with this locale's names: ddd/dddd/MMM/MMMM (outside quotes) whose name own_name() puts in
 * become literal text, the names GetLocaleInfoA gives (98's from k95loctab.h). Every letter stays where it is, so
 * 95's GetDateFormatA (base: the locale itself, or its donor) still formats the format whole - its day numbers,
 * years and genitive month names see the same pictures; only the literal text around a name is joined with it into
 * one quoted part (two quoted parts side by side would read as one quote). -1 when 95 should answer the whole call;
 * 0 when 95 refuses the date or flags (its error). */
static int date_named(WORD id, LCID base, DWORD flags, const SYSTEMTIME* t, const char* f, LPSTR dst, int cch)
{
	struct { short a, b; DWORD type; } it[K95_DITEMS];   /* type: 0 letters, 1 literal text, else the name's LCTYPE */
	char out[384], name[96];
	int wd, n = 0, i, j, o = 0, len;
	SYSTEMTIME now;
	len = lstrlenA(f);
	if (len > 255)
		return -1;
	if (!t)
	{
		GetLocalTime(&now);
		t = &now;
	}
	wd = weekday95(base, flags, t);
	if (wd == -2)
		return 0;
	if (wd < 0 || t->wMonth < 1 || t->wMonth > 12)
		return -1;
	for (i = 0 ; i < len ; )
	{
		if (n >= K95_DITEMS)
			return -1;
		it[n].a = (short) i;
		if (date_letter(f[i]))
		{
			char c = f[i];
			int run;
			for (run = 1 ; f[i + run] == c ; run++)
				;
			it[n].type = 0;
			if ((run == 3 || run == 4) && c == 'd')
				it[n].type = (run == 4 ? LOCALE_SDAYNAME1 : LOCALE_SABBREVDAYNAME1) + wd;
			else if ((run == 3 || run == 4) && c == 'M')
				it[n].type = (run == 4 ? LOCALE_SMONTHNAME1 : LOCALE_SABBREVMONTHNAME1) + t->wMonth - 1;
			if (it[n].type && !own_name(id, it[n].type))
				it[n].type = 0;
			i += run;
		}
		else
		{
			BOOL quoted = FALSE;
			while (i < len && (quoted || !date_letter(f[i])))
			{
				if (f[i] == '\'')
				{
					if (f[i + 1] == '\'')
					{
						i += 2;
						continue;
					}
					quoted = !quoted;
				}
				i++;
			}
			it[n].type = 1;
		}
		it[n++].b = (short) i;
	}
	for (i = 0 ; i < n ; i = j)
	{
		BOOL any = FALSE;
		for (j = i ; j < n && it[j].type ; j++)
			if (it[j].type != 1)
				any = TRUE;
		if (j == i || !any)
		{
			/* letters, or literal text with no name next to it: as the format has it */
			if (j == i)
				j++;
			if (o + it[j - 1].b - it[i].a >= (int) sizeof(out))
				return -1;
			memcpy(out + o, f + it[i].a, it[j - 1].b - it[i].a);
			o += it[j - 1].b - it[i].a;
			continue;
		}
		{
			char text[256];
			int tl = 0, k;
			const char* m;
			for (k = i ; k < j ; k++)
			{
				if (it[k].type == 1)
					tl = lit_text(f, it[k].a, it[k].b, text, tl, sizeof(text));
				else if (!get_val(id, it[k].type, flags, name, sizeof(name)) || !name[0]
						|| tl + lstrlenA(name) >= (int) sizeof(text))
					return -1;
				else
				{
					lstrcpyA(text + tl, name);
					tl += lstrlenA(name);
				}
				if (tl < 0)
					return -1;
			}
			text[tl] = 0;
			if (o + 2 * tl + 3 >= (int) sizeof(out))
				return -1;
			out[o++] = '\'';
			for (m = text ; *m ; m++)
			{
				if (*m == '\'')
					out[o++] = '\'';
				out[o++] = *m;
			}
			out[o++] = '\'';
		}
	}
	out[o] = 0;
	return GetDateFormatA(base, flags, t, out, dst, cch);
}

K95API("KERNEL32", int, GetDateFormatA, 24, (LCID Locale, DWORD dwFlags, CONST SYSTEMTIME* lpDate, LPCSTR lpFormat,
		LPSTR lpDateStr, int cchDate))
{
	WORD id = loc_id(Locale);
	LCID base = is_added(id) ? donor(id) : Locale;
	char fmt[128];
	DWORD kind = dwFlags & ~LOCALE_NOUSEROVERRIDE;
	BOOL names = has_names(id);
	int r;
	if (!lpFormat && unknown98(id))
		return unknown_answer(Locale);
	/* the names path reads the date and the format itself: only for arguments that cannot fault here, and not for a
	 * negative cchDate (its own call to 95 with the date first could set another last error than 95's answer to the
	 * whole call; 95 answers any of these) */
	if (names && (cchDate < 0 || (lpDate && IsBadReadPtr(lpDate, sizeof(SYSTEMTIME)))
			|| (lpFormat && IsBadStringPtrA(lpFormat, 0x7fffffff))
			|| (cchDate > 0 && (!lpDateStr || IsBadWritePtr(lpDateStr, cchDate)))))
		names = FALSE;
	if (lpFormat)
	{
		if (names && !kind && (r = date_named(id, base, dwFlags, lpDate, lpFormat, lpDateStr, cchDate)) >= 0)
			return r;
		return GetDateFormatA(base, dwFlags, lpDate, lpFormat, lpDateStr, cchDate);
	}
	if ((kind != 0 && kind != DATE_SHORTDATE && kind != DATE_LONGDATE) || (!uses(id, date_types, 2) && !names))
		return GetDateFormatA(base, dwFlags, lpDate, lpFormat, lpDateStr, cchDate);
	if (!get_val(id, kind == DATE_LONGDATE ? LOCALE_SLONGDATE : LOCALE_SSHORTDATE, dwFlags, fmt, sizeof(fmt)))
		return GetDateFormatA(donor(id), dwFlags, lpDate, NULL, lpDateStr, cchDate);
	if (names && (r = date_named(id, donor(id), 0, lpDate, fmt, lpDateStr, cchDate)) >= 0)
		return r;
	return GetDateFormatA(donor(id), 0, lpDate, fmt, lpDateStr, cchDate);
}

static const WORD time_types[] = { K95LOC_TIMEFORMAT, LOCALE_S1159, LOCALE_S2359 };

K95API("KERNEL32", int, GetTimeFormatA, 24, (LCID Locale, DWORD dwFlags, CONST SYSTEMTIME* lpTime, LPCSTR lpFormat,
		LPSTR lpTimeStr, int cchTime))
{
	WORD id = loc_id(Locale);
	char fmt[128], out[256], mark[32];
	SYSTEMTIME now;
	const char* f;
	BOOL quoted = FALSE;
	int o = 0;
	if (!lpFormat && unknown98(id))
		return unknown_answer(Locale);
	if (!uses(id, time_types, 3) || (lpFormat && (dwFlags & TIME_NOTIMEMARKER))
			|| (lpTime && IsBadReadPtr(lpTime, sizeof(SYSTEMTIME))) || (lpFormat && IsBadStringPtrA(lpFormat, 0x7fffffff)))
		return GetTimeFormatA(is_added(id) ? donor(id) : Locale, dwFlags, lpTime, lpFormat, lpTimeStr, cchTime);
	if (!lpTime)
	{
		GetLocalTime(&now);
		lpTime = &now;
	}
	if (!lpFormat && !get_val(id, K95LOC_TIMEFORMAT, dwFlags, fmt, sizeof(fmt)))
		return GetTimeFormatA(donor(id), dwFlags, lpTime, NULL, lpTimeStr, cchTime);
	f = lpFormat ? lpFormat : fmt;
	/* 98's AM/PM designator as a quoted literal in place of t / tt (95 would put in its own) */
	get_val(id, lpTime->wHour < 12 ? LOCALE_S1159 : LOCALE_S2359, dwFlags, mark, sizeof(mark));
	for ( ; *f && o < (int) sizeof(out) - 72 ; f++)
	{
		if (*f == '\'')
			quoted = !quoted;
		if (quoted || *f != 't' || (dwFlags & TIME_NOTIMEMARKER))
		{
			out[o++] = *f;
			continue;
		}
		{
			BOOL one = f[1] != 't';
			const char* m;
			while (f[1] == 't')
				f++;
			if (!mark[0])
				continue;
			out[o++] = '\'';
			for (m = mark ; *m && (!one || m == mark) ; m++)
			{
				if (*m == '\'')
					out[o++] = '\'';
				out[o++] = *m;
			}
			out[o++] = '\'';
		}
	}
	out[o] = 0;
	return GetTimeFormatA(donor(id), dwFlags & ~LOCALE_NOUSEROVERRIDE, lpTime, out, lpTimeStr, cchTime);
}
