/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  RegNotifyChangeKeyValue for Windows 95 (see k95.h). Windows 95's ADVAPI32 exports it as a "not implemented" stub
 *  (it returns ERROR_CALL_NOT_IMPLEMENTED); Windows 98's asks VMM's registry to signal an event. What 98 does
 *  around that call, as its entry shows it:
 *  - a key handle ADVAPI32 cannot use locally (a remote key) -> ERROR_INVALID_HANDLE;
 *  - fAsynchronous FALSE: a manual-reset event of its own, registered, waited for (INFINITE), closed; the answer is
 *    0, or GetLastError when the wait fails;
 *  - fAsynchronous TRUE: the caller's event is registered and 0 is answered (VMM's ERROR_IO_PENDING becomes 0).
 *  Windows 95's VMM registry has no notification, so a watcher thread per process compares each watched key with
 *  what it held when the call was made, twice a second, and sets the event once when it differs (one notification
 *  per call, as on 98): REG_NOTIFY_CHANGE_NAME - the names of the subkeys; REG_NOTIFY_CHANGE_LAST_SET - the values
 *  (name, type, data); bWatchSubtree - the same in every subkey below (up to K95_RN_MAX_KEYS keys per watch).
 *  ATTRIBUTES and SECURITY: Windows 9x keys have neither (98 accepts them and never signals). What 98 answers, as
 *  verify/k98rnot.c measured it:
 *  - a filter with a bit above REG_NOTIFY_CHANGE_SECURITY (10h, 80000004h) -> ERROR_INVALID_PARAMETER; filter 0 is
 *    accepted; a NULL or bad event -> ERROR_INVALID_HANDLE (checked here after the key and the filter; 98's VMM
 *    order between bad key, bad filter and bad event together was not measured);
 *  - LAST_SET signals on every value write, also one that stores the same data again: the comparison cannot see
 *    that, so the writes themselves are reported (k95_rn_written): RegSetValueExA/W through kexbases
 *    (RegSetValueExA_fix) and RegSetValueA (below) of this process, on the watched key handle itself, or with a
 *    subkey name on a subtree watch's handle. A write through another handle to the same key, or by another
 *    process, is seen only when it changes something (9x key handles cannot be compared);
 *  - RegCloseKey of the watched key does not signal: the watch ends silently (RegCloseKey below). A key that
 *    cannot be read any more otherwise (deleted) signals its watches and ends them, as NT does (98 not measured).
 *  The notification cases give NT's (wine's) answers in tools/k95rntest.c. Watches are per process (KernelEx
 *  process storage), and kexbases calls the registry functions it imports itself, so programs see no difference.
 */

#include "k95.h"
#include "kexcoresdk.h"

#ifndef REG_NOTIFY_CHANGE_NAME
#define REG_NOTIFY_CHANGE_NAME 1
#define REG_NOTIFY_CHANGE_ATTRIBUTES 2
#define REG_NOTIFY_CHANGE_LAST_SET 4
#define REG_NOTIFY_CHANGE_SECURITY 8
#endif

#define K95_RN_MAX 32             /* watches per process */
#define K95_RN_MAX_KEYS 1024      /* keys compared per watch and pass (bWatchSubtree) */
#define K95_RN_PERIOD 500         /* ms between passes */

typedef struct
{
	HKEY key;
	BOOL subtree;
	DWORD filter;
	HANDLE ev;                    /* our duplicate of the caller's event */
	DWORD hash[2];                /* the state when the call was made */
} k95_rn_watch;

typedef struct
{
	CRITICAL_SECTION cs;
	HANDLE thread, wake;
	k95_rn_watch w[K95_RN_MAX];
	BYTE* data;                   /* value data buffer of the watcher thread */
	DWORD data_size;
} k95_rn_proc;

static int rn_index = -1;         /* shared by all processes (kexbases' sections are shared) */
static LONG rn_lock;

