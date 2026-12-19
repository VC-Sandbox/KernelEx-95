/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  K32NOARGS: four internal KERNEL32 exports of Windows 98 that Windows 95 lacks. tools/k95gen.py left them out
 *  because no import library gives their argument count, so a module importing one did not load on 95 (98's NTDLL
 *  imports K32_NtCreateFile; 98's MPRSERV imports the other three). The argument counts are those of Windows 98 SE's
 *  exports (their "ret N"): K32_NtCreateFile 11 (as NtCreateFile), RegisterSysMsgHandler 5, SignalSysMsgHandlers 4,
 *  ResetNLSUserInfoCache none.
 *  What they answer here is reasoned, not measured (verify/k98k32i.c prints 98's answers to decide):
 *  - K32_NtCreateFile: Windows 98 passes the call to NTKERN.VXD, which Windows 95 does not have:
 *    STATUS_NOT_IMPLEMENTED, as kexbases' NTDLL NtCreateFile on 95 (k95_ntdll.c); *FileHandle is not written;
 *  - RegisterSysMsgHandler, SignalSysMsgHandlers: Windows 95 has no system message handler list: FALSE with
 *    ERROR_CALL_NOT_IMPLEMENTED;
 *  - ResetNLSUserInfoCache: Windows 95's locale functions keep no user-info cache to reset: 0, last error kept.
 */
#include "k95.h"

#define K95_STATUS_NOT_IMPLEMENTED ((LONG) 0xC0000002)

K95API("KERNEL32", LONG, K32_NtCreateFile, 44, (PHANDLE FileHandle, ULONG DesiredAccess, PVOID ObjectAttributes,
		PVOID IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes, ULONG ShareAccess,
		ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength))
{
	return K95_STATUS_NOT_IMPLEMENTED;
}

K95API("KERNEL32", BOOL, RegisterSysMsgHandler, 20, (DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5))
{
	SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
	return FALSE;
}

K95API("KERNEL32", BOOL, SignalSysMsgHandlers, 16, (DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
	return FALSE;
}

K95API("KERNEL32", DWORD, ResetNLSUserInfoCache, 0, (void))
{
	return 0;
}
