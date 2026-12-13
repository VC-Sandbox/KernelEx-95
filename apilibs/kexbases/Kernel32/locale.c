/*
 * Locale support
 *
 * Copyright 1995 Martin von Loewis
 * Copyright 1998 David Lee Lambert
 * Copyright 2000 Julio César Gázquez
 * Copyright 2002 Alexandre Julliard for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "common.h"
#include "locale_unicode.h"
#include "../k95/k95.h"

#ifdef _MSC_VER
#pragma warning(disable:4002)
#define TRACE() ((void)0)
#define TRACE_() ((void)0)
#define WARN() ((void)0)
#else
#define TRACE(...) do {} while(0)
#define TRACE_(x) TRACE
#define WARN(...) do {} while(0)
#endif


/******************************************************************************
 *           CompareStringW    (KERNEL32.@)
 *
 * See CompareStringA.
 */
/* MAKE_EXPORT CompareStringW_new=CompareStringW */
INT WINAPI CompareStringW_new(LCID lcid, DWORD style,
                              LPCWSTR str1, INT len1, LPCWSTR str2, INT len2)
{
	INT ret;

	if (!str1 || !str2)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}

	if( style & ~(NORM_IGNORECASE|NORM_IGNORENONSPACE|NORM_IGNORESYMBOLS|
		SORT_STRINGSORT|NORM_IGNOREKANATYPE|NORM_IGNOREWIDTH|LOCALE_USE_CP_ACP|0x10000000) )
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return 0;
	}

	/* this style is related to diacritics in Arabic, Japanese, and Hebrew */
	if (style & 0x10000000)
		WARN("Ignoring unknown style 0x10000000\n");

	if (len1 < 0) len1 = strlenW(str1);
	if (len2 < 0) len2 = strlenW(str2);

	ret = wine_compare_string(style, str1, len1, str2, len2);

	if (ret) /* need to translate result */
		return (ret < 0) ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
	return CSTR_EQUAL;
}

/* win95 port: TRUE when export #ord of module h has a name (SHLWAPI 4.70: #35 is PathGetArgsW) */
static BOOL shlwapi_ordinal_named(HMODULE h, DWORD ord)
{
	IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*) h;
	IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*) ((BYTE*) h + dos->e_lfanew);
	IMAGE_DATA_DIRECTORY* dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
	IMAGE_EXPORT_DIRECTORY* ed;
	WORD* ords;
	DWORD i;
	if (!dd->VirtualAddress)
		return FALSE;
	ed = (IMAGE_EXPORT_DIRECTORY*) ((BYTE*) h + dd->VirtualAddress);
	ords = (WORD*) ((BYTE*) h + ed->AddressOfNameOrdinals);
	for (i = 0 ; i < ed->NumberOfNames ; i++)
		if (ords[i] + ed->Base == ord)
			return TRUE;
	return FALSE;
}

/* win95 port: CT_CTYPE3 for Windows 95 without a GetStringType3ExW, built from the CT_CTYPE1 data and Unicode
 * ranges to answer as SHLWAPI 5.0 of Windows 98 SE does: it sets no C3_ALPHA, C3_KASHIDA, C3_NONSPACING or
 * C3_DIACRITIC; ASCII is C3_HALFWIDTH, the kana and the full-width forms C3_FULLWIDTH. verify/k98ct3.c: 63607 of
 * the 65536 characters as on 98 (Wine's construction: 17327); the rest is 98's own list of symbols (C3_SYMBOL),
 * e.g. none in the blocks Unicode added after 2.1. */
