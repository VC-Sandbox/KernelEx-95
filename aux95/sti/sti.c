/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  STI.DLL for Windows 95 (Windows 98 SE has it, the Still Image architecture for scanners and cameras).
 *  Windows 95 has no Still Image drivers and no Still Image monitor, so this is Windows 98 SE without imaging
 *  devices: StiCreateInstance(A/W) give an IStillImage object whose device list is empty. Applications register
 *  for device events as on 98: the name and command line go to
 *  HKLM\Software\Microsoft\Windows\CurrentVersion\StillImage\Registered Applications (the key Windows 98 SE's
 *  Still Image control panel lists). The interface and its method order are the public sti.h. The answers for an
 *  unknown device, the registration value and the object identities were measured on Windows 98 SE with
 *  verify/k98auxp.c (parity run 1): StiCreateInstance without a suffix makes the Unicode object; a Unicode object
 *  answers QueryInterface(IUnknown) with a separate IUnknown; the ANSI and Unicode objects differ in
 *  GetDeviceInfo/SetDeviceValue; the methods that need the Still Image monitor answer RPC_S_SERVER_UNAVAILABLE.
 *  Device values (GetDeviceValue/SetDeviceValue) are kept in Services\Class\<device name>\DeviceData as 98 SE's
 *  STI.DLL keeps them (see device_data). 98 SE's STI also writes a trace file and a Logging key when an object is
 *  made; that internal log is not copied (no answer depends on it).
 *  Picasa 3's setup plug-in imports StiCreateInstanceW to register itself for camera events.
 */
#include "../aux95.h"
#include <objbase.h>

#define STI_VERSION_REAL         0x00000002
#define STI_VERSION_FLAG_UNICODE 0x01000000
#define STIERR_INVALID_DEVICE_NAME ((HRESULT) 0x8007007B)   /* HRESULT_FROM_WIN32(ERROR_INVALID_NAME) */
#define STIERR_INVALID_PARAM       ((HRESULT) 0x80070057)   /* E_INVALIDARG */
#define STIERR_OLD_VERSION         ((HRESULT) 0x8007047E)   /* HRESULT_FROM_WIN32(ERROR_OLD_WIN_VERSION) */
#define STIERR_NOT_INITIALIZED     ((HRESULT) 0x80070015)   /* HRESULT_FROM_WIN32(ERROR_NOT_READY) */
#define STI_E_NO_MONITOR           ((HRESULT) 0x800706BA)   /* HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE) */
/* appended to every registered command line (measured on 98 SE: "C:\X.EXE /sti" is stored as
   "C:\X.EXE /sti /StiDevice:%1 /StiEvent:%2") */
static const char launch_args[] = " /StiDevice:%1 /StiEvent:%2";

static const GUID IID_IStillImageW_ = { 0x641bd880, 0x2dc8, 0x11d0, { 0x90, 0xea, 0x00, 0xaa, 0x00, 0x60, 0xf8, 0x6c } };
static const GUID IID_IStillImageA_ = { 0xa7b1f740, 0x1d7f, 0x11d1, { 0xac, 0xa9, 0x00, 0xa0, 0x24, 0x38, 0xad, 0x48 } };
static const GUID CLSID_Sti_ = { 0xb323f8e0, 0x2e68, 0x11d0, { 0x90, 0xea, 0x00, 0xaa, 0x00, 0x60, 0xf8, 0x6c } };

