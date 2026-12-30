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
	DWORD code;              /* exit code of the last one that ended: the program's exit code, as without the helper */
	DWORD tid;
	volatile LONG live;      /* running: counted */
	volatile LONG used;      /* 0: ended, the record can be used again */
};

/* shared by all processes, like every variable of this DLL */
static int helper_index = -1;
static LONG helper_lock;

static HELPER** helper_list()
{
	return (HELPER**) kexPsGetValue(helper_index);
}

/* only helper threads left? A helper counts itself only when it runs, so a thread that is just being created never makes
 * the program look finished */
static bool alone()
{
	LONG n = 0;
	HELPER** l = helper_list();
	for (HELPER* h = l ? *l : NULL ; h ; h = h->next)
		n += h->live;
	return (LONG) (*pppdbCur)->cNotTermThreads <= n;
}

/* another thread of the program itself, or NULL */
static HANDLE own_thread()
{
	typedef HANDLE (WINAPI *snap_t)(DWORD, DWORD);
	typedef BOOL (WINAPI *walk_t)(HANDLE, THREADENTRY32*);
	HMODULE k = GetModuleHandle("KERNEL32.DLL");
	snap_t snap = (snap_t) GetProcAddress(k, "CreateToolhelp32Snapshot");
	walk_t first = (walk_t) GetProcAddress(k, "Thread32First"), next = (walk_t) GetProcAddress(k, "Thread32Next");
	DWORD pid = GetCurrentProcessId();
	HELPER** l = helper_list();
	THREADENTRY32 e;
	HANDLE s, t = NULL;
	if (!snap || !first || !next || (s = snap(TH32CS_SNAPTHREAD, 0)) == INVALID_HANDLE_VALUE)
		return NULL;
	e.dwSize = sizeof(e);
	for (BOOL ok = first(s, &e) ; ok && !t ; ok = next(s, &e))
	{
		HELPER* h;
		if (e.th32OwnerProcessID != pid)
			continue;
		for (h = l ? *l : NULL ; h && !(h->used && h->tid == e.th32ThreadID) ; h = h->next)
			;
		if (h)
			continue;
		t = kexOpenThread(THREAD_ALL_ACCESS, FALSE, e.th32ThreadID);
		if (t && WaitForSingleObject(t, 0) == WAIT_OBJECT_0)
		{
			CloseHandle(t);         /* it is just ending */
			t = NULL;
		}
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
	h->owner = NULL;
	InterlockedExchange((LONG*) &h->used, 0);
	return r;
}

/* a free record of this process's list, or a new one; its list is made at the first use */
static HELPER* helper_record()
{
	HELPER* h = NULL;
	HELPER** l;
	while (InterlockedExchange(&helper_lock, 1))
		Sleep(1);
	if (helper_index < 0)
		helper_index = kexPsAllocIndex();
	l = helper_index < 0 ? NULL : helper_list();
	if (!l && helper_index >= 0)
	{
		l = (HELPER**) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*l));
		if (l)
			kexPsSetValue(helper_index, l);
	}
	if (l)
	{
		for (h = *l ; h && h->used ; h = h->next)
			;
		if (!h)
		{
			h = (HELPER*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*h));
			if (h)
			{
				h->next = *l;
				*l = h;
			}
		}
		if (h)
			h->used = 1;
	}
	InterlockedExchange(&helper_lock, 0);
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
	DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h->owner, 0, FALSE,
			DUPLICATE_SAME_ACCESS);
	t = CreateThread(NULL, 0, helper_start, h, 0, &tid);
	if (t)
		h->tid = tid;
	else
	{
		if (h->owner)
			CloseHandle(h->owner);
		h->owner = NULL;
		InterlockedExchange((LONG*) &h->used, 0);
	}
	return t;
}

/* Called by a helper thread only. It also waits for a thread of the program, so nothing is polled; the look at the thread
 * count every 500 ms is only for a thread that could not be opened. */
DWORD kexHelperWait(HANDLE wake, DWORD ms)
{
	DWORD tid = GetCurrentThreadId(), start = GetTickCount(), r;
	HELPER** l = helper_list();
	HELPER* h = l ? *l : NULL;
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
		HANDLE w[2];
		int n = 0;
		if (h->owner)
			w[n++] = h->owner;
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
			Sleep(20);           /* its thread record goes a moment after its handle is signalled */
			h->owner = own_thread();
			continue;
		}
		if (wake && r == WAIT_OBJECT_0 + n - 1)
			return WAIT_OBJECT_0;
		if (r != WAIT_TIMEOUT)
			return r;
		if (ms != INFINITE && GetTickCount() - start >= ms)
			return WAIT_TIMEOUT;
	}
}
