/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  k95_get_folder_path: SHGetFolderPath for Windows 95 without Internet Explorer 5, used by kexbasen's
 *  SHGetFolderPath and by aux95's SHFOLDER.DLL. Needs only what Windows 95's SHELL32 4.00 exports by name
 *  (SHGetSpecialFolderLocation, SHGetPathFromIDListA, SHGetMalloc).
 */
#ifndef __K95FOLDER_H
#define __K95FOLDER_H

#include <windows.h>
#include <shlobj.h>

/* win95 port: without SHELL32 5 or SHFOLDER.DLL (Windows 95 before Internet Explorer 5) the folders come from the
 * shell's special folder list, then the "Shell Folders" key, then the Windows directory - what SHFOLDER.DLL does on
 * such systems. CSIDL_FLAG_CREATE creates the folder. */
static HRESULT k95_get_folder_path(HWND hwnd, int nFolder, DWORD dwFlags, LPSTR path)
{
	int csidl = nFolder & 0xff;
	BOOL create = (nFolder & CSIDL_FLAG_CREATE) != 0;
	LPITEMIDLIST pidl;
	const char* value = NULL;
	const char* sub = NULL;
	char win[MAX_PATH];
	HKEY key;
	DWORD size, type;

	if (!path)
		return E_INVALIDARG;
	path[0] = 0;
	switch (csidl)
	{
	case CSIDL_WINDOWS: return GetWindowsDirectoryA(path, MAX_PATH) ? S_OK : E_FAIL;
	case CSIDL_SYSTEM: return GetSystemDirectoryA(path, MAX_PATH) ? S_OK : E_FAIL;
	case CSIDL_PROGRAM_FILES:
		size = MAX_PATH;
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion", 0, KEY_READ, &key) == 0)
		{
			if (RegQueryValueExA(key, "ProgramFilesDir", NULL, &type, (BYTE*) path, &size) != 0)
				path[0] = 0;
			RegCloseKey(key);
		}
		return path[0] ? S_OK : E_FAIL;
	case CSIDL_APPDATA: value = "AppData"; sub = "Application Data"; break;
	case CSIDL_LOCAL_APPDATA: value = "Local AppData"; sub = "Local Settings\\Application Data"; break;
	case CSIDL_COMMON_APPDATA: value = "Common AppData"; sub = "All Users\\Application Data"; break;
	/* a leading backslash: below the root of the Windows drive (where Windows 98 keeps My Documents) */
	case CSIDL_PERSONAL: value = "Personal"; sub = "\\My Documents"; break;
	case CSIDL_MYPICTURES: value = "My Pictures"; sub = "\\My Documents\\My Pictures"; break;
	}
	if (SUCCEEDED(SHGetSpecialFolderLocation(hwnd, csidl, &pidl)))
	{
		BOOL ok = SHGetPathFromIDListA(pidl, path);
		LPMALLOC m;
		if (SUCCEEDED(SHGetMalloc(&m)))
		{
#ifdef __cplusplus
			m->Free(pidl);
			m->Release();
#else
			m->lpVtbl->Free(m, pidl);
			m->lpVtbl->Release(m);
#endif
		}
		if (ok && path[0])
			return S_OK;
	}
	if (value && RegOpenKeyExA(HKEY_CURRENT_USER,
			"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders", 0, KEY_READ, &key) == 0)
	{
		size = MAX_PATH;
		if (RegQueryValueExA(key, value, NULL, &type, (BYTE*) path, &size) != 0 || type != REG_SZ)
			path[0] = 0;
		RegCloseKey(key);
		if (path[0])
			return S_OK;
	}
	if (!sub || !GetWindowsDirectoryA(win, MAX_PATH) || lstrlenA(win) + lstrlenA(sub) + 2 > MAX_PATH)
		return E_FAIL;
	if (sub[0] == '\\')
	{
		lstrcpynA(path, win, 3);              /* "C:" */
		lstrcpynA(win, path, 3);              /* folders are created from the drive on */
		lstrcatA(path, sub);
	}
	else
	{
		lstrcpyA(path, win);
		if (path[lstrlenA(path) - 1] != '\\')
			lstrcatA(path, "\\");
		lstrcatA(path, sub);
	}
	if (GetFileAttributesA(path) == 0xFFFFFFFF)
	{
		char* p;
		if (!create)
			return S_FALSE; /* documented: a valid folder that does not exist yet */
		for (p = path + lstrlenA(win) + 1 ; *p ; p++) /* create each level */
		{
			if (*p == '\\')
			{
				*p = 0;
				CreateDirectoryA(path, NULL);
				*p = '\\';
			}
		}
		if (!CreateDirectoryA(path, NULL) && GetFileAttributesA(path) == 0xFFFFFFFF)
			return E_FAIL;
	}
	return S_OK;
}

