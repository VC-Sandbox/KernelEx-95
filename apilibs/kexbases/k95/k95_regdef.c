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
 *    RegSetValueExA/W, default name, type other than REG_SZ -> the named value is written; 95's own (string) default
 *                       stays where it is (an empty one is written first when the key lists none): 98 replaces its
 *                       default in place, so it keeps the default's place in the enumeration
 *                       (Advapi32/RegSetValueExA_fix.c calls k95_reg_set_default; RegSetValueExW goes through it)
 *    ... REG_SZ          -> 95's own default as before; a named value of an earlier typed default is deleted
 *    RegSetValueA        -> 95's own; the (sub)key's named value is deleted
 *    RegQueryValueExA/W, default name -> the named value when there is one, else 95's own default
 *    RegEnumValueA/W     -> the named value is listed with an empty name at the place of 95's own default value
 *                           when 95 lists one, else at its own place; 95's default and the named value themselves are
 *                           left out
 *    RegQueryValueA      -> a (sub)key's typed default: its data and length, as 98 gives them
 *    RegQueryMultipleValuesA -> with a typed default among the names, read through RegQueryValueExA above
 *    RegDeleteValueA, default name -> both are deleted
 *    RegQueryInfoKeyA    -> value count, longest name and longest data as RegEnumValueA above lists the values
 *  Measured on 98 SE with verify/k98regd.c: 98's order is "first", default, "second" for a default written between
 *  them, also after it became typed; RegQueryValueA gives the typed data ("xV4", length 4 for a DWORD);
 *  RegQueryMultipleValuesA gives type, length and total of the typed value.
 *  Limits (WIN95.md): programs that KernelEx does not run (REGEDIT, the shell, 95's own components) see the named
 *  value and 95's own (old) string default as they are: REGEDIT shows and exports "KernelEx.DefaultValue"=dword:...
 *  where 98's REGEDIT shows (Default), and a .reg file with @=dword:... is still refused by 95's REGEDIT. A string
 *  default written later by such a program leaves the named value, which then still wins. The W functions MSLU
 *  serves (RegDeleteValueW, RegQueryInfoKeyW, RegSetValueW, RegQueryValueW, RegQueryMultipleValuesW) are not
 *  covered here.
 *  Probe: verify/k98regd.c.
 */

#include "k95.h"
#include "k95regbig.h"
#include <string.h>

#define K95_REG_DEFAULT "KernelEx.DefaultValue"

static BOOL is_default(LPCSTR name)
{
	return !name || !name[0];
}

/* a key with a typed default: where its named value (*named) and 95's own default value "" (*def, -1 when 95 lists none)
 * stand in RegEnumValueA's order; FALSE when the key has no named value */
static BOOL find_default(HKEY hKey, DWORD* named, DWORD* def)
{
	char name[sizeof(K95_REG_DEFAULT) + 1];
	DWORD i, n;
	LONG r;
	BOOL found = FALSE;
	if (RegQueryValueExA(hKey, K95_REG_DEFAULT, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
		return FALSE;
	*def = (DWORD) -1;
	for (i = 0 ; ; i++)
	{
		n = sizeof(name);
		r = RegEnumValueA(hKey, i, name, &n, NULL, NULL, NULL, NULL);
		if (r == ERROR_MORE_DATA)   /* a longer name: neither */
			continue;
		if (r != ERROR_SUCCESS)
			break;
		if (!name[0])
			*def = i;
		else if (!lstrcmpiA(name, K95_REG_DEFAULT))
		{
			*named = i;
			found = TRUE;
		}
	}
	return found;
}

/* RegEnumValueA lists a default value of 95's own (empty name) */
static BOOL lists_default(HKEY hKey)
{
	char name[2];
	DWORD i, n;
	LONG r;
	for (i = 0 ; ; i++)
	{
		n = sizeof(name);
		r = RegEnumValueA(hKey, i, name, &n, NULL, NULL, NULL, NULL);
		if (r == ERROR_SUCCESS && !name[0])
			return TRUE;
		if (r != ERROR_SUCCESS && r != ERROR_MORE_DATA)
			return FALSE;
	}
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
	/* 95's own default stays where it is: it keeps the default's place in the enumeration, as 98 replaces its
	 * default in place (measured with verify/k98regd.c). A key that lists no default of 95's own gets an empty one
	 * first, so a later string default takes that place too (98 writes it where the typed one was). */
	if (RegQueryValueExA(hKey, K95_REG_DEFAULT, NULL, NULL, NULL, NULL) != ERROR_SUCCESS && !lists_default(hKey))
		RegSetValueExA(hKey, "", 0, REG_SZ, (CONST BYTE*) "", 1);
	return RegSetValueExA(hKey, K95_REG_DEFAULT, Reserved, dwType, lpData ? lpData : (CONST BYTE*) "", cbData);
}

/* also called by RegQueryValueExW (Advapi32/uniadvapi32.c) on all systems */
/* VERREG (k95_verreg.c): the version values of HKLM\Software\Microsoft\Windows\CurrentVersion as Windows 98 SE
 * holds them, for a process in a Windows 98 or later mode */
extern "C" const char* k95_verreg_data(LPCSTR name);
extern "C" const char* k95_verreg_lookup(HKEY hKey, LPCSTR name);
extern "C" LONG k95_verreg_answer(const char* data, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData);
/* UserPreferencemask of HKCU\Control Panel\Desktop, missing on 95, as 98 SE's setup writes it (k95_syscolor.c) */
extern "C" BOOL k95_upmask_missing(HKEY hKey, LPCSTR name, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData, LONG* ret);

K95API("ADVAPI32", LONG, RegQueryValueExA, 24, (HKEY hKey, LPCSTR lpValueName, LPDWORD lpReserved, LPDWORD lpType,
	LPBYTE lpData, LPDWORD lpcbData))
{
	const char* v98;
	if (!lpReserved && (lpcbData || !lpData) && (v98 = k95_verreg_lookup(hKey, lpValueName)) != NULL)
		return k95_verreg_answer(v98, lpType, lpData, lpcbData);
	if (is_default(lpValueName) && k95_is_win95())
	{
		LONG r = RegQueryValueExA(hKey, K95_REG_DEFAULT, lpReserved, lpType, lpData, lpcbData);
		if (r != ERROR_FILE_NOT_FOUND)
			return r;
	}
	{
		LONG r = RegQueryValueExA(hKey, lpValueName, lpReserved, lpType, lpData, lpcbData), r98;
		if (r == ERROR_FILE_NOT_FOUND && !lpReserved && (lpcbData || !lpData) &&
				k95_upmask_missing(hKey, lpValueName, lpType, lpData, lpcbData, &r98))
			return r98;
		return r;
	}
}

/* also called by RegEnumValueW (Advapi32/uniadvapi32.c) on all systems.
 * With a typed default the named value is left out of the order and stands at the place of 95's own default value
 * when 95 lists one (the place 98 gives the default), else at its own place. */
static LONG enum_value(HKEY hKey, DWORD dwIndex, LPSTR lpValueName, LPDWORD lpcValueName, LPDWORD lpReserved,
	LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData);

K95API("ADVAPI32", LONG, RegEnumValueA, 32, (HKEY hKey, DWORD dwIndex, LPSTR lpValueName, LPDWORD lpcValueName,
	LPDWORD lpReserved, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData))
{
	/* VERREG: one of the version values of the CurrentVersion key - the name as 95 enumerates it, 98 SE's data */
	if (k95_is_win95() && lpValueName && lpcValueName && !lpReserved && (lpcbData || !lpData))
	{
		char name[32];
		DWORD n = sizeof(name);
		const char* v98;
		LONG r = enum_value(hKey, dwIndex, name, &n, NULL, NULL, NULL, NULL);
		if (r == ERROR_SUCCESS && k95_verreg_data(name) && (v98 = k95_verreg_lookup(hKey, name)) != NULL)
		{
			r = enum_value(hKey, dwIndex, lpValueName, lpcValueName, NULL, NULL, NULL, NULL);
			if (r != ERROR_SUCCESS)
				return r;
			return k95_verreg_answer(v98, lpType, lpData, lpcbData);
		}
	}
	return enum_value(hKey, dwIndex, lpValueName, lpcValueName, lpReserved, lpType, lpData, lpcbData);
}

static LONG enum_value(HKEY hKey, DWORD dwIndex, LPSTR lpValueName, LPDWORD lpcValueName, LPDWORD lpReserved,
	LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData)
{
	char name[sizeof(K95_REG_DEFAULT) + 1];
	DWORD n, named, def;
	LONG r;
	if (!k95_is_win95() || !find_default(hKey, &named, &def))
		return RegEnumValueA(hKey, dwIndex, lpValueName, lpcValueName, lpReserved, lpType, lpData, lpcbData);
	if (def != (DWORD) -1)
	{
		if (dwIndex >= named && dwIndex != (DWORD) -1)
			dwIndex++;
		if (dwIndex != def)
			return RegEnumValueA(hKey, dwIndex, lpValueName, lpcValueName, lpReserved, lpType, lpData, lpcbData);
	}
	else if (dwIndex != named)
		return RegEnumValueA(hKey, dwIndex, lpValueName, lpcValueName, lpReserved, lpType, lpData, lpcbData);
	if (!lpValueName || !lpcValueName)
		return ERROR_INVALID_PARAMETER;
	n = sizeof(name);
	r = RegEnumValueA(hKey, named, name, &n, lpReserved, lpType, lpData, lpcbData);
	if (r == ERROR_SUCCESS || r == ERROR_MORE_DATA)
	{
		if (*lpcValueName < 1)
			return ERROR_MORE_DATA;
		lpValueName[0] = 0;
		*lpcValueName = 0;
	}
	return r;
}

/* the old function reads a (sub)key's default value; 98 gives a typed default's data as it is, with its length */
K95API("ADVAPI32", LONG, RegQueryValueA, 16, (HKEY hKey, LPCSTR lpSubKey, LPSTR lpValue, PLONG lpcbValue))
{
	HKEY k = hKey;
	LONG r;
	DWORD n;
	lpSubKey = K95_REGNAME(lpSubKey);	/* one backslash at the end: k95_regname.c */
	if (!k95_is_win95() || !lpcbValue)
		return RegQueryValueA(hKey, lpSubKey, lpValue, lpcbValue);
	if (lpSubKey && lpSubKey[0] && RegOpenKeyExA(hKey, lpSubKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
		return RegQueryValueA(hKey, lpSubKey, lpValue, lpcbValue);
	n = (DWORD) *lpcbValue;
	r = RegQueryValueExA(k, K95_REG_DEFAULT, NULL, NULL, (LPBYTE) lpValue, &n);
	if (k != hKey)
		RegCloseKey(k);
	if (r == ERROR_FILE_NOT_FOUND)
		return RegQueryValueA(hKey, lpSubKey, lpValue, lpcbValue);
	if (r == ERROR_SUCCESS || r == ERROR_MORE_DATA)
		*lpcbValue = (LONG) n;
	return r;
}

/* with a typed default among the names: read each value through RegQueryValueExA above, packed one after the other
 * into the buffer as ADVAPI32 does; else 95's own */
K95API("ADVAPI32", LONG, RegQueryMultipleValuesA, 20, (HKEY hKey, PVALENTA val_list, DWORD num_vals, LPSTR lpValueBuf,
	LPDWORD ldwTotsize))
{
	DWORD i, total = 0, type, len;
	LONG r;
	BOOL typed = FALSE;
	if (k95_is_win95() && val_list && ldwTotsize &&
			RegQueryValueExA(hKey, K95_REG_DEFAULT, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
		for (i = 0 ; i < num_vals ; i++)
			if (is_default(val_list[i].ve_valuename))
				typed = TRUE;
	/* VERREG: a version value of the CurrentVersion key among the names - read through RegQueryValueExA above too */
	if (k95_is_win95() && val_list && ldwTotsize && !typed)
		for (i = 0 ; i < num_vals && !typed ; i++)
			if (k95_verreg_data(val_list[i].ve_valuename) && k95_verreg_lookup(hKey, val_list[i].ve_valuename))
				typed = TRUE;
	/* values in further records (k95_regbig.c): read one by one too */
	if (val_list && ldwTotsize && !typed)
		typed = k95_big_has(hKey);
	if (!typed)
		return RegQueryMultipleValuesA(hKey, val_list, num_vals, lpValueBuf, ldwTotsize);
	for (i = 0 ; i < num_vals ; i++)
	{
		len = 0;
		r = k95_RegQueryValueExA(hKey, val_list[i].ve_valuename, NULL, &type, NULL, &len);
		if (r != ERROR_SUCCESS)
			return r;
		val_list[i].ve_valuelen = len;
		val_list[i].ve_type = type;
		val_list[i].ve_valueptr = lpValueBuf ? (DWORD_PTR) (lpValueBuf + total) : 0;
		total += len;
	}
	if (!lpValueBuf || total > *ldwTotsize)
	{
		*ldwTotsize = total;
		return ERROR_MORE_DATA;
	}
	for (i = 0 ; i < num_vals ; i++)
	{
		len = val_list[i].ve_valuelen;
		r = k95_RegQueryValueExA(hKey, val_list[i].ve_valuename, NULL, &type, (LPBYTE) val_list[i].ve_valueptr, &len);
		if (r != ERROR_SUCCESS)
			return r;
	}
	*ldwTotsize = total;
	return ERROR_SUCCESS;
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
	LONG r;
	HKEY k;
	/* text above 64 KB was cut to its length's low 16 bits; 98 refuses text above 16384 bytes (verify/k98reg64.c) */
	if (dwType == REG_SZ && lpData && k95_is_win95() && !memchr(lpData, 0, 16384))
		return ERROR_INVALID_PARAMETER;
	lpSubKey = K95_REGNAME(lpSubKey);	/* one backslash at the end: k95_regname.c */
	r = RegSetValueA(hKey, lpSubKey, dwType, lpData, cbData);
	if (r == ERROR_OUTOFMEMORY && dwType == REG_SZ && lpData && k95_is_win95() &&
			RegCreateKeyA(hKey, lpSubKey, &k) == ERROR_SUCCESS)
	{
		/* a full key: another value makes room (k95_regbig.c) */
		r = RegSetValueExA(k, "", 0, REG_SZ, (CONST BYTE*) lpData, lstrlenA(lpData) + 1);
		RegCloseKey(k);
	}
	if (r != ERROR_SUCCESS || !k95_is_win95())
		return r;
	k95_rn_written(hKey, lpSubKey && *lpSubKey);	/* RegNotifyChangeKeyValue watches (k95_regnotify.c) */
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
	DWORD named, def;
	LONG r = RegQueryInfoKeyA(hKey, lpClass, lpcClass, lpReserved, lpcSubKeys, lpcMaxSubKeyLen, lpcMaxClassLen, lpcValues,
		lpcMaxValueNameLen, lpcMaxValueLen, lpcbSecurityDescriptor, lpftLastWriteTime);
	if (r == ERROR_SUCCESS && (lpcValues || lpcMaxValueNameLen || lpcMaxValueLen) && k95_is_win95() &&
			find_default(hKey, &named, &def))
	{
		/* the values as RegEnumValueA above lists them */
		char name[1024];
		/* a data buffer for the largest value: the length is then the stored one (with a smaller buffer
		 * ERROR_MORE_DATA left the name's length as it was given) */
		BYTE* data = (BYTE*) HeapAlloc(GetProcessHeap(), 0, 65536);
		DWORD i, n, d, longest = 0, longdata = 0;
		LONG e = ERROR_OUTOFMEMORY;
		for (i = 0 ; data ; i++)
		{
			n = sizeof(name);
			d = 65536;
			e = k95_RegEnumValueA(hKey, i, name, &n, NULL, NULL, data, &d);
			if (e != ERROR_SUCCESS)
				break;
			if (n > longest)
				longest = n;
			if (d > longdata)
				longdata = d;
		}
		if (data)
			HeapFree(GetProcessHeap(), 0, data);
		if (e == ERROR_NO_MORE_ITEMS)   /* else (a name longer than the buffer) 95's answer stays */
		{
			if (lpcValues)
				*lpcValues = i;
			if (lpcMaxValueNameLen)
				*lpcMaxValueNameLen = longest;
			if (lpcMaxValueLen)
				*lpcMaxValueLen = longdata;
		}
	}
	return r;
}
