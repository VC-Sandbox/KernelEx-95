/*
 *  mwmotest.c: build-machine check of common/k95mwmo.h (MsgWaitForMultipleObjectsEx for Windows 95: MWMO_ALERTABLE
 *  in slices, MWMO_INPUTAVAILABLE), run under Wine: verify/k98mwmo.c is compiled with its MsgWaitForMultipleObjectsEx
 *  replaced by the Windows 95 code, which calls Wine's MsgWaitForMultipleObjects (not alertable, as 95's). Its log
 *  must equal the plain k98mwmo.exe's log under Wine (Wine's own MsgWaitForMultipleObjectsEx, NT behaviour), except
 *  the lines where 98 SE differs from NT and the 95 code follows 98 (a queued APC before a signalled event; flags 8 and
 *  0x80000000: WAIT_FAILED) - compare those with 98 SE's log instead.
 *    i686-w64-mingw32-gcc -O1 -o mwmotest.exe tools/mwmotest.c
 *    i686-w64-mingw32-gcc -O1 -o k98mwmo.exe verify/k98mwmo.c
 *    (each EXE in its own folder) wine k98mwmo.exe; wine mwmotest.exe; diff the two k98mwmo.log
 */
#include <windows.h>
#include "../common/k95mwmo.h"

static DWORD WINAPI k95_mwmo(DWORD n, const HANDLE* h, DWORD ms, DWORD mask, DWORD flags)
{
	return k95_msgwait_ex(n, h, ms, mask, flags);
}

static FARPROC WINAPI t_GetProcAddress(HMODULE m, LPCSTR name)
{
	if (!lstrcmpA(name, "MsgWaitForMultipleObjectsEx"))
		return (FARPROC) k95_mwmo;
	return GetProcAddress(m, name);
}
#define GetProcAddress t_GetProcAddress
#include "../verify/k98mwmo.c"