static const GUID IID_IUnknown_ = { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static const GUID IID_IClassFactory_ = { 0x00000001, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

static const char reg_apps[] = "Software\\Microsoft\\Windows\\CurrentVersion\\StillImage\\Registered Applications";
static LONG objects;

typedef struct sti
{
	const void* vtbl;
	const void* unk_vtbl;   /* the Unicode object's own IUnknown (98 SE gives a pointer other than the object) */
	LONG ref;
	BOOL unicode, initialized;
} sti;

static HRESULT WINAPI s_QueryInterface(sti* s, REFIID riid, void** ppv)
{
	if (!ppv)
		return E_POINTER;
	if (IsEqualGUID(riid, &IID_IUnknown_) || IsEqualGUID(riid, s->unicode ? &IID_IStillImageW_ : &IID_IStillImageA_))
	{
		*ppv = s->unicode && IsEqualGUID(riid, &IID_IUnknown_) ? (void*) &s->unk_vtbl : (void*) s;
		InterlockedIncrement(&s->ref);
		return S_OK;
	}
	*ppv = NULL;
	return E_NOINTERFACE;
}

static ULONG WINAPI s_AddRef(sti* s)
{
	return (ULONG) InterlockedIncrement(&s->ref);
}

static ULONG WINAPI s_Release(sti* s)
{
	LONG r = InterlockedDecrement(&s->ref);
	if (!r)
	{
		HeapFree(GetProcessHeap(), 0, s);
		InterlockedDecrement(&objects);
	}
	return (ULONG) r;
}

static HRESULT WINAPI s_Initialize(sti* s, HINSTANCE hinst, DWORD ver)
{
	if ((ver & ~STI_VERSION_FLAG_UNICODE) < STI_VERSION_REAL)
		return STIERR_OLD_VERSION;
	s->initialized = TRUE;
	return S_OK;
}

/* no imaging devices: nothing in the list (a buffer for LocalFree, as the caller frees it) */
static HRESULT WINAPI s_GetDeviceList(sti* s, DWORD type, DWORD flags, DWORD* count, void** buf)
{
	if (!count || !buf)
		return STIERR_INVALID_PARAM;
	*count = 0;
	*buf = LocalAlloc(LPTR, 4);
	return S_OK;
}

/* no device has that name: the ANSI object leaves the buffer alone (E_INVALIDARG), the Unicode one sets it to
   NULL (E_FAIL) - measured on 98 SE */
static HRESULT WINAPI s_GetDeviceInfo(sti* s, void* name, void** buf)
{
	if (!s->unicode)
		return STIERR_INVALID_PARAM;
	if (buf)
		*buf = NULL;
	return E_FAIL;
}

static HRESULT WINAPI s_CreateDevice(sti* s, void* name, DWORD mode, void** dev, LPUNKNOWN outer)
{
	if (dev)
		*dev = NULL;
	return STIERR_INVALID_PARAM;
}

/* device values (measured: 98 SE's STI.DLL called as a black box under wine with Windows 98 reported, its registry
 * calls watched): a device name is a key under Services\Class (the name is appended as it is); the values live in
 * its DeviceData subkey, which GetDeviceValue and SetDeviceValue create (KEY_READ | KEY_WRITE) once the device key
 * opens. A name whose key does not open is ERROR_INVALID_NAME for GetDeviceValue and E_FAIL for the Unicode
 * object's SetDeviceValue; the ANSI object's SetDeviceValue is E_INVALIDARG without touching the registry. The
 * value name goes to RegQueryValueExA/RegSetValueExA (converted for the Unicode object) with the caller's type,
 * data and size, and their error is the answer (HRESULT_FROM_WIN32): a missing value ERROR_FILE_NOT_FOUND, a short
 * buffer ERROR_MORE_DATA with the size needed. MSCMS keeps device profile lists in the same place. */
#define CLASS_KEY "System\\CurrentControlSet\\Services\\Class\\"

static char* to_ansi_alloc(sti* s, const void* in)
{
	int n;
	char* a;
	if (!s->unicode)
		n = lstrlenA((const char*) in) + 1;
	else if (!(n = WideCharToMultiByte(CP_ACP, 0, (LPCWSTR) in, -1, NULL, 0, NULL, NULL)))
		return NULL;
	if (!(a = (char*) HeapAlloc(GetProcessHeap(), 0, n)))
		return NULL;
	if (!s->unicode)
		lstrcpyA(a, (const char*) in);
	else if (!WideCharToMultiByte(CP_ACP, 0, (LPCWSTR) in, -1, a, n, NULL, NULL))
	{
		HeapFree(GetProcessHeap(), 0, a);
		return NULL;
	}
	return a;
}

/* the device's DeviceData key: FALSE when the device key does not open; *hr set when DeviceData cannot be made */
static BOOL device_data(sti* s, const void* name, HKEY* k, HRESULT* hr)
{
	char *n, *path;
	HKEY d;
	LONG e;
	*hr = S_OK;
	*k = NULL;
	if (!name || !(n = to_ansi_alloc(s, name)))
		return FALSE;
	path = (char*) HeapAlloc(GetProcessHeap(), 0, sizeof(CLASS_KEY) + lstrlenA(n) + sizeof("\\DeviceData"));
	if (!path)
	{
		HeapFree(GetProcessHeap(), 0, n);
		return FALSE;
	}
	lstrcpyA(path, CLASS_KEY);
	lstrcatA(path, n);
	HeapFree(GetProcessHeap(), 0, n);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &d))
	{
		HeapFree(GetProcessHeap(), 0, path);
		return FALSE;
	}
	RegCloseKey(d);
	lstrcatA(path, "\\DeviceData");
	e = RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, k, NULL);
	HeapFree(GetProcessHeap(), 0, path);
	if (e)
	{
		*k = NULL;
		*hr = HRESULT_FROM_WIN32(e);
	}
	return TRUE;
}

