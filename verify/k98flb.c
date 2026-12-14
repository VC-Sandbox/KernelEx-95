/*
 *  k98flb - test DLL of verify/k98fl.c (GPL v2): logs its DLL_PROCESS_ATTACH/DETACH to C:\K98FL.LOG.
 *  Build: i686-w64-mingw32-gcc -O2 -march=i486 -mno-sse -shared -o k98flb.dll k98flb.c -Wl,--out-implib,libk98flb.a
 *         -Wl,--subsystem,windows:4.0
 */
#include <windows.h>
#include <stdio.h>
__declspec(dllexport) int k98flb_fn(void) { return 7; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p)
{
	if (r == DLL_PROCESS_ATTACH || r == DLL_PROCESS_DETACH) {
		FILE* f = fopen("C:\\K98FL.LOG", "a");
		fprintf(f, "B %s\n", r == DLL_PROCESS_ATTACH ? "attach" : "detach");
		fclose(f);
	}
	return TRUE;
}
