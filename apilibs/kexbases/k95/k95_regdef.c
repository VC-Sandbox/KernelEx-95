/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Typed default values in the registry. Windows 98 stores a key's default (unnamed) value with any type:
 *  RegSetValueEx(key, "" or NULL, REG_DWORD/REG_BINARY/REG_EXPAND_SZ/REG_MULTI_SZ/..., ...) succeeds and
 *  RegQueryValueEx/RegEnumValue give the type and data back. Windows 95's registry keeps only a string there and
 *  refuses the call with ERROR_INVALID_PARAMETER (Real Alternative 2.0.1's setup stops: "RegSetValueEx failed; code
 *  87"). Storing the data as REG_SZ instead is no way out: both systems cut REG_SZ data at the first zero byte.
 *
 *  Emulation, Windows 95 only, for programs KernelEx runs: a typed default value lives in the same key as a named
 *  value K95_REG_DEFAULT ("KernelEx.DefaultValue") with its own type and data - 95 stores any type under a name.
 *    RegSetValueExA/W, default name, type other than REG_SZ -> the named value is written and 95's own (string)
 *                       default is deleted, so the key has one default as on 98
 *                       (Advapi32/RegSetValueExA_fix.c calls k95_reg_set_default; RegSetValueExW goes through it)
 *    ... REG_SZ          -> 95's own default as before; a named value of an earlier typed default is deleted
 *    RegSetValueA        -> 95's own; the subkey's named value is deleted
 *    RegQueryValueExA/W, default name -> the named value when there is one, else 95's own default
 *    RegEnumValueA/W     -> the named value is listed with an empty name (at its own place in 95's order)
 *    RegDeleteValueA, default name -> both are deleted
 *    RegQueryInfoKeyA    -> the longest value name leaves the named value out (the count is right: it stands for
 *                           the default, and 95's own default was deleted when it was written)
 *  Limits (WIN95.md): programs that KernelEx does not run (REGEDIT, the shell, 95's own components) see the named
 *  value as it is: REGEDIT shows and exports "KernelEx.DefaultValue"=dword:... where 98's REGEDIT shows (Default),
 *  and a .reg file with @=dword:... is still refused by 95's REGEDIT. RegQueryValueA (the old function) reads only
 *  95's string default. A string default written later by such a program leaves the named value, which then still
 *  wins. The W functions MSLU serves (RegDeleteValueW, RegQueryInfoKeyW, RegSetValueW, RegQueryMultipleValuesW) are
 *  not covered here.
 *  Probe: verify/k98regd.c.
 */

#include "k95.h"
#include <string.h>

#define K95_REG_DEFAULT "KernelEx.DefaultValue"

static BOOL is_default(LPCSTR name)
{
	return !name || !name[0];
}

/* RegSetValueExA with the default name on Windows 95 (the caller has checked lpData/cbData and replaced a NULL
 * lpData of a string type by "") */
extern "C" LONG k95_reg_set_default(HKEY hKey, LPCSTR lpValueName, DWORD Reserved, DWORD dwType, CONST BYTE* lpData,
	DWORD cbData)
{
	LONG r;
	if (dwType == REG_SZ)
	{
		r = RegSetValueExA(hKey, lpValueName, Reserved, dwType, lpData, cbData);
		if (r == ERROR_SUCCESS)
			RegDeleteValueA(hKey, K95_REG_DEFAULT);
		return r;
	}
	r = RegSetValueExA(hKey, K95_REG_DEFAULT, Reserved, dwType, lpData ? lpData : (CONST BYTE*) "", cbData);
	if (r == ERROR_SUCCESS)
		RegDeleteValueA(hKey, "");
	return r;
}

/* also called by RegQueryValueExW (Advapi32/uniadvapi32.c) on all systems */
K95API("ADVAPI32", LONG, RegQueryValueExA, 24, (HKEY hKey, LPCSTR lpValueName, LPDWORD lpReserved, LPDWORD lpType,
	LPBYTE lpData, LPDWORD lpcbData))
{
	if (is_default(lpValueName) && k95_is_win95())
	{
		LONG r = RegQueryValueExA(hKey, K95_REG_DEFAULT, lpReserved, lpType, lpData, lpcbData);
		if (r != ERROR_FILE_NOT_FOUND)
			return r;
	}
	return RegQueryValueExA(hKey, lpValueName, lpReserved, lpType, lpData, lpcbData);
}

/* also called by RegEnumValueW (Advapi32/uniadvapi32.c) on all systems */
K95API("ADVAPI32", LONG, RegEnumValueA, 32, (HKEY hKey, DWORD dwIndex, LPSTR lpValueName, LPDWORD lpcValueName,
	LPDWORD lpReserved, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData))
{
	char name[sizeof(K95_REG_DEFAULT) + 1];
	DWORD n = sizeof(name);
	LONG r;
	/* only a name of the right length can be the named value; a longer one gives ERROR_MORE_DATA here */
	if (!k95_is_win95() || RegEnumValueA(hKey, dwIndex, name, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS ||
			lstrcmpiA(name, K95_REG_DEFAULT))
		return RegEnumValueA(hKey, dwIndex, lpValueName, lpcValueName, lpReserved, lpType, lpData, lpcbData);
	if (!lpValueName || !lpcValueName)
		return ERROR_INVALID_PARAMETER;
	n = sizeof(name);
	r = RegEnumValueA(hKey, dwIndex, name, &n, lpReserved, lpType, lpData, lpcbData);
	if (r == ERROR_SUCCESS || r == ERROR_MORE_DATA)
	{
		if (*lpcValueName < 1)
			return ERROR_MORE_DATA;
		lpValueName[0] = 0;
		*lpcValueName = 0;
	}
	return r;
}

K95API("ADVAPI32", LONG, RegDeleteValueA, 8, (HKEY hKey, LPCSTR lpValueName))
{
	LONG r = RegDeleteValueA(hKey, lpValueName);
	if (is_default(lpValueName) && k95_is_win95() && RegDeleteValueA(hKey, K95_REG_DEFAULT) == ERROR_SUCCESS)
		r = ERROR_SUCCESS;
	return r;
}

K95API("ADVAPI32", LONG, RegSetValueA, 20, (HKEY hKey, LPCSTR lpSubKey, DWORD dwType, LPCSTR lpData, DWORD cbData))
{
	LONG r = RegSetValueA(hKey, lpSubKey, dwType, lpData, cbData);
	HKEY k;
	if (r != ERROR_SUCCESS || !k95_is_win95())
		return r;
	if (!lpSubKey || !lpSubKey[0])
		RegDeleteValueA(hKey, K95_REG_DEFAULT);
	else if (RegOpenKeyExA(hKey, lpSubKey, 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS)
	{
		RegDeleteValueA(k, K95_REG_DEFAULT);
		RegCloseKey(k);
	}
	return r;
}

K95API("ADVAPI32", LONG, RegQueryInfoKeyA, 48, (HKEY hKey, LPSTR lpClass, LPDWORD lpcClass, LPDWORD lpReserved,
	LPDWORD lpcSubKeys, LPDWORD lpcMaxSubKeyLen, LPDWORD lpcMaxClassLen, LPDWORD lpcValues, LPDWORD lpcMaxValueNameLen,
	LPDWORD lpcMaxValueLen, LPDWORD lpcbSecurityDescriptor, PFILETIME lpftLastWriteTime))
{
	LONG r = RegQueryInfoKeyA(hKey, lpClass, lpcClass, lpReserved, lpcSubKeys, lpcMaxSubKeyLen, lpcMaxClassLen, lpcValues,
		lpcMaxValueNameLen, lpcMaxValueLen, lpcbSecurityDescriptor, lpftLastWriteTime);
	if (r == ERROR_SUCCESS && lpcMaxValueNameLen && *lpcMaxValueNameLen >= sizeof(K95_REG_DEFAULT) - 1 &&
			k95_is_win95() && RegQueryValueExA(hKey, K95_REG_DEFAULT, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
	{
		/* the longest name without the named value */
		char name[1024];
		DWORD i, n, longest = 0;
		LONG e;
		for (i = 0 ; ; i++)
		{
			n = sizeof(name);
			if ((e = RegEnumValueA(hKey, i, name, &n, NULL, NULL, NULL, NULL)) != ERROR_SUCCESS)
				break;
			if (!lstrcmpiA(name, K95_REG_DEFAULT))
				continue;
			n = lstrlenA(name);
			if (n > longest)
				longest = n;
		}
		if (e == ERROR_NO_MORE_ITEMS)   /* else (a name longer than the buffer) 95's answer stays */
			*lpcMaxValueNameLen = longest;
	}
	return r;
}
