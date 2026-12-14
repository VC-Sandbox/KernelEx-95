/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  STREAMCI.DLL for Windows 95 (Windows 98 SE has it: the installer of WDM kernel streaming devices).
 *  DirectX 9.0c's setup schedules "rundll32 streamci,StreamingDeviceSetup ..." in RunOnce for its kernel streaming
 *  software devices (clock, quality manager, stream server, BDA and VBI codecs). Those are WDM drivers, and Windows
 *  95 has no WDM: there is nothing to set up, so the setup entries return without doing anything. Without this DLL
 *  Windows 95 shows "Error loading streamci" once for each entry at the first start after the DirectX setup.
 *  StreamingDeviceClassInstaller lets the device installer do its default work.
 */
#include "../aux95.h"
#include <setupapi.h>

X95 void WINAPI x95_StreamingDeviceSetupA(HWND hwnd, HINSTANCE inst, LPSTR cmdline, int show)
{
}

X95 void WINAPI x95_StreamingDeviceSetup(HWND hwnd, HINSTANCE inst, LPSTR cmdline, int show)
{
}

X95 void WINAPI x95_StreamingDeviceSetupW(HWND hwnd, HINSTANCE inst, LPWSTR cmdline, int show)
{
}

X95 DWORD WINAPI x95_StreamingDeviceClassInstaller(DI_FUNCTION function, HDEVINFO set, PSP_DEVINFO_DATA data)
{
	return ERROR_DI_DO_DEFAULT;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(inst);
	return TRUE;
}
