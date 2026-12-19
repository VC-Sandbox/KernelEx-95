/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Folders removed at the next start (inventory item DIRNUL), the part that runs at the start of Windows 95.
 *  kexbases records the WININIT.INI "DIRNUL=" lines that KernelEx programs wrote (apilibs/kexbases/k95/k95_dirnul.c)
 *  as values of HKLM\Software\KernelEx\Dirnul95. Windows 95's WININIT has deleted the files (NUL= lines) before
 *  Windows started but not the folders; Windows 98's WININIT removes them. Here, in MPREXE before the shell starts
 *  (MprStart), each recorded folder is removed in the recorded order as 98's WININIT does (measured, verify/k98dirn.c,
 *  parity logs s98x/u95x):
 *    - with everything in it: 98 removed a folder holding a file no line deleted (F, and F\f.txt with it) and a
 *      parent listed before its subfolder (R, then R\SUB); here the files are deleted with DeleteFileA and the
 *      subfolders the same way, depth first; 98 also removed a read-only file (H\h.txt), a hidden system file
 *      (S\s.txt) and a file three folders deep (T\A\B\t.txt) with their folders, so a read-only file loses the
 *      attribute and is deleted; a file that still cannot be deleted (in use) keeps its folders;
 *    - only by a DOS path: 98's WININIT runs in real mode without long names, and kept "Long Folder" written by its
 *      long name while it removed "Long Folder2" written by its short name and "lc" written in lower case; here a
 *      line that is not "X:\" followed by 8.3 names (DOS characters, no blank) is not removed;
 *    - a missing folder is nothing (MISSING), an empty read-only folder is removed (RO).
 *  Never removed (no 98 measurement, protection against a stray line): a drive root, and the Windows folder, the
 *  system folder and any folder that holds them. Then the records are deleted. A record whose line is in a
 *  WININIT.INI written during this start already is kept for the next start. Windows 98/ME: never called.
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

/* one 8.3 name as real-mode DOS takes it: 1-8 characters, optionally '.' and 1-3 more, no blank or reserved one */
static bool dos_name(const char* s, int n)
{
	int base = 0, ext = -1;
	if (n <= 0 || (n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.'))
		return false;
	for (int i = 0 ; i < n ; i++)
	{
		unsigned char c = (unsigned char) s[i];
		if (c == '.')
		{
			if (ext >= 0 || !base)
				return false;
			ext = 0;
			continue;
		}
		if (c <= ' ' || strchr("\"*+,/:;<=>?[\\]|", c))
			return false;
		if (ext >= 0)
		{
			if (++ext > 3)
				return false;
		}
		else if (++base > 8)
			return false;
	}
	return true;   /* "NAME." is NAME for DOS */
}

/* "X:\NAME\NAME..." with 8.3 names only, at least one below the root (a trailing '\' is allowed) */
static bool dos_path(const char* p)
{
	if (!((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) || p[1] != ':' || p[2] != '\\' || !p[3])
		return false;
	for (p += 3 ; *p ; )
	{
		const char* e = p;
		while (*e && *e != '\\')
			e++;
		if (!dos_name(p, (int) (e - p)))
			return false;
		p = *e ? e + 1 : e;
	}
	return true;
}

/* the folder is the Windows or system folder or holds one of them (compared by full and by short path) */
static bool protected_folder(const char* f)
{
	char full[MAX_PATH], sh[MAX_PATH], w[MAX_PATH];
	char* fp;
	if (!GetFullPathName(f, MAX_PATH, full, &fp))
		return true;
	if (!GetShortPathName(full, sh, MAX_PATH))
		lstrcpy(sh, full);
	for (int i = 0 ; i < 2 ; i++)
	{
		UINT l = i ? GetSystemDirectory(w, MAX_PATH) : GetWindowsDirectory(w, MAX_PATH);
		if (!l || l >= MAX_PATH)
			return true;
		char ws[MAX_PATH];
		if (!GetShortPathName(w, ws, MAX_PATH))
			lstrcpy(ws, w);
		const char* cand[2] = { full, sh };
		for (int j = 0 ; j < 2 ; j++)
		{
			int n = lstrlen(cand[j]);
			while (n > 3 && cand[j][n - 1] == '\\')
				n--;
			if (n <= 3)
				return true;   /* a drive root */
			const char* wl[2] = { w, ws };
			for (int k = 0 ; k < 2 ; k++)
				if (lstrlen(wl[k]) >= n && !CompareString(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, wl[k], n, cand[j], n)
						&& (!wl[k][n] || wl[k][n] == '\\'))
					return true;
		}
	}
	return false;
}

/* removes folder f with all it holds, depth first; false when something stays */
static bool remove_tree(const char* f, int depth)
{
	char pat[MAX_PATH];
	WIN32_FIND_DATA fd;
	HANDLE h;
	bool all = true;
	int l = lstrlen(f);
	if (depth > 64 || l + 3 >= MAX_PATH)
		return false;
	lstrcpy(pat, f);
	if (pat[l - 1] != '\\')
		pat[l++] = '\\';
	lstrcpy(pat + l, "*");
	h = FindFirstFile(pat, &fd);
	if (h != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (!lstrcmp(fd.cFileName, ".") || !lstrcmp(fd.cFileName, ".."))
				continue;
			if (l + lstrlen(fd.cFileName) >= MAX_PATH)
			{
				all = false;
				continue;
			}
			lstrcpy(pat + l, fd.cFileName);
			if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			{
				if (!remove_tree(pat, depth + 1))
					all = false;
			}
			else if (!DeleteFile(pat))
			{
				/* 98's WININIT removed a folder holding a read-only file and the file with it (k98dirn H, logs
				 * s98f); Windows 95's DeleteFileA refuses a read-only file, so the attribute is cleared and the
				 * delete repeated - and put back when the file still cannot be deleted */
				DWORD fa = fd.dwFileAttributes;
				if (!(fa & FILE_ATTRIBUTE_READONLY) || !SetFileAttributes(pat, fa & ~FILE_ATTRIBUTE_READONLY))
					all = false;
				else if (!DeleteFile(pat))
				{
					SetFileAttributes(pat, fa);
					all = false;
				}
			}
		} while (FindNextFile(h, &fd));
		FindClose(h);
	}
	return all && RemoveDirectory(f);
}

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
		DWORD a = GetFileAttributes(folder[i]);
		bool ok = false;
		if (a != (DWORD) -1 && (a & FILE_ATTRIBUTE_DIRECTORY) && dos_path(folder[i]) && !protected_folder(folder[i]))
			ok = remove_tree(folder[i], 0);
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
