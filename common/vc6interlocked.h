/*
 *  vc6interlocked.h - clang port: InterlockedIncrement/InterlockedDecrement imported from KERNEL32, as the VC6
 *  build of sheet.dll did. mingw-w64's headers map them to compiler intrinsics (inline lock xadd, no import).
 *  Windows 9x KERNEL32's versions return only the sign of the result, so a COM AddRef/Release built with the
 *  intrinsics would return other values than the 4.5.2 release.
 *  Force-included (-include) after msvc_quirks.h; the original sources are unchanged.
 *
 *  This file is part of KernelEx source code, licensed under the GNU General Public License version 2.
 */
#ifndef __VC6INTERLOCKED_H
#define __VC6INTERLOCKED_H

#include <windows.h>
#undef InterlockedIncrement
#undef InterlockedDecrement
#ifdef __cplusplus
extern "C" {
#endif
__declspec(dllimport) LONG WINAPI InterlockedIncrement(LONG volatile *);
__declspec(dllimport) LONG WINAPI InterlockedDecrement(LONG volatile *);
#ifdef __cplusplus
}
#endif

#endif
