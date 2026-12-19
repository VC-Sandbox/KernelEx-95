/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  DESK.CPL exports Windows 98 SE added (see k95.h; inventory item DESKCPL). Windows 95's DESK.CPL (4.00.950)
 *  exports only CPlApplet and InstallScreenSaver; 98 SE's (4.72) also InstallScreenSaverA/W, DeskSetCurrentScheme
 *  (A/W), DisplayClassInstaller, DoAdvancedProperties, InstallGraphicsDriver and the COM entries. A program (or
 *  RUNDLL32, which KernelEx runs) that looks up the 98 names in DESK.CPL gets these on 95. Facts from 98 SE's
 *  DESK.CPL: export names, the code bytes of InstallScreenSaverW, and its answers to calls with zero arguments
 *  (made as a black box under wine, wine reporting Windows 98: argument counts, return value, last error).
 *    - InstallScreenSaverA is the same function as InstallScreenSaver on 98 (one address): here 95's own
 *      InstallScreenSaver (SYSTEM.INI SCRNSAVE.EXE, Display Properties on the Screen Saver page);
 *    - InstallScreenSaverW only sets ERROR_CALL_NOT_IMPLEMENTED on 98 (push 78h / call [SetLastError] / ret 10h):
 *      the same here;
 *    - DisplayClassInstaller answers ERROR_DI_DO_DEFAULT (98 with zero arguments; Windows 95's device installer
 *      does the default work), DoAdvancedProperties 0 (98 with zero arguments; here for every call - Windows 95's
 *      Display Properties have no Advanced page of 98's), DllInitialize TRUE;
 *    - DeskSetCurrentScheme/A/W (apply a colour scheme from HKCU\Control Panel\Appearance\Schemes): measured on
 *      Windows 98 SE itself (verify/k98desk.c), a NULL name gives FALSE with the last error left alone for the ANSI
 *      forms and ERROR_INVALID_PARAMETER for W, an unknown scheme name FALSE with the last error left alone. The
 *      same here; a scheme that exists is not applied (FALSE, ERROR_CALL_NOT_IMPLEMENTED - not done on 95);
 *    - DllCanUnloadNow answers S_OK, last error left alone (98 SE, measured);
 *    - DllGetClassObject (3 arguments), DllRegisterServer, DllUnregisterServer (none) and InstallGraphicsDriver
 *      (3 arguments) - argument counts from the "ret N" of 98 SE's exports. Windows 95's DESK.CPL has no COM
 *      classes and no registration data: DllGetClassObject gives CLASS_E_CLASSNOTAVAILABLE (and a NULL object),
 *      Dll(Un)RegisterServer S_OK as there is nothing to register (as KernelEx's DllInstall for SHELL32/COMCTL32);
 *      InstallGraphicsDriver (98's device installer installs a display driver; 98's faults with zero arguments)
 *      fails: FALSE, ERROR_CALL_NOT_IMPLEMENTED. Reasoned, not measured.
 */

#include "k95.h"

typedef void (WINAPI* INSTALLSCREENSAVER)(HWND, HINSTANCE, LPSTR, int);

K95API("DESK.CPL", void, InstallScreenSaverA, 16, (HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show))
{
	HMODULE desk = GetModuleHandleA("DESK.CPL");
	INSTALLSCREENSAVER f = desk ? (INSTALLSCREENSAVER) GetProcAddress(desk, "InstallScreenSaver") : NULL;
	if (f)
		f(hwnd, hinst, cmd, show);
	else
		SetLastError(ERROR_PROC_NOT_FOUND);
}

K95API("DESK.CPL", void, InstallScreenSaverW, 16, (HWND hwnd, HINSTANCE hinst, LPWSTR cmd, int show))
{
	SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
}

/* does HKCU\Control Panel\Appearance\Schemes have a value of this name */
static BOOL scheme_exists(LPCSTR name)
{
	HKEY k;
	LONG r;
	if (RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Appearance\\Schemes", 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
		return FALSE;
	r = RegQueryValueExA(k, name, NULL, NULL, NULL, NULL);
	RegCloseKey(k);
	return r == ERROR_SUCCESS;
}

static BOOL set_scheme(LPCSTR name)
{
	DWORD err = GetLastError();
	if (name && scheme_exists(name))
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
	else
		SetLastError(err);        /* NULL or unknown: FALSE, last error kept (98 SE) */
	return FALSE;
}

K95API("DESK.CPL", BOOL, DeskSetCurrentScheme, 4, (LPCSTR name))
{
	return set_scheme(name);
}

K95API("DESK.CPL", BOOL, DeskSetCurrentSchemeA, 4, (LPCSTR name))
{
	return set_scheme(name);
}

K95API("DESK.CPL", BOOL, DeskSetCurrentSchemeW, 4, (LPCWSTR name))
{
	char a[MAX_PATH];
	DWORD err = GetLastError();
	if (!name)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!WideCharToMultiByte(CP_ACP, 0, name, -1, a, sizeof(a), NULL, NULL))
	{
		SetLastError(err);
		return FALSE;
	}
	SetLastError(err);
	return set_scheme(a);
}

K95API("DESK.CPL", DWORD, DisplayClassInstaller, 12, (UINT function, HANDLE set, void* data))
{
	return 0xE000020E;   /* ERROR_DI_DO_DEFAULT */
}

K95API("DESK.CPL", DWORD, DoAdvancedProperties, 16, (HWND hwnd, DWORD a, DWORD b, DWORD c))
{
	return 0;
}

K95API("DESK.CPL", BOOL, DllInitialize, 12, (HINSTANCE inst, DWORD reason, LPVOID reserved))
{
	return TRUE;
}

K95APIX("DESK.CPL", HRESULT, DllCanUnloadNow, desk_DllCanUnloadNow, 0, (void))
{
	return S_OK;
}

K95APIX("DESK.CPL", HRESULT, DllGetClassObject, desk_DllGetClassObject, 12, (REFCLSID clsid, REFIID iid, LPVOID* ppv))
{
	if (ppv)
		*ppv = NULL;
	return CLASS_E_CLASSNOTAVAILABLE;
}

K95APIX("DESK.CPL", HRESULT, DllRegisterServer, desk_DllRegisterServer, 0, (void))
{
	return S_OK;
}

K95APIX("DESK.CPL", HRESULT, DllUnregisterServer, desk_DllUnregisterServer, 0, (void))
{
	return S_OK;
}

K95API("DESK.CPL", BOOL, InstallGraphicsDriver, 12, (HWND hwnd, DWORD a, DWORD b))
{
	SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
	return FALSE;
}