static HRESULT WINAPI s_GetDeviceValue(sti* s, void* name, void* value, DWORD* type, BYTE* data, DWORD* cb)
{
	HKEY k;
	HRESULT hr;
	char* v = NULL;
	LONG e;
	if (!device_data(s, name, &k, &hr))
		return STIERR_INVALID_DEVICE_NAME;
	if (FAILED(hr))
		return hr;
	if (value && !(v = to_ansi_alloc(s, value)))
	{
		RegCloseKey(k);
		return E_OUTOFMEMORY;
	}
	/* a buffer without a size: the registry's answer under wine (ERROR_INVALID_PARAMETER), not handed to 95 */
	if (data && !cb)
		e = ERROR_INVALID_PARAMETER;
	else
		e = RegQueryValueExA(k, v, NULL, type, data, cb);
	RegCloseKey(k);
	if (v)
		HeapFree(GetProcessHeap(), 0, v);
	return e ? HRESULT_FROM_WIN32(e) : S_OK;
}

static HRESULT WINAPI s_SetDeviceValue(sti* s, void* name, void* value, DWORD type, BYTE* data, DWORD cb)
{
	HKEY k;
	HRESULT hr;
	char* v = NULL;
	LONG e;
	if (!s->unicode)
		return STIERR_INVALID_PARAM;
	if (!device_data(s, name, &k, &hr))
		return E_FAIL;
	if (FAILED(hr))
		return hr;
	if (value && !(v = to_ansi_alloc(s, value)))
	{
		RegCloseKey(k);
		return E_OUTOFMEMORY;
	}
	e = RegSetValueExA(k, v, 0, type, data, cb);
	RegCloseKey(k);
	if (v)
		HeapFree(GetProcessHeap(), 0, v);
	return e ? HRESULT_FROM_WIN32(e) : S_OK;
}

/* a program started by the Still Image monitor for an event asks this; no device ever starts one here (98 SE:
   E_FAIL, nothing written) */
static HRESULT WINAPI s_GetSTILaunchInformation(sti* s, void* name, DWORD* code, void* event)
{
	return E_FAIL;
}

static HRESULT reg_open(HKEY* k, BOOL create)
{
	LONG e = create ? RegCreateKeyExA(HKEY_LOCAL_MACHINE, reg_apps, 0, NULL, 0, KEY_ALL_ACCESS, NULL, k, NULL) :
		RegOpenKeyExA(HKEY_LOCAL_MACHINE, reg_apps, 0, KEY_ALL_ACCESS, k);
	return e ? HRESULT_FROM_WIN32(e) : S_OK;
}

static BOOL to_ansi(sti* s, const void* in, char* out, int size)
{
	if (!in)
		return FALSE;
	if (!s->unicode)
	{
		lstrcpynA(out, (const char*) in, size);
		return TRUE;
	}
	return WideCharToMultiByte(CP_ACP, 0, (LPCWSTR) in, -1, out, size, NULL, NULL) > 0;
}

