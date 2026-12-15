/*
 *  k95rntest - build-machine test of KernelEx-95's RegNotifyChangeKeyValue (apilibs/kexbases/k95/k95_regnotify.c)
 *  (GPL v2). The probe verify/k98rnot.c is built around KernelEx-95's function instead of ADVAPI32's and run under
 *  wine: its log then shows what the watcher answers, case by case, for comparison with the same probe on
 *  Windows 98 SE (Microsoft's code) and wine's own RegNotifyChangeKeyValue (NT behaviour).
 *    L=/path/to/llvm-mingw/bin
 *    $L/i686-w64-mingw32-clang++ -x c++ -O1 -march=i486 -mno-sse -Itools/k95test -Iapilibs/kexbases/k95 \
 *        -o k95rntest.exe tools/k95rntest.c && wine k95rntest.exe      (log k98rnot.log beside the EXE)
 *    $L/i686-w64-mingw32-gcc -O1 -o k98rnot.exe verify/k98rnot.c && wine k98rnot.exe        (wine's own)
 */
#include <windows.h>

static void* slots[8];
static int nslots;
extern "C" int kexPsAllocIndex(void) { return nslots < 8 ? nslots++ : -1; }
extern "C" void* kexPsGetValue(int index) { return slots[index]; }
extern "C" int kexPsSetValue(int index, void* value) { slots[index] = value; return 1; }

#include "../apilibs/kexbases/k95/k95_regnotify.c"

/* the probe's own registry calls go where a program's go on Windows 95: RegSetValueExA through kexbases'
 * RegSetValueExA_fix (which reports the write), RegSetValueA and RegCloseKey to the K95API overrides */
static LONG WINAPI rn_setvalueex(HKEY k, LPCSTR name, DWORD res, DWORD type, const BYTE* data, DWORD size)
{
	LONG r = RegSetValueExA(k, name, res, type, data, size);
	if (r == ERROR_SUCCESS)
		k95_rn_written(k, FALSE);
	return r;
}
#define RegSetValueExA rn_setvalueex
#define RegSetValueA k95_RegSetValueA
#define RegCloseKey k95_RegCloseKey

#define K98RNOT_IMPL k95_RegNotifyChangeKeyValue
#include "../verify/k98rnot.c"
