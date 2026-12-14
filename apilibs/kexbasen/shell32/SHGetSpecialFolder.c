/*
 *  KernelEx
 *  Copyright (C) 2009, Xeno86
 *  Copyright (C) 2010, Tihiy
 *
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 *
 *  KernelEx is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

#include <shlobj.h>
#include "folderfix.h"
#include "common.h"
#include "k95folder.h"
#include "kexcoresdk.h"

/*	Win95 shell doesn't support SHGetSpecialFolderPathA/W so we don't use it;
 *	it has SHGetSpecialFolderPath (@175) however which we link to.
 */
#ifdef SHGetSpecialFolderPath
#undef SHGetSpecialFolderPath
#endif
SHSTDAPI_(BOOL) SHGetSpecialFolderPath(HWND hwndOwner, LPSTR lpszPath, int nFolder, BOOL fCreate);


/* win95 port: CSIDL_INTERNET. Windows 98 SE's SHELL32 4.72 answers it with S_OK and the PIDL of the desktop's
 * Internet Explorer item - a "registered item" ID: 14h bytes, type 1Fh, sort order 68h, CLSID_Internet
 * {871C5380-42A0-1069-A2EA-08002B30309D} - whose path SHGetPathFromIDList cannot give (measured with verify/k98fold.c:
 * "01 loc 00000000 pidl set path 0"; 98 SE always has Internet Explorer's namespace). Windows 95's SHELL32 4.00 does
 * not know CSIDL_INTERNET (E_INVALIDARG). The same ID is built here, also without Internet Explorer, as 98's shell
 * builds it without looking at the registry; the sort order 68h is the one the shell gives this item on the desktop
 * (ReactOS's shell32 uses it too) - verify/k98csint.c prints 98's bytes to confirm it. A newer SHELL32 (Internet
 * Explorer 4's desktop update) answers itself. */
static HRESULT k95_internet_pidl(LPITEMIDLIST* ppidl)
{
	static const BYTE id[22] = { 0x14, 0x00, 0x1F, 0x68, 0x80, 0x53, 0x1C, 0x87, 0xA0, 0x42, 0x69, 0x10, 0xA2, 0xEA,
		0x08, 0x00, 0x2B, 0x30, 0x30, 0x9D, 0x00, 0x00 };
	LPMALLOC m;
	void* p;
	if (FAILED(SHGetMalloc(&m)))
		return E_OUTOFMEMORY;
	p = m->Alloc(sizeof(id));
	m->Release();
	if (!p)
		return E_OUTOFMEMORY;
	memcpy(p, id, sizeof(id));
	*ppidl = (LPITEMIDLIST) p;
	return S_OK;
}

/* MAKE_EXPORT SHGetSpecialFolderLocation_fix=SHGetSpecialFolderLocation */
HRESULT WINAPI SHGetSpecialFolderLocation_fix(HWND hwndOwner, int nFolder, LPVOID *_ppidl)
{
	LPITEMIDLIST *ppidl = (LPITEMIDLIST*) _ppidl;
	// explorer shouldn't receive this because of start menu bug which displays entries twice
	HRESULT hr;
	if (GetModuleHandle("EXPLORER.EXE") == NULL)
		nFolder = folder_fix(nFolder);
	hr = SHGetSpecialFolderLocation(hwndOwner, nFolder, ppidl);
	/* win95 port: the folders only SHELL32 4.72 knows, as Windows 98 SE gives them (Firefox finds its profile in
	 * CSIDL_APPDATA); folders SHELL32 4.00 knows keep its answer */
	if (FAILED(hr) && ppidl && (kexGetVersion() & 0x8000ffff) == 0x80000004 && (nFolder & ~CSIDL_FLAG_MASK) == CSIDL_INTERNET)
		hr = k95_internet_pidl(ppidl);
	else if (FAILED(hr) && ppidl && (kexGetVersion() & 0x8000ffff) == 0x80000004)
	{
		char path[MAX_PATH];
		HRESULT h95 = k95_ie4_folder(nFolder, path);
		if (h95 != E_INVALIDARG)
		{
			hr = h95;
			if (SUCCEEDED(hr))
			{
				IShellFolder* desktop;
				WCHAR wpath[MAX_PATH];
				ULONG eaten;
				*ppidl = NULL;
				MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
				hr = SHGetDesktopFolder(&desktop);
				if (SUCCEEDED(hr))
				{
					hr = desktop->ParseDisplayName(hwndOwner, NULL, wpath, &eaten, ppidl, NULL);
					desktop->Release();
				}
				if (FAILED(hr))
					*ppidl = NULL;
			}
		}
	}
	return hr;
}

/* MAKE_EXPORT SHGetSpecialFolderPathA_new=SHGetSpecialFolderPathA */
BOOL WINAPI SHGetSpecialFolderPathA_new(HWND hwndOwner, LPSTR lpszPath, int nFolder, BOOL fCreate)
{
	BOOL ret;
	nFolder = folder_fix(nFolder);
	ret = SHGetSpecialFolderPath(hwndOwner, lpszPath, nFolder, fCreate);
	/* win95 port: as Windows 98 SE answers (probe verify/k98fold.c). SHELL32 4.00 returns TRUE with an empty path for
	 * the virtual folders, where 98 returns FALSE; the folders only SHELL32 4.72 knows come from k95_ie4_folder. */
	if (lpszPath && (kexGetVersion() & 0x8000ffff) == 0x80000004)
	{
		if (ret && !lpszPath[0])
			ret = FALSE;
		if (!ret)
		{
			ret = k95_ie4_folder(nFolder & ~CSIDL_FLAG_MASK, lpszPath) == S_OK;
			if (!ret)
				lpszPath[0] = 0;
		}
	}
	return ret;
}

/* MAKE_EXPORT SHGetSpecialFolderPathW_new=SHGetSpecialFolderPathW */
BOOL WINAPI SHGetSpecialFolderPathW_new(HWND hwndOwner, LPWSTR lpszPathW, int nFolder, BOOL fCreate)
{
	char pathA[MAX_PATH];
	LPSTR lpszPathA = pathA;
	if (!lpszPathW)
		return E_INVALIDARG;
	*lpszPathW = L'\0';
	BOOL ret = SHGetSpecialFolderPathA_new(hwndOwner,lpszPathA,nFolder,fCreate);
	if (ret)
		AtoW(lpszPath,MAX_PATH);
	return ret;
}
