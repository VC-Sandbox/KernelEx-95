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
 *    - DeskSetCurrentScheme/A/W (apply a colour scheme from HKCU\Control Panel\Appearance\Schemes) are not
 *      implemented: FALSE and ERROR_CALL_NOT_IMPLEMENTED, except a NULL name, which gives FALSE with 98's last
 *      error (6 for the ANSI forms, 87 for W).
 *  Left out (a program that looks them up does not find them, as on 95): DllCanUnloadNow, DllGetClassObject,
 *  DllRegisterServer, DllUnregisterServer (Windows 95's DESK.CPL has no COM classes or registration data) and
 *  InstallGraphicsDriver (its argument count could not be measured: 98's faults on zero arguments).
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

K95API("DESK.CPL", BOOL, DeskSetCurrentScheme, 4, (LPCSTR name))
{
	SetLastError(name ? ERROR_CALL_NOT_IMPLEMENTED : ERROR_INVALID_HANDLE);
	return FALSE;
}

K95API("DESK.CPL", BOOL, DeskSetCurrentSchemeA, 4, (LPCSTR name))
{
	SetLastError(name ? ERROR_CALL_NOT_IMPLEMENTED : ERROR_INVALID_HANDLE);
	return FALSE;
}

K95API("DESK.CPL", BOOL, DeskSetCurrentSchemeW, 4, (LPCWSTR name))
{
	SetLastError(name ? ERROR_CALL_NOT_IMPLEMENTED : ERROR_INVALID_PARAMETER);
	return FALSE;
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
