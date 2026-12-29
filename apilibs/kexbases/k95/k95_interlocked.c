/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  InterlockedIncrement and InterlockedDecrement for Windows 95 (see k95.h). Windows 95's return only the sign of the
 *  new value (-1, 0 or 1; its KERNEL32 runs on a 386, which has no XADD). Windows 98's return the new value itself, and
 *  programs written for it use that: Outlook 2002 compares the count a release returns with the number of references
 *  held inside the object, so on 95 it closed a registry key that was still in use and crashed in its first start.
 *  verify/k98ilk.c shows the answers.
 */

#include "k95.h"

K95API("KERNEL32", LONG, InterlockedIncrement, 4, (LONG volatile* lpAddend))
{
	return __sync_add_and_fetch(lpAddend, 1);
}

K95API("KERNEL32", LONG, InterlockedDecrement, 4, (LONG volatile* lpAddend))
{
	return __sync_sub_and_fetch(lpAddend, 1);
}
