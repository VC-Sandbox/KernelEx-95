/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SHELL32 functions the Windows 98 shell (4.72) added, for programs on Windows 95's shell 4.00 (see k95.h).
 *  Reference: SH95UPD (Woon Yung) gave Windows 95 shells the same set by patching SHELL32.DLL; here they come
 *  through KernelEx's API tables instead, and SHELL32.DLL stays untouched.
 *
 *  - The *_RunDLLA/W entry points: 95 has the same functions without the A suffix (ANSI); PrintersGetCommand_RunDLLA/W
 *    and SHInvokePrinterCommandA/W translate 4.72's printer command line to what 4.00's PrintersGetCommand_RunDLL takes.
 *  - The icon helpers as 4.72 answers them (DuplicateIcon, FreeIconList, InternalExtractIconListA/W; the Unicode
 *    ones ExtractAssociatedIconW/ExA and ExtractVersionResource16W end in 4.72's or 98 KERNEL32's "not implemented"
 *    Unicode stubs and fail as there) and RealShellExecute(Ex)A on top of 4.00's ANSI functions (the W forms fail as
 *    4.72's: its ShellExecuteExW is a stub). DllInstall: k95_stubs98.c.
 *  - SHGetPathFromIDListW: the ANSI function, converted. SHGetDataFromIDListW: E_NOTIMPL, as on 98.
 *  - SHGetNewLinkInfo(A): 95's SHELL32 ordinal 179 (the function 4.72 exports by name; KernelEx's
 *    SHGetSpecialFolderPath uses 95's ordinal 175 the same way).
 *  - DllGetVersion reports what the file really is (4.00.xxxx from its version resource): a program that sees
 *    4.71+ uses shell features 4.00 does not have, and 4.00 had no DllGetVersion = "4.00" to programs anyway.
 *  - SHQueryRecycleBin counts the files in each drive's RECYCLED folder; SHEmptyRecycleBin runs the Recycle
 *    Bin's own "empty" verb, so 95's shell keeps its INFO file and icon right.
 *  - SHGetSettings reads the Explorer view options 95 stores (ShellState).
 */

#include "k95.h"
#include <shlobj.h>
#include <shellapi.h>
#include <string.h>
#include <stddef.h>
#include <stdlib.h>

static HMODULE shell32(void)
{
	HMODULE h = GetModuleHandleA("SHELL32.DLL");
	return h ? h : LoadLibraryA("SHELL32.DLL");
}

/* kexbases does not import SHELL32 (it would load SHELL32 into every process, also on 98): the program that
 * calls these functions imports SHELL32, so it is loaded - everything is looked up there */
#define SHFN(type, name) ((type) GetProcAddress(shell32(), name))
typedef BOOL (WINAPI* PATHFROMIDLA)(LPCITEMIDLIST, LPSTR);
typedef HRESULT (WINAPI* GETDESKTOPFOLDER)(IShellFolder**);
typedef HRESULT (WINAPI* GETSPECIALFOLDERLOCATION)(HWND, int, LPITEMIDLIST*);
typedef HRESULT (WINAPI* GETMALLOC)(IMalloc**);
typedef void (WINAPI* CHANGENOTIFY)(LONG, UINT, LPCVOID, LPCVOID);

static void free_pidl(LPITEMIDLIST pidl)
{
	IMalloc* mal;
	GETMALLOC gm = SHFN(GETMALLOC, "SHGetMalloc");
	if (pidl && gm && SUCCEEDED(gm(&mal)))
	{
		mal->Free(pidl);
		mal->Release();
	}
}

