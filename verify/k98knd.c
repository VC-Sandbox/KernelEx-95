/*
 *  k98knd - test DLL for k98kn (GPL v2): exports Marker, which no system CABINET/SHFOLDER/USP10/OLEACC has.
 *  Build: i686-w64-mingw32-gcc -O2 -march=i586 -mno-sse -shared -Wl,--kill-at,--subsystem,windows:4.0
 *         -o K98KND.DLL k98knd.c
 */
#include <windows.h>
__declspec(dllexport) DWORD WINAPI Marker(void) { return 0x1234; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p) { return TRUE; }
