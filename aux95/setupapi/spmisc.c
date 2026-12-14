/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SETUPAPI.DLL for Windows 95: file logs (SetupInitializeFileLog & co.), SetupCopyOEMInf,
 *  SetupSetPlatformPathOverride and the internal helpers Windows 98 SE exports (pSetupGuidFromString,
 *  pSetupStringFromGuid, pSetupMakeSurePathExists, pSetupGetField, UnicodeToMultiByte, MultiByteToUnicode,
 *  SetupGetInfSections). What each does - file formats, error codes, argument checks - was measured on Windows 98
 *  SE's SETUPAPI 5.00.1671.1 (called with test arguments, its output files read; verify/k98dev.c logs it), not
 *  taken from its code.
 */
#include "spint.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

PVOID WINAPI x95_MyMalloc(DWORD Size);

/******************************** file logs ********************************/

/* A file log is an INI file: [section] target=source,checksum,,tag,"description" - the checksum in lower-case hex,
   the third field always empty and OtherInfo not written, as Windows 98 SE writes it. SetupQueryFileLog splits the
   value at commas outside double quotes (a blank outside them ends it) and returns the field numbered by the
   SetupFileLogInfo value as it stands (quotes kept): so DiskTagfile is the empty field, DiskDescription the tag and OtherInfo the quoted
   description, as on Windows 98 SE. The system log (SPFILELOG_SYSTEMLOG) is <Windows>\repair\setup.log. */

#define FILELOG_MAGIC 0x474C4639        /* "9FLG" */

typedef struct
{
	DWORD magic;
	DWORD flags;
	char path[MAX_PATH];
} filelog;

static filelog* to_log(HSPFILELOG h)
{
	filelog* l = (filelog*) h;
	if (!l || h == INVALID_HANDLE_VALUE || IsBadReadPtr(l, sizeof(*l)) || l->magic != FILELOG_MAGIC)
		return NULL;
	return l;
}

static HSPFILELOG init_log(const char* name, DWORD flags)
{
	filelog* l;
	HANDLE h;
	if (!name == !(flags & SPFILELOG_SYSTEMLOG))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	if (!(l = (filelog*) xalloc(sizeof(filelog))))
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return INVALID_HANDLE_VALUE;
	}
	if (name)
		lstrcpynA(l->path, name, sizeof(l->path));
	else
	{
		GetWindowsDirectoryA(l->path, sizeof(l->path));
		path_cat(l->path, "repair\\setup.log", sizeof(l->path));
	}
	/* the file is opened (made when missing, emptied with SPFILELOG_FORCENEW) and closed again; the error code of
	   that open stays (ERROR_ALREADY_EXISTS for an existing file), as on Windows 98 SE */
	h = CreateFileA(l->path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
			(flags & SPFILELOG_FORCENEW) ? CREATE_ALWAYS : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE)
	{
		xfree(l);
		return INVALID_HANDLE_VALUE;
	}
	CloseHandle(h);
	if (flags & SPFILELOG_FORCENEW)
		SetLastError(NO_ERROR);     /* emptied: no ERROR_ALREADY_EXISTS (Windows 98 SE) */
	l->magic = FILELOG_MAGIC;
	l->flags = flags;
	return (HSPFILELOG) l;
}

X95 HSPFILELOG WINAPI x95_SetupInitializeFileLogA(PCSTR LogFileName, DWORD Flags)
{
	return init_log(LogFileName, Flags);
}

X95 HSPFILELOG WINAPI x95_SetupInitializeFileLogW(PCWSTR LogFileName, DWORD Flags)
{
	char* a = w2a(LogFileName);
	HSPFILELOG h = init_log(a, Flags);
	xfree(a);
	return h;
}

X95 BOOL WINAPI x95_SetupTerminateFileLog(HSPFILELOG FileLogHandle)
{
	filelog* l = to_log(FileLogHandle);
	if (!l)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	l->magic = 0;
	xfree(l);
	SetLastError(NO_ERROR);
	return TRUE;
}