static const IID k95_IID_IContextMenu = { 0x000214E4, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

typedef void (CALLBACK* RUNDLLA)(HWND, HINSTANCE, LPSTR, int);

static void run_dll_a(const char* name, HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show)
{
	RUNDLLA f = (RUNDLLA) GetProcAddress(shell32(), name);
	if (f)
		f(hwnd, hinst, cmd, show);
}

static void run_dll_w(const char* name, HWND hwnd, HINSTANCE hinst, LPWSTR cmd, int show)
{
	char a[1024];
	if (!cmd || !WideCharToMultiByte(CP_ACP, 0, cmd, -1, a, sizeof(a), NULL, NULL))
		a[0] = 0;
	run_dll_a(name, hwnd, hinst, a, show);
}

/* The *_RunDLLA/W entries of 4.72: Windows 95's SHELL32 4.00 has the same functions without the suffix (ANSI); the W
 * forms convert the command line. Each K95API is written out: tools/k95gen.py reads them from the source text, and
 * macro-built names (name##A) were missed, so these used to stay failing stubs. */
K95API("SHELL32", void, Control_RunDLLA, 16, (HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show))
{
	run_dll_a("Control_RunDLL", hwnd, hinst, cmd, show);
}

K95API("SHELL32", void, Control_RunDLLW, 16, (HWND hwnd, HINSTANCE hinst, LPWSTR cmd, int show))
{
	run_dll_w("Control_RunDLL", hwnd, hinst, cmd, show);
}

K95API("SHELL32", void, Control_FillCache_RunDLLA, 16, (HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show))
{
	run_dll_a("Control_FillCache_RunDLL", hwnd, hinst, cmd, show);
}

K95API("SHELL32", void, Control_FillCache_RunDLLW, 16, (HWND hwnd, HINSTANCE hinst, LPWSTR cmd, int show))
{
	run_dll_w("Control_FillCache_RunDLL", hwnd, hinst, cmd, show);
}

K95API("SHELL32", void, OpenAs_RunDLLA, 16, (HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show))
{
	run_dll_a("OpenAs_RunDLL", hwnd, hinst, cmd, show);
}

K95API("SHELL32", void, OpenAs_RunDLLW, 16, (HWND hwnd, HINSTANCE hinst, LPWSTR cmd, int show))
{
	run_dll_w("OpenAs_RunDLL", hwnd, hinst, cmd, show);
}

K95API("SHELL32", void, SHHelpShortcuts_RunDLLA, 16, (HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show))
{
	run_dll_a("SHHelpShortcuts_RunDLL", hwnd, hinst, cmd, show);
}

K95API("SHELL32", void, SHHelpShortcuts_RunDLLW, 16, (HWND hwnd, HINSTANCE hinst, LPWSTR cmd, int show))
{
	run_dll_w("SHHelpShortcuts_RunDLL", hwnd, hinst, cmd, show);
}

/****************************** printer commands ******************************/

/* SHELL32 4.72's printer command line is "action,len1,len2,buf1 buf2" (SHInvokePrinterCommand writes it, 4.72's
 * PrintersGetCommand_RunDLL reads it: three numbers ended by commas, then buf1 of len1 characters, a space and buf2;
 * len2 0 = no buf2). SHELL32 4.00's PrintersGetCommand_RunDLL takes instead the decimal address of a block from
 * COMCTL32's shared heap (Alloc, ordinal 71) holding { action, buf1, buf2 } and frees it (Free, ordinal 73) - read
 * from 4.00's code. 4.00 knows the actions 0-5 (open, properties, install, install link, test page, open network
 * printer); 6 and 7 (document defaults, server properties) came with 4.72 and 4.00 ignores them. */
typedef LPVOID (WINAPI* CCALLOC)(DWORD);
typedef BOOL (WINAPI* CCFREE)(LPVOID);

static DWORD* printer_block(UINT action, LPCSTR b1, LPCSTR b2)
{
	HMODULE cc = GetModuleHandleA("COMCTL32.DLL");
	CCALLOC alloc = cc ? (CCALLOC) GetProcAddress(cc, (LPCSTR) 71) : NULL;
	int l1 = b1 ? lstrlenA(b1) + 1 : 0, l2 = b2 ? lstrlenA(b2) + 1 : 0;
	DWORD* blk = alloc ? (DWORD*) alloc(12 + l1 + l2) : NULL;
	if (!blk)
		return NULL;
	blk[0] = action;
	blk[1] = b1 ? (DWORD) ((char*) (blk + 3)) : 0;
	blk[2] = b2 ? (DWORD) ((char*) (blk + 3) + l1) : 0;
	if (b1)
		memcpy(blk + 3, b1, l1);
	if (b2)
		memcpy((char*) (blk + 3) + l1, b2, l2);
	return blk;
}

static void printer_block_free(DWORD* blk)
{
	HMODULE cc = GetModuleHandleA("COMCTL32.DLL");
	CCFREE f = cc ? (CCFREE) GetProcAddress(cc, (LPCSTR) 73) : NULL;
	if (f)
		f(blk);
}

/* run 4.00's PrintersGetCommand_RunDLL here (modal) or, as 4.72 does without fModal, in a RUNDLL32 process (the
 * block is in the shared heap, so the other process reads and frees it) */
static BOOL printer_run(HWND hwnd, HINSTANCE hinst, UINT action, LPCSTR b1, LPCSTR b2, BOOL modal, int show)
{
	char num[16], cmd[MAX_PATH + 64];
	DWORD* blk = printer_block(action, b1, b2);
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	int n;
	if (!blk)
		return FALSE;
	wsprintfA(num, "%d", (int) blk);
	if (modal)
	{
		run_dll_a("PrintersGetCommand_RunDLL", hwnd, hinst, num, show);
		return TRUE;
	}
	n = GetWindowsDirectoryA(cmd, MAX_PATH);
	if (n <= 0 || n >= MAX_PATH)
		n = 0;
	if (n && cmd[n - 1] != '\\')
		cmd[n++] = '\\';
	wsprintfA(cmd + n, "RUNDLL32.EXE SHELL32.DLL,PrintersGetCommand_RunDLL %s", num);
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
	{
		printer_block_free(blk);
		return FALSE;
	}
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return TRUE;
}

static int str_to_int(const char* s)
{
	int n = 0, neg = (*s == '-');
	if (neg)
		s++;
	while (*s >= '0' && *s <= '9')
		n = n * 10 + (*s++ - '0');
	return neg ? -n : n;
}

/* 4.72's command line; a line without its three commas does nothing, as on 98 */
K95API("SHELL32", void, PrintersGetCommand_RunDLLA, 16, (HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show))
{
	char *c1, *c2, *c3, *b1, *b2 = NULL;
	int action, l1, l2;
	if (!cmd || !(c1 = strchr(cmd, ',')))
		return;
	*c1 = 0;
	action = str_to_int(cmd);
	if (!(c2 = strchr(c1 + 1, ',')))
		return;
	*c2 = 0;
	l1 = str_to_int(c1 + 1);
	if (!(c3 = strchr(c2 + 1, ',')))
		return;
	*c3 = 0;
	l2 = str_to_int(c2 + 1);
	b1 = c3 + 1;
	if (l1 < 0 || l1 > lstrlenA(b1))
		l1 = lstrlenA(b1);
	if (l2 && b1[l1])
		b2 = b1 + l1 + 1;
	b1[l1] = 0;
	printer_run(hwnd, hinst, action, b1, b2, TRUE, show);
}

K95API("SHELL32", void, PrintersGetCommand_RunDLLW, 16, (HWND hwnd, HINSTANCE hinst, LPWSTR cmd, int show))
{
	char a[1024];
	if (!cmd || !WideCharToMultiByte(CP_ACP, 0, cmd, -1, a, sizeof(a), NULL, NULL))
		a[0] = 0;
	k95_PrintersGetCommand_RunDLLA(hwnd, hinst, a, show);
}

/* 4.72: TRUE (FALSE only when the non-modal command could not be started) */
K95API("SHELL32", BOOL, SHInvokePrinterCommandA, 20, (HWND hwnd, UINT uAction, LPCSTR lpBuf1, LPCSTR lpBuf2, BOOL fModal))
{
	if (!printer_run(hwnd, NULL, uAction, lpBuf1, lpBuf2, fModal, SW_SHOWNORMAL) && !fModal)
		return FALSE;
	return TRUE;
}

K95API("SHELL32", BOOL, SHInvokePrinterCommandW, 20, (HWND hwnd, UINT uAction, LPCWSTR lpBuf1, LPCWSTR lpBuf2, BOOL fModal))
{
	char a1[MAX_PATH], a2[MAX_PATH];
	if (lpBuf1 && !WideCharToMultiByte(CP_ACP, 0, lpBuf1, -1, a1, sizeof(a1), NULL, NULL))
		a1[0] = 0;
	if (lpBuf2 && !WideCharToMultiByte(CP_ACP, 0, lpBuf2, -1, a2, sizeof(a2), NULL, NULL))
		a2[0] = 0;
	return k95_SHInvokePrinterCommandA(hwnd, uAction, lpBuf1 ? a1 : NULL, lpBuf2 ? a2 : NULL, fModal);
}

/******************************** icons ********************************/

/* 98's DuplicateIcon: a new icon from the old one's bitmaps (GetIconInfo/CreateIconIndirect); hInst is not used */
K95API("SHELL32", HICON, DuplicateIcon, 8, (HINSTANCE hInst, HICON hIcon))
{
	ICONINFO ii;
	HICON h;
	if (!GetIconInfo(hIcon, &ii))
		return NULL;
	h = CreateIconIndirect(&ii);
	if (ii.hbmMask)
		DeleteObject(ii.hbmMask);
	if (ii.hbmColor)
		DeleteObject(ii.hbmColor);
	return h;
}

/* SHELL32 4.72's ExtractAssociatedIconW passes its arguments to ExtractAssociatedIconExW, a "not implemented" stub:
 * NULL, ERROR_CALL_NOT_IMPLEMENTED, the path and the index untouched (measured on 98: verify/k98stub.c) */
K95API("SHELL32", HICON, ExtractAssociatedIconW, 12, (HINSTANCE hInst, LPWSTR lpIconPath, LPWORD lpiIcon))
{
	SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
	return NULL;
}

/* 4.72's ExtractAssociatedIconExA: a path is converted to Unicode for ExtractAssociatedIconExW (the stub above) and
 * back: NULL, ERROR_CALL_NOT_IMPLEMENTED, the index and the id untouched (measured on 98). A NULL path is assumed to
 * skip the conversion and the stub (NULL, last error untouched): verify/k98stub.c does not measure that case */
K95API("SHELL32", HICON, ExtractAssociatedIconExA, 16, (HINSTANCE hInst, LPSTR lpIconPath, LPWORD lpiIconIndex, LPWORD lpiIconId))
{
	if (lpIconPath)
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
	return NULL;
}

/* 4.72's ExtractVersionResource16W opens the file with CreateFileW, which on 98 is KERNEL32's "not implemented"
 * stub answering 0 (not INVALID_HANDLE_VALUE): the reads that follow fail on handle 0 and the answer is 0 with
 * ERROR_INVALID_HANDLE, the handle pointer untouched - for every file (measured on 98 with USER.EXE) */
K95API("SHELL32", BOOL, ExtractVersionResource16W, 8, (LPCWSTR lpwstrFilename, LPHANDLE lphData))
{
	SetLastError(ERROR_INVALID_HANDLE);
	return FALSE;
}

/* 98's FreeIconList frees the global memory block of an icon list (the icons in it are destroyed only for lists of
 * 98's 16-bit InternalExtractIconList, which its 32-bit InternalExtractIconListA/W never make: they return 0) */
K95API("SHELL32", void, FreeIconList, 8, (HANDLE hList, int iKeep))
{
	if (!hList)
	{
		SetLastError(ERROR_INVALID_PARAMETER);   /* 98's GlobalLock(NULL) answer, which its FreeIconList leaves */
		return;
	}
	if (GlobalLock(hList))
	{
		GlobalUnlock(hList);
		GlobalFree(hList);
	}
}

/* 4.72: "xor eax,eax / ret 12" - 0, the last error left alone (4.00's stub sets error 120) */
K95API("SHELL32", HANDLE, InternalExtractIconListA, 12, (HANDLE hInst, LPSTR lpszExeFileName, LPINT lpnIcons))
{
	return NULL;
}

K95API("SHELL32", HANDLE, InternalExtractIconListW, 12, (HANDLE hInst, LPWSTR lpszExeFileName, LPINT lpnIcons))
{
	return NULL;
}

/****************************** RealShellExecute ******************************/

/* 4.72's RealShellExecute(Ex)A fill a SHELLEXECUTEINFO as ShellExecuteA does (fMask 1400h, which 4.00's
 * ShellExecuteA uses too) and call ShellExecuteEx: dwFlags bit 1 adds SEE_MASK_NO_CONSOLE (8000h), a process handle
 * pointer SEE_MASK_NOCLOSEPROCESS; lpReturn, lpTitle and lpReserved are not used. The result is hInstApp. */
typedef BOOL (WINAPI* SHEXECEXA)(LPSHELLEXECUTEINFOA);

static HINSTANCE real_exec(HWND hwnd, LPCSTR op, LPCSTR file, LPCSTR params, LPCSTR dir, WORD show, HANDLE* proc, DWORD flags)
{
	SHELLEXECUTEINFOA sei;
	SHEXECEXA f = SHFN(SHEXECEXA, "ShellExecuteExA");
	memset(&sei, 0, sizeof(sei));
	sei.cbSize = sizeof(sei);
	sei.fMask = 0x1400 | ((flags & 2) ? 0x8000 : 0) | (proc ? SEE_MASK_NOCLOSEPROCESS : 0);
	sei.hwnd = hwnd;
	sei.lpVerb = op;
	sei.lpFile = file;
	sei.lpParameters = params;
	sei.lpDirectory = dir;
	sei.nShow = show;
	if (f)
		f(&sei);
	if (proc)
		*proc = sei.hProcess;
	return sei.hInstApp;
}

K95API("SHELL32", HINSTANCE, RealShellExecuteExA, 44, (HWND hwnd, LPCSTR lpOperation, LPCSTR lpFile, LPCSTR lpParameters,
		LPCSTR lpDirectory, LPSTR lpReturn, LPCSTR lpTitle, LPVOID lpReserved, WORD nShowCmd, HANDLE* lpProcess, DWORD dwFlags))
{
	return real_exec(hwnd, lpOperation, lpFile, lpParameters, lpDirectory, nShowCmd, lpProcess, dwFlags);
}

K95API("SHELL32", HINSTANCE, RealShellExecuteA, 40, (HWND hwnd, LPCSTR lpOperation, LPCSTR lpFile, LPCSTR lpParameters,
		LPCSTR lpDirectory, LPSTR lpReturn, LPCSTR lpTitle, LPVOID lpReserved, WORD nShowCmd, HANDLE* lpProcess))
{
	return real_exec(hwnd, lpOperation, lpFile, lpParameters, lpDirectory, nShowCmd, lpProcess, 0);
}

/* 4.72's W forms fill a SHELLEXECUTEINFOW the same way and call ShellExecuteExW, which 4.72 only has as "return 0"
 * (no last error): the answer is 0, the process handle (when asked for) NULL, the last error untouched - nothing is
 * started (measured on 98) */
K95API("SHELL32", HINSTANCE, RealShellExecuteExW, 44, (HWND hwnd, LPCWSTR lpOperation, LPCWSTR lpFile, LPCWSTR lpParameters,
		LPCWSTR lpDirectory, LPWSTR lpReturn, LPCWSTR lpTitle, LPVOID lpReserved, WORD nShowCmd, HANDLE* lpProcess, DWORD dwFlags))
{
	if (lpProcess)
		*lpProcess = NULL;
	return NULL;
}

K95API("SHELL32", HINSTANCE, RealShellExecuteW, 40, (HWND hwnd, LPCWSTR lpOperation, LPCWSTR lpFile, LPCWSTR lpParameters,
		LPCWSTR lpDirectory, LPWSTR lpReturn, LPCWSTR lpTitle, LPVOID lpReserved, WORD nShowCmd, HANDLE* lpProcess))
{
	return k95_RealShellExecuteExW(hwnd, lpOperation, lpFile, lpParameters, lpDirectory, lpReturn, lpTitle, lpReserved,
			nShowCmd, lpProcess, 0);
}

/* rundll32 shell32.dll,SHExitWindowsEx <EWX flags in decimal> */
K95API("SHELL32", void, SHExitWindowsEx, 16, (HWND hwnd, HINSTANCE hinst, LPSTR cmd, int show))
{
	UINT flags = cmd ? (UINT) strtoul(cmd, NULL, 0) : 0;
	if (hwnd && IsWindow(hwnd))
		DestroyWindow(hwnd);
	ExitWindowsEx(flags, 0);
}

K95API("SHELL32", BOOL, SHGetPathFromIDListW, 8, (LPCITEMIDLIST pidl, LPWSTR pszPath))
{
	char a[MAX_PATH];
	BOOL r;
	PATHFROMIDLA f = SHFN(PATHFROMIDLA, "SHGetPathFromIDListA");
	if (!pszPath)
		return FALSE;
	r = f ? f(pidl, a) : FALSE;
	if (!MultiByteToWideChar(CP_ACP, 0, r ? a : "", -1, pszPath, MAX_PATH))
		pszPath[0] = 0;
	return r;
}

/* Windows 98's SHELL32 4.72 exports SHGetDataFromIDListW but does not implement it: E_NOTIMPL (measured) */
K95API("SHELL32", HRESULT, SHGetDataFromIDListW, 20, (IShellFolder* psf, LPCITEMIDLIST pidl, int nFormat, PVOID pv, int cb))
{
	return E_NOTIMPL;
}

/* SHGetNewLinkInfo(A): SHELL32 4.00 ordinal 179 */
typedef BOOL (WINAPI* SHGNLI)(LPCSTR, LPCSTR, LPSTR, BOOL*, UINT);

K95API("SHELL32", BOOL, SHGetNewLinkInfo, 20, (LPCSTR pszLinkTo, LPCSTR pszDir, LPSTR pszName, BOOL* pfMustCopy, UINT uFlags))
{
	SHGNLI f = (SHGNLI) GetProcAddress(shell32(), (LPCSTR) 179);
	if (!f)
	{
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	return f(pszLinkTo, pszDir, pszName, pfMustCopy, uFlags);
}

typedef struct { DWORD cbSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformID; } k95_DLLVERSIONINFO;

K95API("SHELL32", HRESULT, DllGetVersion, 4, (k95_DLLVERSIONINFO* pdvi))
{
	char path[MAX_PATH];
	DWORD dummy, sz;
	void* data;
	VS_FIXEDFILEINFO* ffi;
	UINT len;
	if (!pdvi || pdvi->cbSize < sizeof(k95_DLLVERSIONINFO))
		return E_INVALIDARG;
	pdvi->dwMajorVersion = 4;
	pdvi->dwMinorVersion = 0;
	pdvi->dwBuildNumber = 950;
	pdvi->dwPlatformID = 1;   /* DLLVER_PLATFORM_WINDOWS */
	/* the real numbers from the file's version resource */
	if (GetModuleFileNameA(shell32(), path, sizeof(path)) && (sz = GetFileVersionInfoSizeA(path, &dummy)) &&
			(data = HeapAlloc(GetProcessHeap(), 0, sz)))
	{
		if (GetFileVersionInfoA(path, 0, sz, data) && VerQueryValueA(data, "\\", (void**) &ffi, &len) && len >= sizeof(*ffi))
		{
			pdvi->dwMajorVersion = HIWORD(ffi->dwFileVersionMS);
			pdvi->dwMinorVersion = LOWORD(ffi->dwFileVersionMS);
			pdvi->dwBuildNumber = LOWORD(ffi->dwFileVersionLS);
		}
		HeapFree(GetProcessHeap(), 0, data);
	}
	return S_OK;
}

K95API("SHELL32", HRESULT, DllCanUnloadNow, 0, (void))
{
	return S_FALSE;   /* SHELL32 stays loaded */
}

/****************************** Recycle Bin ******************************/

#pragma pack(push, 1)   /* packed in 32-bit shellapi.h: 20 bytes */
typedef struct { DWORD cbSize; __int64 i64Size; __int64 i64NumItems; } k95_SHQUERYRBINFO;
#pragma pack(pop)

static void count_dir(const char* dir, __int64* size, __int64* n)
{
	char pat[MAX_PATH];
	WIN32_FIND_DATAA fd;
	HANDLE h;
	if (lstrlenA(dir) + 4 >= MAX_PATH)
		return;
	lstrcpyA(pat, dir);
	lstrcatA(pat, "\\*.*");
	h = FindFirstFileA(pat, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (!lstrcmpA(fd.cFileName, ".") || !lstrcmpA(fd.cFileName, ".."))
			continue;
		if (!lstrcmpiA(fd.cFileName, "INFO") || !lstrcmpiA(fd.cFileName, "INFO2") || !lstrcmpiA(fd.cFileName, "desktop.ini"))
			continue;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			char sub[MAX_PATH];
			if (lstrlenA(dir) + lstrlenA(fd.cFileName) + 2 < MAX_PATH)
			{
				__int64 s = 0, c = 0;
				lstrcpyA(sub, dir);
				lstrcatA(sub, "\\");
				lstrcatA(sub, fd.cFileName);
				count_dir(sub, &s, &c);   /* a deleted folder is one item */
				*size += s;
			}
			(*n)++;
		}
		else
		{
			*size += ((__int64) fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
			(*n)++;
		}
	}
	while (FindNextFileA(h, &fd));
	FindClose(h);
}

K95API("SHELL32", HRESULT, SHQueryRecycleBinA, 8, (LPCSTR pszRootPath, k95_SHQUERYRBINFO* pSHQueryRBInfo))
{
	char d;
	if (!pSHQueryRBInfo || pSHQueryRBInfo->cbSize < sizeof(k95_SHQUERYRBINFO))
		return E_INVALIDARG;
	pSHQueryRBInfo->i64Size = pSHQueryRBInfo->i64NumItems = 0;
	for (d = 'A' ; d <= 'Z' ; d++)
	{
		char root[4] = { d, ':', '\\', 0 }, dir[16];
		if (pszRootPath && *pszRootPath && (pszRootPath[0] | 0x20) != (d | 0x20))
			continue;
		if (GetDriveTypeA(root) != DRIVE_FIXED)
			continue;
		dir[0] = d;
		lstrcpyA(dir + 1, ":\\RECYCLED");
		count_dir(dir, &pSHQueryRBInfo->i64Size, &pSHQueryRBInfo->i64NumItems);
	}
	return S_OK;
}

K95API("SHELL32", HRESULT, SHQueryRecycleBinW, 8, (LPCWSTR pszRootPath, k95_SHQUERYRBINFO* pSHQueryRBInfo))
{
	char a[MAX_PATH];
	if (!pszRootPath || !WideCharToMultiByte(CP_ACP, 0, pszRootPath, -1, a, sizeof(a), NULL, NULL))
		a[0] = 0;
	return k95_SHQueryRecycleBinA(a, pSHQueryRBInfo);
}

#ifndef SHERB_NOCONFIRMATION
#define SHERB_NOCONFIRMATION 1
#define SHERB_NOPROGRESSUI 2
#define SHERB_NOSOUND 4
#endif

/* Empty without asking: SHELL32 4.00's "Empty Recycle Bin" command always asks for confirmation (it ignores
 * CMIC_MASK_FLAG_NO_UI - seen in the VM), so for SHERB_NOCONFIRMATION the bin is emptied here the way the shell
 * does it: everything in X:\RECYCLED is deleted (its INFO index included - 4.00 starts a new one with the next
 * deleted file), then the shell is told that the Recycle Bin changed. */
typedef int (WINAPI* FILEOPA)(LPSHFILEOPSTRUCTA);

static HRESULT purge_bins(LPCSTR root)
{
	FILEOPA fileop = SHFN(FILEOPA, "SHFileOperationA");
	GETSPECIALFOLDERLOCATION gsfl = SHFN(GETSPECIALFOLDERLOCATION, "SHGetSpecialFolderLocation");
	CHANGENOTIFY cn = SHFN(CHANGENOTIFY, "SHChangeNotify");
	HRESULT hr = S_OK;
	LPITEMIDLIST pidl;
	char d;
	if (!fileop)
		return E_FAIL;
	for (d = 'A' ; d <= 'Z' ; d++)
	{
		char drv[4] = { d, ':', '\\', 0 }, pat[MAX_PATH], list[4096];
		WIN32_FIND_DATAA fd;
		HANDLE h;
		int n = 0;
		if (root && *root && (root[0] | 0x20) != (d | 0x20))
			continue;
		if (GetDriveTypeA(drv) != DRIVE_FIXED)
			continue;
		wsprintfA(pat, "%c:\\RECYCLED\\*.*", d);
		h = FindFirstFileA(pat, &fd);
		if (h == INVALID_HANDLE_VALUE)
			continue;
		do
		{
			int len;
			if (!lstrcmpA(fd.cFileName, ".") || !lstrcmpA(fd.cFileName, "..") || !lstrcmpiA(fd.cFileName, "desktop.ini"))
				continue;
			len = wsprintfA(list + n, "%c:\\RECYCLED\\%s", d, fd.cFileName) + 1;
			n += len;
			if (n > (int) sizeof(list) - MAX_PATH - 2)
			{
				SHFILEOPSTRUCTA op;
				list[n] = 0;
				memset(&op, 0, sizeof(op));
				op.wFunc = FO_DELETE;
				op.pFrom = list;
				op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
				if (fileop(&op))
					hr = E_FAIL;
				n = 0;
			}
		}
		while (FindNextFileA(h, &fd));
		FindClose(h);
		if (n)
		{
			SHFILEOPSTRUCTA op;
			list[n] = 0;
			memset(&op, 0, sizeof(op));
			op.wFunc = FO_DELETE;
			op.pFrom = list;
			op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
			if (fileop(&op))
				hr = E_FAIL;
		}
	}
	if (gsfl && cn && SUCCEEDED(gsfl(NULL, CSIDL_BITBUCKET, &pidl)))
	{
		cn(SHCNE_UPDATEDIR, SHCNF_IDLIST, pidl, NULL);
		cn(SHCNE_UPDATEITEM, SHCNF_IDLIST, pidl, NULL);
		free_pidl(pidl);
	}
	return hr;
}

K95API("SHELL32", HRESULT, SHEmptyRecycleBinA, 12, (HWND hwnd, LPCSTR pszRootPath, DWORD dwFlags))
{
	/* the Recycle Bin's own "empty" verb (its context menu), as Explorer runs it */
	IShellFolder* desk = NULL;
	IContextMenu* cm = NULL;
	LPITEMIDLIST pidl = NULL;
	HRESULT hr = E_FAIL;
	CMINVOKECOMMANDINFO ici;
	k95_SHQUERYRBINFO qi;
	GETDESKTOPFOLDER gdf = SHFN(GETDESKTOPFOLDER, "SHGetDesktopFolder");
	GETSPECIALFOLDERLOCATION gsfl = SHFN(GETSPECIALFOLDERLOCATION, "SHGetSpecialFolderLocation");
	qi.cbSize = sizeof(qi);
	if (SUCCEEDED(k95_SHQueryRecycleBinA(pszRootPath, &qi)) && !qi.i64NumItems)
		return S_OK;                      /* nothing to empty */
	if (dwFlags & SHERB_NOCONFIRMATION)
		return purge_bins(pszRootPath);
	if (gdf && gsfl)
		hr = gdf(&desk);
	if (SUCCEEDED(hr))
		hr = gsfl(hwnd, CSIDL_BITBUCKET, &pidl);
	if (SUCCEEDED(hr))
		hr = desk->GetUIObjectOf(hwnd, 1, (LPCITEMIDLIST*) &pidl, k95_IID_IContextMenu, NULL, (void**) &cm);
	if (SUCCEEDED(hr))
	{
		memset(&ici, 0, sizeof(ici));
		ici.cbSize = sizeof(ici);
		ici.fMask = (dwFlags & SHERB_NOCONFIRMATION) ? CMIC_MASK_FLAG_NO_UI : 0;
		ici.hwnd = hwnd;
		ici.lpVerb = "empty";
		ici.nShow = SW_SHOWNORMAL;
		hr = cm->InvokeCommand(&ici);
		if (FAILED(hr))
		{
			/* SHELL32 4.00 has no "empty" verb: its "Empty Recycle Bin" item is command 141 (measured with
			 * QueryContextMenu: the one item without a verb) - run it by number when it is there */
			HMENU m = CreatePopupMenu();
			char verb[64];
			if (m && SUCCEEDED(cm->QueryContextMenu(m, 0, 1, 0x7fff, CMF_NORMAL)) &&
					GetMenuState(m, 142, MF_BYCOMMAND) != (UINT) -1 &&
					FAILED(cm->GetCommandString(141, GCS_VERBA, NULL, verb, sizeof(verb))))
			{
				ici.lpVerb = MAKEINTRESOURCEA(141);
				hr = cm->InvokeCommand(&ici);
			}
			if (m)
				DestroyMenu(m);
		}
		cm->Release();
	}
	free_pidl(pidl);
	if (desk)
		desk->Release();
	return hr;
}

K95API("SHELL32", HRESULT, SHEmptyRecycleBinW, 12, (HWND hwnd, LPCWSTR pszRootPath, DWORD dwFlags))
{
	char a[MAX_PATH];
	if (!pszRootPath || !WideCharToMultiByte(CP_ACP, 0, pszRootPath, -1, a, sizeof(a), NULL, NULL))
		a[0] = 0;
	return k95_SHEmptyRecycleBinA(hwnd, a, dwFlags);
}

K95API("SHELL32", void, SHUpdateRecycleBinIcon, 0, (void))
{
	LPITEMIDLIST pidl;
	GETSPECIALFOLDERLOCATION gsfl = SHFN(GETSPECIALFOLDERLOCATION, "SHGetSpecialFolderLocation");
	CHANGENOTIFY cn = SHFN(CHANGENOTIFY, "SHChangeNotify");
	if (gsfl && cn && SUCCEEDED(gsfl(NULL, CSIDL_BITBUCKET, &pidl)))
	{
		cn(SHCNE_UPDATEITEM, SHCNF_IDLIST, pidl, NULL);
		free_pidl(pidl);
	}
}

/******************************** settings ********************************/

/* SHGetSettings: the SSF_* mask bits select SHELLFLAGSTATE bit fields; the ShellState value 95's Explorer writes
 * holds the same bit fields in the same order (fShowAllObjects, fShowExtensions, fNoConfirmRecycle,
 * fShowSysFiles, fShowCompColor, fDoubleClickInWebView, fDesktopHTML, fWin95Classic, fDontPrettyPath,
 * fShowAttribCol, fMapNetDrvBtn, fShowInfoTip, fHideIcons) */
static const DWORD ssf_bits[13] = { 0x1, 0x2, 0x8000, 0x20, 0x8, 0x80, 0x200, 0x400, 0x800, 0x100, 0x1000, 0x2000, 0x4000 };

K95API("SHELL32", void, SHGetSettings, 8, (DWORD* lpsfs, DWORD dwMask))
{
	HKEY k;
	BYTE st[64];
	DWORD sz = sizeof(st), type, flags = 0x80;   /* no ShellState yet: the defaults, fWin95Classic set */
	int i;
	if (!lpsfs)
		return;
	if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer", 0, KEY_READ, &k)
			== ERROR_SUCCESS)
	{
		if (RegQueryValueExA(k, "ShellState", NULL, &type, st, &sz) == ERROR_SUCCESS && type == REG_BINARY && sz >= 4)
		{
			/* IE4+ layout: DWORD cbSize, then the flags; older: the flags first */
			if (sz >= 8 && *(DWORD*) st == sz)
				flags = *(DWORD*) (st + 4);
			else
				flags = *(DWORD*) st;
		}
		RegCloseKey(k);
	}
	for (i = 0 ; i < 13 ; i++)
		if (dwMask & ssf_bits[i])
			*lpsfs = (*lpsfs & ~(1u << i)) | (flags & (1u << i));
}
