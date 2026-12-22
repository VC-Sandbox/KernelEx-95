/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  KERNEL32 functions Windows 98 added, for programs on Windows 95 (see k95.h).
 *
 *  Calendars: Windows 95 has GetLocaleInfoA, EnumCalendarInfoA and EnumDateFormatsA, but not the calendar
 *  functions Windows 98 added. They behave as measured on Windows 98 SE (verify/k98api.c):
 *  - GetCalendarInfoA answers only CAL_ITWODIGITYEARMAX (as a string or with CAL_RETURN_NUMBER); every other
 *    CALTYPE fails with ERROR_INVALID_FLAGS, as on 98. SetCalendarInfoA sets only that value. It lives in the same
 *    registry value as on 98 (HKCU\Control Panel\International\Calendars\TwoDigitYearMax), default 2029.
 *  - EnumCalendarInfoExA and EnumDateFormatsExA work like 98's: the Gregorian calendar (and the US English one)
 *    with 95's locale data. DATE_YEARMONTH: 95 has no LOCALE_SYEARMONTH, so the format is the long date without
 *    its day parts - which gives 98's values ("MMMM, yyyy" for 0409, "MMMM yyyy" for 0407 and 040c).
 */

#include "k95.h"
#include "../../../vxd/ww95_ioctl.h"
#include "kexseh.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CAL_RETURN_NUMBER
#define CAL_RETURN_NUMBER 0x20000000
#endif
#ifndef CAL_SYEARMONTH
#define CAL_SYEARMONTH 0x2f
#endif
#ifndef CAL_ITWODIGITYEARMAX
#define CAL_ITWODIGITYEARMAX 0x30
#endif
#ifndef DATE_YEARMONTH
#define DATE_YEARMONTH 8
#endif
#define LOCALE_SYEARMONTH_98 0x1006

static const char tdym_key[] = "Control Panel\\International\\Calendars\\TwoDigitYearMax";

static BOOL calendar_known(LCID lcid, CALID cal)
{
	return cal == CAL_GREGORIAN || cal == CAL_GREGORIAN_US;
	(void) lcid;
}

static DWORD two_digit_year_max(CALID cal)
{
	char v[16], name[16];
	DWORD sz = sizeof(v), type;
	HKEY k;
	DWORD r = 2029;
	sprintf(name, "%u", (unsigned) cal);
	if (RegOpenKeyExA(HKEY_CURRENT_USER, tdym_key, 0, KEY_READ, &k) == ERROR_SUCCESS)
	{
		if (RegQueryValueExA(k, name, NULL, &type, (BYTE*) v, &sz) == ERROR_SUCCESS && type == REG_SZ)
		{
			v[sizeof(v) - 1] = 0;
			if (atoi(v) >= 99)
				r = atoi(v);
		}
		RegCloseKey(k);
	}
	return r;
}

/* year-month format: Windows 95 has no LOCALE_SYEARMONTH - the long date without its day parts (d, dd, ddd,
 * dddd, each with the separator before it, or after it when it comes first): "dddd, MMMM dd, yyyy" -> "MMMM, yyyy",
 * "dddd, d. MMMM yyyy" -> "MMMM yyyy", the values Windows 98 has for these locales */
static void year_month_format(LCID lcid, char* out, int size)
{
	char ld[80], res[80];
	int i = 0, o = 0;
	if (GetLocaleInfoA(lcid, LOCALE_SYEARMONTH_98, out, size) > 0)
		return;
	if (GetLocaleInfoA(lcid, LOCALE_SLONGDATE, ld, sizeof(ld)) <= 0)
	{
		lstrcpynA(out, "MMMM yyyy", size);
		return;
	}
	while (ld[i])
	{
		if (ld[i] == 'd')
		{
			while (ld[i] == 'd')
				i++;
			if (o == 0)
			{
				/* first part: drop the separator after it */
				while (ld[i] && ld[i] != '\'' && !IsCharAlphaA(ld[i]))
					i++;
			}
			else
			{
				/* drop the separator before it */
				while (o > 0 && res[o - 1] != '\'' && !IsCharAlphaA(res[o - 1]))
					o--;
			}
			continue;
		}
		if (ld[i] == '\'')
		{
			/* a quoted literal is kept as it is */
			res[o++] = ld[i++];
			while (ld[i] && ld[i] != '\'' && o < (int) sizeof(res) - 2)
				res[o++] = ld[i++];
			if (ld[i])
				res[o++] = ld[i++];
			continue;
		}
		if (o < (int) sizeof(res) - 1)
			res[o++] = ld[i];
		i++;
	}
	while (o > 0 && res[o - 1] == ' ')
		o--;
	res[o] = 0;
	lstrcpynA(out, o ? res : "MMMM yyyy", size);
}

/* the LOCALE_* constant that holds a CAL_* string value, 0 if there is none */
static LCTYPE cal_to_lctype(CALTYPE t)
{
	if (t >= CAL_SDAYNAME1 && t <= CAL_SDAYNAME7)
		return LOCALE_SDAYNAME1 + (t - CAL_SDAYNAME1);
	if (t >= CAL_SABBREVDAYNAME1 && t <= CAL_SABBREVDAYNAME7)
		return LOCALE_SABBREVDAYNAME1 + (t - CAL_SABBREVDAYNAME1);
	if (t >= CAL_SMONTHNAME1 && t <= CAL_SMONTHNAME12)
		return LOCALE_SMONTHNAME1 + (t - CAL_SMONTHNAME1);
	if (t >= CAL_SABBREVMONTHNAME1 && t <= CAL_SABBREVMONTHNAME12)
		return LOCALE_SABBREVMONTHNAME1 + (t - CAL_SABBREVMONTHNAME1);
	if (t == CAL_SSHORTDATE)
		return LOCALE_SSHORTDATE;
	if (t == CAL_SLONGDATE)
		return LOCALE_SLONGDATE;
	return 0;
}

static int put_string(const char* s, LPSTR buf, int cch)
{
	int n = lstrlenA(s) + 1;
	if (!cch)
		return n;
	if (!buf || cch < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	memcpy(buf, s, n);
	return n;
}

/* every CALTYPE from 95's locale data - used by EnumCalendarInfoExA */
static int cal_info(LCID Locale, CALID Calendar, CALTYPE CalType, LPSTR lpCalData, int cchData, LPDWORD lpValue)
{
	CALTYPE t = CalType & 0xffff;
	DWORD flags = CalType & ~(CAL_RETURN_NUMBER | 0xffff);
	char s[128];
	LCTYPE lt;

	if (!calendar_known(Locale, Calendar) || cchData < 0 || (CalType & CAL_RETURN_NUMBER) && cchData && !lpValue)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if (Calendar == CAL_GREGORIAN_US)
		Locale = MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT);
	if (CalType & CAL_RETURN_NUMBER)
	{
		DWORD v;
		if (t == CAL_ICALINTVALUE)
			v = Calendar;
		else if (t == CAL_ITWODIGITYEARMAX)
			v = two_digit_year_max(Calendar);
		else
		{
			SetLastError(ERROR_INVALID_FLAGS);
			return 0;
		}
		if (lpValue)
			*lpValue = v;
		return sizeof(DWORD);
	}
	switch (t)
	{
	case CAL_ICALINTVALUE:
		sprintf(s, "%u", (unsigned) Calendar);
		return put_string(s, lpCalData, cchData);
	case CAL_ITWODIGITYEARMAX:
		sprintf(s, "%u", (unsigned) two_digit_year_max(Calendar));
		return put_string(s, lpCalData, cchData);
	case CAL_SCALNAME:
		return put_string(Calendar == CAL_GREGORIAN_US ? "Gregorian Calendar (U.S. English)" : "Gregorian Calendar",
				lpCalData, cchData);
	case CAL_IYEAROFFSETRANGE:
	case CAL_SERASTRING:
		return put_string("", lpCalData, cchData);       /* the Gregorian calendar has no eras */
	case CAL_SMONTHNAME13:
	case CAL_SABBREVMONTHNAME13:
		return put_string("", lpCalData, cchData);       /* 12-month calendar */
	case CAL_SYEARMONTH:
		year_month_format(Locale, s, sizeof(s));
		return put_string(s, lpCalData, cchData);
	}
	lt = cal_to_lctype(t);
	if (!lt)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return 0;
	}
	return GetLocaleInfoA(Locale, lt | (flags & LOCALE_NOUSEROVERRIDE), lpCalData, cchData);
}