static HRESULT WINAPI s_RegisterLaunchApplication(sti* s, void* app, void* cmd)
{
	char a[MAX_PATH], c[1024];
	HKEY k;
	HRESULT hr;
	LONG e;
	if (!to_ansi(s, app, a, sizeof(a)) || !to_ansi(s, cmd, c, sizeof(c) - sizeof(launch_args)) || !a[0])
		return STIERR_INVALID_PARAM;
	lstrcatA(c, launch_args);
	if (FAILED(hr = reg_open(&k, TRUE)))
		return hr;
	e = RegSetValueExA(k, a, 0, REG_SZ, (const BYTE*) c, lstrlenA(c) + 1);
	RegCloseKey(k);
	return e ? HRESULT_FROM_WIN32(e) : S_OK;
}

/* an application that is not registered is no error (98 SE: S_OK for a second call) */
static HRESULT WINAPI s_UnregisterLaunchApplication(sti* s, void* app)
{
	char a[MAX_PATH];
	HKEY k;
	HRESULT hr;
	LONG e;
	if (!to_ansi(s, app, a, sizeof(a)) || !a[0])
		return STIERR_INVALID_PARAM;
	if (FAILED(hr = reg_open(&k, FALSE)))
		return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? S_OK : hr;
	e = RegDeleteValueA(k, a);
	RegCloseKey(k);
	return e && e != ERROR_FILE_NOT_FOUND ? HRESULT_FROM_WIN32(e) : S_OK;
}

/* these go to the Still Image monitor, which Windows 95 does not have (98 SE without it running: RPC server
   unavailable) */
static HRESULT WINAPI s_EnableHwNotifications(sti* s, const void* name, BOOL state)
{
	return STI_E_NO_MONITOR;
}

static HRESULT WINAPI s_GetHwNotificationState(sti* s, const void* name, BOOL* state)
{
	return STI_E_NO_MONITOR;
}

/* no device bus to look at again (98 SE: S_OK for an unknown device too) */
static HRESULT WINAPI s_RefreshDeviceBus(sti* s, const void* name)
{
	return S_OK;
}

static HRESULT WINAPI s_LaunchApplicationForDevice(sti* s, void* name, void* app, void* notify)
{
	return STI_E_NO_MONITOR;
}

static HRESULT WINAPI s_SetupDeviceParameters(sti* s, void* info)
{
	return STIERR_INVALID_PARAM;
}

/* Windows 95 has no Still Image log; nothing is written */
static HRESULT WINAPI s_WriteToErrorLog(sti* s, DWORD type, const void* msg)
{
	return S_OK;
}

static const void* const sti_vtbl[] = {
	s_QueryInterface, s_AddRef, s_Release, s_Initialize, s_GetDeviceList, s_GetDeviceInfo, s_CreateDevice,
	s_GetDeviceValue, s_SetDeviceValue, s_GetSTILaunchInformation, s_RegisterLaunchApplication,
	s_UnregisterLaunchApplication, s_EnableHwNotifications, s_GetHwNotificationState, s_RefreshDeviceBus,
	s_LaunchApplicationForDevice, s_SetupDeviceParameters, s_WriteToErrorLog
};

/* the Unicode object's separate IUnknown: the same object and reference count */
#define UNK_OBJ(u) ((sti*) ((BYTE*) (u) - FIELD_OFFSET(sti, unk_vtbl)))
static HRESULT WINAPI u_QueryInterface(void* u, REFIID riid, void** ppv) { return s_QueryInterface(UNK_OBJ(u), riid, ppv); }
static ULONG WINAPI u_AddRef(void* u) { return s_AddRef(UNK_OBJ(u)); }
static ULONG WINAPI u_Release(void* u) { return s_Release(UNK_OBJ(u)); }
static const void* const unk_vtbl[] = { u_QueryInterface, u_AddRef, u_Release };

static sti* new_object(BOOL unicode)
{
	sti* s = (sti*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*s));
	if (!s)
		return NULL;
	s->vtbl = sti_vtbl;
	s->unk_vtbl = unk_vtbl;
	s->ref = 1;
	s->unicode = unicode;
	InterlockedIncrement(&objects);
	return s;
}

