/*
 *  KernelEx
 *  Copyright (C) 2026, KernelEx-95 contributors
 *
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 *
 *  KernelEx is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

/* Threads KernelEx starts in a program on Windows 95 for what 98 does without one (waitable timers,
 * RegNotifyChangeKeyValue, RasConnectionNotification, SetThreadExecutionState).
 *
 * A program whose start routine returns, or whose main thread calls ExitThread, ends when its last thread ends. Such a
 * program must not stay because of a thread it knows nothing about (MSTINIT.EXE /setup of Internet Explorer 5.5's setup
 * did: its DLLs set a waitable timer, and the start of Windows waited for it for ever). So a helper thread waits
 * through kexHelperWait, which ends it when only helper threads are left. */

#include <windows.h>
#include <tlhelp32.h>
#include "kexcoresdk.h"
#include "ProcessStorage.h"
#include "internals.h"

struct HELPER
{
	HELPER* next;
	LPTHREAD_START_ROUTINE proc;
	void* param;
	HANDLE owner;            /* a thread of the program, first the one that started the helper; NULL: none found */
	DWORD owner_tid;
	HANDLE second;           /* one more, opened before owner ends: the main thread often returns as soon as a thread it
	                          * waited for has ended, and then its exit code is the program's */
	DWORD second_tid;
	DWORD code;              /* exit code of the last one that ended: the program's exit code, as without the helper */
	DWORD tid;
	volatile LONG live;      /* running: counted */
	volatile LONG used;      /* 0: ended, the record can be used again */
};

/* the list of this process; records are never taken out, so it can be read and added to without a lock (a lock shared by
 * all processes could stay locked by a program that is ended while it holds it) */
static HELPER* volatile* helper_list()
{
	return (HELPER* volatile*) &ProcessStorage::get_instance()->helpers;
}

/* only helper threads left? A helper counts itself only when it runs, so a thread that is just being created never makes
 * the program look finished */
static bool alone()
{
	LONG n = 0;
	for (HELPER* h = *helper_list() ; h ; h = h->next)
		n += h->live;
	return (LONG) (*pppdbCur)->cNotTermThreads <= n;
}

/* a thread of the program itself that still runs, not me->owner_tid; or NULL. For one that has just ended its exit code is
 * noted in me->code. */
static HANDLE own_thread(HELPER* me, DWORD* tid)
{
	typedef HANDLE (WINAPI *snap_t)(DWORD, DWORD);
	typedef BOOL (WINAPI *walk_t)(HANDLE, THREADENTRY32*);
	HMODULE k = GetModuleHandle("KERNEL32.DLL");
	snap_t snap = (snap_t) GetProcAddress(k, "CreateToolhelp32Snapshot");
	walk_t first = (walk_t) GetProcAddress(k, "Thread32First"), next = (walk_t) GetProcAddress(k, "Thread32Next");
	DWORD pid = GetCurrentProcessId();
	THREADENTRY32 e;
	HANDLE s, t = NULL;
	if (!snap || !first || !next || (s = snap(TH32CS_SNAPTHREAD, 0)) == INVALID_HANDLE_VALUE)
		return NULL;
	e.dwSize = sizeof(e);
	for (BOOL ok = first(s, &e) ; ok && !t ; ok = next(s, &e))
	{
		HELPER* h;
		if (e.th32OwnerProcessID != pid || e.th32ThreadID == me->owner_tid)
			continue;
		for (h = *helper_list() ; h && !(h->used && h->tid == e.th32ThreadID) ; h = h->next)
			;
		if (h)
			continue;
		t = kexOpenThread(THREAD_ALL_ACCESS, FALSE, e.th32ThreadID);
		if (t && WaitForSingleObject(t, 0) == WAIT_OBJECT_0)
		{
			GetExitCodeThread(t, &me->code);
			CloseHandle(t);
			t = NULL;
		}
		if (t)
			*tid = e.th32ThreadID;
	}
	CloseHandle(s);
	return t;
}

static DWORD WINAPI helper_start(LPVOID param)
{
	HELPER* h = (HELPER*) param;
	DWORD r;
	h->tid = GetCurrentThreadId();
	InterlockedExchange((LONG*) &h->live, 1);
	r = h->proc(h->param);
	InterlockedExchange((LONG*) &h->live, 0);
	if (h->owner)
		CloseHandle(h->owner);
	if (h->second)
		CloseHandle(h->second);
	h->owner = h->second = NULL;
	InterlockedExchange((LONG*) &h->used, 0);
	return r;
}

