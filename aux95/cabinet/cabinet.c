/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  CABINET.DLL for Windows 95 (the cabinet file API: FDI to extract, FCI to make cabinets; Windows 98 SE has it,
 *  Windows 95 only gets it with later Internet Explorer versions). fdi.c, fci.c and the codecs (mszip.c, lzx.c, lzxc.c,
 *  quantum.c, qtmc.c, lzmatch.c) do the work;
 *  here are the exports. FDI/FCI are cdecl as the cabinet SDK declares them. Version: what Windows 98 SE's
 *  CABINET.DLL (5.00.2147.1) reports, measured with verify/k98cab.c.
 *  Extract and DeleteExtractedFiles (the helpers ADVPACK's ExtractFiles uses) work on the SESSION structure of the
 *  public cabinet headers (as Wine's cabinet.h lays it out: FileSize, ERF, FileList, FileCount, Operation,
 *  Destination, CurrentFile, Reserved, FilterList), built here on this DLL's own FDI. What they do in detail is
 *  reasoned from that interface (verify/k98cab.c prints every SESSION field on 98 SE and 95 to settle it).
 */
#include "../aux95.h"
#include "k95fdi.h"

X95 HFDI __cdecl x95_FDICreate(PFNALLOC pfnalloc, PFNFREE pfnfree, PFNOPEN pfnopen, PFNREAD pfnread, PFNWRITE pfnwrite,
		PFNCLOSE pfnclose, PFNSEEK pfnseek, int cpuType, k95_ERF* perf)
{
	return k95_FDICreate(pfnalloc, pfnfree, pfnopen, pfnread, pfnwrite, pfnclose, pfnseek, cpuType, perf);
}

X95 BOOL __cdecl x95_FDIIsCabinet(HFDI hfdi, INT_PTR hf, k95_FDICABINETINFO* pfdici)
{
	return k95_FDIIsCabinet(hfdi, hf, pfdici);
}

X95 BOOL __cdecl x95_FDICopy(HFDI hfdi, char* pszCabinet, char* pszCabPath, int flags, PFNFDINOTIFY pfnfdin,
		PFNFDIDECRYPT pfnfdid, void* pvUser)
{
	return k95_FDICopy(hfdi, pszCabinet, pszCabPath, flags, pfnfdin, pfnfdid, pvUser);
}

X95 BOOL __cdecl x95_FDIDestroy(HFDI hfdi)
{
	return k95_FDIDestroy(hfdi);
}

X95 BOOL __cdecl x95_FDITruncateCabinet(HFDI hfdi, char* pszCabinetName, USHORT iFolderToDelete)
{
	return k95_FDITruncateCabinet(hfdi, pszCabinetName, iFolderToDelete);
}

X95 HFCI __cdecl x95_FCICreate(k95_ERF* perf, PFNFCIFILEPLACED pfnfcifp, PFNALLOC pfna, PFNFREE pfnf,
		PFNFCIOPEN pfnopen, PFNFCIREAD pfnread, PFNFCIREAD pfnwrite, PFNFCICLOSE pfnclose, PFNFCISEEK pfnseek,
		PFNFCIDELETE pfndelete, PFNFCIGETTEMPFILE pfnfcigtf, k95_CCAB* pccab, void* pv)
{
	return k95_FCICreate(perf, pfnfcifp, pfna, pfnf, pfnopen, pfnread, pfnwrite, pfnclose, pfnseek, pfndelete,
			pfnfcigtf, pccab, pv);
}

X95 BOOL __cdecl x95_FCIAddFile(HFCI hfci, char* pszSourceFile, char* pszFileName, BOOL fExecute,
		PFNFCIGETNEXTCABINET pfnfcignc, PFNFCISTATUS pfnfcis, PFNFCIGETOPENINFO pfnfcigoi, USHORT typeCompress)
{
	return k95_FCIAddFile(hfci, pszSourceFile, pszFileName, fExecute, pfnfcignc, pfnfcis, pfnfcigoi, typeCompress);
}

X95 BOOL __cdecl x95_FCIFlushCabinet(HFCI hfci, BOOL fGetNextCab, PFNFCIGETNEXTCABINET pfnfcignc, PFNFCISTATUS pfnfcis)
{
	return k95_FCIFlushCabinet(hfci, fGetNextCab, pfnfcignc, pfnfcis);
}

X95 BOOL __cdecl x95_FCIFlushFolder(HFCI hfci, PFNFCIGETNEXTCABINET pfnfcignc, PFNFCISTATUS pfnfcis)
{
	return k95_FCIFlushFolder(hfci, pfnfcignc, pfnfcis);
}

X95 BOOL __cdecl x95_FCIDestroy(HFCI hfci)
{
	return k95_FCIDestroy(hfci);
}

/* Windows 98 SE's: the version string, and DllGetVersion writes the version as two DWORDs (5.0, 2134.1) at
   offsets 12 and 16 of a 20-byte structure and nothing for other sizes */
X95 char* WINAPI x95_GetDllVersion(void)
{
	static char v[] = "5.00.2134.1";
	return v;
}

X95 HRESULT WINAPI x95_DllGetVersion(DWORD* p)
{
	if (p && !IsBadWritePtr(p, 20) && p[0] == 20)
	{
		p[3] = 0x00050000;
		p[4] = 0x08560001;
	}
	return S_OK;
}

/******************************** Extract, DeleteExtractedFiles ********************************/

typedef struct k95_FILELIST
{
	LPSTR FileName;
	struct k95_FILELIST* next;
	BOOL DoExtract;
} k95_FILELIST;

typedef struct
{
	INT FileSize;
	k95_ERF Error;
	k95_FILELIST* FileList;
	INT FileCount;
	INT Operation;
	CHAR Destination[MAX_PATH];
	CHAR CurrentFile[MAX_PATH];
	CHAR Reserved[MAX_PATH];
	k95_FILELIST* FilterList;
} k95_SESSION;

#define EXTRACT_FILLFILELIST 1
#define EXTRACT_EXTRACTFILES 2

static void* K95CDECL ex_alloc(ULONG cb) { return HeapAlloc(GetProcessHeap(), 0, cb); }
static void K95CDECL ex_free(void* p) { HeapFree(GetProcessHeap(), 0, p); }

static INT_PTR K95CDECL ex_open(char* name, int oflag, int pmode)
{
	DWORD access, create;
	HANDLE h;
	switch (oflag & 3)
	{
	case 0: access = GENERIC_READ; break;
	case 1: access = GENERIC_WRITE; break;
	default: access = GENERIC_READ | GENERIC_WRITE; break;
	}
	if (oflag & 0x100)          /* _O_CREAT */
		create = (oflag & 0x400) ? CREATE_NEW : (oflag & 0x200) ? CREATE_ALWAYS : OPEN_ALWAYS;
	else
		create = (oflag & 0x200) ? TRUNCATE_EXISTING : OPEN_EXISTING;
	h = CreateFileA(name, access, FILE_SHARE_READ, NULL, create, FILE_ATTRIBUTE_NORMAL, NULL);
	return h == INVALID_HANDLE_VALUE ? -1 : (INT_PTR) h;
}

static UINT K95CDECL ex_read(INT_PTR hf, void* pv, UINT cb)
{
	DWORD got;
	return ReadFile((HANDLE) hf, pv, cb, &got, NULL) ? got : (UINT) -1;
}

static UINT K95CDECL ex_write(INT_PTR hf, void* pv, UINT cb)
{
	DWORD put;
	return WriteFile((HANDLE) hf, pv, cb, &put, NULL) ? put : (UINT) -1;
}

static int K95CDECL ex_close(INT_PTR hf)
{
	return CloseHandle((HANDLE) hf) ? 0 : -1;
}

static long K95CDECL ex_seek(INT_PTR hf, long dist, int seektype)
{
	return (long) SetFilePointer((HANDLE) hf, dist, NULL, seektype);
}

static LPSTR ex_strdup(const char* s)
{
	LPSTR d = (LPSTR) HeapAlloc(GetProcessHeap(), 0, lstrlenA(s) + 1);
	if (d)
		lstrcpyA(d, s);
	return d;
}

static BOOL in_list(const k95_FILELIST* l, const char* name, BOOL need_doextract)
{
	for ( ; l ; l = l->next)
		if (l->FileName && !lstrcmpiA(l->FileName, name))
			return need_doextract ? l->DoExtract : TRUE;
	return FALSE;
}

/* every folder of path up to its last backslash */
static void make_dirs(char* path)
{
	char* p;
	for (p = path ; *p ; p = CharNextA(p))
	{
		if (*p != '\\' || p == path || p[-1] == ':')
			continue;
		*p = 0;
		CreateDirectoryA(path, NULL);
		*p = '\\';
	}
}

static INT_PTR K95CDECL ex_notify(int fdint, k95_FDINOTIFICATION* n)
{
	k95_SESSION* s = (k95_SESSION*) n->pv;
	switch (fdint)
	{
	case fdintCOPY_FILE:
	{
		char full[MAX_PATH];
		HANDLE h;
		if (lstrlenA(s->Destination) + lstrlenA(n->psz1) + 2 > MAX_PATH)
			return -1;
		lstrcpyA(full, s->Destination);
		if (full[0] && full[lstrlenA(full) - 1] != '\\')
			lstrcatA(full, "\\");
		lstrcatA(full, n->psz1);
		if (s->Operation & EXTRACT_FILLFILELIST)
		{
			/* appended, in the cabinet's order */
			k95_FILELIST* f = (k95_FILELIST*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*f));
			k95_FILELIST** tail = &s->FileList;
			if (!f || !(f->FileName = ex_strdup(n->psz1)))
			{
				if (f)
					HeapFree(GetProcessHeap(), 0, f);
				return -1;
			}
			f->DoExtract = TRUE;
			while (*tail)
				tail = &(*tail)->next;
			*tail = f;
			s->FileCount++;
			s->FileSize += n->cb;
		}
		if (!(s->Operation & EXTRACT_EXTRACTFILES))
			return 0;
		/* a filter list names the files to extract; without one, a file list given by the caller (not filled
		   by this call) does, through DoExtract */
		if (s->FilterList && !in_list(s->FilterList, n->psz1, FALSE))
			return 0;
		if (!s->FilterList && !(s->Operation & EXTRACT_FILLFILELIST) && s->FileList &&
				!in_list(s->FileList, n->psz1, TRUE))
			return 0;
		make_dirs(full);
		h = CreateFileA(full, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (h == INVALID_HANDLE_VALUE)
			return -1;
		lstrcpyA(s->CurrentFile, full);
		return (INT_PTR) h;
	}
	case fdintCLOSE_FILE_INFO:
	{
		FILETIME lt, ft;
		char full[MAX_PATH];
		if (DosDateTimeToFileTime(n->date, n->time, &lt) && LocalFileTimeToFileTime(&lt, &ft))
			SetFileTime((HANDLE) n->hf, &ft, NULL, &ft);
		CloseHandle((HANDLE) n->hf);
		lstrcpyA(full, s->CurrentFile);
		SetFileAttributesA(full, n->attribs & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
				FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE));
		return TRUE;
	}
	default:
		return 0;
	}
}

