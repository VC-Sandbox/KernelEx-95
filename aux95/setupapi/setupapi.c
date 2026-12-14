/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SETUPAPI.DLL for Windows 95 (Windows 98 SE has it; Windows 95 does not).
 *  - Device information sets (SetupDi*): the devices of the live device tree (aux95 CFGMGR32), with their class
 *    from the device key's ClassGUID, or - Windows 95 has no class GUIDs - the standard GUID of its class name
 *    (devguid.h). Only present devices; Windows 95 has no device interfaces (such a set is empty). Sets can be
 *    added to (SetupDiGetClassDevsEx with a set, SetupDiOpenDeviceInfo, SetupDiCreateDeviceInfo), carry install
 *    parameters, class install parameters and a selected device. A machine name (any non-NULL one, "" too) goes
 *    to CFGMGR32's CM_Connect_MachineA, as Windows 98 SE's SETUPAPI does (it imports it), and a failure is
 *    reported with the SETUPAPI error for that CONFIGRET: Windows 98 SE's CFGMGR32 answers every connect with
 *    CR_CALL_NOT_IMPLEMENTED, so every *Ex function given a machine name fails with ERROR_CALL_NOT_IMPLEMENTED
 *    (measured, verify/k98dev.c). A non-NULL Reserved is ERROR_INVALID_PARAMETER before anything else.
 *    SetupDiGetClassDevsExA/W take 6 arguments, as in Windows 98 SE (no DeviceInfoSet: that parameter came with
 *    Windows 2000's SETUPAPI); sets are added to with SetupDiOpenDeviceInfo and SetupDiCreateDeviceInfo.
 *  - INF files (spinfp.c, spinf.c) and installing them (spqueue.c).
 */
#include "spint.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

void* xalloc(DWORD n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n ? n : 1); }
void* xrealloc(void* p, DWORD n) { return p ? HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p, n ? n : 1) : xalloc(n); }
void xfree(void* p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
char* xstrdup(const char* s) { char* r; if (!s) return NULL; r = (char*) xalloc(lstrlenA(s) + 1); if (r) lstrcpyA(r, s); return r; }

char* w2a(LPCWSTR w)
{
	int n;
	char* a;
	if (!w)
		return NULL;
	n = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
	a = (char*) xalloc(n + 1);
	if (a)
		WideCharToMultiByte(CP_ACP, 0, w, -1, a, n, NULL, NULL);
	return a;
}

DWORD multi_len(const char* s)
{
	const char* p = s;
	if (!s)
		return 0;
	while (*p)
		p += lstrlenA(p) + 1;
	return p - s + 1;
}

char* multi_w2a(LPCWSTR w)
{
	const WCHAR* p = w;
	int n;
	char* a;
	if (!w)
		return NULL;
	while (*p)
		p += lstrlenW(p) + 1;
	n = WideCharToMultiByte(CP_ACP, 0, w, p - w + 1, NULL, 0, NULL, NULL);
	a = (char*) xalloc(n + 2);
	if (a)
		WideCharToMultiByte(CP_ACP, 0, w, p - w + 1, a, n, NULL, NULL);
	return a;
}

/* copy a string to a (buffer, size, required) triple - A and W */
BOOL out_a(const char* s, PSTR buf, DWORD size, PDWORD req)
{
	DWORD n = lstrlenA(s) + 1;
	if (req)
		*req = n;
	if (!buf || size < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(buf, s, n);
	SetLastError(NO_ERROR);          /* Windows 98's SETUPAPI clears the error code on success */
	return TRUE;
}

BOOL out_w(const char* s, PWSTR buf, DWORD size, PDWORD req)
{
	DWORD n = MultiByteToWideChar(CP_ACP, 0, s, -1, NULL, 0);
	if (req)
		*req = n;
	if (!buf || size < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	MultiByteToWideChar(CP_ACP, 0, s, -1, buf, size);
	SetLastError(NO_ERROR);
	return TRUE;
}

BOOL out_multi_a(const char* s, PSTR buf, DWORD size, PDWORD req)
{
	DWORD n = multi_len(s);
	if (req)
		*req = n;
	if (!buf || size < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(buf, s, n);
	SetLastError(NO_ERROR);
	return TRUE;
}

BOOL out_multi_w(const char* s, PWSTR buf, DWORD size, PDWORD req)
{
	DWORD l = multi_len(s), n = MultiByteToWideChar(CP_ACP, 0, s, l, NULL, 0);
	if (req)
		*req = n;
	if (!buf || size < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	MultiByteToWideChar(CP_ACP, 0, s, l, buf, size);
	SetLastError(NO_ERROR);
	return TRUE;
}

/* The Setup* INF functions (not the SetupDi* ones) take a NULL buffer as a request for the size alone: TRUE with
   *req set, whatever the size argument (Windows 98 SE, measured: verify/k98dev.c [INF buffers]). keep: leave the error
   code as it was on success, as 98 SE's SetupGetLineText, SetupGetMultiSzField, SetupQueryInfFileInformation and
   SetupGetInfFileList do; the others clear it. */
BOOL outq_a(const char* s, PSTR buf, DWORD size, PDWORD req, BOOL keep)
{
	DWORD e = GetLastError();
	BOOL r;
	if (!buf)
	{
		if (req)
			*req = lstrlenA(s) + 1;
		SetLastError(keep ? e : NO_ERROR);
		return TRUE;
	}
	r = out_a(s, buf, size, req);
	if (r && keep)
		SetLastError(e);
	return r;
}

BOOL outq_w(const char* s, PWSTR buf, DWORD size, PDWORD req, BOOL keep)
{
	DWORD e = GetLastError();
	BOOL r;
	if (!buf)
	{
		if (req)
			*req = MultiByteToWideChar(CP_ACP, 0, s, -1, NULL, 0);
		SetLastError(keep ? e : NO_ERROR);
		return TRUE;
	}
	r = out_w(s, buf, size, req);
	if (r && keep)
		SetLastError(e);
	return r;
}

BOOL outq_multi_a(const char* s, PSTR buf, DWORD size, PDWORD req, BOOL keep)
{
	DWORD e = GetLastError();
	BOOL r;
	if (!buf)
	{
		if (req)
			*req = multi_len(s);
		SetLastError(keep ? e : NO_ERROR);
		return TRUE;
	}
	r = out_multi_a(s, buf, size, req);
	if (r && keep)
		SetLastError(e);
	return r;
}

BOOL outq_multi_w(const char* s, PWSTR buf, DWORD size, PDWORD req, BOOL keep)
{
	DWORD e = GetLastError();
	BOOL r;
	if (!buf)
	{
		if (req)
			*req = MultiByteToWideChar(CP_ACP, 0, s, multi_len(s), NULL, 0);
		SetLastError(keep ? e : NO_ERROR);
		return TRUE;
	}
	r = out_multi_w(s, buf, size, req);
	if (r && keep)
		SetLastError(e);
	return r;
}

/* a CONFIGRET as the SETUPAPI error code (the meaning of each CR_ code) */
DWORD cr_to_error(CONFIGRET cr, DWORD def)
{
	switch (cr)
	{
	case CR_SUCCESS: return NO_ERROR;
	case CR_OUT_OF_MEMORY: return ERROR_NOT_ENOUGH_MEMORY;
	case CR_INVALID_POINTER: return ERROR_INVALID_USER_BUFFER;
	case CR_INVALID_FLAG: return ERROR_INVALID_FLAGS;
	case CR_INVALID_DEVNODE:
	case CR_INVALID_DEVICE_ID: return ERROR_INVALID_DEVINST_NAME;
	case CR_NO_SUCH_DEVNODE: return ERROR_NO_SUCH_DEVINST;
	case CR_ALREADY_SUCH_DEVNODE: return ERROR_DEVINST_ALREADY_EXISTS;
	case CR_BUFFER_SMALL: return ERROR_INSUFFICIENT_BUFFER;
	case CR_NO_SUCH_REGISTRY_KEY: return ERROR_KEY_DOES_NOT_EXIST;
	case CR_INVALID_MACHINENAME: return ERROR_INVALID_MACHINENAME;
	case CR_REMOTE_COMM_FAILURE: return ERROR_REMOTE_COMM_FAILURE;
	case CR_MACHINE_UNAVAILABLE: return ERROR_MACHINE_UNAVAILABLE;
	case CR_NO_CM_SERVICES: return ERROR_NO_CONFIGMGR_SERVICES;
	case CR_ACCESS_DENIED: return ERROR_ACCESS_DENIED;
	case CR_CALL_NOT_IMPLEMENTED: return ERROR_CALL_NOT_IMPLEMENTED;
	case CR_INVALID_PROPERTY: return ERROR_INVALID_REG_PROPERTY;
	case CR_NO_SUCH_DEVICE_INTERFACE: return ERROR_NO_SUCH_DEVICE_INTERFACE;
	}
	return def;
}

/* MachineName of the *Ex functions: NULL is this machine; any other ("" and over-long names too, as in Windows
   98 SE) goes to CM_Connect_MachineA. FALSE with the last error set when that fails. */
static BOOL connect_machine(const char* name, HMACHINE* hm)
{
	CONFIGRET cr;
	*hm = NULL;
	if (!name)
		return TRUE;
	cr = CM_Connect_MachineA(name, hm);
	if (cr != CR_SUCCESS)
	{
		*hm = NULL;
		SetLastError(cr_to_error(cr, ERROR_INVALID_DATA));
		return FALSE;
	}
	return TRUE;
}

static void disconnect_machine(HMACHINE hm)
{
	if (hm)
		CM_Disconnect_Machine(hm);
}

/* a non-NULL Reserved argument of an *Ex function: Windows 98 SE checks it first */
static BOOL reserved_ok(PVOID Reserved)
{
	if (Reserved)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return TRUE;
}

/* the same for the functions that only use the machine for the call: connect, then let go */
static BOOL check_machine(const char* name)
{
	HMACHINE hm;
	if (!connect_machine(name, &hm))
		return FALSE;
	disconnect_machine(hm);
	return TRUE;
}

/******************************** classes ********************************/

/* Windows 95 class names and the standard class GUIDs (devguid.h) */
static const struct { const char* name; GUID g; } classes[] =
{
	{ "Adapter",      { 0x4d36e964, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "CDROM",        { 0x4d36e965, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "DiskDrive",    { 0x4d36e967, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Display",      { 0x4d36e968, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "fdc",          { 0x4d36e969, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "hdc",          { 0x4d36e96a, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Keyboard",     { 0x4d36e96b, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "MEDIA",        { 0x4d36e96c, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Modem",        { 0x4d36e96d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Monitor",      { 0x4d36e96e, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Mouse",        { 0x4d36e96f, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "MTD",          { 0x4d36e970, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "MultiFunction",{ 0x4d36e971, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Net",          { 0x4d36e972, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "NetClient",    { 0x4d36e973, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "NetService",   { 0x4d36e974, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "NetTrans",     { 0x4d36e975, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "PCMCIA",       { 0x4d36e977, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Ports",        { 0x4d36e978, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Printer",      { 0x4d36e979, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "SCSIAdapter",  { 0x4d36e97b, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "System",       { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Unknown",      { 0x4d36e97e, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "FloppyDisk",   { 0x4d36e980, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Infrared",     { 0x6bdd1fc5, 0x810f, 0x11d0, { 0xbe, 0xc7, 0x08, 0x00, 0x2b, 0xe2, 0x09, 0x2f } } },
	{ "USB",          { 0x36fc9e60, 0xc465, 0x11cf, { 0x80, 0x56, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } } },
	{ "HID",          { 0x745a17a0, 0x74d3, 0x11d0, { 0xb6, 0xfe, 0x00, 0xa0, 0xc9, 0x0f, 0x57, 0xda } } },
	{ "Image",        { 0x6bdd1fc6, 0x810f, 0x11d0, { 0xbe, 0xc7, 0x08, 0x00, 0x2b, 0xe2, 0x09, 0x2f } } },
	{ "TapeDrive",    { 0x6d807884, 0x7d21, 0x11cf, { 0x80, 0x1c, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } } },
	{ "Battery",      { 0x72631e54, 0x78a4, 0x11d0, { 0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a } } },
	{ "1394",         { 0x6bdd1fc1, 0x810f, 0x11d0, { 0xbe, 0xc7, 0x08, 0x00, 0x2b, 0xe2, 0x09, 0x2f } } },
	{ "SmartCardReader", { 0x50dd5230, 0xba8a, 0x11d1, { 0xbf, 0x5d, 0x00, 0x00, 0xf8, 0x05, 0xf5, 0x30 } } },
};
#define NCLASSES (sizeof(classes) / sizeof(classes[0]))

static void guid_str(const GUID* g, char* s)
{
	sprintf(s, "{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}", (unsigned long) g->Data1, g->Data2, g->Data3,
			g->Data4[0], g->Data4[1], g->Data4[2], g->Data4[3], g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7]);
}

static BOOL str_guid(const char* s, GUID* g)
{
	unsigned long d1;
	unsigned d2, d3, b[8];
	int i;
	if (sscanf(s, "{%8lx-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &d1, &d2, &d3, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5],
			&b[6], &b[7]) != 11)
		return FALSE;
	g->Data1 = d1;
	g->Data2 = (WORD) d2;
	g->Data3 = (WORD) d3;
	for (i = 0 ; i < 8 ; i++)
		g->Data4[i] = (BYTE) b[i];
	return TRUE;
}

static const char* class_name_of(const GUID* g)
{
	unsigned i;
	for (i = 0 ; i < NCLASSES ; i++)
		if (!memcmp(&classes[i].g, g, sizeof(GUID)))
			return classes[i].name;
	return NULL;
}

static BOOL class_guid_of(const char* name, GUID* g)
{
	unsigned i;
	for (i = 0 ; i < NCLASSES ; i++)
		if (!lstrcmpiA(classes[i].name, name))
		{
			*g = classes[i].g;
			return TRUE;
		}
	return FALSE;
}

/* a device's class: ClassGUID of its key, else the GUID of its class name */
static BOOL device_class(DEVINST dn, GUID* g)
{
	char s[64];
	ULONG len = sizeof(s), type;
	if (CM_Get_DevNode_Registry_PropertyA(dn, CM_DRP_CLASSGUID, &type, s, &len, 0) == CR_SUCCESS && str_guid(s, g))
		return TRUE;
	len = sizeof(s);
	if (CM_Get_DevNode_Registry_PropertyA(dn, CM_DRP_CLASS, &type, s, &len, 0) == CR_SUCCESS && class_guid_of(s, g))
		return TRUE;
	memset(g, 0, sizeof(*g));
	return FALSE;
}

/* a device key's class: ClassGUID, else the GUID of its class name */
static BOOL device_class_of_key(HKEY k, GUID* g)
{
	char s[64];
	DWORD sz = sizeof(s);
	if (!RegQueryValueExA(k, "ClassGUID", NULL, NULL, (BYTE*) s, &sz) && str_guid(s, g))
		return TRUE;
	sz = sizeof(s);
	if (!RegQueryValueExA(k, "Class", NULL, NULL, (BYTE*) s, &sz) && class_guid_of(s, g))
		return TRUE;
	return FALSE;
}

/* classes: Windows 95 keeps them by name under Services\Class */
static const char class_key[] = "System\\CurrentControlSet\\Services\\Class";

/* the class name as the registry spells it (Services\Class\<name>) */
static const char* class_key_name(const GUID* g, char* buf, DWORD size)
{
	const char* n = g ? class_name_of(g) : NULL;
	HKEY k;
	DWORD i;
	char name[64];
	if (!n)
		return NULL;
	lstrcpynA(buf, n, size);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, class_key, 0, KEY_READ, &k) == ERROR_SUCCESS)
	{
		for (i = 0 ; RegEnumKeyA(k, i, name, sizeof(name)) == ERROR_SUCCESS ; i++)
			if (!lstrcmpiA(name, n))
			{
				lstrcpynA(buf, name, size);
				break;
			}
		RegCloseKey(k);
	}
	return buf;
}

static BOOL class_name_from_guid(const GUID* ClassGuid, char* kn, DWORD size, const char* machine)
{
	if (!check_machine(machine))
		return FALSE;
	if (!class_key_name(ClassGuid, kn, size))
	{
		SetLastError(ERROR_INVALID_CLASS);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiClassNameFromGuidA(const GUID* ClassGuid, PSTR ClassName, DWORD ClassNameSize, PDWORD RequiredSize)
{
	char kn[64];
	return class_name_from_guid(ClassGuid, kn, sizeof(kn), NULL) && out_a(kn, ClassName, ClassNameSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiClassNameFromGuidW(const GUID* ClassGuid, PWSTR ClassName, DWORD ClassNameSize, PDWORD RequiredSize)
{
	char kn[64];
	return class_name_from_guid(ClassGuid, kn, sizeof(kn), NULL) && out_w(kn, ClassName, ClassNameSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiClassNameFromGuidExA(const GUID* ClassGuid, PSTR ClassName, DWORD ClassNameSize, PDWORD RequiredSize,
		PCSTR MachineName, PVOID Reserved)
{
	char kn[64];
	return reserved_ok(Reserved) && class_name_from_guid(ClassGuid, kn, sizeof(kn), MachineName)
			&& out_a(kn, ClassName, ClassNameSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiClassNameFromGuidExW(const GUID* ClassGuid, PWSTR ClassName, DWORD ClassNameSize, PDWORD RequiredSize,
		PCWSTR MachineName, PVOID Reserved)
{
	char kn[64], *m = w2a(MachineName);
	BOOL r = reserved_ok(Reserved) && class_name_from_guid(ClassGuid, kn, sizeof(kn), m)
			&& out_w(kn, ClassName, ClassNameSize, RequiredSize);
	xfree(m);
	return r;
}

X95 BOOL WINAPI x95_SetupDiClassGuidsFromNameA(PCSTR ClassName, LPGUID ClassGuidList, DWORD ClassGuidListSize, PDWORD RequiredSize)
{
	GUID g;
	DWORD n;
	if (!ClassName)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	n = class_guid_of(ClassName, &g) ? 1 : 0;
	if (RequiredSize)
		*RequiredSize = n;
	if (n && ClassGuidListSize >= 1 && ClassGuidList)
		ClassGuidList[0] = g;
	if (n && ClassGuidListSize < 1)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiClassGuidsFromNameW(PCWSTR ClassName, LPGUID ClassGuidList, DWORD ClassGuidListSize, PDWORD RequiredSize)
{
	char* a = w2a(ClassName);
	BOOL r = x95_SetupDiClassGuidsFromNameA(a, ClassGuidList, ClassGuidListSize, RequiredSize);
	xfree(a);
	return r;
}

X95 BOOL WINAPI x95_SetupDiClassGuidsFromNameExA(PCSTR ClassName, LPGUID ClassGuidList, DWORD ClassGuidListSize,
		PDWORD RequiredSize, PCSTR MachineName, PVOID Reserved)
{
	if (!reserved_ok(Reserved))
		return FALSE;
	if (!ClassName)          /* before the machine, as in Windows 98 SE */
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return check_machine(MachineName) && x95_SetupDiClassGuidsFromNameA(ClassName, ClassGuidList, ClassGuidListSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiClassGuidsFromNameExW(PCWSTR ClassName, LPGUID ClassGuidList, DWORD ClassGuidListSize,
		PDWORD RequiredSize, PCWSTR MachineName, PVOID Reserved)
{
	char* m;
	BOOL r;
	if (!reserved_ok(Reserved))
		return FALSE;
	if (!ClassName)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	m = w2a(MachineName);
	r = check_machine(m) && x95_SetupDiClassGuidsFromNameW(ClassName, ClassGuidList, ClassGuidListSize, RequiredSize);
	xfree(m);
	return r;
}

static BOOL class_desc(const GUID* g, char* out, DWORD size)
{
	const char* n = g ? class_name_of(g) : NULL;
	char path[MAX_PATH];
	HKEY k;
	LONG sz = size;
	if (!n)
		return FALSE;
	sprintf(path, "%s\\%s", class_key, n);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k))
		return FALSE;
	if (RegQueryValueA(k, NULL, out, &sz) || !out[0])
		lstrcpynA(out, n, size);
	RegCloseKey(k);
	return TRUE;
}

static BOOL class_description(const GUID* g, char* out, DWORD size, const char* machine)
{
	if (!check_machine(machine))
		return FALSE;
	if (!g)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!class_desc(g, out, size))
	{
		SetLastError(ERROR_INVALID_CLASS);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetClassDescriptionA(const GUID* ClassGuid, PSTR ClassDescription, DWORD ClassDescriptionSize, PDWORD RequiredSize)
{
	char d[LINE_LEN];
	return class_description(ClassGuid, d, sizeof(d), NULL) && out_a(d, ClassDescription, ClassDescriptionSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetClassDescriptionW(const GUID* ClassGuid, PWSTR ClassDescription, DWORD ClassDescriptionSize, PDWORD RequiredSize)
{
	char d[LINE_LEN];
	return class_description(ClassGuid, d, sizeof(d), NULL) && out_w(d, ClassDescription, ClassDescriptionSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetClassDescriptionExA(const GUID* ClassGuid, PSTR ClassDescription, DWORD ClassDescriptionSize,
		PDWORD RequiredSize, PCSTR MachineName, PVOID Reserved)
{
	char d[LINE_LEN];
	return reserved_ok(Reserved) && class_description(ClassGuid, d, sizeof(d), MachineName)
			&& out_a(d, ClassDescription, ClassDescriptionSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetClassDescriptionExW(const GUID* ClassGuid, PWSTR ClassDescription, DWORD ClassDescriptionSize,
		PDWORD RequiredSize, PCWSTR MachineName, PVOID Reserved)
{
	char d[LINE_LEN], *m = w2a(MachineName);
	BOOL r = reserved_ok(Reserved) && class_description(ClassGuid, d, sizeof(d), m)
			&& out_w(d, ClassDescription, ClassDescriptionSize, RequiredSize);
	xfree(m);
	return r;
}

static BOOL build_class_info_list(DWORD Flags, LPGUID ClassGuidList, DWORD ClassGuidListSize, PDWORD RequiredSize,
		const char* machine)
{
	HKEY k;
	char name[64];
	DWORD i, n = 0;
	if (!check_machine(machine))
		return FALSE;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, class_key, 0, KEY_READ, &k))
	{
		SetLastError(ERROR_INVALID_CLASS);
		return FALSE;
	}
	for (i = 0 ; RegEnumKeyA(k, i, name, sizeof(name)) == ERROR_SUCCESS ; i++)
	{
		GUID g;
		if (!class_guid_of(name, &g))
			continue;
		if (ClassGuidList && n < ClassGuidListSize)
			ClassGuidList[n] = g;
		n++;
	}
	RegCloseKey(k);
	if (RequiredSize)
		*RequiredSize = n;
	if (n > ClassGuidListSize)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiBuildClassInfoList(DWORD Flags, LPGUID ClassGuidList, DWORD ClassGuidListSize, PDWORD RequiredSize)
{
	return build_class_info_list(Flags, ClassGuidList, ClassGuidListSize, RequiredSize, NULL);
}

X95 BOOL WINAPI x95_SetupDiBuildClassInfoListExA(DWORD Flags, LPGUID ClassGuidList, DWORD ClassGuidListSize, PDWORD RequiredSize,
		PCSTR MachineName, PVOID Reserved)
{
	return reserved_ok(Reserved) && build_class_info_list(Flags, ClassGuidList, ClassGuidListSize, RequiredSize, MachineName);
}

X95 BOOL WINAPI x95_SetupDiBuildClassInfoListExW(DWORD Flags, LPGUID ClassGuidList, DWORD ClassGuidListSize, PDWORD RequiredSize,
		PCWSTR MachineName, PVOID Reserved)
{
	char* m = w2a(MachineName);
	BOOL r = reserved_ok(Reserved) && build_class_info_list(Flags, ClassGuidList, ClassGuidListSize, RequiredSize, m);
	xfree(m);
	return r;
}

/* the class key (DIOCR_INSTALLER: Services\Class\<name>, the root of all with a NULL GUID) or the device interface
   class key (DIOCR_INTERFACE: Control\DeviceClasses, which Windows 95 does not have) */
static HKEY open_class_reg_key(const GUID* ClassGuid, REGSAM sam, DWORD Flags, const char* machine)
{
	char path[MAX_PATH], kn[64];
	HKEY k;
	if (Flags != DIOCR_INSTALLER && Flags != DIOCR_INTERFACE)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return (HKEY) INVALID_HANDLE_VALUE;
	}
	if (!check_machine(machine))
		return (HKEY) INVALID_HANDLE_VALUE;
	if (Flags == DIOCR_INTERFACE)
	{
		lstrcpyA(path, "System\\CurrentControlSet\\Control\\DeviceClasses");
		if (ClassGuid)
		{
			lstrcatA(path, "\\");
			guid_str(ClassGuid, path + lstrlenA(path));
		}
	}
	else if (ClassGuid)
	{
		if (!class_key_name(ClassGuid, kn, sizeof(kn)))
		{
			SetLastError(ERROR_INVALID_CLASS);
			return (HKEY) INVALID_HANDLE_VALUE;
		}
		sprintf(path, "%s\\%s", class_key, kn);
	}
	else
		lstrcpyA(path, class_key);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, sam, &k))
	{
		SetLastError(ERROR_INVALID_CLASS);
		return (HKEY) INVALID_HANDLE_VALUE;
	}
	return k;
}

X95 HKEY WINAPI x95_SetupDiOpenClassRegKey(const GUID* ClassGuid, REGSAM samDesired)
{
	return open_class_reg_key(ClassGuid, samDesired, DIOCR_INSTALLER, NULL);
}

X95 HKEY WINAPI x95_SetupDiOpenClassRegKeyExA(const GUID* ClassGuid, REGSAM samDesired, DWORD Flags, PCSTR MachineName, PVOID Reserved)
{
	if (!reserved_ok(Reserved))
		return (HKEY) INVALID_HANDLE_VALUE;
	return open_class_reg_key(ClassGuid, samDesired, Flags, MachineName);
}

X95 HKEY WINAPI x95_SetupDiOpenClassRegKeyExW(const GUID* ClassGuid, REGSAM samDesired, DWORD Flags, PCWSTR MachineName, PVOID Reserved)
{
	char* m;
	HKEY k;
	if (!reserved_ok(Reserved))
		return (HKEY) INVALID_HANDLE_VALUE;
	m = w2a(MachineName);
	k = open_class_reg_key(ClassGuid, samDesired, Flags, m);
	xfree(m);
	return k;
}

/* the class of an INF: [Version] ClassGUID, else the GUID of its Class name */
static BOOL inf_class(const char* InfName, GUID* g, char* name, DWORD size)
{
	inf_file* f;
	const char *cg, *cn;
	BOOL ok = FALSE;
	if (!InfName || !g)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(f = inf_read(InfName)))
		return FALSE;
	if (f->style != INF_STYLE_WIN4 || f->synerr)
	{
		/* Windows 98 SE (measured): the style first, then syntax errors */
		DWORD e = f->style != INF_STYLE_WIN4 ? ERROR_WRONG_INF_STYLE : f->synerr;
		inf_free(f);
		SetLastError(e);
		return FALSE;
	}
	cg = inf_value(f, "Version", "ClassGUID");
	cn = inf_value(f, "Version", "Class");
	memset(g, 0, sizeof(*g));
	name[0] = 0;
	if (cg && str_guid(cg, g))
	{
		ok = TRUE;
		if (cn)
			lstrcpynA(name, cn, size);
		else if (class_name_of(g))
			lstrcpynA(name, class_name_of(g), size);
	}
	else if (cn)
	{
		ok = TRUE;
		lstrcpynA(name, cn, size);
		class_guid_of(cn, g);
	}
	inf_free(f);
	if (!ok)        /* no Class or ClassGUID at all: ERROR_NO_ASSOCIATED_CLASS (Windows 98 SE, measured) */
		SetLastError(cg ? ERROR_INVALID_CLASS : ERROR_NO_ASSOCIATED_CLASS);
	return ok;
}

X95 BOOL WINAPI x95_SetupDiGetINFClassA(PCSTR InfName, LPGUID ClassGuid, PSTR ClassName, DWORD ClassNameSize, PDWORD RequiredSize)
{
	char n[MAX_CLASS_NAME_LEN + 1];
	return inf_class(InfName, ClassGuid, n, sizeof(n)) && out_a(n, ClassName, ClassNameSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetINFClassW(PCWSTR InfName, LPGUID ClassGuid, PWSTR ClassName, DWORD ClassNameSize, PDWORD RequiredSize)
{
	char n[MAX_CLASS_NAME_LEN + 1], *a = w2a(InfName);
	BOOL r = inf_class(a, ClassGuid, n, sizeof(n)) && out_w(n, ClassName, ClassNameSize, RequiredSize);
	xfree(a);
	return r;
}

/******************************** device information sets ********************************/

/* one element: a device of the live tree, or one SetupDiCreateDeviceInfo made (its instance ID kept here, its
   device key created under HKLM\Enum, removed again unless SetupDiRegisterDeviceInfo registers it) */
typedef struct devent
{
	DEVINST dn;
	GUID cls;
	char* id;                       /* created elements only */
	BOOL created, registered, made_parent;
	char* made_drv;                 /* the driver key SetupDiCreateDevRegKey made for a created element */
	SP_DEVINSTALL_PARAMS_A ip;
	BYTE* cip;                      /* class install parameters */
	DWORD cipsize;
} devent;

typedef struct
{
	DWORD magic;
	GUID cls;
	BOOL has_cls;
	int n, cap;
	devent** dev;
	HMACHINE hm;
	char machine[SP_MAX_MACHINENAME_LENGTH];
	SP_DEVINSTALL_PARAMS_A ip;      /* the set's own (DeviceInfoData NULL) */
	BYTE* cip;
	DWORD cipsize;
	devent* selected;
} devset;

#define SET_MAGIC 0x53443935    /* "59DS" */
#define CREATED_DEVINST 0x7E000000      /* DevInst of a created element: never a Windows 95 devnode (ring-0 addresses) */

static DWORD serial;

static devset* to_set(HDEVINFO h)
{
	devset* s = (devset*) h;
	if (!s || h == INVALID_HANDLE_VALUE || IsBadReadPtr(s, sizeof(*s)) || s->magic != SET_MAGIC)
		return NULL;
	return s;
}

static devset* new_set(const GUID* cls, HWND hwnd)
{
	devset* s = (devset*) xalloc(sizeof(devset));
	if (!s)
		return NULL;
	s->magic = SET_MAGIC;
	if (cls)
	{
		s->cls = *cls;
		s->has_cls = TRUE;
	}
	s->ip.cbSize = sizeof(s->ip);
	s->ip.hwndParent = hwnd;
	return s;
}

static devent* set_add(devset* s, DEVINST dn, const GUID* cls)
{
	devent* e;
	if (s->n == s->cap)
	{
		int c = s->cap ? s->cap * 2 : 32;
		void* p = xrealloc(s->dev, c * sizeof(s->dev[0]));
		if (!p)
			return NULL;
		s->dev = (devent**) p;
		s->cap = c;
	}
	e = (devent*) xalloc(sizeof(devent));
	if (!e)
		return NULL;
	e->dn = dn;
	e->cls = *cls;
	e->ip.cbSize = sizeof(e->ip);
	e->ip.hwndParent = s->ip.hwndParent;
	s->dev[s->n++] = e;
	return e;
}

static devent* find_dn(devset* s, DEVINST dn)
{
	int i;
	for (i = 0 ; i < s->n ; i++)
		if (!s->dev[i]->created && s->dev[i]->dn == dn)
			return s->dev[i];
	return NULL;
}

/* the element a SP_DEVINFO_DATA names: by Reserved (what this DLL puts there), else by DevInst */
static devent* find_elem(devset* s, PSP_DEVINFO_DATA d)
{
	int i;
	if (!d)
		return NULL;
	for (i = 0 ; i < s->n ; i++)
		if ((ULONG_PTR) s->dev[i] == d->Reserved)
			return s->dev[i];
	for (i = 0 ; i < s->n ; i++)
		if (s->dev[i]->dn == d->DevInst)
			return s->dev[i];
	return NULL;
}

static void fill_data(PSP_DEVINFO_DATA d, devent* e)
{
	if (!d)
		return;
	d->ClassGuid = e->cls;
	d->DevInst = e->dn;
	d->Reserved = (ULONG_PTR) e;
}

static void enum_key_path(const char* id, char* path)
{
	sprintf(path, "Enum\\%s", id);
}

/* a created element that was not registered leaves nothing behind */
static void drop_elem(devset* s, devent* e)
{
	if (e->created && !e->registered && e->id)
	{
		char path[MAX_DEVICE_ID_LEN + 8], drv[MAX_PATH], dpath[MAX_PATH + 48];
		DWORD sz = sizeof(drv);
		HKEY dk;
		enum_key_path(e->id, path);
		/* its driver key (SetupDiCreateDevRegKey made it for this device) */
		if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &dk))
		{
			if (e->made_drv && !RegQueryValueExA(dk, "Driver", NULL, NULL, (BYTE*) drv, &sz) && !lstrcmpiA(drv, e->made_drv))
			{
				sprintf(dpath, "System\\CurrentControlSet\\Services\\Class\\%s", drv);
				RegDeleteKeyA(HKEY_LOCAL_MACHINE, dpath);
			}
			RegCloseKey(dk);
		}
		RegDeleteKeyA(HKEY_LOCAL_MACHINE, path);
		if (e->made_parent)
		{
			/* the enumerator\device key this set made goes too once it is empty (Windows 9x's RegDeleteKey would
			   take a remaining device with it); otherwise the next element made under it takes the duty over */
			char* b = strrchr(path, '\\');
			char sub[16];
			HKEY k;
			int i, n = lstrlenA(e->id) - lstrlenA(b + 1);
			*b = 0;
			if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k))
			{
				BOOL empty = RegEnumKeyA(k, 0, sub, sizeof(sub)) != ERROR_SUCCESS;
				RegCloseKey(k);
				if (empty)
					RegDeleteKeyA(HKEY_LOCAL_MACHINE, path);
				else
					for (i = 0 ; i < s->n ; i++)
						if (s->dev[i] != e && s->dev[i]->created && !s->dev[i]->registered &&
								CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, s->dev[i]->id, n, e->id, n) == CSTR_EQUAL &&
								!strchr(s->dev[i]->id + n, '\\'))
						{
							s->dev[i]->made_parent = TRUE;
							break;
						}
			}
		}
	}
	if (s->selected == e)
		s->selected = NULL;
	xfree(e->id);
	xfree(e->made_drv);
	xfree(e->cip);
	xfree(e);
}

static BOOL id_has_enumerator(const char* id, const char* e)
{
	char head[MAX_DEVICE_ID_LEN];
	int n = lstrlenA(e);
	lstrcpynA(head, id, n + 1);
	return !lstrcmpiA(head, e) && id[n] == '\\';
}

/* a node of the live tree that is a device: the tree's own nodes (HTREE\...) have no device key or no class and
   are no devices (as Windows 98) */
static BOOL is_device(DEVINST dn, GUID* g)
{
	HKEY dk = NULL;
	BOOL known = device_class(dn, g);
	BOOL device = known && CM_Open_DevNode_Key(dn, KEY_READ, 0, RegDisposition_OpenExisting, &dk, CM_REGISTRY_HARDWARE) == CR_SUCCESS;
	if (dk)
		RegCloseKey(dk);
	return device;
}

static void walk(devset* s, DEVINST dn, const GUID* cls, const char* enumerator, int depth)
{
	while (dn && depth < 64)
	{
		DEVINST child = 0, sib = 0;
		GUID g;
		char id[MAX_DEVICE_ID_LEN];
		if (is_device(dn, &g) && (!cls || !memcmp(&g, cls, sizeof(GUID))) &&
				(!enumerator || (CM_Get_Device_IDA(dn, id, sizeof(id), 0) == CR_SUCCESS &&
				id_has_enumerator(id, enumerator))) && !find_dn(s, dn))
			set_add(s, dn, &g);
		if (CM_Get_Child(&child, dn, 0) == CR_SUCCESS)
			walk(s, child, cls, enumerator, depth + 1);
		if (CM_Get_Sibling(&sib, dn, 0) != CR_SUCCESS)
			break;
		dn = sib;
	}
}

static HDEVINFO create_list(const GUID* ClassGuid, HWND hwnd, const char* machine)
{
	devset* s;
	HMACHINE hm;
	if (!connect_machine(machine, &hm))
		return INVALID_HANDLE_VALUE;
	s = new_set(ClassGuid, hwnd);
	if (!s)
	{
		disconnect_machine(hm);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return INVALID_HANDLE_VALUE;
	}
	s->hm = hm;
	if (hm)
		lstrcpynA(s->machine, machine, sizeof(s->machine));
	return (HDEVINFO) s;
}

static HDEVINFO get_class_devs(const GUID* ClassGuid, const char* Enumerator, HWND hwnd, DWORD Flags, const char* machine)
{
	devset* s;
	DEVINST root;
	HDEVINFO h;
	if (!(Flags & DIGCF_ALLCLASSES) && !ClassGuid && !(Flags & DIGCF_DEVICEINTERFACE))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	h = create_list((Flags & (DIGCF_ALLCLASSES | DIGCF_DEVICEINTERFACE)) ? NULL : ClassGuid, hwnd, machine);
	if (h == INVALID_HANDLE_VALUE)
		return h;
	s = (devset*) h;
	/* Windows 95 has no device interfaces: such a set gets no devices */
	if (!(Flags & DIGCF_DEVICEINTERFACE) && CM_Locate_DevNodeA(&root, NULL, 0) == CR_SUCCESS)
		walk(s, root, (Flags & DIGCF_ALLCLASSES) ? NULL : ClassGuid, Enumerator && *Enumerator ? Enumerator : NULL, 0);
	return (HDEVINFO) s;
}

X95 HDEVINFO WINAPI x95_SetupDiGetClassDevsA(const GUID* ClassGuid, PCSTR Enumerator, HWND hwndParent, DWORD Flags)
{
	return get_class_devs(ClassGuid, Enumerator, hwndParent, Flags, NULL);
}

X95 HDEVINFO WINAPI x95_SetupDiGetClassDevsW(const GUID* ClassGuid, PCWSTR Enumerator, HWND hwndParent, DWORD Flags)
{
	char* e = w2a(Enumerator);
	HDEVINFO h = get_class_devs(ClassGuid, e, hwndParent, Flags, NULL);
	xfree(e);
	return h;
}

/* Windows 98 SE's form: 6 arguments (Windows 2000 added DeviceInfoSet before MachineName). A program built with a
   later setupapi.h passes 7; then, as on Windows 98 SE, its DeviceInfoSet is read as the machine name and its
   machine name as Reserved, and 4 bytes stay on its stack. */
X95 HDEVINFO WINAPI x95_SetupDiGetClassDevsExA(const GUID* ClassGuid, PCSTR Enumerator, HWND hwndParent, DWORD Flags,
		PCSTR MachineName, PVOID Reserved)
{
	if (!reserved_ok(Reserved))
		return INVALID_HANDLE_VALUE;
	return get_class_devs(ClassGuid, Enumerator, hwndParent, Flags, MachineName);
}

X95 HDEVINFO WINAPI x95_SetupDiGetClassDevsExW(const GUID* ClassGuid, PCWSTR Enumerator, HWND hwndParent, DWORD Flags,
		PCWSTR MachineName, PVOID Reserved)
{
	char *e, *m;
	HDEVINFO h;
	if (!reserved_ok(Reserved))
		return INVALID_HANDLE_VALUE;
	e = w2a(Enumerator);
	m = w2a(MachineName);
	h = get_class_devs(ClassGuid, e, hwndParent, Flags, m);
	xfree(e);
	xfree(m);
	return h;
}

X95 HDEVINFO WINAPI x95_SetupDiCreateDeviceInfoList(const GUID* ClassGuid, HWND hwndParent)
{
	return create_list(ClassGuid, hwndParent, NULL);
}

X95 HDEVINFO WINAPI x95_SetupDiCreateDeviceInfoListExA(const GUID* ClassGuid, HWND hwndParent, PCSTR MachineName, PVOID Reserved)
{
	if (!reserved_ok(Reserved))
		return INVALID_HANDLE_VALUE;
	return create_list(ClassGuid, hwndParent, MachineName);
}

X95 HDEVINFO WINAPI x95_SetupDiCreateDeviceInfoListExW(const GUID* ClassGuid, HWND hwndParent, PCWSTR MachineName, PVOID Reserved)
{
	char* m = w2a(MachineName);
	HDEVINFO h = x95_SetupDiCreateDeviceInfoListExA(ClassGuid, hwndParent, m, Reserved);
	xfree(m);
	return h;
}

X95 BOOL WINAPI x95_SetupDiDestroyDeviceInfoList(HDEVINFO DeviceInfoSet)
{
	devset* s = to_set(DeviceInfoSet);
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	while (s->n)
	{
		/* out of the set first: drop_elem looks at the others */
		devent* e = s->dev[0];
		memmove(&s->dev[0], &s->dev[1], (s->n - 1) * sizeof(s->dev[0]));
		s->n--;
		drop_elem(s, e);
	}
	disconnect_machine(s->hm);
	s->magic = 0;
	xfree(s->dev);
	xfree(s->cip);
	xfree(s);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetDeviceInfoListClass(HDEVINFO DeviceInfoSet, LPGUID ClassGuid)
{
	devset* s = to_set(DeviceInfoSet);
	if (!s || !ClassGuid)
	{
		SetLastError(s ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!s->has_cls)
	{
		SetLastError(ERROR_NO_ASSOCIATED_CLASS);
		return FALSE;
	}
	*ClassGuid = s->cls;
	return TRUE;
}

/* SP_DEVINFO_LIST_DETAIL_DATA as Windows 98 SE has it: RemoteMachineName[MAX_COMPUTERNAME_LENGTH + 3], so cbSize
   42 (A) - the only size its SETUPAPI accepts (measured; the later [MAX_PATH + 3] form, 287, gets
   ERROR_INVALID_USER_BUFFER) - and 60 (W) */
#define LIST_DETAIL_NAME_98 (MAX_COMPUTERNAME_LENGTH + 3)
#define LIST_DETAIL_SIZE_98A (sizeof(DWORD) + sizeof(GUID) + sizeof(HANDLE) + LIST_DETAIL_NAME_98)
#define LIST_DETAIL_SIZE_98W (sizeof(DWORD) + sizeof(GUID) + sizeof(HANDLE) + LIST_DETAIL_NAME_98 * sizeof(WCHAR))

X95 BOOL WINAPI x95_SetupDiGetDeviceInfoListDetailA(HDEVINFO DeviceInfoSet, PSP_DEVINFO_LIST_DETAIL_DATA_A d)
{
	devset* s = to_set(DeviceInfoSet);
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!d || d->cbSize != LIST_DETAIL_SIZE_98A)
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	if (s->has_cls)
		d->ClassGuid = s->cls;
	else
		memset(&d->ClassGuid, 0, sizeof(GUID));
	d->RemoteMachineHandle = s->hm;
	lstrcpynA(d->RemoteMachineName, s->machine, LIST_DETAIL_NAME_98);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetDeviceInfoListDetailW(HDEVINFO DeviceInfoSet, PSP_DEVINFO_LIST_DETAIL_DATA_W d)
{
	devset* s = to_set(DeviceInfoSet);
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!d || d->cbSize != LIST_DETAIL_SIZE_98W)
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	if (s->has_cls)
		d->ClassGuid = s->cls;
	else
		memset(&d->ClassGuid, 0, sizeof(GUID));
	d->RemoteMachineHandle = s->hm;
	d->RemoteMachineName[0] = 0;
	MultiByteToWideChar(CP_ACP, 0, s->machine, -1, d->RemoteMachineName, LIST_DETAIL_NAME_98);
	d->RemoteMachineName[LIST_DETAIL_NAME_98 - 1] = 0;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiEnumDeviceInfo(HDEVINFO DeviceInfoSet, DWORD MemberIndex, PSP_DEVINFO_DATA DeviceInfoData)
{
	devset* s = to_set(DeviceInfoSet);
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	if ((int) MemberIndex >= s->n)
	{
		SetLastError(ERROR_NO_MORE_ITEMS);
		return FALSE;
	}
	fill_data(DeviceInfoData, s->dev[MemberIndex]);
	return TRUE;
}

static BOOL check_data(HDEVINFO h, PSP_DEVINFO_DATA d)
{
	if (!to_set(h))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!d || d->cbSize != sizeof(SP_DEVINFO_DATA))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return TRUE;
}

/* the element's device instance ID: the created one's, else the devnode's */
static BOOL elem_id(HDEVINFO h, PSP_DEVINFO_DATA d, char* id)
{
	devent* e = find_elem(to_set(h), d);
	if (e && e->created)
	{
		lstrcpynA(id, e->id, MAX_DEVICE_ID_LEN);
		return TRUE;
	}
	if (CM_Get_Device_IDA(d->DevInst, id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS)
	{
		SetLastError(ERROR_NO_SUCH_DEVINST);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetDeviceInstanceIdA(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData, PSTR DeviceInstanceId,
		DWORD DeviceInstanceIdSize, PDWORD RequiredSize)
{
	char id[MAX_DEVICE_ID_LEN];
	if (!check_data(DeviceInfoSet, DeviceInfoData) || !elem_id(DeviceInfoSet, DeviceInfoData, id))
		return FALSE;
	return out_a(id, DeviceInstanceId, DeviceInstanceIdSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetDeviceInstanceIdW(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData, PWSTR DeviceInstanceId,
		DWORD DeviceInstanceIdSize, PDWORD RequiredSize)
{
	char id[MAX_DEVICE_ID_LEN];
	if (!check_data(DeviceInfoSet, DeviceInfoData) || !elem_id(DeviceInfoSet, DeviceInfoData, id))
		return FALSE;
	return out_w(id, DeviceInstanceId, DeviceInstanceIdSize, RequiredSize);
}

/* opening and creating elements */

static BOOL valid_instance_id(const char* id)
{
	int parts = 1;
	const char* p;
	if (!*id || *id == '\\')
		return FALSE;
	for (p = id ; *p ; p++)
	{
		if (*p == '\\')
		{
			if (p[1] == '\\' || !p[1])
				return FALSE;
			parts++;
		}
		else if ((unsigned char) *p <= ' ' || *p == ',')
			return FALSE;
	}
	return parts == 3 && lstrlenA(id) < MAX_DEVICE_ID_LEN;
}

static BOOL enum_key_exists(const char* id)
{
	char path[MAX_DEVICE_ID_LEN + 8];
	HKEY k;
	enum_key_path(id, path);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k))
		return FALSE;
	RegCloseKey(k);
	return TRUE;
}

static devent* find_created(devset* s, const char* id)
{
	int i;
	for (i = 0 ; i < s->n ; i++)
		if (s->dev[i]->created && !lstrcmpiA(s->dev[i]->id, id))
			return s->dev[i];
	return NULL;
}

static BOOL open_device_info(HDEVINFO h, const char* id, HWND hwnd, DWORD flags, PSP_DEVINFO_DATA d)
{
	devset* s = to_set(h);
	devent* e;
	DEVINST dn;
	GUID g;
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (flags & ~(DIOD_INHERIT_CLASSDRVS | DIOD_CANCEL_REMOVE))
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return FALSE;
	}
	if (!id)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (d && d->cbSize != sizeof(SP_DEVINFO_DATA))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	if ((e = find_created(s, id)))
	{
		fill_data(d, e);
		return TRUE;
	}
	if (!*id || CM_Locate_DevNodeA(&dn, (DEVINSTID_A) id, 0) != CR_SUCCESS || !is_device(dn, &g))
	{
		SetLastError(ERROR_NO_SUCH_DEVINST);
		return FALSE;
	}
	if ((e = find_dn(s, dn)))
	{
		fill_data(d, e);
		return TRUE;
	}
	if (s->has_cls && memcmp(&g, &s->cls, sizeof(GUID)))
	{
		SetLastError(ERROR_CLASS_MISMATCH);
		return FALSE;
	}
	if (!(e = set_add(s, dn, &g)))
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	if (hwnd)
		e->ip.hwndParent = hwnd;
	fill_data(d, e);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiOpenDeviceInfoA(HDEVINFO DeviceInfoSet, PCSTR DeviceInstanceId, HWND hwndParent, DWORD OpenFlags,
		PSP_DEVINFO_DATA DeviceInfoData)
{
	return open_device_info(DeviceInfoSet, DeviceInstanceId, hwndParent, OpenFlags, DeviceInfoData);
}

X95 BOOL WINAPI x95_SetupDiOpenDeviceInfoW(HDEVINFO DeviceInfoSet, PCWSTR DeviceInstanceId, HWND hwndParent, DWORD OpenFlags,
		PSP_DEVINFO_DATA DeviceInfoData)
{
	char* a = w2a(DeviceInstanceId);
	BOOL r = open_device_info(DeviceInfoSet, a, hwndParent, OpenFlags, DeviceInfoData);
	xfree(a);
	return r;
}

static void set_reg_sz(HKEY k, const char* name, const char* v)
{
	RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) v, lstrlenA(v) + 1);
}

static BOOL create_device_info(HDEVINFO h, const char* name, const GUID* cls, const char* desc, HWND hwnd, DWORD flags,
		PSP_DEVINFO_DATA d)
{
	devset* s = to_set(h);
	devent* e;
	char id[MAX_DEVICE_ID_LEN], path[MAX_DEVICE_ID_LEN + 8], gs[40];
	const char* cn;
	BOOL made_parent = FALSE;
	HKEY k;
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (flags & ~(DICD_GENERATE_ID | DICD_INHERIT_CLASSDRVS))
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return FALSE;
	}
	if (!name || !cls)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (d && d->cbSize != sizeof(SP_DEVINFO_DATA))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	if (s->has_cls && memcmp(cls, &s->cls, sizeof(GUID)))
	{
		SetLastError(ERROR_CLASS_MISMATCH);
		return FALSE;
	}
	if (flags & DICD_GENERATE_ID)
	{
		/* a root-enumerated device: ROOT\<name>\<first free 4-digit instance> */
		int i;
		if (!*name || strchr(name, '\\') || lstrlenA(name) > MAX_DEVICE_ID_LEN - 12)
		{
			SetLastError(ERROR_INVALID_DEVINST_NAME);
			return FALSE;
		}
		sprintf(path, "Enum\\ROOT\\%s", name);
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k))
			made_parent = TRUE;
		else
			RegCloseKey(k);
		for (i = 0 ; i < 10000 ; i++)
		{
			sprintf(id, "ROOT\\%s\\%04d", name, i);
			if (!enum_key_exists(id) && !find_created(s, id))
				break;
		}
	}
	else
	{
		lstrcpynA(id, name, sizeof(id));
		if (!valid_instance_id(id))
		{
			SetLastError(ERROR_INVALID_DEVINST_NAME);
			return FALSE;
		}
		if (enum_key_exists(id) || find_created(s, id))
		{
			SetLastError(ERROR_DEVINST_ALREADY_EXISTS);
			return FALSE;
		}
		lstrcpynA(path, "Enum\\", sizeof(path));
		lstrcatA(path, id);
		*strrchr(path, '\\') = 0;
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k))
			made_parent = TRUE;
		else
			RegCloseKey(k);
	}
	CharUpperA(id);
	enum_key_path(id, path);
	if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL))
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	guid_str(cls, gs);
	set_reg_sz(k, "ClassGUID", gs);
	if ((cn = class_name_of(cls)))
		set_reg_sz(k, "Class", cn);
	if (desc)
		set_reg_sz(k, "DeviceDesc", desc);
	RegCloseKey(k);
	if (!(e = set_add(s, CREATED_DEVINST | (++serial & 0xFFFF), cls)))
	{
		RegDeleteKeyA(HKEY_LOCAL_MACHINE, path);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	e->created = TRUE;
	e->made_parent = made_parent;
	e->id = xstrdup(id);
	if (hwnd)
		e->ip.hwndParent = hwnd;
	fill_data(d, e);
	SetLastError(NO_ERROR);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiCreateDeviceInfoA(HDEVINFO DeviceInfoSet, PCSTR DeviceName, const GUID* ClassGuid,
		PCSTR DeviceDescription, HWND hwndParent, DWORD CreationFlags, PSP_DEVINFO_DATA DeviceInfoData)
{
	return create_device_info(DeviceInfoSet, DeviceName, ClassGuid, DeviceDescription, hwndParent, CreationFlags,
			DeviceInfoData);
}

X95 BOOL WINAPI x95_SetupDiCreateDeviceInfoW(HDEVINFO DeviceInfoSet, PCWSTR DeviceName, const GUID* ClassGuid,
		PCWSTR DeviceDescription, HWND hwndParent, DWORD CreationFlags, PSP_DEVINFO_DATA DeviceInfoData)
{
	char *n = w2a(DeviceName), *ds = w2a(DeviceDescription);
	BOOL r = create_device_info(DeviceInfoSet, n, ClassGuid, ds, hwndParent, CreationFlags, DeviceInfoData);
	xfree(n);
	xfree(ds);
	return r;
}

X95 BOOL WINAPI x95_SetupDiRegisterDeviceInfo(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData, DWORD Flags,
		PSP_DETSIG_CMPPROC CompareProc, PVOID CompareContext, PSP_DEVINFO_DATA DupDeviceInfoData)
{
	devset* s;
	devent* e;
	if (!check_data(DeviceInfoSet, DeviceInfoData))
		return FALSE;
	s = to_set(DeviceInfoSet);
	if (Flags & ~SPRDI_FIND_DUPS)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return FALSE;
	}
	if (!(e = find_elem(s, DeviceInfoData)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	/* root-enumerated devices have no resources to compare: no duplicates are found */
	e->registered = TRUE;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiDeleteDeviceInfo(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData)
{
	devset* s;
	devent* e;
	int i;
	if (!check_data(DeviceInfoSet, DeviceInfoData))
		return FALSE;
	s = to_set(DeviceInfoSet);
	if (!(e = find_elem(s, DeviceInfoData)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	for (i = 0 ; i < s->n ; i++)
		if (s->dev[i] == e)
		{
			memmove(&s->dev[i], &s->dev[i + 1], (s->n - i - 1) * sizeof(s->dev[0]));
			s->n--;
			break;
		}
	drop_elem(s, e);
	return TRUE;
}

/* install parameters, class install parameters, the selected device */

static BOOL install_params(HDEVINFO h, PSP_DEVINFO_DATA d, SP_DEVINSTALL_PARAMS_A** ip, BYTE*** cip, DWORD** cipsize)
{
	devset* s = to_set(h);
	devent* e;
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!d)
	{
		*ip = &s->ip;
		if (cip)
		{
			*cip = &s->cip;
			*cipsize = &s->cipsize;
		}
		return TRUE;
	}
	if (d->cbSize != sizeof(SP_DEVINFO_DATA) || !(e = find_elem(s, d)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*ip = &e->ip;
	if (cip)
	{
		*cip = &e->cip;
		*cipsize = &e->cipsize;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetDeviceInstallParamsA(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		PSP_DEVINSTALL_PARAMS_A p)
{
	SP_DEVINSTALL_PARAMS_A* ip;
	if (!install_params(DeviceInfoSet, DeviceInfoData, &ip, NULL, NULL))
		return FALSE;
	if (!p || p->cbSize != sizeof(*p))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	*p = *ip;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetDeviceInstallParamsW(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		PSP_DEVINSTALL_PARAMS_W p)
{
	SP_DEVINSTALL_PARAMS_A* ip;
	if (!install_params(DeviceInfoSet, DeviceInfoData, &ip, NULL, NULL))
		return FALSE;
	if (!p || p->cbSize != sizeof(*p))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	p->Flags = ip->Flags;
	p->FlagsEx = ip->FlagsEx;
	p->hwndParent = ip->hwndParent;
	p->InstallMsgHandler = ip->InstallMsgHandler;
	p->InstallMsgHandlerContext = ip->InstallMsgHandlerContext;
	p->FileQueue = ip->FileQueue;
	p->ClassInstallReserved = ip->ClassInstallReserved;
	p->Reserved = ip->Reserved;
	MultiByteToWideChar(CP_ACP, 0, ip->DriverPath, -1, p->DriverPath, MAX_PATH);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiSetDeviceInstallParamsA(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		PSP_DEVINSTALL_PARAMS_A p)
{
	SP_DEVINSTALL_PARAMS_A* ip;
	if (!install_params(DeviceInfoSet, DeviceInfoData, &ip, NULL, NULL))
		return FALSE;
	if (!p || p->cbSize != sizeof(*p))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	*ip = *p;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiSetDeviceInstallParamsW(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		PSP_DEVINSTALL_PARAMS_W p)
{
	SP_DEVINSTALL_PARAMS_A* ip;
	if (!install_params(DeviceInfoSet, DeviceInfoData, &ip, NULL, NULL))
		return FALSE;
	if (!p || p->cbSize != sizeof(*p))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	ip->Flags = p->Flags;
	ip->FlagsEx = p->FlagsEx;
	ip->hwndParent = p->hwndParent;
	ip->InstallMsgHandler = p->InstallMsgHandler;
	ip->InstallMsgHandlerContext = p->InstallMsgHandlerContext;
	ip->FileQueue = p->FileQueue;
	ip->ClassInstallReserved = p->ClassInstallReserved;
	ip->Reserved = p->Reserved;
	WideCharToMultiByte(CP_ACP, 0, p->DriverPath, -1, ip->DriverPath, MAX_PATH, NULL, NULL);
	return TRUE;
}

/* the class install parameters are a structure starting with SP_CLASSINSTALL_HEADER; the A and W forms of the
   ones with strings are kept as given */
X95 BOOL WINAPI x95_SetupDiSetClassInstallParamsA(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		PSP_CLASSINSTALL_HEADER ClassInstallParams, DWORD ClassInstallParamsSize)
{
	SP_DEVINSTALL_PARAMS_A* ip;
	BYTE** cip;
	DWORD* cipsize;
	if (!install_params(DeviceInfoSet, DeviceInfoData, &ip, &cip, &cipsize))
		return FALSE;
	if (!ClassInstallParams)
	{
		if (ClassInstallParamsSize)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		xfree(*cip);
		*cip = NULL;
		*cipsize = 0;
		ip->Flags &= ~DI_CLASSINSTALLPARAMS;
		return TRUE;
	}
	if (ClassInstallParamsSize < sizeof(SP_CLASSINSTALL_HEADER) ||
			ClassInstallParams->cbSize != sizeof(SP_CLASSINSTALL_HEADER))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	xfree(*cip);
	*cip = (BYTE*) xalloc(ClassInstallParamsSize);
	if (!*cip)
	{
		*cipsize = 0;
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	memcpy(*cip, ClassInstallParams, ClassInstallParamsSize);
	*cipsize = ClassInstallParamsSize;
	ip->Flags |= DI_CLASSINSTALLPARAMS;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiSetClassInstallParamsW(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		PSP_CLASSINSTALL_HEADER ClassInstallParams, DWORD ClassInstallParamsSize)
{
	return x95_SetupDiSetClassInstallParamsA(DeviceInfoSet, DeviceInfoData, ClassInstallParams, ClassInstallParamsSize);
}

X95 BOOL WINAPI x95_SetupDiGetClassInstallParamsA(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		PSP_CLASSINSTALL_HEADER ClassInstallParams, DWORD ClassInstallParamsSize, PDWORD RequiredSize)
{
	SP_DEVINSTALL_PARAMS_A* ip;
	BYTE** cip;
	DWORD* cipsize;
	if (!install_params(DeviceInfoSet, DeviceInfoData, &ip, &cip, &cipsize))
		return FALSE;
	if (ClassInstallParams && (ClassInstallParamsSize < sizeof(SP_CLASSINSTALL_HEADER) ||
			ClassInstallParams->cbSize != sizeof(SP_CLASSINSTALL_HEADER)))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	if (!*cip)
	{
		SetLastError(ERROR_NO_CLASSINSTALL_PARAMS);
		return FALSE;
	}
	if (RequiredSize)
		*RequiredSize = *cipsize;
	if (!ClassInstallParams || ClassInstallParamsSize < *cipsize)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(ClassInstallParams, *cip, *cipsize);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetClassInstallParamsW(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		PSP_CLASSINSTALL_HEADER ClassInstallParams, DWORD ClassInstallParamsSize, PDWORD RequiredSize)
{
	return x95_SetupDiGetClassInstallParamsA(DeviceInfoSet, DeviceInfoData, ClassInstallParams, ClassInstallParamsSize,
			RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetSelectedDevice(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData)
{
	devset* s = to_set(DeviceInfoSet);
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
	{
		SetLastError(ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	if (!s->selected)
	{
		SetLastError(ERROR_NO_DEVICE_SELECTED);
		return FALSE;
	}
	fill_data(DeviceInfoData, s->selected);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiSetSelectedDevice(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData)
{
	devset* s;
	devent* e;
	if (!check_data(DeviceInfoSet, DeviceInfoData))
		return FALSE;
	s = to_set(DeviceInfoSet);
	if (!(e = find_elem(s, DeviceInfoData)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	s->selected = e;
	return TRUE;
}

/* device properties */

/* SPDRP_x -> the value names of a device key under HKLM\Enum (Windows 9x), as aux95 CFGMGR32 reads them */
static const char* spdrp_value(DWORD p)
{
	switch (p)
	{
	case SPDRP_DEVICEDESC: return "DeviceDesc";
	case SPDRP_HARDWAREID: return "HardwareID";
	case SPDRP_COMPATIBLEIDS: return "CompatibleIDs";
	case SPDRP_SERVICE: return "Service";
	case SPDRP_CLASS: return "Class";
	case SPDRP_CLASSGUID: return "ClassGUID";
	case SPDRP_DRIVER: return "Driver";
	case SPDRP_CONFIGFLAGS: return "ConfigFlags";
	case SPDRP_MFG: return "Mfg";
	case SPDRP_FRIENDLYNAME: return "FriendlyName";
	case SPDRP_LOCATION_INFORMATION: return "LocationInformation";
	case SPDRP_UPPERFILTERS: return "UpperFilters";
	case SPDRP_LOWERFILTERS: return "LowerFilters";
	}
	return NULL;
}

/* a created element's property: its device key, read as CFGMGR32 reads the devnode's (ID lists comma-separated) */
static BOOL created_prop(devent* e, DWORD prop, PDWORD type, PBYTE buf, DWORD size, PDWORD req, BOOL wide)
{
	const char* v = spdrp_value(prop);
	char path[MAX_DEVICE_ID_LEN + 8];
	BYTE data[2048];
	DWORD sz = sizeof(data) - 2, t, need, i;
	HKEY k;
	if (!v)
	{
		SetLastError(ERROR_INVALID_REG_PROPERTY);
		return FALSE;
	}
	enum_key_path(e->id, path);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k))
	{
		SetLastError(ERROR_NO_SUCH_DEVINST);
		return FALSE;
	}
	if (RegQueryValueExA(k, v, NULL, &t, data, &sz))
	{
		RegCloseKey(k);
		SetLastError(ERROR_INVALID_DATA);
		return FALSE;
	}
	RegCloseKey(k);
	if ((prop == SPDRP_HARDWAREID || prop == SPDRP_COMPATIBLEIDS) && t == REG_SZ)
	{
		for (i = 0 ; i < sz && data[i] ; i++)
			if (data[i] == ',')
				data[i] = 0;
		if (sz && data[sz - 1])
			data[sz++] = 0;
		data[sz++] = 0;
		t = REG_MULTI_SZ;
	}
	need = sz;
	if (wide && (t == REG_SZ || t == REG_MULTI_SZ || t == REG_EXPAND_SZ))
		need = MultiByteToWideChar(CP_ACP, 0, (char*) data, sz, NULL, 0) * sizeof(WCHAR);
	if (type)
		*type = t;
	if (req)
		*req = need;
	if (!buf || size < need)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	if (need != sz)
		MultiByteToWideChar(CP_ACP, 0, (char*) data, sz, (LPWSTR) buf, need / sizeof(WCHAR));
	else
		memcpy(buf, data, sz);
	return TRUE;
}

/* SPDRP_x = CM_DRP_x - 1 */
static BOOL get_prop(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD prop, PDWORD type, PBYTE buf, DWORD size, PDWORD req, BOOL wide)
{
	ULONG len = size, t = 0;
	CONFIGRET r;
	devent* e;
	if (!check_data(h, d))
		return FALSE;
	if ((e = find_elem(to_set(h), d)) && e->created)
		return created_prop(e, prop, type, buf, size, req, wide);
	if (prop == SPDRP_CLASSGUID)
	{
		/* Windows 95 device keys have no ClassGUID: the GUID of the class */
		char s[64];
		ULONG l2 = sizeof(s), t2;
		if (CM_Get_DevNode_Registry_PropertyA(d->DevInst, CM_DRP_CLASSGUID, &t2, s, &l2, 0) != CR_SUCCESS)
		{
			static const GUID null_guid = { 0 };
			if (!memcmp(&d->ClassGuid, &null_guid, sizeof(GUID)) && !class_name_of(&d->ClassGuid))
			{
				SetLastError(ERROR_INVALID_DATA);
				return FALSE;
			}
			guid_str(&d->ClassGuid, s);
			if (type)
				*type = REG_SZ;
			return wide ? out_w(s, (PWSTR) buf, size / sizeof(WCHAR), req) : out_a(s, (PSTR) buf, size, req);
		}
	}
	if (wide)
		r = CM_Get_DevNode_Registry_PropertyW(d->DevInst, prop + 1, &t, buf, &len, 0);
	else
		r = CM_Get_DevNode_Registry_PropertyA(d->DevInst, prop + 1, &t, buf, &len, 0);
	if (type)
		*type = t;
	if (req)
		*req = len;
	switch (r)
	{
	case CR_SUCCESS: return TRUE;
	case CR_BUFFER_SMALL: SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE;
	case CR_INVALID_PROPERTY: SetLastError(ERROR_INVALID_REG_PROPERTY); return FALSE;
	default: SetLastError(ERROR_INVALID_DATA); return FALSE;
	}
}

X95 BOOL WINAPI x95_SetupDiGetDeviceRegistryPropertyA(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Property, PDWORD PropertyRegDataType,
		PBYTE PropertyBuffer, DWORD PropertyBufferSize, PDWORD RequiredSize)
{
	return get_prop(h, d, Property, PropertyRegDataType, PropertyBuffer, PropertyBufferSize, RequiredSize, FALSE);
}

X95 BOOL WINAPI x95_SetupDiGetDeviceRegistryPropertyW(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Property, PDWORD PropertyRegDataType,
		PBYTE PropertyBuffer, DWORD PropertyBufferSize, PDWORD RequiredSize)
{
	return get_prop(h, d, Property, PropertyRegDataType, PropertyBuffer, PropertyBufferSize, RequiredSize, TRUE);
}

/* writing goes to the device key under HKLM\Enum, in Windows 9x's form: ID lists comma-separated; a class GUID
   also sets the class name, as the class is kept by name on Windows 95 */
static BOOL set_prop(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD prop, const BYTE* buf, DWORD size, BOOL wide)
{
	const char* v = spdrp_value(prop);
	char id[MAX_DEVICE_ID_LEN], path[MAX_DEVICE_ID_LEN + 8];
	char* data = NULL;
	DWORD type = REG_SZ, n;
	HKEY k;
	LONG err;
	if (!check_data(h, d))
		return FALSE;
	if (!v || prop == SPDRP_CLASS)
	{
		SetLastError(ERROR_INVALID_REG_PROPERTY);
		return FALSE;
	}
	if (size && !buf)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!elem_id(h, d, id))
		return FALSE;
	enum_key_path(id, path);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_ALL_ACCESS, &k))
	{
		SetLastError(ERROR_NO_SUCH_DEVINST);
		return FALSE;
	}
	if (!size)
	{
		RegDeleteValueA(k, v);
		RegCloseKey(k);
		return TRUE;
	}
	if (prop == SPDRP_CONFIGFLAGS)
	{
		if (size != sizeof(DWORD))
		{
			RegCloseKey(k);
			SetLastError(ERROR_INVALID_DATA);
			return FALSE;
		}
		err = RegSetValueExA(k, v, 0, REG_BINARY, buf, size);
		RegCloseKey(k);
		SetLastError(err);
		return !err;
	}
	/* strings and lists of strings */
	if (wide)
	{
		const WCHAR* w = (const WCHAR*) buf;
		DWORD wl = size / sizeof(WCHAR);
		n = WideCharToMultiByte(CP_ACP, 0, w, wl, NULL, 0, NULL, NULL);
		data = (char*) xalloc(n + 2);
		if (data)
			WideCharToMultiByte(CP_ACP, 0, w, wl, data, n, NULL, NULL);
	}
	else
	{
		n = size;
		data = (char*) xalloc(n + 2);
		if (data)
			memcpy(data, buf, n);
	}
	if (!data)
	{
		RegCloseKey(k);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	if (prop == SPDRP_HARDWAREID || prop == SPDRP_COMPATIBLEIDS || prop == SPDRP_UPPERFILTERS || prop == SPDRP_LOWERFILTERS)
	{
		/* a multi-string becomes "a,b,c" */
		char* p = data;
		DWORD i;
		for (i = 0 ; i + 1 < n && !(data[i] == 0 && data[i + 1] == 0) ; i++)
			if (!data[i])
				data[i] = ',';
		data[i] = 0;
		n = lstrlenA(p) + 1;
	}
	else
		data[n] = 0;
	err = RegSetValueExA(k, v, 0, type, (BYTE*) data, lstrlenA(data) + 1);
	if (!err && prop == SPDRP_CLASSGUID)
	{
		GUID g;
		const char* cn;
		if (str_guid(data, &g) && (cn = class_name_of(&g)))
			set_reg_sz(k, "Class", cn);
	}
	RegCloseKey(k);
	xfree(data);
	SetLastError(err);
	return !err;
}

X95 BOOL WINAPI x95_SetupDiSetDeviceRegistryPropertyA(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Property, const BYTE* PropertyBuffer,
		DWORD PropertyBufferSize)
{
	return set_prop(h, d, Property, PropertyBuffer, PropertyBufferSize, FALSE);
}

X95 BOOL WINAPI x95_SetupDiSetDeviceRegistryPropertyW(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Property, const BYTE* PropertyBuffer,
		DWORD PropertyBufferSize)
{
	return set_prop(h, d, Property, PropertyBuffer, PropertyBufferSize, TRUE);
}

/* device registry keys: DIREG_DEV is the device key itself (HKLM\Enum\<id>; with DICS_FLAG_CONFIGSPECIFIC the one
   under HKLM\Config\<profile>\Enum), DIREG_DRV the driver key under Services\Class */

static BOOL current_config(char* out)
{
	HKEY k;
	DWORD sz = 16;
	lstrcpyA(out, "0001");
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\IDConfigDB", 0, KEY_READ, &k))
		return FALSE;
	RegQueryValueExA(k, "CurrentConfig", NULL, NULL, (BYTE*) out, &sz);
	RegCloseKey(k);
	return TRUE;
}

static BOOL dev_key_path(const char* id, DWORD scope, DWORD profile, char* path)
{
	if (scope == DICS_FLAG_GLOBAL)
	{
		enum_key_path(id, path);
		return TRUE;
	}
	if (scope == DICS_FLAG_CONFIGSPECIFIC)
	{
		char cfg[16];
		if (profile)
			sprintf(cfg, "%04lu", (unsigned long) profile);
		else
			current_config(cfg);
		sprintf(path, "Config\\%s\\Enum\\%s", cfg, id);
		return TRUE;
	}
	return FALSE;
}

static HKEY open_dev_key(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Scope, DWORD HwProfile, DWORD KeyType, REGSAM sam, BOOL create)
{
	char id[MAX_DEVICE_ID_LEN], path[MAX_PATH + MAX_DEVICE_ID_LEN];
	HKEY k = NULL;
	if (!check_data(h, d))
		return (HKEY) INVALID_HANDLE_VALUE;
	if (KeyType != DIREG_DEV && KeyType != DIREG_DRV)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return (HKEY) INVALID_HANDLE_VALUE;
	}
	if (Scope != DICS_FLAG_GLOBAL && Scope != DICS_FLAG_CONFIGSPECIFIC)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return (HKEY) INVALID_HANDLE_VALUE;
	}
	if (!elem_id(h, d, id))
		return (HKEY) INVALID_HANDLE_VALUE;
	if (KeyType == DIREG_DEV)
	{
		LONG e;
		dev_key_path(id, Scope, HwProfile, path);
		if (create)
			e = RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, sam, NULL, &k, NULL);
		else
			e = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, sam, &k);
		if (e)
		{
			SetLastError(create ? e : ERROR_KEY_DOES_NOT_EXIST);
			return (HKEY) INVALID_HANDLE_VALUE;
		}
		return k;
	}
	else
	{
		/* the driver key: the device's Driver value names it; created here for a device without one */
		char drv[MAX_PATH];
		DWORD sz = sizeof(drv);
		HKEY dk;
		enum_key_path(id, path);
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_ALL_ACCESS, &dk))
		{
			SetLastError(ERROR_KEY_DOES_NOT_EXIST);
			return (HKEY) INVALID_HANDLE_VALUE;
		}
		if (RegQueryValueExA(dk, "Driver", NULL, NULL, (BYTE*) drv, &sz) || !drv[0])
		{
			char cls[64];
			GUID g;
			int i;
			if (!create)
			{
				RegCloseKey(dk);
				SetLastError(ERROR_KEY_DOES_NOT_EXIST);
				return (HKEY) INVALID_HANDLE_VALUE;
			}
			if (!device_class_of_key(dk, &g) || !class_key_name(&g, cls, sizeof(cls)))
			{
				RegCloseKey(dk);
				SetLastError(ERROR_INVALID_CLASS);
				return (HKEY) INVALID_HANDLE_VALUE;
			}
			for (i = 0 ; i < 10000 ; i++)
			{
				HKEY t;
				sprintf(drv, "%s\\%04d", cls, i);
				sprintf(path, "%s\\%s", class_key, drv);
				if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &t))
					break;
				RegCloseKey(t);
			}
			set_reg_sz(dk, "Driver", drv);
			{
				devent* e = find_elem(to_set(h), d);
				if (e && e->created)
				{
					xfree(e->made_drv);
					e->made_drv = xstrdup(drv);
				}
			}
		}
		RegCloseKey(dk);
		if (Scope == DICS_FLAG_CONFIGSPECIFIC)
		{
			/* configuration-specific driver data has no place on Windows 9x */
			SetLastError(ERROR_INVALID_FLAGS);
			return (HKEY) INVALID_HANDLE_VALUE;
		}
		sprintf(path, "%s\\%s", class_key, drv);
		if ((create ? RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, sam, NULL, &k, NULL) :
				RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, sam, &k)))
		{
			SetLastError(ERROR_KEY_DOES_NOT_EXIST);
			return (HKEY) INVALID_HANDLE_VALUE;
		}
		return k;
	}
}

X95 HKEY WINAPI x95_SetupDiOpenDevRegKey(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Scope, DWORD HwProfile, DWORD KeyType, REGSAM samDesired)
{
	HKEY k = NULL;
	devent* e;
	if (!check_data(h, d))
		return (HKEY) INVALID_HANDLE_VALUE;
	if ((e = find_elem(to_set(h), d)) && e->created)
		return open_dev_key(h, d, Scope, HwProfile, KeyType, samDesired, FALSE);
	if (CM_Open_DevNode_Key(d->DevInst, samDesired, 0, RegDisposition_OpenExisting, &k,
			KeyType == DIREG_DRV ? CM_REGISTRY_SOFTWARE : CM_REGISTRY_HARDWARE) != CR_SUCCESS)
	{
		SetLastError(ERROR_KEY_DOES_NOT_EXIST);
		return (HKEY) INVALID_HANDLE_VALUE;
	}
	return k;
}

static HKEY create_dev_reg_key(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Scope, DWORD HwProfile, DWORD KeyType, HINF inf,
		const char* section)
{
	HKEY k = open_dev_key(h, d, Scope, HwProfile, KeyType, KEY_ALL_ACCESS, TRUE);
	if (k == (HKEY) INVALID_HANDLE_VALUE)
		return k;
	if (inf && inf != INVALID_HANDLE_VALUE && section)
	{
		/* the registry directives of that INF section, with HKR this key */
		inf_file* f = to_inf(inf);
		if (!f || !do_registry(f, section, k))
		{
			DWORD e = f ? GetLastError() : ERROR_INVALID_HANDLE;
			RegCloseKey(k);
			SetLastError(e);
			return (HKEY) INVALID_HANDLE_VALUE;
		}
	}
	SetLastError(NO_ERROR);
	return k;
}

X95 HKEY WINAPI x95_SetupDiCreateDevRegKeyA(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Scope, DWORD HwProfile, DWORD KeyType,
		HINF InfHandle, PCSTR InfSectionName)
{
	return create_dev_reg_key(h, d, Scope, HwProfile, KeyType, InfHandle, InfSectionName);
}

X95 HKEY WINAPI x95_SetupDiCreateDevRegKeyW(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Scope, DWORD HwProfile, DWORD KeyType,
		HINF InfHandle, PCWSTR InfSectionName)
{
	char* s = w2a(InfSectionName);
	HKEY k = create_dev_reg_key(h, d, Scope, HwProfile, KeyType, InfHandle, s);
	xfree(s);
	return k;
}

/* device interfaces: Windows 95 has none, so a set never has any */

X95 BOOL WINAPI x95_SetupDiEnumDeviceInterfaces(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData,
		const GUID* InterfaceClassGuid, DWORD MemberIndex, PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
	if (!to_set(DeviceInfoSet))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!DeviceInterfaceData || DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA) || !InterfaceClassGuid)
	{
		SetLastError(DeviceInterfaceData && DeviceInterfaceData->cbSize == sizeof(SP_DEVICE_INTERFACE_DATA) ?
				ERROR_INVALID_PARAMETER : ERROR_INVALID_USER_BUFFER);
		return FALSE;
	}
	SetLastError(ERROR_NO_MORE_ITEMS);
	return FALSE;
}


X95 BOOL WINAPI x95_SetupDiOpenDeviceInterfaceA(HDEVINFO DeviceInfoSet, PCSTR DevicePath, DWORD OpenFlags,
		PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
	if (!to_set(DeviceInfoSet))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!DevicePath)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	SetLastError(ERROR_NO_SUCH_DEVICE_INTERFACE);
	return FALSE;
}

X95 BOOL WINAPI x95_SetupDiOpenDeviceInterfaceW(HDEVINFO DeviceInfoSet, PCWSTR DevicePath, DWORD OpenFlags,
		PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
	return x95_SetupDiOpenDeviceInterfaceA(DeviceInfoSet, DevicePath ? "" : NULL, OpenFlags, DeviceInterfaceData);
}

/* no interface data can come from a set here: whatever is passed names none */
X95 BOOL WINAPI x95_SetupDiGetDeviceInterfaceDetailA(HDEVINFO DeviceInfoSet, PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
		PSP_DEVICE_INTERFACE_DETAIL_DATA_A DeviceInterfaceDetailData, DWORD DeviceInterfaceDetailDataSize, PDWORD RequiredSize,
		PSP_DEVINFO_DATA DeviceInfoData)
{
	if (!to_set(DeviceInfoSet))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	SetLastError(ERROR_INVALID_PARAMETER);
	return FALSE;
}

X95 BOOL WINAPI x95_SetupDiGetDeviceInterfaceDetailW(HDEVINFO DeviceInfoSet, PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
		PSP_DEVICE_INTERFACE_DETAIL_DATA_W DeviceInterfaceDetailData, DWORD DeviceInterfaceDetailDataSize, PDWORD RequiredSize,
		PSP_DEVINFO_DATA DeviceInfoData)
{
	return x95_SetupDiGetDeviceInterfaceDetailA(DeviceInfoSet, DeviceInterfaceData, NULL, 0, RequiredSize, DeviceInfoData);
}
/* the hardware profiles: Windows 9x lists them under IDConfigDB as FriendlyName<NNNN> */
static const char idconfig_key[] = "System\\CurrentControlSet\\Control\\IDConfigDB";

static DWORD hw_profiles(DWORD* list, DWORD size, DWORD* current)
{
	HKEY k;
	char name[64], cur[16];
	DWORD i, n = 0, nl, cl;
	*current = 0;
	current_config(cur);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, idconfig_key, 0, KEY_READ, &k))
		return 0;
	for (i = 0 ; nl = sizeof(name), RegEnumValueA(k, i, name, &nl, NULL, NULL, NULL, NULL) == ERROR_SUCCESS ; i++)
	{
		DWORD id, j;
		if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, name, 12, "FriendlyName", 12) != CSTR_EQUAL || !name[12])
			continue;
		id = strtoul(name + 12, NULL, 10);
		if (n >= size)
			break;
		/* sorted */
		for (j = n ; j > 0 && list[j - 1] > id ; j--)
			list[j] = list[j - 1];
		list[j] = id;
		n++;
	}
	RegCloseKey(k);
	cl = strtoul(cur, NULL, 10);
	for (i = 0 ; i < n && i < size ; i++)
		if (list[i] == cl)
			*current = i;
	return n;
}

static BOOL get_hw_profile_list(PDWORD HwProfileList, DWORD HwProfileListSize, PDWORD RequiredSize, PDWORD CurrentlyActiveIndex,
		const char* machine)
{
	DWORD tmp[64], cur, n;
	if (!check_machine(machine))
		return FALSE;
	n = hw_profiles(tmp, 64, &cur);
	if (RequiredSize)
		*RequiredSize = n;
	if (!HwProfileList || HwProfileListSize < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(HwProfileList, tmp, min(n, 64) * sizeof(DWORD));
	if (CurrentlyActiveIndex)
		*CurrentlyActiveIndex = cur;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetHwProfileList(PDWORD HwProfileList, DWORD HwProfileListSize, PDWORD RequiredSize, PDWORD CurrentlyActiveIndex)
{
	return get_hw_profile_list(HwProfileList, HwProfileListSize, RequiredSize, CurrentlyActiveIndex, NULL);
}

X95 BOOL WINAPI x95_SetupDiGetHwProfileListExA(PDWORD HwProfileList, DWORD HwProfileListSize, PDWORD RequiredSize,
		PDWORD CurrentlyActiveIndex, PCSTR MachineName, PVOID Reserved)
{
	return reserved_ok(Reserved) && get_hw_profile_list(HwProfileList, HwProfileListSize, RequiredSize, CurrentlyActiveIndex,
			MachineName);
}

X95 BOOL WINAPI x95_SetupDiGetHwProfileListExW(PDWORD HwProfileList, DWORD HwProfileListSize, PDWORD RequiredSize,
		PDWORD CurrentlyActiveIndex, PCWSTR MachineName, PVOID Reserved)
{
	char* m = w2a(MachineName);
	BOOL r = reserved_ok(Reserved) && get_hw_profile_list(HwProfileList, HwProfileListSize, RequiredSize, CurrentlyActiveIndex, m);
	xfree(m);
	return r;
}

static BOOL hw_profile_name(DWORD HwProfile, char* out, DWORD size, const char* machine)
{
	HKEY k;
	char name[32], cur[16];
	DWORD sz = size;
	LONG e;
	if (!check_machine(machine))
		return FALSE;
	if (!HwProfile)
	{
		current_config(cur);
		HwProfile = strtoul(cur, NULL, 10);
	}
	sprintf(name, "FriendlyName%04lu", (unsigned long) HwProfile);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, idconfig_key, 0, KEY_READ, &k))
	{
		SetLastError(ERROR_INVALID_HWPROFILE);
		return FALSE;
	}
	e = RegQueryValueExA(k, name, NULL, NULL, (BYTE*) out, &sz);
	RegCloseKey(k);
	if (e)
	{
		SetLastError(ERROR_INVALID_HWPROFILE);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetHwProfileFriendlyNameA(DWORD HwProfile, PSTR FriendlyName, DWORD FriendlyNameSize, PDWORD RequiredSize)
{
	char n[MAX_PATH];
	return hw_profile_name(HwProfile, n, sizeof(n), NULL) && out_a(n, FriendlyName, FriendlyNameSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetHwProfileFriendlyNameW(DWORD HwProfile, PWSTR FriendlyName, DWORD FriendlyNameSize, PDWORD RequiredSize)
{
	char n[MAX_PATH];
	return hw_profile_name(HwProfile, n, sizeof(n), NULL) && out_w(n, FriendlyName, FriendlyNameSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetHwProfileFriendlyNameExA(DWORD HwProfile, PSTR FriendlyName, DWORD FriendlyNameSize,
		PDWORD RequiredSize, PCSTR MachineName, PVOID Reserved)
{
	char n[MAX_PATH];
	return reserved_ok(Reserved) && hw_profile_name(HwProfile, n, sizeof(n), MachineName)
			&& out_a(n, FriendlyName, FriendlyNameSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupDiGetHwProfileFriendlyNameExW(DWORD HwProfile, PWSTR FriendlyName, DWORD FriendlyNameSize,
		PDWORD RequiredSize, PCWSTR MachineName, PVOID Reserved)
{
	char n[MAX_PATH], *m = w2a(MachineName);
	BOOL r = reserved_ok(Reserved) && hw_profile_name(HwProfile, n, sizeof(n), m)
			&& out_w(n, FriendlyName, FriendlyNameSize, RequiredSize);
	xfree(m);
	return r;
}

/* driver lists are not built on Windows 95 (no driver search): destroying one has nothing to do */
X95 BOOL WINAPI x95_SetupDiDestroyDriverInfoList(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData, DWORD DriverType)
{
	if (!to_set(DeviceInfoSet))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	return TRUE;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(h);
	return TRUE;
}