static HRESULT create(HINSTANCE hinst, DWORD ver, void** ppSti, LPUNKNOWN outer, BOOL unicode)
{
	sti* s;
	HRESULT hr;
	if (!ppSti || IsBadWritePtr(ppSti, sizeof(void*)))
		return STIERR_INVALID_PARAM;
	*ppSti = NULL;
	if (outer)
		return STIERR_INVALID_PARAM;   /* 98 SE: E_INVALIDARG, object NULL */
	if (!(s = new_object(unicode)))
		return E_OUTOFMEMORY;
	hr = s_Initialize(s, hinst, ver);
	if (FAILED(hr))
	{
		s_Release(s);
		return hr;
	}
	*ppSti = s;
	return S_OK;
}

/* StiCreateInstance without a suffix makes the Unicode object on 98 SE (measured: the W object's GetDeviceInfo,
   SetDeviceValue and separate IUnknown) */
X95 HRESULT WINAPI x95_StiCreateInstance(HINSTANCE hinst, DWORD dwVer, void** ppSti, LPUNKNOWN punkOuter)
{
	return create(hinst, dwVer, ppSti, punkOuter, TRUE);
}

X95 HRESULT WINAPI x95_StiCreateInstanceA(HINSTANCE hinst, DWORD dwVer, void** ppSti, LPUNKNOWN punkOuter)
{
	return create(hinst, dwVer, ppSti, punkOuter, FALSE);
}

X95 HRESULT WINAPI x95_StiCreateInstanceW(HINSTANCE hinst, DWORD dwVer, void** ppSti, LPUNKNOWN punkOuter)
{
	return create(hinst, dwVer, ppSti, punkOuter, TRUE);
}

/* the class factory of CLSID_Sti (an uninitialized object; the caller calls Initialize) */
static HRESULT WINAPI cf_QueryInterface(void* cf, REFIID riid, void** ppv)
{
	if (!ppv)
		return E_POINTER;
	if (IsEqualGUID(riid, &IID_IUnknown_) || IsEqualGUID(riid, &IID_IClassFactory_))
	{
		*ppv = cf;
		return S_OK;
	}
	*ppv = NULL;
	return E_NOINTERFACE;
}
static ULONG WINAPI cf_AddRef(void* cf) { return 2; }
static ULONG WINAPI cf_Release(void* cf) { return 1; }
static HRESULT WINAPI cf_CreateInstance(void* cf, LPUNKNOWN outer, REFIID riid, void** ppv)
{
	sti* s;
	HRESULT hr;
	BOOL unicode;
	if (!ppv)
		return E_POINTER;
	*ppv = NULL;
	if (outer)
		return CLASS_E_NOAGGREGATION;
	unicode = !IsEqualGUID(riid, &IID_IStillImageA_);
	if (!(s = new_object(unicode)))
		return E_OUTOFMEMORY;
	hr = s_QueryInterface(s, riid, ppv);
	s_Release(s);
	return hr;
}
static HRESULT WINAPI cf_LockServer(void* cf, BOOL lock)
{
	if (lock)
		InterlockedIncrement(&objects);
	else
		InterlockedDecrement(&objects);
	return S_OK;
}
static const void* const cf_vtbl[] = { cf_QueryInterface, cf_AddRef, cf_Release, cf_CreateInstance, cf_LockServer };
static const struct { const void* vtbl; } factory = { cf_vtbl };

X95 HRESULT WINAPI x95_DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv)
{
	if (!ppv)
		return E_POINTER;
	*ppv = NULL;
	if (!IsEqualGUID(rclsid, &CLSID_Sti_))
		return CLASS_E_CLASSNOTAVAILABLE;
	return cf_QueryInterface((void*) &factory, riid, ppv);
}

X95 HRESULT WINAPI x95_DllCanUnloadNow(void)
{
	return objects ? S_FALSE : S_OK;
}

/* nothing to register on Windows 95 */
X95 HRESULT WINAPI x95_DllRegisterServer(void)
{
	return E_NOTIMPL;
}

X95 HRESULT WINAPI x95_DllUnregisterServer(void)
{
	return E_NOTIMPL;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(hinst);
	return TRUE;
}
