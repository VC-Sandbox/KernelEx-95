/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  NTDLL functions Windows 98 added (see k95.h). On 98 the power functions call into the VxDs of 98's power
 *  management (ACPI/OnNow); Windows 95 has none, so they report STATUS_NOT_IMPLEMENTED - not a failing stub's 0,
 *  which would mean STATUS_SUCCESS. RtlNtStatusToDosError translates like KERNEL32's K32_RtlNtStatusToDosError
 *  (common/k95imp.c).
 */
#include "k95.h"

#define K95_STATUS_NOT_IMPLEMENTED ((LONG) 0xC0000002)

extern "C" ULONG WINAPI K32_RtlNtStatusToDosError(LONG) __asm__("_K32_RtlNtStatusToDosError@4");

K95API("NTDLL", ULONG, RtlNtStatusToDosError, 4, (LONG Status))
{
	return K32_RtlNtStatusToDosError(Status);
}

K95API("NTDLL", LONG, NtPowerInformation, 20, (int InformationLevel, PVOID InputBuffer, ULONG InputBufferLength,
		PVOID OutputBuffer, ULONG OutputBufferLength))
{
	return K95_STATUS_NOT_IMPLEMENTED;
}

K95API("NTDLL", LONG, NtInitiatePowerAction, 16, (int SystemAction, int MinSystemState, ULONG Flags, BOOLEAN Asynchronous))
{
	return K95_STATUS_NOT_IMPLEMENTED;
}

K95API("NTDLL", LONG, NtSetSystemPowerState, 12, (int SystemAction, int MinSystemState, ULONG Flags))
{
	return K95_STATUS_NOT_IMPLEMENTED;
}

K95API("NTDLL", LONG, NtRequestWakeupLatency, 4, (int latency))
{
	return K95_STATUS_NOT_IMPLEMENTED;
}

/* 98 SE's measured answers (verify/k98k32i.c): as KERNEL32's K32_NtCreateFile, k95_k32int.c */
extern "C" LONG k95_ntcreatefile_answer(PVOID ObjectAttributes);

K95API("NTDLL", LONG, NtCreateFile, 44, (PHANDLE FileHandle, ULONG DesiredAccess, PVOID ObjectAttributes, PVOID IoStatusBlock,
		PLARGE_INTEGER AllocationSize, ULONG FileAttributes, ULONG ShareAccess, ULONG CreateDisposition,
		ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength))
{
	return k95_ntcreatefile_answer(ObjectAttributes);
}

/* NTDLLWDM: two of 98's NTDLL services that call NTKERN (int 2Eh); 98's CFGMGR32 imports the first. Argument counts
 * from 98 SE's exports (ret 4, ret 8). Windows 95 has no NTKERN, so no device interface is ever registered and no
 * handle is an NTKERN file handle. 98 SE's measured answers (verify/k98k32i.c): a link that is not registered ->
 * STATUS_INVALID_PARAMETER; INVALID_HANDLE_VALUE -> STATUS_INVALID_HANDLE; a Win32 file handle (not an NTKERN one)
 * -> STATUS_OBJECT_TYPE_MISMATCH; *Devnode is not written. On 95 any other value that is no handle of the process
 * gets STATUS_INVALID_HANDLE and any handle STATUS_OBJECT_TYPE_MISMATCH. */
#define K95_STATUS_INVALID_HANDLE       ((LONG) 0xC0000008)
#define K95_STATUS_INVALID_PARAMETER    ((LONG) 0xC000000D)
#define K95_STATUS_OBJECT_TYPE_MISMATCH ((LONG) 0xC0000024)

K95API("NTDLL", LONG, IoUnregisterDeviceInterface, 4, (PVOID SymbolicLinkName))
{
	return K95_STATUS_INVALID_PARAMETER;
}

K95API("NTDLL", LONG, NtGetDevnodeFromFileHandle, 8, (HANDLE FileHandle, PVOID Devnode))
{
	HANDLE dup;
	DWORD e = GetLastError();
	/* -1 and -2 are the pseudo handles of the process and the thread (DuplicateHandle would take them) */
	if (FileHandle == INVALID_HANDLE_VALUE || FileHandle == (HANDLE) -2 || !FileHandle ||
			!DuplicateHandle(GetCurrentProcess(), FileHandle, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS))
	{
		SetLastError(e);   /* 98 leaves the last error */
		return K95_STATUS_INVALID_HANDLE;
	}
	CloseHandle(dup);
	SetLastError(e);
	return K95_STATUS_OBJECT_TYPE_MISMATCH;
}
