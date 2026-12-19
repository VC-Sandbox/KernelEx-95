/*
 *  gradcaptest.c: build-machine check of the gradient title bars of Windows 95 (apilibs/kexbases/k95/k95_gradcap.c)
 *  under Wine: verify/k98grad.c is compiled against k95_gradcap.c (DrawCaption and FlashWindow are KernelEx's, the
 *  thread gets KernelEx's caption hook first) while Wine's own gradient is switched off, so Wine paints solid
 *  captions as 95 does and the log shows what KernelEx paints over them. Wine's caption layout is not 95's: this
 *  checks the mechanism (hook, colour matching, buttons left out, DrawCaption composition), not 98's pixels.
 *    mkdir DIR && touch DIR/kexcoresdk.h
 *    i686-w64-mingw32-g++ -static -O1 -fpermissive -w -mconsole -IDIR -o DIR/gradcaptest.exe tools/gradcaptest.c -lgdi32
 *    (in DIR) xvfb-run -a -s "-screen 0 1024x768x24 -extension GLX" wine explorer /desktop=t,1024x768 gradcaptest.exe grad.log
 *    (a virtual desktop: without one Wine reads black back from the screen)
 */
#include <windows.h>
#include <stdio.h>

#define __K95_H
#define K95API(dll, ret, name, N, params) extern "C" ret WINAPI k95_##name params
static inline BOOL k95_is_win95(void) { return TRUE; }
typedef struct { CRITICAL_SECTION cs; DWORD gc_tls_hook, gc_tls_gen; BOOL gc_loaded; LONG gc_prm[8]; } k95_proc;
static k95_proc g_proc;
static LONG g_init;
static k95_proc* k95_get_proc(void)
{
	if (!g_init)
	{
		InitializeCriticalSection(&g_proc.cs);
		g_init = 1;
	}
	return &g_proc;
}
static k95_proc* k95_peek_proc(void) { return k95_get_proc(); }
/* SPI_GETGRADIENTCAPTIONS as KernelEx answers it on 95: on (Wine's own is switched off below) */
extern "C" BOOL k95_spi(UINT a, UINT u, PVOID pv, UINT f, BOOL* ret)
{
	if (pv)
		*(DWORD*) pv = 1;
	*ret = TRUE;
	return TRUE;
}
extern "C" DWORD WINAPI k95_GetSysColor(int i) __asm__("_k95_GetSysColor@4");
extern "C" DWORD WINAPI k95_GetSysColor(int i) { return GetSysColor(i); }

#include "../apilibs/kexbases/k95/k95_gradcap.c"

#define DrawCaption k95_DrawCaption
#define FlashWindow k95_FlashWindow
#define main probe_main
#include "../verify/k98grad.c"
#undef main

int main(int argc, char** argv)
{
	if (argc > 1)
		freopen(argv[1], "w", stdout);   /* under a Wine virtual desktop stdout does not reach the shell */
	SystemParametersInfoA(0x1009 /* SPI_SETGRADIENTCAPTIONS */, 0, (PVOID) FALSE, 0);
	k95_get_proc()->gc_loaded = TRUE;   /* every shape, for the check */
	{
		static const LONG prm[P_COUNT] = { 1, 15, -1, -1, -3, 5, 0 };
		memcpy(g_proc.gc_prm, prm, sizeof(prm));
	}
	k95_gradcap_thread();
	printf("[test] hook %s\n", TlsGetValue(g_proc.gc_tls_hook - 1) ? "installed" : "MISSING");
	probe_main();
	SystemParametersInfoA(0x1009, 0, (PVOID) TRUE, 0);
	fflush(stdout);
	ExitProcess(0);   /* ends the virtual desktop's wait too */
	return 0;
}
