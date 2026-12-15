/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Windows 95 only: exact write watching (GetWriteWatch / ResetWriteWatch / VirtualAlloc MEM_WRITE_WATCH, which
 *  95's KERNEL32 lacks; kexbases implements them in apilibs/kexbases/k95/k95_kernel32.c with this VxD's help).
 *
 *  Windows 98 SE reports exactly the pages that were written - by the program, by WriteProcessMemory from this or
 *  another process, by buffered and unbuffered ReadFile, by KERNEL32 itself (verify/k98ww.c). That is what the
 *  processor's page table Dirty bit records: it is set by any write through the page's page table entry, from ring 3
 *  or ring 0 (Windows 9x runs with CR0.WP clear, so a fault-based design would miss every ring-0 writer).
 *
 *  The Dirty bit also belongs to the VMM's pager ("changed since the copy in the swap file"), and a page that is
 *  paged out and in again comes back with a fresh entry. So the VxD only works on pages it has LOCKED
 *  (_LinPageLock: never paged out) and gives the bit back before unlocking:
 *    KEX_WW_LOCK     lock each page, remember its physical frame and page number, clear the Dirty bit (invlpg
 *                    drops the TLB copy); a frame still in the table from an owner that ended without unlocking
 *                    (TerminateProcess) is taken over (see ww_lock_page);
 *    KEX_WW_HARVEST  for each page the caller names (those it locked): atomically read and clear the Dirty bit
 *                    (lock btr + invlpg), only when its frame is one this VxD locked for that page - kexbases
 *                    ORs the result into its per-region "written" bitmap, so nothing is lost between calls;
 *    KEX_WW_UNLOCK   set the Dirty bit (the pager then saves the page as if it had never been watched), unlock.
 *  Pages beyond the global cap (WW95_MAX_PAGES), pages the VMM does not lock and pages whose entry is not present
 *  are never cleared; kexbases reports them as written every time (the safe superset).
 *
 *  Page tables: the VMM maps the page directory into itself (PDE 3FEh), so page table entry n is the dword at
 *  FF800000h + 4n and the page directory is at FFBFE000h. This is not documented, so every request first proves it
 *  in the calling process: the documented _CopyPageTable must show linear page FFBFEh mapped to the physical page in
 *  CR3, PDE 3FEh must hold that physical page, and the entry the VxD would use for the first requested page must
 *  equal what _CopyPageTable returns for it. If any test fails the request is refused and kexbases falls back to the
 *  superset. The entries are only read and changed with interrupts disabled (no thread or context switch between
 *  the test of the page directory entry and the change), and only for frames this VxD locked itself.
 *
 *  486 instructions only (invlpg, lock btr/or); no SSE. Windows 98/ME: every request is refused.
 */
#include <basedef.h>
#include <vmm.h>
#include <vxdwraps.h>
#include <winerror.h>
#include "ww95.h"
#include "ww95_ioctl.h"
#include "patch_kernel32.h"
#include "debug.h"

#define WW95_MAX_PAGES  4096            /* 16 MB locked for write watching, all processes together */
#define WW95_SLOTS      8192            /* hash table of the locked frames: power of 2, at most half full */
#define WW95_PT         0xFF800000      /* page table entry of linear page n: WW95_PT + 4 * n */
#define WW95_PD         0xFFBFE000      /* page directory (= WW95_PT + 4 * FFBFEh) */
#define WW95_SELF       0x3FE           /* the page directory entry that maps the page tables */
#define WW95_FIRST      0x400           /* private arena: 00400000 ... */
#define WW95_END        0x80000         /* ... 7FFFFFFF */

static DWORD ww_slot[WW95_SLOTS];       /* physical frame number + 1 of every page locked here; 0 = empty */
static DWORD ww_page[WW95_SLOTS];       /* the linear page number the frame was locked for (its owner's page) */
static DWORD ww_used;
static DWORD ww_taken;                  /* entries taken over from an ended owner since the system started */

