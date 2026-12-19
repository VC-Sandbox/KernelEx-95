/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  KSUSER.DLL for Windows 95: the user-mode entry points of WDM kernel streaming (KsCreatePin, KsCreateAllocator,
 *  KsCreateClock, KsCreateTopologyNode). Windows 98 SE has it (4.10.1998); VFWWDM32.DLL, ENHXOVR.DLL, the WebTV VBI
 *  decoder and DirectX 8/9's KSPROXY.AX import it. Windows 95, even with updates, has no KSUSER.DLL (and no WDM),
 *  so every module importing it failed to load there (inventory item KSUSER). KernelEx-95 serves this DLL to the
 *  programs it runs while the system has none (KnownDLLs95).
 *
 *  On 98 each function asks NTKERN to open the pin/allocator/clock/node as a file relative to the parent handle
 *  (98's KSUSER imports NTDLL's NtCreateFile and RtlNtStatusToDosError) and returns a Win32 error code (0 on
 *  success, then *Handle is the new object). Windows 95 has no NTKERN and no kernel streaming device, so no handle a
 *  program can pass is a kernel streaming object: every call fails and never claims success.
 *  Reasoned, not measured on 98 SE yet (verify/k98ks.c decides): ERROR_INVALID_HANDLE (6) as the answer for NULL,
 *  INVALID_HANDLE_VALUE, a file handle and any other parent (NTKERN does not know the handle); the output handle is
 *  left as it is and the last error is not changed. 98's KSUSER faults on NULL structure pointers (measured: calling
 *  it with zero arguments writes to address 0); here a NULL pointer gives ERROR_INVALID_PARAMETER instead.
 */
#include "../aux95.h"

static DWORD fail(const void* create, const HANDLE* out)
{
	if (!create || !out)
		return ERROR_INVALID_PARAMETER;
	return ERROR_INVALID_HANDLE;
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
