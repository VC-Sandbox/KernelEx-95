/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Registry keys with more than 64 KB of values. Both systems keep a key's values in one record of a 64 KB block; when
 *  it is full Windows 95's RegSetValueEx fails with ERROR_OUTOFMEMORY (about 60 KB, less with many small values), while
 *  Windows 98 goes on in further records, which hang below the key like subkeys nobody sees (names "1", "2", ...; seen in
 *  files 98's RegSaveKey wrote). Here the same is done with ordinary subkeys, Windows 95 only, for programs KernelEx
 *  runs: what does not fit goes to <key>\K95~more\1, \2, ... As 98 does it (verify/k98rbig.c, measured on 98 SE):
 *    write      a value that exists is written where it is; one that no longer fits there moves; a new or moved value
 *               goes into the first record with room for it, or into a new one behind the others
 *    query, delete  the key itself first, then the records in their order
 *    enumerate  the key's own values, then those of each record; counts and longest name/data over all of them
 *    subkeys    K95~more is not listed and not counted
 *    delete     deleting the key removes its records (95 deletes subkeys with a key); the last value of the last record
 *               takes K95~more along
 *  The default value always stays in the key itself (95 answers a query for a missing default with an empty text, so a
 *  default elsewhere would not be found): when the key is full another value makes room for it.
 *  Saving, loading and copying a key as a tree take the records along.
 *  Changes to the records are made under a mutex; a value that moves is written to its new place before the old one is
 *  deleted, so a program that ends in between loses nothing (the first copy counts; the next write or delete removes the
 *  others). K95~more is deleted only when every record was opened and found empty.
 *  Cost while a key has no records: one failing RegOpenKeyEx per write, delete, missing value, subkey listed and key
 *  information.
 *  Limits (WIN95.md): programs KernelEx does not run, and 95's own DLLs, see the first record only and a subkey
 *  K95~more; one value holds at most 16300 bytes (98: 16384).
 *  The functions here stand below the typed default values (k95_regdef.c) and use ADVAPI32's own.
 */

#include "k95.h"
#include <string.h>
#define K95_REGBIG_C
#include "k95regbig.h"

#define MORE "K95~more"
#define MORE_LEN 9     /* as RegQueryInfoKey counts it, with the zero at the end */
#define IS_DEFAULT(name) (!(name) || !(name)[0])

static BOOL open_more(HKEY k, HKEY* more)
{
	/* the performance and dynamic data keys are no stored keys */
	if (k == HKEY_DYN_DATA || k == HKEY_PERFORMANCE_DATA)
		return FALSE;
	return RegOpenKeyExA(k, MORE, 0, KEY_ALL_ACCESS, more) == ERROR_SUCCESS;
}

/* record n (1...) below K95~more; ERROR_FILE_NOT_FOUND: there are no more. Any other error is a failure, not the end */
static LONG open_record(HKEY more, DWORD n, HKEY* rec)
{
	char name[12];
	LONG r;
	wsprintfA(name, "%lu", n);
	r = RegOpenKeyExA(more, name, 0, KEY_ALL_ACCESS, rec);
	if (r != ERROR_SUCCESS)
		*rec = NULL;
	return r;
}

static BOOL has_value(HKEY k, LPCSTR name)
{
	return RegQueryValueExA(k, name, NULL, NULL, NULL, NULL) == ERROR_SUCCESS;
}

static LONG count_values(HKEY k, DWORD* n)
{
	*n = 0;
	return RegQueryInfoKeyA(k, NULL, NULL, NULL, NULL, NULL, NULL, n, NULL, NULL, NULL, NULL);
}

/* a mutex, not a lock in kexbases' shared data: it is freed when its owner ends; and not waited for without end, as its
 * owner may be stopped (a debugger). The registry functions leave the last error alone, so it is put back */
static HANDLE lock(void)
{
	DWORD err = GetLastError(), w;
	HANDLE m = CreateMutexA(NULL, FALSE, "KernelEx.RegistryRecords");
	if (m && (w = WaitForSingleObject(m, 10000)) != WAIT_OBJECT_0 && w != WAIT_ABANDONED)
	{
		CloseHandle(m);
		m = NULL;
	}
	SetLastError(err);
	return m;
}

static void unlock(HANDLE m)
{
	DWORD err = GetLastError();
	if (m)
	{
		ReleaseMutex(m);
		CloseHandle(m);
	}
	SetLastError(err);
}

/* K95~more goes when it is certain that no record holds a value: each one opened and counted, and then none left; and
 * only under the mutex (m), or another writer could be filling a record just counted */
static void drop_empty(HKEY k, HANDLE m)
{
	HKEY more, rec;
	DWORD n, used = 0;
	LONG r;
	if (!m || !open_more(k, &more))
		return;
	for (n = 1 ; (r = open_record(more, n, &rec)) == ERROR_SUCCESS ; n++)
	{
		r = count_values(rec, &used);
		RegCloseKey(rec);
		if (r != ERROR_SUCCESS || used)
			break;
	}
	RegCloseKey(more);
	if (r == ERROR_FILE_NOT_FOUND)
		RegDeleteKeyA(k, MORE);
}

/* delete name from every record but record "keep" */
static LONG purge(HKEY more, LPCSTR name, DWORD keep)
{
	HKEY rec;
	DWORD n;
	LONG r = ERROR_FILE_NOT_FOUND;
	for (n = 1 ; open_record(more, n, &rec) == ERROR_SUCCESS ; n++)
	{
		if (n != keep && RegDeleteValueA(rec, name) == ERROR_SUCCESS)
			r = ERROR_SUCCESS;
		RegCloseKey(rec);
	}
	return r;
}

/* write a value the key does not have yet, or that no longer fits into record "skip" (0: the key itself, NOWHERE: it is
 * new), to the first other place with room; *place: where; m: the mutex */
#define NOWHERE ((DWORD) -1)
static LONG insert(HKEY k, DWORD skip, LPCSTR name, DWORD type, CONST BYTE* data, DWORD size, DWORD* place, HANDLE m)
{
	char num[12];
	HKEY more, rec;
	DWORD n, made;
	LONG r, o;
	*place = 0;
	if (skip != 0)
	{
		r = RegSetValueExA(k, name, 0, type, data, size);
		if (r != ERROR_OUTOFMEMORY)
			return r;
	}
	if (RegCreateKeyA(k, MORE, &more) != ERROR_SUCCESS)
		return ERROR_OUTOFMEMORY;
	r = ERROR_OUTOFMEMORY;
	for (n = 1 ; (o = open_record(more, n, &rec)) == ERROR_SUCCESS ; n++)
	{
		if (n != skip)
			r = RegSetValueExA(rec, name, 0, type, data, size);
		RegCloseKey(rec);
		if (r != ERROR_OUTOFMEMORY)
			break;
	}
	if (o == ERROR_FILE_NOT_FOUND)
	{
		wsprintfA(num, "%lu", n);
		if (RegCreateKeyExA(more, num, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &rec, &made) == ERROR_SUCCESS)
		{
			r = RegSetValueExA(rec, name, 0, type, data, size);
			RegCloseKey(rec);
			if (r != ERROR_SUCCESS && made == REG_CREATED_NEW_KEY)     /* the registry itself is full */
				RegDeleteKeyA(more, num);
		}
	}
	RegCloseKey(more);
	*place = n;
	if (r != ERROR_SUCCESS)
		drop_empty(k, m);
	return r;
}

/* move the last named value of the key itself to a record: room for the default value */
static BOOL make_room(HKEY k, HANDLE m)
{
	char name[256];
	BYTE *data, *now;
	DWORD i, n, type, size, type2, size2, place, tries;
	HKEY more;
	LONG r;
	BOOL ok = FALSE;
	if (!(data = (BYTE*) HeapAlloc(GetProcessHeap(), 0, 2 * 65536)))
		return FALSE;
	now = data + 65536;
	if (count_values(k, &i) != ERROR_SUCCESS)
		i = 0;
	while (i-- > 0)
	{
		n = sizeof(name);
		size = 65536;
		if (RegEnumValueA(k, i, name, &n, NULL, &type, data, &size) != ERROR_SUCCESS || !name[0])
			continue;
		if (insert(k, 0, name, type, data, size, &place, m) != ERROR_SUCCESS)
			break;
		/* a writer that saw no records yet does not wait for the mutex: take what it wrote along. The value leaves the key
		 * only when the record holds what the key holds */
		for (tries = 0 ; !ok && tries < 8 ; tries++)
		{
			size2 = 65536;
			r = RegQueryValueExA(k, name, NULL, &type2, now, &size2);
			if (r == ERROR_FILE_NOT_FOUND)      /* it was deleted meanwhile */
			{
				place = 0;
				ok = TRUE;
			}
			else if (r != ERROR_SUCCESS)
				break;
			else if (type2 == type && size2 == size && !memcmp(data, now, size))
				ok = TRUE;
			else
			{
				type = type2;
				size = size2;
				memcpy(data, now, size);
				if (insert(k, 0, name, type, data, size, &place, m) != ERROR_SUCCESS)
					break;
			}
		}
		if (!ok)
			break;                              /* the key's own copy goes on counting */
		if (open_more(k, &more))
		{
			purge(more, name, place);           /* older copies in other records */
			RegCloseKey(more);
		}
		if (place)
			RegDeleteValueA(k, name);
		break;
	}
	HeapFree(GetProcessHeap(), 0, data);
	return ok;
}

extern "C" BOOL k95_big_has(HKEY k)
{
	HKEY more;
	if (!k95_is_win95() || !open_more(k, &more))
		return FALSE;
	RegCloseKey(more);
	return TRUE;
}

extern "C" LONG k95_big_set(HKEY k, LPCSTR name, DWORD res, DWORD type, CONST BYTE* data, DWORD size)
{
	HKEY more = NULL, rec;
	HANDLE m;
	DWORD n, place = 0;
	LONG r;
	if (!k95_is_win95())
		return RegSetValueExA(k, name, res, type, data, size);
	if (IS_DEFAULT(name) || !open_more(k, &more))
	{
		r = RegSetValueExA(k, name, res, type, data, size);
		if (r != ERROR_OUTOFMEMORY)
			return r;
	}
	m = lock();
	if (IS_DEFAULT(name))
	{
		while (r == ERROR_OUTOFMEMORY && make_room(k, m))
			r = RegSetValueExA(k, name, res, type, data, size);
		drop_empty(k, m);
		unlock(m);
		return r;
	}
	/* opened again: the one before the mutex may be deleted by now. For the first value that does not fit it is made
	 * before anything moves, so other writers wait from now on */
	if (more)
		RegCloseKey(more);
	if (RegCreateKeyA(k, MORE, &more) != ERROR_SUCCESS)
	{
		unlock(m);
		return ERROR_OUTOFMEMORY;
	}
	if (has_value(k, name))
	{
		r = RegSetValueExA(k, name, res, type, data, size);
		if (r == ERROR_OUTOFMEMORY && (r = insert(k, 0, name, type, data, size, &place, m)) == ERROR_SUCCESS)
			RegDeleteValueA(k, name);
	}
	else
	{
		for (n = 1 ; (r = open_record(more, n, &rec)) == ERROR_SUCCESS && !has_value(rec, name) ; n++)
			RegCloseKey(rec);
		if (r == ERROR_SUCCESS)
		{
			place = n;
			r = RegSetValueExA(rec, name, res, type, data, size);
			if (r == ERROR_OUTOFMEMORY && (r = insert(k, n, name, type, data, size, &place, m)) == ERROR_SUCCESS)
				RegDeleteValueA(rec, name);
			RegCloseKey(rec);
		}
		else if (r == ERROR_FILE_NOT_FOUND)
			r = insert(k, NOWHERE, name, type, data, size, &place, m);
	}
	/* an older copy a program left that ended while it moved the value, or that KernelEx does not run */
	if (r == ERROR_SUCCESS)
		purge(more, name, place);
	RegCloseKey(more);
	drop_empty(k, m);
	unlock(m);
	return r;
}

static LONG query_records(HKEY more, LPCSTR name, LPDWORD res, LPDWORD type, LPBYTE data, LPDWORD size, DWORD given)
{
	DWORD n;
	HKEY rec;
	LONG r = ERROR_FILE_NOT_FOUND;
	for (n = 1 ; r == ERROR_FILE_NOT_FOUND && open_record(more, n, &rec) == ERROR_SUCCESS ; n++)
	{
		if (size)
			*size = given;
		r = RegQueryValueExA(rec, name, res, type, data, size);
		RegCloseKey(rec);
	}
	return r;
}

extern "C" LONG k95_big_query(HKEY k, LPCSTR name, LPDWORD res, LPDWORD type, LPBYTE data, LPDWORD size)
{
	DWORD given = size ? *size : 0;
	HKEY more;
	HANDLE m;
	LONG r = RegQueryValueExA(k, name, res, type, data, size);
	if (r != ERROR_FILE_NOT_FOUND || !k95_is_win95() || IS_DEFAULT(name) || !open_more(k, &more))
		return r;
	r = query_records(more, name, res, type, data, size, given);
	RegCloseKey(more);
	if (r != ERROR_SUCCESS && r != ERROR_MORE_DATA)
	{
		/* another program may have moved it meanwhile to a place already looked at, or deleted a record */
		m = lock();
		if (size)
			*size = given;
		r = RegQueryValueExA(k, name, res, type, data, size);
		if (r == ERROR_FILE_NOT_FOUND && open_more(k, &more))
		{
			r = query_records(more, name, res, type, data, size, given);
			RegCloseKey(more);
		}
		unlock(m);
	}
	return r;
}

extern "C" LONG k95_big_enum(HKEY k, DWORD index, LPSTR name, LPDWORD nlen, LPDWORD res, LPDWORD type, LPBYTE data,
	LPDWORD size)
{
	DWORD n, c, givenname = nlen ? *nlen : 0, given = size ? *size : 0;
	HKEY more, rec;
	LONG r = RegEnumValueA(k, index, name, nlen, res, type, data, size);
	if (r != ERROR_NO_MORE_ITEMS || !k95_is_win95() || !open_more(k, &more))
		return r;
	count_values(k, &c);
	for (n = 1 ; index >= c && open_record(more, n, &rec) == ERROR_SUCCESS ; n++)
	{
		index -= c;
		count_values(rec, &c);
		if (index < c)
		{
			if (nlen)
				*nlen = givenname;
			if (size)
				*size = given;
			r = RegEnumValueA(rec, index, name, nlen, res, type, data, size);
			if (r == ERROR_KEY_DELETED || r == ERROR_BADKEY)     /* the record went meanwhile */
				r = ERROR_NO_MORE_ITEMS;
		}
		RegCloseKey(rec);
	}
	RegCloseKey(more);
	return r;
}

extern "C" LONG k95_big_delete(HKEY k, LPCSTR name)
{
	HKEY more;
	HANDLE m;
	LONG r;
	if (!k95_is_win95() || IS_DEFAULT(name) || !open_more(k, &more))
		return RegDeleteValueA(k, name);
	/* every copy goes, or an older one would come back */
	RegCloseKey(more);
	m = lock();
	r = RegDeleteValueA(k, name);
	if ((r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) && open_more(k, &more))
	{
		if (purge(more, name, 0) == ERROR_SUCCESS)
			r = ERROR_SUCCESS;
		RegCloseKey(more);
		drop_empty(k, m);
	}
	unlock(m);
	return r;
}

/* the place of K95~more among the subkeys, -1: none */
static DWORD more_index(HKEY k)
{
	char name[MAX_PATH];
	DWORD i;
	HKEY more;
	if (!k95_is_win95() || !open_more(k, &more))
		return (DWORD) -1;
	RegCloseKey(more);
	for (i = 0 ; RegEnumKeyA(k, i, name, sizeof(name)) == ERROR_SUCCESS ; i++)
		if (!lstrcmpiA(name, MORE))
			return i;
	return (DWORD) -1;
}

extern "C" LONG k95_big_info(HKEY k, LPSTR cls, LPDWORD ncls, LPDWORD res, LPDWORD subkeys, LPDWORD maxsub, LPDWORD maxcls,
	LPDWORD values, LPDWORD maxname, LPDWORD maxdata, LPDWORD sec, PFILETIME ft)
{
	char name[MAX_PATH];
	DWORD i, n, v, mn, md;
	HKEY more, rec;
	LONG r = RegQueryInfoKeyA(k, cls, ncls, res, subkeys, maxsub, maxcls, values, maxname, maxdata, sec, ft);
	if (r != ERROR_SUCCESS || (!subkeys && !maxsub && !values && !maxname && !maxdata) || !k95_is_win95() ||
			!open_more(k, &more))
		return r;
	if (subkeys && *subkeys)
		--*subkeys;
	if (maxsub && *maxsub == MORE_LEN)
		for (i = 0, *maxsub = 0 ; RegEnumKeyA(k, i, name, sizeof(name)) == ERROR_SUCCESS ; i++)
			if ((n = lstrlenA(name) + 1) > *maxsub && lstrcmpiA(name, MORE))
				*maxsub = n;
	for (n = 1 ; open_record(more, n, &rec) == ERROR_SUCCESS ; n++)
	{
		if (RegQueryInfoKeyA(rec, NULL, NULL, NULL, NULL, NULL, NULL, &v, &mn, &md, NULL, NULL) == ERROR_SUCCESS)
		{
			if (values)
				*values += v;
			if (maxname && mn > *maxname)
				*maxname = mn;
			if (maxdata && md > *maxdata)
				*maxdata = md;
		}
		RegCloseKey(rec);
	}
	RegCloseKey(more);
	return r;
}

K95API("ADVAPI32", LONG, RegEnumKeyA, 16, (HKEY hKey, DWORD dwIndex, LPSTR lpName, DWORD cchName))
{
	DWORD m = more_index(hKey);
	return RegEnumKeyA(hKey, dwIndex >= m && dwIndex != (DWORD) -1 ? dwIndex + 1 : dwIndex, lpName, cchName);
}

K95API("ADVAPI32", LONG, RegEnumKeyExA, 32, (HKEY hKey, DWORD dwIndex, LPSTR lpName, LPDWORD lpcchName, LPDWORD lpReserved,
	LPSTR lpClass, LPDWORD lpcchClass, PFILETIME lpftLastWriteTime))
{
	DWORD m = more_index(hKey);
	return RegEnumKeyExA(hKey, dwIndex >= m && dwIndex != (DWORD) -1 ? dwIndex + 1 : dwIndex, lpName, lpcchName, lpReserved,
			lpClass, lpcchClass, lpftLastWriteTime);
}