K95API("KERNEL32", int, GetCalendarInfoA, 24,
		(LCID Locale, CALID Calendar, CALTYPE CalType, LPSTR lpCalData, int cchData, LPDWORD lpValue))
{
	/* as on Windows 98: only the two-digit-year limit */
	if ((CalType & 0xffff) != CAL_ITWODIGITYEARMAX)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return 0;
	}
	return cal_info(Locale, Calendar, CalType, lpCalData, cchData, lpValue);
}

K95API("KERNEL32", BOOL, SetCalendarInfoA, 16, (LCID Locale, CALID Calendar, CALTYPE CalType, LPCSTR lpCalData))
{
	char name[16];
	HKEY k;
	LONG r;
	int y;
	/* as on Windows 98: only the two-digit-year limit can be set */
	if (!calendar_known(Locale, Calendar) || !lpCalData)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if ((CalType & 0xffff) != CAL_ITWODIGITYEARMAX)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return FALSE;
	}
	y = atoi(lpCalData);
	if (y < 99 || y > 9999)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	sprintf(name, "%u", (unsigned) Calendar);
	if (RegCreateKeyExA(HKEY_CURRENT_USER, tdym_key, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS)
		return FALSE;
	r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) lpCalData, lstrlenA(lpCalData) + 1);
	RegCloseKey(k);
	if (r != ERROR_SUCCESS)
	{
		SetLastError(r);
		return FALSE;
	}
	return TRUE;
}

/* the calendars a locale offers that we can describe: its own (if Gregorian) and its optional Gregorian ones */
static int locale_calendars(LCID lcid, CALID* out)
{
	char s[64];
	int n = 0;
	char* p;
	if (GetLocaleInfoA(lcid, LOCALE_IOPTIONALCALENDAR, s, sizeof(s)) <= 0)
		lstrcpyA(s, "1");
	/* 95 returns the optional calendars as a list of numbers (one or more, NUL- or space-separated) */
	for (p = s ; *p ; )
	{
		CALID c = (CALID) atoi(p);
		int i, dup = 0;
		for (i = 0 ; i < n ; i++)
			dup |= out[i] == c;
		if (!dup && calendar_known(lcid, c) && n < 8)
			out[n++] = c;
		while (*p >= '0' && *p <= '9')
			p++;
		while (*p && (*p < '0' || *p > '9'))
			p++;
	}
	if (!n)
		out[n++] = CAL_GREGORIAN;
	return n;
}

K95API("KERNEL32", BOOL, EnumCalendarInfoExA, 16,
		(CALINFO_ENUMPROCEXA lpCalInfoEnumProcEx, LCID Locale, CALID Calendar, CALTYPE CalType))
{
	CALID cals[8];
	int n, i;
	if (!lpCalInfoEnumProcEx)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (Calendar == ENUM_ALL_CALENDARS)
		n = locale_calendars(Locale, cals);
	else if (calendar_known(Locale, Calendar))
	{
		cals[0] = Calendar;
		n = 1;
	}
	else
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	for (i = 0 ; i < n ; i++)
	{
		char s[256];
		if (cal_info(Locale, cals[i], CalType & ~CAL_RETURN_NUMBER, s, sizeof(s), NULL) <= 0)
		{
			if (GetLastError() == ERROR_INVALID_FLAGS)
				return FALSE;
			continue;
		}
		if (!lpCalInfoEnumProcEx(s, cals[i]))
			break;
	}
	return TRUE;
}

/* EnumDateFormatsExA on top of 95's EnumDateFormatsA: the callback gets the locale's calendar id too.
 * EnumDateFormatsA has no context argument, so one enumeration runs at a time in a process (k95.h) */
static BOOL CALLBACK edf_thunk(LPSTR fmt)
{
	k95_proc* p = k95_get_proc();
	return ((DATEFMT_ENUMPROCEXA) p->edf_proc)(fmt, p->edf_cal);
}

K95API("KERNEL32", BOOL, EnumDateFormatsExA, 12, (DATEFMT_ENUMPROCEXA lpDateFmtEnumProcEx, LCID Locale, DWORD dwFlags))
{
	char s[16];
	CALID cal;
	BOOL r;
	k95_proc* p;
	if (!lpDateFmtEnumProcEx)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	cal = GetLocaleInfoA(Locale, LOCALE_ICALENDARTYPE, s, sizeof(s)) > 0 ? atoi(s) : CAL_GREGORIAN;
	if (dwFlags & DATE_YEARMONTH)
	{
		char fmt[80];
		if (dwFlags & ~(DATE_YEARMONTH | LOCALE_USE_CP_ACP))
		{
			SetLastError(ERROR_INVALID_FLAGS);
			return FALSE;
		}
		year_month_format(Locale, fmt, sizeof(fmt));
		lpDateFmtEnumProcEx(fmt, cal);
		return TRUE;
	}
	if (!(p = k95_get_proc()))
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	EnterCriticalSection(&p->cs);
	{
		void* old_proc = p->edf_proc;          /* a callback may enumerate again (same thread: the CS is recursive) */
		DWORD old_cal = p->edf_cal;
		p->edf_proc = (void*) lpDateFmtEnumProcEx;
		p->edf_cal = cal;
		r = EnumDateFormatsA(edf_thunk, Locale, dwFlags & ~LOCALE_USE_CP_ACP);
		p->edf_proc = old_proc;
		p->edf_cal = old_cal;
	}
	LeaveCriticalSection(&p->cs);
	return r;
}

/* Write watching. Windows 98 has it; Windows 95's VirtualAlloc does not know MEM_WRITE_WATCH. On 95 VirtualAlloc
 * reserves without the flag and remembers the region (per process), and VKRNLEX.VXD tracks the writes exactly
 * (vxd/ww95.cpp): the committed pages of a watched region are locked in memory and their page table Dirty bits
 * read and cleared - the same bits that make 98 count writes by the program, by WriteProcessMemory from any
 * process, by ReadFile and by KERNEL32 (verify/k98ww.c). Each region keeps two bitmaps: lk (page locked by the VxD:
 * its Dirty bit is ours) and wr (written since the last reset: every harvest of the Dirty bits ORs into it, so the
 * bits are never lost between calls). A committed page that is not locked - beyond the VxD's 16 MB cap, committed
 * behind kexbases' back, or no VxD/page-table access at all - counts as written every time: the safe superset (a
 * garbage collector only rescans more). Locks are given back on decommit, release and process exit
 * (k95_ww_detach); the VxD sets the Dirty bit again before unlocking, so the pager saves the page as before. A
 * process ended by TerminateProcess gives nothing back; the VxD takes such entries over when their frames are
 * handed to newly committed watched pages (vxd/ww95.cpp, ww_lock_page).
 * The answers to arguments follow 98 (verify/k98ww.c, [arguments]): no SetLastError at all; a NULL lpdwCount, or a
 * NULL array with a count, returns ERROR_INVALID_PARAMETER (87) as the result; a base in free memory or a range
 * past 7FFFFFFF returns -1 and writes nothing; a base in the shared arena returns 0 with no pages; a NULL
 * lpdwGranularity is allowed; only flag bit 0 (reset) counts; an array 98 cannot write is not written (98 returns
 * 0 and the count); ResetWriteWatch resets, then returns -1 when the last byte of the range is in free memory. */
