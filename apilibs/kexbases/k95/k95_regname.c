/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Registry key names with a backslash at the end. Windows 98 ignores one backslash after a key name ("A\\" is A, "\\" the
 *  key itself). Windows 95 looks for a subkey with an empty name behind it: that works only while the key has subkeys;
 *  for a key without any it answers ERROR_FILE_NOT_FOUND, and RegCreateKeyEx reports an existing key as new. Office 2003's
 *  speech module opens "...\\CTF\\Sapilayr\\" to see whether it is set up; told "no" each time, it dropped the list of input
 *  methods while MSCTF was working on it, and Excel ended in PENUSA.DLL. Two backslashes stay ERROR_BADKEY, as on 98.
 *  Measured with verify/k98rkey.c. RegQueryValueA and RegSetValueA (k95_regdef.c) take their subkey names the same way.
 */

#include "k95.h"

LPCSTR k95_regname(LPCSTR name, char* buf)
{
	int i, last = -1, n;
	if (!name || !buf || !k95_is_win95())
		return name;
	n = lstrlenA(name);
	if (!n || name[n - 1] != '\\')
		return name;
	/* the byte may be the second half of a double-byte character, and it must be the only backslash there */
	for (i = 0 ; i < n ; i++)
	{
		if (IsDBCSLeadByte((BYTE) name[i]) && i + 1 < n)
			i++;
		else if (i == n - 1)
			break;
		else
			last = name[i] == '\\' ? i : last;
	}
	if (i != n - 1 || (last >= 0 && last == n - 2))
		return name;
	memcpy(buf, name, n - 1);
	buf[n - 1] = 0;
	return buf;
}

K95API("ADVAPI32", LONG, RegOpenKeyExA, 20, (HKEY hKey, LPCSTR lpSubKey, DWORD ulOptions, REGSAM samDesired, PHKEY phkResult))
{
	return RegOpenKeyExA(hKey, K95_REGNAME(lpSubKey), ulOptions, samDesired, phkResult);
}

K95API("ADVAPI32", LONG, RegOpenKeyA, 12, (HKEY hKey, LPCSTR lpSubKey, PHKEY phkResult))
{
	return RegOpenKeyA(hKey, K95_REGNAME(lpSubKey), phkResult);
}

K95API("ADVAPI32", LONG, RegCreateKeyExA, 36, (HKEY hKey, LPCSTR lpSubKey, DWORD Reserved, LPSTR lpClass, DWORD dwOptions,
		REGSAM samDesired, LPSECURITY_ATTRIBUTES lpSecurityAttributes, PHKEY phkResult, LPDWORD lpdwDisposition))
{
	return RegCreateKeyExA(hKey, K95_REGNAME(lpSubKey), Reserved, lpClass, dwOptions, samDesired, lpSecurityAttributes,
			phkResult, lpdwDisposition);
}

K95API("ADVAPI32", LONG, RegCreateKeyA, 12, (HKEY hKey, LPCSTR lpSubKey, PHKEY phkResult))
{
	return RegCreateKeyA(hKey, K95_REGNAME(lpSubKey), phkResult);
}

K95API("ADVAPI32", LONG, RegDeleteKeyA, 8, (HKEY hKey, LPCSTR lpSubKey))
{
	return RegDeleteKeyA(hKey, K95_REGNAME(lpSubKey));
}
