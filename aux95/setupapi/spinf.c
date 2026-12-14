/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SETUPAPI.DLL for Windows 95: what INF files say about files - directory IDs (the Windows 9x ones), target
 *  directories ([DestinationDirs]), source disks and files ([SourceDisksNames], [SourceDisksFiles]), INF file lists
 *  and their [Version] data, and compressed files: LZ (SZDD, as COMPRESS.EXE writes them) is expanded here, cabinets
 *  through CABINET.DLL's FDI (SetupIterateCabinet, SetupDecompressOrCopyFile).
 */
#include "spint.h"
#include <shlobj.h>
#include <fdi.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/******************************** directories ********************************/

void path_cat(char* path, const char* more, DWORD size)
{
	int n = lstrlenA(path);
	if (!more || !*more)
		return;
	while (*more == '\\' && n && path[n - 1] == '\\')
		more++;
	if (n && path[n - 1] != '\\' && *more != '\\')
	{
		if ((DWORD) n + 1 < size)
			path[n++] = '\\';
		path[n] = 0;
	}
	lstrcpynA(path + n, more, size - n);
}

static void win_dir(char* out, const char* sub, DWORD size)
{
	GetWindowsDirectoryA(out, size);
	path_cat(out, sub, size);
}

static void strip_slash(char* p)
{
	int n = lstrlenA(p);
	if (n > 3 && p[n - 1] == '\\')
		p[n - 1] = 0;
}

static BOOL shell_folder(int csidl, char* out, DWORD size)
{
	LPITEMIDLIST pidl = NULL;
	IMalloc* m = NULL;
	char tmp[MAX_PATH];
	BOOL ok = FALSE;
	if (csidl == CSIDL_PROGRAM_FILES || csidl == CSIDL_PROGRAM_FILES_COMMON)
	{
		/* Windows 95's SHELL32 does not know these: the values Windows keeps for them */
		HKEY k;
		DWORD sz = size;
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion", 0, KEY_READ, &k))
			return FALSE;
		ok = !RegQueryValueExA(k, csidl == CSIDL_PROGRAM_FILES ? "ProgramFilesDir" : "CommonFilesDir", NULL, NULL,
				(BYTE*) out, &sz);
		RegCloseKey(k);
		return ok;
	}
	if (SHGetSpecialFolderLocation(NULL, csidl, &pidl) == S_OK && pidl)
	{
		if (SHGetPathFromIDListA(pidl, tmp) && tmp[0])
		{
			lstrcpynA(out, tmp, size);
			ok = TRUE;
		}
		if (SHGetMalloc(&m) == S_OK && m)
		{
			m->lpVtbl->Free(m, pidl);
			m->lpVtbl->Release(m);
		}
	}
	return ok;
}

/* a directory ID's path: the Windows 9x logical disk IDs (10 Windows, 11 SYSTEM, 12 IOSUBSYS, 13 COMMAND, ...), the
   shell folders (16384 + CSIDL), and the INF's own ones (SetupSetDirectoryId) */
BOOL dirid_path(inf_file* f, DWORD id, char* out, DWORD size)
{
	char root[MAX_PATH];
	out[0] = 0;
	GetWindowsDirectoryA(root, sizeof(root));
	root[3] = 0;                                /* "C:\" */
	if (id >= DIRID_USER && id < 0x10000)
	{
		int i;
		for (i = 0 ; f && i < f->ndirids ; i++)
			if (f->dirids[i].id == id)
			{
				lstrcpynA(out, f->dirids[i].path, size);
				return TRUE;
			}
		return FALSE;
	}
	if (id >= 0x4000 && id < 0x4100)
		return shell_folder(id - 0x4000, out, size);
	switch (id)
	{
	case (DWORD) DIRID_ABSOLUTE:
	case DIRID_ABSOLUTE_16BIT:
	case DIRID_NULL:
		return TRUE;
	case DIRID_SRCPATH:
		if (f && f->path)
		{
			char* p;
			lstrcpynA(out, f->path, size);
			if ((p = strrchr(out, '\\')))
				*p = 0;
			return TRUE;
		}
		return FALSE;
	case 10: case 25: case 26: case 53:
		win_dir(out, NULL, size);
		return TRUE;
	case 11: case 50:
		GetSystemDirectoryA(out, size);
		return TRUE;
	case 12:
		GetSystemDirectoryA(out, size);
		path_cat(out, "IOSUBSYS", size);
		return TRUE;
	case 13:
		win_dir(out, "COMMAND", size);
		return TRUE;
	case 17:
		win_dir(out, "INF", size);
		return TRUE;
	case 18:
		win_dir(out, "HELP", size);
		return TRUE;
	case 20:
		win_dir(out, "FONTS", size);
		return TRUE;
	case 21:
		GetSystemDirectoryA(out, size);
		path_cat(out, "VIEWERS", size);
		return TRUE;
	case 22:
		GetSystemDirectoryA(out, size);
		path_cat(out, "VMM32", size);
		return TRUE;
	case 23:
		GetSystemDirectoryA(out, size);
		path_cat(out, "COLOR", size);
		return TRUE;
	case 24: case 30: case 54:
		lstrcpynA(out, root, size);
		return TRUE;
	}
	return FALSE;
}

/* "dirid[,subdir]" of a [DestinationDirs] line */
static BOOL dest_line(inf_file* f, inf_line* l, char* out, DWORD size)
{
	char* end;
	DWORD id;
	if (!l->nfields)
		return FALSE;
	id = strtoul(l->fields[0], &end, 10);
	if (*end && l->fields[0][0] != '-')
		return FALSE;
	if (l->fields[0][0] == '-')
		id = (DWORD) strtol(l->fields[0], &end, 10);
	if (!dirid_path(f, id, out, size))
		return FALSE;
	if (l->nfields > 1)
		path_cat(out, l->fields[1], size);
	strip_slash(out);
	return TRUE;
}

/* the target directory of a section: its [DestinationDirs] line, else DefaultDestDir, else the system directory */
BOOL target_dir(inf_file* f, const char* section, char* out, DWORD size)
{
	inf_section* d = find_section(f, "DestinationDirs");
	int i;
	for (i = 0 ; section && d && i < d->n ; i++)
		if (d->lines[i].key && !lstrcmpiA(d->lines[i].key, section))
			return dest_line(f, &d->lines[i], out, size);
	for (i = 0 ; d && i < d->n ; i++)
		if (d->lines[i].key && !lstrcmpiA(d->lines[i].key, "DefaultDestDir"))
			return dest_line(f, &d->lines[i], out, size);
	return dirid_path(f, DIRID_DEFAULT, out, size);
}

X95 BOOL WINAPI x95_SetupGetTargetPathA(HINF InfHandle, PINFCONTEXT InfContext, PCSTR Section, PSTR ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	inf_file* f = to_inf(InfContext ? InfContext->CurrentInf : InfHandle);
	char path[MAX_PATH];
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (InfContext)
	{
		if ((int) InfContext->Section >= f->n)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		Section = f->sec[InfContext->Section].name;
	}
	if (!target_dir(f, Section, path, sizeof(path)))
	{
		SetLastError(ERROR_INVALID_DATA);
		return FALSE;
	}
	return outq_a(path, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE);
}

