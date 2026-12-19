/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  RunOnce values with long names (inventory item RUNONCE), the part that runs at the start of Windows 95.
 *  Windows 95's start-up RunOnce pass skips every value of HKLM/HKCU Software\Microsoft\Windows\CurrentVersion\RunOnce
 *  whose name is 32 characters or longer and never deletes it; the values after it still run, each deleted before it
 *  runs. Windows 98 SE runs names up to 255 characters in the same way, in the key's order (measured,
 *  verify/k98ronc.c, parity logs s98f/u95e). kexbases records the long names KernelEx programs wrote into RunOnce
 *  (apilibs/kexbases/k95/k95_runonce.c) as values of Software\KernelEx\RunOnce95 in the same root. Here, in MPREXE
 *  (MprStart), before the shell starts and runs the pass:
 *    - a record whose value is not in RunOnce any more (deleted meanwhile) is dropped;
 *    - every value from the first recorded one to the end of the key is written again in the key's order, the
 *      recorded ones under a new name of 31 characters or less (the first 26 characters without a leading '!',
 *      then '~' and the lowest number that makes it unique in the key), the others unchanged (name, type and data).
 *      A value written again goes to the end of the key's order (or back to its own place), so after the whole
 *      tail has been written again the order is the one the program wrote, as 98 runs it. Values before the first
 *      recorded one are not touched. 98 deleted the '!' value before running it as any other (measured), so the
 *      new name has no '!'. A long name not recorded (written by a Windows 95 program) keeps its long name and
 *      stays as 95 leaves it;
 *    - the records are deleted (the key when empty, and HKCU\Software\KernelEx when that is then empty).
 *      A write that fails (value not deleted, or not written again) stops the step there: the values after it keep
 *      their place and data and the records stay, so the next start does the rest.
 *  HKLM's records and those of the HKCU that is loaded when MPREXE starts are handled; with user profiles, records in
 *  a user's own hive wait until that user's hive is HKCU at a start (not measured). Windows 98/ME: never called.
 */

#include <windows.h>
#include <string.h>
#include "debug.h"

#define RO_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define REC_KEY "Software\\KernelEx\\RunOnce95"
#define RO_LIMIT 32                 /* names of 32 characters or more are skipped by 95 */
#define RO_MAX_VALUES 512
#define RO_MAX_RECORDS 256
#define RO_NAME 260                 /* 95 keeps value names up to 255 characters (k98ronc wrote 255) */

struct ro_value
{
	char name[RO_NAME];
	char newname[RO_NAME];
	DWORD type, size;
	BYTE* data;
	bool recorded;
};

static bool name_used(ro_value* v, int n, const char* s)
{
	for (int i = 0 ; i < n ; i++)
		if (!lstrcmpi(v[i].name, s) || (v[i].newname[0] && !lstrcmpi(v[i].newname, s)))
			return true;
	return false;
}

/* a unique name of 31 characters or less for v[i] */
static bool short_name(ro_value* v, int n, int i)
{
	const char* s = v[i].name;
	char base[32];
	int l = 0;
	while (*s == '!')
		s++;
	while (s[l] && l < 26)
	{
		int c = IsDBCSLeadByte((BYTE) s[l]) && s[l + 1] ? 2 : 1;
		if (l + c > 26)
			break;
		l += c;
	}
	memcpy(base, s, l);
	base[l] = 0;
	for (unsigned k = 1 ; k < 10000 ; k++)
	{
		char cand[40];
		wsprintf(cand, "%s~%u", base, k);
		if (!name_used(v, n, cand))
		{
			lstrcpy(v[i].newname, cand);
			return true;
		}
	}
	return false;
}

static void drop_records(HKEY root, HKEY rec, char (*names)[RO_NAME], int nrec)
{
	DWORD values = 1, subkeys = 1;
	HKEY kex;
	for (int i = 0 ; i < nrec ; i++)
		RegDeleteValue(rec, names[i]);
	if (RegQueryInfoKey(rec, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL) || values || subkeys)
		return;
	RegDeleteKey(root, REC_KEY);
	if (root != HKEY_CURRENT_USER || RegOpenKeyEx(root, "Software\\KernelEx", 0, KEY_QUERY_VALUE, &kex))
		return;
	values = subkeys = 1;
	if (RegQueryInfoKey(kex, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL))
		values = 1;
	RegCloseKey(kex);
	if (!values && !subkeys)
		RegDeleteKey(root, "Software\\KernelEx");   /* empty: created only for the record */
}

