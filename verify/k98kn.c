/*
 *  k98kn - which file a bare-name LoadLibrary gets for DLLs that KernelEx serves on Windows 95 (KnownDLLs95:
 *  CABINET, SHFOLDER, USP10, OLEACC) when the program's own folder or the current folder has a DLL of that name
 *  (GPL v2). Windows 98 SE searches the program's folder and the current folder before the system folder, so a
 *  copy there wins; k98knd.c builds the test copy (export Marker).
 *    copy K98KND.DLL as CABINET.DLL, SHFOLDER.DLL, USP10.DLL and OLEACC.DLL into a folder X;
 *    X\k98kn.exe (own folder)   Y\k98kn.exe started with current folder X   Y\k98kn.exe from elsewhere (none)
 *  Measured on 98 SE: own folder and current folder give X\<name>.DLL with Marker; otherwise the system's DLL.
 *  Windows 95 + KernelEx 95 gives the same (the third case: the KernelEx folder's DLL).
 *  Build: i686-w64-mingw32-gcc -O2 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98kn.exe k98kn.c
 */
#include <windows.h>
#include <stdio.h>
int main(void)
{
	static const char* names[] = { "CABINET.DLL", "SHFOLDER.DLL", "USP10.DLL", "OLEACC.DLL", "cabinet", "Shfolder.dll" };
	char path[MAX_PATH]; int i;
	for (i = 0 ; i < 6 ; i++)
	{
		HMODULE h = LoadLibraryA(names[i]);
		DWORD e = GetLastError();
		path[0] = 0;
		if (h) GetModuleFileNameA(h, path, MAX_PATH);
		printf("%-13s h=%s err=%lu marker=%s file=%s\n", names[i], h ? "ok" : "NULL", h ? 0 : e,
			h && GetProcAddress(h, "Marker") ? "yes" : "no", path);
		if (h) FreeLibrary(h);
	}
	return 0;
}
