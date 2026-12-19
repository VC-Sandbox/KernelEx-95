/*
 *  k95stubtest - build-machine test of KernelEx-95's replacements for Windows 95's stubs (GPL v2): the probe
 *  verify/k98stub.c built around KernelEx-95's functions (apilibs/kexbases/k95/k95_stubs98.c, k95_shell32.c,
 *  k95_menubar.c, k95_alignrects.c) instead of the system's, run under wine. Functions that need Windows 9x itself (DefineDosDeviceA:
 *  VWIN32's Int 21h; SetMagicColors: QT_Thunk into GDI.EXE) and the ones KernelEx-95 leaves as stubs come from wine
 *  or print "missing" (SHInvokePrinterCommandA too: it calls SHELL32 4.00's PrintersGetCommand_RunDLL, which wine
 *  has only as an aborting stub). Checks that the code runs and answers sensibly; the reference is the probe's log on 98 SE.
 *    L=/path/to/llvm-mingw/bin
 *    $L/i686-w64-mingw32-clang++ -x c++ -O1 -march=i486 -mno-sse -Itools/k95test -Iapilibs/kexbases/k95 -Icommon \
 *        -o k95stubtest.exe tools/k95stubtest.c -lgdi32 -luser32 -lcomctl32 -lversion && wine k95stubtest.exe
 *  (log k98stub.log beside the EXE)
 */
#define K32ORD_IMPLIB             /* KERNEL32's ordinal-only functions as empty local stand-ins (never called here) */
#include <windows.h>
#include "k32ord.h"

#include "../apilibs/kexbases/k95/k95_stubs98.c"
#include "../apilibs/kexbases/k95/k95_shell32.c"
#include "../apilibs/kexbases/k95/k95_menubar.c"
#include "../apilibs/kexbases/k95/k95_alignrects.c"

static FARPROC k95_lookup(const char* dll, const char* name)
{
	static const struct { const char* name; FARPROC f; } t[] = {
		{ "VirtualUnlock", (FARPROC) k95_VirtualUnlock },
		{ "SetMessageWaitingIndicator", (FARPROC) k95_SetMessageWaitingIndicator },
		{ "ColorCorrectPalette", (FARPROC) k95_ColorCorrectPalette },
		{ "DrawMenuBarTemp", (FARPROC) k95_DrawMenuBarTemp },
		{ "AlignRects", (FARPROC) k95_AlignRects },
		{ "LoadAlterBitmap", (FARPROC) k95_LoadAlterBitmap },
		{ "WantArrows", (FARPROC) k95_WantArrows }, { "dwLBSubclass", (FARPROC) k95_dwLBSubclass },
		{ "dwOKSubclass", (FARPROC) k95_dwOKSubclass },
		{ "DllInstall", (FARPROC) k95_DllInstall },
		{ "Control_RunDLLA", (FARPROC) k95_Control_RunDLLA }, { "Control_RunDLLW", (FARPROC) k95_Control_RunDLLW },
		{ "Control_FillCache_RunDLLA", (FARPROC) k95_Control_FillCache_RunDLLA },
		{ "Control_FillCache_RunDLLW", (FARPROC) k95_Control_FillCache_RunDLLW },
		{ "OpenAs_RunDLLA", (FARPROC) k95_OpenAs_RunDLLA }, { "OpenAs_RunDLLW", (FARPROC) k95_OpenAs_RunDLLW },
		{ "PrintersGetCommand_RunDLLA", (FARPROC) k95_PrintersGetCommand_RunDLLA },
		{ "PrintersGetCommand_RunDLLW", (FARPROC) k95_PrintersGetCommand_RunDLLW },
		{ "SHHelpShortcuts_RunDLLA", (FARPROC) k95_SHHelpShortcuts_RunDLLA },
		{ "SHHelpShortcuts_RunDLLW", (FARPROC) k95_SHHelpShortcuts_RunDLLW },
		{ "DuplicateIcon", (FARPROC) k95_DuplicateIcon },
		{ "ExtractAssociatedIconW", (FARPROC) k95_ExtractAssociatedIconW },
		{ "ExtractAssociatedIconExA", (FARPROC) k95_ExtractAssociatedIconExA },
		{ "ExtractVersionResource16W", (FARPROC) k95_ExtractVersionResource16W },
		{ "FreeIconList", (FARPROC) k95_FreeIconList },
		{ "InternalExtractIconListA", (FARPROC) k95_InternalExtractIconListA },
		{ "InternalExtractIconListW", (FARPROC) k95_InternalExtractIconListW },
		{ "RealShellExecuteA", (FARPROC) k95_RealShellExecuteA }, { "RealShellExecuteW", (FARPROC) k95_RealShellExecuteW },
		{ "RealShellExecuteExA", (FARPROC) k95_RealShellExecuteExA }, { "RealShellExecuteExW", (FARPROC) k95_RealShellExecuteExW },
	};
	static const char* system[] = { "VirtualLock", "ExtractAssociatedIconA", NULL };
	unsigned i;
	for (i = 0 ; i < sizeof(t) / sizeof(t[0]) ; i++)
		if (!lstrcmpA(t[i].name, name))
			return t[i].f;
	for (i = 0 ; system[i] ; i++)
		if (!lstrcmpA(system[i], name))
			return GetProcAddress(LoadLibraryA(dll), name);
	return NULL;
}

#define K98STUB_IMPL k95_lookup
#define main probe_main
#include "../verify/k98stub.c"
#undef main

int main(int argc, char** argv)
{
	return probe_main(argc, argv);
}
