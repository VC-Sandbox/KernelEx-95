/*
 *  regdeftest.c: build-machine check of apilibs/kexbases/k95/k95_regdef.c (typed default registry values on
 *  Windows 95), run under Wine. Wine's registry stores typed defaults as Windows 98 does; here its RegSetValueExA
 *  is made to refuse them as Windows 95's does (ERROR_INVALID_PARAMETER for an empty name and a type other than
 *  REG_SZ), and verify/k98regd.c is compiled against the emulation (RegSetValueExA as kexbases' RegSetValueExA_fix,
 *  the k95 RegQueryValueExA, RegEnumValueA, RegDeleteValueA, RegSetValueA, RegQueryInfoKeyA, RegQueryValueA,
 *  RegQueryMultipleValuesA, and the W functions over them as Advapi32/uniadvapi32.c does). Its log must equal the
 *  log of the plain k98regd.exe under Wine for every line of the A functions except the longest data of
 *  RegQueryInfoKeyA (Wine counts string data in UTF-16 there; the emulation, like 98, does not); Wine sorts value
 *  names, so the enumeration order is no test of 95's (where the typed default takes the place of 95's own default).
 *  Its RegQueryValueA, RegQueryMultipleValuesA and RegQueryInfoKeyA lines equal 98 SE's measured log.
 *    i686-w64-mingw32-g++ -static -O1 -fpermissive -w -o regdeftest.exe tools/regdeftest.c
 *    i686-w64-mingw32-gcc -O1 -o k98regd.exe verify/k98regd.c
 *    (each EXE in its own folder) wine k98regd.exe; wine regdeftest.exe; diff the two k98regd.log
 */
#include <windows.h>

/* ---- Windows 95's registry: no typed default values */
extern "C" LONG WINAPI fake95_RegSetValueExA(HKEY k, LPCSTR n, DWORD r, DWORD t, const BYTE* d, DWORD c)
{
	if ((!n || !n[0]) && t != REG_SZ)
		return ERROR_INVALID_PARAMETER;
	return RegSetValueExA(k, n, r, t, d, c);
}

/* ---- the emulation, compiled as kexbases compiles it, but with k95.h replaced */
#define __K95_H
#define K95API(dll, ret, name, N, params) extern "C" ret WINAPI k95_##name params
static inline BOOL k95_is_win95(void) { return TRUE; }
#define RegSetValueExA fake95_RegSetValueExA
#include "../apilibs/kexbases/k95/k95_regdef.c"
#undef RegSetValueExA

/* ---- kexbases' RegSetValueExA_fix (Advapi32/RegSetValueExA_fix.c) on Windows 95 */
extern "C" LONG WINAPI t_RegSetValueExA(HKEY hKey, LPCSTR lpValueName, DWORD Reserved, DWORD dwType, const BYTE* lpData,
	DWORD cbData)
{
	if (!lpData && cbData)
		return ERROR_INVALID_PARAMETER;
	if (dwType == REG_SZ || dwType == REG_EXPAND_SZ || dwType == REG_MULTI_SZ) {
		if (!lpData)
			lpData = (const BYTE*) "";
	} else if (!lpData)
		lpData = (const BYTE*) "";
	if (!lpValueName || !lpValueName[0])
		return k95_reg_set_default(hKey, lpValueName, Reserved, dwType, lpData, cbData);
	return fake95_RegSetValueExA(hKey, lpValueName, Reserved, dwType, lpData, cbData);
}

/* ---- the W functions as uniadvapi32.c builds them on the A functions (enough for k98regd) */
static int is_str(DWORD t) { return t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ; }

extern "C" LONG WINAPI t_RegSetValueExW(HKEY k, LPCWSTR n, DWORD r, DWORD t, const BYTE* d, DWORD c)
{
	char na[256];
	WideCharToMultiByte(CP_ACP, 0, n ? n : L"", -1, na, sizeof(na), NULL, NULL);
	return t_RegSetValueExA(k, na, r, t, d, c);   /* the probe writes no string through W */
}

extern "C" LONG WINAPI t_RegQueryValueExW(HKEY k, LPCWSTR n, LPDWORD res, LPDWORD type, LPBYTE d, LPDWORD c)
{
	char na[256];
	BYTE buf[1024];
	DWORD t, len = sizeof(buf), need;
	LONG r;
	WideCharToMultiByte(CP_ACP, 0, n ? n : L"", -1, na, sizeof(na), NULL, NULL);
	r = k95_RegQueryValueExA(k, na, res, &t, buf, &len);
	if (type) *type = t;
	if (r || !c)
		return r;
	need = is_str(t) ? MultiByteToWideChar(CP_ACP, 0, (char*) buf, len, NULL, 0) * 2 : len;
	if (d && *c < need)
		r = ERROR_MORE_DATA;
	else if (d) {
		if (is_str(t))
			MultiByteToWideChar(CP_ACP, 0, (char*) buf, len, (LPWSTR) d, *c / 2);
		else
			memcpy(d, buf, len);
	}
	*c = need;
	return r;
}

extern "C" LONG WINAPI t_RegEnumValueW(HKEY k, DWORD i, LPWSTR n, LPDWORD nl, LPDWORD res, LPDWORD type, LPBYTE d,
	LPDWORD c)
{
	char na[256];
	BYTE buf[1024];
	DWORD t, len = sizeof(buf), nal = sizeof(na), need;
	LONG r = k95_RegEnumValueA(k, i, na, &nal, res, &t, buf, &len);
	if (type) *type = t;
	if (r)
		return r;
	if (*nl < nal + 1)
		return ERROR_MORE_DATA;
	*nl = MultiByteToWideChar(CP_ACP, 0, na, nal + 1, n, *nl) - 1;
	if (c) {
		need = is_str(t) ? MultiByteToWideChar(CP_ACP, 0, (char*) buf, len, NULL, 0) * 2 : len;
		if (d && *c >= need) {
			if (is_str(t))
				MultiByteToWideChar(CP_ACP, 0, (char*) buf, len, (LPWSTR) d, *c / 2);
			else
				memcpy(d, buf, len);
		} else if (d)
			r = ERROR_MORE_DATA;
		*c = need;
	}
	return r;
}

/* ---- the probe against the emulation (its log is k98regd.log beside this EXE) */
#define RegSetValueExA t_RegSetValueExA
#define RegSetValueExW t_RegSetValueExW
#define RegQueryValueExA k95_RegQueryValueExA
#define RegQueryValueExW t_RegQueryValueExW
#define RegEnumValueA k95_RegEnumValueA
#define RegEnumValueW t_RegEnumValueW
#define RegDeleteValueA k95_RegDeleteValueA
#define RegSetValueA k95_RegSetValueA
#define RegQueryInfoKeyA k95_RegQueryInfoKeyA
#define RegQueryValueA k95_RegQueryValueA
#define RegQueryMultipleValuesA k95_RegQueryMultipleValuesA
#include "../verify/k98regd.c"
