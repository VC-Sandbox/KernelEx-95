/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  STI.DLL for Windows 95 (Windows 98 SE has it, the Still Image architecture for scanners and cameras).
 *  Windows 95 has no Still Image service or drivers, so StiCreateInstance(A/W) give no object and report
 *  STIERR_UNSUPPORTED, and the DLL offers no COM classes. Programs that only import it can load (Picasa 3's setup
 *  plug-in imports StiCreateInstanceW to register itself for camera events and skips that when it fails).
 */
#include "../aux95.h"
#include <objbase.h>

#define STIERR_UNSUPPORTED ((HRESULT) 0x80070032)   /* HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED) */

static HRESULT no_sti(void** ppSti)
{
	if (ppSti && !IsBadWritePtr(ppSti, sizeof(void*)))
		*ppSti = NULL;
	return STIERR_UNSUPPORTED;
}

X95 HRESULT WINAPI x95_StiCreateInstance(HINSTANCE hinst, DWORD dwVer, void** ppSti, LPUNKNOWN punkOuter)
{
	return no_sti(ppSti);
}

X95 HRESULT WINAPI x95_StiCreateInstanceA(HINSTANCE hinst, DWORD dwVer, void** ppSti, LPUNKNOWN punkOuter)
{
	return no_sti(ppSti);
}

X95 HRESULT WINAPI x95_StiCreateInstanceW(HINSTANCE hinst, DWORD dwVer, void** ppSti, LPUNKNOWN punkOuter)
{
	return no_sti(ppSti);
}

X95 HRESULT WINAPI x95_DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv)
{
	if (ppv)
		*ppv = NULL;
	return CLASS_E_CLASSNOTAVAILABLE;
}

X95 HRESULT WINAPI x95_DllCanUnloadNow(void)
{
	return S_OK;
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
