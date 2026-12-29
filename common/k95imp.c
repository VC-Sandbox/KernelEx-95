/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  kexbases.dll and kexbasen.dll call a few functions that Windows 98 added to KERNEL32 and USER32. Windows 95
 *  (KERNEL32/USER32 4.00.950-1111) does not export them, so with static imports the loader refuses both DLLs
 *  (LoadLibrary error 31; found with tools on the 95 system DLLs and in the VM). This file defines those imports
 *  itself - the function symbol (_Name@N, used where an API table takes the address) and the import pointer
 *  (__imp__Name@N, used by calls) - so the import libraries are not used for them. Each one binds to the real
 *  function on first use; on Windows 98/ME that is always found and nothing changes. On Windows 95 a fallback
 *  runs: a 95 implementation where one is simple and safe, otherwise a clean failure with
 *  ERROR_CALL_NOT_IMPLEMENTED, as on a system without the feature.
 *
 *  Windows 95 fallbacks:
 *    GetFileAttributesExA  FindFirstFileA (GetFileAttributesA for roots)    implemented
 *    GetLongPathNameA      FindFirstFileA per path component                implemented
 *    GetAncestor           GetParent / GetWindowLong(GWL_STYLE) walk         implemented
 *    RealGetWindowClass    GetClassNameA                                    implemented
 *    MsgWaitForMultipleObjectsEx  MsgWaitForMultipleObjects; alertable in slices  implemented
 *    K32_RtlNtStatusToDosError    common NTSTATUS codes, else 317           implemented
 *    IsDebuggerPresent     PDB+54h debuggee context, as Windows 98 reads it  implemented
 *    InterlockedCompareExchange, InterlockedExchangeAdd  lock cmpxchg / xadd implemented
 *    CreateWaitableTimerA, OpenWaitableTimerA, SetWaitableTimer, CancelWaitableTimer
 *                          an event + a per-process timer thread           implemented
 *    CreateFiber           kexbases: k95/k95_fiber.c
 *    GetAltTabInfo, SetWinEventHook, UnhookWinEvent    fail, unless Microsoft's Active Accessibility 1.2.3 is installed
 *  For programs (only through the Windows 95 API tables, see tools/k95gen.py): the monitor API for the one
 *  display, SendInput, TrackMouseEvent (COMCTL32), GetCursorInfo, GetWindowInfo, GetGUIThreadInfo, FlashWindowEx,
 *  AnimateWindow, InSendMessageEx, RealChildWindowFromPoint, GetWindowModuleFileNameA, NotifyWinEvent,
 *  BroadcastSystemMessageA, EnumDisplayDevicesA, EnumDisplaySettingsExA, ChangeDisplaySettingsExA,
 *  IsSystemResumeAutomatic, GetDevicePowerState, RequestWakeupLatency, CancelIo,
 *  GetCPInfoExA.
 */

#include <windows.h>
#include <string.h>
#include "kexcoresdk.h"

/* kexGetProcAddress: Windows' own function. The normal GetProcAddress answers with KernelEx's replacement - the very
 * function that asks - in a process that has not loaded this DLL (k95.h), and the answer is kept for every process. */
static FARPROC k95_bind(const char* dll, const char* name)
{
	HMODULE h = GetModuleHandleA(dll);
	return h ? kexGetProcAddress(h, name) : NULL;
}

/* K95IMP(ret, name, N, params, args): defines k95_name (symbol _name@N), its import pointer, and the binding;
 * the body after the macro is the Windows 95 fallback. The binding keeps the caller's last error (a failed
 * GetProcAddress would leave 127 behind, which Windows 98's own function never does). */
