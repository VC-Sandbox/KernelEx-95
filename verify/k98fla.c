/*
 *  k98fla - test DLL of verify/k98fl.c (GPL v2): imports k98flb.dll; in DLL_PROCESS_ATTACH it takes one more reference
 *  to k98flb (LoadLibrary), in DLL_PROCESS_DETACH it gives it back (FreeLibrary) and logs before and after.
 *  Build: i686-w64-mingw32-gcc -O2 -march=i486 -mno-sse -shared -o k98fla.dll k98fla.c -L. -lk98flb
 *         -Wl,--subsystem,windows:4.0
 */
#include <windows.h>
#include <stdio.h>
__declspec(dllimport) int k98flb_fn(void);
__declspec(dllexport) int k98fla_fn(void) { return k98flb_fn(); }
static HMODULE extra;
static void say(const char* s) { FILE* f = fopen("C:\\K98FL.LOG", "a"); fprintf(f, "%s\n", s); fclose(f); }
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p)
{
	if (r == DLL_PROCESS_ATTACH) { extra = LoadLibraryA("k98flb.dll"); say(extra ? "A attach (one more reference to B)" : "A attach (no extra reference)"); }
	if (r == DLL_PROCESS_DETACH) { say("A detach: FreeLibrary(B)"); FreeLibrary(extra); say("A detach: after FreeLibrary(B)"); }
	return TRUE;
}