/* the next thread to wait for, when there is no owner */
static void next_owner(HELPER* h)
{
	DWORD tid = 0;
	if (h->second && WaitForSingleObject(h->second, 0) == WAIT_TIMEOUT)
	{
		h->owner = h->second;
		h->owner_tid = h->second_tid;
	}
	else
	{
		if (h->second)
		{
			GetExitCodeThread(h->second, &h->code);
			CloseHandle(h->second);
		}
		h->owner = own_thread(h, &tid);
		if (h->owner)
			h->owner_tid = tid;
	}
	h->second = h->owner ? own_thread(h, &h->second_tid) : NULL;
}

/* a free record of this process's list, or a new one */
static HELPER* helper_record()
{
	HELPER* volatile* l = helper_list();
	HELPER* h;
	for (h = *l ; h ; h = h->next)
		if (!h->used && !InterlockedExchange((LONG*) &h->used, 1))
			return h;
	h = (HELPER*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*h));
	if (!h)
		return NULL;
	h->used = 1;
	do
		h->next = *l;
	while (!__sync_bool_compare_and_swap(l, h->next, h));
	return h;
}

HANDLE kexHelperCreate(LPTHREAD_START_ROUTINE proc, void* param)
{
	HANDLE t;
	DWORD tid;
	HELPER* h = helper_record();
	if (!h)
		return NULL;
	h->proc = proc;
	h->param = param;
	h->code = 0;
	h->tid = 0;
	h->owner = NULL;
	h->owner_tid = GetCurrentThreadId();
	DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h->owner, 0, FALSE,
			DUPLICATE_SAME_ACCESS);
	h->second = own_thread(h, &h->second_tid);
	t = CreateThread(NULL, 0, helper_start, h, 0, &tid);
	if (t)
		h->tid = tid;
	else
	{
		if (h->owner)
			CloseHandle(h->owner);
		if (h->second)
			CloseHandle(h->second);
		h->owner = h->second = NULL;
		InterlockedExchange((LONG*) &h->used, 0);
	}
	return t;
}

/* Called by a helper thread only. It also waits for a thread of the program, so nothing is polled; the look at the thread
 * count every 500 ms is only for a thread that could not be opened. */
DWORD kexHelperWait(HANDLE wake, DWORD ms)
{
	DWORD tid = GetCurrentThreadId(), start = GetTickCount(), r;
	HELPER* h = *helper_list();
	while (h && !(h->live && h->tid == tid))
		h = h->next;
	if (!h)
	{
		if (wake)
			return WaitForSingleObject(wake, ms);
		Sleep(ms);
		return WAIT_TIMEOUT;
	}
	for (;;)
	{
		DWORD gone = GetTickCount() - start, left = ms == INFINITE ? INFINITE : gone >= ms ? 0 : ms - gone;
		HANDLE w[3];
		int n = 0, second = -1;
		if (!h->owner && !alone())
			next_owner(h);
		if (h->owner)
		{
			w[n++] = h->owner;
			if (h->second)
			{
				second = n;
				w[n++] = h->second;
			}
		}
		else if (alone())
		{
			InterlockedExchange((LONG*) &h->live, 0);
			ExitThread(h->code);
		}
		else if (left > 500)
			left = 500;
		if (wake)
			w[n++] = wake;
		if (n)
			r = WaitForMultipleObjects(n, w, FALSE, left);
		else
		{
			Sleep(left);
			r = WAIT_TIMEOUT;
		}
		if (h->owner && r == WAIT_OBJECT_0)
		{
			GetExitCodeThread(h->owner, &h->code);
			CloseHandle(h->owner);
			h->owner = NULL;
			next_owner(h);
			if (!h->owner)
			{
				/* a thread's record goes a moment after its handle is signalled */
				Sleep(20);
				next_owner(h);
			}
			continue;
		}
		if (second > 0 && r == WAIT_OBJECT_0 + second)
		{
			/* it ended before owner: another one, its exit code does not count */
			DWORD code = h->code;
			CloseHandle(h->second);
			h->second = own_thread(h, &h->second_tid);
			h->code = code;
			continue;
		}
		if (wake && r == WAIT_OBJECT_0 + n - 1)
			return WAIT_OBJECT_0;
		if (r != WAIT_TIMEOUT)
		{
			/* a handle is no longer valid (closed by the program): never without a pause */
			Sleep(left < 500 ? left : 500);
			if (h->second && WaitForSingleObject(h->second, 0) == WAIT_FAILED)
				h->second = NULL;
			else if (h->owner && WaitForSingleObject(h->owner, 0) == WAIT_FAILED)
				h->owner = NULL;
			else if (!h->owner || wake)
				return r;
		}
		if (ms != INFINITE && GetTickCount() - start >= ms)
			return WAIT_TIMEOUT;
	}
}
