/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  MsgWaitForMultipleObjectsEx for Windows 95 (common/k95imp.c's fallback; tools/mwmotest.c runs it under Wine).
 */
#ifndef __K95MWMO_H
#define __K95MWMO_H

#ifndef MWMO_INPUTAVAILABLE
#define MWMO_INPUTAVAILABLE 0x0004
#endif

static DWORD k95_msgwait_ex(DWORD nCount, const HANDLE* pHandles, DWORD dwMilliseconds, DWORD dwWakeMask,
	DWORD dwFlags)
{
	/* Windows 95's MsgWaitForMultipleObjects is neither alertable nor does it know MWMO_INPUTAVAILABLE (MSGWAIT):
	 * - MWMO_INPUTAVAILABLE: input of the wake mask already in the queue (seen by PeekMessage/GetQueueStatus but not
	 *   removed) ends the wait at once with WAIT_OBJECT_0 + nCount, as documented; checked once before waiting
	 *   (GetQueueStatus' high word = the kinds in the queue). Input arriving later is new and ends the wait anyway.
	 * - MWMO_ALERTABLE: APCs queued to this thread (QueueUserAPC, ReadFileEx/WriteFileEx completions, the waitable
	 *   timer completion routines of this file) run, and the call returns WAIT_IO_COMPLETION. 95 runs APCs in an
	 *   alertable SleepEx/WaitForMultipleObjectsEx only, so the wait is done in slices of K95_MSGWAIT_SLICE ms with
	 *   SleepEx(0, TRUE) between them (after a zero-time check of the handles and the queue): an APC queued during a
	 *   slice runs at the latest one slice later; a timeout ends with a last check, so an APC that came in time runs.
	 * Measured on 98 SE (verify/k98mwmo.c, parity run 1): with MWMO_ALERTABLE a queued APC wins over a handle that
	 * is already signalled (it runs and the call returns WAIT_IO_COMPLETION), so the APCs are run before the first
	 * check of the handles; flags other than MWMO_WAITALL/ALERTABLE/INPUTAVAILABLE fail at once with WAIT_FAILED and
	 * the last error left as it was. The rest is reasoned from the documentation. */
#define K95_MSGWAIT_SLICE 10
	BOOL all = (dwFlags & MWMO_WAITALL) != 0;
	DWORD start, slice, r;
	if (dwFlags & ~(MWMO_WAITALL | MWMO_ALERTABLE | MWMO_INPUTAVAILABLE))
		return WAIT_FAILED;
	if ((dwFlags & MWMO_INPUTAVAILABLE) && (HIWORD(GetQueueStatus(dwWakeMask & 0xffff)) & dwWakeMask))
		return WAIT_OBJECT_0 + nCount;
	if (!(dwFlags & MWMO_ALERTABLE))
		return MsgWaitForMultipleObjects(nCount, (HANDLE*) pHandles, all, dwMilliseconds, dwWakeMask);
	start = GetTickCount();
	for (;;)
	{
		DWORD spent;
		/* a queued APC wins over a signalled handle (98 SE measured) */
		if (SleepEx(0, TRUE) == WAIT_IO_COMPLETION)
			return WAIT_IO_COMPLETION;
		r = MsgWaitForMultipleObjects(nCount, (HANDLE*) pHandles, all, 0, dwWakeMask);
		if (r != WAIT_TIMEOUT)
			return r;
		slice = K95_MSGWAIT_SLICE;
		if (dwMilliseconds != INFINITE)
		{
			spent = GetTickCount() - start;
			if (spent >= dwMilliseconds)
				return WAIT_TIMEOUT;
			if (dwMilliseconds - spent < slice)
				slice = dwMilliseconds - spent;
		}
		r = MsgWaitForMultipleObjects(nCount, (HANDLE*) pHandles, all, slice, dwWakeMask);
		if (r != WAIT_TIMEOUT)
			return r;
	}
}

#endif
