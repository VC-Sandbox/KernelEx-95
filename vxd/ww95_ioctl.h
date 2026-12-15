/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  DeviceIoControl interface of VKRNLEX.VXD for exact write watching on Windows 95 (vxd/ww95.cpp, used by
 *  apilibs/kexbases/k95/k95_kernel32.c). Plain C types: the VxD (Open Watcom) and kexbases (clang) include it.
 *
 *  In buffer: kex_ww_req, for KEX_WW_UNLOCK and KEX_WW_HARVEST followed by a bitmap of the pages to unlock or
 *  harvest (bit i = page + i; kexbases names only pages it locked).
 *  Out buffer: KEX_WW_INFO: kex_ww_info (12 or 16 bytes); the others: a bitmap of count bits (bit i = page + i):
 *    KEX_WW_LOCK    pages now locked by the VxD, with the PTE Dirty bit cleared (a frame still in the VxD's table
 *                   from an owner that ended without unlocking is taken over for the new page)
 *    KEX_WW_UNLOCK  pages unlocked (Dirty bit set again first, so the pager saves them as before)
 *    KEX_WW_HARVEST of the named pages: written since the last harvest (Dirty bit was set; it is cleared). A named
 *                   page the VxD did not lock, or whose page table entry is not present, always counts as written;
 *                   pages not named are not touched (bit 0).
 *  Pages must lie in the private arena (00400000-7FFFFFFF) of the calling process; count <= KEX_WW_MAX_COUNT.
 */
#ifndef __WW95_IOCTL_H
#define __WW95_IOCTL_H

#define IOCTL_WW95          2

#define KEX_WW_INFO         0
#define KEX_WW_LOCK         1
#define KEX_WW_UNLOCK       2
#define KEX_WW_HARVEST      3

#define KEX_WW_MAX_COUNT    1024    /* pages per call: a 128-byte bitmap */

struct kex_ww_req
{
	DWORD op;
	DWORD page;     /* linear page number (address >> 12) of the first page */
	DWORD count;    /* number of pages */
};

struct kex_ww_info
{
	DWORD exact;    /* 1: the page tables can be read and the Dirty bits cleared in this process */
	DWORD cap;      /* most pages the VxD locks for write watching, all processes together */
	DWORD used;     /* pages locked now (entries of the VxD's table, also those of processes that ended) */
	DWORD taken;    /* entries of ended owners taken over at KEX_WW_LOCK since the system started; only returned
	                   when the out buffer has room for it (an older caller passes KEX_WW_INFO_V1_SIZE bytes) */
};
#define KEX_WW_INFO_V1_SIZE 12  /* exact, cap, used */

#endif
