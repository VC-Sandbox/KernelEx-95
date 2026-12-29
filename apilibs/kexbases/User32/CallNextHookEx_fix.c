/*
 *  KernelEx
 *  Copyright (C) 2026, the KernelEx-95 authors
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

/*
 * CallNextHookEx: the hook after the one that runs
 *
 * NT ignores the handle a hook procedure passes and goes on after the hook that runs. Windows 95 and 98 go on after
 * the handle. When two programs install the same procedure and it always passes the newest handle (Office's text input
 * library MSCTF.DLL does), the older hook is called again and again until the stack is full: CTFMON.EXE crashed at
 * almost every start of an Office program.
 *
 * So the calls of a thread that have not returned yet are remembered. When the same handle comes with the same event
 * once more, and the hook that call reached has the same procedure as the handle's, the caller is not the handle's hook
 * but that one, and the call goes on after it. Every other call goes to the system unchanged: another procedure that
 * passes its own handle, also when it sees an equal event inside the first one, is right.
 */

#include <windows.h>
#include <string.h>
#include "thuni_layer.h"

/* USER's record of a hook, the same on Windows 95 and 98 SE (read from both). A handle is 'HK' and its offset. */
#define HOOK_MAGIC 0x4B48
typedef struct
{
	WORD magic;
	WORD next;		/* offset of the next hook, 0 at the end */
	short type;		/* WH_... */
	WORD module;
	WORD queue;		/* 0: a hook for all programs. After the last hook of a thread come the hooks for all programs */
	WORD unknown[5];
	DWORD entry;		/* the 16-bit entry made for the procedure, see hook_proc */
} hook_rec;

static const hook_rec* hook_of(HHOOK h)
{
	const hook_rec* r;
	if (HIWORD(h) != HOOK_MAGIC || !g_UserBase || LOWORD(h) > 0xFFE0)
		return NULL;
	r = (const hook_rec*) (g_UserBase + LOWORD(h));
	return !IsBadReadPtr(r, sizeof(*r)) && r->magic == HOOK_MAGIC ? r : NULL;
}

/* the procedure of a hook. USER keeps a 16-bit entry, one for each procedure, type and program that installed it; it
 * starts with "push dword <procedure>" on Windows 95 and 98 SE. 0 when it looks different (a 16-bit hook). */
static DWORD hook_proc(const hook_rec* r)
{
	const BYTE* p = r->entry ? (const BYTE*) MapSL(r->entry) : NULL;
	return p && !IsBadReadPtr(p, 6) && p[0] == 0x66 && p[1] == 0x68 ? *(const DWORD*) (p + 2) : 0;
}

typedef struct call_t
{
	DWORD magic;
	struct call_t* outer;	/* the call this one runs inside of */
	HHOOK given;		/* the handle the procedure passed */
	HHOOK from;		/* the hook the system went on after */
	int code;
	WPARAM wp;
	LPARAM lp;
	DWORD key[3];		/* what the event is about, see event_key */
} call;
#define CALL_MAGIC 0x4B434E48

/* open calls by thread; the records themselves are on the threads' stacks */
#define THREADS 128
static struct { LONG tid; call* top; } open_calls[THREADS];

/* lParam often points to a copy of the event made anew for each hook: compare what does not change */
static void event_key(int type, int code, LPARAM lp, DWORD* key)
{
	const DWORD* p = (const DWORD*) lp;
	int from = 0, n = 0;
	key[0] = key[1] = key[2] = 0;
	switch (type)
	{
	case WH_CALLWNDPROC: from = 1; n = 3; break;		/* wParam, message, window (not lParam) */
	case WH_CALLWNDPROCRET: from = 2; n = 3; break;		/* the same, after lResult */
	case WH_GETMESSAGE: case WH_MSGFILTER: case WH_SYSMSGFILTER: case WH_MOUSE: n = 3; break;
	case WH_CBT:
		if (code == HCBT_CREATEWND)
			return;					/* wParam, the new window, is enough */
		if (code == HCBT_ACTIVATE || code == HCBT_MOVESIZE || code == HCBT_CLICKSKIPPED)
			n = 2;
		break;
	}
	if (!n)
		key[0] = (DWORD) lp;
	else if (!IsBadReadPtr(p + from, n * sizeof(DWORD)))
		memcpy(key, p + from, n * sizeof(DWORD));
}

/* MAKE_EXPORT CallNextHookEx_fix=CallNextHookEx */
LRESULT WINAPI CallNextHookEx_fix(HHOOK hook, int code, WPARAM wp, LPARAM lp)
{
	const hook_rec* r = hook_of(hook);
	LONG tid = (LONG) GetCurrentThreadId();
	call me, *c;
	LRESULT ret;
	int i, slot = -1;

	if (!r || code < 0)
		return CallNextHookEx(hook, code, wp, lp);
	for (i = 0; i < THREADS && slot < 0; i++)
		if (open_calls[i].tid == tid)
			slot = i;
	for (i = 0; i < THREADS && slot < 0; i++)
		if (!open_calls[i].tid && !InterlockedCompareExchange(&open_calls[i].tid, tid, 0))
		{
			open_calls[i].top = NULL;
			slot = i;
		}
	if (slot < 0)
		return CallNextHookEx(hook, code, wp, lp);

	me.magic = CALL_MAGIC;
	me.given = me.from = hook;
	me.code = code;
	me.wp = wp;
	me.lp = lp;
	event_key(r->type, code, lp, me.key);
	/* calls left by an exception lie below this one on the stack, or were overwritten */
	c = open_calls[slot].top;
	while (c && c <= &me)
		c = NULL;
	if (c && (IsBadReadPtr(c, sizeof(*c)) || c->magic != CALL_MAGIC))
		c = NULL;
	me.outer = c;
	for (; c > &me && !IsBadReadPtr(c, sizeof(*c)) && c->magic == CALL_MAGIC; c = c->outer)
		if (c->given == hook && c->code == code && c->wp == wp && !memcmp(c->key, me.key, sizeof(me.key)))
		{
			/* the same event again: which hook did that call reach? */
			const hook_rec* f = hook_of(c->from);
			HHOOK reached = f && f->next ? (HHOOK) MAKELONG(f->next, HOOK_MAGIC) : NULL;
			f = reached ? hook_of(reached) : NULL;
			if (f && hook_proc(f) && hook_proc(f) == hook_proc(r))
				me.from = reached;
			break;
		}
	open_calls[slot].top = &me;
	ret = CallNextHookEx(me.from, code, wp, lp);
	me.magic = 0;
	open_calls[slot].top = me.outer;
	if (!me.outer)
		InterlockedExchange(&open_calls[slot].tid, 0);
	return ret;
}