static DWORD ww_home(DWORD key)
{
	return (key * 2654435761UL) >> (32 - 13);
}

static int ww_find(DWORD frame)
{
	DWORD key = frame + 1, i = ww_home(key);
	while (ww_slot[i])
	{
		if (ww_slot[i] == key)
			return (int) i;
		i = (i + 1) & (WW95_SLOTS - 1);
	}
	return -1;
}

static void ww_insert(DWORD frame, DWORD n)
{
	DWORD key = frame + 1, i = ww_home(key);
	if (ww_find(frame) >= 0)
		return;
	while (ww_slot[i])
		i = (i + 1) & (WW95_SLOTS - 1);
	ww_slot[i] = key;
	ww_page[i] = n;
	ww_used++;
}

/* linear probing, backward-shift deletion: no tombstones */
static void ww_remove(DWORD frame)
{
	int f = ww_find(frame);
	DWORD i, j, k;
	if (f < 0)
		return;
	i = (DWORD) f;
	j = i;
	for (;;)
	{
		j = (j + 1) & (WW95_SLOTS - 1);
		if (!ww_slot[j])
			break;
		k = ww_home(ww_slot[j]);
		/* the entry at j may move to i when its home slot is not in (i, j] (cyclically) */
		if (i <= j ? (k <= i || k > j) : (k <= i && k > j))
		{
			ww_slot[i] = ww_slot[j];
			ww_page[i] = ww_page[j];
			i = j;
		}
	}
	ww_slot[i] = 0;
	ww_page[i] = 0;
	ww_used--;
}

static DWORD read_cr3(void)
{
	DWORD v;
	_asm {
		mov eax, cr3
		mov v, eax
	}
	return v;
}

static void flush_tlb_page(DWORD lin)
{
	_asm {
		mov eax, lin
		invlpg [eax]
	}
}

/* clears bit 6 (Dirty) of *pte atomically; returns its old value */
static DWORD pte_take_dirty(DWORD* pte)
{
	DWORD old;
	_asm {
		mov ecx, pte
		xor eax, eax
		lock btr dword ptr [ecx], 6
		adc eax, 0
		mov old, eax
	}
	return old;
}

static void pte_set_dirty(DWORD* pte)
{
	_asm {
		mov ecx, pte
		lock or dword ptr [ecx], 40h
	}
}

static DWORD irq_save(void)
{
	DWORD f;
	_asm {
		pushfd
		pop eax
		mov f, eax
		cli
	}
	return f;
}

static void irq_restore(DWORD f)
{
	_asm {
		mov eax, f
		push eax
		popfd
	}
}

/* the page table entry of linear page n, NULL when its page table is not present (interrupts disabled) */
static DWORD* pte_of(DWORD n)
{
	DWORD pde = ((volatile DWORD*) WW95_PD)[n >> 10];
	if (!(pde & P_PRES) || (pde & 0x80))   /* 0x80: a 4 MB page, never used for the private arena */
		return 0;
	return (DWORD*) (WW95_PT + n * 4);
}

/* the self-mapping tests (see the top of the file), in the calling process; also for linear page n unless n is 0 */
static bool selfmap_ok(DWORD n)
{
	DWORD cr3 = read_cr3() & ~PAGEMASK, e = 0, pte_vxd, pte_vmm = 0, f;
	DWORD* p;
	if (!_CopyPageTable(WW95_PD >> PAGESHIFT, 1, &e, 0) || !(e & P_PRES) || (e & ~PAGEMASK) != cr3)
		return false;
	e = ((volatile DWORD*) WW95_PD)[WW95_SELF];
	if (!(e & P_PRES) || (e & ~PAGEMASK) != cr3)
		return false;
	if (!n)
		return true;
	if (!_CopyPageTable(n, 1, &pte_vmm, 0))
		return false;
	f = irq_save();
	p = pte_of(n);
	pte_vxd = p ? *(volatile DWORD*) p : 0;
	irq_restore(f);
	/* both present or both not; present: the same entry (the Accessed and Dirty bits may change in between) */
	if ((pte_vmm & P_PRES) != (pte_vxd & P_PRES))
		return false;
	return !(pte_vmm & P_PRES) || (pte_vxd | 0x60) == (pte_vmm | 0x60);
}

