/*
 *  verregtest.c: build-machine check of apilibs/kexbases/k95/k95_verreg.c (VERREG: the version values of
 *  HKLM\Software\Microsoft\Windows\CurrentVersion in a Windows 98 or later KernelEx mode on Windows 95), run under
 *  Wine. verify/k98verr.c is compiled against the k95 registry functions (k95_regdef.c with k95_verreg.c, the W
 *  functions over them as Advapi32/uniadvapi32.c builds them); kexK95ExeVersion answers the mode given in the
 *  environment variable K95MODE (95: 0xC0000004 as default/Windows 95 mode, 98: 0xC0000A04 as Windows 98 SE mode,
 *  2k: 0x08930005 as Windows 2000 mode).
 *  Set up a Wine prefix whose CurrentVersion key holds Windows 95 OSR2's values first (VersionNumber 4.00.1111,
 *  Version "Windows 95", SubVersionNumber " C", ProductName "Microsoft Windows 95"), then:
 *    i686-w64-mingw32-g++ -static -O1 -fpermissive -w -o verregtest.exe tools/verregtest.c
 *    K95MODE=95 wine verregtest.exe -> k98verr.log: 95's values everywhere (as the plain probe)
 *    K95MODE=98 wine verregtest.exe -> 98 SE's values in [cv]/[cv2]/[cv3], [ctl] unchanged
 */
#include <windows.h>
#include <stdlib.h>
#include <string.h>

#define __K95_H
#define __KEXCORESDK_H
#define K95API(dll, ret, name, N, params) extern "C" ret WINAPI k95_##name params
static inline BOOL k95_is_win95(void) { return TRUE; }
extern "C" void k95_rn_written(HKEY k, BOOL sub) { }
extern "C" BOOL k95_upmask_missing(HKEY, LPCSTR, LPDWORD, LPBYTE, LPDWORD, LONG*) { return FALSE; }

static DWORD kexK95ExeVersion(void)
{
	const char* m = getenv("K95MODE");
	if (m && !strcmp(m, "98"))
		return 0xC0000A04;
	if (m && !strcmp(m, "2k"))
		return 0x08930005;
	return 0xC0000004;
}

#include "../apilibs/kexbases/k95/k95_verreg.c"
#include "../apilibs/kexbases/k95/k95_regdef.c"

static int is_str(DWORD t) { return t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ; }

/* RegQueryValueExW_new / RegEnumValueW_new of Advapi32/uniadvapi32.c, shortened */
extern "C" LONG WINAPI t_RegQueryValueExW(HKEY k, LPCWSTR n, LPDWORD res, LPDWORD type, LPBYTE d, LPDWORD c)
{
	char na[256];
	BYTE buf[1024];
	DWORD t, len = sizeof(buf), need;
	LONG r;
	if ((d && !c) || res)
		return ERROR_INVALID_PARAMETER;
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

#define RegQueryValueExA k95_RegQueryValueExA
#define RegQueryValueExW t_RegQueryValueExW
#define RegEnumValueA k95_RegEnumValueA
#define RegEnumValueW t_RegEnumValueW
#define RegQueryMultipleValuesA k95_RegQueryMultipleValuesA
#include "../verify/k98verr.c"
