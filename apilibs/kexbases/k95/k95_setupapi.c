/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SETUPAPI functions for Windows 95 (see k95.h). Windows 95 has no SETUPAPI.DLL; KernelEx-95 serves its own
 *  (aux95/setupapi) while none is installed. Some of Microsoft's updates for Windows 95 install SETUPAPI 4.00,
 *  which lacks functions Windows 98 SE's has. The generated table fills in those it lacks (failing stubs, as
 *  aux95 has them, since Windows 95 has no device interfaces); these two are real in aux95 and are mapped onto
 *  4.00's SetupDiGetClassDevsA here. fill_apitable() drops both while the installed SETUPAPI has them itself.
 */

#include "k95.h"

/* setupapi.h: APPLICATION_ERROR_MASK | ERROR_SEVERITY_ERROR | 0x220 - what aux95 answers for a remote machine */
#define K95_ERROR_INVALID_MACHINENAME 0xE0000220

typedef HANDLE (WINAPI *GetClassDevsA_t)(const GUID*, LPCSTR, HWND, DWORD);

/* SETUPAPI's own SetupDiGetClassDevsA - the process imports SETUPAPI, so it is loaded */
static GetClassDevsA_t get_class_devs(void)
{
	HMODULE h = GetModuleHandleA("SETUPAPI.DLL");
	return h ? (GetClassDevsA_t) GetProcAddress(h, "SetupDiGetClassDevsA") : NULL;
}

/* MachineName: as aux95, only the local machine; DeviceInfoSet: 4.00 cannot add to an existing set */
static HANDLE class_devs_ex(const GUID* ClassGuid, LPCSTR Enumerator, HWND hwndParent, DWORD Flags,
		HANDLE DeviceInfoSet, BOOL remote)
{
	GetClassDevsA_t f = get_class_devs();
	if (remote)
	{
		SetLastError(K95_ERROR_INVALID_MACHINENAME);
		return INVALID_HANDLE_VALUE;
	}
	if (!f || DeviceInfoSet)
	{
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return INVALID_HANDLE_VALUE;
	}
	return f(ClassGuid, Enumerator, hwndParent, Flags);
}

K95API("SETUPAPI", HANDLE, SetupDiGetClassDevsExA, 28, (const GUID* ClassGuid, LPCSTR Enumerator, HWND hwndParent,
		DWORD Flags, HANDLE DeviceInfoSet, LPCSTR MachineName, PVOID Reserved))
{
	return class_devs_ex(ClassGuid, Enumerator, hwndParent, Flags, DeviceInfoSet, MachineName && *MachineName);
}

K95API("SETUPAPI", HANDLE, SetupDiGetClassDevsExW, 28, (const GUID* ClassGuid, LPCWSTR Enumerator, HWND hwndParent,
		DWORD Flags, HANDLE DeviceInfoSet, LPCWSTR MachineName, PVOID Reserved))
{
	char e[MAX_PATH];
	if (Enumerator && !WideCharToMultiByte(CP_ACP, 0, Enumerator, -1, e, sizeof(e), NULL, NULL))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	return class_devs_ex(ClassGuid, Enumerator ? e : NULL, hwndParent, Flags, DeviceInfoSet,
			MachineName && *MachineName);
}