static void set_bit(DWORD* bits, DWORD i, bool v)
{
	if (v)
		bits[i >> 5] |= 1UL << (i & 31);
	else
		bits[i >> 5] &= ~(1UL << (i & 31));
}

/* the entry of linear page n when n is present and its frame is locked here FOR page n, else NULL (interrupts
 * disabled). A frame in the table under another page number belongs to an owner that ended without unlocking
 * (see ww_lock_page) and is never touched for page n. */
static DWORD* ww_owned_pte(DWORD n)
{
	DWORD* p = pte_of(n);
	int s;
	if (!p || !(*p & P_PRES))
		return 0;
	s = ww_find(*p >> PAGESHIFT);
	return s >= 0 && ww_page[s] == n ? p : 0;
}

/*
 * Locks linear page n of the calling process and clears its Dirty bit.
 *
 * Windows 95 has no DESTROY_PROCESS message, so a process ended by TerminateProcess (no DLL_PROCESS_DETACH) never
 * unlocks its pages, and its entries stay here. Measured on 95 (verify/k98ww.c): the VMM frees such a process's
 * frames anyway and gives them to other processes' pages; while the old entry blocked them, each such page was
 * refused here and reported as written on every call. A frame that is already in the table when page n is locked
 * is now taken over (the entry is re-owned to page n; ww_used and the cap stay as they are): page n is a committed
 * page of the private arena of the calling process, mapped present to that frame and locked just now; private
 * memory of 9x's VirtualAlloc is never mapped by two private pages at once (no copy-on-write, no sharing below
 * 2 GB), so the frame was handed to page n by the VMM after the old owner's page was gone (its process ended, or
 * the page was released or decommitted while the VxD could not unlock it). The old owner's lock is not given back
 * (it lived in a context that no longer exists). If that reasoning were ever wrong for some page, the old owner's
 * later harvest and unlock are refused (the page number no longer matches): it then sees "written" and keeps its
 * page locked - the superset, and no Dirty bit is lost. The Dirty bit cleared here is always that of page n,
 * which the caller has just locked.
 */
static bool ww_lock_page(DWORD n)
{
	DWORD f, frame;
	DWORD* p;
	int s;
	bool ok = false;
	if (!_LinPageLock(n, 1, 0))
		return false;
	f = irq_save();
	p = pte_of(n);
	if (p && (*p & P_PRES))
	{
		frame = *p >> PAGESHIFT;
		s = ww_find(frame);
		if (s >= 0)
		{
			ww_page[s] = n;                    /* taken over: the frame now belongs to page n of this process */
			ww_taken++;
			ok = true;
		}
		else if (ww_used < WW95_MAX_PAGES)
		{
			ww_insert(frame, n);
			ok = true;
		}
		if (ok)
		{
			pte_take_dirty(p);
			flush_tlb_page(n << PAGESHIFT);
		}
	}
	irq_restore(f);
	if (!ok)
		_LinPageUnLock(n, 1, 0);
	return ok;
}

static bool ww_unlock_page(DWORD n)
{
	DWORD f;
	DWORD* p;
	bool ok = false;
	f = irq_save();
	p = ww_owned_pte(n);
	if (p)
	{
		pte_set_dirty(p);                      /* the pager must save the page as if it was never watched */
		ww_remove(*p >> PAGESHIFT);
		ok = true;
	}
	irq_restore(f);
	if (ok)
		_LinPageUnLock(n, 1, 0);
	return ok;
}