static BOOL ctype3_from_ctype1(LPCWSTR src, INT count, LPWORD chartype)
{
	while (count--)
	{
		int c = *src;
		WORD type1, type3 = 0; /* C3_NOTAPPLICABLE */
		BOOL later = (c >= 0x0370 && c <= 0x03FF) || (c >= 0x0F00 && c <= 0x0FFF) || (c >= 0x1300 && c <= 0x1BFF)
				|| (c >= 0x1D00 && c <= 0x1DFF) || (c >= 0x2800 && c <= 0x2AFF) || (c >= 0x2E00 && c <= 0x2FFF)
				|| (c >= 0x3200 && c <= 0x33FF) || (c >= 0x4D00 && c <= 0x4DFF);

		type1 = get_char_typeW( *src++ ) & 0xfff;
		if ((c >= 0x09 && c <= 0x0D) || (c >= 0x20 && !later && (type1 & (C1_SPACE | C1_PUNCT)))) type3 |= C3_SYMBOL;
		if (c >= 0x20 && c <= 0x7E) type3 |= C3_HALFWIDTH;
		if (c >= 0x30A1 && c <= 0x30FE) type3 |= C3_KATAKANA | C3_FULLWIDTH;
		if (c >= 0x3041 && c <= 0x309E) type3 |= C3_HIRAGANA | C3_FULLWIDTH;
		if ((c >= 0x4E00 && c <= 0x9FA5) || (c >= 0xF900 && c <= 0xFA2D)) type3 |= C3_IDEOGRAPH;
		if ((c >= 0xFF01 && c <= 0xFF5E) || (c >= 0xFFE0 && c <= 0xFFE6) || (c >= 0x3100 && c <= 0x312F)) type3 |= C3_FULLWIDTH;
		if ((c >= 0xFF61 && c <= 0xFFDC) || (c >= 0xFFE8 && c <= 0xFFEE)) type3 |= C3_HALFWIDTH;
		if (c >= 0xFF66 && c <= 0xFF9F) type3 |= C3_KATAKANA;
		*chartype++ = type3;
	}
	return TRUE;
}

/******************************************************************************
 *           GetStringTypeW    (KERNEL32.@)
 *
 * See GetStringTypeA.
 */
/* MAKE_EXPORT GetStringTypeW_new=GetStringTypeW */
BOOL WINAPI GetStringTypeW_new( DWORD type, LPCWSTR src, INT count, LPWORD chartype )
{
	if (count == -1) count = strlenW(src) + 1;
	switch(type)
	{
	case CT_CTYPE1:
		while (count--) *chartype++ = get_char_typeW( *src++ ) & 0xfff;
		break;
	case CT_CTYPE2:
		while (count--) *chartype++ = get_char_typeW( *src++ ) >> 12;
		break;
	case CT_CTYPE3:
	{
		//use implementation from SHLWAPI - ordinal 35
		HMODULE hShlwapi = GetModuleHandle("SHLWAPI.DLL");
		BOOL (WINAPI *GetStringType3ExW)(LPCWSTR, INT, LPWORD);
		if (!hShlwapi)
			hShlwapi = LoadLibrary("SHLWAPI.DLL");
		if (!hShlwapi)
		{
			SetLastError( ERROR_INVALID_PARAMETER );
			return FALSE;
		}
		/* win95 port: GetStringType3ExW is SHLWAPI's ordinal-only export #35 (SHLWAPI 5.0 of Windows 98 SE, the
		 * SHLWAPI of Internet Explorer 5 on Windows 95). Windows 95's own SHLWAPI 4.70 has PathGetArgsW at #35;
		 * called with these three arguments it faults and leaves the stack 8 bytes off (Inno Setup 5.3 in the NT
		 * modes; verify/k98ct3.c). When #35 has a name it is not GetStringType3ExW, and the construction from the
		 * CT_CTYPE1 data (Wine's) answers instead. */
		if (k95_is_win95() && shlwapi_ordinal_named(hShlwapi, 35))
			return ctype3_from_ctype1(src, count, chartype);
		GetStringType3ExW = (BOOL (WINAPI*)(LPCWSTR, INT, LPWORD)) 
				kexGetProcAddress(hShlwapi, (LPSTR) 35);
		return GetStringType3ExW(src, count, chartype);
	}
	default:
		SetLastError( ERROR_INVALID_PARAMETER );
		return FALSE;
	}
	return TRUE;
}


/******************************************************************************
 *           GetStringTypeExW    (KERNEL32.@)
 *
 * See GetStringTypeExA.
 */
/* MAKE_EXPORT GetStringTypeExW_new=GetStringTypeExW */
BOOL WINAPI GetStringTypeExW_new( LCID locale, DWORD type, LPCWSTR src, INT count, LPWORD chartype )
{
	/* locale is ignored for Unicode */
	return GetStringTypeW_new( type, src, count, chartype );
}

/*************************************************************************
 *           LCMapStringW    (KERNEL32.@)
 *
 * See LCMapStringA.
 */
