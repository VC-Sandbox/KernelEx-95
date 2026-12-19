/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  VERREG: the Windows version values in HKLM\Software\Microsoft\Windows\CurrentVersion, as a program in a Windows 98
 *  (or later) KernelEx mode expects them.
 *
 *  KernelEx's Windows 98 SE mode makes GetVersion/GetVersionEx answer 4.10.2222, but on Windows 95 the registry key
 *  still says VersionNumber "4.00.1111", Version "Windows 95", SubVersionNumber " C" (OSR2.5), ProductName
 *  "Microsoft Windows 95". Setups that read these values (XP Codec Pack 2.5.0's NSIS script: "Windows 98 or newer
 *  needed!") refuse 95 in Windows 98 mode. On Windows 98 SE every program reads 98's values, whatever its mode.
 *
 *  So, on Windows 95 only, for a process whose EXE gets another version than Windows 95's through its KernelEx mode
 *  (kexK95ExeVersion: any mode but the default and Windows 95 mode), RegQueryValueExA/W, RegEnumValueA/W and
 *  RegQueryMultipleValuesA answer these four values of that key with stock Windows 98 SE's data (measured from a
 *  pristine 98 SE registry: private snapshot snap_n2_uninstalled98_reg.txt; REG_SZ on both systems):
 *      VersionNumber "4.10.2222", Version "Windows 98", SubVersionNumber " A ", ProductName "Microsoft Windows 98".
 *  Nothing is written: the stored values stay 95's, REGEDIT, 95's own components, programs in the default or Windows
 *  95 mode and programs KernelEx does not run read 95's values as before. Windows 98/ME are not affected (the k95
 *  functions are only in the Windows 95 tables, and each checks k95_is_win95()).
 *
 *  Which key a handle is: 9x key handles cannot be compared or asked for their name, so the key is recognised by
 *  its contents - the same counts and longest lengths (RegQueryInfoKeyA) as a handle opened here to
 *  HKLM\Software\Microsoft\Windows\CurrentVersion, and the same data for VersionNumber, ProductId,
 *  FirstInstallDateTime and SystemRoot (each one the real key has). A copy of the key elsewhere with all of that
 *  equal would be taken for it.
 *  Not covered: reads that do not go through kexbases (SHLWAPI's SHGetValue/SHQueryValueEx call ADVAPI32 from the
 *  shared arena, so they give 95's values), a remote registry.
 *  Probe: verify/k98verr.c.
 */

#include "k95.h"
#include "kexcoresdk.h"
#include <string.h>

static const struct { const char* name; const char* data; } verreg98[] =
{
	{ "VersionNumber",    "4.10.2222" },
	{ "Version",          "Windows 98" },
	{ "SubVersionNumber", " A " },
	{ "ProductName",      "Microsoft Windows 98" },
};

#define CV_PATH "Software\\Microsoft\\Windows\\CurrentVersion"

/* 98 SE's data for a value name of the version set, else NULL (no registry or version call: cheap) */
extern "C" const char* k95_verreg_data(LPCSTR name)
{
	unsigned i;
	if (!name || !name[0])
		return NULL;
	for (i = 0 ; i < sizeof(verreg98) / sizeof(verreg98[0]) ; i++)
		if (!lstrcmpiA(name, verreg98[i].name))
			return verreg98[i].data;
	return NULL;
}

/* the process's EXE sees another Windows than 95 through its KernelEx mode (Windows 98 SE, ME, the NT modes): on
 * Windows 98 SE such a program reads 98's values */
static BOOL view98(void)
{
	DWORD v;
	if (!k95_is_win95())
		return FALSE;
	v = kexK95ExeVersion();
	return LOWORD(v) != 0x0004 || !(v & 0x80000000);
}

static BOOL same_value(HKEY a, HKEY b, LPCSTR name)
{
	BYTE da[256], db[256];
	DWORD ta, tb, na = sizeof(da), nb = sizeof(db);
	LONG ra = RegQueryValueExA(a, name, NULL, &ta, da, &na);
	LONG rb;
	if (ra == ERROR_FILE_NOT_FOUND)
		return TRUE;         /* the real key lacks it: no test */
	rb = RegQueryValueExA(b, name, NULL, &tb, db, &nb);
	if (ra != ERROR_SUCCESS || rb != ERROR_SUCCESS)
		return FALSE;
	return ta == tb && na == nb && !memcmp(da, db, na);
}

/* hKey is HKLM\Software\Microsoft\Windows\CurrentVersion (see above) */
static BOOL is_cv_key(HKEY hKey)
{
	HKEY cv;
	DWORD s1, v1, sl1, nl1, dl1, s2, v2, sl2, nl2, dl2;
	BOOL same = FALSE;
	if ((ULONG_PTR) hKey >= (ULONG_PTR) HKEY_CLASSES_ROOT && (ULONG_PTR) hKey <= (ULONG_PTR) HKEY_DYN_DATA)
		return FALSE;        /* a predefined key */
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, CV_PATH, 0, KEY_QUERY_VALUE, &cv) != ERROR_SUCCESS)
		return FALSE;
	if (RegQueryInfoKeyA(cv, NULL, NULL, NULL, &s1, &sl1, NULL, &v1, &nl1, &dl1, NULL, NULL) == ERROR_SUCCESS &&
			RegQueryInfoKeyA(hKey, NULL, NULL, NULL, &s2, &sl2, NULL, &v2, &nl2, &dl2, NULL, NULL) == ERROR_SUCCESS &&
			s1 == s2 && v1 == v2 && sl1 == sl2 && nl1 == nl2 && dl1 == dl2 &&
			RegQueryValueExA(cv, "VersionNumber", NULL, NULL, NULL, NULL) == ERROR_SUCCESS &&
			same_value(cv, hKey, "VersionNumber") && same_value(cv, hKey, "ProductId") &&
			same_value(cv, hKey, "FirstInstallDateTime") && same_value(cv, hKey, "SystemRoot"))
		same = TRUE;
	RegCloseKey(cv);
	return same;
}

/* 98 SE's data for value 'name' of key hKey when this process gets the Windows 98 view of it, else NULL */
extern "C" const char* k95_verreg_lookup(HKEY hKey, LPCSTR name)
{
	const char* data = k95_verreg_data(name);
	if (!data || !view98() || !is_cv_key(hKey))
		return NULL;
	return data;
}

/* answers a REG_SZ value with 'data' as RegQueryValueExA does: the type; the length with the terminator; the data
 * when a buffer is given and large enough, else ERROR_MORE_DATA with the length needed */
extern "C" LONG k95_verreg_answer(const char* data, LPDWORD lpType, LPBYTE lpData, LPDWORD lpcbData)
{
	DWORD len = lstrlenA(data) + 1;
	if (lpType)
		*lpType = REG_SZ;
	if (!lpcbData)
		return ERROR_SUCCESS;
	if (lpData && *lpcbData < len)
	{
		*lpcbData = len;
		return ERROR_MORE_DATA;
	}
	if (lpData)
		memcpy(lpData, data, len);
	*lpcbData = len;
	return ERROR_SUCCESS;
}