X95 HRESULT WINAPI x95_Extract(k95_SESSION* dest, LPCSTR szCabName)
{
	char path[MAX_PATH], name[MAX_PATH];
	const char* slash;
	HFDI h;
	BOOL ok;
	if (!dest || !szCabName || lstrlenA(szCabName) >= MAX_PATH)
		return E_INVALIDARG;
	slash = NULL;
	{
		const char* p;
		for (p = szCabName ; *p ; p = CharNextA(p))
			if (*p == '\\' || *p == '/' || *p == ':')
				slash = p;
	}
	if (slash)
	{
		int len = (int) (slash - szCabName) + 1;
		lstrcpynA(path, szCabName, len + 1);
		lstrcpyA(name, slash + 1);
	}
	else
	{
		path[0] = 0;
		lstrcpyA(name, szCabName);
	}
	if ((dest->Operation & EXTRACT_EXTRACTFILES) && GetFileAttributesA(dest->Destination) == (DWORD) -1)
	{
		char d[MAX_PATH + 1];
		lstrcpynA(d, dest->Destination, MAX_PATH);
		lstrcatA(d, "\\");
		make_dirs(d);
	}
	h = k95_FDICreate(ex_alloc, ex_free, ex_open, ex_read, ex_write, ex_close, ex_seek, -1, &dest->Error);
	if (!h)
		return E_OUTOFMEMORY;
	ok = k95_FDICopy(h, name, path, 0, ex_notify, NULL, dest);
	k95_FDIDestroy(h);
	if (ok)
		return S_OK;
	switch (dest->Error.erfOper)
	{
	case FDIERROR_CABINET_NOT_FOUND: return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
	case FDIERROR_ALLOC_FAIL: return E_OUTOFMEMORY;
	default: return E_FAIL;
	}
}

/* frees the file list Extract filled */
X95 HRESULT WINAPI x95_DeleteExtractedFiles(k95_SESSION* s)
{
	k95_FILELIST* f;
	if (!s)
		return E_INVALIDARG;
	f = s->FileList;
	while (f)
	{
		k95_FILELIST* next = f->next;
		if (f->FileName)
			HeapFree(GetProcessHeap(), 0, f->FileName);
		HeapFree(GetProcessHeap(), 0, f);
		f = next;
	}
	s->FileList = NULL;
	return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(h);
	return TRUE;
}
