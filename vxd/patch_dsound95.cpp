/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Windows 95 only. DirectX 9.0c's DSOUND.VXD (the last one for Windows 98/ME) frees a sound buffer object and
 *  then uses it once more: DirectSound's DeviceIoControl 0x2D deletes the object (_HeapFree), the 0x33 that
 *  follows calls a virtual function through the object's first field. Windows 98's _HeapFree leaves a freed
 *  block as it was, so the old vtable is still there and the call works. Windows 95's _HeapFree writes its free
 *  list links over the first fields (seen with a debugger: vtable C10D5464 -> C1265160 after the free), and the
 *  call jumps into other data: a fatal exception 0D or a hang in ring 0 as soon as a program opens DirectSound
 *  with a sound card present.
 *
 *  The fix hooks the VMM service _HeapFree on Windows 95 only, when DSOUND.VXD (device 357Eh) is loaded: frees
 *  called from DSOUND.VXD's locked code (its operator delete, next to its DDB) are held back in a queue of 16
 *  and done 16 frees later, so a freed DSOUND object keeps its contents for a while, as on Windows 98. Frees
 *  of every other caller go straight to the VMM. Windows 98/ME: the hook is not installed.
 */
#include <basedef.h>
#include <vmm.h>
#include <vxdwraps.h>
#include "patch_dsound95.h"
#include "patch_kernel32.h"
#include "debug.h"

#define __HeapFree_id		0x00010051	/* VMM service 81 */
#define DSOUND_DEVICE_ID	0x357E
#define DSOUND95_QUEUE		16

#ifdef __WATCOMC__
extern "C" ULONG __cdecl Hook_Device_Service_Prev(ULONG service, ULONG hookproc);	/* watcom/vxdwraps.cpp */
extern "C" ULONG __cdecl Get_DDB_Ptr(ULONG device_id);				/* watcom/vxdwraps.cpp */
#else
static ULONG __declspec(naked) __cdecl Hook_Device_Service_Prev(ULONG service, ULONG hookproc)
{
	_asm push esi
	_asm mov  eax, [esp+8]
	_asm mov  esi, [esp+12]
	VMMCall(Hook_Device_Service)
	_asm mov  eax, esi
	_asm jnc  hdsp_ok
	_asm xor  eax, eax
hdsp_ok:
	_asm pop  esi
	_asm ret
}

static ULONG __declspec(naked) __cdecl Get_DDB_Ptr(ULONG device_id)
{
	_asm push edi
	_asm mov  eax, [esp+8]
	_asm xor  edi, edi
	VMMCall(Get_DDB)
	_asm mov  eax, ecx
	_asm pop  edi
	_asm ret
}
#endif

typedef ULONG (__cdecl *HEAPFREE)(ULONG block, ULONG flags);

extern "C" {
ULONG dsound95_prev = 0;
static ULONG dsound95_lo = 0, dsound95_hi = 0;
static ULONG dsound95_queue[DSOUND95_QUEUE];
static ULONG dsound95_next = 0;

/* 1: the free was queued (the hook returns TRUE), 0: pass it to the VMM */
ULONG __cdecl dsound95_free(ULONG caller, ULONG block, ULONG flags)
{
	ULONG old;
	if (caller < dsound95_lo || caller >= dsound95_hi || !block || flags)
		return 0;
	old = dsound95_queue[dsound95_next];
	dsound95_queue[dsound95_next] = block;
	dsound95_next = (dsound95_next + 1) % DSOUND95_QUEUE;
	if (old)
		((HEAPFREE) dsound95_prev)(old, 0);
	return 1;
}

/* the hooked _HeapFree(block, flags) */
static ULONG __declspec(naked) __cdecl dsound95_hook(ULONG block, ULONG flags)
{
	_asm {
		push dword ptr [esp+8]
		push dword ptr [esp+8]
		push dword ptr [esp+8]
		call dsound95_free
		add esp, 12
		test eax, eax
		jz pass
		mov eax, 1
		ret
	pass:
		jmp dword ptr [dsound95_prev]
	}
}
}

bool apply_dsound95(void)
{
	ULONG ddb;
	if (!KEX_IS_WIN95 || dsound95_prev)
		return false;
	ddb = Get_DDB_Ptr(DSOUND_DEVICE_ID);
	if (!ddb)
	{
		DBGPRINTF(("dsound95: DSOUND.VXD not loaded"));
		return false;
	}
	/* DSOUND.VXD's operator delete lies in the locked object that holds the DDB (DirectX 9: 2D4h before it) */
	dsound95_lo = ddb - 0x2000;
	dsound95_hi = ddb + 0x1000;
	_asm pushfd
	_asm cli	/* nothing may call the service before dsound95_prev is set */
	dsound95_prev = Hook_Device_Service_Prev(__HeapFree_id, (ULONG) dsound95_hook);
	_asm popfd
	DBGPRINTF(("dsound95: DSOUND DDB %08x, _HeapFree hooked, previous %08x", ddb, dsound95_prev));
	return dsound95_prev != 0;
}