X95 BOOL WINAPI x95_SetupGetTargetPathW(HINF InfHandle, PINFCONTEXT InfContext, PCWSTR Section, PWSTR ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	char path[MAX_PATH], *s = w2a(Section);
	BOOL r = x95_SetupGetTargetPathA(InfHandle, InfContext, s, path, sizeof(path), NULL);
	xfree(s);
	return r && outq_w(path, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE);
}

static BOOL set_directory_id(HINF InfHandle, DWORD Id, const char* Directory)
{
	inf_file* f = to_inf(InfHandle);
	int i;
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!Id)
	{
		/* all of them go */
		for (i = 0 ; i < f->ndirids ; i++)
			xfree(f->dirids[i].path);
		f->ndirids = 0;
		return TRUE;
	}
	if (Id < DIRID_USER || Id >= 0x10000)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	for (i = 0 ; i < f->ndirids ; i++)
		if (f->dirids[i].id == Id)
			break;
	if (!Directory)
	{
		if (i < f->ndirids)
		{
			xfree(f->dirids[i].path);
			f->dirids[i] = f->dirids[--f->ndirids];
		}
		return TRUE;
	}
	if (i == f->ndirids)
	{
		void* p = xrealloc(f->dirids, (f->ndirids + 1) * sizeof(f->dirids[0]));
		if (!p)
		{
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return FALSE;
		}
		f->dirids = (struct dirid*) p;
		f->dirids[i].id = Id;
		f->dirids[i].path = NULL;
		f->ndirids++;
	}
	xfree(f->dirids[i].path);
	f->dirids[i].path = xstrdup(Directory);
	strip_slash(f->dirids[i].path);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupSetDirectoryIdA(HINF InfHandle, DWORD Id, PCSTR Directory)
{
	return set_directory_id(InfHandle, Id, Directory);
}

X95 BOOL WINAPI x95_SetupSetDirectoryIdW(HINF InfHandle, DWORD Id, PCWSTR Directory)
{
	char* d = w2a(Directory);
	BOOL r = set_directory_id(InfHandle, Id, d);
	xfree(d);
	return r;
}

X95 BOOL WINAPI x95_SetupSetDirectoryIdExA(HINF InfHandle, DWORD Id, PCSTR Directory, DWORD Flags, DWORD Reserved1, PVOID Reserved2)
{
	if ((Flags & ~SETDIRID_NOT_FULL_PATH) || Reserved1 || Reserved2)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return set_directory_id(InfHandle, Id, Directory);
}

X95 BOOL WINAPI x95_SetupSetDirectoryIdExW(HINF InfHandle, DWORD Id, PCWSTR Directory, DWORD Flags, DWORD Reserved1, PVOID Reserved2)
{
	char* d = w2a(Directory);
	BOOL r = x95_SetupSetDirectoryIdExA(InfHandle, Id, d, Flags, Reserved1, Reserved2);
	xfree(d);
	return r;
}

/* the section to install: Windows 9x knows no platform decorations (.NT, .NTx86), so it is the section itself */
/* Windows 98 SE (measured): Windows 9x knows no decorations, the section itself is the one to install; the INF is
   not looked at (NULL works), a NULL name is "", a NULL buffer only gives the size. Success clears the error code;
   *Extension is set to NULL when the name is copied. */
