/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Folders removed at the next start (inventory item DIRNUL), the part that runs in KernelEx programs.
 *  A program that cannot remove a folder in use writes "DIRNUL=<folder>" into the [rename] section of
 *  %windir%\WININIT.INI (NSIS does it for every in-use folder, its uninstallers too). Windows 98's WININIT removes
 *  the folder at the next start; Windows 95's WININIT knows only NUL= and leaves it (measured, WIN95.md). WININIT
 *  runs in real mode before Windows and KernelEx, and patching it would change the start of every 95 program's
 *  entries - so only the lines KernelEx programs wrote get 98's treatment:
 *    - here (kexbases' DLL_PROCESS_ATTACH / DETACH, Windows 95 only): when a KernelEx program ends, the DIRNUL lines
 *      of WININIT.INI's [rename] section that were not there when it started are recorded, in file order, as values
 *      of HKLM\Software\KernelEx\Dirnul95 (name = the folder as written, data = its place in the order; created only while HKLM\Software\KernelEx
 *      exists, and never for KernelEx's own folder, so an uninstaller of KernelEx itself leaves
 *      no key behind);
 *    - KernelEx.dll at the next start (core/dirnul95.cpp, in MPREXE before the shell starts and after WININIT has
 *      deleted the files) removes each recorded folder as 98's WININIT does (with its contents, DOS 8.3 paths only),
 *      in the recorded order, and deletes the records.
 *  The usual case costs one GetFileAttributesA per program start and end (no WININIT.INI). Limits: a line a Windows
 *  95 program writes while a KernelEx program runs is taken as the KernelEx program's; a program ended with
 *  TerminateProcess records nothing; KernelEx's own uninstaller is not helped (KernelEx is gone at the next start).
 */

#include "k95.h"
#include "kexcoresdk.h"
#include <string.h>

typedef struct { char* lines; DWORD size; } k95_dn_proc;   /* the DIRNUL folders at the start: "a\0b\0\0" */

static int dn_index = -1;
static LONG dn_lock;

static BOOL wininit_path(char* p, DWORD n)
{
	DWORD l = GetWindowsDirectoryA(p, n - 13);
	if (!l || l >= n - 13)
		return FALSE;
	if (p[l - 1] != '\\')
		p[l++] = '\\';
	lstrcpyA(p + l, "WININIT.INI");
	return TRUE;
}

/* "DIRNUL" in any case at the start of s */
static BOOL is_dirnul(const char* s)
{
	static const char k[] = "DIRNUL";
	int i;
	for (i = 0 ; i < 6 ; i++)
		if ((s[i] & ~0x20) != k[i])
			return FALSE;
	return TRUE;
}

/* the folders of WININIT.INI's DIRNUL= lines in [rename], as "a\0b\0\0" (heap); NULL when there is no file or none */
static char* read_dirnul(DWORD* out_size)
{
	char path[MAX_PATH];
	HANDLE f;
	DWORD size, got = 0, o = 0;
	char *buf, *out, *p, *end;
	BOOL in_rename = FALSE;
	*out_size = 0;
	if (!wininit_path(path, sizeof(path)) || GetFileAttributesA(path) == (DWORD) -1)
		return NULL;
	f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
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
	out = (char*) HeapAlloc(GetProcessHeap(), 0, got + 2);
	if (!out)
	{
		HeapFree(GetProcessHeap(), 0, buf);
		return NULL;
	}
	for (p = buf ; *p ; p = end)
	{
		char* e;
		end = p;
		while (*end && *end != '\r' && *end != '\n')
			end++;
		e = end;
		if (*end)
			*end++ = 0;
		while (*p == ' ' || *p == '\t')
			p++;
		while (e > p && (e[-1] == ' ' || e[-1] == '\t'))
			*--e = 0;
		if (*p == '[')
			in_rename = !lstrcmpiA(p, "[rename]");
		else if (in_rename && is_dirnul(p))
		{
			char* v = p + 6;
			while (*v == ' ' || *v == '\t')
				v++;
			if (*v++ != '=')
				continue;
			while (*v == ' ' || *v == '\t')
				v++;
			if (*v)
			{
				lstrcpyA(out + o, v);
				o += lstrlenA(v) + 1;
			}
		}
	}
	HeapFree(GetProcessHeap(), 0, buf);
	if (!o)
	{
		HeapFree(GetProcessHeap(), 0, out);
		return NULL;
	}
	out[o++] = 0;
	*out_size = o;
	return out;
}

static BOOL listed(const char* list, const char* s)
{
	for ( ; list && *list ; list += lstrlenA(list) + 1)
		if (!lstrcmpiA(list, s))
			return TRUE;
	return FALSE;
}

static k95_dn_proc* dn_proc(BOOL create)
{
	k95_dn_proc* p;
	if (dn_index < 0)
	{
		int i;
		if (!create || (i = kexPsAllocIndex()) < 0)
			return NULL;
		InterlockedCompareExchange((LONG*) &dn_index, i, -1);
	}
	p = (k95_dn_proc*) kexPsGetValue(dn_index);
	if (p || !create)
		return p;
	while (InterlockedExchange(&dn_lock, 1))
		Sleep(1);
	p = (k95_dn_proc*) kexPsGetValue(dn_index);
	if (!p && (p = (k95_dn_proc*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(k95_dn_proc))))
		kexPsSetValue(dn_index, p);
	InterlockedExchange(&dn_lock, 0);
	return p;
}

/* kexbases' DLL_PROCESS_ATTACH on Windows 95: the DIRNUL lines that are there already are not this program's */
extern "C" void k95_dirnul_attach(void)
{
	k95_dn_proc* p;
	/* MPREXE loads kexbases itself (kexInit, core/main.cpp) but is not a KernelEx program: no record is ever made
	 * there, else a detach in MPREXE would take every 95 program's DIRNUL line of the session as KernelEx's */
	if (GetModuleHandleA("MPREXE.EXE"))
		return;
	p = dn_proc(TRUE);
	if (p)
		p->lines = read_dirnul(&p->size);
}

/* KernelEx's own folder (where kexbases.dll is): its uninstaller's line is not recorded - KernelEx will not be there
 * at the next start, and with "keep settings" the record would stay behind */
static BOOL is_kernelex_folder(const char* s)
{
	char own[MAX_PATH], sh[MAX_PATH];
	MEMORY_BASIC_INFORMATION mbi;
	char* slash;
	if (!VirtualQuery((LPCVOID) is_kernelex_folder, &mbi, sizeof(mbi))
			|| !GetModuleFileNameA((HMODULE) mbi.AllocationBase, own, sizeof(own)) || !(slash = strrchr(own, '\\')))
		return FALSE;
	*slash = 0;
	if (!lstrcmpiA(s, own))
		return TRUE;
	return GetShortPathNameA(own, sh, sizeof(sh)) && !lstrcmpiA(s, sh);
}

/* kexbases' DLL_PROCESS_DETACH on Windows 95: record the DIRNUL lines this program added */
extern "C" void k95_dirnul_detach(void)
{
	k95_dn_proc* p = dn_proc(FALSE);
	HKEY kex, k;
	DWORD size;
	char *now, *s;
	if (!p)
		return;   /* no snapshot from the start (MPREXE, or out of memory): the lines cannot be told apart */
	now = read_dirnul(&size);
	if (now)
	{
		for (s = now ; *s ; s += lstrlenA(s) + 1)
		{
			if (listed(p->lines, s) || is_kernelex_folder(s))
				continue;
			if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\KernelEx", 0, KEY_ALL_ACCESS, &kex))
				break;   /* KernelEx is being removed: nothing to record */
			if (!RegCreateKeyA(kex, "Dirnul95", &k))
			{
				/* the data is the line's place in the order: one more than the highest so far (registry value
				 * enumeration order is not relied on) */
				DWORD i, seq = 0, v, t, n, vs;
				char nm[MAX_PATH];
				for (i = 0 ; n = sizeof(nm), vs = sizeof(v), !RegEnumValueA(k, i, nm, &n, NULL, &t, (BYTE*) &v, &vs) ; i++)
					if (t == REG_DWORD && vs == 4 && v >= seq && lstrcmpiA(nm, s))
						seq = v + 1;
				RegSetValueExA(k, s, 0, REG_DWORD, (const BYTE*) &seq, 4);
				RegCloseKey(k);
			}
			RegCloseKey(kex);
		}
		HeapFree(GetProcessHeap(), 0, now);
	}
	if (p && p->lines)
	{
		HeapFree(GetProcessHeap(), 0, p->lines);
		p->lines = NULL;
	}
}