static void runonce95_root(HKEY root, const char* rootname)
{
	HKEY rec, ro;
	char (*names)[RO_NAME];
	ro_value* v;
	int nrec = 0, n = 0, first = -1, i;
	bool complete = true;
	if (RegOpenKeyEx(root, REC_KEY, 0, KEY_ALL_ACCESS, &rec))
		return;
	names = (char (*)[RO_NAME]) HeapAlloc(GetProcessHeap(), 0, RO_MAX_RECORDS * RO_NAME);
	v = (ro_value*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, RO_MAX_VALUES * sizeof(ro_value));
	if (!names || !v)
		goto out;
	for (i = 0 ; nrec < RO_MAX_RECORDS ; i++)
	{
		DWORD l = RO_NAME;
		if (RegEnumValue(rec, i, names[nrec], &l, NULL, NULL, NULL, NULL))
			break;
		nrec++;
	}
	if (!RegOpenKeyEx(root, RO_KEY, 0, KEY_ALL_ACCESS, &ro))
	{
		/* the key's values in its order */
		for (i = 0 ; ; i++)
		{
			DWORD l = RO_NAME, t, size = 0;
			if (n == RO_MAX_VALUES)
			{
				complete = false;
				break;
			}
			if (RegEnumValue(ro, i, v[n].name, &l, NULL, &t, NULL, &size))
				break;
			v[n].type = t;
			v[n].size = size;
			if (lstrlen(v[n].name) >= RO_LIMIT)
				for (int j = 0 ; j < nrec ; j++)
					if (!lstrcmpi(names[j], v[n].name))
						v[n].recorded = true;
			if (v[n].recorded && first < 0)
				first = n;
			n++;
		}
		/* the tail from the first recorded value: data, then new names */
		for (i = first ; complete && first >= 0 && i < n ; i++)
		{
			DWORD size = v[i].size, t;
			if (!v[i].name[0])
				continue;       /* the default value keeps its place */
			v[i].data = (BYTE*) HeapAlloc(GetProcessHeap(), 0, size ? size : 1);
			if (!v[i].data || RegQueryValueEx(ro, v[i].name, NULL, &t, v[i].data, &size) || t != v[i].type)
				complete = false;
			else
				v[i].size = size;
			if (complete && v[i].recorded && !short_name(v, n, i))
				complete = false;
		}
		/* written again in order: each one goes after the ones written before it */
		for (i = first ; complete && first >= 0 && i < n ; i++)
		{
			const char* to = v[i].recorded ? v[i].newname : v[i].name;
			LONG r;
			if (!v[i].name[0])
				continue;
			r = RegDeleteValue(ro, v[i].name);
			if (!r && (r = RegSetValueEx(ro, to, 0, v[i].type, v[i].data, v[i].size)) && v[i].recorded)
				RegSetValueEx(ro, v[i].name, 0, v[i].type, v[i].data, v[i].size);   /* keep it as it was */
			DBGPRINTF(("runonce95: %s %s -> %s (%d)\n", rootname, v[i].name, to, r));
			/* a failed write (registry full?) stops here: the values after it keep their place and data, the
			 * records stay for the next start */
			if (r)
				complete = false;
		}
		for (i = 0 ; i < n ; i++)
			if (v[i].data)
				HeapFree(GetProcessHeap(), 0, v[i].data);
		RegCloseKey(ro);
	}
	if (complete)
		drop_records(root, rec, names, nrec);
	else
		DBGPRINTF(("runonce95: %s RunOnce not rewritten (%d values)\n", rootname, n));
out:
	RegCloseKey(rec);
	if (names)
		HeapFree(GetProcessHeap(), 0, names);
	if (v)
		HeapFree(GetProcessHeap(), 0, v);
}

void runonce95_boot()
{
	runonce95_root(HKEY_LOCAL_MACHINE, "HKLM");
	runonce95_root(HKEY_CURRENT_USER, "HKCU");
}