#ifndef MEM_WRITE_WATCH
#define MEM_WRITE_WATCH 0x00200000
#endif
#ifndef WRITE_WATCH_FLAG_RESET
#define WRITE_WATCH_FLAG_RESET 1
#endif
#define WW_PRIV_FIRST 0x00400000UL
#define WW_PRIV_END   0x80000000UL
#define WW_FAIL       ((UINT) -1)

static inline BOOL bit_get(const DWORD* b, DWORD i) { return (b[i >> 5] >> (i & 31)) & 1; }
static inline void bit_set(DWORD* b, DWORD i) { b[i >> 5] |= 1UL << (i & 31); }
static inline void bit_clr(DWORD* b, DWORD i) { b[i >> 5] &= ~(1UL << (i & 31)); }

/* 1: the VxD tracks writes in this process; 0: superset only */
static BOOL ww_exact(k95_proc* p)
{
	if (!p->ww_mode)
	{
		/* Windows 95 finds the loaded static VxD only by its file path (\\.\C:\...\VKRNLEX.VXD, as core's
		   VKernelEx_ioctl opens it); \\.\VKRNLEX fails with error 2 (measured). VKrnlEx.vxd is installed
		   beside kexbases.dll. */
		char path[MAX_PATH + 4] = "\\\\.\\";
		MEMORY_BASIC_INFORMATION mbi;
		HANDLE h = INVALID_HANDLE_VALUE;
		struct kex_ww_req r = { KEX_WW_INFO, 0, 0 };
		struct kex_ww_info info = { 0, 0, 0, 0 };
		DWORD got = 0, n;
		p->ww_mode = -1;
		if (VirtualQuery((LPCVOID) ww_exact, &mbi, sizeof(mbi))
				&& (n = GetModuleFileNameA((HMODULE) mbi.AllocationBase, path + 4, MAX_PATH - 16)) != 0)
		{
			char* s = path + 4 + n;
			while (s > path + 4 && s[-1] != '\\')
				s--;
			lstrcpyA(s, "VKRNLEX.VXD");
			h = CreateFileA(path, 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
		}
		if (h != INVALID_HANDLE_VALUE)
		{
			if (DeviceIoControl(h, IOCTL_WW95, &r, sizeof(r), &info, sizeof(info), &got, NULL)
					&& got >= KEX_WW_INFO_V1_SIZE && info.exact)
			{
				p->ww_vxd = h;
				p->ww_mode = 1;
			}
			else
				CloseHandle(h);
		}
	}
	return p->ww_mode > 0;
}

/* one VxD request on pages [first, first + n) of region w (n <= KEX_WW_MAX_COUNT); in: the pages of the bitmap
 * src (region-relative) for KEX_WW_UNLOCK and KEX_WW_HARVEST; out: bitmap relative to first */
static BOOL ww_call(k95_proc* p, k95_wwreg* w, DWORD op, DWORD first, DWORD n, const DWORD* src, DWORD* out)
{
	struct { struct kex_ww_req r; DWORD bits[KEX_WW_MAX_COUNT / 32]; } in;
	DWORD i, nw = (n + 31) / 32, got = 0;
	in.r.op = op;
	in.r.page = ((DWORD) w->base >> 12) + first;
	in.r.count = n;
	memset(in.bits, 0, sizeof(in.bits));
	if (src)
		for (i = 0 ; i < n ; i++)
			if (bit_get(src, first + i))
				bit_set(in.bits, i);
	return DeviceIoControl(p->ww_vxd, IOCTL_WW95, &in, sizeof(in.r) + nw * 4, out, nw * 4, &got, NULL)
			&& got == nw * 4;
}

/* lock the pages [first, first + n) of w that were just committed: they start as not written */
static void ww_lock(k95_proc* p, k95_wwreg* w, DWORD first, DWORD n)
{
	DWORD out[KEX_WW_MAX_COUNT / 32];
	while (w->lk && n)
	{
		DWORD c = n < KEX_WW_MAX_COUNT ? n : KEX_WW_MAX_COUNT, i;
		if (!ww_call(p, w, KEX_WW_LOCK, first, c, NULL, out))
			return;                                  /* not locked: written every time (superset) */
		for (i = 0 ; i < c ; i++)
			if (bit_get(out, i))
			{
				bit_set(w->lk, first + i);
				bit_clr(w->wr, first + i);
			}
		first += c;
		n -= c;
	}
}

/* give back the locks of pages [first, first + n) of w (decommit, release, exit) */
static void ww_unlock(k95_proc* p, k95_wwreg* w, DWORD first, DWORD n)
{
	DWORD out[KEX_WW_MAX_COUNT / 32];
	while (w->lk && n)
	{
		DWORD c = n < KEX_WW_MAX_COUNT ? n : KEX_WW_MAX_COUNT, i;
		BOOL any = FALSE;
		for (i = 0 ; i < c && !any ; i++)
			any = bit_get(w->lk, first + i);
		if (any)
			ww_call(p, w, KEX_WW_UNLOCK, first, c, w->lk, out);
		for (i = 0 ; i < c ; i++)
		{
			bit_clr(w->lk, first + i);
			bit_clr(w->wr, first + i);
		}
		first += c;
		n -= c;
	}
}

/* move the Dirty bits of the locked pages [first, first + n) of w into w->wr */
static void ww_harvest(k95_proc* p, k95_wwreg* w, DWORD first, DWORD n)
{
	DWORD out[KEX_WW_MAX_COUNT / 32];
	while (w->lk && n)
	{
		DWORD c = n < KEX_WW_MAX_COUNT ? n : KEX_WW_MAX_COUNT, i;
		BOOL any = FALSE, ok;
		for (i = 0 ; i < c && !any ; i++)
			any = bit_get(w->lk, first + i);
		if (any)
		{
			ok = ww_call(p, w, KEX_WW_HARVEST, first, c, w->lk, out);
			for (i = 0 ; i < c ; i++)
				if (bit_get(w->lk, first + i) && (!ok || bit_get(out, i)))
					bit_set(w->wr, first + i);
		}
		first += c;
		n -= c;
	}
}

static k95_wwreg* ww_find(k95_proc* p, DWORD a)
{
	int i;
	for (i = 0 ; i < K95_MAX_WW ; i++)
		if (p->ww[i].base && a >= (DWORD) p->ww[i].base && a - (DWORD) p->ww[i].base < p->ww[i].size)
			return &p->ww[i];
	return NULL;
}

/* the watched region that starts first at or after a, NULL when none */
static k95_wwreg* ww_next(k95_proc* p, DWORD a)
{
	k95_wwreg* r = NULL;
	int i;
	for (i = 0 ; i < K95_MAX_WW ; i++)
		if (p->ww[i].base && (DWORD) p->ww[i].base >= a && (!r || p->ww[i].base < r->base))
			r = &p->ww[i];
	return r;
}

/* the committed runs of pages [first, first + n) of w: f(p, w, run start, run length, ctx) for each; stops when f
 * returns FALSE */
typedef BOOL (*ww_run_fn)(k95_proc*, k95_wwreg*, DWORD, DWORD, void*);
static void ww_runs(k95_proc* p, k95_wwreg* w, DWORD first, DWORD n, ww_run_fn f, void* ctx)
{
	DWORD i = first, end = first + n;
	while (i < end)
	{
		MEMORY_BASIC_INFORMATION mbi;
		DWORD a = (DWORD) w->base + i * 0x1000, e;
		if (!VirtualQuery((LPCVOID) a, &mbi, sizeof(mbi)) || !mbi.RegionSize)
			break;
		e = i + (DWORD) (((DWORD) mbi.BaseAddress + mbi.RegionSize - a) >> 12);
		if (e > end || e <= i)
			e = end;
		if (mbi.State == MEM_COMMIT && !f(p, w, i, e - i, ctx))
			return;
		i = e;
	}
}

typedef struct
{
	BOOL reset;
	ULONG_PTR max, n;
	PVOID* out;
	BOOL out_ok;
	DWORD out_pg;                                        /* page of the last array byte checked */
} ww_scan_ctx;

static BOOL ww_scan_run(k95_proc* p, k95_wwreg* w, DWORD first, DWORD n, void* v)
{
	ww_scan_ctx* c = (ww_scan_ctx*) v;
	DWORD i;
	ww_harvest(p, w, first, n);
	for (i = first ; i < first + n ; i++)
	{
		BOOL locked = w->lk && bit_get(w->lk, i);
		if (locked && !bit_get(w->wr, i))
			continue;                                    /* locked and not written */
		if (c->n >= c->max)
			return FALSE;
		if (c->out)
		{
			PVOID* slot = c->out + c->n;
			DWORD pg = ((DWORD) slot + sizeof(PVOID) - 1) >> 12;
			/* 98 returns 0 and the count also for an array it cannot write (lpAddresses 00000010): check each
			 * page of the array once (also an unaligned slot that reaches into the next page), store only where
			 * it can be written */
			if (!c->n || pg != c->out_pg)
			{
				c->out_ok = !IsBadWritePtr(slot, sizeof(PVOID));
				c->out_pg = pg;
			}
			if (c->out_ok)
				*slot = w->base + i * 0x1000;
		}
		if (c->reset && locked)
			bit_clr(w->wr, i);
		c->n++;
	}
	return TRUE;
}

/* the watched pages of [b, b + size) in address order (size > 0, range inside the private arena) */
static void ww_scan(k95_proc* p, DWORD b, DWORD size, ww_scan_ctx* c)
{
	DWORD a = b & ~0xfff, last = (b + size - 1) & ~0xfff;
	while (a <= last && c->n < c->max)
	{
		k95_wwreg* w = ww_find(p, a);
		DWORD first, end;
		if (!w)
		{
			w = ww_next(p, a);
			if (!w || (DWORD) w->base > last)
				break;
			a = (DWORD) w->base;
		}
		first = (a - (DWORD) w->base) >> 12;
		end = (last - (DWORD) w->base) >> 12;
		if (end >= w->size >> 12)
			end = (w->size >> 12) - 1;
		ww_runs(p, w, first, end - first + 1, ww_scan_run, c);
		a = (DWORD) w->base + w->size;
		if (!a)
			break;
	}
}

static BOOL ww_lock_run(k95_proc* p, k95_wwreg* w, DWORD first, DWORD n, void* v)
{
	ww_lock(p, w, first, n);
	return TRUE;
}

/* 98: a base in free memory (or below the private arena) fails; the shared arena answers "nothing watched" */
static int ww_base_kind(DWORD b)
{
	MEMORY_BASIC_INFORMATION mbi;
	if (b >= WW_PRIV_END)
		return 1;                                                    /* shared/system arena */
	if (b < WW_PRIV_FIRST || !VirtualQuery((LPCVOID) b, &mbi, sizeof(mbi)) || mbi.State == MEM_FREE)
		return -1;
	return 0;
}

K95API("KERNEL32", LPVOID, VirtualAlloc, 16, (LPVOID lpAddress, SIZE_T dwSize, DWORD flAllocationType, DWORD flProtect))
{
	LPVOID r;
	k95_proc* p;
	k95_wwreg* w;
	int i;
	if (!(flAllocationType & MEM_WRITE_WATCH))
	{
		/* a commit inside a watched reservation: the newly committed pages are locked (not written yet) */
		DWORD a = (DWORD) lpAddress, first, n, runs[64][2], nr = 0, j;
		if (!(flAllocationType & MEM_COMMIT) || (flAllocationType & MEM_RESERVE) || !lpAddress || !dwSize
				|| !(p = k95_peek_proc()) || !p->ww_count)
			return VirtualAlloc(lpAddress, dwSize, flAllocationType, flProtect);
		EnterCriticalSection(&p->cs);
		w = ww_find(p, a);
		if (!w || !w->lk || dwSize > w->size)
		{
			LeaveCriticalSection(&p->cs);
			return VirtualAlloc(lpAddress, dwSize, flAllocationType, flProtect);
		}
		first = (a - (DWORD) w->base) >> 12;
		n = (((a + dwSize - 1) & ~0xfff) - (a & ~0xfff)) / 0x1000 + 1;
		if (first + n > w->size >> 12)
			n = (w->size >> 12) - first;
		/* which pages are not committed yet (only those start as "not written"; more than 64 runs: the rest
		 * stays unlocked, i.e. always written) */
		for (j = first ; j < first + n && nr < 64 ; )
		{
			MEMORY_BASIC_INFORMATION mbi;
			DWORD pa = (DWORD) w->base + j * 0x1000, e;
			if (!VirtualQuery((LPCVOID) pa, &mbi, sizeof(mbi)) || !mbi.RegionSize)
				break;
			e = j + (DWORD) (((DWORD) mbi.BaseAddress + mbi.RegionSize - pa) >> 12);
			if (e > first + n || e <= j)
				e = first + n;
			if (mbi.State == MEM_RESERVE)
			{
				runs[nr][0] = j;
				runs[nr++][1] = e - j;
			}
			j = e;
		}
		r = VirtualAlloc(lpAddress, dwSize, flAllocationType, flProtect);
		if (r && ww_exact(p))
			for (j = 0 ; j < nr ; j++)
				ww_lock(p, w, runs[j][0], runs[j][1]);
		LeaveCriticalSection(&p->cs);
		return r;
	}
	/* as on NT/98: write watching needs a new reservation */
	if (!(flAllocationType & MEM_RESERVE) || !(p = k95_get_proc()))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	EnterCriticalSection(&p->cs);
	r = VirtualAlloc(lpAddress, dwSize, flAllocationType & ~MEM_WRITE_WATCH, flProtect);
	if (!r)
	{
		LeaveCriticalSection(&p->cs);
		return NULL;
	}
	for (i = 0 ; i < K95_MAX_WW ; i++)
		if (!p->ww[i].base)
		{
			/* the reservation starts at lpAddress rounded down to 64 KB and ends at the page that holds the last
			 * byte of lpAddress + dwSize; r + dwSize would miss the end when lpAddress is not 64 KB aligned */
			BYTE* end = (lpAddress ? (BYTE*) lpAddress : (BYTE*) r) + dwSize;
			DWORD np, nw;
			w = &p->ww[i];
			w->base = (BYTE*) r;
			w->size = (DWORD) ((((DWORD) end + 0xfff) & ~0xfff) - (DWORD) r);
			w->lk = w->wr = NULL;
			np = w->size >> 12;
			nw = (np + 31) / 32;
			if (ww_exact(p))
			{
				w->lk = (DWORD*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, nw * 4 * 2);
				if (w->lk)
					w->wr = w->lk + nw;
			}
			p->ww_count++;
			if (flAllocationType & MEM_COMMIT)
				ww_runs(p, w, 0, np, ww_lock_run, NULL);
			break;
		}
	LeaveCriticalSection(&p->cs);
	if (i == K95_MAX_WW)
	{
		VirtualFree(r, 0, MEM_RELEASE);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	return r;
}

K95API("KERNEL32", BOOL, VirtualFree, 12, (LPVOID lpAddress, SIZE_T dwSize, DWORD dwFreeType))
{
	k95_proc* p = k95_peek_proc();
	k95_wwreg* w;
	DWORD a = (DWORD) lpAddress;
	BOOL r;
	if (!p || !p->ww_count || !lpAddress)
		return VirtualFree(lpAddress, dwSize, dwFreeType);
	EnterCriticalSection(&p->cs);
	w = ww_find(p, a);
	if (!w)
	{
		LeaveCriticalSection(&p->cs);
		return VirtualFree(lpAddress, dwSize, dwFreeType);
	}
	if (dwFreeType & MEM_RELEASE)
	{
		/* the locks go first (a locked page must not be freed); if the release fails, the pages stay
		 * committed and unlocked: written every time */
		if (w->base == (BYTE*) lpAddress)
			ww_unlock(p, w, 0, w->size >> 12);
		r = VirtualFree(lpAddress, dwSize, dwFreeType);
		if (r && w->base == (BYTE*) lpAddress)
		{
			if (w->lk)
				HeapFree(GetProcessHeap(), 0, w->lk);
			w->base = NULL;
			w->lk = w->wr = NULL;
			p->ww_count--;
		}
	}
	else
	{
		if (dwFreeType & MEM_DECOMMIT)
		{
			/* 98: a decommitted page drops out; recommitted it starts as not written */
			DWORD first = (a - (DWORD) w->base) >> 12, n = (w->size >> 12) - first;
			if (dwSize && dwSize <= w->size)
			{
				DWORD m = (((a + dwSize - 1) & ~0xfff) - (a & ~0xfff)) / 0x1000 + 1;
				if (m < n)
					n = m;
			}
			ww_unlock(p, w, first, n);
		}
		r = VirtualFree(lpAddress, dwSize, dwFreeType);
	}
	LeaveCriticalSection(&p->cs);
	return r;
}

/* kexbases' DLL_PROCESS_DETACH on Windows 95: give back every lock of this process (no critical section: the other
 * threads are gone and may have died holding it) */
extern "C" void k95_ww_detach(void)
{
	k95_proc* p = k95_peek_proc();
	int i;
	if (!p || !p->ww_count || p->ww_mode <= 0)
		return;
	for (i = 0 ; i < K95_MAX_WW ; i++)
		if (p->ww[i].base && p->ww[i].lk)
			ww_unlock(p, &p->ww[i], 0, p->ww[i].size >> 12);
	p->ww_mode = -1;                                 /* nothing is locked any more after this */
}

static UINT ww_get(DWORD dwFlags, PVOID lpBaseAddress, SIZE_T dwRegionSize, PVOID* lpAddresses, ULONG_PTR* lpdwCount,
		PULONG lpdwGranularity)
{
	k95_proc* p;
	DWORD b = (DWORD) lpBaseAddress;
	ww_scan_ctx c;
	int kind;
	if (!lpdwCount || (*lpdwCount && !lpAddresses))
		return ERROR_INVALID_PARAMETER;
	kind = ww_base_kind(b);
	if (kind < 0 || (kind == 0 && dwRegionSize > WW_PRIV_END - b))
		return WW_FAIL;
	c.reset = (dwFlags & WRITE_WATCH_FLAG_RESET) != 0;
	c.max = *lpdwCount;
	c.n = 0;
	c.out = lpAddresses;
	c.out_ok = FALSE;
	c.out_pg = 0;
	if (kind == 0 && dwRegionSize && (p = k95_peek_proc()) && p->ww_count)
	{
		EnterCriticalSection(&p->cs);
		ww_scan(p, b, (DWORD) dwRegionSize, &c);
		LeaveCriticalSection(&p->cs);
	}
	*lpdwCount = c.n;
	if (lpdwGranularity)
		*lpdwGranularity = 0x1000;
	return 0;
}

static UINT ww_reset(LPVOID lpBaseAddress, SIZE_T dwRegionSize)
{
	k95_proc* p;
	DWORD b = (DWORD) lpBaseAddress;
	ww_scan_ctx c;
	int kind = ww_base_kind(b);
	if (kind < 0 || (kind == 0 && dwRegionSize > WW_PRIV_END - b))
		return WW_FAIL;
	if (kind || !dwRegionSize)
		return 0;
	c.reset = TRUE;
	c.max = (ULONG_PTR) -1;
	c.n = 0;
	c.out = NULL;
	c.out_ok = FALSE;
	c.out_pg = 0;
	if ((p = k95_peek_proc()) && p->ww_count)
	{
		EnterCriticalSection(&p->cs);
		ww_scan(p, b, (DWORD) dwRegionSize, &c);
		LeaveCriticalSection(&p->cs);
	}
	/* 98 resets the pages and then fails when the range ends in free memory ("ResetWriteWatch past the end") */
	return ww_base_kind((b + (DWORD) dwRegionSize - 1) & ~0xfff) < 0 ? WW_FAIL : 0;
}

/* 98 leaves the last error alone on every path (k98ww: "err dead"); VirtualQuery and DeviceIoControl may set it */
K95API("KERNEL32", UINT, GetWriteWatch, 24,
		(DWORD dwFlags, PVOID lpBaseAddress, SIZE_T dwRegionSize, PVOID* lpAddresses, ULONG_PTR* lpdwCount,
		 PULONG lpdwGranularity))
{
	DWORD le = GetLastError();
	UINT r = ww_get(dwFlags, lpBaseAddress, dwRegionSize, lpAddresses, lpdwCount, lpdwGranularity);
	SetLastError(le);
	return r;
}

K95API("KERNEL32", UINT, ResetWriteWatch, 8, (LPVOID lpBaseAddress, SIZE_T dwRegionSize))
{
	DWORD le = GetLastError();
	UINT r = ww_reset(lpBaseAddress, dwRegionSize);
	SetLastError(le);
	return r;
}

/* Device wake-up requests: Windows 98 SE returns FALSE for them (measured with a file handle); 95 has no device
 * power management at all */
K95API("KERNEL32", BOOL, RequestDeviceWakeup, 4, (HANDLE hDevice))
{
	return FALSE;
}

K95API("KERNEL32", BOOL, CancelDeviceWakeupRequest, 4, (HANDLE hDevice))
{
	return FALSE;
}

/* ---- SetThreadExecutionState ----
 * 98 keeps an execution state per thread and returns the previous one; while a thread holds ES_DISPLAY_REQUIRED
 * with ES_CONTINUOUS, the display does not go idle (no screen saver). ES_SYSTEM_REQUIRED keeps only the system out
 * of sleep: 98 SE starts the screen saver while a thread holds it (measured, k98stes sys/none: saver at 65 s in both
 * with a 60 s timeout; k98stes hold: no saver in 150 s). Windows 95 has no such
 * state, and the old fallback returned ES_CONTINUOUS and did nothing (media players then got the screen saver).
 * Here, for programs KernelEx runs on 95, 98 SE's state as measured (verify/k98stes.c seq): per thread, kept only
 * by calls with ES_CONTINUOUS, which store their ES_SYSTEM_REQUIRED / ES_DISPLAY_REQUIRED bits (ES_USER_PRESENT and
 * unknown bits are dropped, nothing is refused - even FFFFFFFFh stores both); every call returns ES_CONTINUOUS | the
 * stored bits, so a thread that never set one, and every call after a one-shot, sees 80000000h-based values; the last
 * error is never changed. The display idle timer is reset at a call with ES_DISPLAY_REQUIRED and, while a live
 * thread holds ES_DISPLAY_REQUIRED continuously, every 20 s by a helper thread of the process: re-setting the screen
 * saver's own "active" value (SPI_SETSCREENSAVEACTIVE with its current value, no ini write, no broadcast) restarts
 * USER's screen-saver countdown (measured on 95, k98stes hold: no saver in 150 s with a 60 s timeout). Not done on 95: APM idle suspend (ES_SYSTEM_REQUIRED) and monitor power-down timers -
 * 95's VPOWERD has no interface for a busy request from a program; see WIN95.md. ---- */
#ifndef ES_USER_PRESENT
#define ES_USER_PRESENT 0x00000004
#endif
#define K95_ES_HELD (ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED)

static void stes_reset_idle(void)
{
	BOOL active = FALSE;
	if (SystemParametersInfoA(SPI_GETSCREENSAVEACTIVE, 0, &active, 0))
		SystemParametersInfoA(SPI_SETSCREENSAVEACTIVE, active, NULL, 0);
}

/* drops the entries of threads that ended; TRUE when a live thread still holds the display (ES_SYSTEM_REQUIRED
 * alone does not hold the screen saver on 98 SE) */
static BOOL stes_any_held(k95_proc* p)
{
	int i;
	BOOL held = FALSE;
	for (i = 0 ; i < K95_MAX_STES ; i++)
	{
		if (!p->stes[i].tid)
			continue;
		if (WaitForSingleObject(p->stes[i].th, 0) != WAIT_TIMEOUT)
		{
			CloseHandle(p->stes[i].th);
			p->stes[i].tid = 0;
			p->stes[i].th = NULL;
			continue;
		}
		if (p->stes[i].es & ES_DISPLAY_REQUIRED)
			held = TRUE;
	}
	return held;
}

static DWORD WINAPI stes_keeper_proc(LPVOID param)
{
	k95_proc* p = (k95_proc*) param;
	for (;;)
	{
		BOOL held;
		Sleep(20000);
		EnterCriticalSection(&p->cs);
		held = stes_any_held(p);
		if (!held)
		{
			CloseHandle(p->stes_keeper);
			p->stes_keeper = NULL;
		}
		LeaveCriticalSection(&p->cs);
		if (!held)
			return 0;
		stes_reset_idle();
	}
}

K95API("KERNEL32", EXECUTION_STATE, SetThreadExecutionState, 4, (EXECUTION_STATE esFlags))
{
	k95_proc* p;
	DWORD tid = GetCurrentThreadId(), prev = ES_CONTINUOUS, le = GetLastError();
	int i, slot = -1, empty = -1;
	if (!(p = k95_get_proc()))
		return 0;
	EnterCriticalSection(&p->cs);
	stes_any_held(p);
	for (i = 0 ; i < K95_MAX_STES ; i++)
	{
		if (p->stes[i].tid == tid)
			slot = i;
		else if (!p->stes[i].tid && empty < 0)
			empty = i;
	}
	if (slot >= 0)
		prev = ES_CONTINUOUS | p->stes[slot].es;
	if (esFlags & ES_CONTINUOUS)
	{
		if (!(esFlags & K95_ES_HELD))
		{
			if (slot >= 0)              /* back to the default: nothing to keep */
			{
				CloseHandle(p->stes[slot].th);
				p->stes[slot].tid = 0;
				p->stes[slot].th = NULL;
			}
		}
		else
		{
			if (slot < 0 && empty >= 0 && DuplicateHandle(GetCurrentProcess(), GetCurrentThread(),
					GetCurrentProcess(), &p->stes[empty].th, SYNCHRONIZE, FALSE, 0))
			{
				slot = empty;
				p->stes[slot].tid = tid;
			}
			if (slot >= 0)
				p->stes[slot].es = esFlags & K95_ES_HELD;
			if (!p->stes_keeper && (esFlags & ES_DISPLAY_REQUIRED))
			{
				DWORD id;
				p->stes_keeper = CreateThread(NULL, 0, stes_keeper_proc, p, 0, &id);
			}
		}
	}
	LeaveCriticalSection(&p->cs);
	if (esFlags & ES_DISPLAY_REQUIRED)
		stes_reset_idle();
	SetLastError(le);
	return prev;
}

/* ---- CP_UTF8 / CP_UTF7: Windows 98 knows both code pages, Windows 95 does not (k95utf.c does the conversions).
 * Measured on 98 SE (verify/k98utf.c): IsValidCodePage TRUE; GetCPInfo MaxCharSize 3 (UTF-8) / 5 (UTF-7),
 * DefaultChar "?", no lead bytes; a NULL CPINFO fails with 87 as for other code pages. ---- */
#include "k95utf.h"

#include "k95cp.h"

/* Windows 98 SE's 20 default single-byte code pages are converted by KernelEx (k95cp.c), so for KernelEx programs
 * they are valid, have a CPINFO (MaxCharSize 1, DefaultChar "?", no lead bytes - 98's for all 20) and are listed
 * by EnumSystemCodePagesA. CP_ACP and the other special values are not code pages for IsValidCodePage. */
static BOOL k95_cp_ours(UINT cp)
{
	return cp > 3 && cp != CP_MACCP && k95cp_known(cp);
}

K95API("KERNEL32", BOOL, IsValidCodePage, 4, (UINT CodePage))
{
	/* 95's own function runs first, also for the code pages KernelEx answers itself (parity round 14): it makes the
	 * code page's node in the system-wide NLS heap (16 KB, never freed until the next boot) as the same call made by
	 * a native program does - measured: native 95 fails it with error 8 once that heap is full (k98cpt_off after the
	 * k98loc heap rows, u95z) - so a KernelEx program leaves the room native programs see later in the boot as it
	 * would natively (the same rule as nls_touch in k95_locale.c). Its answer and last error are dropped for these. */
	DWORD le = GetLastError();
	BOOL r = IsValidCodePage(CodePage);
	if (k95utf_supported(CodePage) || k95_cp_ours(CodePage))
	{
		SetLastError(le);
		return TRUE;
	}
	if (r)
		return TRUE;
	/* 98 fails every unknown code page with 123; 95 says 3 for a known one whose NLS file is not installed (932,
	 * 949 - measured) */
	SetLastError(ERROR_INVALID_NAME);
	return FALSE;
}

K95API("KERNEL32", BOOL, GetCPInfo, 8, (UINT CodePage, LPCPINFO lpCPInfo))
{
	if (lpCPInfo && k95_cp_ours(CodePage))
	{
		/* a code page the system has answers as before (the same values); one it lacks gets 98's */
		DWORD le = GetLastError();
		if (GetCPInfo(CodePage, lpCPInfo))
			return TRUE;
		SetLastError(le);
		memset(lpCPInfo, 0, sizeof(*lpCPInfo));
		lpCPInfo->MaxCharSize = 1;
		lpCPInfo->DefaultChar[0] = '?';
		return TRUE;
	}
	if (!k95utf_supported(CodePage) || !lpCPInfo)
		return GetCPInfo(CodePage, lpCPInfo);
	k95utf_cpinfo(CodePage, (unsigned*) &lpCPInfo->MaxCharSize, lpCPInfo->DefaultChar, lpCPInfo->LeadByte);
	return TRUE;
}

/* GetCPInfoExA for a code page KernelEx adds (one the system lacks): 98's checks in 98's order (NULL 87, flags 1004),
 * the CPINFO above, UnicodeDefaultChar '?', 98's name (k95_cp_name, common/k95imp.c). Everything else: k95imp.c. */
extern "C" void k95_cp_name(char* out, UINT cp);
extern "C" BOOL WINAPI k95imp_GetCPInfoExA(UINT, DWORD, LPCPINFOEXA) __asm__("_GetCPInfoExA@12");

K95API("KERNEL32", BOOL, GetCPInfoExA, 12, (UINT CodePage, DWORD dwFlags, LPCPINFOEXA lpCPInfoEx))
{
	UINT cp = CodePage == CP_ACP ? GetACP() : CodePage == CP_OEMCP ? GetOEMCP() : CodePage;
	DWORD err = GetLastError();   /* IsValidCodePage sets 8 when the shared NLS heap is full; 98 keeps the error */
	if (k95_cp_ours(cp) && !IsValidCodePage(cp))
	{
		SetLastError(err);
		if (!lpCPInfoEx)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		if (dwFlags)
		{
			SetLastError(ERROR_INVALID_FLAGS);
			return FALSE;
		}
		lpCPInfoEx->MaxCharSize = 1;
		memset(lpCPInfoEx->DefaultChar, 0, sizeof(lpCPInfoEx->DefaultChar));
		lpCPInfoEx->DefaultChar[0] = '?';
		memset(lpCPInfoEx->LeadByte, 0, sizeof(lpCPInfoEx->LeadByte));
		lpCPInfoEx->UnicodeDefaultChar = L'?';
		lpCPInfoEx->CodePage = cp;
		k95_cp_name(lpCPInfoEx->CodePageName, cp);
		return TRUE;
	}
	return k95imp_GetCPInfoExA(CodePage, dwFlags, lpCPInfoEx);
}

/* EnumSystemCodePagesA: what Windows 95 lists (from HKLM\System\CurrentControlSet\Control\Nls\CodePage), then
 * those of KernelEx's code pages it did not list - they are installed for KernelEx programs. The system's list is
 * collected first (under the process lock, no program code runs then), then the program's callback gets each entry
 * in the system's order and the added ones in KernelEx's table order (reasoned; verify/k98cpn.c prints 98's list).
 * Flag errors are the system's. */
#define K95_ECP_MAX 256

static BOOL CALLBACK k95_ecp_collect(LPSTR s)
{
	k95_proc* p = k95_peek_proc();
	UINT cp = 0;
	if (!p || !p->ecp_list || p->ecp_n >= K95_ECP_MAX)
		return TRUE;
	for ( ; *s >= '0' && *s <= '9' ; s++)
		cp = cp * 10 + (*s - '0');
	p->ecp_list[p->ecp_n++] = cp;
	return TRUE;
}

K95API("KERNEL32", BOOL, EnumSystemCodePagesA, 8, (CODEPAGE_ENUMPROCA lpCodePageEnumProc, DWORD dwFlags))
{
	k95_proc* p = k95_get_proc();
	DWORD* list;
	int n, i, j;
	BOOL ok;
	char buf[12];
	if (!p || !lpCodePageEnumProc)
		return EnumSystemCodePagesA(lpCodePageEnumProc, dwFlags);
	list = (DWORD*) HeapAlloc(GetProcessHeap(), 0, (K95_ECP_MAX + K95CP_MAX) * sizeof(DWORD));
	if (!list)
		return EnumSystemCodePagesA(lpCodePageEnumProc, dwFlags);
	EnterCriticalSection(&p->cs);
	p->ecp_list = list;
	p->ecp_n = 0;
	ok = EnumSystemCodePagesA(k95_ecp_collect, dwFlags);
	n = p->ecp_n;
	p->ecp_list = NULL;
	LeaveCriticalSection(&p->cs);
	if (!ok)
	{
		HeapFree(GetProcessHeap(), 0, list);
		return FALSE;
	}
	for (i = 0 ; i < k95cp_count() ; i++)
	{
		UINT cp = k95cp_id(i);
		for (j = 0 ; j < n ; j++)
			if (list[j] == cp)
				break;
		if (j == n)
			list[n++] = cp;
	}
	for (i = 0 ; i < n ; i++)
	{
		wsprintfA(buf, "%u", (unsigned) list[i]);
		if (!lpCodePageEnumProc(buf))
			break;
	}
	HeapFree(GetProcessHeap(), 0, list);
	return TRUE;
}


/* ---- lstrcpyW / lstrcatW: 95 exports them as "not implemented" stubs, 98 implements them (Unicode NSIS installers
 * such as Firefox 8's build strings with them). The implementation is in common/k95imp.c (also used for KernelEx's
 * own calls); measured against 98 SE with verify/k98lstr.c. ---- */
extern "C" LPWSTR WINAPI k95_lstrcpyW_impl(LPWSTR dst, LPCWSTR src);
extern "C" LPWSTR WINAPI k95_lstrcatW_impl(LPWSTR dst, LPCWSTR src);

K95API("KERNEL32", LPWSTR, lstrcpyW, 8, (LPWSTR lpString1, LPCWSTR lpString2))
{
	return k95_lstrcpyW_impl(lpString1, lpString2);
}

K95API("KERNEL32", LPWSTR, lstrcatW, 8, (LPWSTR lpString1, LPCWSTR lpString2))
{
	return k95_lstrcatW_impl(lpString1, lpString2);
}

/* ---- ExpandEnvironmentStringsA: Windows 98 answers a NULL buffer with the size the result needs, whatever nSize is
 * (Firefox 8 asks so, through MSLU's ExpandEnvironmentStringsW, before it puts its folder on PATH); Windows 95 fails
 * with ERROR_INVALID_PARAMETER. With a buffer, a buffer of size 0 included, 95 already answers as 98 (result, last
 * error, bytes written), so the size is asked that way. Measured with verify/k98env.c. ---- */
/* NULLSRC: a NULL source. Windows 98 does not check it and expands the string at linear address 0 (readable on 9x:
 * the real-mode interrupt table), so the answer depends on those bytes (98 SE measured: 12 with ERROR_ENVVAR_NOT_FOUND
 * for a NULL buffer); Windows 95's function refuses NULL with ERROR_INVALID_PARAMETER. ExpandEnvironmentStrings
 * writes at most nSize bytes, so doing what 98 does is harmless: the string at address 0 (up to 32 KB, the limit of
 * an expansion) is copied and expanded. Should address 0 not be readable, 95's answer stays. */
#define K95_NULLSRC_MAX 32768
static DWORD expand_null_src(LPSTR lpDst, DWORD nSize, BOOL* done)
{
	char* copy = (char*) HeapAlloc(GetProcessHeap(), 0, K95_NULLSRC_MAX);
	const char* volatile zero = (const char*) 0;
	DWORD i = 0, r;
	char none;
	BOOL ok = TRUE;
	*done = FALSE;
	if (!copy)
		return 0;
	__try
	{
		while (i < K95_NULLSRC_MAX - 1 && (copy[i] = zero[i]) != 0)
			i++;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		ok = FALSE;
	}
	if (!ok)
	{
		HeapFree(GetProcessHeap(), 0, copy);
		return 0;
	}
	copy[i] = 0;
	r = lpDst ? ExpandEnvironmentStringsA(copy, lpDst, nSize) : ExpandEnvironmentStringsA(copy, &none, 0);
	HeapFree(GetProcessHeap(), 0, copy);
	*done = TRUE;
	return r;
}

K95API("KERNEL32", DWORD, ExpandEnvironmentStringsA, 12, (LPCSTR lpSrc, LPSTR lpDst, DWORD nSize))
{
	char none;
	if (!lpSrc)
	{
		BOOL done;
		DWORD r = expand_null_src(lpDst, nSize, &done);
		if (done)
			return r;
	}
	if (!lpDst)
		return ExpandEnvironmentStringsA(lpSrc, &none, 0);
	return ExpandEnvironmentStringsA(lpSrc, lpDst, nSize);
}

/* ---- CloseHandle: a waitable timer of this process (common/k95imp.c: an event plus a timer thread on 95) stops with
 * its handle, as 98 destroys a timer with its last handle (WTIMER). Everything else is 95's own CloseHandle. ---- */
extern "C" void k95_timer_closed(HANDLE h);

K95API("KERNEL32", BOOL, CloseHandle, 4, (HANDLE hObject))
{
	k95_timer_closed(hObject);
	return CloseHandle(hObject);
}

/* ---- FreeLibrary: when a DLL is unloaded, Windows 98 calls its DLL_PROCESS_DETACH while the DLLs it imports still hold
 * its references, and detaches them after it. Windows 95 drops those references first, so a balanced
 * LoadLibrary/FreeLibrary pair inside the DLL's own detach code unloads one of its imports there and then
 * (verify/k98fl.c: on 95 DOB's detach runs inside DRA's detach, on 98 after it). MDAC 2.8's MSADO15.DLL runs its C
 * runtime exit handlers in its detach and calls MSDART.DLL from them: on 95 MSDART was gone by then (page fault in
 * DASETUP, MDAC 2.8's setup); 98 frees the same DLL cleanly. On 95 every module the freed one imports, directly or
 * through others, gets one more reference before the real FreeLibrary, so the module detaches with all of them
 * present; the extra references are then dropped importers first, which gives 98's order (a module detaches before
 * what it imports). When FreeLibrary does not unload the module, the extra references only come and go.
 * Not while the process ends: KERNEL32 then calls every DLL's DLL_PROCESS_DETACH in turn, and a reference taken on one
 * that already had its own starts it again (DLL_PROCESS_ATTACH) with its old data. SECUR32 frees its security packages
 * in its detach; MSVCRT40, which MSNSSPC imports, faulted there at the end of every process that had used them
 * (RUNDLL32 at Internet Explorer 6's first start). ---- */
#define K95FL_MAX 96

/* KERNEL32 95 sets the WORD at PDB+30h to 1 for the loop that detaches the DLLs of an ending process (last thread gone
 * or ExitProcess), and back to 0 after it */
static BOOL k95_process_ending(void)
{
	BYTE* pdb;
	__asm__ volatile ("movl %%fs:0x30, %0" : "=r" (pdb));
	return *(WORD*) (pdb + 0x30) == 1;
}

/* the import closure of h (h itself not included), loaded modules only, KERNEL32 left out (never unloaded) */
static int k95fl_imports(HMODULE h, HMODULE* out, int max, int n, HMODULE k32, HMODULE root)
{
	IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*) h;
	IMAGE_NT_HEADERS* nt;
	IMAGE_IMPORT_DESCRIPTOR* d;
	DWORD rva;
	if (dos->e_magic != IMAGE_DOS_SIGNATURE)
		return n;
	nt = (IMAGE_NT_HEADERS*) ((BYTE*) h + dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE)
		return n;
	rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
	if (!rva || !nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size)
		return n;
	for (d = (IMAGE_IMPORT_DESCRIPTOR*) ((BYTE*) h + rva); d->Name && n < max; d++)
	{
		HMODULE dep = GetModuleHandleA((LPCSTR) ((BYTE*) h + d->Name));
		int i;
		if (!dep || dep == root || dep == k32)
			continue;
		for (i = 0; i < n && out[i] != dep; i++);
		if (i < n)
			continue;
		out[n++] = dep;
		if (root)	/* closure: follow the new module's imports too */
			n = k95fl_imports(dep, out, max, n, k32, root);
	}
	return n;
}

K95API("KERNEL32", BOOL, FreeLibrary, 4, (HMODULE hLibModule))
{
	HMODULE m[K95FL_MAX], direct[K95FL_MAX];
	unsigned char edge[K95FL_MAX][K95FL_MAX];	/* edge[i][j]: m[i] imports m[j]; per call (DllMain code may call FreeLibrary) */
	char held[K95FL_MAX], path[MAX_PATH];
	HMODULE k32 = GetModuleHandleA("KERNEL32.DLL");
	int i, j, k, n, nd, left;
	BOOL ret;
	if (k95_process_ending() || !hLibModule || ((DWORD) hLibModule & 0xffff) || IsBadReadPtr(hLibModule, sizeof(IMAGE_DOS_HEADER)))
		return FreeLibrary(hLibModule);	/* process ending, or not a module base: as Windows answers it */
	n = k95fl_imports(hLibModule, m, K95FL_MAX, 0, k32, hLibModule);
	for (i = 0; i < n; i++)
	{
		HMODULE got;
		held[i] = 0;
		if (!GetModuleFileNameA(m[i], path, sizeof(path)))
			continue;
		got = LoadLibraryA(path);
		if (got == m[i])
			held[i] = 1;
		else if (got)
			FreeLibrary(got);
	}
	for (i = 0; i < n; i++)
	{
		nd = k95fl_imports(m[i], direct, K95FL_MAX, 0, k32, NULL);
		for (j = 0; j < n; j++)
		{
			edge[i][j] = 0;
			for (k = 0; k < nd; k++)
				if (direct[k] == m[j] && j != i)
					edge[i][j] = 1;
		}
	}
	ret = FreeLibrary(hLibModule);
	for (left = 0, i = 0; i < n; i++)
		left += held[i];
	while (left > 0)
	{
		int progress = 0;
		for (i = 0; i < n; i++)
		{
			if (!held[i])
				continue;
			for (j = 0; j < n && !(held[j] && edge[j][i]); j++);
			if (j < n)	/* still imported by a module that holds its reference */
				continue;
			held[i] = 0;
			left--;
			progress = 1;
			FreeLibrary(m[i]);
		}
		if (!progress)	/* modules that import each other: the rest in import order */
			for (i = 0; i < n; i++)
				if (held[i])
				{
					held[i] = 0;
					left--;
					FreeLibrary(m[i]);
				}
	}
	return ret;
}

/* FreeLibraryAndExitThread frees inside KERNEL32 (not through the FreeLibrary above), so it gets the same order */
K95API("KERNEL32", VOID, FreeLibraryAndExitThread, 8, (HMODULE hLibModule, DWORD dwExitCode))
{
	k95_FreeLibrary(hLibModule);
	ExitThread(dwExitCode);
}
