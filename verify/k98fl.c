/*
 *  k98fl - DLL unload order (GPL v2): loads k98fla.dll (which imports k98flb.dll) and frees it, twice: once with
 *  FreeLibrary, once with FreeLibraryAndExitThread in a thread. k98fla's DLL_PROCESS_DETACH frees a reference to
 *  k98flb it took in its attach. Windows 98 SE detaches B after A's detach has finished (B still holds A's import
 *  reference); Windows 95 dropped that reference first, so B detached inside A's detach - MDAC 2.8's MSADO15.DLL
 *  called its already detached MSDART.DLL so. Log: C:\K98FL.LOG (the DLLs append to it). Put the three files in one
 *  folder and run k98fl from there.
 *  Build: i686-w64-mingw32-gcc -O2 -march=i486 -mno-sse -o k98fl.exe k98fl.c -Wl,--subsystem,console:4.0
 */
#include <windows.h>
#include <stdio.h>
static void say(const char* s) { FILE* f = fopen("C:\\K98FL.LOG", "a"); fprintf(f, "%s\n", s); fclose(f); }
static DWORD WINAPI thr(LPVOID p) { FreeLibraryAndExitThread((HMODULE) p, 0); return 0; }
int main(void)
{
	HMODULE a; HANDLE t; DWORD id;
	DeleteFileA("C:\\K98FL.LOG");
	say("-- LoadLibrary(k98fla.dll)"); a = LoadLibraryA("k98fla.dll");
	say(a ? "-- FreeLibrary(k98fla.dll)" : "-- load failed"); if (a) FreeLibrary(a);
	say("-- after FreeLibrary");
	say("-- LoadLibrary(k98fla.dll)"); a = LoadLibraryA("k98fla.dll");
	say("-- FreeLibraryAndExitThread(k98fla.dll) in a thread"); t = CreateThread(NULL, 0, thr, a, 0, &id);
	WaitForSingleObject(t, 10000); CloseHandle(t);
	say("-- after the thread");
	return 0;
}