static k95_rn_proc* rn_proc(void)
{
	k95_rn_proc* p;
	if (rn_index < 0)
	{
		int i = kexPsAllocIndex();
		if (i < 0)
			return NULL;
		InterlockedCompareExchange((LONG*) &rn_index, i, -1);
	}
	p = (k95_rn_proc*) kexPsGetValue(rn_index);
	if (p)
		return p;
	while (InterlockedExchange(&rn_lock, 1))
		Sleep(1);
	p = (k95_rn_proc*) kexPsGetValue(rn_index);
	if (!p)
	{
		p = (k95_rn_proc*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(k95_rn_proc));
		if (p)
		{
			InitializeCriticalSection(&p->cs);
			kexPsSetValue(rn_index, p);
		}
	}
	InterlockedExchange(&rn_lock, 0);
	return p;
}

/* two independent 32-bit hashes (FNV-1a and a rotate/add sum), so a change goes unseen only if both collide */
typedef struct { DWORD a, b; } k95_rn_hash;

static void hash_bytes(k95_rn_hash* h, const void* d, DWORD n)
{
	const BYTE* p = (const BYTE*) d;
	while (n--)
	{
		h->a = (h->a ^ *p) * 16777619u;
		h->b = ((h->b << 5) | (h->b >> 27)) + *p + 0x9e3779b9u;
		p++;
	}
}

static void hash_dword(k95_rn_hash* h, DWORD v)
{
	hash_bytes(h, &v, sizeof(v));
}

