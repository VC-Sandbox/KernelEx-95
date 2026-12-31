/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  KSUSER.DLL for Windows 95: the user-mode entry points of WDM kernel streaming (KsCreatePin, KsCreateAllocator,
 *  KsCreateClock, KsCreateTopologyNode). Windows 98 SE has it (4.10.1998); VFWWDM32.DLL, ENHXOVR.DLL, the WebTV VBI
 *  decoder and DirectX 8/9's KSPROXY.AX import it. Windows 95, even with updates, has no KSUSER.DLL (and no WDM),
 *  so every module importing it failed to load there (inventory item KSUSER). KernelEx 95 serves this DLL to the
 *  programs it runs while the system has none (KnownDLLs95).
 *
 *  On 98 each function asks NTKERN to open the pin/allocator/clock/node as a file relative to the parent handle
 *  (98's KSUSER imports NTDLL's NtCreateFile and RtlNtStatusToDosError) and returns a Win32 error code (0 on
 *  success, then *Handle is the new object). Windows 95 has no NTKERN and no kernel streaming device, so no handle a
 *  program can pass is a kernel streaming object: every call fails and never claims success.
 *  98 SE itself could not be measured: verify/k98ks.c stopped the 98 SE test machine (parity run 1, no log). The
 *  answer is the one Microsoft's KSUSER.DLL (installed by DirectX 9 into SYSTEM) gave on Windows 95 in that run for
 *  NULL, INVALID_HANDLE_VALUE, a file and an event as the parent: ERROR_INVALID_FUNCTION (1), the output handle set
 *  to INVALID_HANDLE_VALUE and the last error left alone - so a program sees the same with and without DirectX 9.
 *  98's KSUSER faults on NULL structure pointers (measured: calling it with zero arguments writes to address 0);
 *  here a NULL pointer gives ERROR_INVALID_PARAMETER and nothing is written instead.
 */
#include "../aux95.h"

static DWORD fail(const void* create, HANDLE* out)
{
	if (!create || !out)
		return ERROR_INVALID_PARAMETER;
	*out = INVALID_HANDLE_VALUE;
	return ERROR_INVALID_FUNCTION;
}

X95 DWORD WINAPI x95_KsCreatePin(HANDLE FilterHandle, void* Connect, ACCESS_MASK DesiredAccess, HANDLE* ConnectionHandle)
{
	return fail(Connect, ConnectionHandle);
}

X95 DWORD WINAPI x95_KsCreateAllocator(HANDLE ConnectionHandle, void* AllocatorFraming, HANDLE* AllocatorHandle)
{
	return fail(AllocatorFraming, AllocatorHandle);
}

X95 DWORD WINAPI x95_KsCreateClock(HANDLE ConnectionHandle, void* ClockCreate, HANDLE* ClockHandle)
{
	return fail(ClockCreate, ClockHandle);
}

X95 DWORD WINAPI x95_KsCreateTopologyNode(HANDLE ParentHandle, void* NodeCreate, ACCESS_MASK DesiredAccess, HANDLE* NodeHandle)
{
	return fail(NodeCreate, NodeHandle);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(inst);
	return TRUE;
}
