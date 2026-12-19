/*
 *  KernelEx
 *  Copyright (C) 2009, Xeno86
 *
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 *
 *  KernelEx is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

#include <windows.h>
#include "kexcoresdk.h"
#include "../k95/k95utf.h"
#include "../k95/k95cp.h"

#ifndef CP_THREAD_ACP
#define CP_THREAD_ACP 3
#endif

#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x0080
#endif

/* CP_ACP / CP_THREAD_ACP / CP_OEMCP as the code page number (as k95cp_find resolves them) */
static UINT k95_real_cp(UINT cp)
{
	return (cp == CP_ACP || cp == CP_THREAD_ACP) ? GetACP() : cp == CP_OEMCP ? GetOEMCP() : cp;
}

/* MAKE_EXPORT WideCharToMultiByte_new=WideCharToMultiByte */
int WINAPI WideCharToMultiByte_new(
	UINT CodePage,
	DWORD dwFlags,
	LPCWSTR lpWideCharStr,
	int cchWideChar,
	LPSTR lpMultiByteStr,
	int cchMultiByte,
	LPCSTR lpDefaultChar,
	LPBOOL lpUsedDefaultChar
	)
{
	if (CodePage == CP_THREAD_ACP)
		CodePage = CP_ACP;
	else if (CodePage == CP_UTF8 || CodePage == CP_UTF7)
	{
		dwFlags &= ~WC_ERR_INVALID_CHARS;
		/* win95 port: Windows 95's KERNEL32 has neither code page - convert as Windows 98 does (k95/k95utf.c) */
		if ((kexGetVersion() & 0x8000ffff) == 0x80000004)
		{
			unsigned err;
			int r = k95utf_w2m(CodePage, dwFlags, (const unsigned short*) lpWideCharStr, cchWideChar,
					lpMultiByteStr, cchMultiByte, lpDefaultChar != NULL, lpUsedDefaultChar != NULL, &err);
			if (err)
				SetLastError(err);
			return r;
		}
	}
	/* win95 port: Windows 98 SE's single-byte code pages (k95/k95cp.c); MB/WC_COMPOSITECHECK for a code page
	 * Windows 95 has stays the system's */
	if ((kexGetVersion() & 0x8000ffff) == 0x80000004)
	{
		int idx = k95cp_find(CodePage);
		if (idx >= 0 && !((dwFlags & WC_COMPOSITECHECK) && IsValidCodePage(k95_real_cp(CodePage))))
		{
			unsigned err;
			int used = 0;
			int r = k95cp_w2m(idx, CodePage, dwFlags, (const unsigned short*) lpWideCharStr, cchWideChar,
					lpMultiByteStr, cchMultiByte, lpDefaultChar, lpUsedDefaultChar ? &used : NULL, &err);
			if (r != -2)
			{
				if (err)
					SetLastError(err);
				if (lpUsedDefaultChar)
					*lpUsedDefaultChar = used;
				return r;
			}
		}
	}
	return WideCharToMultiByte(CodePage, dwFlags, lpWideCharStr, cchWideChar, 
		lpMultiByteStr, cchMultiByte, lpDefaultChar, lpUsedDefaultChar);
}

/* MAKE_EXPORT MultiByteToWideChar_new=MultiByteToWideChar */
int WINAPI MultiByteToWideChar_new(
	UINT CodePage,
	DWORD dwFlags,
	LPCSTR lpMultiByteStr,
	int cchMultiByte,
	LPWSTR lpWideCharStr,
	int cchWideChar
	)
{
	if (CodePage == CP_THREAD_ACP)
		CodePage = CP_ACP;
	else if (CodePage == CP_UTF8 || CodePage == CP_UTF7)
	{
		dwFlags &= ~MB_ERR_INVALID_CHARS;
		/* win95 port: see WideCharToMultiByte_new */
		if ((kexGetVersion() & 0x8000ffff) == 0x80000004)
		{
			unsigned err;
			int r = k95utf_m2w(CodePage, dwFlags, lpMultiByteStr, cchMultiByte, (unsigned short*) lpWideCharStr,
					cchWideChar, &err);
			if (err)
				SetLastError(err);
			return r;
		}
	}
	/* win95 port: see WideCharToMultiByte_new */
	if ((kexGetVersion() & 0x8000ffff) == 0x80000004)
	{
		int idx = k95cp_find(CodePage);
		if (idx >= 0 && !((dwFlags & MB_COMPOSITE) && IsValidCodePage(k95_real_cp(CodePage))))
		{
			unsigned err;
			int r = k95cp_m2w(idx, CodePage, dwFlags, lpMultiByteStr, cchMultiByte,
					(unsigned short*) lpWideCharStr, cchWideChar, &err);
			if (r != -2)
			{
				if (err)
					SetLastError(err);
				return r;
			}
		}
	}
	return MultiByteToWideChar(CodePage, dwFlags, lpMultiByteStr, cchMultiByte,
		lpWideCharStr, cchWideChar);
}
