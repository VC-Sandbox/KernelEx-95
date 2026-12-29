/*
 *  KernelEx
 *  Copyright (C) 2026, the KernelEx-95 authors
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

/*
 * EnumDisplaySettingsW / EnumDisplaySettingsExW
 *
 * Unicows.dll (1.0 and 1.1) takes the caller's dmDriverExtra for the size of a private part behind the structure
 * and copies that much back. NT gives display modes without a private part, whatever the field held before, so
 * programs leave it unset: PowerPoint 2003 did in its slide show, 24 KB were written over its stack. Here the A
 * function always gets a structure of our own with dmDriverExtra 0, and only the public part is converted.
 */

#include <windows.h>
#include <string.h>
#include "kexcoresdk.h"
#include "common.h"

/* both structures are the same but for the two names: device name, block 1, form name, block 2 */
#define BLOCK1(dm)	((BYTE*)&(dm)->dmSpecVersion)
#define BLOCK1_SIZE	(FIELD_OFFSET(DEVMODEA, dmFormName) - FIELD_OFFSET(DEVMODEA, dmSpecVersion))
#define BLOCK2(dm)	((BYTE*)&(dm)->dmLogPixels)
#define BLOCK2_W	FIELD_OFFSET(DEVMODEW, dmLogPixels)
#define BLOCK2_A	FIELD_OFFSET(DEVMODEA, dmLogPixels)
/* the structure may end behind dmDisplayFrequency; what came later is optional */
#define SHORTEST_W	(FIELD_OFFSET(DEVMODEW, dmDisplayFrequency) + sizeof(DWORD))

typedef BOOL (WINAPI *EDSA)(LPCSTR, DWORD, LPDEVMODEA);
typedef BOOL (WINAPI *EDSEXA)(LPCSTR, DWORD, LPDEVMODEA, DWORD);

static void devmode_out(const DEVMODEA* a, LPDEVMODEW w)
{
	DEVMODEW t;
	DWORD size = sizeof(DEVMODEW), have = a->dmSize;

	memset(&t, 0, sizeof(t));
	MultiByteToWideChar(CP_ACP, 0, (LPCSTR)a->dmDeviceName, CCHDEVICENAME, (LPWSTR)t.dmDeviceName, CCHDEVICENAME);
	memcpy(BLOCK1(&t), BLOCK1(a), BLOCK1_SIZE);
	MultiByteToWideChar(CP_ACP, 0, (LPCSTR)a->dmFormName, CCHFORMNAME, (LPWSTR)t.dmFormName, CCHFORMNAME);
	if (have <= BLOCK2_A || have > sizeof(DEVMODEA))
		have = sizeof(DEVMODEA);
	memcpy(BLOCK2(&t), BLOCK2(a), have - BLOCK2_A);
	/* never more than a caller with an older, shorter structure has room for */
	if (w->dmSize >= SHORTEST_W && w->dmSize < size)
		size = w->dmSize;
	t.dmSize = (WORD)min(size, have - BLOCK2_A + BLOCK2_W);
	t.dmDriverExtra = 0;
	memcpy(w, &t, size);
}

static BOOL enum_settings(LPCWSTR device, DWORD mode, LPDEVMODEW dm, DWORD flags, BOOL ex)
{
	DEVMODEA a;
	LPSTR deviceA;
	BOOL ret;
	/* asked for each time: on Windows 95 this is KernelEx's own A function */
	FARPROC fn = GetProcAddress(GetModuleHandleA("USER32.DLL"), ex ? "EnumDisplaySettingsExA" : "EnumDisplaySettingsA");

	if (!fn)
	{
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	STACK_WtoA(device, deviceA);
	memset(&a, 0, sizeof(a));
	a.dmSize = sizeof(a);
	ret = ex ? ((EDSEXA)fn)(deviceA, mode, &a, flags) : ((EDSA)fn)(deviceA, mode, &a);
	if (ret && dm)
		devmode_out(&a, dm);
	return ret;
}

/* MAKE_EXPORT EnumDisplaySettingsW_new=EnumDisplaySettingsW */
BOOL WINAPI EnumDisplaySettingsW_new(LPCWSTR device, DWORD mode, LPDEVMODEW dm)
{
	return enum_settings(device, mode, dm, 0, FALSE);
}

/* MAKE_EXPORT EnumDisplaySettingsExW_new=EnumDisplaySettingsExW */
BOOL WINAPI EnumDisplaySettingsExW_new(LPCWSTR device, DWORD mode, LPDEVMODEW dm, DWORD flags)
{
	return enum_settings(device, mode, dm, flags, TRUE);
}