static BOOL log_file(HSPFILELOG h, const char* section, const char* source, const char* target, DWORD checksum,
		const char* tag, const char* desc)
{
	filelog* l = to_log(h);
	char* v;
	BOOL r;
	if (!l || !section || (l->flags & SPFILELOG_QUERYONLY))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!target)
	{
		/* passed on as it is: a NULL key removes the section */
		WritePrivateProfileStringA(section, NULL, NULL, l->path);
		SetLastError(NO_ERROR);
		return TRUE;
	}
	v = (char*) xalloc(lstrlenA(source ? source : "") + lstrlenA(tag ? tag : "") + lstrlenA(desc ? desc : "") + 32);
	if (!v)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	sprintf(v, "%s,%lx,,%s,\"%s\"", source ? source : "", (unsigned long) checksum, tag ? tag : "", desc ? desc : "");
	r = WritePrivateProfileStringA(section, target, v, l->path);
	xfree(v);
	if (r)
		SetLastError(NO_ERROR);
	return r;
}

X95 BOOL WINAPI x95_SetupLogFileA(HSPFILELOG FileLogHandle, PCSTR LogSectionName, PCSTR SourceFilename, PCSTR TargetFilename,
		DWORD Checksum, PCSTR DiskTagfile, PCSTR DiskDescription, PCSTR OtherInfo, DWORD Flags)
{
	return log_file(FileLogHandle, LogSectionName, SourceFilename, TargetFilename, Checksum, DiskTagfile, DiskDescription);
}

X95 BOOL WINAPI x95_SetupLogFileW(HSPFILELOG FileLogHandle, PCWSTR LogSectionName, PCWSTR SourceFilename, PCWSTR TargetFilename,
		DWORD Checksum, PCWSTR DiskTagfile, PCWSTR DiskDescription, PCWSTR OtherInfo, DWORD Flags)
{
	char *s = w2a(LogSectionName), *src = w2a(SourceFilename), *t = w2a(TargetFilename), *tag = w2a(DiskTagfile),
		*d = w2a(DiskDescription);
	BOOL r = log_file(FileLogHandle, s, src, t, Checksum, tag, d);
	xfree(s);
	xfree(src);
	xfree(t);
	xfree(tag);
	xfree(d);
	return r;
}

/* field n of a logged value: separated by commas outside double quotes, quotes kept; a blank outside quotes ends
   the value (the fields after it are empty), as Windows 98 SE reads it */
static void log_field(const char* v, int n, char* out, DWORD size)
{
	int i = 0, q = 0;
	DWORD o = 0;
	for ( ; *v ; v++)
	{
		if (*v == '"')
			q = !q;
		else if (!q && (*v == ' ' || *v == '\t'))
			break;
		else if (!q && *v == ',')
		{
			if (i++ == n)
				break;
			continue;
		}
		if (i == n && o + 1 < size)
			out[o++] = *v;
	}
	out[o] = 0;
}