/* 1 = written since the last harvest (or not known: not locked here for page n, entry not present) */
static bool ww_harvest_page(DWORD n)
{
	DWORD f;
	DWORD* p;
	bool written = true;
	f = irq_save();
	p = ww_owned_pte(n);
	if (p)
	{
		written = pte_take_dirty(p) != 0;
		flush_tlb_page(n << PAGESHIFT);
	}
	irq_restore(f);
	return written;
}

DWORD _stdcall VKernelEx_IOCTL_WW95(DWORD hDevice, PDIOCPARAMETERS lpDIOCParms)
{
	struct kex_ww_req* req = (struct kex_ww_req*) lpDIOCParms->lpvInBuffer;
	DWORD* in_bits;
	DWORD* out = (DWORD*) lpDIOCParms->lpvOutBuffer;
	DWORD i, nw;

	if (!KEX_IS_WIN95)
		return ERROR_NOT_SUPPORTED;
	if (!req || lpDIOCParms->cbInBuffer < sizeof(*req) || !out)
		return ERROR_INVALID_PARAMETER;
	if (req->op == KEX_WW_INFO)
	{
		struct kex_ww_info* info = (struct kex_ww_info*) out;
		DWORD got = KEX_WW_INFO_V1_SIZE;
		if (lpDIOCParms->cbOutBuffer < KEX_WW_INFO_V1_SIZE)
			return ERROR_INVALID_PARAMETER;
		info->exact = selfmap_ok(0) ? 1 : 0;
		info->cap = WW95_MAX_PAGES;
		info->used = ww_used;
		if (lpDIOCParms->cbOutBuffer >= sizeof(*info))
		{
			info->taken = ww_taken;
			got = sizeof(*info);
		}
		if (lpDIOCParms->lpcbBytesReturned)
			*(DWORD*) lpDIOCParms->lpcbBytesReturned = got;
		return NO_ERROR;
	}
	nw = (req->count + 31) / 32;
	if (!req->count || req->count > KEX_WW_MAX_COUNT || req->page < WW95_FIRST || req->page >= WW95_END
			|| req->count > WW95_END - req->page || lpDIOCParms->cbOutBuffer < nw * 4)
		return ERROR_INVALID_PARAMETER;
	in_bits = (DWORD*) (req + 1);
	if (req->op != KEX_WW_LOCK && lpDIOCParms->cbInBuffer < sizeof(*req) + nw * 4)
		return ERROR_INVALID_PARAMETER;
	if (req->op != KEX_WW_LOCK && req->op != KEX_WW_UNLOCK && req->op != KEX_WW_HARVEST)
		return ERROR_INVALID_PARAMETER;
	if (!selfmap_ok(req->page))
	{
		DBGPRINTF(("ww95: page tables not as expected at page %08x, op %u refused", req->page, req->op));
		return ERROR_NOT_SUPPORTED;
	}
	for (i = 0 ; i < nw ; i++)
		out[i] = 0;
	for (i = 0 ; i < req->count ; i++)
	{
		DWORD n = req->page + i;
		switch (req->op)
		{
		case KEX_WW_LOCK:
			set_bit(out, i, ww_lock_page(n));
			break;
		case KEX_WW_UNLOCK:
			if (in_bits[i >> 5] & (1UL << (i & 31)))
				set_bit(out, i, ww_unlock_page(n));
			break;
		default:
			/* only the pages the caller locked (and ww_owned_pte: only frames locked for this page number): a
			 * frame left in ww_slot by a process that ended without unlocking (TerminateProcess) may be reused
			 * for a page nobody locked, whose Dirty bit belongs to the pager alone */
			if (in_bits[i >> 5] & (1UL << (i & 31)))
				set_bit(out, i, ww_harvest_page(n));
			break;
		}
	}
	if (lpDIOCParms->lpcbBytesReturned)
		*(DWORD*) lpDIOCParms->lpcbBytesReturned = nw * 4;
	return NO_ERROR;
}
