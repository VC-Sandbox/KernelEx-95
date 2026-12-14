/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Windows 95 only. Display drivers such as SoftGPU's vmdisp9x change code in shared system DLLs (DDRAW.DLL at
 *  BAAA0000) from ring 0: _PageModifyPermissions(page, n, PC_USER | PC_WRITEABLE, PC_WRITEABLE) and a memcpy into
 *  the page. On Windows 95 such a page does not survive paging: when the VMM pages it out and the page is touched
 *  again, it comes back with other data (seen with a host-side page-frame trace during a Direct3D 9 + Direct3D 8
 *  run: DDRAW pages BAABD000 and BAACA000 not present, then present again with zeros and foreign pointers), and the
 *  next call into it crashes. Windows 98 keeps the change.
 *
 *  The VMM refuses that _PageModifyPermissions call (returns -1: the pages are a mapped image, not committed
 *  memory), and the ring-0 write goes through anyway. The fix hooks _PageModifyPermissions on Windows 95 only: when
 *  a refused call asks to make pages of the shared arena (80000000-BFFFFFFF) writeable, the pages are locked with
 *  _LinPageLock (at most 256 pages in all), so they are never paged out and the change stays. Calls that succeed,
 *  such as VirtualProtect of shared memory, are not touched. Windows 98/ME: the hook is not installed.
 */
#include <basedef.h>
#include <vmm.h>
#include <vxdwraps.h>
#include "patch_pagelock95.h"
#include "patch_kernel32.h"
#include "debug.h"

#define __PageModifyPermissions_id	0x00010133	/* VMM service 307 */

#ifdef __WATCOMC__
extern "C" ULONG __cdecl Hook_Device_Service_Prev(ULONG service, ULONG hookproc);	/* watcom/vxdwraps.cpp */
#else
/* Hook_Device_Service that returns the previous service procedure (esi after the call), 0 on failure */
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
#endif

extern "C" {
ULONG pagelock95_prev = 0;
static ULONG pagelock95_count = 0;

ULONG __cdecl pagelock95_after(ULONG ret, ULONG caller, ULONG page, ULONG npages, ULONG permand, ULONG permor)
{
	/* only calls the VMM refused (-1: the pages are a mapped image, not committed memory) - the caller writes
	 * them from ring 0 anyway; plain VirtualProtect of shared memory succeeds and is left alone */
	if (ret == 0xFFFFFFFF && (permor & PC_WRITEABLE) && page >= 0x80000 && page < 0xC0000 && npages && npages <= 16
			&& pagelock95_count + npages <= 256)
	{
		ULONG ok = _LinPageLock(page, npages, 0);
		pagelock95_count += npages;
		DBGPRINTF(("pagelock95: locked %08x n %u (and %08x or %08x from %08x) result %08x total %u",
				page << 12, npages, permand, permor, caller, ok, pagelock95_count));
	}
	return ret;
}

/* the hooked _PageModifyPermissions(page, npages, permand, permor): calls the original, then pagelock95_after */
static ULONG __declspec(naked) __cdecl pagelock95_hook(ULONG page, ULONG npages, ULONG permand, ULONG permor)
{
	_asm {
		push dword ptr [esp+16]
		push dword ptr [esp+16]
		push dword ptr [esp+16]
		push dword ptr [esp+16]
		call dword ptr [pagelock95_prev]
		add esp, 16
		push dword ptr [esp+16]
		push dword ptr [esp+16]
		push dword ptr [esp+16]
		push dword ptr [esp+16]
		push dword ptr [esp+16]
		push eax
		call pagelock95_after
		add esp, 24
		ret
	}
}
}

bool apply_pagelock95(void)
{
	if (!KEX_IS_WIN95 || pagelock95_prev)
		return false;
	_asm pushfd
	_asm cli	/* nothing may call the service before pagelock95_prev is set */
	pagelock95_prev = Hook_Device_Service_Prev(__PageModifyPermissions_id, (ULONG) pagelock95_hook);
	_asm popfd
	DBGPRINTF(("pagelock95: _PageModifyPermissions hooked, previous %08x", pagelock95_prev));
	return pagelock95_prev != 0;
}
