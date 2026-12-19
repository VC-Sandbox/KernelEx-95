/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  K32NOARGS: four internal KERNEL32 exports of Windows 98 that Windows 95 lacks. tools/k95gen.py left them out
 *  because no import library gives their argument count, so a module importing one did not load on 95 (98's NTDLL
 *  imports K32_NtCreateFile; 98's MPRSERV imports the other three). The argument counts are those of Windows 98 SE's
 *  exports (their "ret N"): K32_NtCreateFile 11 (as NtCreateFile), RegisterSysMsgHandler 5, SignalSysMsgHandlers 4,
 *  ResetNLSUserInfoCache none.
 *  What they answer is Windows 98 SE's measured answer (verify/k98k32i.c, parity run 1) where Windows 95 can give it:
 *  - K32_NtCreateFile: 98 passes the call to NTKERN.VXD, which Windows 95 does not have, so nothing can be opened
 *    here. 98 answers a name that does not exist with STATUS_OBJECT_PATH_NOT_FOUND and no name (ObjectName NULL)
 *    with STATUS_OBJECT_PATH_SYNTAX_BAD, writing neither *FileHandle, the IO_STATUS_BLOCK nor the last error; 95
 *    gives these two answers for every call (a name 98 could open fails here too - there is no NTKERN handle on 95);
 *  - RegisterSysMsgHandler: 98 fails flags above the low two bits with ERROR_INVALID_PARAMETER and an all-zero call
 *    with ERROR_INVALID_HANDLE; Windows 95 has no system message handler list, so every other call fails with
 *    ERROR_INVALID_HANDLE as well (no handler can be registered);
 *  - SignalSysMsgHandlers: 98 fails flags above the low three bits with -1 and ERROR_INVALID_PARAMETER, and answers
 *    a message no handler takes with 0 and last error 0; with no handler list on 95 that is every other call;
 *  - ResetNLSUserInfoCache: 98 returns 1 and leaves the last error; 95 keeps no such cache, so there is nothing to
 *    reset and the answer is the same.
 */
#include "k95.h"

#define K95_STATUS_OBJECT_PATH_NOT_FOUND  ((LONG) 0xC000003A)
#define K95_STATUS_OBJECT_PATH_SYNTAX_BAD ((LONG) 0xC000003B)

/* OBJECT_ATTRIBUTES: Length, RootDirectory, ObjectName, ... */
typedef struct { ULONG Length; HANDLE RootDirectory; PVOID ObjectName; } k95_objattr_head;

/* also NTDLL's NtCreateFile on 95 (k95_ntdll.c): 98 measured the same answers for both */
extern "C" LONG k95_ntcreatefile_answer(PVOID ObjectAttributes)
{
	const k95_objattr_head* oa = (const k95_objattr_head*) ObjectAttributes;
	if (!oa || IsBadReadPtr(oa, sizeof(*oa)) || !oa->ObjectName)
		return K95_STATUS_OBJECT_PATH_SYNTAX_BAD;
	return K95_STATUS_OBJECT_PATH_NOT_FOUND;
}

K95API("KERNEL32", LONG, K32_NtCreateFile, 44, (PHANDLE FileHandle, ULONG DesiredAccess, PVOID ObjectAttributes,
		PVOID IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes, ULONG ShareAccess,
		ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength))
{
	return k95_ntcreatefile_answer(ObjectAttributes);
}

K95API("KERNEL32", BOOL, RegisterSysMsgHandler, 20, (DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5))
{
	SetLastError((a5 & ~3) ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE);
	return FALSE;
}

K95API("KERNEL32", BOOL, SignalSysMsgHandlers, 16, (DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	if (a4 & ~7)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return (BOOL) -1;
	}
	SetLastError(NO_ERROR);
	return FALSE;
}

K95API("KERNEL32", DWORD, ResetNLSUserInfoCache, 0, (void))
{
	return 1;
}
