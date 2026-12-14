/*
 *  KernelEx
 *  Copyright (C) 2011, Xeno86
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
#include "../k95/k95.h"

/* MAKE_EXPORT RegSetValueExA_fix=RegSetValueExA */
LONG WINAPI RegSetValueExA_fix(
	HKEY hKey,
	LPCSTR lpValueName,
	DWORD Reserved,
	DWORD dwType,
	CONST BYTE *lpData,
	DWORD cbData
)
{
	if (!lpData && cbData)
		return ERROR_INVALID_PARAMETER;

	if (dwType == REG_SZ || dwType == REG_EXPAND_SZ || dwType == REG_MULTI_SZ)
	{
		if (!lpData)
			lpData = (CONST BYTE*) "";
	}
	/* Windows 95 refuses other types without data (lpData NULL, cbData 0) with ERROR_INVALID_PARAMETER; 98 stores
	 * an empty value (measured with verify/k98regv.c). Opera 12's setup writes its OpenWithProgIDs values so. */
	else if (!lpData && k95_is_win95())
		lpData = (CONST BYTE*) "";
	
	if (!k95_is_win95())
		return RegSetValueExA(hKey, lpValueName, Reserved, dwType, lpData, cbData);
	/* Windows 95: RegNotifyChangeKeyValue's LAST_SET watches are told of every write, as 98's VMM signals them also
	 * for data written again unchanged (k95/k95_regnotify.c) */
	LONG r = RegSetValueExA(hKey, lpValueName, Reserved, dwType, lpData, cbData);
	if (r == ERROR_SUCCESS)
		k95_rn_written(hKey, FALSE);
	return r;
}