/* the state of one key (and its subkeys with subtree); FALSE when the key itself cannot be read */
static BOOL hash_key(k95_rn_proc* p, HKEY k, DWORD filter, BOOL subtree, int depth, int* budget, k95_rn_hash* h)
{
	char name[MAX_PATH];
	DWORD i, nl, type, dl, subkeys = 0, values = 0;
	LONG r;
	if (RegQueryInfoKeyA(k, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
		return FALSE;
	if (--*budget < 0)
		return TRUE;
	if ((filter & REG_NOTIFY_CHANGE_LAST_SET) && !p->data)
	{
		/* with no data buffer RegEnumValueA only reports the sizes: one is always there */
		p->data = (BYTE*) HeapAlloc(GetProcessHeap(), 0, 4096);
		if (!p->data)
			return TRUE;
		p->data_size = 4096;
	}
	if (filter & REG_NOTIFY_CHANGE_LAST_SET)
	{
		for (i = 0 ; ; i++)
		{
			nl = sizeof(name);
			dl = p->data_size;
			r = RegEnumValueA(k, i, name, &nl, NULL, &type, p->data, &dl);
			if (r == ERROR_MORE_DATA && dl > p->data_size && dl < 0x1000000)
			{
				BYTE* n = (BYTE*) (p->data ? HeapReAlloc(GetProcessHeap(), 0, p->data, dl) : HeapAlloc(GetProcessHeap(), 0, dl));
				if (n)
				{
					p->data = n;
					p->data_size = dl;
					nl = sizeof(name);
					r = RegEnumValueA(k, i, name, &nl, NULL, &type, p->data, &dl);
				}
			}
			if (r != ERROR_SUCCESS && r != ERROR_MORE_DATA)
				break;
			hash_bytes(h, name, nl + 1);
			hash_dword(h, type);
			hash_dword(h, dl);
			if (r == ERROR_SUCCESS && p->data)
				hash_bytes(h, p->data, dl);
		}
	}
	if (!(filter & REG_NOTIFY_CHANGE_NAME) && !subtree)
		return TRUE;
	if (filter & REG_NOTIFY_CHANGE_NAME)
		hash_dword(h, subkeys);
	for (i = 0 ; RegEnumKeyA(k, i, name, sizeof(name)) == ERROR_SUCCESS ; i++)
	{
		if (filter & REG_NOTIFY_CHANGE_NAME)
			hash_bytes(h, name, lstrlenA(name) + 1);
		if (subtree && depth < 64 && *budget > 0)
		{
			HKEY sub;
			if (RegOpenKeyExA(k, name, 0, KEY_READ, &sub) == ERROR_SUCCESS)
			{
				hash_key(p, sub, filter, TRUE, depth + 1, budget, h);
				RegCloseKey(sub);
			}
		}
	}
	return TRUE;
}

static BOOL key_state(k95_rn_proc* p, HKEY k, DWORD filter, BOOL subtree, DWORD out[2])
{
	k95_rn_hash h = { 2166136261u, 0 };
	int budget = K95_RN_MAX_KEYS;
	if (!hash_key(p, k, filter, subtree, 0, &budget, &h))
		return FALSE;
	out[0] = h.a;
	out[1] = h.b;
	return TRUE;
}

/* the state of watch w now, read twice: a pass that runs while a subkey is deleted enumerates a shifted subkey list
 * and misses keys (seen under wine with verify/k98rnot.c: deleting an empty subkey signalled a LAST_SET subtree
 * watch, which 98 does not), so a state counts only when two reads in a row agree. FALSE: they did not agree;
 * now[2] is TRUE when the key cannot be read any more */
static BOOL rn_settled(k95_rn_proc* p, k95_rn_watch* w, DWORD now[3])
{
	DWORD again[2];
	BOOL ok = key_state(p, w->key, w->filter, w->subtree, now);
	if (ok && now[0] == w->hash[0] && now[1] == w->hash[1])
	{
		now[2] = FALSE;
		return TRUE;          /* unchanged: no second read needed */
	}
	if (ok != key_state(p, w->key, w->filter, w->subtree, again) || (ok && (again[0] != now[0] || again[1] != now[1])))
		return FALSE;
	now[2] = !ok;
	return TRUE;
}

static DWORD WINAPI watcher(LPVOID param)
{
	k95_rn_proc* p = (k95_rn_proc*) param;
	for (;;)
	{
		int i, active = 0;
		EnterCriticalSection(&p->cs);
		for (i = 0 ; i < K95_RN_MAX ; i++)
		{
			DWORD now[3];
			k95_rn_watch* w = p->w + i;
			if (!w->ev)
				continue;
			if (!rn_settled(p, w, now))
			{
				active++;             /* the keys changed during the pass: look again on the next one */
				continue;
			}
			if (now[2] || now[0] != w->hash[0] || now[1] != w->hash[1])
			{
				SetEvent(w->ev);
				CloseHandle(w->ev);
				w->ev = NULL;
				continue;
			}
			active++;
		}
		LeaveCriticalSection(&p->cs);
		WaitForSingleObject(p->wake, active ? K95_RN_PERIOD : INFINITE);
	}
	return 0;
}

/* register a watch on k that sets ev (duplicated here) once; an error code or 0 */
static LONG rn_add(HKEY k, BOOL subtree, DWORD filter, HANDLE ev)
{
	k95_rn_proc* p = rn_proc();
	HANDLE dup;
	DWORD state[2];
	LONG r = ERROR_NOT_ENOUGH_MEMORY;
	int i;
	if (!p)
		return r;
	if (!DuplicateHandle(GetCurrentProcess(), ev, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS))
		return ERROR_INVALID_HANDLE;
	EnterCriticalSection(&p->cs);
	if (!p->wake)
		p->wake = CreateEventA(NULL, FALSE, FALSE, NULL);
	if (p->wake && !p->thread)
	{
		DWORD tid;
		p->thread = CreateThread(NULL, 0, watcher, p, 0, &tid);
	}
	if (!p->thread)
		r = ERROR_NOT_ENOUGH_MEMORY;
	else if (!key_state(p, k, filter, subtree, state))
		r = ERROR_BADKEY;
	else
	{
		r = ERROR_NO_SYSTEM_RESOURCES;
		for (i = 0 ; i < K95_RN_MAX ; i++)
			if (!p->w[i].ev)
			{
				p->w[i].key = k;
				p->w[i].subtree = subtree;
				p->w[i].filter = filter;
				p->w[i].ev = dup;
				p->w[i].hash[0] = state[0];
				p->w[i].hash[1] = state[1];
				dup = NULL;
				r = ERROR_SUCCESS;
				break;
			}
	}
	LeaveCriticalSection(&p->cs);
	if (dup)
		CloseHandle(dup);
	else
		SetEvent(p->wake);
	return r;
}

K95API("ADVAPI32", LONG, RegNotifyChangeKeyValue, 20, (HKEY hKey, BOOL bWatchSubtree, DWORD dwNotifyFilter, HANDLE hEvent,
		BOOL fAsynchronous))
{
	DWORD err = GetLastError();   /* the answer is the return value; the last error stays as it was */
	HANDLE ev;
	LONG r;
	DWORD subkeys;
	r = RegQueryInfoKeyA(hKey, NULL, NULL, NULL, &subkeys, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
	if (r == ERROR_SUCCESS && (dwNotifyFilter & ~(DWORD) (REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_ATTRIBUTES
			| REG_NOTIFY_CHANGE_LAST_SET | REG_NOTIFY_CHANGE_SECURITY)))
		r = ERROR_INVALID_PARAMETER;
	else if (r == ERROR_SUCCESS && fAsynchronous)
		r = rn_add(hKey, bWatchSubtree, dwNotifyFilter, hEvent);   /* a NULL or bad event: ERROR_INVALID_HANDLE */
	else if (r == ERROR_SUCCESS)
	{
		ev = CreateEventA(NULL, TRUE, FALSE, NULL);
		if (!ev)
			return GetLastError();
		r = rn_add(hKey, bWatchSubtree, dwNotifyFilter, ev);
		if (r == ERROR_SUCCESS && WaitForSingleObject(ev, INFINITE) == WAIT_FAILED)
			r = GetLastError();
		CloseHandle(ev);
	}
	SetLastError(err);
	return r;
}

/* the watches of this process on key k that a value write reports: on k itself (sub FALSE), or in a subkey below k
 * (sub TRUE: subtree watches only); with drop the watches on k end without a signal (k is being closed) */
static void rn_hit(HKEY k, BOOL sub, BOOL drop)
{
	k95_rn_proc* p;
	DWORD err;
	int i;
	if (rn_index < 0 || !(p = (k95_rn_proc*) kexPsGetValue(rn_index)))
		return;
	err = GetLastError();
	EnterCriticalSection(&p->cs);
	for (i = 0 ; i < K95_RN_MAX ; i++)
	{
		k95_rn_watch* w = p->w + i;
		if (!w->ev || w->key != k)
			continue;
		if (!drop && (!(w->filter & REG_NOTIFY_CHANGE_LAST_SET) || (sub && !w->subtree)))
			continue;
		if (!drop)
			SetEvent(w->ev);
		CloseHandle(w->ev);
		w->ev = NULL;
	}
	LeaveCriticalSection(&p->cs);
	SetLastError(err);
}

extern "C" void k95_rn_written(HKEY k, BOOL sub)
{
	rn_hit(k, sub, FALSE);
}

/* RegSetValueA writes the default value of hKey or of its subkey lpSubKey */
K95API("ADVAPI32", LONG, RegSetValueA, 20, (HKEY hKey, LPCSTR lpSubKey, DWORD dwType, LPCSTR lpData, DWORD cbData))
{
	LONG r = RegSetValueA(hKey, lpSubKey, dwType, lpData, cbData);
	if (r == ERROR_SUCCESS)
		k95_rn_written(hKey, lpSubKey && *lpSubKey);
	return r;
}

/* the watches on the key end before the handle goes (the watcher thread must not read a closed or reused handle) */
K95API("ADVAPI32", LONG, RegCloseKey, 4, (HKEY hKey))
{
	rn_hit(hKey, FALSE, TRUE);
	return RegCloseKey(hKey);
}
