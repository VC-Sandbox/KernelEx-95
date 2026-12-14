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

#define K98RNOT_IMPL k95_RegNotifyChangeKeyValue
#include "../verify/k98rnot.c"
