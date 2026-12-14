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

#define DIGCF_ALLCLASSES 0x00000004
#define DIGCF_DEVICEINTERFACE 0x00000010

typedef HANDLE (WINAPI *GetClassDevsA_t)(const GUID*, LPCSTR, HWND, DWORD);
typedef DWORD (WINAPI *CM_Connect_MachineA_t)(LPCSTR, HANDLE*);
typedef DWORD (WINAPI *CM_Disconnect_Machine_t)(HANDLE);

/* SETUPAPI's own SetupDiGetClassDevsA - the process imports SETUPAPI, so it is loaded */
static GetClassDevsA_t get_class_devs(void)
{
	HMODULE h = GetModuleHandleA("SETUPAPI.DLL");
	return h ? (GetClassDevsA_t) GetProcAddress(h, "SetupDiGetClassDevsA") : NULL;
}

/* a machine name, as Windows 98 SE's SETUPAPI (and aux95's) handles it: any non-NULL one goes to CFGMGR32's
   CM_Connect_MachineA; Windows 98 SE's (and aux95's) answers CR_CALL_NOT_IMPLEMENTED, reported as
   ERROR_CALL_NOT_IMPLEMENTED. Another CFGMGR32 that connects: 4.00's SetupDiGetClassDevsA reads only this machine,
   so a connected name is refused. FALSE with the error set. */
static BOOL connect_machine(LPCSTR name)
{
	HMODULE m = GetModuleHandleA("CFGMGR32.DLL");
	CM_Connect_MachineA_t conn;
	HANDLE hm = NULL;
	DWORD cr;
	if (!m)
		m = LoadLibraryA("CFGMGR32.DLL");
	conn = m ? (CM_Connect_MachineA_t) GetProcAddress(m, "CM_Connect_MachineA") : NULL;
	if (!conn)
	{
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	cr = conn(name, &hm);
	if (cr)
	{
		switch (cr)
		{
		case 0x2F: SetLastError(0xE0000220); break;         /* CR_INVALID_MACHINENAME: ERROR_INVALID_MACHINENAME */
		case 0x30: SetLastError(0xE0000221); break;         /* CR_REMOTE_COMM_FAILURE: ERROR_REMOTE_COMM_FAILURE */
		case 0x31: SetLastError(0xE0000222); break;         /* CR_MACHINE_UNAVAILABLE: ERROR_MACHINE_UNAVAILABLE */
		case 0x32: SetLastError(0xE0000223); break;         /* CR_NO_CM_SERVICES: ERROR_NO_CONFIGMGR_SERVICES */
		case 0x33: SetLastError(ERROR_ACCESS_DENIED); break;            /* CR_ACCESS_DENIED */
		case 0x34: SetLastError(ERROR_CALL_NOT_IMPLEMENTED); break;     /* CR_CALL_NOT_IMPLEMENTED */
		default: SetLastError(ERROR_INVALID_DATA); break;
		}
		return FALSE;
	}
	if (hm)
	{
		CM_Disconnect_Machine_t disc = (CM_Disconnect_Machine_t) GetProcAddress(m, "CM_Disconnect_Machine");
		if (disc)
			disc(hm);
		SetLastError(0xE0000220);                           /* ERROR_INVALID_MACHINENAME */
		return FALSE;
	}
	return TRUE;
}

/* Windows 98 SE's order: Reserved, then a missing class, then the machine */
static HANDLE class_devs_ex(const GUID* ClassGuid, LPCSTR Enumerator, HWND hwndParent, DWORD Flags,
		LPCSTR machine, PVOID Reserved)
{
	GetClassDevsA_t f = get_class_devs();
	if (Reserved || (!ClassGuid && !(Flags & (DIGCF_ALLCLASSES | DIGCF_DEVICEINTERFACE))))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	if (machine && !connect_machine(machine))
		return INVALID_HANDLE_VALUE;
	if (!f)
	{
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return INVALID_HANDLE_VALUE;
	}
	return f(ClassGuid, Enumerator, hwndParent, Flags);
}

/* 6 arguments, as in Windows 98 SE (the DeviceInfoSet parameter came with Windows 2000) */
K95API("SETUPAPI", HANDLE, SetupDiGetClassDevsExA, 24, (const GUID* ClassGuid, LPCSTR Enumerator, HWND hwndParent,
		DWORD Flags, LPCSTR MachineName, PVOID Reserved))
{
	return class_devs_ex(ClassGuid, Enumerator, hwndParent, Flags, MachineName, Reserved);
}

K95API("SETUPAPI", HANDLE, SetupDiGetClassDevsExW, 24, (const GUID* ClassGuid, LPCWSTR Enumerator, HWND hwndParent,
		DWORD Flags, LPCWSTR MachineName, PVOID Reserved))
{
	char e[MAX_PATH], m[MAX_PATH + 8];
	if (Enumerator && !WideCharToMultiByte(CP_ACP, 0, Enumerator, -1, e, sizeof(e), NULL, NULL))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	if (MachineName && !WideCharToMultiByte(CP_ACP, 0, MachineName, -1, m, sizeof(m), NULL, NULL))
		m[sizeof(m) - 1] = 0;           /* a longer name: still a name, CM_Connect_MachineA refuses it */
	return class_devs_ex(ClassGuid, Enumerator ? e : NULL, hwndParent, Flags, MachineName ? m : NULL, Reserved);
}