/* MAKE_EXPORT LCMapStringW_new=LCMapStringW */
INT WINAPI LCMapStringW_new(LCID lcid, DWORD flags, LPCWSTR src, INT srclen,
                            LPWSTR dst, INT dstlen)
{
	LPWSTR dst_ptr;

	if (!src || !srclen || dstlen < 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}

	/* mutually exclusive flags */
	if ((flags & (LCMAP_LOWERCASE | LCMAP_UPPERCASE)) == (LCMAP_LOWERCASE | LCMAP_UPPERCASE) ||
		(flags & (LCMAP_HIRAGANA | LCMAP_KATAKANA)) == (LCMAP_HIRAGANA | LCMAP_KATAKANA) ||
		(flags & (LCMAP_HALFWIDTH | LCMAP_FULLWIDTH)) == (LCMAP_HALFWIDTH | LCMAP_FULLWIDTH) ||
		(flags & (LCMAP_TRADITIONAL_CHINESE | LCMAP_SIMPLIFIED_CHINESE)) == (LCMAP_TRADITIONAL_CHINESE | LCMAP_SIMPLIFIED_CHINESE))
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return 0;
	}

	if (!dstlen) dst = NULL;

	lcid = ConvertDefaultLocale(lcid);

	if (flags & LCMAP_SORTKEY)
	{
		INT ret;
		if (src == dst)
		{
			SetLastError(ERROR_INVALID_FLAGS);
			return 0;
		}

		if (srclen < 0) srclen = strlenW(src);

		TRACE("(0x%04x,0x%08x,%s,%d,%p,%d)\n",
			  lcid, flags, debugstr_wn(src, srclen), srclen, dst, dstlen);

		ret = wine_get_sortkey(flags, src, srclen, (BYTE *)dst, dstlen);
		if (ret == 0)
			SetLastError(ERROR_INSUFFICIENT_BUFFER);
		else
			ret++;
		return ret;
	}

	/* SORT_STRINGSORT must be used exclusively with LCMAP_SORTKEY */
	if (flags & SORT_STRINGSORT)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return 0;
	}

	if (srclen < 0) srclen = strlenW(src) + 1;

	TRACE("(0x%04x,0x%08x,%s,%d,%p,%d)\n",
		  lcid, flags, debugstr_wn(src, srclen), srclen, dst, dstlen);

	if (!dst) /* return required string length */
	{
		INT len;

		for (len = 0; srclen; src++, srclen--)
		{
			WCHAR wch = *src;
			/* tests show that win2k just ignores NORM_IGNORENONSPACE,
			 * and skips white space and punctuation characters for
			 * NORM_IGNORESYMBOLS.
			 */
			if ((flags & NORM_IGNORESYMBOLS) && (get_char_typeW(wch) & (C1_PUNCT | C1_SPACE)))
				continue;
			len++;
		}
		return len;
	}

	if (flags & LCMAP_UPPERCASE)
	{
		for (dst_ptr = dst; srclen && dstlen; src++, srclen--)
		{
			WCHAR wch = *src;
			if ((flags & NORM_IGNORESYMBOLS) && (get_char_typeW(wch) & (C1_PUNCT | C1_SPACE)))
				continue;
			*dst_ptr++ = toupperW(wch);
			dstlen--;
		}
	}
	else if (flags & LCMAP_LOWERCASE)
	{
		for (dst_ptr = dst; srclen && dstlen; src++, srclen--)
		{
			WCHAR wch = *src;
			if ((flags & NORM_IGNORESYMBOLS) && (get_char_typeW(wch) & (C1_PUNCT | C1_SPACE)))
				continue;
			*dst_ptr++ = tolowerW(wch);
			dstlen--;
		}
	}
	else
	{
		if (src == dst)
		{
			SetLastError(ERROR_INVALID_FLAGS);
			return 0;
		}
		for (dst_ptr = dst; srclen && dstlen; src++, srclen--)
		{
			WCHAR wch = *src;
			if ((flags & NORM_IGNORESYMBOLS) && (get_char_typeW(wch) & (C1_PUNCT | C1_SPACE)))
				continue;
			*dst_ptr++ = wch;
			dstlen--;
		}
	}

	if (srclen)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}

	return dst_ptr - dst;
}

/*************************************************************************
 *           FoldStringW    (KERNEL32.@)
 *
 * See FoldStringA.
 */
/* MAKE_EXPORT FoldStringW_new=FoldStringW */
INT WINAPI FoldStringW_new(DWORD dwFlags, LPCWSTR src, INT srclen,
                       LPWSTR dst, INT dstlen)
{
	int ret;

	switch (dwFlags & (MAP_COMPOSITE|MAP_PRECOMPOSED|MAP_EXPAND_LIGATURES))
	{
	case 0:
		if (dwFlags)
		  break;
		/* Fall through for dwFlags == 0 */
	case MAP_PRECOMPOSED|MAP_COMPOSITE:
	case MAP_PRECOMPOSED|MAP_EXPAND_LIGATURES:
	case MAP_COMPOSITE|MAP_EXPAND_LIGATURES:
		SetLastError(ERROR_INVALID_FLAGS);
		return 0;
	}

	if (!src || !srclen || dstlen < 0 || (dstlen && !dst) || src == dst)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}

	ret = wine_fold_string(dwFlags, src, srclen, dst, dstlen);
	if (!ret)
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
	return ret;
}

