/*
 *  KernelEx
 *  Copyright (C) 2026, the KernelEx-95 authors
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


/*
 * StgCreateStorageEx / StgOpenStorageEx
 *
 * OLE32 of Windows 95 (with DCOM95) and of Windows 98 exports both, but the code is only "return
 * STG_E_UNIMPLEMENTEDFUNCTION". StgCreateDocfile and StgOpenStorage make and open the same compound files.
 * PowerPoint 2003 saves with StgCreateStorageEx only and could not save at all.
 *
 * The system's function runs first; only its "not implemented" is answered here, and only for compound files.
 * Property sets in NTFS streams (STGFMT_FILE) cannot exist on these systems and keep the system's answer.
 */

#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include "kexcoresdk.h"

#define SE_UNIMPLEMENTED	((HRESULT)0x800300FEL)
#define SE_INVALIDPOINTER	((HRESULT)0x80030009L)
#define SE_INVALIDFLAG		((HRESULT)0x800300FFL)
#define SE_FILEALREADYEXISTS	((HRESULT)0x80030050L)	/* StgOpenStorage: not a compound file */
#ifdef __cplusplus
#define IIDARG(p) (*(p))
#else
#define IIDARG(p) (p)
#endif

#define SM_SIMPLE		0x08000000

#define FMT_STORAGE	0
#define FMT_ANY		4
#define FMT_DOCFILE	5

typedef struct
{
	USHORT usVersion;
	USHORT reserved;
	ULONG ulSectorSize;
	const WCHAR* pwcsTemplateFile;	/* from version 2 on */
} STGOPT;

typedef HRESULT (WINAPI *STGEX)(const WCHAR*, DWORD, DWORD, DWORD, STGOPT*, void*, const IID*, void**);
typedef HRESULT (WINAPI *STGOPEN)(const WCHAR*, IUnknown*, DWORD, void*, DWORD, IUnknown**);
typedef HRESULT (WINAPI *STGCREATE)(const WCHAR*, DWORD, DWORD, IUnknown**);

static FARPROC sysproc(const char* name)
{
	HMODULE h = GetModuleHandleA("OLE32.DLL");
	return h ? kexGetProcAddress(h, name) : NULL;
}

/* what these systems' compound files can do: FILE_FLAG_NO_BUFFERING is only a speed hint */
static BOOL can_do(DWORD fmt, DWORD attrs, const STGOPT* opt)
{
	if (attrs && !(fmt == FMT_DOCFILE && attrs == FILE_FLAG_NO_BUFFERING))
		return FALSE;
	return !opt || (fmt == FMT_DOCFILE && (opt->usVersion == 1 || opt->usVersion == 2) && !opt->reserved);
}

static HRESULT hand_out(IUnknown* stg, const IID* iid, void** out)
{
	HRESULT hr = IUnknown_QueryInterface(stg, IIDARG(iid), out);
	IUnknown_Release(stg);
	return hr;
}

/* MAKE_EXPORT StgCreateStorageEx_new=StgCreateStorageEx */
HRESULT WINAPI StgCreateStorageEx_new(const WCHAR* name, DWORD mode, DWORD fmt, DWORD attrs, void* options, 
	void* sd, const IID* iid, void** out)
{
	STGOPT* opt = (STGOPT*)options;
	STGEX org = (STGEX)sysproc("StgCreateStorageEx");
	STGCREATE create;
	IUnknown* stg = NULL;
	HRESULT hr;

	if (org && (hr = org(name, mode, fmt, attrs, opt, sd, iid, out)) != SE_UNIMPLEMENTED)
		return hr;
	/* refused by the function itself; programs then make a normal file */
	if (mode & SM_SIMPLE)
		return SE_INVALIDFLAG;
	create = (STGCREATE)sysproc("StgCreateDocfile");
	if (!create || (fmt != FMT_STORAGE && fmt != FMT_DOCFILE) || !can_do(fmt, attrs, opt)
		|| (opt && opt->ulSectorSize && opt->ulSectorSize != 512 && opt->ulSectorSize != 4096))
		return SE_UNIMPLEMENTED;
	if (!out || !iid)
		return SE_INVALIDPOINTER;
	*out = NULL;
	/* sd: there is no file security to set; a file always gets 512 byte sectors, which every reader takes */
	hr = create(name, mode, 0, &stg);
	return FAILED(hr) ? hr : hand_out(stg, iid, out);
}

/* MAKE_EXPORT StgOpenStorageEx_new=StgOpenStorageEx */
HRESULT WINAPI StgOpenStorageEx_new(const WCHAR* name, DWORD mode, DWORD fmt, DWORD attrs, void* options, 
	void* reserved, const IID* iid, void** out)
{
	STGOPT* opt = (STGOPT*)options;
	STGEX org = (STGEX)sysproc("StgOpenStorageEx");
	STGOPEN open;
	IUnknown* stg = NULL;
	HRESULT hr;

	if (org && (hr = org(name, mode, fmt, attrs, opt, reserved, iid, out)) != SE_UNIMPLEMENTED)
		return hr;
	open = (STGOPEN)sysproc("StgOpenStorage");
	if (!open || (fmt != FMT_STORAGE && fmt != FMT_DOCFILE && fmt != FMT_ANY) || reserved || !can_do(fmt, attrs, opt))
		return SE_UNIMPLEMENTED;
	if (!out || !iid)
		return SE_INVALIDPOINTER;
	*out = NULL;
	hr = open(name, NULL, mode, NULL, 0, &stg);
	if (hr == SE_FILEALREADYEXISTS && fmt == FMT_ANY)
		return SE_UNIMPLEMENTED;	/* another kind of file: only NTFS could keep properties in it */
	if (FAILED(hr))
		return hr;
	if (opt)
		opt->ulSectorSize = 512;
	return hand_out(stg, iid, out);
}