static BOOL query_log(HSPFILELOG h, const char* section, const char* target, DWORD info, char* out, DWORD size)
{
	filelog* l = to_log(h);
	char v[1024];
	if (!l || !section || !target || info >= SetupFileLogMax)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	/* a missing entry: the default comes back */
	GetPrivateProfileStringA(section, target, "\x01", v, sizeof(v), l->path);
	if (v[0] == 1 && !v[1])
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	log_field(v, info, out, size);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupQueryFileLogA(HSPFILELOG FileLogHandle, PCSTR LogSectionName, PCSTR TargetFilename,
		SetupFileLogInfo DesiredInfo, PSTR DataOut, DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	char f[1024];
	if (!query_log(FileLogHandle, LogSectionName, TargetFilename, DesiredInfo, f, sizeof(f)))
		return FALSE;
	if (!DataOut)
	{
		/* only the size */
		if (RequiredSize)
			*RequiredSize = lstrlenA(f) + 1;
		SetLastError(NO_ERROR);
		return TRUE;
	}
	return out_a(f, DataOut, ReturnBufferSize, RequiredSize);
}

X95 BOOL WINAPI x95_SetupQueryFileLogW(HSPFILELOG FileLogHandle, PCWSTR LogSectionName, PCWSTR TargetFilename,
		SetupFileLogInfo DesiredInfo, PWSTR DataOut, DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	char f[1024], *s = w2a(LogSectionName), *t = w2a(TargetFilename);
	BOOL r = query_log(FileLogHandle, s, t, DesiredInfo, f, sizeof(f));
	xfree(s);
	xfree(t);
	if (!r)
		return FALSE;
	if (!DataOut)
	{
		if (RequiredSize)
			*RequiredSize = MultiByteToWideChar(CP_ACP, 0, f, -1, NULL, 0);
		SetLastError(NO_ERROR);
		return TRUE;
	}
	return out_w(f, DataOut, ReturnBufferSize, RequiredSize);
}

static BOOL remove_log_entry(HSPFILELOG h, const char* section, const char* target)
{
	filelog* l = to_log(h);
	/* Windows 98 SE: no log, no section or a query-only log fail without an error code */
	if (!l || !section || (l->flags & SPFILELOG_QUERYONLY))
		return FALSE;
	WritePrivateProfileStringA(section, target, NULL, l->path);
	return TRUE;                /* the error code as the profile function left it */
}

X95 BOOL WINAPI x95_SetupRemoveFileLogEntryA(HSPFILELOG FileLogHandle, PCSTR LogSectionName, PCSTR TargetFilename)
{
	return remove_log_entry(FileLogHandle, LogSectionName, TargetFilename);
}

X95 BOOL WINAPI x95_SetupRemoveFileLogEntryW(HSPFILELOG FileLogHandle, PCWSTR LogSectionName, PCWSTR TargetFilename)
{
	char *s = w2a(LogSectionName), *t = w2a(TargetFilename);
	BOOL r = remove_log_entry(FileLogHandle, s, t);
	xfree(s);
	xfree(t);
	return r;
}

/******************************** SetupCopyOEMInf ********************************/

/* the whole file, NULL when unreadable */
static BYTE* read_all(const char* path, DWORD* size)
{
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	BYTE* b;
	DWORD n;
	if (h == INVALID_HANDLE_VALUE)
		return NULL;
	*size = GetFileSize(h, NULL);
	b = (BYTE*) xalloc(*size + 1);
	if (b && (!ReadFile(h, b, *size, &n, NULL) || n != *size))
	{
		xfree(b);
		b = NULL;
	}
	CloseHandle(h);
	return b;
}

/* Windows 98 SE (measured): the INF goes to <Windows>\INF\oem<n>.inf - an oem*.inf with the same contents is
   used again, else the first free number; no media information is added, *DestinationInfFileNameComponent is left
   as it is. SP_COPY_NOOVERWRITE with an existing copy fails with ERROR_FILE_EXISTS (the name returned). Windows 98
   SE also writes a precompiled oem<n>.PNF next to it, which this DLL does not. */
static BOOL copy_oem_inf(const char* src, DWORD media, DWORD style, char* name)
{
	char dir[MAX_PATH], pat[MAX_PATH], cand[MAX_PATH];
	BYTE* data;
	DWORD size, n;
	WIN32_FIND_DATAA fd;
	HANDLE fh;
	BOOL found = FALSE;
	int i;
	if (!src || media > SPOST_URL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (GetFileAttributesA(src) == (DWORD) -1)
		return FALSE;               /* its error code: ERROR_FILE_NOT_FOUND, ... */
	if (!(data = read_all(src, &size)))
		return FALSE;
	GetWindowsDirectoryA(dir, sizeof(dir));
	path_cat(dir, "INF", sizeof(dir));
	lstrcpyA(pat, dir);
	path_cat(pat, "oem*.inf", sizeof(pat));
	fh = FindFirstFileA(pat, &fd);
	if (fh != INVALID_HANDLE_VALUE)
	{
		do
		{
			BYTE* other;
			lstrcpyA(cand, dir);
			path_cat(cand, fd.cFileName, sizeof(cand));
			if (fd.nFileSizeLow == size && (other = read_all(cand, &n)))
			{
				found = n == size && !memcmp(other, data, size);
				xfree(other);
			}
		} while (!found && FindNextFileA(fh, &fd));
		FindClose(fh);
	}
	xfree(data);
	if (found)
	{
		sprintf(name, "%s\\oem%d.inf", dir, atoi(fd.cFileName + 3));
		if (style & SP_COPY_NOOVERWRITE)
		{
			SetLastError(ERROR_FILE_EXISTS);
			return FALSE;
		}
		SetLastError(NO_ERROR);
		return TRUE;
	}
	for (i = 0 ; i < 10000 ; i++)
	{
		sprintf(name, "%s\\oem%d.inf", dir, i);
		if (GetFileAttributesA(name) == (DWORD) -1)
			break;
	}
	CreateDirectoryA(dir, NULL);
	if (!CopyFileA(src, name, TRUE))
		return FALSE;
	SetFileAttributesA(name, FILE_ATTRIBUTE_NORMAL);
	SetLastError(NO_ERROR);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupCopyOEMInfA(PCSTR SourceInfFileName, PCSTR OEMSourceMediaLocation, DWORD OEMSourceMediaType,
		DWORD CopyStyle, PSTR DestinationInfFileName, DWORD DestinationInfFileNameSize, PDWORD RequiredSize,
		PSTR* DestinationInfFileNameComponent)
{
	char name[MAX_PATH + 16];
	BOOL r = copy_oem_inf(SourceInfFileName, OEMSourceMediaType, CopyStyle, name);
	DWORD e = GetLastError();
	if (!r && e != ERROR_FILE_EXISTS)
		return FALSE;
	if (!DestinationInfFileName)
	{
		if (RequiredSize)
			*RequiredSize = lstrlenA(name) + 1;
		SetLastError(e);
		return r;
	}
	if (!out_a(name, DestinationInfFileName, DestinationInfFileNameSize, RequiredSize))
		return FALSE;
	SetLastError(e);
	return r;
}

X95 BOOL WINAPI x95_SetupCopyOEMInfW(PCWSTR SourceInfFileName, PCWSTR OEMSourceMediaLocation, DWORD OEMSourceMediaType,
		DWORD CopyStyle, PWSTR DestinationInfFileName, DWORD DestinationInfFileNameSize, PDWORD RequiredSize,
		PWSTR* DestinationInfFileNameComponent)
{
	char name[MAX_PATH + 16], *src = w2a(SourceInfFileName);
	BOOL r = copy_oem_inf(src, OEMSourceMediaType, CopyStyle, name);
	DWORD e = GetLastError();
	xfree(src);
	if (!r && e != ERROR_FILE_EXISTS)
		return FALSE;
	if (!DestinationInfFileName)
	{
		if (RequiredSize)
			*RequiredSize = MultiByteToWideChar(CP_ACP, 0, name, -1, NULL, 0);
		SetLastError(e);
		return r;
	}
	if (!out_w(name, DestinationInfFileName, DestinationInfFileNameSize, RequiredSize))
		return FALSE;
	SetLastError(e);
	return r;
}

/******************************** smaller ones ********************************/

/* Windows 9x has one platform: the override is accepted and changes nothing (Windows 98 SE: TRUE, error code
   untouched) */
X95 BOOL WINAPI x95_SetupSetPlatformPathOverrideA(PCSTR Override)
{
	return TRUE;
}

X95 BOOL WINAPI x95_SetupSetPlatformPathOverrideW(PCWSTR Override)
{
	return TRUE;
}

/* "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}", any case, braces required: NO_ERROR or RPC_S_INVALID_STRING_UUID */
X95 DWORD WINAPI x95_pSetupGuidFromString(PCSTR String, LPGUID Guid)
{
	static const int pos[16] = { 1, 3, 5, 7, 10, 12, 15, 17, 20, 22, 25, 27, 29, 31, 33, 35 };
	BYTE b[16];
	int i;
	if (lstrlenA(String) != 38 || String[0] != '{' || String[37] != '}' || String[9] != '-' || String[14] != '-' ||
			String[19] != '-' || String[24] != '-')
		return RPC_S_INVALID_STRING_UUID;
	for (i = 0 ; i < 16 ; i++)
	{
		int k, v = 0;
		for (k = 0 ; k < 2 ; k++)
		{
			char c = String[pos[i] + k];
			v <<= 4;
			if (c >= '0' && c <= '9')
				v |= c - '0';
			else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'f')
				v |= (c | 0x20) - 'a' + 10;
			else
				return RPC_S_INVALID_STRING_UUID;
		}
		b[i] = (BYTE) v;
	}
	Guid->Data1 = ((DWORD) b[0] << 24) | ((DWORD) b[1] << 16) | ((DWORD) b[2] << 8) | b[3];
	Guid->Data2 = (WORD) ((b[4] << 8) | b[5]);
	Guid->Data3 = (WORD) ((b[6] << 8) | b[7]);
	memcpy(Guid->Data4, b + 8, 8);
	return NO_ERROR;
}

/* upper case with braces; NO_ERROR or ERROR_INSUFFICIENT_BUFFER (fewer than 39 characters) */
X95 DWORD WINAPI x95_pSetupStringFromGuid(const GUID* Guid, PSTR String, DWORD StringSize)
{
	if (StringSize < 39)
		return ERROR_INSUFFICIENT_BUFFER;
	sprintf(String, "{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", (unsigned long) Guid->Data1, Guid->Data2,
			Guid->Data3, Guid->Data4[0], Guid->Data4[1], Guid->Data4[2], Guid->Data4[3], Guid->Data4[4],
			Guid->Data4[5], Guid->Data4[6], Guid->Data4[7]);
	return NO_ERROR;
}

/* the folders of a file's path (not the last component) made where missing: NO_ERROR or the error of the folder
   that could not be made; NULL sets ERROR_INVALID_PARAMETER and returns NO_ERROR (Windows 98 SE) */
X95 DWORD WINAPI x95_pSetupMakeSurePathExists(PCSTR FullFilespec)
{
	char p[MAX_PATH];
	char* s;
	int i, start = 0;
	if (!FullFilespec)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NO_ERROR;
	}
	lstrcpynA(p, FullFilespec, sizeof(p));
	if (!(s = strrchr(p, '\\')))
		return NO_ERROR;
	*s = 0;
	if (p[0] && p[1] == ':')
		start = 3;
	else if (p[0] == '\\' && p[1] == '\\')
	{
		/* \\server\share\ */
		int seps = 0;
		for (i = 2 ; p[i] && seps < 2 ; i++)
			if (p[i] == '\\')
				seps++;
		start = i;
	}
	if (start > lstrlenA(p))
		return NO_ERROR;
	{
		/* there already: NO_ERROR, error code cleared (Windows 98 SE) */
		DWORD a = GetFileAttributesA(p);
		if (a != (DWORD) -1 && (a & FILE_ATTRIBUTE_DIRECTORY))
		{
			SetLastError(NO_ERROR);
			return NO_ERROR;
		}
	}
	for (i = start ; ; i++)
	{
		if (p[i] == '\\' || !p[i])
		{
			char c = p[i];
			p[i] = 0;
			if (p[0] && !CreateDirectoryA(p, NULL))
			{
				DWORD e = GetLastError();
				if (e != ERROR_ALREADY_EXISTS)
					return e;
			}
			p[i] = c;
			if (!c)
				break;
		}
	}
	return NO_ERROR;
}

/* a field of an INF line, as the parsed text (field 0 the key); NULL past the end (ERROR_INVALID_PARAMETER) or for
   a bad context (ERROR_INVALID_HANDLE) */
X95 PCSTR WINAPI x95_pSetupGetField(PINFCONTEXT Context, DWORD FieldIndex)
{
	inf_line* l = ctx_line(Context);
	const char* s;
	if (!l)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return NULL;
	}
	if (!(s = line_field(l, FieldIndex)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	return s;
}

/* a converted copy in MyMalloc memory (MyFree frees it) */
X95 PSTR WINAPI x95_UnicodeToMultiByte(PCWSTR UnicodeString, UINT Codepage)
{
	int n;
	char* a;
	if (!UnicodeString)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	n = WideCharToMultiByte(Codepage, 0, UnicodeString, -1, NULL, 0, NULL, NULL);
	if (!(a = (char*) x95_MyMalloc(n + 1)))
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	WideCharToMultiByte(Codepage, 0, UnicodeString, -1, a, n, NULL, NULL);
	a[n] = 0;
	return a;
}

X95 PWSTR WINAPI x95_MultiByteToUnicode(PCSTR String, UINT Codepage)
{
	int n;
	WCHAR* w;
	if (!String)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	n = MultiByteToWideChar(Codepage, 0, String, -1, NULL, 0);
	if (!(w = (WCHAR*) x95_MyMalloc((n + 1) * sizeof(WCHAR))))
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	MultiByteToWideChar(Codepage, 0, String, -1, w, n);
	w[n] = 0;
	return w;
}

/* the section names of an INF (with the files appended to it), lower case, as a multi-string; sizes in
   characters. Windows 98 SE lists them in the order of its own string table, this DLL in file order. A buffer too
   small fails without an error code (Windows 98 SE). */
X95 BOOL WINAPI x95_SetupGetInfSections(HINF InfHandle, PSTR Buffer, UINT Size, UINT* SizeNeeded)
{
	inf_file* f = to_inf(InfHandle);
	DWORD n = 1;
	int i;
	char* p;
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	for (i = 0 ; i < f->n ; i++)
		n += lstrlenA(f->sec[i].name) + 1;
	if (SizeNeeded)
		*SizeNeeded = n;
	if (!Buffer)
		return TRUE;
	if (Size < n)
		return FALSE;
	for (i = 0, p = Buffer ; i < f->n ; i++)
	{
		lstrcpyA(p, f->sec[i].name);
		CharLowerA(p);
		p += lstrlenA(p) + 1;
	}
	*p = 0;
	return TRUE;
}
