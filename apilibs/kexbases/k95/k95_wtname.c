/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  WTIMER names: on Windows 95 KernelEx's waitable timer is an event (common/k95imp.c); a timer named N is the
 *  event "KEX95WT_N", so N stays free. For programs KernelEx runs on 95 (K95API tables only - 98/ME and native 95
 *  programs never see this), these functions answer as Windows 98 SE does where its own timer object differs from
 *  an event (verify/k98wt.c, parity run 1):
 *  - CreateEventA / OpenEventA / CreateMutexA with the name of an existing timer: NULL, last error 6 (measured);
 *  - OpenMutexA, CreateSemaphoreA, OpenSemaphoreA, CreateFileMappingA, OpenFileMappingA with a timer's name: 95's
 *    own answer for a name that belongs to an object of another type - the call gets the timer's event name, as
 *    these calls got the event itself before (98 SE's answers for them are not measured);
 *  - an event handle from CreateEventA/OpenEventA is remembered, so SetWaitableTimer and CancelWaitableTimer refuse
 *    it with error 6 (measured); DuplicateHandle within the process passes that on (and moves a timer to the copy
 *    with DUPLICATE_CLOSE_SOURCE); CloseHandle forgets it (k95_kernel32.c -> k95_timer_closed).
 *  Not covered: events and timers the program gets in other ways (a W function served by MSLU, a handle duplicated
 *  into it by another process, inheritance) keep 95's behaviour: such an event is accepted as a timer, as before;
 *  CreateEventW & co. through MSLU (which calls 95's A functions itself) with a timer's name get an object of their
 *  own now, where they got the timer's event before (98 SE refuses the name).
 */

#include "k95.h"

extern "C" BOOL k95_wt_timer_named(LPCSTR name, char* prefixed);
extern "C" void k95_wt_event(HANDLE h, BOOL is_event);
extern "C" void k95_wt_duplicated(HANDLE src, HANDLE dst, BOOL close_src);
extern "C" void k95_timer_closed(HANDLE h);

/* the name of an existing timer: refused as 98 SE refuses it */
static BOOL refused(LPCSTR name)
{
	char p[MAX_PATH];
	if (!k95_wt_timer_named(name, p))
		return FALSE;
	SetLastError(ERROR_INVALID_HANDLE);
	return TRUE;
}

static HANDLE as_event(HANDLE h)
{
	if (h)
	{
		DWORD e = GetLastError();
		k95_timer_closed(h);        /* nothing of a timer that had this value before stays with it */
		k95_wt_event(h, TRUE);
		SetLastError(e);
	}
	return h;
}

K95API("KERNEL32", HANDLE, CreateEventA, 16, (LPSECURITY_ATTRIBUTES lpEventAttributes, BOOL bManualReset,
	BOOL bInitialState, LPCSTR lpName))
{
	if (refused(lpName))
		return NULL;
	return as_event(CreateEventA(lpEventAttributes, bManualReset, bInitialState, lpName));
}

K95API("KERNEL32", HANDLE, OpenEventA, 12, (DWORD dwDesiredAccess, BOOL bInheritHandle, LPCSTR lpName))
{
	if (refused(lpName))
		return NULL;
	return as_event(OpenEventA(dwDesiredAccess, bInheritHandle, lpName));
}

K95API("KERNEL32", HANDLE, CreateMutexA, 12, (LPSECURITY_ATTRIBUTES lpMutexAttributes, BOOL bInitialOwner,
	LPCSTR lpName))
{
	if (refused(lpName))
		return NULL;
	return CreateMutexA(lpMutexAttributes, bInitialOwner, lpName);
}

/* the timer's event name for a timer's name, else the name as it is */
static LPCSTR other_type(LPCSTR name, char* buf)
{
	return k95_wt_timer_named(name, buf) ? buf : name;
}

K95API("KERNEL32", HANDLE, OpenMutexA, 12, (DWORD dwDesiredAccess, BOOL bInheritHandle, LPCSTR lpName))
{
	char p[MAX_PATH];
	return OpenMutexA(dwDesiredAccess, bInheritHandle, other_type(lpName, p));
}

K95API("KERNEL32", HANDLE, CreateSemaphoreA, 16, (LPSECURITY_ATTRIBUTES lpSemaphoreAttributes, LONG lInitialCount,
	LONG lMaximumCount, LPCSTR lpName))
{
	char p[MAX_PATH];
	return CreateSemaphoreA(lpSemaphoreAttributes, lInitialCount, lMaximumCount, other_type(lpName, p));
}

K95API("KERNEL32", HANDLE, OpenSemaphoreA, 12, (DWORD dwDesiredAccess, BOOL bInheritHandle, LPCSTR lpName))
{
	char p[MAX_PATH];
	return OpenSemaphoreA(dwDesiredAccess, bInheritHandle, other_type(lpName, p));
}

K95API("KERNEL32", HANDLE, CreateFileMappingA, 24, (HANDLE hFile, LPSECURITY_ATTRIBUTES lpAttributes, DWORD flProtect,
	DWORD dwMaximumSizeHigh, DWORD dwMaximumSizeLow, LPCSTR lpName))
{
	char p[MAX_PATH];
	return CreateFileMappingA(hFile, lpAttributes, flProtect, dwMaximumSizeHigh, dwMaximumSizeLow,
			other_type(lpName, p));
}

K95API("KERNEL32", HANDLE, OpenFileMappingA, 12, (DWORD dwDesiredAccess, BOOL bInheritHandle, LPCSTR lpName))
{
	char p[MAX_PATH];
	return OpenFileMappingA(dwDesiredAccess, bInheritHandle, other_type(lpName, p));
}

K95API("KERNEL32", BOOL, DuplicateHandle, 28, (HANDLE hSourceProcessHandle, HANDLE hSourceHandle,
	HANDLE hTargetProcessHandle, LPHANDLE lpTargetHandle, DWORD dwDesiredAccess, BOOL bInheritHandle, DWORD dwOptions))
{
	HANDLE self = GetCurrentProcess();
	BOOL r = DuplicateHandle(hSourceProcessHandle, hSourceHandle, hTargetProcessHandle, lpTargetHandle,
			dwDesiredAccess, bInheritHandle, dwOptions);
	if (r)
	{
		DWORD e = GetLastError();
		BOOL close_src = (dwOptions & DUPLICATE_CLOSE_SOURCE) != 0;
		if (hSourceProcessHandle == self && hTargetProcessHandle == self && lpTargetHandle)
			k95_wt_duplicated(hSourceHandle, *lpTargetHandle, close_src);
		else
		{
			if (hTargetProcessHandle == self && lpTargetHandle)
				k95_timer_closed(*lpTargetHandle);      /* not known here: no event, no timer, as before */
			if (hSourceProcessHandle == self && close_src)
				k95_timer_closed(hSourceHandle);        /* this process's handle is gone, as with CloseHandle */
		}
		SetLastError(e);
	}
	return r;
}