static BOOL actual_section(const char* name, char* abuf, WCHAR* wbuf, DWORD size, PDWORD req, void** ext)
{
	DWORD n;
	if (!name)
		name = "";
	n = abuf || !wbuf ? (DWORD) lstrlenA(name) + 1 : (DWORD) MultiByteToWideChar(CP_ACP, 0, name, -1, NULL, 0);
	if (req)
		*req = n;
	if (!abuf && !wbuf)
	{
		SetLastError(NO_ERROR);
		return TRUE;
	}
	if (size < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	if (abuf)
		memcpy(abuf, name, n);
	else
		MultiByteToWideChar(CP_ACP, 0, name, -1, wbuf, size);
	if (ext)
		*ext = NULL;
	SetLastError(NO_ERROR);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupDiGetActualSectionToInstallA(HINF InfHandle, PCSTR InfSectionName, PSTR InfSectionWithExt,
		DWORD InfSectionWithExtSize, PDWORD RequiredSize, PSTR* Extension)
{
	return actual_section(InfSectionName, InfSectionWithExt, NULL, InfSectionWithExtSize, RequiredSize, (void**) Extension);
}

X95 BOOL WINAPI x95_SetupDiGetActualSectionToInstallW(HINF InfHandle, PCWSTR InfSectionName, PWSTR InfSectionWithExt,
		DWORD InfSectionWithExtSize, PDWORD RequiredSize, PWSTR* Extension)
{
	char* s = w2a(InfSectionName);
	BOOL r;
	if (InfSectionWithExt)
		r = actual_section(s, NULL, InfSectionWithExt, InfSectionWithExtSize, RequiredSize, (void**) Extension);
	else
	{
		/* the size in characters of the wide name */
		DWORD n = InfSectionName ? (DWORD) lstrlenW(InfSectionName) + 1 : 1;
		if (RequiredSize)
			*RequiredSize = n;
		SetLastError(NO_ERROR);
		r = TRUE;
	}
	xfree(s);
	return r;
}

/******************************** source disks and files ********************************/

/* [SourceDisksFiles]: "file = diskid[,subdir[,size]]" */
static inf_line* source_file_line(inf_file* f, const char* file)
{
	inf_section* s = find_section(f, "SourceDisksFiles");
	int i;
	for (i = 0 ; s && file && i < s->n ; i++)
		if (s->lines[i].key && !lstrcmpiA(s->lines[i].key, file))
			return &s->lines[i];
	return NULL;
}

BOOL source_location(inf_file* f, const char* file, UINT* id, char* subdir, DWORD size)
{
	inf_line* l = source_file_line(f, file);
	if (!l || !l->nfields)
	{
		SetLastError(ERROR_LINE_NOT_FOUND);
		return FALSE;
	}
	if (id)
		*id = strtoul(l->fields[0], NULL, 10);
	if (subdir)
		lstrcpynA(subdir, l->nfields > 1 ? l->fields[1] : "", size);
	return TRUE;
}

/* the file SetupGetSourceFileLocation and SetupGetSourceFileSize look up for a line of a copy section
   "destination[,source[,temporary[,flags]]]": Windows 98 SE takes the first field, the destination name, even when a
   source name follows (measured: verify/k98dev.c [INF sources]) */
static const char* copy_line_file(inf_line* l)
{
	return l->nfields ? l->fields[0] : l->key;
}

X95 BOOL WINAPI x95_SetupGetSourceFileLocationA(HINF InfHandle, PINFCONTEXT InfContext, PCSTR FileName, PUINT SourceId,
		PSTR ReturnBuffer, DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	inf_file* f = to_inf(InfHandle);
	char sub[MAX_PATH];
	/* Windows 98 SE (measured): no file and no context is ERROR_INVALID_PARAMETER, a NULL handle is a file not
	   found (ERROR_LINE_NOT_FOUND) */
	if (!InfContext && !FileName)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!f)
	{
		SetLastError(InfHandle ? ERROR_INVALID_HANDLE : ERROR_LINE_NOT_FOUND);
		return FALSE;
	}
	if (InfContext)
	{
		inf_line* l = ctx_line(InfContext);
		if (!l)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		FileName = copy_line_file(l);
	}
	if (!FileName || !source_location(f, FileName, SourceId, sub, sizeof(sub)))
	{
		SetLastError(ERROR_LINE_NOT_FOUND);
		return FALSE;
	}
	return outq_a(sub, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE);
}

X95 BOOL WINAPI x95_SetupGetSourceFileLocationW(HINF InfHandle, PINFCONTEXT InfContext, PCWSTR FileName, PUINT SourceId,
		PWSTR ReturnBuffer, DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	char sub[MAX_PATH], *n = w2a(FileName);
	BOOL r = x95_SetupGetSourceFileLocationA(InfHandle, InfContext, n, SourceId, sub, sizeof(sub), NULL);
	xfree(n);
	return r && outq_w(sub, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE);
}

/* [SourceDisksNames]: "diskid = description, tagfile, unused, path" */
BOOL source_info(inf_file* f, UINT id, DWORD what, char* out, DWORD size)
{
	inf_section* s = find_section(f, "SourceDisksNames");
	int i, fi;
	switch (what)
	{
	case SRCINFO_PATH: fi = 3; break;
	case SRCINFO_TAGFILE: fi = 1; break;
	case SRCINFO_DESCRIPTION: fi = 0; break;
	default:
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	for (i = 0 ; s && i < s->n ; i++)
	{
		inf_line* l = &s->lines[i];
		if (l->key && strtoul(l->key, NULL, 10) == id && l->key[0] >= '0' && l->key[0] <= '9')
		{
			lstrcpynA(out, fi < l->nfields ? l->fields[fi] : "", size);
			return TRUE;
		}
	}
	/* Windows 98 SE (measured): a disk not listed has an empty path and tag file (ERROR_LINE_NOT_FOUND left as the
	   error code), but no description */
	if (what != SRCINFO_DESCRIPTION)
	{
		lstrcpynA(out, "", size);
		SetLastError(ERROR_LINE_NOT_FOUND);
		return TRUE;
	}
	SetLastError(ERROR_LINE_NOT_FOUND);
	return FALSE;
}

X95 BOOL WINAPI x95_SetupGetSourceInfoA(HINF InfHandle, UINT SourceId, UINT InfoDesired, PSTR ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	inf_file* f = to_inf(InfHandle);
	char s[MAX_PATH];
	if (!f)
	{
		/* Windows 98 SE: a NULL handle has no [SourceDisksNames] line (measured) */
		SetLastError(InfHandle ? ERROR_INVALID_HANDLE : ERROR_LINE_NOT_FOUND);
		return FALSE;
	}
	SetLastError(NO_ERROR);
	if (!source_info(f, SourceId, InfoDesired, s, sizeof(s)))
		return FALSE;
	return outq_a(s, ReturnBuffer, ReturnBufferSize, RequiredSize, GetLastError() == ERROR_LINE_NOT_FOUND);
}

X95 BOOL WINAPI x95_SetupGetSourceInfoW(HINF InfHandle, UINT SourceId, UINT InfoDesired, PWSTR ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	inf_file* f = to_inf(InfHandle);
	char s[MAX_PATH];
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	SetLastError(NO_ERROR);
	if (!source_info(f, SourceId, InfoDesired, s, sizeof(s)))
		return FALSE;
	return outq_w(s, ReturnBuffer, ReturnBufferSize, RequiredSize, GetLastError() == ERROR_LINE_NOT_FOUND);
}

static BOOL file_size_of(inf_file* f, const char* file, DWORD* size)
{
	inf_line* l = source_file_line(f, file);
	if (!l || l->nfields < 3 || !l->fields[2][0])
		return FALSE;
	*size = strtoul(l->fields[2], NULL, 10);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupGetSourceFileSizeA(HINF InfHandle, PINFCONTEXT InfContext, PCSTR FileName, PCSTR Section,
		PDWORD FileSize, UINT RoundingFactor)
{
	inf_file* f = to_inf(InfHandle);
	DWORD total = 0, sz;
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!FileSize)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (Section)
	{
		inf_section* s = find_section(f, Section);
		int i;
		if (!s)
		{
			SetLastError(ERROR_SECTION_NOT_FOUND);
			return FALSE;
		}
		for (i = 0 ; i < s->n ; i++)
		{
			if (!file_size_of(f, copy_line_file(&s->lines[i]), &sz))
			{
				*FileSize = total;      /* the sum so far stays (Windows 98 SE, measured) */
				SetLastError(ERROR_LINE_NOT_FOUND);
				return FALSE;
			}
			total += RoundingFactor ? (sz + RoundingFactor - 1) / RoundingFactor * RoundingFactor : sz;
		}
	}
	else
	{
		if (InfContext)
		{
			inf_line* l = ctx_line(InfContext);
			if (!l)
			{
				SetLastError(ERROR_INVALID_PARAMETER);
				return FALSE;
			}
			FileName = copy_line_file(l);
		}
		if (!FileName || !file_size_of(f, FileName, &sz))
		{
			SetLastError(ERROR_LINE_NOT_FOUND);
			return FALSE;
		}
		total = RoundingFactor ? (sz + RoundingFactor - 1) / RoundingFactor * RoundingFactor : sz;
	}
	*FileSize = total;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupGetSourceFileSizeW(HINF InfHandle, PINFCONTEXT InfContext, PCWSTR FileName, PCWSTR Section,
		PDWORD FileSize, UINT RoundingFactor)
{
	char *n = w2a(FileName), *s = w2a(Section);
	BOOL r = x95_SetupGetSourceFileSizeA(InfHandle, InfContext, n, s, FileSize, RoundingFactor);
	xfree(n);
	xfree(s);
	return r;
}

/******************************** INF lists and [Version] data ********************************/

/* SP_INF_INFORMATION's VersionData (its layout is the DLL's own): per INF its full path, then the [Version] lines
   as key and value strings, ended by an empty key */
static DWORD version_data(const char* path, char* out)
{
	inf_file* f = inf_load(path);
	inf_section* v = f ? find_section(f, "Version") : NULL;
	DWORD n = 0;
	int i;
#define PUT(s) do { DWORD l_ = lstrlenA(s) + 1; if (out) memcpy(out + n, s, l_); n += l_; } while (0)
	PUT(path);
	for (i = 0 ; v && i < v->n ; i++)
		if (v->lines[i].key && v->lines[i].key[0])
		{
			PUT(v->lines[i].key);
			PUT(v->lines[i].nfields ? v->lines[i].fields[0] : "");
		}
	PUT("");
#undef PUT
	if (f)
		inf_free(f);
	return n;
}

static BOOL find_inf_file(const char* name, DWORD control, char* path)
{
	char dirs[3][MAX_PATH], *fp;
	int i, nd = 0;
	if (control == INFINFO_INF_NAME_IS_ABSOLUTE || strchr(name, '\\') || strchr(name, ':'))
	{
		if (GetFileAttributesA(name) == 0xFFFFFFFF)
			return FALSE;
		GetFullPathNameA(name, MAX_PATH, path, &fp);
		return TRUE;
	}
	if (control == INFINFO_INF_PATH_LIST_SEARCH)
	{
		/* DevicePath: the folders Windows searches for INF files */
		HKEY k;
		char list[1024], *p, *e;
		DWORD sz = sizeof(list);
		list[0] = 0;
		if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion", 0, KEY_READ, &k))
		{
			RegQueryValueExA(k, "DevicePath", NULL, NULL, (BYTE*) list, &sz);
			RegCloseKey(k);
		}
		if (!list[0])
			win_dir(list, "INF", sizeof(list));
		for (p = list ; *p ; p = e)
		{
			e = strchr(p, ';');
			if (e)
				*e++ = 0;
			else
				e = p + lstrlenA(p);
			lstrcpynA(path, p, MAX_PATH);
			path_cat(path, name, MAX_PATH);
			if (GetFileAttributesA(path) != 0xFFFFFFFF)
				return TRUE;
		}
		return FALSE;
	}
	win_dir(dirs[0], "INF", MAX_PATH);
	GetSystemDirectoryA(dirs[1], MAX_PATH);
	if (control == INFINFO_REVERSE_DEFAULT_SEARCH)
	{
		lstrcpyA(dirs[2], dirs[0]);
		lstrcpyA(dirs[0], dirs[1]);
		lstrcpyA(dirs[1], dirs[2]);
	}
	nd = 2;
	for (i = 0 ; i < nd ; i++)
	{
		lstrcpyA(path, dirs[i]);
		path_cat(path, name, MAX_PATH);
		if (GetFileAttributesA(path) != 0xFFFFFFFF)
			return TRUE;
	}
	return FALSE;
}

static BOOL get_inf_information(LPCVOID InfSpec, DWORD SearchControl, PSP_INF_INFORMATION ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize, BOOL wide)
{
	char path[MAX_PATH];
	char** files;
	int nfiles, i;
	DWORD need, style, n, e = GetLastError();
	inf_file* f = NULL;
	if (!InfSpec || SearchControl < INFINFO_INF_SPEC_IS_HINF || SearchControl > INFINFO_INF_PATH_LIST_SEARCH)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (SearchControl == INFINFO_INF_SPEC_IS_HINF)
	{
		if (!(f = to_inf((HINF) InfSpec)))
		{
			SetLastError(ERROR_INVALID_HANDLE);
			return FALSE;
		}
		files = f->files;
		nfiles = f->nfiles;
		style = f->style;
	}
	else
	{
		char* name = wide ? w2a((LPCWSTR) InfSpec) : xstrdup((const char*) InfSpec);
		BOOL found = name && find_inf_file(name, SearchControl, path);
		xfree(name);
		if (!found)
		{
			SetLastError(ERROR_FILE_NOT_FOUND);
			return FALSE;
		}
		if (!(f = inf_load(path)))
			return FALSE;
		style = f->style;
		inf_free(f);
		/* what Windows 98 SE leaves as the error code after reading a file (measured; it looks for the
		   [Version] signature) */
		e = style == INF_STYLE_WIN4 ? NO_ERROR : ERROR_LINE_NOT_FOUND;
		f = NULL;
		files = (char**) xalloc(sizeof(char*));
		files[0] = path;
		nfiles = 1;
	}
	need = FIELD_OFFSET(SP_INF_INFORMATION, VersionData);
	for (i = 0 ; i < nfiles ; i++)
		need += version_data(files[i], NULL);
	if (RequiredSize)
		*RequiredSize = need;
	if (ReturnBuffer && ReturnBufferSize >= need)
	{
		ReturnBuffer->InfStyle = style;
		ReturnBuffer->InfCount = nfiles;
		for (i = 0, n = 0 ; i < nfiles ; i++)
			n += version_data(files[i], (char*) ReturnBuffer->VersionData + n);
	}
	if (!f)
		xfree(files);
	/* Windows 98 SE (measured): a NULL buffer asks for the size (TRUE); success leaves the error code as it was */
	if (ReturnBuffer && ReturnBufferSize < need)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	SetLastError(e);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupGetInfInformationA(LPCVOID InfSpec, DWORD SearchControl, PSP_INF_INFORMATION ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	return get_inf_information(InfSpec, SearchControl, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE);
}

X95 BOOL WINAPI x95_SetupGetInfInformationW(LPCVOID InfSpec, DWORD SearchControl, PSP_INF_INFORMATION ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	return get_inf_information(InfSpec, SearchControl, ReturnBuffer, ReturnBufferSize, RequiredSize, TRUE);
}

/* the entry of INF number index in VersionData */
static const char* inf_entry(PSP_INF_INFORMATION info, UINT index)
{
	const char* p = (const char*) info->VersionData;
	UINT i;
	if (!info || index >= info->InfCount)
		return NULL;
	for (i = 0 ; i < index ; i++)
	{
		p += lstrlenA(p) + 1;               /* the path */
		while (*p)
		{
			p += lstrlenA(p) + 1;           /* key */
			p += lstrlenA(p) + 1;           /* value */
		}
		p++;
	}
	return p;
}

X95 BOOL WINAPI x95_SetupQueryInfFileInformationA(PSP_INF_INFORMATION InfInformation, UINT InfIndex, PSTR ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	const char* p = InfInformation ? inf_entry(InfInformation, InfIndex) : NULL;
	if (!p)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return outq_a(p, ReturnBuffer, ReturnBufferSize, RequiredSize, TRUE);
}

X95 BOOL WINAPI x95_SetupQueryInfFileInformationW(PSP_INF_INFORMATION InfInformation, UINT InfIndex, PWSTR ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	const char* p = InfInformation ? inf_entry(InfInformation, InfIndex) : NULL;
	if (!p)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return outq_w(p, ReturnBuffer, ReturnBufferSize, RequiredSize, TRUE);
}

/* one key's value; without a key all of them as a multi-string of keys and values, "key\0value\0...\0" (Windows 98
   SE, measured) */
static char* version_value(PSP_INF_INFORMATION info, UINT index, const char* key, BOOL* multi)
{
	const char* p = info ? inf_entry(info, index) : NULL;
	char* all = NULL;
	DWORD n = 0;
	*multi = !key;
	if (!p)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	p += lstrlenA(p) + 1;
	while (*p)
	{
		const char* v = p + lstrlenA(p) + 1;
		if (key && !lstrcmpiA(p, key))
			return xstrdup(v);
		if (!key)
		{
			DWORD lk = lstrlenA(p) + 1, lv = lstrlenA(v) + 1;
			char* na = (char*) xrealloc(all, n + lk + lv + 1);
			if (!na)
			{
				xfree(all);
				SetLastError(ERROR_NOT_ENOUGH_MEMORY);
				return NULL;
			}
			all = na;
			memcpy(all + n, p, lk);
			memcpy(all + n + lk, v, lv);
			n += lk + lv;
			all[n] = 0;
		}
		p = v + lstrlenA(v) + 1;
	}
	if (!key)
		return all ? all : (char*) xalloc(2);
	SetLastError(ERROR_INVALID_DATA);
	return NULL;
}

X95 BOOL WINAPI x95_SetupQueryInfVersionInformationA(PSP_INF_INFORMATION InfInformation, UINT InfIndex, PCSTR Key,
		PSTR ReturnBuffer, DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	BOOL multi, r;
	char* v = version_value(InfInformation, InfIndex, Key, &multi);
	if (!v)
		return FALSE;
	r = multi ? outq_multi_a(v, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE) :
			outq_a(v, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE);
	xfree(v);
	return r;
}

X95 BOOL WINAPI x95_SetupQueryInfVersionInformationW(PSP_INF_INFORMATION InfInformation, UINT InfIndex, PCWSTR Key,
		PWSTR ReturnBuffer, DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	BOOL multi, r;
	char *k = w2a(Key), *v = version_value(InfInformation, InfIndex, k, &multi);
	xfree(k);
	if (!v)
		return FALSE;
	r = multi ? outq_multi_w(v, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE) :
			outq_w(v, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE);
	xfree(v);
	return r;
}

/* the INF files of a folder (the INF folder for NULL) of the styles asked for, as a multi-string of names */
static char* inf_file_list(const char* dir, DWORD styles)
{
	char pattern[MAX_PATH], path[MAX_PATH], *list = NULL;
	WIN32_FIND_DATAA fd;
	HANDLE h;
	DWORD n = 0;
	if (dir)
		lstrcpynA(pattern, dir, sizeof(pattern));
	else
		win_dir(pattern, "INF", sizeof(pattern));
	lstrcpyA(path, pattern);
	path_cat(pattern, "*.INF", sizeof(pattern));
	list = (char*) xalloc(2);
	h = FindFirstFileA(pattern, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return list;
	do
	{
		char full[MAX_PATH];
		inf_file* f;
		const char* dot;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		dot = strrchr(fd.cFileName, '.');
		if (!dot || lstrcmpiA(dot, ".inf"))
			continue;
		lstrcpyA(full, path);
		path_cat(full, fd.cFileName, sizeof(full));
		if (!(f = inf_read(full)))          /* listed by style, syntax errors or not (Windows 98 SE, measured) */
			continue;
		if (f->style & styles)
		{
			DWORD l = lstrlenA(fd.cFileName) + 1;
			char* p = (char*) xrealloc(list, n + l + 1);
			if (p)
			{
				list = p;
				memcpy(list + n, fd.cFileName, l);
				n += l;
				list[n] = 0;
			}
		}
		inf_free(f);
	}
	while (FindNextFileA(h, &fd));
	FindClose(h);
	return list;
}

X95 BOOL WINAPI x95_SetupGetInfFileListA(PCSTR DirectoryPath, DWORD InfStyle, PSTR ReturnBuffer, DWORD ReturnBufferSize,
		PDWORD RequiredSize)
{
	char* l;
	BOOL r;
	if (!(InfStyle & (INF_STYLE_OLDNT | INF_STYLE_WIN4)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	l = inf_file_list(DirectoryPath, InfStyle);
	r = outq_multi_a(l, ReturnBuffer, ReturnBufferSize, RequiredSize, TRUE);
	xfree(l);
	return r;
}

X95 BOOL WINAPI x95_SetupGetInfFileListW(PCWSTR DirectoryPath, DWORD InfStyle, PWSTR ReturnBuffer, DWORD ReturnBufferSize,
		PDWORD RequiredSize)
{
	char *d, *l;
	BOOL r;
	if (!(InfStyle & (INF_STYLE_OLDNT | INF_STYLE_WIN4)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	d = w2a(DirectoryPath);
	l = inf_file_list(d, InfStyle);
	r = outq_multi_w(l, ReturnBuffer, ReturnBufferSize, RequiredSize, TRUE);
	xfree(d);
	xfree(l);
	return r;
}

/******************************** compressed files ********************************/

static const BYTE szdd_magic[8] = { 'S', 'Z', 'D', 'D', 0x88, 0xF0, 0x27, 0x33 };

static BYTE* read_all(const char* path, DWORD* size)
{
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	BYTE* d;
	DWORD got;
	if (h == INVALID_HANDLE_VALUE)
		return NULL;
	*size = GetFileSize(h, NULL);
	d = (BYTE*) xalloc(*size + 1);
	if (!d || !ReadFile(h, d, *size, &got, NULL) || got != *size)
	{
		CloseHandle(h);
		xfree(d);
		SetLastError(ERROR_READ_FAULT);
		return NULL;
	}
	CloseHandle(h);
	return d;
}

/* SZDD (COMPRESS.EXE): a 14-byte header (magic, 'A', the last character of the name, the expanded size), then
   LZSS with a 4096-byte window of spaces starting at 4096-16; each flag byte covers 8 items, bit set = a literal
   byte, bit clear = position (12 bits) and length - 3 (4 bits) */
static BYTE* szdd_expand(const BYTE* in, DWORD n, DWORD* outsize)
{
	BYTE win[4096], *out;
	DWORD want, o = 0, ip = 14, pos = 4096 - 16;
	if (n < 14 || memcmp(in, szdd_magic, 8))
		return NULL;
	want = in[10] | (in[11] << 8) | (in[12] << 16) | ((DWORD) in[13] << 24);
	out = (BYTE*) xalloc(want + 1);
	if (!out)
		return NULL;
	memset(win, ' ', sizeof(win));
	while (ip < n && o < want)
	{
		BYTE flags = in[ip++];
		int bit;
		for (bit = 0 ; bit < 8 && ip < n && o < want ; bit++)
		{
			if (flags & (1 << bit))
			{
				BYTE c = in[ip++];
				out[o++] = c;
				win[pos] = c;
				pos = (pos + 1) & 4095;
			}
			else
			{
				DWORD p, len, k;
				if (ip + 1 >= n)
				{
					ip = n;
					break;
				}
				p = in[ip] | ((in[ip + 1] & 0xF0) << 4);
				len = (in[ip + 1] & 0x0F) + 3;
				ip += 2;
				for (k = 0 ; k < len && o < want ; k++)
				{
					BYTE c = win[(p + k) & 4095];
					out[o++] = c;
					win[pos] = c;
					pos = (pos + 1) & 4095;
				}
			}
		}
	}
	*outsize = o;
	return out;
}

static BOOL write_all(const char* path, const BYTE* d, DWORD n)
{
	HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD w;
	BOOL ok;
	if (h == INVALID_HANDLE_VALUE)
		return FALSE;
	ok = WriteFile(h, d, n, &w, NULL) && w == n;
	CloseHandle(h);
	return ok;
}

/* the type of a file: SZDD, a cabinet ("MSCF") or plain; for a cabinet the size of the file of that name in it
   (else its first file) */
static UINT file_type(const char* path, const char* want, DWORD* srcsize, DWORD* dstsize)
{
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	BYTE hd[64];
	DWORD got = 0, sz;
	UINT t = FILE_COMPRESSION_NONE;
	if (h == INVALID_HANDLE_VALUE)
		return (UINT) -1;
	sz = GetFileSize(h, NULL);
	*srcsize = *dstsize = sz;
	ReadFile(h, hd, sizeof(hd), &got, NULL);
	if (got >= 14 && !memcmp(hd, szdd_magic, 8))
	{
		t = FILE_COMPRESSION_WINLZA;
		*dstsize = hd[10] | (hd[11] << 8) | (hd[12] << 16) | ((DWORD) hd[13] << 24);
	}
	else if (got >= 36 && !memcmp(hd, "MSCF", 4))
	{
		DWORD off = hd[16] | (hd[17] << 8) | (hd[18] << 16) | ((DWORD) hd[19] << 24);
		WORD files = hd[28] | (hd[29] << 8), i;
		t = FILE_COMPRESSION_MSZIP;
		for (i = 0 ; i < files ; i++)
		{
			BYTE fe[16 + 256];
			DWORD fsize;
			SetFilePointer(h, off, NULL, FILE_BEGIN);
			if (!ReadFile(h, fe, sizeof(fe), &got, NULL) || got < 17)
				break;
			fe[sizeof(fe) - 1] = 0;
			fsize = fe[0] | (fe[1] << 8) | (fe[2] << 16) | ((DWORD) fe[3] << 24);
			if (!i)
				*dstsize = fsize;
			if (want && !lstrcmpiA((char*) fe + 16, want))
			{
				*dstsize = fsize;
				break;
			}
			off += 16 + lstrlenA((char*) fe + 16) + 1;
		}
	}
	CloseHandle(h);
	return t;
}

/* the file, or its compressed name (the extension's last character replaced by '_', or "._" added) */
DWORD compression_info(const char* src, char* actual, DWORD* srcsize, DWORD* dstsize, UINT* type)
{
	char path[MAX_PATH], *base, *dot;
	DWORD ss, ds;
	UINT t;
	const char* want;
	lstrcpynA(path, src, sizeof(path) - 2);
	want = strrchr(src, '\\') ? strrchr(src, '\\') + 1 : src;
	t = file_type(path, want, &ss, &ds);
	if (t == (UINT) -1)
	{
		base = strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path;
		dot = strrchr(base, '.');
		if (!dot)
			lstrcatA(path, "._");
		else if (lstrlenA(dot + 1) < 3)
			lstrcatA(path, "_");
		else
			path[lstrlenA(path) - 1] = '_';
		t = file_type(path, want, &ss, &ds);
	}
	if (t == (UINT) -1)
		return ERROR_FILE_NOT_FOUND;
	if (actual)
		lstrcpyA(actual, path);
	if (srcsize)
		*srcsize = ss;
	if (dstsize)
		*dstsize = ds;
	if (type)
		*type = t;
	return NO_ERROR;
}

X95 DWORD WINAPI x95_SetupGetFileCompressionInfoA(PCSTR SourceFileName, PSTR* ActualSourceFileName, PDWORD SourceFileSize,
		PDWORD TargetFileSize, PUINT CompressionType)
{
	char actual[MAX_PATH];
	DWORD e;
	if (!SourceFileName || !ActualSourceFileName || !SourceFileSize || !TargetFileSize || !CompressionType)
		return ERROR_INVALID_PARAMETER;
	e = compression_info(SourceFileName, actual, SourceFileSize, TargetFileSize, CompressionType);
	if (e)
		return e;
	/* the caller frees the name with LocalFree */
	*ActualSourceFileName = (PSTR) LocalAlloc(LMEM_FIXED, lstrlenA(actual) + 1);
	if (!*ActualSourceFileName)
		return ERROR_NOT_ENOUGH_MEMORY;
	lstrcpyA(*ActualSourceFileName, actual);
	return NO_ERROR;
}

X95 DWORD WINAPI x95_SetupGetFileCompressionInfoW(PCWSTR SourceFileName, PWSTR* ActualSourceFileName, PDWORD SourceFileSize,
		PDWORD TargetFileSize, PUINT CompressionType)
{
	char actual[MAX_PATH], *s;
	DWORD e, n;
	if (!SourceFileName || !ActualSourceFileName || !SourceFileSize || !TargetFileSize || !CompressionType)
		return ERROR_INVALID_PARAMETER;
	s = w2a(SourceFileName);
	e = compression_info(s, actual, SourceFileSize, TargetFileSize, CompressionType);
	xfree(s);
	if (e)
		return e;
	n = MultiByteToWideChar(CP_ACP, 0, actual, -1, NULL, 0);
	*ActualSourceFileName = (PWSTR) LocalAlloc(LMEM_FIXED, n * sizeof(WCHAR));
	if (!*ActualSourceFileName)
		return ERROR_NOT_ENOUGH_MEMORY;
	MultiByteToWideChar(CP_ACP, 0, actual, -1, *ActualSourceFileName, n);
	return NO_ERROR;
}

/******************************** cabinets (CABINET.DLL's FDI) ********************************/

typedef HFDI (DIAMONDAPI *FDICreate_t)(PFNALLOC, PFNFREE, PFNOPEN, PFNREAD, PFNWRITE, PFNCLOSE, PFNSEEK, int, PERF);
typedef BOOL (DIAMONDAPI *FDICopy_t)(HFDI, char*, char*, int, PFNFDINOTIFY, PFNFDIDECRYPT, void*);
typedef BOOL (DIAMONDAPI *FDIDestroy_t)(HFDI);

static FNALLOC(fdi_alloc) { return xalloc(cb); }
static FNFREE(fdi_free) { xfree(pv); }
static FNOPEN(fdi_open)
{
	HANDLE h;
	DWORD acc = (oflag & 3) == 0 ? GENERIC_READ : (oflag & 3) == 1 ? GENERIC_WRITE : GENERIC_READ | GENERIC_WRITE;
	DWORD disp = (oflag & 0x0100) ? ((oflag & 0x0200) ? CREATE_ALWAYS : OPEN_ALWAYS) : OPEN_EXISTING;   /* _O_CREAT, _O_TRUNC */
	h = CreateFileA(pszFile, acc, FILE_SHARE_READ, NULL, disp, FILE_ATTRIBUTE_NORMAL, NULL);
	return h == INVALID_HANDLE_VALUE ? -1 : (INT_PTR) h;
}
static FNREAD(fdi_read) { DWORD n = 0; return ReadFile((HANDLE) hf, pv, cb, &n, NULL) ? n : (UINT) -1; }
static FNWRITE(fdi_write) { DWORD n = 0; return WriteFile((HANDLE) hf, pv, cb, &n, NULL) ? n : (UINT) -1; }
static FNCLOSE(fdi_close) { return CloseHandle((HANDLE) hf) ? 0 : -1; }
static FNSEEK(fdi_seek) { return SetFilePointer((HANDLE) hf, dist, NULL, seektype); }

typedef struct
{
	PSP_FILE_CALLBACK_A cb;         /* SetupIterateCabinet's handler, or NULL: extract one file */
	PVOID ctx;
	char cabpath[MAX_PATH];         /* the cabinet's full path */
	char want[MAX_PATH];            /* extracting one file: its name in the cabinet ("" = the first) */
	char target[MAX_PATH];          /* ... and where to */
	char current[MAX_PATH];         /* the file being extracted */
	BOOL done;
	DWORD err;
} cabjob;

static void set_file_info(INT_PTR hf, USHORT date, USHORT time)
{
	FILETIME lt, ft;
	if (DosDateTimeToFileTime(date, time, &lt) && LocalFileTimeToFileTime(&lt, &ft))
		SetFileTime((HANDLE) hf, &ft, NULL, &ft);
}

static FNFDINOTIFY(cab_notify)
{
	cabjob* j = (cabjob*) pfdin->pv;
	switch (fdint)
	{
	case fdintCABINET_INFO:
		if (j->cb)
		{
			CABINET_INFO_A ci;
			UINT r;
			ci.CabinetPath = pfdin->psz3;
			ci.CabinetFile = pfdin->psz1;
			ci.DiskName = pfdin->psz2;
			ci.SetId = pfdin->setID;
			ci.CabinetNumber = pfdin->iCabinet;
			r = j->cb(j->ctx, SPFILENOTIFY_CABINETINFO, (UINT_PTR) &ci, 0);
			if (r != NO_ERROR)
			{
				j->err = r;
				return -1;
			}
		}
		return 0;
	case fdintCOPY_FILE:
		if (j->cb)
		{
			FILE_IN_CABINET_INFO_A fi;
			UINT r;
			memset(&fi, 0, sizeof(fi));
			fi.NameInCabinet = pfdin->psz1;
			fi.FileSize = pfdin->cb;
			fi.DosDate = pfdin->date;
			fi.DosTime = pfdin->time;
			fi.DosAttribs = pfdin->attribs;
			r = j->cb(j->ctx, SPFILENOTIFY_FILEINCABINET, (UINT_PTR) &fi, (UINT_PTR) j->cabpath);
			if (r == FILEOP_SKIP)
				return 0;
			if (r != FILEOP_DOIT)
			{
				j->err = fi.Win32Error ? fi.Win32Error : ERROR_OPERATION_ABORTED;
				return -1;
			}
			lstrcpynA(j->current, fi.FullTargetName, sizeof(j->current));
		}
		else
		{
			if (j->done || (j->want[0] && lstrcmpiA(pfdin->psz1, j->want) &&
					lstrcmpiA(strrchr(pfdin->psz1, '\\') ? strrchr(pfdin->psz1, '\\') + 1 : pfdin->psz1, j->want)))
				return 0;
			lstrcpynA(j->current, j->target, sizeof(j->current));
		}
		{
			HANDLE h = CreateFileA(j->current, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if (h == INVALID_HANDLE_VALUE)
			{
				j->err = GetLastError();
				return -1;
			}
			return (INT_PTR) h;
		}
	case fdintCLOSE_FILE_INFO:
		set_file_info(pfdin->hf, pfdin->date, pfdin->time);
		CloseHandle((HANDLE) pfdin->hf);
		SetFileAttributesA(j->current, pfdin->attribs & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
				FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE));
		if (j->cb)
		{
			FILEPATHS_A fp;
			UINT r;
			fp.Target = j->current;
			fp.Source = j->cabpath;
			fp.Win32Error = NO_ERROR;
			fp.Flags = 0;
			r = j->cb(j->ctx, SPFILENOTIFY_FILEEXTRACTED, (UINT_PTR) &fp, 0);
			if (r != NO_ERROR)
			{
				j->err = r;
				return -1;
			}
		}
		else
			j->done = TRUE;
		return TRUE;
	case fdintNEXT_CABINET:
		if (j->cb)
		{
			CABINET_INFO_A ci;
			char newpath[MAX_PATH];
			UINT r;
			ci.CabinetPath = pfdin->psz3;
			ci.CabinetFile = pfdin->psz1;
			ci.DiskName = pfdin->psz2;
			ci.SetId = pfdin->setID;
			ci.CabinetNumber = pfdin->iCabinet;
			newpath[0] = 0;
			r = j->cb(j->ctx, SPFILENOTIFY_NEEDNEWCABINET, (UINT_PTR) &ci, (UINT_PTR) newpath);
			if (r != NO_ERROR)
			{
				j->err = r;
				return -1;
			}
			if (newpath[0])
			{
				lstrcpynA(pfdin->psz3, newpath, 256);
				if (pfdin->psz3[0] && pfdin->psz3[lstrlenA(pfdin->psz3) - 1] != '\\')
					lstrcatA(pfdin->psz3, "\\");
			}
		}
		return 0;
	default:
		return 0;
	}
}

static BOOL run_cabinet(const char* cab, cabjob* j)
{
	HMODULE m = LoadLibraryA("CABINET.DLL");
	FDICreate_t create;
	FDICopy_t copy;
	FDIDestroy_t destroy;
	HFDI h;
	ERF erf;
	char name[MAX_PATH], dir[MAX_PATH], *fp;
	BOOL ok;
	if (!m)
		return FALSE;
	create = (FDICreate_t) GetProcAddress(m, "FDICreate");
	copy = (FDICopy_t) GetProcAddress(m, "FDICopy");
	destroy = (FDIDestroy_t) GetProcAddress(m, "FDIDestroy");
	if (!create || !copy || !destroy)
	{
		FreeLibrary(m);
		SetLastError(ERROR_PROC_NOT_FOUND);
		return FALSE;
	}
	GetFullPathNameA(cab, sizeof(j->cabpath), j->cabpath, &fp);
	lstrcpyA(dir, j->cabpath);
	fp = strrchr(dir, '\\');
	lstrcpyA(name, fp ? fp + 1 : dir);
	if (fp)
		fp[1] = 0;
	else
		dir[0] = 0;
	h = create(fdi_alloc, fdi_free, fdi_open, fdi_read, fdi_write, fdi_close, fdi_seek, cpu80386, &erf);
	if (!h)
	{
		FreeLibrary(m);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	j->err = NO_ERROR;
	ok = copy(h, name, dir, 0, cab_notify, NULL, j);
	destroy(h);
	FreeLibrary(m);
	if (!ok)
		SetLastError(j->err ? j->err : ERROR_INVALID_DATA);
	return ok && !j->err;
}

X95 BOOL WINAPI x95_SetupIterateCabinetA(PCSTR CabinetFile, DWORD Reserved, PSP_FILE_CALLBACK_A MsgHandler, PVOID Context)
{
	cabjob* j;
	BOOL r;
	if (!CabinetFile || !MsgHandler)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (GetFileAttributesA(CabinetFile) == 0xFFFFFFFF)
		return FALSE;
	j = (cabjob*) xalloc(sizeof(cabjob));
	if (!j)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	j->cb = MsgHandler;
	j->ctx = Context;
	r = run_cabinet(CabinetFile, j);
	xfree(j);
	if (r)
		SetLastError(NO_ERROR);
	return r;
}

/* the W handler gets W structures: a bridge */
typedef struct { PSP_FILE_CALLBACK_W cb; PVOID ctx; } wbridge;

static UINT CALLBACK cab_bridge(PVOID c, UINT n, UINT_PTR p1, UINT_PTR p2)
{
	wbridge* b = (wbridge*) c;
	WCHAR a[MAX_PATH], d[MAX_PATH], e[MAX_PATH];
	switch (n)
	{
	case SPFILENOTIFY_CABINETINFO:
	case SPFILENOTIFY_NEEDNEWCABINET:
	{
		CABINET_INFO_A* ci = (CABINET_INFO_A*) p1;
		CABINET_INFO_W cw;
		WCHAR np[MAX_PATH];
		UINT r;
		MultiByteToWideChar(CP_ACP, 0, ci->CabinetPath ? ci->CabinetPath : "", -1, a, MAX_PATH);
		MultiByteToWideChar(CP_ACP, 0, ci->CabinetFile ? ci->CabinetFile : "", -1, d, MAX_PATH);
		MultiByteToWideChar(CP_ACP, 0, ci->DiskName ? ci->DiskName : "", -1, e, MAX_PATH);
		cw.CabinetPath = a;
		cw.CabinetFile = d;
		cw.DiskName = e;
		cw.SetId = ci->SetId;
		cw.CabinetNumber = ci->CabinetNumber;
		np[0] = 0;
		r = b->cb(b->ctx, n, (UINT_PTR) &cw, n == SPFILENOTIFY_NEEDNEWCABINET ? (UINT_PTR) np : 0);
		if (n == SPFILENOTIFY_NEEDNEWCABINET && p2)
			WideCharToMultiByte(CP_ACP, 0, np, -1, (char*) p2, MAX_PATH, NULL, NULL);
		return r;
	}
	case SPFILENOTIFY_FILEINCABINET:
	{
		FILE_IN_CABINET_INFO_A* fa = (FILE_IN_CABINET_INFO_A*) p1;
		FILE_IN_CABINET_INFO_W fw;
		UINT r;
		memset(&fw, 0, sizeof(fw));
		MultiByteToWideChar(CP_ACP, 0, fa->NameInCabinet, -1, a, MAX_PATH);
		MultiByteToWideChar(CP_ACP, 0, (char*) p2, -1, d, MAX_PATH);
		fw.NameInCabinet = a;
		fw.FileSize = fa->FileSize;
		fw.DosDate = fa->DosDate;
		fw.DosTime = fa->DosTime;
		fw.DosAttribs = fa->DosAttribs;
		r = b->cb(b->ctx, n, (UINT_PTR) &fw, (UINT_PTR) d);
		fa->Win32Error = fw.Win32Error;
		WideCharToMultiByte(CP_ACP, 0, fw.FullTargetName, -1, fa->FullTargetName, MAX_PATH, NULL, NULL);
		return r;
	}
	case SPFILENOTIFY_FILEEXTRACTED:
	{
		FILEPATHS_A* pa = (FILEPATHS_A*) p1;
		FILEPATHS_W pw;
		MultiByteToWideChar(CP_ACP, 0, pa->Target ? pa->Target : "", -1, a, MAX_PATH);
		MultiByteToWideChar(CP_ACP, 0, pa->Source ? pa->Source : "", -1, d, MAX_PATH);
		pw.Target = a;
		pw.Source = d;
		pw.Win32Error = pa->Win32Error;
		pw.Flags = pa->Flags;
		return b->cb(b->ctx, n, (UINT_PTR) &pw, 0);
	}
	}
	return NO_ERROR;
}

X95 BOOL WINAPI x95_SetupIterateCabinetW(PCWSTR CabinetFile, DWORD Reserved, PSP_FILE_CALLBACK_W MsgHandler, PVOID Context)
{
	wbridge b;
	char* c = w2a(CabinetFile);
	BOOL r;
	b.cb = MsgHandler;
	b.ctx = Context;
	r = x95_SetupIterateCabinetA(c, Reserved, MsgHandler ? cab_bridge : NULL, &b);
	xfree(c);
	return r;
}

/* expanding or copying one file; the compression type is found out when not given */
DWORD decompress_or_copy(const char* src, const char* dst, UINT* type)
{
	UINT t;
	DWORD ss, ds, e;
	char actual[MAX_PATH];
	if (type)
	{
		t = *type;
		lstrcpynA(actual, src, sizeof(actual));
	}
	else if ((e = compression_info(src, actual, &ss, &ds, &t)))
		return e;
	switch (t)
	{
	case FILE_COMPRESSION_NONE:
		return CopyFileA(actual, dst, FALSE) ? NO_ERROR : GetLastError();
	case FILE_COMPRESSION_WINLZA:
	{
		DWORD n, on;
		BYTE *in = read_all(actual, &n), *out;
		if (!in)
			return GetLastError();
		out = szdd_expand(in, n, &on);
		xfree(in);
		if (!out)
			return ERROR_INVALID_DATA;
		e = write_all(dst, out, on) ? NO_ERROR : GetLastError();
		xfree(out);
		return e;
	}
	case FILE_COMPRESSION_MSZIP:
	case FILE_COMPRESSION_NTCAB:
	{
		/* the file of the target's name, else the cabinet's first */
		cabjob* j = (cabjob*) xalloc(sizeof(cabjob));
		const char* base = strrchr(dst, '\\') ? strrchr(dst, '\\') + 1 : dst;
		if (!j)
			return ERROR_NOT_ENOUGH_MEMORY;
		lstrcpynA(j->target, dst, sizeof(j->target));
		lstrcpynA(j->want, base, sizeof(j->want));
		e = run_cabinet(actual, j) ? NO_ERROR : GetLastError();
		if (!e && !j->done)
		{
			/* no file of that name: the first one */
			j->want[0] = 0;
			e = run_cabinet(actual, j) ? NO_ERROR : GetLastError();
		}
		if (!e && !j->done)
			e = ERROR_FILE_NOT_FOUND;
		xfree(j);
		return e;
	}
	}
	return ERROR_INVALID_PARAMETER;
}

X95 DWORD WINAPI x95_SetupDecompressOrCopyFileA(PCSTR SourceFileName, PCSTR TargetFileName, PUINT CompressionType)
{
	if (!SourceFileName || !TargetFileName)
		return ERROR_INVALID_PARAMETER;
	return decompress_or_copy(SourceFileName, TargetFileName, CompressionType);
}

X95 DWORD WINAPI x95_SetupDecompressOrCopyFileW(PCWSTR SourceFileName, PCWSTR TargetFileName, PUINT CompressionType)
{
	char *s, *t;
	DWORD e;
	if (!SourceFileName || !TargetFileName)
		return ERROR_INVALID_PARAMETER;
	s = w2a(SourceFileName);
	t = w2a(TargetFileName);
	e = decompress_or_copy(s, t, CompressionType);
	xfree(s);
	xfree(t);
	return e;
}
