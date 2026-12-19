/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Folders removed at the next start (inventory item DIRNUL), the part that runs at the start of Windows 95.
 *  kexbases records the WININIT.INI "DIRNUL=" lines that KernelEx programs wrote (apilibs/kexbases/k95/k95_dirnul.c)
 *  as values of HKLM\Software\KernelEx\Dirnul95. Windows 95's WININIT has deleted the files (NUL= lines) before
 *  Windows started but not the folders; Windows 98's WININIT removes them. Here, in MPREXE before the shell starts
 *  (MprStart), each recorded folder is removed with RemoveDirectoryA in the recorded order (an empty folder only -
 *  reasoned: WININIT removes a folder as DOS does; verify/k98dirn.c shows what 98 does with a folder that is not
 *  empty), then the records are deleted. A record whose line is in a WININIT.INI written during this start already is
 *  kept for the next start. Windows 98/ME: never called.
 */

#include <windows.h>
#include <string.h>
#include "debug.h"

static char* read_wininit(void)
{
	char path[MAX_PATH];
	HANDLE f;
	DWORD l, size, got = 0;
	char* buf;
	l = GetWindowsDirectory(path, MAX_PATH - 13);
	if (!l || l >= MAX_PATH - 13)
		return NULL;
	if (path[l - 1] != '\\')
		path[l++] = '\\';
	lstrcpy(path + l, "WININIT.INI");
	f = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return NULL;
	size = GetFileSize(f, NULL);
	if (size == (DWORD) -1 || size > 1024 * 1024 || !(buf = (char*) HeapAlloc(GetProcessHeap(), 0, size + 1)))
	{
		CloseHandle(f);
		return NULL;
	}
	if (!ReadFile(f, buf, size, &got, NULL))
		got = 0;
	CloseHandle(f);
	buf[got] = 0;
	CharUpperBuff(buf, got);
	return buf;
}

/* is "DIRNUL=<folder>" (any case, no blanks) still pending in this start's WININIT.INI */
static bool pending(const char* wininit, const char* folder)
{
	char line[MAX_PATH + 8];
	if (!wininit || lstrlen(folder) >= MAX_PATH)
		return false;
	lstrcpy(line, "DIRNUL=");
	lstrcat(line, folder);
	CharUpperBuff(line, lstrlen(line));
	for (const char* p = wininit ; (p = strstr(p, line)) != NULL ; p++)
	{
		char c = p[lstrlen(line)];
		if (!c || c == '\r' || c == '\n' || c == ' ' || c == '\t')
			return true;
	}
	return false;
}

#define DIRNUL95_MAX 256

void dirnul95_boot()
{
	HKEY k;
	DWORD i, j, n = 0, kept = 0;
	char name[MAX_PATH];
	char* wininit;
	char (*folder)[MAX_PATH];
	DWORD* seq;
	if (RegOpenKeyEx(HKEY_LOCAL_MACHINE, "Software\\KernelEx\\Dirnul95", 0, KEY_ALL_ACCESS, &k))
		return;
	folder = (char (*)[MAX_PATH]) HeapAlloc(GetProcessHeap(), 0, DIRNUL95_MAX * (MAX_PATH + sizeof(DWORD)));
	if (!folder)
	{
		RegCloseKey(k);
		return;
	}
	seq = (DWORD*) (folder + DIRNUL95_MAX);
	wininit = read_wininit();
	/* all records first, in the order they were written (the DWORD data), then removed and deleted */
	for (i = 0 ; n < DIRNUL95_MAX ; i++)
	{
		DWORD l = sizeof(name), t, v = 0, vs = sizeof(v);
		if (RegEnumValue(k, i, name, &l, NULL, &t, (BYTE*) &v, &vs))
			break;
		for (j = n ; j > 0 && seq[j - 1] > v ; j--)
		{
			seq[j] = seq[j - 1];
			lstrcpy(folder[j], folder[j - 1]);
		}
		seq[j] = v;
		lstrcpy(folder[j], name);
		n++;
	}
	for (i = 0 ; i < n ; i++)
	{
		if (pending(wininit, folder[i]))
		{
			kept++;
			continue;
		}
		BOOL ok = RemoveDirectory(folder[i]);
		DBGPRINTF(("dirnul95: %s %s (%d)\n", folder[i], ok ? "removed" : "kept", ok ? 0 : GetLastError()));
		RegDeleteValue(k, folder[i]);
	}
	RegCloseKey(k);
	if (wininit)
		HeapFree(GetProcessHeap(), 0, wininit);
	HeapFree(GetProcessHeap(), 0, folder);
	if (!kept)
		RegDeleteKey(HKEY_LOCAL_MACHINE, "Software\\KernelEx\\Dirnul95");
}
