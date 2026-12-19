/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  RunOnce values with long names (inventory item RUNONCE), the part that runs in KernelEx programs.
 *  Measured (verify/k98ronc.c, parity logs s98f/u95e): Windows 95's start-up RunOnce pass skips every value of
 *  HKLM/HKCU Software\Microsoft\Windows\CurrentVersion\RunOnce whose name is 32 characters or longer, never deletes
 *  it (it stays for good) and still runs the values after it; Windows 98 SE runs names up to 255 characters, each
 *  deleted before it runs. The pass belongs to 95 and runs every program's values, so it is not changed; only the
 *  values KernelEx programs write get 98's treatment:
 *    - here (RegSetValueExA/W through kexbases, Advapi32/RegSetValueExA_fix.c, Windows 95 only): when a KernelEx
 *      program has written a value with a name of 32 or more characters and that value is now in HKLM's or HKCU's
 *      RunOnce key, its name is recorded as a value of Software\KernelEx\RunOnce95 in the same root (HKCU's record
 *      stays with the user it belongs to). Recorded only while HKLM\Software\KernelEx exists (not while KernelEx is
 *      being removed);
 *    - KernelEx.dll at the next start (core/runonce95.cpp, MprStart in MPREXE) gives each recorded value that is
 *      still there a unique name of 31 characters or less in its place in the key's order, so 95's pass runs and
 *      deletes it as 98 does, and drops the records.
 *  9x key handles cannot be compared, so "the value is in RunOnce" is: RunOnce of that root holds a value of that
 *  name with the type and data just written, and (when 95 answers RegQueryInfoKeyA for both) the same number of
 *  values and the same longest value name as the key written to. A value of the same name, type and data that a
 *  Windows 95 program put into the other root's RunOnce would be recorded too.
 */

#include "k95.h"
#include <string.h>

#define K95_RO_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define K95_RO_LIMIT 32           /* measured: names of 32 or more characters are skipped by Windows 95 */

static BOOL same_key(HKEY written, HKEY runonce, LPCSTR name, DWORD type, const BYTE* data, DWORD cb)
{
	DWORD t, size = 0, n1, n2, m1, m2;
	BYTE small[256];
	BYTE* buf = small;
	BOOL same;
	if (RegQueryValueExA(runonce, name, NULL, &t, NULL, &size) || t != type)
		return FALSE;
	/* a string may be stored one byte longer or shorter (the terminating zero) than the caller's length */
	if (size != cb && !((type == REG_SZ || type == REG_EXPAND_SZ) && (size == cb + 1 || size + 1 == cb)))
		return FALSE;
	if (size > sizeof(small) && !(buf = (BYTE*) HeapAlloc(GetProcessHeap(), 0, size)))
		return FALSE;
	same = !RegQueryValueExA(runonce, name, NULL, &t, buf, &size) && !memcmp(buf, data, size < cb ? size : cb);
	if (buf != small)
		HeapFree(GetProcessHeap(), 0, buf);
	if (same && !RegQueryInfoKeyA(written, NULL, NULL, NULL, NULL, NULL, NULL, &n1, &m1, NULL, NULL, NULL)
			&& !RegQueryInfoKeyA(runonce, NULL, NULL, NULL, NULL, NULL, NULL, &n2, &m2, NULL, NULL, NULL))
		same = n1 == n2 && m1 == m2;
	return same;
}

/* RegSetValueExA_fix after a successful write on Windows 95 */
extern "C" void k95_runonce_written(HKEY hKey, LPCSTR name, DWORD type, const BYTE* data, DWORD cb)
{
	static const HKEY roots[2] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
	HKEY kex, ro, rec;
	int i;
	if (!name || lstrlenA(name) < K95_RO_LIMIT || (!data && cb))
		return;
	/* MPREXE loads kexbases for KernelEx's start but is not a KernelEx program (as k95_dirnul.c) */
	if (GetModuleHandleA("MPREXE.EXE"))
		return;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\KernelEx", 0, KEY_QUERY_VALUE, &kex))
		return;   /* KernelEx is being removed: nothing will rename the value */
	RegCloseKey(kex);
	for (i = 0 ; i < 2 ; i++)
	{
		BOOL same;
		if (RegOpenKeyExA(roots[i], K95_RO_KEY, 0, KEY_QUERY_VALUE, &ro))
			continue;
		same = same_key(hKey, ro, name, type, data, cb);
		RegCloseKey(ro);
		if (same && !RegCreateKeyA(roots[i], "Software\\KernelEx\\RunOnce95", &rec))
		{
			DWORD one = 1;
			RegSetValueExA(rec, name, 0, REG_DWORD, (const BYTE*) &one, sizeof(one));
			RegCloseKey(rec);
		}
	}
}