/*************************************************************************
 *           FoldStringA    (KERNEL32.@)
 *
 * Map characters in a string.
 *
 * PARAMS
 *  dwFlags [I] Flags controlling chars to map (MAP_ constants from "winnls.h")
 *  src     [I] String to map
 *  srclen  [I] Length of src, or -1 if src is NUL terminated
 *  dst     [O] Destination for mapped string
 *  dstlen  [I] Length of dst, or 0 to find the required length for the mapped string
 *
 * RETURNS
 *  Success: The length of the string written to dst, including the terminating NUL. If
 *           dstlen is 0, the value returned is the same, but nothing is written to dst,
 *           and dst may be NULL.
 *  Failure: 0. Use GetLastError() to determine the cause.
 */
/* MAKE_EXPORT FoldStringA_new=FoldStringA */
INT WINAPI FoldStringA_new(DWORD dwFlags, LPCSTR src, INT srclen,
                       LPSTR dst, INT dstlen)
{
	INT ret = 0, srclenW = 0;
	WCHAR *srcW = NULL, *dstW = NULL;

	if (!src || !srclen || dstlen < 0 || (dstlen && !dst) || src == dst)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}

	srclenW = MultiByteToWideChar(CP_ACP, dwFlags & MAP_COMPOSITE ? MB_COMPOSITE : 0,
								  src, srclen, NULL, 0);
	srcW = (WCHAR*) HeapAlloc(GetProcessHeap(), 0, srclenW * sizeof(WCHAR));

	if (!srcW)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		goto FoldStringA_exit;
	}

	MultiByteToWideChar(CP_ACP, dwFlags & MAP_COMPOSITE ? MB_COMPOSITE : 0,
						src, srclen, srcW, srclenW);

	dwFlags = (dwFlags & ~MAP_PRECOMPOSED) | MAP_FOLDCZONE;

	ret = FoldStringW_new(dwFlags, srcW, srclenW, NULL, 0);
	if (ret && dstlen)
	{
		dstW = (WCHAR*) HeapAlloc(GetProcessHeap(), 0, ret * sizeof(WCHAR));

		if (!dstW)
		{
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			goto FoldStringA_exit;
		}

		ret = FoldStringW_new(dwFlags, srcW, srclenW, dstW, ret);
		if (!WideCharToMultiByte(CP_ACP, 0, dstW, ret, dst, dstlen, NULL, NULL))
		{
			ret = 0;
			SetLastError(ERROR_INSUFFICIENT_BUFFER);
		}
	}

	HeapFree(GetProcessHeap(), 0, dstW);

FoldStringA_exit:
	HeapFree(GetProcessHeap(), 0, srcW);
	return ret;
}

/*************************************************************************
 *           lstrcmpW    (KERNEL32.@)
 *
 * See lstrcmpA.
 */
/* MAKE_EXPORT lstrcmpW_new=lstrcmpW */
int WINAPI lstrcmpW_new(LPCWSTR str1, LPCWSTR str2)
{
	int ret;

	if ((str1 == NULL) && (str2 == NULL)) return 0;
	if (str1 == NULL) return -1;
	if (str2 == NULL) return 1;

	ret = CompareStringW_new(GetThreadLocale(), 0, str1, -1, str2, -1);
	if (ret) ret -= 2;

	return ret;
}

/*************************************************************************
 *           lstrcmpiW    (KERNEL32.@)
 *
 * See lstrcmpiA.
 */
/* MAKE_EXPORT lstrcmpiW_new=lstrcmpiW */
int WINAPI lstrcmpiW_new(LPCWSTR str1, LPCWSTR str2)
{
	int ret;

	if ((str1 == NULL) && (str2 == NULL)) return 0;
	if (str1 == NULL) return -1;
	if (str2 == NULL) return 1;

	ret = CompareStringW_new(GetThreadLocale(), NORM_IGNORECASE, str1, -1, str2, -1);
	if (ret) ret -= 2;

	return ret;
}