/* win95 port: the special folders SHELL32 4.72 (Windows 98 SE) knows and SHELL32 4.00 (Windows 95) does not, as
 * Windows 98 SE answers SHGetSpecialFolderLocation/SHGetSpecialFolderPath for them (probe verify/k98fold.c): the
 * "Shell Folders" value, else the folder in the Windows directory; a folder that does not exist gives
 * E_OUTOFMEMORY (98 does not create it). Windows 98's setup creates these folders, so on 98 they always exist; here
 * a missing one is created the first time a program asks (PrintHood hidden, as on 98) and its "Shell Folders" value
 * written, as 98 has it. ALTSTARTUP, COMMON_ALTSTARTUP and COMMON_FAVORITES: known to 98 without a folder.
 * Any other CSIDL: E_INVALIDARG (not one of these). */
static HRESULT k95_ie4_folder(int csidl, LPSTR path)
{
	const char* value;
	const char* sub;
	DWORD attr = 0, size, type;
	HKEY key;
	BOOL have = FALSE;

	switch (csidl)
	{
	case CSIDL_APPDATA: value = "AppData"; sub = "Application Data"; break;
	case CSIDL_PRINTHOOD: value = "PrintHood"; sub = "PrintHood"; attr = FILE_ATTRIBUTE_HIDDEN; break;
	case CSIDL_INTERNET_CACHE: value = "Cache"; sub = "Temporary Internet Files"; break;
	case CSIDL_COOKIES: value = "Cookies"; sub = "Cookies"; break;
	case CSIDL_HISTORY: value = "History"; sub = "History"; break;
	case CSIDL_ALTSTARTUP: case CSIDL_COMMON_ALTSTARTUP: case CSIDL_COMMON_FAVORITES: return E_OUTOFMEMORY;
	default: return E_INVALIDARG;
	}
	path[0] = 0;
	if (RegCreateKeyA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders",
			&key) != 0)
		key = NULL;
	size = MAX_PATH;
	if (key && RegQueryValueExA(key, value, NULL, &type, (BYTE*) path, &size) == 0 && type == REG_SZ && path[0])
		have = TRUE;
	if (!have)
	{
		size = GetWindowsDirectoryA(path, MAX_PATH);
		if (!size || size + lstrlenA(sub) + 2 > MAX_PATH)
		{
			if (key)
				RegCloseKey(key);
			return E_OUTOFMEMORY;
		}
		if (path[size - 1] != '\\')
			lstrcatA(path, "\\");
		lstrcatA(path, sub);
	}
	if (GetFileAttributesA(path) == 0xFFFFFFFF)
	{
		if (!CreateDirectoryA(path, NULL))
		{
			if (key)
				RegCloseKey(key);
			return E_OUTOFMEMORY;
		}
		if (attr)
			SetFileAttributesA(path, attr);
	}
	if (key)
	{
		if (!have)
			RegSetValueExA(key, value, 0, REG_SZ, (const BYTE*) path, lstrlenA(path) + 1);
		RegCloseKey(key);
	}
	return S_OK;
}

#endif