#define K95IMP(dll, ret, name, N, params, args) \
	static ret WINAPI k95_fb_##name params; \
	ret WINAPI k95_##name params __asm__("_" #name "@" #N); \
	void* k95_imp_##name __asm__("__imp__" #name "@" #N) = (void*) k95_##name; \
	ret WINAPI k95_##name params \
	{ \
		static FARPROC real; \
		static BOOL tried; \
		if (!tried) { DWORD e_ = GetLastError(); real = k95_bind(dll, #name); tried = TRUE; SetLastError(e_); } \
		if (real) return ((ret (WINAPI*) params) real) args; \
		return k95_fb_##name args; \
	} \
	static ret WINAPI k95_fb_##name params

/* the same for a function Microsoft's Active Accessibility 1.2.3 adds to 95's USER32 but which works differently from 98's:
 * on 95 the body below is always used (tools/k95gen.py marks its table entry 'o') */
static BOOL k95_on_95(void);
#define K95IMPO(dll, ret, name, N, params, args) \
	static ret WINAPI k95_fb_##name params; \
	ret WINAPI k95_##name params __asm__("_" #name "@" #N); \
	void* k95_imp_##name __asm__("__imp__" #name "@" #N) = (void*) k95_##name; \
	ret WINAPI k95_##name params \
	{ \
		static FARPROC real; \
		static BOOL tried; \
		if (!tried && k95_on_95()) tried = TRUE; \
		if (!tried) { DWORD e_ = GetLastError(); real = k95_bind(dll, #name); tried = TRUE; SetLastError(e_); } \
		if (real) return ((ret (WINAPI*) params) real) args; \
		return k95_fb_##name args; \
	} \
	static ret WINAPI k95_fb_##name params

static void not_implemented(void)
{
	SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
}

/******************************** KERNEL32 ********************************/

/* set by kexbases (k95/k95_fiber.c); kexbasen uses no fibers */
LPVOID (WINAPI* k95_create_fiber)(DWORD, LPFIBER_START_ROUTINE, LPVOID);

K95IMP("KERNEL32", LPVOID, CreateFiber, 12,
		(DWORD dwStackSize, LPFIBER_START_ROUTINE lpStartAddress, LPVOID lpParameter),
		(dwStackSize, lpStartAddress, lpParameter))
{
	if (k95_create_fiber)
		return k95_create_fiber(dwStackSize, lpStartAddress, lpParameter);
	not_implemented();
	return NULL;
}

K95IMP("KERNEL32", BOOL, GetFileAttributesExA, 12,
		(LPCSTR lpFileName, GET_FILEEX_INFO_LEVELS fInfoLevelId, LPVOID lpFileInformation),
		(lpFileName, fInfoLevelId, lpFileInformation))
{
	WIN32_FILE_ATTRIBUTE_DATA* fad = (WIN32_FILE_ATTRIBUTE_DATA*) lpFileInformation;
	WIN32_FIND_DATAA fd;
	HANDLE h;
	DWORD attr;

	if (fInfoLevelId != GetFileExInfoStandard || !lpFileInformation || !lpFileName)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (strpbrk(lpFileName, "*?"))
	{
		SetLastError(ERROR_INVALID_NAME);
		return FALSE;
	}
	/* existence and attributes first: FindFirstFile cannot see roots like C:\ */
	attr = GetFileAttributesA(lpFileName);
	if (attr == 0xFFFFFFFF)
		return FALSE;
	memset(fad, 0, sizeof(*fad));
	fad->dwFileAttributes = attr;
	h = FindFirstFileA(lpFileName, &fd);
	if (h != INVALID_HANDLE_VALUE)
	{
		FindClose(h);
		fad->dwFileAttributes = fd.dwFileAttributes;
		fad->ftCreationTime = fd.ftCreationTime;
		fad->ftLastAccessTime = fd.ftLastAccessTime;
		fad->ftLastWriteTime = fd.ftLastWriteTime;
		fad->nFileSizeHigh = fd.nFileSizeHigh;
		fad->nFileSizeLow = fd.nFileSizeLow;
	}
	SetLastError(NO_ERROR);
	return TRUE;
}

/* length of the root part that is kept as given: "X:\", "X:", "\\server\share\" or "\" */
static int path_root_len(const char* p)
{
	if (p[0] && p[1] == ':')
		return (p[2] == '\\' || p[2] == '/') ? 3 : 2;
	if ((p[0] == '\\' || p[0] == '/') && (p[1] == '\\' || p[1] == '/'))
	{
		int n = 2, seps = 0;
		while (p[n] && seps < 2)
		{
			if (p[n] == '\\' || p[n] == '/')
				seps++;
			n++;
		}
		return n;
	}
	if (p[0] == '\\' || p[0] == '/')
		return 1;
	return 0;
}

K95IMP("KERNEL32", DWORD, GetLongPathNameA, 12,
		(LPCSTR lpszShortPath, LPSTR lpszLongPath, DWORD cchBuffer),
		(lpszShortPath, lpszLongPath, cchBuffer))
{
	char out[MAX_PATH * 2];
	const char* in;
	int len, root;

	if (!lpszShortPath)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if (GetFileAttributesA(lpszShortPath) == 0xFFFFFFFF)
		return 0; /* last error from GetFileAttributes */
	if (lstrlenA(lpszShortPath) >= MAX_PATH)
	{
		SetLastError(ERROR_FILENAME_EXCED_RANGE);
		return 0;
	}
	root = path_root_len(lpszShortPath);
	memcpy(out, lpszShortPath, root);
	len = root;
	in = lpszShortPath + root;
	while (*in)
	{
		const char* end = in;
		int clen;
		while (*end && *end != '\\' && *end != '/')
			end++;
		clen = (int) (end - in);
		if (clen && !(clen == 1 && in[0] == '.') && !(clen == 2 && in[0] == '.' && in[1] == '.'))
		{
			WIN32_FIND_DATAA fd;
			HANDLE h;
			memcpy(out + len, in, clen);
			out[len + clen] = 0;
			h = FindFirstFileA(out, &fd);
			if (h != INVALID_HANDLE_VALUE)
			{
				int flen = lstrlenA(fd.cFileName);
				FindClose(h);
				if (len + flen >= (int) sizeof(out) - 2)
				{
					SetLastError(ERROR_FILENAME_EXCED_RANGE);
					return 0;
				}
				memcpy(out + len, fd.cFileName, flen);
				clen = flen;
			}
		}
		else
			memcpy(out + len, in, clen);
		len += clen;
		if (*end)
			out[len++] = *end++;
		in = end;
	}
	out[len] = 0;
	if ((DWORD) len >= cchBuffer || !lpszLongPath)
		return len + 1;
	memcpy(lpszLongPath, out, len + 1);
	SetLastError(NO_ERROR);
	return len;
}

K95IMP("KERNEL32", DWORD, K32_RtlNtStatusToDosError, 4, (DWORD status), (status))
{
	switch (status)
	{
	case 0x00000000: return NO_ERROR;
	case 0xC0000002: return ERROR_INVALID_FUNCTION;       /* STATUS_NOT_IMPLEMENTED */
	case 0xC0000008: return ERROR_INVALID_HANDLE;
	case 0xC000000D: return ERROR_INVALID_PARAMETER;
	case 0xC0000017: return ERROR_NOT_ENOUGH_MEMORY;      /* STATUS_NO_MEMORY */
	case 0xC0000022: return ERROR_ACCESS_DENIED;
	case 0xC0000023: return ERROR_INSUFFICIENT_BUFFER;    /* STATUS_BUFFER_TOO_SMALL */
	case 0xC0000034: return ERROR_FILE_NOT_FOUND;         /* STATUS_OBJECT_NAME_NOT_FOUND */
	case 0xC00000BB: return ERROR_NOT_SUPPORTED;
	default: return ERROR_MR_MID_NOT_FOUND;
	}
}

/* Windows 98 returns whether the process has a debuggee context (PDB+54h); 95 keeps the same field there - both
 * KERNEL32s test it with identical code (proven in private/w95re notes) */
K95IMP("KERNEL32", BOOL, IsDebuggerPresent, 0, (void), ())
{
	BYTE* pdb;
	__asm__ volatile ("movl %%fs:0x30, %0" : "=r" (pdb));
	return *(DWORD*) (pdb + 0x54) != 0;
}

K95IMP("KERNEL32", LONG, InterlockedCompareExchange, 12,
		(LONG volatile* Destination, LONG Exchange, LONG Comperand), (Destination, Exchange, Comperand))
{
	return __sync_val_compare_and_swap(Destination, Comperand, Exchange);
}

K95IMP("KERNEL32", LONG, InterlockedExchangeAdd, 8, (LONG volatile* Addend, LONG Value), (Addend, Value))
{
	return __sync_fetch_and_add(Addend, Value);
}

/* Waitable timers (Windows 98 KERNEL32; Windows 95 has none). On 95 a timer is an event - so every wait function
 * takes it - and a per-process timer thread signals it at the due time, repeats periodic timers and queues the
 * completion routine as an APC to the thread that set the timer (as Windows 98 does). Timer state lives in KernelEx's
 * process storage: this DLL's data is shared by all processes. Closing a timer handle stops the timer
 * (k95_timer_closed, called by kexbases' CloseHandle on 95), so a handle value used again for another object is never
 * signalled by it. */
typedef struct k95_timer
{
	struct k95_timer* next;
	HANDLE ev;
	ULONGLONG due;             /* UTC, 100 ns units */
	LONG period;               /* ms, 0 = once */
	PTIMERAPCROUTINE apc;
	LPVOID apc_arg;
	HANDLE apc_thread;
	BOOL active;
	int idx;                   /* named timer: its entry in k95wt_names, else -1 */
	LONG gen;                  /* k95wt_names[idx].gen when this process set it */
} k95_timer;

/* a timer handle of this process with a name: its entry in k95wt_names */
typedef struct { HANDLE h; int idx; } k95_timer_name;

typedef struct
{
	CRITICAL_SECTION cs;
	HANDLE wake;
	HANDLE thread;
	k95_timer* list;
	k95_timer_name* names;     /* named timer handles of this process */
	int nnames, capnames;
	LONG* events;              /* bit (handle value): an event handle the program got from CreateEventA/OpenEventA */
	HANDLE lock;               /* the mutex that guards k95wt_names (all processes) */
} k95_timers;

/* Timer names (WTIMER; verify/k98wt.c, parity run 1). On 98 SE a waitable timer is an object of its own type: an
 * event or a mutex cannot be created or opened under a timer's name, nor a timer under theirs (NULL, last error 6),
 * Set/CancelWaitableTimer refuse an event (error 6), and a timer is one object for all processes - another
 * process's CancelWaitableTimer stops it. On 95 the timer is an event, so a timer named N is the event
 * K95WT_PREFIX N: N itself stays free, and the k95 API tables (k95_wtname.c) refuse N to the program's event and
 * mutex functions while that timer exists, and hand the other object types the prefixed name (95's own answer for
 * a name of another type, as before). An empty name is no name (95 and 98 SE alike: a new timer each time).
 * k95wt_names holds every named timer of the system - kexbases' data is shared by all processes - with a
 * generation that each SetWaitableTimer and CancelWaitableTimer on it, in any process, advances; a timer thread fires
 * a named timer only while the generation is still the one its own SetWaitableTimer took. Entries are freed
 * again when no event of that name exists any more (when the table is full). A name too long for the prefix, or a
 * handle duplicated into another process, keeps 95's behaviour (no cross-process cancel). */
#define K95WT_PREFIX "KEX95WT_"
#define K95WT_PLEN 8
#define K95WT_NAMES 64
#define K95WT_EVBITS 65536         /* handle values below 10000h are tracked (whatever their spacing) */
typedef struct { volatile LONG gen; char name[MAX_PATH]; } k95wt_name;
static k95wt_name k95wt_names[K95WT_NAMES];

typedef struct
{
	PTIMERAPCROUTINE apc;
	LPVOID arg;
	ULONGLONG when;
} k95_timer_apc_call;

static int k95_timers_index = -1;

static ULONGLONG k95_utc_now(void)
{
	FILETIME ft;
	GetSystemTimeAsFileTime(&ft);
	return ((ULONGLONG) ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

static void CALLBACK k95_timer_apc(ULONG_PTR p)
{
	k95_timer_apc_call* c = (k95_timer_apc_call*) p;
	c->apc(c->arg, (DWORD) c->when, (DWORD) (c->when >> 32));
	HeapFree(GetProcessHeap(), 0, c);
}

static DWORD WINAPI k95_timer_thread(LPVOID param)
{
	k95_timers* ts = (k95_timers*) param;
	for (;;)
	{
		DWORD wait = INFINITE;
		ULONGLONG now = k95_utc_now();
		k95_timer* t;
		EnterCriticalSection(&ts->cs);
		for (t = ts->list ; t ; t = t->next)
		{
			if (!t->active)
				continue;
			if (t->due <= now && t->idx >= 0 && k95wt_names[t->idx].gen != t->gen)
			{
				/* set again or cancelled since, here or in another process */
				t->active = FALSE;
				continue;
			}
			if (t->due <= now)
			{
				SetEvent(t->ev);
				if (t->apc && t->apc_thread)
				{
					k95_timer_apc_call* c = (k95_timer_apc_call*) HeapAlloc(GetProcessHeap(), 0, sizeof(*c));
					if (c)
					{
						c->apc = t->apc;
						c->arg = t->apc_arg;
						c->when = t->due;
						if (!QueueUserAPC(k95_timer_apc, t->apc_thread, (ULONG_PTR) c))
							HeapFree(GetProcessHeap(), 0, c);
					}
				}
				if (t->period > 0)
				{
					while (t->due <= now)
						t->due += (ULONGLONG) t->period * 10000;
				}
				else
					t->active = FALSE;
			}
			if (t->active)
			{
				ULONGLONG ms = (t->due - now + 9999) / 10000;
				if (ms < wait)
					wait = (DWORD) ms;
			}
		}
		LeaveCriticalSection(&ts->cs);
		WaitForSingleObject(ts->wake, wait);
	}
	return 0;
}

#include "kexcoresdk.h"

static LONG k95_timers_lock;       /* creating a process's block (as k95_get_proc) */

static k95_timers* k95_get_timers(BOOL create)
{
	k95_timers* ts;
	if (k95_timers_index < 0)
	{
		int i = kexPsAllocIndex();
		if (i < 0)
			return NULL;
		InterlockedCompareExchange((LONG*) &k95_timers_index, i, -1);
	}
	ts = (k95_timers*) kexPsGetValue(k95_timers_index);
	if (ts || !create)
		return ts;
	while (InterlockedExchange(&k95_timers_lock, 1))
		Sleep(1);
	ts = (k95_timers*) kexPsGetValue(k95_timers_index);
	if (!ts)
	{
		ts = (k95_timers*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*ts));
		if (ts)
		{
			InitializeCriticalSection(&ts->cs);
			ts->wake = CreateEventA(NULL, FALSE, FALSE, NULL);
			if (!ts->wake)
			{
				DeleteCriticalSection(&ts->cs);
				HeapFree(GetProcessHeap(), 0, ts);
				ts = NULL;
			}
			else
				kexPsSetValue(k95_timers_index, ts);
		}
	}
	InterlockedExchange(&k95_timers_lock, 0);
	return ts;
}

/* "K95WT_PREFIX name" for a timer name (FALSE: no name, a bad pointer, or too long - 95's answer then) */
static BOOL k95wt_prefixed(LPCSTR name, char* out)
{
	int n;
	if (!name || IsBadStringPtrA(name, MAX_PATH) || !name[0])
		return FALSE;
	n = lstrlenA(name);
	if (n + K95WT_PLEN >= MAX_PATH)
		return FALSE;
	memcpy(out, K95WT_PREFIX, K95WT_PLEN);
	memcpy(out + K95WT_PLEN, name, n + 1);
	return TRUE;
}

/* a timer named this exists (its event, under the prefixed name); the last error stays */
static BOOL k95wt_exists_p(const char* prefixed)
{
	DWORD e = GetLastError();
	HANDLE h = OpenEventA(SYNCHRONIZE, FALSE, prefixed);
	if (h)
		CloseHandle(h);
	SetLastError(e);
	return h != NULL;
}

/* an event, mutex, semaphore or file mapping has this name (the named objects 95 has); the last error stays */
static BOOL k95wt_other_object(LPCSTR name)
{
	DWORD e = GetLastError();
	HANDLE h = OpenEventA(SYNCHRONIZE, FALSE, name);
	if (!h)
		h = OpenMutexA(SYNCHRONIZE, FALSE, name);
	if (!h)
		h = OpenSemaphoreA(SYNCHRONIZE, FALSE, name);
	if (!h)
		h = OpenFileMappingA(FILE_MAP_READ, FALSE, name);
	if (h)
		CloseHandle(h);
	SetLastError(e);
	return h != NULL;
}

/* names compare exactly (byte for byte) */
static BOOL k95wt_same(const char* a, const char* b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

/* k95wt_names entry of a timer name (created when add), or -1; the system-wide table is guarded by a mutex */
static int k95wt_lookup(k95_timers* ts, LPCSTR name, BOOL add)
{
	int i, r = -1, fr = -1;
	DWORD e = GetLastError();
	if (!ts->lock)
	{
		HANDLE m = CreateMutexA(NULL, FALSE, "KEX95-WT-LOCK");
		if (!m)
		{
			SetLastError(e);
			return -1;
		}
		if (InterlockedCompareExchange((LONG*) &ts->lock, (LONG) m, 0) != 0)
			CloseHandle(m);
	}
	if (WaitForSingleObject(ts->lock, 5000) == WAIT_TIMEOUT)
	{
		SetLastError(e);
		return -1;
	}
	for (i = 0 ; i < K95WT_NAMES ; i++)
	{
		if (!k95wt_names[i].name[0])
		{
			if (fr < 0)
				fr = i;
		}
		else if (k95wt_same(k95wt_names[i].name, name))
		{
			r = i;
			break;
		}
	}
	if (r < 0 && add && fr < 0)
	{
		/* full: free the entries whose timer no longer exists anywhere */
		char p[MAX_PATH];
		for (i = 0 ; i < K95WT_NAMES ; i++)
			if (k95wt_prefixed(k95wt_names[i].name, p) && !k95wt_exists_p(p))
			{
				k95wt_names[i].name[0] = 0;
				if (fr < 0)
					fr = i;
			}
	}
	if (r < 0 && add && fr >= 0)
	{
		lstrcpyA(k95wt_names[fr].name, name);
		r = fr;
	}
	ReleaseMutex(ts->lock);
	SetLastError(e);
	return r;
}

/* the k95wt_names entry of a handle of this process, or -1 (ts->cs held) */
static int k95wt_handle_idx(k95_timers* ts, HANDLE h)
{
	int i;
	for (i = 0 ; i < ts->nnames ; i++)
		if (ts->names[i].h == h)
			return ts->names[i].idx;
	return -1;
}

/* a handle of this process names a timer (idx >= 0) or is no named timer (any idx < 0) any more */
static void k95wt_set_handle(k95_timers* ts, HANDLE h, int idx)
{
	int i;
	EnterCriticalSection(&ts->cs);
	for (i = 0 ; i < ts->nnames && ts->names[i].h != h ; i++);
	if (i < ts->nnames)
	{
		if (idx >= 0)
			ts->names[i].idx = idx;
		else
			ts->names[i] = ts->names[--ts->nnames];
	}
	else if (idx >= 0)
	{
		if (ts->nnames == ts->capnames)
		{
			int cap = ts->capnames ? ts->capnames * 2 : 16;
			k95_timer_name* n = (k95_timer_name*) (ts->names ?
					HeapReAlloc(GetProcessHeap(), 0, ts->names, cap * sizeof(*n)) :
					HeapAlloc(GetProcessHeap(), 0, cap * sizeof(*n)));
			if (n)
			{
				ts->names = n;
				ts->capnames = cap;
			}
		}
		if (ts->nnames < ts->capnames)
		{
			ts->names[ts->nnames].h = h;
			ts->names[ts->nnames].idx = idx;
			ts->nnames++;
		}
	}
	LeaveCriticalSection(&ts->cs);
}

/* the event-handle bits of this process (created on first use, with add) */
static LONG* k95wt_events(k95_timers* ts, BOOL add)
{
	LONG* b = ts->events;
	if (!b && add)
	{
		b = (LONG*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, K95WT_EVBITS / 8);
		if (b && InterlockedCompareExchange((LONG*) &ts->events, (LONG) b, 0) != 0)
		{
			HeapFree(GetProcessHeap(), 0, b);
			b = ts->events;
		}
	}
	return b;
}

/* kexbases' k95 tables (apilibs/kexbases/k95/k95_wtname.c), Windows 95 only: a handle is an event the program got
 * from CreateEventA/OpenEventA (SetWaitableTimer and CancelWaitableTimer refuse it), or no longer one */
extern "C" void k95_wt_event(HANDLE h, BOOL is_event)
{
	DWORD v = (DWORD) h, e = GetLastError();
	k95_timers* ts;
	LONG* b;
	if (v >= K95WT_EVBITS || (ts = k95_get_timers(is_event)) == NULL ||
			(b = k95wt_events(ts, is_event)) == NULL)
	{
		SetLastError(e);
		return;
	}
	if (is_event)
		__sync_fetch_and_or(&b[v / 32], (LONG) (1u << (v % 32)));
	else
		__sync_fetch_and_and(&b[v / 32], (LONG) ~(1u << (v % 32)));
	SetLastError(e);
}

static BOOL k95wt_is_event(HANDLE h)
{
	DWORD v = (DWORD) h;
	k95_timers* ts;
	if (v >= K95WT_EVBITS || (ts = k95_get_timers(FALSE)) == NULL || !ts->events)
		return FALSE;
	return (ts->events[v / 32] >> (v % 32)) & 1;
}

/* a timer named this exists (k95_wtname.c: the program's event and mutex functions refuse the name); prefixed gets
 * the timer's own name */
extern "C" BOOL k95_wt_timer_named(LPCSTR name, char* prefixed)
{
	return k95wt_prefixed(name, prefixed) && k95wt_exists_p(prefixed);
}

/* DuplicateHandle within this process (k95_wtname.c): the copy is what the original is; with
 * DUPLICATE_CLOSE_SOURCE the timer goes on under the copy (98 SE: the object lives while a handle does) */
extern "C" void k95_wt_duplicated(HANDLE src, HANDLE dst, BOOL close_src)
{
	k95_timers* ts = k95_get_timers(FALSE);
	k95_timer* t;
	int idx;
	if (!ts)
		return;
	k95_wt_event(dst, k95wt_is_event(src));
	EnterCriticalSection(&ts->cs);
	idx = k95wt_handle_idx(ts, src);
	if (close_src)
		for (t = ts->list ; t ; t = t->next)
			if (t->ev == src)
				t->ev = dst;
	LeaveCriticalSection(&ts->cs);
	k95wt_set_handle(ts, dst, idx);
	if (close_src)
	{
		k95_wt_event(src, FALSE);
		k95wt_set_handle(ts, src, -1);
	}
}

/* a timer handle this process got: no event any more (its value may have been one before), and its name */
static void k95wt_remember(HANDLE h, LPCSTR name)
{
	k95_timers* ts = k95_get_timers(TRUE);
	if (!ts)
		return;
	k95_wt_event(h, FALSE);
	k95wt_set_handle(ts, h, name ? k95wt_lookup(ts, name, TRUE) : -1);
}

K95IMP("KERNEL32", HANDLE, CreateWaitableTimerA, 12,
		(LPSECURITY_ATTRIBUTES lpTimerAttributes, BOOL bManualReset, LPCSTR lpTimerName),
		(lpTimerAttributes, bManualReset, lpTimerName))
{
	/* a manual-reset timer stays signalled like a manual-reset event; a synchronization timer releases one waiter */
	char p[MAX_PATH];
	HANDLE h;
	BOOL named = k95wt_prefixed(lpTimerName, p);
	if (named && !k95wt_exists_p(p) && k95wt_other_object(lpTimerName))
	{
		/* 98 SE: the name of an event or a mutex -> NULL, last error 6 (verify/k98wt.c) */
		SetLastError(ERROR_INVALID_HANDLE);
		return NULL;
	}
	h = CreateEventA(lpTimerAttributes, bManualReset, FALSE, named ? p : lpTimerName);
	if (h)
	{
		DWORD e = GetLastError();
		k95wt_remember(h, named ? lpTimerName : NULL);
		SetLastError(e);
	}
	return h;
}

K95IMP("KERNEL32", HANDLE, OpenWaitableTimerA, 12,
		(DWORD dwDesiredAccess, BOOL bInheritHandle, LPCSTR lpTimerName),
		(dwDesiredAccess, bInheritHandle, lpTimerName))
{
	/* TIMER_* access bits are the EVENT_* ones */
	char p[MAX_PATH];
	HANDLE h;
	BOOL named = k95wt_prefixed(lpTimerName, p);
	h = OpenEventA(dwDesiredAccess, bInheritHandle, named ? p : lpTimerName);
	if (h)
	{
		DWORD e = GetLastError();
		k95wt_remember(h, named ? lpTimerName : NULL);
		SetLastError(e);
	}
	else if (named && k95wt_other_object(lpTimerName))
		SetLastError(ERROR_INVALID_HANDLE);   /* 98 SE: the name of an event -> NULL, last error 6 */
	return h;
}

K95IMP("KERNEL32", BOOL, SetWaitableTimer, 24,
		(HANDLE hTimer, const LARGE_INTEGER* pDueTime, LONG lPeriod, PTIMERAPCROUTINE pfnCompletionRoutine,
		 LPVOID lpArgToCompletionRoutine, BOOL fResume),
		(hTimer, pDueTime, lPeriod, pfnCompletionRoutine, lpArgToCompletionRoutine, fResume))
{
	k95_timers* ts;
	k95_timer* t;
	ULONGLONG due;

	if (!pDueTime || lPeriod < 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (k95wt_is_event(hTimer))
	{
		/* 98 SE: an event is no timer (verify/k98wt.c) */
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!ResetEvent(hTimer)) /* setting a timer clears its signalled state; not a handle: as 98 (WTIMER, reasoned) */
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	ts = k95_get_timers(TRUE);
	if (!ts)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	due = pDueTime->QuadPart < 0 ? k95_utc_now() + (ULONGLONG) -pDueTime->QuadPart : (ULONGLONG) pDueTime->QuadPart;

	EnterCriticalSection(&ts->cs);
	for (t = ts->list ; t && t->ev != hTimer ; t = t->next);
	if (!t)   /* the entry of a closed timer is used again */
		for (t = ts->list ; t && t->ev ; t = t->next);
	if (t && !t->ev)
		t->ev = hTimer;
	if (!t)
	{
		t = (k95_timer*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*t));
		if (!t)
		{
			LeaveCriticalSection(&ts->cs);
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return FALSE;
		}
		t->ev = hTimer;
		t->next = ts->list;
		ts->list = t;
	}
	if (t->apc_thread)
		CloseHandle(t->apc_thread);
	t->apc_thread = NULL;
	if (pfnCompletionRoutine)
		DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &t->apc_thread, 0, FALSE,
				DUPLICATE_SAME_ACCESS);
	t->due = due;
	t->period = lPeriod;
	t->apc = pfnCompletionRoutine;
	t->apc_arg = lpArgToCompletionRoutine;
	t->idx = k95wt_handle_idx(ts, hTimer);
	t->gen = t->idx >= 0 ? InterlockedIncrement((LONG*) &k95wt_names[t->idx].gen) : 0;
	t->active = TRUE;
	if (!ts->thread)
	{
		DWORD tid;
		ts->thread = CreateThread(NULL, 0, k95_timer_thread, ts, 0, &tid);
	}
	LeaveCriticalSection(&ts->cs);
	SetEvent(ts->wake);
	if (!ts->thread)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	/* no resume from suspend; fResume TRUE still succeeds with last error 0 (98 SE, verify/k98wt.c, parity run 1) */
	SetLastError(NO_ERROR);
	return TRUE;
}

K95IMP("KERNEL32", BOOL, CancelWaitableTimer, 4, (HANDLE hTimer), (hTimer))
{
	k95_timers* ts = k95_get_timers(FALSE);
	k95_timer* t;
	HANDLE dup;
	/* a value that is no handle fails, as on 98 (WTIMER, reasoned: ERROR_INVALID_HANDLE); DuplicateHandle tests it
	 * without touching the timer's state (a wait would consume a synchronization timer's signal); the pseudo
	 * handles of the current process and thread (-1, -2) are no timers */
	if (hTimer == (HANDLE) -1 || hTimer == (HANDLE) -2 || k95wt_is_event(hTimer) ||
			!DuplicateHandle(GetCurrentProcess(), hTimer, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS))
	{
		SetLastError(ERROR_INVALID_HANDLE);   /* an event: 98 SE (verify/k98wt.c) */
		return FALSE;
	}
	CloseHandle(dup);
	if (ts)
	{
		int idx;
		EnterCriticalSection(&ts->cs);
		for (t = ts->list ; t ; t = t->next)
			if (t->ev == hTimer)
				t->active = FALSE;
		/* a named timer stops in every process that set it (98 SE: one object; verify/k98wt.c, a child cancels) */
		idx = k95wt_handle_idx(ts, hTimer);
		if (idx >= 0)
			InterlockedIncrement((LONG*) &k95wt_names[idx].gen);
		LeaveCriticalSection(&ts->cs);
	}
	return TRUE;
}


/* CloseHandle of a timer handle (kexbases' CloseHandle for programs on Windows 95, k95_kernel32.c, calls this before
 * closing): the timer stops - nothing is signalled through a handle value that may be given to another object next,
 * and no completion routine of a closed timer runs (98 destroys a timer with its last handle). A timer that still has
 * another handle (DuplicateHandle) stops too: 95's handles cannot be compared, a limit of this design. */
extern "C" void k95_timer_closed(HANDLE h)
{
	k95_timers* ts = k95_timers_index < 0 ? NULL : (k95_timers*) kexPsGetValue(k95_timers_index);
	k95_timer* t;
	if (!ts)
		return;
	k95_wt_event(h, FALSE);         /* the value may be given to another object next */
	k95wt_set_handle(ts, h, -1);
	EnterCriticalSection(&ts->cs);
	for (t = ts->list ; t ; t = t->next)
		if (t->ev == h)
		{
			t->active = FALSE;
			t->ev = NULL;
			if (t->apc_thread)
				CloseHandle(t->apc_thread);
			t->apc_thread = NULL;
		}
	LeaveCriticalSection(&ts->cs);
}

/* ---- power: Windows 95 cannot report or request these; the answers of a system without those features ---- */
/* SetThreadExecutionState for programs on 95: apilibs/kexbases/k95/k95_kernel32.c (per-thread state, idle reset) */

K95IMP("KERNEL32", BOOL, IsSystemResumeAutomatic, 0, (void), ())
{
	return FALSE;
}

K95IMP("KERNEL32", BOOL, GetDevicePowerState, 8, (HANDLE hDevice, BOOL* pfOn), (hDevice, pfOn))
{
	if (!pfOn)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*pfOn = TRUE;
	return TRUE;
}

K95IMP("KERNEL32", BOOL, RequestWakeupLatency, 4, (LATENCY_TIME latency), (latency))
{
	return TRUE;
}

/* no overlapped file I/O on 95, so there is nothing pending to cancel */
K95IMP("KERNEL32", BOOL, CancelIo, 4, (HANDLE hFile), (hFile))
{
	return TRUE;
}

/* GetCPInfoExA's CodePageName as Windows 98 SE writes it: whole strings from 98's own resources - the number, mostly
 * left-aligned in 6 columns (20000-20005 have one space more), then the name in parentheses. The strings are the code
 * page names in the string table of 98 SE's KERNEL32.DLL (read as data; they match every name verify/k98cpn.c logged
 * on 98 SE: "852   (OEM - Slovak Latin II)", "1250  (ANSI - Eastern Europe)", ...). 858, 10021, 21866 and 28605 are
 * not in 98's table (98 cannot install them); they carry the names Windows 2000 gives them. A code page without an
 * entry keeps the bare number. */
static const struct { WORD cp; const char* name; } k95_cp_names[] =
{
	{ 37, "37    (IBM EBCDIC - U.S./Canada)" }, { 437, "437   (OEM - United States)" },
	{ 500, "500   (IBM EBCDIC - International)" }, { 708, "708   (Arabic - ASMO)" },
	{ 720, "720   (Arabic - Transparent ASMO)" }, { 737, "737   (OEM - Greek 437G)" },
	{ 775, "775   (OEM - Baltic)" }, { 850, "850   (OEM - Multilingual Latin I)" },
	{ 852, "852   (OEM - Slovak Latin II)" }, { 855, "855   (OEM - Cyrillic)" }, { 857, "857   (OEM - Turkish)" },
	{ 858, "858   (OEM - Multilingual Latin I + Euro)" }, { 860, "860   (OEM - Portuguese)" },
	{ 861, "861   (OEM - Icelandic)" }, { 862, "862   (OEM - Hebrew)" }, { 863, "863   (OEM - Canadian French)" },
	{ 864, "864   (OEM - Arabic)" }, { 865, "865   (OEM - Nordic)" }, { 866, "866   (OEM - Russian)" },
	{ 869, "869   (OEM - Modern Greek)" }, { 870, "870   (IBM EBCDIC - Multilingual/ROECE (Latin-2))" },
	{ 874, "874   (ANSI/OEM - Thai)" }, { 875, "875   (IBM EBCDIC - Modern Greek)" },
	{ 932, "932   (ANSI/OEM - Japanese Shift-JIS)" }, { 936, "936   (ANSI/OEM - Simplified Chinese GBK)" },
	{ 949, "949   (ANSI/OEM - Korean Unified Hangul)" }, { 950, "950   (ANSI/OEM - Traditional Chinese Big5)" },
	{ 1026, "1026  (IBM EBCDIC - Turkish (Latin-5))" }, { 1250, "1250  (ANSI - Eastern Europe)" },
	{ 1251, "1251  (ANSI - Cyrillic)" }, { 1252, "1252  (ANSI - Latin I)" }, { 1253, "1253  (ANSI - Greek)" },
	{ 1254, "1254  (ANSI - Turkish)" }, { 1255, "1255  (ANSI - Hebrew)" }, { 1256, "1256  (ANSI - Arabic)" },
	{ 1257, "1257  (ANSI - Baltic)" }, { 1258, "1258  (ANSI/OEM - Viet Nam)" }, { 1361, "1361  (Korean - Johab)" },
	{ 10000, "10000 (MAC - Roman)" }, { 10001, "10001 (MAC - Japanese)" },
	{ 10002, "10002 (MAC - Traditional Chinese Big5)" }, { 10003, "10003 (MAC - Korean)" },
	{ 10004, "10004 (MAC - Arabic)" }, { 10005, "10005 (MAC - Hebrew)" }, { 10006, "10006 (MAC - Greek I)" },
	{ 10007, "10007 (MAC - Cyrillic)" }, { 10008, "10008 (MAC - Simplified Chinese GB 2312)" },
	{ 10010, "10010 (MAC - Romania)" }, { 10017, "10017 (MAC - Ukraine)" }, { 10021, "10021 (MAC - Thai)" },
	{ 10029, "10029 (MAC - Latin II)" }, { 10079, "10079 (MAC - Icelandic)" }, { 10081, "10081 (MAC - Turkish)" },
	{ 10082, "10082 (MAC - Croatia)" }, { 20000, "20000  (CNS - Taiwan)" }, { 20001, "20001  (TCA - Taiwan)" },
	{ 20002, "20002  (Eten - Taiwan)" }, { 20003, "20003  (IBM5550 - Taiwan)" },
	{ 20004, "20004  (TeleText - Taiwan)" }, { 20005, "20005  (Wang - Taiwan)" },
	{ 20105, "20105 (IA5 IRV International Alphabet No.5)" }, { 20106, "20106 (IA5 German)" },
	{ 20107, "20107 (IA5 Swedish)" }, { 20108, "20108 (IA5 Norwegian)" }, { 20127, "20127 (US-ASCII)" },
	{ 20261, "20261 (T.61)" }, { 20269, "20269 (ISO 6937 Non-Spacing Accent)" },
	{ 20273, "20273 (IBM EBCDIC - Germany)" }, { 20277, "20277 (IBM EBCDIC - Denmark/Norway)" },
	{ 20278, "20278 (IBM EBCDIC - Finland/Sweden)" }, { 20280, "20280 (IBM EBCDIC - Italy)" },
	{ 20284, "20284 (IBM EBCDIC - Latin America/Spain)" }, { 20285, "20285 (IBM EBCDIC - United Kingdom)" },
	{ 20290, "20290 (IBM EBCDIC - Japanese Katakana Extended)" }, { 20297, "20297 (IBM EBCDIC - France)" },
	{ 20420, "20420 (IBM EBCDIC - Arabic)" }, { 20423, "20423 (IBM EBCDIC - Greek)" },
	{ 20424, "20424 (IBM EBCDIC - Hebrew)" }, { 20833, "20833 (IBM EBCDIC - Korean Extended)" },
	{ 20838, "20838 (IBM EBCDIC - Thai)" }, { 20866, "20866 (Russian - KOI8)" },
	{ 20871, "20871 (IBM EBCDIC - Icelandic)" }, { 20880, "20880 (IBM EBCDIC - Cyrillic (Russian))" },
	{ 20905, "20905 (IBM EBCDIC - Turkish)" }, { 21025, "21025 (IBM EBCDIC - Cyrillic (Serbian, Bulgarian))" },
	{ 21027, "21027 (Ext Alpha Lowercase)" }, { 21866, "21866 (Ukrainian - KOI8-U)" },
	{ 28591, "28591 (ISO 8859-1 Latin I)" }, { 28592, "28592 (ISO 8859-2 Eastern Europe)" },
	{ 28593, "28593 (ISO 8859-3 Turkish)" }, { 28594, "28594 (ISO 8859-4 Baltic)" },
	{ 28595, "28595 (ISO 8859-5 Cyrillic)" }, { 28596, "28596 (ISO 8859-6 Arabic)" },
	{ 28597, "28597 (ISO 8859-7 Greek)" }, { 28598, "28598 (ISO 8859-8 Hebrew)" },
	{ 28599, "28599 (ISO 8859-9 Latin 5)" }, { 28605, "28605 (ISO 8859-15 Latin 9)" }, { 29001, "29001 (Europa 3)" }
};

/* also used by kexbases' GetCPInfoExA for the code pages KernelEx adds on Windows 95 (k95_kernel32.c) */
extern "C" void k95_cp_name(char* out, UINT cp);
extern "C" void k95_cp_name(char* out, UINT cp)
{
	int i;
	for (i = 0 ; i < (int) (sizeof(k95_cp_names) / sizeof(k95_cp_names[0])) ; i++)
		if (k95_cp_names[i].cp == cp)
		{
			lstrcpyA(out, k95_cp_names[i].name);
			return;
		}
	wsprintfA(out, "%u", cp);
}

K95IMP("KERNEL32", BOOL, GetCPInfoExA, 12, (UINT CodePage, DWORD dwFlags, LPCPINFOEXA lpCPInfoEx),
		(CodePage, dwFlags, lpCPInfoEx))
{
	/* as Windows 98 SE (measured, verify/k98utf.c): NULL -> 87, then an unknown code page -> 87, then flags ->
	 * 1004. CP_UTF8/CP_UTF7 (Windows 95 lacks them; kexbases converts them): the fields are filled, but 98 returns
	 * FALSE without an error and leaves the name alone. 98 names the other code pages from its own resources
	 * ("1252  (ANSI - Latin I)"); Windows 95 has no such strings: k95_cp_names. */
	CPINFO ci;
	BOOL utf = CodePage == 65000 || CodePage == 65001;
	if (!lpCPInfoEx)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (CodePage == CP_ACP)
		CodePage = GetACP();
	else if (CodePage == CP_OEMCP)
		CodePage = GetOEMCP();
	if (utf)
	{
		memset(&ci, 0, sizeof(ci));
		ci.MaxCharSize = CodePage == 65001 ? 3 : 5;
		ci.DefaultChar[0] = '?';
	}
	else if (!GetCPInfo(CodePage, &ci))
		return FALSE;
	if (dwFlags)
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return FALSE;
	}
	lpCPInfoEx->MaxCharSize = ci.MaxCharSize;
	memcpy(lpCPInfoEx->DefaultChar, ci.DefaultChar, sizeof(ci.DefaultChar));
	memcpy(lpCPInfoEx->LeadByte, ci.LeadByte, sizeof(ci.LeadByte));
	lpCPInfoEx->UnicodeDefaultChar = L'?';
	lpCPInfoEx->CodePage = CodePage;
	if (utf)
		return FALSE;
	k95_cp_name(lpCPInfoEx->CodePageName, CodePage);
	return TRUE;
}

/* ---- lstrcpyW / lstrcatW: Windows 98 implements both; Windows 95 exports them as "not implemented" stubs (they
 * return NULL with error 120 and copy nothing). Measured on 98 SE (verify/k98lstr.c): the destination is returned; a
 * fault (unmapped pointer) gives NULL with error 87 and the destination untouched; a NULL destination gives NULL and
 * leaves the last error alone; lstrcatW with a NULL source returns the destination unchanged. lstrcpyW with a NULL
 * source returns the destination on 98 with whatever 98 read from there in it - here it is an empty string.
 * k95_lstrcpyW_impl/k95_lstrcatW_impl do that;
 * kexbases' K95API entries hand them to programs on 95, and the definitions below replace the imports of KernelEx's
 * own code (CommandLineToArgvW, SysLink, ...): Windows 98's own functions are used on 98, these on 95. ---- */
#include "kexseh.h"

extern "C" LPWSTR WINAPI k95_lstrcpyW_impl(LPWSTR dst, LPCWSTR src)
{
	LPWSTR d = dst;
	if (!dst)
		return NULL;
	__try
	{
		if (!src)
			*d = 0;
		else
			while ((*d++ = *src++) != 0)
				;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	return dst;
}

extern "C" LPWSTR WINAPI k95_lstrcatW_impl(LPWSTR dst, LPCWSTR src)
{
	LPWSTR d = dst;
	if (!dst)
		return NULL;
	if (!src)
		return dst;
	__try
	{
		while (*d)
			d++;
		while ((*d++ = *src++) != 0)
			;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	return dst;
}

static BOOL k95_on_95(void)
{
	return (GetVersion() & 0x8000ffff) == 0x80000004;
}

#define K95STR(name) \
	LPWSTR WINAPI k95_##name(LPWSTR dst, LPCWSTR src) __asm__("_" #name "@8"); \
	void* k95_imp_##name __asm__("__imp__" #name "@8") = (void*) k95_##name; \
	LPWSTR WINAPI k95_##name(LPWSTR dst, LPCWSTR src) \
	{ \
		static LPWSTR (WINAPI* real)(LPWSTR, LPCWSTR); \
		static BOOL tried; \
		if (!tried) \
		{ \
			DWORD e_ = GetLastError(); \
			if (!k95_on_95()) \
				real = (LPWSTR (WINAPI*)(LPWSTR, LPCWSTR)) k95_bind("KERNEL32", #name); \
			tried = TRUE; \
			SetLastError(e_); \
		} \
		return real ? real(dst, src) : k95_##name##_impl(dst, src); \
	}
K95STR(lstrcpyW)
K95STR(lstrcatW)

/********************************* USER32 *********************************/
/* ---- monitors: Windows 95 has one display; for programs, the answers Windows 98 SE gives on such a system ----
 * Measured on 98 SE (verify/k98mon.c, parity run 2026-12-19): failures leave the last error alone; a window handle
 * that is not a window gives NULL whatever the flags (NULL itself is "no window" and takes the default); the adapter
 * is "\\.\Display1", the monitor below it "<adapter name as given>\Monitor1". */
#define K95_PRIMARY_MONITOR ((HMONITOR) 0x12340042)
#define K95_DISPLAY1 "\\\\.\\Display1"

static BOOL k95_on_screen(LONG x, LONG y)
{
	return x >= 0 && y >= 0 && x < GetSystemMetrics(SM_CXSCREEN) && y < GetSystemMetrics(SM_CYSCREEN);
}

K95IMP("USER32", HMONITOR, MonitorFromPoint, 12, (POINT pt, DWORD dwFlags), (pt, dwFlags))
{
	if ((dwFlags & (MONITOR_DEFAULTTOPRIMARY | MONITOR_DEFAULTTONEAREST)) || k95_on_screen(pt.x, pt.y))
		return K95_PRIMARY_MONITOR;
	return NULL;
}

K95IMP("USER32", HMONITOR, MonitorFromRect, 8, (LPCRECT lprc, DWORD dwFlags), (lprc, dwFlags))
{
	if ((dwFlags & (MONITOR_DEFAULTTOPRIMARY | MONITOR_DEFAULTTONEAREST)) || (lprc &&
			lprc->right > 0 && lprc->bottom > 0 && lprc->left < GetSystemMetrics(SM_CXSCREEN) &&
			lprc->top < GetSystemMetrics(SM_CYSCREEN)))
		return K95_PRIMARY_MONITOR;
	return NULL;
}

K95IMP("USER32", HMONITOR, MonitorFromWindow, 8, (HWND hwnd, DWORD dwFlags), (hwnd, dwFlags))
{
	RECT rc;
	if (hwnd && !IsWindow(hwnd))      /* 98 SE: NULL with every flag, last error unchanged */
		return NULL;
	if ((dwFlags & (MONITOR_DEFAULTTOPRIMARY | MONITOR_DEFAULTTONEAREST)) ||
			(hwnd && !IsIconic(hwnd) && GetWindowRect(hwnd, &rc) &&
			 rc.right > 0 && rc.bottom > 0 && rc.left < GetSystemMetrics(SM_CXSCREEN) &&
			 rc.top < GetSystemMetrics(SM_CYSCREEN)) || (hwnd && IsIconic(hwnd)))
		return K95_PRIMARY_MONITOR;
	return NULL;
}

/* 98 SE: a bad handle, cbSize 0 or 41 fail without touching the last error */
K95IMP("USER32", BOOL, GetMonitorInfoA, 8, (HMONITOR hMonitor, LPMONITORINFO lpmi), (hMonitor, lpmi))
{
	if (hMonitor != K95_PRIMARY_MONITOR || !lpmi ||
			(lpmi->cbSize != sizeof(MONITORINFO) && lpmi->cbSize != sizeof(MONITORINFOEXA)))
		return FALSE;
	SetRect(&lpmi->rcMonitor, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
	if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &lpmi->rcWork, 0))
		lpmi->rcWork = lpmi->rcMonitor;
	lpmi->dwFlags = MONITORINFOF_PRIMARY;
	if (lpmi->cbSize == sizeof(MONITORINFOEXA)) /* the name EnumDisplayDevicesA gives the adapter, as on 98 */
		lstrcpyA(((LPMONITORINFOEXA) lpmi)->szDevice, K95_DISPLAY1);
	return TRUE;
}

K95IMP("USER32", BOOL, EnumDisplayMonitors, 16, (HDC hdc, LPCRECT lprcClip, MONITORENUMPROC lpfnEnum, LPARAM dwData),
		(hdc, lprcClip, lpfnEnum, dwData))
{
	RECT rc, clip;
	SetRect(&rc, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
	if (hdc)
	{
		if (GetClipBox(hdc, &clip) == ERROR)
			return FALSE;
		if (!IntersectRect(&rc, &rc, &clip))
			return TRUE;
	}
	if (lprcClip && !IntersectRect(&rc, &rc, lprcClip))
		return TRUE;
	return lpfnEnum ? lpfnEnum(K95_PRIMARY_MONITOR, hdc, &rc, dwData) : FALSE;
}

/* The display adapter and its monitor as the configuration manager has them. 98 SE (verify/k98mon.c, with its
 * registry): DeviceID is the device's HKLM\Enum key ("PCI\VEN_1234&DEV_1111&...\BUS_00&DEV_02&FUNC_00",
 * "MONITOR\RHT1234\..."), DeviceKey "System\CurrentControlSet\Services\Class\" + its Driver value ("Display\0002"),
 * DeviceString the device's FriendlyName ("QEMU Monitor"), else its driver's DriverDesc (the adapter has no
 * FriendlyName and 98 gave "QEMU STD VGA PCI Adapter", its DriverDesc, not its DeviceDesc). Present devices are the
 * ones under HKEY_DYN_DATA\Config Manager\Enum (HardWareKey); the first of the class is taken (one display). */
#define K95_DEV_CLASS_KEY "System\\CurrentControlSet\\Services\\Class\\"
typedef struct { char id[128], key[128], desc[128]; } k95_devinfo;

static BOOL k95_reg_str(HKEY k, const char* sub, const char* name, char* out, DWORD size)
{
	HKEY s = k;
	DWORD type, n = size;
	BOOL ok;
	if (sub && RegOpenKeyExA(k, sub, 0, KEY_READ, &s) != ERROR_SUCCESS)
		return FALSE;
	ok = RegQueryValueExA(s, name, NULL, &type, (BYTE*) out, &n) == ERROR_SUCCESS && type == REG_SZ && n && out[0];
	out[size - 1] = 0;
	if (sub)
		RegCloseKey(s);
	if (!ok)
		out[0] = 0;
	return ok;
}

static BOOL k95_find_device(const char* cls, k95_devinfo* di)
{
	HKEY cm, dev;
	DWORD i;
	char sub[16], hw[128], c[32], drv[64];
	BOOL found = FALSE;
	memset(di, 0, sizeof(*di));
	if (RegOpenKeyExA(HKEY_DYN_DATA, "Config Manager\\Enum", 0, KEY_READ, &cm) != ERROR_SUCCESS)
		return FALSE;
	for (i = 0 ; !found && RegEnumKeyA(cm, i, sub, sizeof(sub)) == ERROR_SUCCESS ; i++)
	{
		char path[160];
		if (!k95_reg_str(cm, sub, "HardWareKey", hw, sizeof(hw)) || lstrlenA(hw) > 120)
			continue;
		lstrcpyA(path, "Enum\\");
		lstrcatA(path, hw);
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &dev) != ERROR_SUCCESS)
			continue;
		if (k95_reg_str(dev, NULL, "Class", c, sizeof(c)) && !lstrcmpiA(c, cls))
		{
			found = TRUE;
			lstrcpyA(di->id, hw);
			if (k95_reg_str(dev, NULL, "Driver", drv, sizeof(drv)))
			{
				lstrcpyA(di->key, K95_DEV_CLASS_KEY);
				lstrcatA(di->key, drv);
			}
			if (!k95_reg_str(dev, NULL, "FriendlyName", di->desc, sizeof(di->desc)) && di->key[0])
				k95_reg_str(HKEY_LOCAL_MACHINE, di->key, "DriverDesc", di->desc, sizeof(di->desc));
			if (!di->desc[0])
				k95_reg_str(dev, NULL, "DeviceDesc", di->desc, sizeof(di->desc));
		}
		RegCloseKey(dev);
	}
	RegCloseKey(cm);
	return found;
}

/* NULL or the one adapter's name (any case): TRUE */
static BOOL k95_is_display1(LPCSTR name)
{
	return !name || !lstrcmpiA(name, K95_DISPLAY1);
}

/* 98 SE: adapter 0 of NULL and monitor 0 of "\\.\DISPLAY1", StateFlags 15h for both (attached, primary, VGA
 * compatible); cb 420 still succeeds with DeviceID and DeviceKey left out, cb 424 and 428 give everything; other
 * names and indexes fail; no failure touches the last error. Below the StateFlags field (cb < 168) it fails
 * (not measured). */
#define K95_DD_BASE ((DWORD) (size_t) &((DISPLAY_DEVICEA*) 0)->DeviceID)
K95IMP("USER32", BOOL, EnumDisplayDevicesA, 16, (LPCSTR lpDevice, DWORD iDevNum, PDISPLAY_DEVICEA lpDisplayDevice,
		DWORD dwFlags), (lpDevice, iDevNum, lpDisplayDevice, dwFlags))
{
	k95_devinfo di;
	DWORD le = GetLastError();
	BOOL monitor = lpDevice != NULL;
	if ((lpDevice && (lstrlenA(lpDevice) > 23 || !k95_is_display1(lpDevice))) || iDevNum != 0 || !lpDisplayDevice ||
			lpDisplayDevice->cb < K95_DD_BASE)
		return FALSE;
	if (!k95_find_device(monitor ? "Monitor" : "Display", &di))
	{
		if (monitor)
		{
			SetLastError(le);
			return FALSE;
		}
		k95_reg_str(HKEY_LOCAL_MACHINE, K95_DEV_CLASS_KEY "Display\\0000", "DriverDesc", di.desc, sizeof(di.desc));
		if (!di.desc[0])
			lstrcpyA(di.desc, "Display");
	}
	SetLastError(le);
	memset((BYTE*) lpDisplayDevice + sizeof(DWORD), 0, K95_DD_BASE - sizeof(DWORD));
	if (monitor)
	{
		lstrcpyA(lpDisplayDevice->DeviceName, lpDevice);
		lstrcatA(lpDisplayDevice->DeviceName, "\\Monitor1");
	}
	else
		lstrcpyA(lpDisplayDevice->DeviceName, K95_DISPLAY1);
	lstrcpynA(lpDisplayDevice->DeviceString, di.desc, sizeof(lpDisplayDevice->DeviceString));
	lpDisplayDevice->StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE |
			DISPLAY_DEVICE_VGA_COMPATIBLE;
	if (lpDisplayDevice->cb >= sizeof(DISPLAY_DEVICEA))
	{
		lstrcpynA(lpDisplayDevice->DeviceID, di.id, sizeof(lpDisplayDevice->DeviceID));
		lstrcpynA(lpDisplayDevice->DeviceKey, di.key, sizeof(lpDisplayDevice->DeviceKey));
	}
	return TRUE;
}

/* The mode in use, as 98 SE reports ENUM_CURRENT_SETTINGS / ENUM_REGISTRY_SETTINGS (verify/k98mon.c): fields
 * BITSPERPEL | PELSWIDTH | PELSHEIGHT | POSITION (001C0020h; the registry settings also LOGPIXELS, 001E0020h),
 * no frequency, position 0,0. Windows 95's own EnumDisplaySettingsA does not refuse these two numbers: it returns
 * TRUE with whatever lies there (measured: "0x15829x16248"), so they never reach it. Not measured: whether 98 reads
 * the registry settings from elsewhere than the mode in use (equal on the measured machine), and 98's dmLogPixels
 * (the screen's LOGPIXELSY here; k98mon prints it). */
static BOOL k95_current_mode(LPDEVMODEA dm, BOOL registry)
{
	HDC dc;
	if (!dm || !(dc = GetDC(NULL)))
		return FALSE;
	dm->dmBitsPerPel = GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES);
	dm->dmPelsWidth = GetDeviceCaps(dc, HORZRES);
	dm->dmPelsHeight = GetDeviceCaps(dc, VERTRES);
	if (registry)
		dm->dmLogPixels = (WORD) GetDeviceCaps(dc, LOGPIXELSY);
	ReleaseDC(NULL, dc);
	dm->dmPosition.x = dm->dmPosition.y = 0;
	dm->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION | (registry ? DM_LOGPIXELS : 0);
	dm->dmDisplayFlags = 0;
	dm->dmSize = 148;   /* as in a listed mode, whatever the caller put there (98 SE, verify/k98o11.c) */
	return TRUE;
}

/* 95's EnumDisplaySettingsA takes no device name; the one adapter's name (any case) means the display, another
 * name fails. A listed mode carries DM_POSITION too, as on 98 SE (001C0020h for mode 0, measured). EDS_RAWMODE
 * changes nothing: 95 lists every mode its driver has. Also kexbases' EnumDisplaySettingsA for programs on 95
 * (k95_user32.c). */
K95IMP("USER32", BOOL, EnumDisplaySettingsExA, 16, (LPCSTR lpszDeviceName, DWORD iModeNum, LPDEVMODEA lpDevMode,
		DWORD dwFlags), (lpszDeviceName, iModeNum, lpDevMode, dwFlags))
{
	if (!k95_is_display1(lpszDeviceName))
		return FALSE;
	if (iModeNum == ENUM_CURRENT_SETTINGS || iModeNum == ENUM_REGISTRY_SETTINGS)
		return k95_current_mode(lpDevMode, iModeNum == ENUM_REGISTRY_SETTINGS);
	/* both count modes in 16 bits; from 8000h on 98 SE fails and 95 gives TRUE and garbage (verify/k98o11.c) */
	if (LOWORD(iModeNum) >= 0x8000)
		return FALSE;
	if (!EnumDisplaySettingsA(NULL, iModeNum, lpDevMode))
		return FALSE;
	lpDevMode->dmFields |= DM_POSITION;
	lpDevMode->dmPosition.x = lpDevMode->dmPosition.y = 0;
	return TRUE;
}

/* the one adapter only; hwnd is reserved (must be NULL) - reasoned, verify/k98mon.c */
K95IMP("USER32", LONG, ChangeDisplaySettingsExA, 20, (LPCSTR lpszDeviceName, LPDEVMODEA lpDevMode, HWND hwnd,
		DWORD dwflags, LPVOID lParam), (lpszDeviceName, lpDevMode, hwnd, dwflags, lParam))
{
	if (!k95_is_display1(lpszDeviceName) || hwnd)
		return DISP_CHANGE_BADPARAM;
	return ChangeDisplaySettingsA(lpDevMode, dwflags);
}

/* ---- input ---- */
/* 98 SE (verify/k98win2.c): count 0, a NULL array, cbSize other than sizeof(INPUT) give 0 and leave the last error
 * alone; INPUT_HARDWARE is accepted (and does nothing here); an unknown type gives 0 when it is the first input -
 * here the inputs before it are sent and counted (only the first position was measured). */
/* always this one: with the package's own SendInput a KEYEVENTF_SCANCODE key sent by a console program that also has a
 * window leaves its console window open after it ends, and Windows then waits at shutdown (98 SE and this one: closed) */
K95IMPO("USER32", UINT, SendInput, 12, (UINT cInputs, LPINPUT pInputs, int cbSize), (cInputs, pInputs, cbSize))
{
	UINT i;
	if (cbSize != sizeof(INPUT) || !pInputs || !cInputs)
		return 0;
	for (i = 0 ; i < cInputs ; i++)
	{
		if (pInputs[i].type > INPUT_HARDWARE)
			return i;
		if (pInputs[i].type == INPUT_KEYBOARD)
			keybd_event((BYTE) pInputs[i].ki.wVk, (BYTE) pInputs[i].ki.wScan,
					pInputs[i].ki.dwFlags & (KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP), pInputs[i].ki.dwExtraInfo);
		else if (pInputs[i].type == INPUT_MOUSE)
			mouse_event(pInputs[i].mi.dwFlags, pInputs[i].mi.dx, pInputs[i].mi.dy, pInputs[i].mi.mouseData,
					pInputs[i].mi.dwExtraInfo);
	}
	return cInputs;
}

typedef BOOL (WINAPI *tme_t)(LPTRACKMOUSEEVENT);

/* TME_QUERY of one window through COMCTL32: TRUE when it tracks hover or leave there (flags, window and hover time
 * into *out); own_thread: only a window of the calling thread */
static BOOL tme_query_window(tme_t tme, HWND h, LPTRACKMOUSEEVENT out, BOOL own_thread)
{
	TRACKMOUSEEVENT q;
	if (!h || !IsWindow(h) || (own_thread && GetWindowThreadProcessId(h, NULL) != GetCurrentThreadId()))
		return FALSE;
	memset(&q, 0, sizeof(q));
	q.cbSize = sizeof(q);
	q.dwFlags = TME_QUERY;
	q.hwndTrack = h;
	if (!tme(&q) || !(q.dwFlags & (TME_HOVER | TME_LEAVE)))
		return FALSE;
	out->dwFlags = q.dwFlags;
	out->hwndTrack = h;
	out->dwHoverTime = q.dwHoverTime;
	return TRUE;
}

typedef struct { tme_t tme; LPTRACKMOUSEEVENT out; BOOL found; } tme_find_t;

static BOOL CALLBACK tme_find_child(HWND h, LPARAM l)
{
	tme_find_t* f = (tme_find_t*) l;
	f->found = tme_query_window(f->tme, h, f->out, TRUE);
	return !f->found;
}

static BOOL CALLBACK tme_find_top(HWND h, LPARAM l)
{
	tme_find_t* f = (tme_find_t*) l;
	f->found = tme_query_window(f->tme, h, f->out, TRUE);
	if (!f->found)
		EnumChildWindows(h, tme_find_child, l);
	return !f->found;
}

/* TME_QUERY as 98 SE answers it: the tracking of the calling thread, whatever hwndTrack says (k98win2: hwndTrack
 * NULL after TME_LEAVE of the probe's window gives TME_LEAVE, that window, hover 0). COMCTL32's emulation (5.81 on
 * the measured 95, read from its code) keeps the tracking per window and its TME_QUERY only looks at the window in
 * hwndTrack - with NULL it answers "nothing tracked". So the windows are asked one by one: hwndTrack (any thread's,
 * as COMCTL32 answered it before), then the calling thread's: the window under the cursor and its parents, then
 * every window of the thread. Nothing tracked: flags 0, hwnd NULL, hover 0, TRUE (98 and COMCTL32 alike). */
static BOOL tme_query(tme_t tme, LPTRACKMOUSEEVENT t)
{
	tme_find_t f;
	POINT pt;
	HWND h;
	if (tme_query_window(tme, t->hwndTrack, t, FALSE))
		return TRUE;
	if (GetCursorPos(&pt))
		for (h = WindowFromPoint(pt) ; h ; h = (GetWindowLongA(h, GWL_STYLE) & WS_CHILD) ? GetParent(h) : NULL)
			if (tme_query_window(tme, h, t, TRUE))
				return TRUE;
	f.tme = tme;
	f.out = t;
	f.found = FALSE;
	EnumThreadWindows(GetCurrentThreadId(), tme_find_top, (LPARAM) &f);
	if (f.found)
		return TRUE;
	t->dwFlags = 0;
	t->hwndTrack = NULL;
	t->dwHoverTime = 0;
	return TRUE;
}

/* COMCTL32 4.70 and later (Internet Explorer 3+) offer the same function to Windows 95. 98 SE (verify/k98win2.c)
 * never changes the last error here (COMCTL32's first call leaves 127 from its own GetProcAddress of USER32's
 * TrackMouseEvent), fails a wrong cbSize (COMCTL32 accepts it) and leaves the caller's structure as it was
 * (COMCTL32 writes 400 over HOVER_DEFAULT) - except for TME_QUERY, which fills it (tme_query above). */
K95IMP("USER32", BOOL, TrackMouseEvent, 4, (LPTRACKMOUSEEVENT lpEventTrack), (lpEventTrack))
{
	/* looked up in every call: this DLL's data is shared by every process (shared arena), and a process that has
	 * not loaded COMCTL32 must load it before calling into it (it stays loaded, as after the program's own call) */
	tme_t tme;
	HMODULE h;
	DWORD le = GetLastError();
	TRACKMOUSEEVENT copy;
	BOOL r;
	if (!lpEventTrack || lpEventTrack->cbSize != sizeof(TRACKMOUSEEVENT))
		return FALSE;
	h = GetModuleHandleA("COMCTL32.DLL");
	if (!h)
		h = LoadLibraryA("COMCTL32.DLL");
	tme = h ? (tme_t) GetProcAddress(h, "_TrackMouseEvent") : NULL;
	SetLastError(le);
	if (!tme)
	{
		not_implemented();
		return FALSE;
	}
	if ((lpEventTrack->dwFlags & TME_QUERY) && !(lpEventTrack->dwFlags & 0x3FFFFFFC))
		r = tme_query(tme, lpEventTrack);
	else if (lpEventTrack->dwFlags & TME_QUERY)
		r = tme(lpEventTrack);   /* unknown flags with it: COMCTL32 refuses them */
	else
	{
		copy = *lpEventTrack;
		r = tme(&copy);
	}
	SetLastError(le);
	return r;
}

/* 98 SE (verify/k98usr2.c): a wrong cbSize fails without a last error, and the answer is 1 (95's GetCursorPos returns
 * 33). A cursor hidden with ShowCursor still counts as shown here (98: flags 0, no handle): 95 has no way to ask. */
K95IMP("USER32", BOOL, GetCursorInfo, 4, (PCURSORINFO pci), (pci))
{
	if (!pci || pci->cbSize != sizeof(CURSORINFO))
		return FALSE;
	pci->flags = CURSOR_SHOWING;
	pci->hCursor = GetCursor();
	return GetCursorPos(&pci->ptScreenPos) != 0;
}

/* ---- windows ---- */
/* 98 SE (verify/k98win2.c): a bad handle and cbSize 0 fail without touching the last error; other wrong sizes are
 * refused the same way here (not measured yet - the probe prints 59 and 61) */
K95IMP("USER32", BOOL, GetWindowInfo, 8, (HWND hwnd, PWINDOWINFO pwi), (hwnd, pwi))
{
	if (!pwi || pwi->cbSize != sizeof(WINDOWINFO) || !IsWindow(hwnd))
		return FALSE;
	GetWindowRect(hwnd, &pwi->rcWindow);
	GetClientRect(hwnd, &pwi->rcClient);
	MapWindowPoints(hwnd, NULL, (LPPOINT) &pwi->rcClient, 2);
	pwi->dwStyle = GetWindowLongA(hwnd, GWL_STYLE);
	pwi->dwExStyle = GetWindowLongA(hwnd, GWL_EXSTYLE);
	/* the caption is drawn active only for the foreground window; GetActiveWindow is per thread and also names the
	 * active window of a background thread (reasoned; verify/k98win2.c) */
	pwi->dwWindowStatus = GetForegroundWindow() == hwnd ? WS_ACTIVECAPTION : 0;
	pwi->cxWindowBorders = pwi->rcClient.left - pwi->rcWindow.left;
	pwi->cyWindowBorders = pwi->rcWindow.bottom - pwi->rcClient.bottom;
	pwi->atomWindowType = (ATOM) GetClassLongA(hwnd, GCW_ATOM);
	pwi->wCreatorVersion = 0x0400;
	return TRUE;
}

#include <tlhelp32.h>

/* Answers as 98 SE's (verify/k98usr2.c): an unknown thread or a wrong cbSize fails without a last error, a thread that is
 * not in front has nothing. The focus of another thread is asked for while attached to its input. 95 does not tell the
 * caret's owner, size or visibility: HideCaret succeeds only for a window that owns it, so the calling thread's caret is
 * found that way, taken as visible and as high as the window's font; another thread's caret is left out. */
static BOOL gti_thread_exists(DWORD tid)
{
	THREADENTRY32 te;
	BOOL found = FALSE;
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	if (snap == INVALID_HANDLE_VALUE)
		return TRUE;
	te.dwSize = sizeof(te);
	if (Thread32First(snap, &te))
		do
			found = te.th32ThreadID == tid;
		while (!found && Thread32Next(snap, &te));
	CloseHandle(snap);
	return found;
}

static void gti_caret(PGUITHREADINFO pgui)
{
	HWND h = pgui->hwndFocus;
	HFONT font;
	HGDIOBJ old;
	TEXTMETRICA tm;
	POINT pt;
	HDC dc;
	if (!h || !HideCaret(h))
		return;
	ShowCaret(h);
	pgui->hwndCaret = h;
	pgui->flags |= GUI_CARETBLINKING;
	if (!GetCaretPos(&pt) || (dc = GetDC(h)) == NULL)
		return;
	font = (HFONT) SendMessageA(h, WM_GETFONT, 0, 0);
	old = font ? SelectObject(dc, font) : NULL;
	if (GetTextMetricsA(dc, &tm))
		SetRect(&pgui->rcCaret, pt.x, pt.y, pt.x + 2 * GetSystemMetrics(SM_CXBORDER), pt.y + tm.tmHeight);
	if (old)
		SelectObject(dc, old);
	ReleaseDC(h, dc);
}

K95IMP("USER32", BOOL, GetGUIThreadInfo, 8, (DWORD idThread, PGUITHREADINFO pgui), (idThread, pgui))
{
	HWND fg, w = NULL;
	DWORD le = GetLastError(), self = GetCurrentThreadId(), front;
	if (!pgui || pgui->cbSize != sizeof(GUITHREADINFO))
		return FALSE;
	fg = GetForegroundWindow();
	front = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
	if (idThread && idThread != self && idThread != front && !gti_thread_exists(idThread))
	{
		SetLastError(le);
		return FALSE;
	}
	memset((BYTE*) pgui + sizeof(DWORD), 0, sizeof(GUITHREADINFO) - sizeof(DWORD));
	if (front && (!idThread || idThread == front))
	{
		pgui->hwndActive = fg;
		if (front == self)
		{
			pgui->hwndFocus = GetFocus();
			pgui->hwndCapture = GetCapture();
			gti_caret(pgui);
		}
		else if (AttachThreadInput(self, front, TRUE))
		{
			pgui->hwndFocus = GetFocus();
			pgui->hwndCapture = GetCapture();
			AttachThreadInput(self, front, FALSE);
		}
		/* a menu is open: its popup window is on screen and the owner has the capture */
		while (pgui->hwndCapture && (w = FindWindowExA(NULL, w, "#32768", NULL)) != NULL)
			if (IsWindowVisible(w) && GetWindowThreadProcessId(w, NULL) == front)
			{
				pgui->flags |= GUI_INMENUMODE | GUI_POPUPMENUMODE;
				pgui->hwndMenuOwner = pgui->hwndCapture;
				break;
			}
	}
	SetLastError(le);
	return TRUE;
}

K95IMP("USER32", BOOL, FlashWindowEx, 4, (PFLASHWINFO pfwi), (pfwi))
{
	if (!pfwi || pfwi->cbSize != sizeof(FLASHWINFO))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return FlashWindow(pfwi->hwnd, pfwi->dwFlags != FLASHW_STOP);
}

K95IMP("USER32", BOOL, AnimateWindow, 12, (HWND hWnd, DWORD dwTime, DWORD dwFlags), (hWnd, dwTime, dwFlags))
{
	ShowWindow(hWnd, (dwFlags & AW_HIDE) ? SW_HIDE : ((dwFlags & AW_ACTIVATE) ? SW_SHOW : SW_SHOWNA));
	return TRUE;
}

K95IMP("USER32", DWORD, InSendMessageEx, 4, (LPVOID lpReserved), (lpReserved))
{
	return InSendMessage() ? ISMEX_SEND : ISMEX_NOSEND;
}

K95IMP("USER32", HWND, RealChildWindowFromPoint, 12, (HWND hwndParent, POINT ptParentClientCoords),
		(hwndParent, ptParentClientCoords))
{
	/* as documented for 98: like ChildWindowFromPoint, but a visible child whose WM_NCHITTEST answers HTTRANSPARENT
	 * at the point (a group box) is passed over for the next child below it there; static controls are returned
	 * even when transparent. With nothing else below, the topmost visible child there - the group box itself, inside
	 * it and on its frame (measured on 98 SE, verify/k98win2.c). */
	HWND hit = ChildWindowFromPointEx(hwndParent, ptParentClientCoords, CWP_SKIPINVISIBLE), child;
	POINT scr = ptParentClientCoords;
	/* 98 leaves the last error untouched in every case (k98win2); 95's helper calls below may set it to 0 */
	DWORD err = GetLastError();
	if (!hit || hit == hwndParent)
		return hit;
	ClientToScreen(hwndParent, &scr);
	for (child = GetWindow(hwndParent, GW_CHILD) ; child ; child = GetWindow(child, GW_HWNDNEXT))
	{
		RECT rc;
		DWORD r = 0;
		char cls[8];
		if (!(GetWindowLongA(child, GWL_STYLE) & WS_VISIBLE) || !GetWindowRect(child, &rc) || !PtInRect(&rc, scr))
			continue;
		if (!SendMessageTimeoutA(child, WM_NCHITTEST, 0, MAKELPARAM(scr.x, scr.y), SMTO_ABORTIFHUNG | SMTO_BLOCK,
				1000, &r) || (LONG) r != HTTRANSPARENT)
			break;
		if (GetClassNameA(child, cls, sizeof(cls)) && !lstrcmpiA(cls, "Static"))
			break;
	}
	SetLastError(err);
	return child ? child : hit;
}

/* 98 SE (verify/k98win2.c): the path of the module whose instance handle the window has, in whatever process the
 * window belongs to (the taskbar gives Explorer's EXE); the count includes the terminating zero ("C:\PAR1\K98WIN2.EXE"
 * 20, "C:\WINDOWS\EXPLORER.EXE" 24); the desktop window gives 16-bit USER's file, "<system>\user.exe", counted
 * without the zero (26); a buffer of 0 or 1 characters gives 0 and ""; a bad handle 0; no case touches the last
 * error. Another process's module is found with ToolHelp (95 KERNEL32 has it). A window with a 16-bit instance other
 * than the desktop: 0 (not measured). */
static UINT k95_module_path(DWORD pid, HMODULE mod, LPSTR out, UINT cch)
{
	UINT n = 0;
	if (pid == GetCurrentProcessId())
		n = GetModuleFileNameA(mod, out, cch);
	else
	{
		MODULEENTRY32 me;
		HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
		if (snap == INVALID_HANDLE_VALUE)
			return 0;
		me.dwSize = sizeof(me);
		if (Module32First(snap, &me))
			do
			{
				if (me.hModule == mod)
				{
					lstrcpynA(out, me.szExePath, cch);
					n = lstrlenA(out);
					break;
				}
			} while (Module32Next(snap, &me));
		CloseHandle(snap);
	}
	return n;
}

K95IMP("USER32", UINT, GetWindowModuleFileNameA, 12, (HWND hwnd, LPSTR pszFileName, UINT cchFileNameMax),
		(hwnd, pszFileName, cchFileNameMax))
{
	DWORD le = GetLastError(), pid = 0;
	HMODULE mod;
	UINT n = 0;
	if (IsWindow(hwnd) && pszFileName && cchFileNameMax > 1)
	{
		if (hwnd == GetDesktopWindow())
		{
			char sys[MAX_PATH];
			UINT k = GetSystemDirectoryA(sys, MAX_PATH - 10);
			if (k && k < MAX_PATH - 10)
			{
				lstrcatA(sys, "\\user.exe");
				lstrcpynA(pszFileName, sys, cchFileNameMax);
				n = lstrlenA(pszFileName);
			}
		}
		else if ((mod = (HMODULE) GetWindowLongA(hwnd, GWL_HINSTANCE)) != NULL && GetWindowThreadProcessId(hwnd, &pid) &&
				(HIWORD((DWORD) mod) || pid == GetCurrentProcessId()))
		{
			/* an edit control has a 16-bit data segment there instead of the creator's module; 98 SE names the module:
			 * taken as the program */
			if (!HIWORD((DWORD) mod))
				mod = GetModuleHandleA(NULL);
			n = k95_module_path(pid, mod, pszFileName, cchFileNameMax);
			if (n && n + 1 <= cchFileNameMax)
				n++;
		}
	}
	SetLastError(le);
	return n;
}

K95IMP("USER32", void, NotifyWinEvent, 16, (DWORD event, HWND hwnd, LONG idObject, LONG idChild),
		(event, hwnd, idObject, idChild))
{
	/* no accessibility events on 95 */
}

K95IMP("USER32", LRESULT, BroadcastSystemMessageA, 20, (DWORD flags, LPDWORD lpInfo, UINT Msg, WPARAM wParam,
		LPARAM lParam), (flags, lpInfo, Msg, wParam, lParam))
{
	/* Windows 95 exports the same function without the A */
	typedef LRESULT (WINAPI *bsm_t)(DWORD, LPDWORD, UINT, WPARAM, LPARAM);
	bsm_t bsm = (bsm_t) k95_bind("USER32", "BroadcastSystemMessage");
	if (bsm)
		return bsm(flags, lpInfo, Msg, wParam, lParam);
	not_implemented();
	return -1;
}



K95IMP("USER32", BOOL, GetAltTabInfo, 20,
		(HWND hwnd, int iItem, PALTTABINFO pati, LPSTR pszItemText, UINT cchItemText),
		(hwnd, iItem, pati, pszItemText, cchItemText))
{
	/* 98 SE fails this way while no Alt+Tab window is open */
	return FALSE;
}

K95IMP("USER32", HWND, GetAncestor, 8, (HWND hwnd, UINT gaFlags), (hwnd, gaFlags))
{
	HWND parent;

	if (!IsWindow(hwnd))
	{
		return NULL;             /* 98 SE: no last error */
	}
	if (hwnd == GetDesktopWindow() && (gaFlags == GA_PARENT || gaFlags == GA_ROOTOWNER))
		return NULL;
	switch (gaFlags)
	{
	case GA_PARENT: /* the parent window, the desktop for a top-level window - never the owner */
		if (GetWindowLongA(hwnd, GWL_STYLE) & WS_CHILD)
			return GetParent(hwnd);
		return GetDesktopWindow();
	case GA_ROOT: /* the top-level window above hwnd */
		while ((GetWindowLongA(hwnd, GWL_STYLE) & WS_CHILD) && (parent = GetParent(hwnd)) != NULL)
			hwnd = parent;
		return hwnd;
	case GA_ROOTOWNER: /* GA_ROOT, then the owners (GetParent returns the owner of a top-level window) */
		while ((parent = GetParent(hwnd)) != NULL)
			hwnd = parent;
		return hwnd;
	default:
		return NULL;
	}
}

K95IMP("USER32", UINT, RealGetWindowClass, 12, (HWND hwnd, LPSTR pszType, UINT cchType),
		(hwnd, pszType, cchType))
{
	/* 98 SE leaves the buffer alone for a bad window */
	return IsWindow(hwnd) ? (UINT) GetClassNameA(hwnd, pszType, (int) cchType) : 0;
}

K95IMP("USER32", HWINEVENTHOOK, SetWinEventHook, 28,
		(DWORD eventMin, DWORD eventMax, HMODULE hmodWinEventProc, WINEVENTPROC pfnWinEventProc,
		 DWORD idProcess, DWORD idThread, DWORD dwFlags),
		(eventMin, eventMax, hmodWinEventProc, pfnWinEventProc, idProcess, idThread, dwFlags))
{
	not_implemented();
	return NULL;
}

K95IMP("USER32", BOOL, UnhookWinEvent, 4, (HWINEVENTHOOK hWinEventHook), (hWinEventHook))
{
	not_implemented();
	return FALSE;
}

#include "k95mwmo.h"

K95IMP("USER32", DWORD, MsgWaitForMultipleObjectsEx, 20,
		(DWORD nCount, const HANDLE* pHandles, DWORD dwMilliseconds, DWORD dwWakeMask, DWORD dwFlags),
		(nCount, pHandles, dwMilliseconds, dwWakeMask, dwFlags))
{
	return k95_msgwait_ex(nCount, pHandles, dwMilliseconds, dwWakeMask, dwFlags);
}
