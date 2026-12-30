/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SETUPAPI.DLL for Windows 95: installing - file queues (copy, delete, rename; committed with the documented
 *  notifications, in the order deletes, renames, copies), the default queue callback and its prompts, installing
 *  INF sections (CopyFiles, DelFiles, RenFiles, AddReg, DelReg, UpdateInis, RegisterDlls, UnregisterDlls),
 *  InstallHinfSection, SetupInstallFile, disk space lists, source lists, the setup log.
 *  A file in use is replaced at the next start through WININIT.INI's [rename] section, the Windows 9x way.
 */
#include "spint.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

HKEY WINAPI x95_SetupDiCreateDevRegKeyA(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD Scope, DWORD HwProfile, DWORD KeyType,
		HINF InfHandle, PCSTR InfSectionName);

/******************************** small exports ********************************/

/* Windows 98 SE answers 0 (measured on a real system); the same SETUPAPI under wine's NT-style security answers 1, so
   the answer follows the system's security functions, which Windows 9x does not have, not a setting of the machine */
X95 BOOL WINAPI x95_IsUserAdmin(void)
{
	return FALSE;
}

X95 BOOL WINAPI x95_DoesUserHavePrivilege(PCSTR PrivilegeName)
{
	return TRUE;
}

X95 PVOID WINAPI x95_MyMalloc(DWORD Size)
{
	return HeapAlloc(GetProcessHeap(), 0, Size);
}

X95 PVOID WINAPI x95_MyRealloc(PVOID Block, DWORD NewSize)
{
	return Block ? HeapReAlloc(GetProcessHeap(), 0, Block, NewSize) : HeapAlloc(GetProcessHeap(), 0, NewSize);
}

X95 VOID WINAPI x95_MyFree(PVOID Block)
{
	if (Block)
		HeapFree(GetProcessHeap(), 0, Block);
}

/******************************** file queues ********************************/

typedef struct
{
	UINT op;                        /* FILEOP_COPY, FILEOP_RENAME, FILEOP_DELETE */
	char* src_root;
	char* src_path;
	char* src_file;
	char* desc;
	char* tag;
	char* dst_dir;
	char* dst_file;
	DWORD style;
} qop;

typedef struct
{
	DWORD magic;
	int n, cap;
	qop* ops;
	DWORD flags;                    /* SPFILEQ_FILE_IN_USE once a file waits for the next start */
} fqueue;

#define QUEUE_MAGIC 0x51463935      /* "59FQ" */

static fqueue* to_queue(HSPFILEQ h)
{
	fqueue* q = (fqueue*) h;
	if (!q || h == INVALID_HANDLE_VALUE || IsBadReadPtr(q, sizeof(*q)) || q->magic != QUEUE_MAGIC)
		return NULL;
	return q;
}

X95 HSPFILEQ WINAPI x95_SetupOpenFileQueue(void)
{
	fqueue* q = (fqueue*) xalloc(sizeof(fqueue));
	if (!q)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return INVALID_HANDLE_VALUE;
	}
	q->magic = QUEUE_MAGIC;
	return (HSPFILEQ) q;
}

static void free_op(qop* o)
{
	xfree(o->src_root);
	xfree(o->src_path);
	xfree(o->src_file);
	xfree(o->desc);
	xfree(o->tag);
	xfree(o->dst_dir);
	xfree(o->dst_file);
}

X95 BOOL WINAPI x95_SetupCloseFileQueue(HSPFILEQ QueueHandle)
{
	fqueue* q = to_queue(QueueHandle);
	int i;
	if (!q)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	for (i = 0 ; i < q->n ; i++)
		free_op(&q->ops[i]);
	xfree(q->ops);
	q->magic = 0;
	xfree(q);
	SetLastError(NO_ERROR);         /* Windows 98 SE (measured) */
	return TRUE;
}

static BOOL queue_add(fqueue* q, UINT op, const char* root, const char* path, const char* file, const char* desc,
		const char* tag, const char* dst_dir, const char* dst_file, DWORD style)
{
	qop* o;
	if (q->n == q->cap)
	{
		int c = q->cap ? q->cap * 2 : 16;
		void* p = xrealloc(q->ops, c * sizeof(qop));
		if (!p)
		{
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return FALSE;
		}
		q->ops = (qop*) p;
		q->cap = c;
	}
	o = &q->ops[q->n++];
	memset(o, 0, sizeof(*o));
	o->op = op;
	o->src_root = xstrdup(root ? root : "");
	o->src_path = xstrdup(path ? path : "");
	o->src_file = xstrdup(file ? file : "");
	o->desc = xstrdup(desc ? desc : "");
	o->tag = xstrdup(tag ? tag : "");
	o->dst_dir = xstrdup(dst_dir ? dst_dir : "");
	o->dst_file = xstrdup(dst_file ? dst_file : (file ? file : ""));
	o->style = style;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupQueueCopyA(HSPFILEQ QueueHandle, PCSTR SourceRootPath, PCSTR SourcePath, PCSTR SourceFilename,
		PCSTR SourceDescription, PCSTR SourceTagfile, PCSTR TargetDirectory, PCSTR TargetFilename, DWORD CopyStyle)
{
	fqueue* q = to_queue(QueueHandle);
	if (!q)
	{
		SetLastError(QueueHandle ? ERROR_INVALID_HANDLE : ERROR_NOT_ENOUGH_MEMORY);    /* NULL: as Windows 98 SE */
		return FALSE;
	}
	if (!SourceRootPath || !SourceFilename || !TargetDirectory)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return queue_add(q, FILEOP_COPY, SourceRootPath, SourcePath, SourceFilename, SourceDescription, SourceTagfile,
			TargetDirectory, TargetFilename, CopyStyle);
}

/* the INF's own folder, the default source root */
static void inf_dir(inf_file* f, char* out)
{
	dirid_path(f, DIRID_SRCPATH, out, MAX_PATH);
}

/* queue one copy described by an INF: source subfolder and disk from [SourceDisksFiles]/[SourceDisksNames] */
static BOOL queue_inf_copy(fqueue* q, inf_file* layout, const char* root, const char* src, const char* dst_dir,
		const char* dst, DWORD style)
{
	char sub[MAX_PATH] = "", desc[MAX_PATH] = "", tag[MAX_PATH] = "", path[MAX_PATH] = "", rootbuf[MAX_PATH];
	UINT id = 0;
	if (source_location(layout, src, &id, sub, sizeof(sub)))
	{
		source_info(layout, id, SRCINFO_DESCRIPTION, desc, sizeof(desc));
		source_info(layout, id, SRCINFO_TAGFILE, tag, sizeof(tag));
		source_info(layout, id, SRCINFO_PATH, path, sizeof(path));
		path_cat(path, sub, sizeof(path));
	}
	if (!root)
	{
		inf_dir(layout, rootbuf);
		root = rootbuf;
	}
	return queue_add(q, FILEOP_COPY, root, path, src, desc, tag, dst_dir, dst, style);
}

X95 BOOL WINAPI x95_SetupQueueDefaultCopyA(HSPFILEQ QueueHandle, HINF InfHandle, PCSTR SourceRootPath, PCSTR SourceFilename,
		PCSTR TargetFilename, DWORD CopyStyle)
{
	fqueue* q = to_queue(QueueHandle);
	inf_file* f = to_inf(InfHandle);
	char dir[MAX_PATH];
	if (!q || !f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!SourceFilename)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	target_dir(f, NULL, dir, sizeof(dir));
	return queue_inf_copy(q, f, SourceRootPath, SourceFilename, dir, TargetFilename ? TargetFilename : SourceFilename, CopyStyle);
}

/* COPYFLG_ of a copy line -> SP_COPY_; without COPYFLG_NOVERSIONCHECK a newer target is kept */
static DWORD copy_flags(const char* s, DWORD style)
{
	DWORD f = s ? strtoul(s, NULL, 0) : 0;
	if (f & COPYFLG_WARN_IF_SKIP) style |= SP_COPY_WARNIFSKIP;
	if (f & COPYFLG_NOSKIP) style |= SP_COPY_NOSKIP;
	if (!(f & COPYFLG_NOVERSIONCHECK)) style |= SP_COPY_NEWER;
	if (f & COPYFLG_FORCE_FILE_IN_USE) style |= SP_COPY_FORCE_IN_USE;
	if (f & COPYFLG_NO_OVERWRITE) style |= SP_COPY_NOOVERWRITE;
	if (f & COPYFLG_NO_VERSION_DIALOG) style |= SP_COPY_FORCE_NEWER;
	if (f & COPYFLG_REPLACEONLY) style |= SP_COPY_REPLACEONLY;
	if (f & COPYFLG_NODECOMP) style |= SP_COPY_NODECOMP;
	return style;
}

static BOOL queue_copy_section(fqueue* q, const char* root, inf_file* f, inf_file* layout, const char* section, DWORD style)
{
	inf_section* s = find_section(f, section);
	char dir[MAX_PATH];
	int i;
	if (!s)
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	target_dir(f, section, dir, sizeof(dir));
	for (i = 0 ; i < s->n ; i++)
	{
		inf_line* l = &s->lines[i];
		const char* dst = l->nfields ? l->fields[0] : l->key;
		const char* src = l->nfields > 1 && l->fields[1][0] ? l->fields[1] : dst;
		if (!dst || !*dst)
			continue;
		if (!queue_inf_copy(q, layout, root, src, dir, dst, copy_flags(l->nfields > 3 ? l->fields[3] : NULL, style)))
			return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupQueueCopySectionA(HSPFILEQ QueueHandle, PCSTR SourceRootPath, HINF InfHandle, HINF ListInfHandle,
		PCSTR Section, DWORD CopyStyle)
{
	fqueue* q = to_queue(QueueHandle);
	inf_file* f = to_inf(InfHandle);
	inf_file* l = ListInfHandle ? to_inf(ListInfHandle) : f;
	/* Windows 98 SE (measured): a missing section first, then a NULL queue (ERROR_NOT_ENOUGH_MEMORY, as for
	   SetupQueueCopy); a NULL INF has no such section */
	if (f && Section && !find_section(f, Section))
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	if (!QueueHandle)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	if (q && !InfHandle)
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	if (!q || !f || !l)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!Section)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return queue_copy_section(q, SourceRootPath, l, f, Section, CopyStyle);
}

X95 BOOL WINAPI x95_SetupQueueDeleteA(HSPFILEQ QueueHandle, PCSTR PathPart1, PCSTR PathPart2)
{
	fqueue* q = to_queue(QueueHandle);
	if (!q)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!PathPart1)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return queue_add(q, FILEOP_DELETE, NULL, NULL, NULL, NULL, NULL, PathPart1, PathPart2 ? PathPart2 : "", 0);
}

static BOOL queue_list_section(fqueue* q, inf_file* f, const char* section, UINT op)
{
	inf_section* s = find_section(f, section);
	char dir[MAX_PATH];
	int i;
	if (!s)
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	target_dir(f, section, dir, sizeof(dir));
	for (i = 0 ; i < s->n ; i++)
	{
		inf_line* l = &s->lines[i];
		const char* a = l->nfields ? l->fields[0] : l->key;
		if (!a || !*a)
			continue;
		if (op == FILEOP_DELETE)
		{
			if (!queue_add(q, FILEOP_DELETE, NULL, NULL, NULL, NULL, NULL, dir, a, 0))
				return FALSE;
		}
		else if (l->nfields > 1)
		{
			/* "new name, old name" */
			if (!queue_add(q, FILEOP_RENAME, dir, NULL, l->fields[1], NULL, NULL, dir, a, 0))
				return FALSE;
		}
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupQueueDeleteSectionA(HSPFILEQ QueueHandle, HINF InfHandle, HINF ListInfHandle, PCSTR Section)
{
	fqueue* q = to_queue(QueueHandle);
	inf_file* f = to_inf(ListInfHandle ? ListInfHandle : InfHandle);
	if (!q || !f || !to_inf(InfHandle))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	return queue_list_section(q, f, Section, FILEOP_DELETE);
}

X95 BOOL WINAPI x95_SetupQueueRenameA(HSPFILEQ QueueHandle, PCSTR SourcePath, PCSTR SourceFilename, PCSTR TargetPath,
		PCSTR TargetFilename)
{
	fqueue* q = to_queue(QueueHandle);
	if (!q)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!SourcePath || !TargetFilename)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return queue_add(q, FILEOP_RENAME, SourcePath, NULL, SourceFilename ? SourceFilename : "", NULL, NULL,
			TargetPath ? TargetPath : SourcePath, TargetFilename, 0);
}

X95 BOOL WINAPI x95_SetupQueueRenameSectionA(HSPFILEQ QueueHandle, HINF InfHandle, HINF ListInfHandle, PCSTR Section)
{
	fqueue* q = to_queue(QueueHandle);
	inf_file* f = to_inf(ListInfHandle ? ListInfHandle : InfHandle);
	if (!q || !f || !to_inf(InfHandle))
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	return queue_list_section(q, f, Section, FILEOP_RENAME);
}

/* paths of an operation */
static void op_source(qop* o, char* out)
{
	lstrcpynA(out, o->src_root, MAX_PATH);
	path_cat(out, o->src_path, MAX_PATH);
	path_cat(out, o->src_file, MAX_PATH);
}

static void op_target(qop* o, char* out)
{
	lstrcpynA(out, o->dst_dir, MAX_PATH);
	path_cat(out, o->dst_file, MAX_PATH);
}

/* the next start replaces or deletes a file in use: WININIT.INI [rename] "target=source" (short names), NUL=file
   deletes */
static BOOL delay_op(const char* target, const char* source)
{
	char ini[MAX_PATH], st[MAX_PATH], ss[MAX_PATH];
	GetWindowsDirectoryA(ini, sizeof(ini));
	path_cat(ini, "WININIT.INI", sizeof(ini));
	if (target)
	{
		if (!GetShortPathNameA(target, st, sizeof(st)))
		{
			/* a target that does not exist yet: its folder's short name and the file name */
			char dir[MAX_PATH], *p;
			lstrcpynA(dir, target, sizeof(dir));
			p = strrchr(dir, '\\');
			if (!p)
				return FALSE;
			*p = 0;
			if (!GetShortPathNameA(dir, st, sizeof(st)))
				return FALSE;
			path_cat(st, p + 1, sizeof(st));
		}
	}
	else
		lstrcpyA(st, "NUL");
	if (!GetShortPathNameA(source, ss, sizeof(ss)))
		return FALSE;
	/* WritePrivateProfileString would replace a second NUL= line: lines are appended to the section */
	{
		char buf[32768];
		DWORD n = GetPrivateProfileSectionA("rename", buf, sizeof(buf) - MAX_PATH * 2 - 4, ini);
		sprintf(buf + n, "%s=%s", st, ss);
		n += lstrlenA(buf + n) + 1;
		buf[n] = 0;
		return WritePrivateProfileSectionA("rename", buf, ini);
	}
}

/* file versions (VERSION.DLL, loaded when needed) */
typedef DWORD (WINAPI *GetFileVersionInfoSizeA_t)(LPCSTR, LPDWORD);
typedef BOOL (WINAPI *GetFileVersionInfoA_t)(LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *VerQueryValueA_t)(LPCVOID, LPCSTR, LPVOID*, PUINT);

static BOOL file_version(const char* path, DWORDLONG* v)
{
	HMODULE m = LoadLibraryA("VERSION.DLL");
	GetFileVersionInfoSizeA_t gs;
	GetFileVersionInfoA_t gi;
	VerQueryValueA_t vq;
	DWORD h, n;
	BYTE* d;
	VS_FIXEDFILEINFO* fi;
	UINT l;
	BOOL ok = FALSE;
	if (!m)
		return FALSE;
	gs = (GetFileVersionInfoSizeA_t) GetProcAddress(m, "GetFileVersionInfoSizeA");
	gi = (GetFileVersionInfoA_t) GetProcAddress(m, "GetFileVersionInfoA");
	vq = (VerQueryValueA_t) GetProcAddress(m, "VerQueryValueA");
	if (gs && gi && vq && (n = gs(path, &h)) && (d = (BYTE*) xalloc(n)))
	{
		if (gi(path, 0, n, d) && vq(d, "\\", (LPVOID*) &fi, &l) && l >= sizeof(*fi))
		{
			*v = ((DWORDLONG) fi->dwFileVersionMS << 32) | fi->dwFileVersionLS;
			ok = TRUE;
		}
		xfree(d);
	}
	FreeLibrary(m);
	return ok;
}

#define COPY_SKIPPED 0xFFFFFFFF

/* one copy: the style's rules, expanding into a temporary file in the target folder, then into place - or, with
   the target in use, at the next start */
static DWORD copy_one(const char* src, const char* dst, DWORD style, BOOL* in_use)
{
	char tmp[MAX_PATH], dir[MAX_PATH], *p;
	DWORD attr = GetFileAttributesA(dst), e;
	UINT type;
	BOOL exists = attr != 0xFFFFFFFF;
	*in_use = FALSE;
	if ((style & SP_COPY_REPLACEONLY) && !exists)
		return COPY_SKIPPED;
	if ((style & (SP_COPY_NOOVERWRITE | SP_COPY_FORCE_NOOVERWRITE)) && exists)
		return COPY_SKIPPED;
	if (exists && (style & (SP_COPY_NEWER | SP_COPY_FORCE_NEWER | SP_COPY_NEWER_ONLY)))
	{
		DWORDLONG vs, vd;
		char actual[MAX_PATH];
		DWORD ss, ds;
		/* versions of an expanded source are only known after expanding: compared for plain files */
		if (!compression_info(src, actual, &ss, &ds, &type) && type == FILE_COMPRESSION_NONE &&
				file_version(actual, &vs) && file_version(dst, &vd))
		{
			if (vd > vs || ((style & SP_COPY_NEWER_ONLY) && vd == vs))
				return COPY_SKIPPED;
		}
	}
	lstrcpynA(dir, dst, sizeof(dir));
	if ((p = strrchr(dir, '\\')))
		*p = 0;
	CreateDirectoryA(dir, NULL);
	if (!GetTempFileNameA(dir, "SET", 0, tmp))
		return GetLastError();
	if (style & SP_COPY_NODECOMP)
	{
		type = FILE_COMPRESSION_NONE;
		e = decompress_or_copy(src, tmp, &type);
	}
	else
		e = decompress_or_copy(src, tmp, NULL);
	if (e)
	{
		DeleteFileA(tmp);
		return e;
	}
	if (exists)
	{
		SetFileAttributesA(dst, FILE_ATTRIBUTE_NORMAL);
		if (!DeleteFileA(dst))
		{
			e = GetLastError();
			if (e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED || e == ERROR_LOCK_VIOLATION)
			{
				if (!delay_op(dst, tmp))
				{
					DeleteFileA(tmp);
					return e;
				}
				*in_use = TRUE;
				return NO_ERROR;
			}
			DeleteFileA(tmp);
			return e;
		}
	}
	if (!MoveFileA(tmp, dst))
	{
		e = GetLastError();
		DeleteFileA(tmp);
		return e;
	}
	return NO_ERROR;
}

/* Windows 98 SE handles copies by source media (measured): a medium is a description, tag file and source root;
   the media come in the order of their first copy, each with its copies in queue order. Committing and scanning
   go through the copies in that order. Fills idx with the op indexes of kind op, returns their number. */
static BOOL same_media(qop* a, qop* b)
{
	return !lstrcmpiA(a->desc, b->desc) && !lstrcmpiA(a->tag, b->tag) && !lstrcmpiA(a->src_root, b->src_root);
}

static int op_order(fqueue* q, UINT op, int* idx)
{
	int i, j, n = 0;
	char* done = (char*) xalloc(q->n + 1);
	if (!done)
		return 0;
	for (i = 0 ; i < q->n ; i++)
	{
		if (q->ops[i].op != op || done[i])
			continue;
		for (j = i ; j < q->n ; j++)
			if (q->ops[j].op == op && !done[j] && (op != FILEOP_COPY || same_media(&q->ops[i], &q->ops[j])))
			{
				done[j] = 1;
				idx[n++] = j;
			}
	}
	xfree(done);
	return n;
}

static UINT notify(PSP_FILE_CALLBACK_A cb, PVOID ctx, UINT n, UINT_PTR p1, UINT_PTR p2)
{
	/* no callback (Windows 98 SE would call NULL and crash): every step goes ahead; NEEDMEDIA too - a medium is now
	   asked for before each first copy, and a missing file still ends in COPYERROR (answered 0: abort) */
	return cb ? cb(ctx, n, p1, p2) : (n == SPFILENOTIFY_STARTCOPY || n == SPFILENOTIFY_STARTDELETE ||
			n == SPFILENOTIFY_STARTRENAME || n == SPFILENOTIFY_STARTQUEUE || n == SPFILENOTIFY_STARTSUBQUEUE ?
			TRUE : n == SPFILENOTIFY_NEEDMEDIA ? FILEOP_DOIT : 0);
}

/* ---- files in a cabinet: the tag file of a medium may be one ----
 * Windows 98 SE (verify/k98icab.c): of a medium whose tag file is a cabinet, first the files that lie loose in the source
 * folder are copied, then the cabinet's files in the cabinet's order, then the missing ones fail (COPYERROR). For a file
 * from the cabinet the source named to the callback is the cabinet, FILEPATHS.Flags has 0x40. */
#define FP_IN_CABINET 0x40
X95 BOOL WINAPI x95_SetupIterateCabinetA(PCSTR CabinetFile, DWORD Reserved, PSP_FILE_CALLBACK_A MsgHandler, PVOID Context);

typedef struct
{
	fqueue* q;
	int* idx;
	char* done;                     /* by operation (index in q->ops) */
	int from, count;                /* the positions to look at */
	qop* medium;
	PSP_FILE_CALLBACK_A cb;
	PVOID ctx;
	char cab[MAX_PATH];
	char temp[MAX_PATH];            /* the file just extracted */
	char name[MAX_PATH];            /* its name in the cabinet */
	DWORD error;                    /* not 0: the callback aborted */
} cabcopy;

/* the cabinet of a medium: its tag file in the source folder (98 SE does not look in the source root for it) */
static BOOL medium_cabinet(qop* o, char* cab)
{
	char tag[MAX_PATH];
	DWORD got = 0, sig = 0;
	HANDLE h;
	if (!o->tag[0])
		return FALSE;
	lstrcpynA(tag, o->tag, sizeof(tag));
	CharLowerA(tag);
	lstrcpynA(cab, o->src_root, MAX_PATH);
	path_cat(cab, o->src_path, MAX_PATH);
	path_cat(cab, tag, MAX_PATH);
	h = CreateFileA(cab, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return FALSE;
	ReadFile(h, &sig, 4, &got, NULL);
	CloseHandle(h);
	return got == 4 && sig == 0x4643534D;       /* MSCF */
}

static BOOL is_loose(qop* o)
{
	char src[MAX_PATH], actual[MAX_PATH];
	DWORD ss, ds;
	UINT t;
	op_source(o, src);
	return !compression_info(src, actual, &ss, &ds, &t);
}

/* one queued copy of the file just extracted; FALSE: the callback aborted (c->error) */
static BOOL copy_from_cabinet(cabcopy* c, qop* o)
{
	char dst[MAX_PATH];
	FILEPATHS_A fp;
	DWORD style = o->style, e;
	UINT r;
	op_target(o, dst);
	fp.Target = dst;
	fp.Source = c->cab;
	fp.Win32Error = NO_ERROR;
	fp.Flags = FP_IN_CABINET;
	r = notify(c->cb, c->ctx, SPFILENOTIFY_STARTCOPY, (UINT_PTR) &fp, FILEOP_COPY);
	if (r == FILEOP_ABORT)
	{
		c->error = ERROR_OPERATION_ABORTED;
		return FALSE;
	}
	if (r == FILEOP_SKIP)
		return TRUE;
	if ((style & SP_COPY_NOOVERWRITE) && GetFileAttributesA(dst) != 0xFFFFFFFF)
	{
		if (!notify(c->cb, c->ctx, SPFILENOTIFY_TARGETEXISTS, (UINT_PTR) &fp, 0))
		{
			notify(c->cb, c->ctx, SPFILENOTIFY_ENDCOPY, (UINT_PTR) &fp, 0);
			return TRUE;
		}
		style &= ~SP_COPY_NOOVERWRITE;
	}
	for (;;)
	{
		BOOL in_use = FALSE;
		char newpath[MAX_PATH];
		e = copy_one(c->temp, dst, style | SP_COPY_NODECOMP, &in_use);      /* it is out of its container */
		if (e == COPY_SKIPPED)
			e = NO_ERROR;
		if (in_use)
		{
			c->q->flags |= SPFILEQ_FILE_IN_USE;
			notify(c->cb, c->ctx, SPFILENOTIFY_FILEOPDELAYED, (UINT_PTR) &fp, 0);
		}
		if (!e)
			break;
		newpath[0] = 0;
		fp.Win32Error = e;
		r = notify(c->cb, c->ctx, SPFILENOTIFY_COPYERROR, (UINT_PTR) &fp, (UINT_PTR) newpath);
		if (r == FILEOP_ABORT)
		{
			c->error = e;
			return FALSE;
		}
		fp.Win32Error = NO_ERROR;
		if (r == FILEOP_SKIP)
			break;
	}
	notify(c->cb, c->ctx, SPFILENOTIFY_ENDCOPY, (UINT_PTR) &fp, 0);
	return TRUE;
}

static BOOL wanted_from_cabinet(cabcopy* c, int k, const char* name)
{
	qop* o = &c->q->ops[c->idx[k]];
	return !c->done[c->idx[k]] && same_media(c->medium, o) && !lstrcmpiA(c->medium->src_path, o->src_path) &&
			!lstrcmpiA(o->src_file, name);
}

static UINT CALLBACK cabinet_step(PVOID ctx, UINT n, UINT_PTR p1, UINT_PTR p2)
{
	cabcopy* c = (cabcopy*) ctx;
	int k;
	if (n == SPFILENOTIFY_FILEINCABINET)
	{
		FILE_IN_CABINET_INFO_A* f = (FILE_IN_CABINET_INFO_A*) p1;
		if (c->error)
			return FILEOP_ABORT;
		for (k = c->from ; k < c->count ; k++)
			if (wanted_from_cabinet(c, k, f->NameInCabinet))
				break;
		if (k == c->count)
			return FILEOP_SKIP;
		lstrcpynA(c->name, f->NameInCabinet, sizeof(c->name));
		SetFileAttributesA(c->temp, FILE_ATTRIBUTE_NORMAL);     /* the file before may have been read-only */
		lstrcpynA(f->FullTargetName, c->temp, sizeof(f->FullTargetName));
		return FILEOP_DOIT;
	}
	if (n == SPFILENOTIFY_FILEEXTRACTED)
	{
		FILEPATHS_A* f = (FILEPATHS_A*) p1;
		if (f->Win32Error)
			return NO_ERROR;                /* these copies stay in the queue and fail as missing */
		SetFileAttributesA(c->temp, FILE_ATTRIBUTE_ARCHIVE);    /* 98 SE does not take over the cabinet's attributes */
		for (k = c->from ; k < c->count ; k++)
			if (wanted_from_cabinet(c, k, c->name))
			{
				c->done[c->idx[k]] = 1;
				if (!copy_from_cabinet(c, &c->q->ops[c->idx[k]]))
					return c->error;
			}
		return NO_ERROR;
	}
	return n == SPFILENOTIFY_NEEDNEWCABINET ? NO_ERROR : 0;
}

/* the copies from position k on that the medium's cabinet has; returns 0 or the error of an abort; *failed: why the
 * cabinet could not be read to its end, or 0 */
static DWORD copy_cabinet(fqueue* q, int* idx, char* done, int k, int count, const char* cab, PSP_FILE_CALLBACK_A cb,
		PVOID ctx, DWORD* failed)
{
	char dir[MAX_PATH];
	DWORD e;
	cabcopy* c = (cabcopy*) xalloc(sizeof(*c));
	*failed = NO_ERROR;
	if (!c)
		return ERROR_NOT_ENOUGH_MEMORY;
	c->q = q;
	c->idx = idx;
	c->done = done;
	c->from = k;
	c->count = count;
	c->medium = &q->ops[idx[k]];
	c->cb = cb;
	c->ctx = ctx;
	c->error = 0;
	lstrcpynA(c->cab, cab, sizeof(c->cab));
	if (GetTempPathA(sizeof(dir), dir) && GetTempFileNameA(dir, "SPC", 0, c->temp))
	{
		if (!x95_SetupIterateCabinetA(cab, 0, cabinet_step, c) && !c->error)
			*failed = GetLastError();
		SetFileAttributesA(c->temp, FILE_ATTRIBUTE_NORMAL);
		DeleteFileA(c->temp);
	}
	else
		*failed = GetLastError();
	e = c->error;
	xfree(c);
	return e;
}

/* the sub-queue of one operation kind; FALSE when the callback aborts */
static BOOL commit_ops(fqueue* q, UINT op, PSP_FILE_CALLBACK_A cb, PVOID ctx)
{
	/* idx: the operations in their order; done: operations a cabinet has dealt with (in the same block) */
	int i, k, count, *idx = (int*) xalloc((q->n + 1) * (2 * sizeof(int) + 1));
	int* later = idx ? idx + q->n + 1 : NULL;
	char* done = idx ? (char*) (later + q->n + 1) : NULL;
	char cab[MAX_PATH];
	BOOL in_cab = FALSE;                /* the medium has a cabinet (cab) nobody has looked into yet */
	qop* media = NULL;                  /* the medium whose NEEDMEDIA was answered with "there" */
	if (idx)
		memset(done, 0, q->n + 1);
	if (!idx)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	count = op_order(q, op, idx);
	if (!count)
	{
		xfree(idx);
		return TRUE;
	}
	if (!notify(cb, ctx, SPFILENOTIFY_STARTSUBQUEUE, op, count))
	{
		xfree(idx);
		SetLastError(ERROR_OPERATION_ABORTED);
		return FALSE;
	}
	for (k = 0 ; k < count ; k++)
	{
		qop* o = &q->ops[idx[k]];
		char src[MAX_PATH], dst[MAX_PATH], actual[MAX_PATH];
		FILEPATHS_A fp;
		UINT r, start = op == FILEOP_COPY ? SPFILENOTIFY_STARTCOPY : op == FILEOP_DELETE ? SPFILENOTIFY_STARTDELETE :
				SPFILENOTIFY_STARTRENAME;
		UINT end = start + 1, err_n = start + 2;
		DWORD e, style = o->style, ss, ds;
		UINT t;
		DWORD cab_error = NO_ERROR;
		if (done[idx[k]])
			continue;
		op_target(o, dst);
		op_source(o, src);
		if (op == FILEOP_COPY && (!media || !same_media(media, o)))
		{
			/* a new medium: Windows 98 SE asks for it before its first copy, whether the file is there or not,
			   and again before each next copy of it while the answer is "skip" (measured) */
			SOURCE_MEDIA_A sm;
			char root[MAX_PATH], tag[MAX_PATH], newpath[MAX_PATH];
			lstrcpynA(root, o->src_root, sizeof(root));
			path_cat(root, o->src_path, sizeof(root));
			lstrcpynA(tag, o->tag, sizeof(tag));
			CharLowerA(tag);                    /* 98 SE hands the tag file over in lower case */
			sm.Reserved = NULL;
			sm.Tagfile = tag[0] ? tag : NULL;
			sm.Description = o->desc[0] ? o->desc : NULL;
			sm.SourcePath = root;
			sm.SourceFile = o->src_file;
			sm.Flags = o->style & (SP_COPY_NOSKIP | SP_COPY_WARNIFSKIP | SP_COPY_NOBROWSE);
			newpath[0] = 0;
			r = notify(cb, ctx, SPFILENOTIFY_NEEDMEDIA, (UINT_PTR) &sm, (UINT_PTR) newpath);
			if (r == FILEOP_ABORT)
			{
				xfree(idx);
				SetLastError(ERROR_OPERATION_ABORTED);
				return FALSE;
			}
			if (r == FILEOP_SKIP)
				continue;                       /* no STARTCOPY for it */
			if (r == FILEOP_NEWPATH && newpath[0])
			{
				/* the medium is elsewhere: all its copies come from there */
				char old_root[MAX_PATH];
				int m;
				lstrcpynA(old_root, o->src_root, sizeof(old_root));
				for (m = k ; m < count ; m++)
				{
					qop* x = &q->ops[idx[m]];
					if (!lstrcmpiA(x->src_root, old_root) && !lstrcmpiA(x->desc, o->desc) && !lstrcmpiA(x->tag, o->tag))
					{
						xfree(x->src_root);
						x->src_root = xstrdup(newpath);
						xfree(x->src_path);
						x->src_path = xstrdup("");
					}
				}
				op_source(o, src);
			}
			media = o;
			{
				int m;
				in_cab = FALSE;
				for (m = k ; m < count && !in_cab ; m++)
					in_cab = same_media(o, &q->ops[idx[m]]) && medium_cabinet(&q->ops[idx[m]], cab);
			}
			if (in_cab)
			{
				/* the loose files of this medium first; the others keep their order behind them */
				int m, end_m, n1 = 0, n2 = 0;
				for (end_m = k ; end_m < count && same_media(o, &q->ops[idx[end_m]]) ; end_m++)
					;
				for (m = k ; m < end_m ; m++)
					if (is_loose(&q->ops[idx[m]]))
						idx[k + n1++] = idx[m];
					else
						later[n2++] = idx[m];
				for (m = 0 ; m < n2 ; m++)
					idx[k + n1 + m] = later[m];
				o = media = &q->ops[idx[k]];
				if (done[idx[k]])
					continue;
				style = o->style;
				op_target(o, dst);
				op_source(o, src);
			}
		}
		if (op == FILEOP_COPY && in_cab && !is_loose(o))
		{
			/* the source folder can differ within a medium: each has its own cabinet */
			if (medium_cabinet(o, cab) && (e = copy_cabinet(q, idx, done, k, count, cab, cb, ctx, &cab_error)) != NO_ERROR)
			{
				xfree(idx);
				SetLastError(e);
				return FALSE;
			}
			if (done[idx[k]])
				continue;
		}
		fp.Target = dst;
		fp.Source = op == FILEOP_DELETE ? NULL : src;
		/* a copy names the file it reads: the compressed one (name ending in _) when only that is there (98 SE) */
		if (op == FILEOP_COPY && !compression_info(src, actual, &ss, &ds, &t))
			fp.Source = actual;
		fp.Win32Error = NO_ERROR;
		fp.Flags = 0;
		r = notify(cb, ctx, start, (UINT_PTR) &fp, op);
		if (r == FILEOP_ABORT)
		{
			xfree(idx);
			SetLastError(ERROR_OPERATION_ABORTED);
			return FALSE;
		}
		if (r == FILEOP_SKIP)
			continue;
		if (op == FILEOP_COPY && (style & SP_COPY_NOOVERWRITE) && GetFileAttributesA(dst) != 0xFFFFFFFF)
		{
			/* the target is there: the callback decides (TRUE: replace it), as Windows 98 SE asks */
			if (notify(cb, ctx, SPFILENOTIFY_TARGETEXISTS, (UINT_PTR) &fp, 0))
				style &= ~SP_COPY_NOOVERWRITE;
			else
			{
				notify(cb, ctx, end, (UINT_PTR) &fp, 0);
				continue;
			}
		}
		for (;;)
		{
			BOOL in_use = FALSE;
			if (op == FILEOP_DELETE)
			{
				SetFileAttributesA(dst, FILE_ATTRIBUTE_NORMAL);
				e = DeleteFileA(dst) ? NO_ERROR : GetLastError();
				if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND)
					e = NO_ERROR;
				if (e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED)
					if (delay_op(NULL, dst))
					{
						e = NO_ERROR;
						in_use = TRUE;
					}
			}
			else if (op == FILEOP_RENAME)
				e = MoveFileA(src, dst) ? NO_ERROR : GetLastError();
			else
			{
				if (compression_info(src, actual, &ss, &ds, &t))
					e = cab_error ? cab_error : ERROR_FILE_NOT_FOUND;
				else
					e = copy_one(src, dst, style, &in_use);
				if (e == COPY_SKIPPED)
					e = NO_ERROR;
				if (!e && (style & SP_COPY_DELETESOURCE))
					DeleteFileA(actual);
			}
			if (in_use)
			{
				fp.Win32Error = NO_ERROR;
				q->flags |= SPFILEQ_FILE_IN_USE;
				notify(cb, ctx, SPFILENOTIFY_FILEOPDELAYED, (UINT_PTR) &fp, 0);
			}
			if (!e)
				break;
			{
				char newpath[MAX_PATH];
				newpath[0] = 0;
				fp.Win32Error = e;
				r = notify(cb, ctx, err_n, (UINT_PTR) &fp, op == FILEOP_COPY ? (UINT_PTR) newpath : 0);
				if (r == FILEOP_ABORT)
				{
					xfree(idx);
					SetLastError(e);
					return FALSE;
				}
				if (r == FILEOP_SKIP)
				{
					fp.Win32Error = NO_ERROR;       /* 98 SE's ENDCOPY after a skipped error (k98icab) */
					break;
				}
				if (r == FILEOP_NEWPATH && newpath[0] && op == FILEOP_COPY)
				{
					xfree(o->src_root);
					o->src_root = xstrdup(newpath);
					xfree(o->src_path);
					o->src_path = xstrdup("");
					op_source(o, src);
				}
				/* FILEOP_RETRY: again */
				fp.Win32Error = NO_ERROR;
				if (op == FILEOP_COPY && !is_loose(o) && medium_cabinet(o, cab))
				{
					if ((e = copy_cabinet(q, idx, done, k, count, cab, cb, ctx, &cab_error)) != NO_ERROR)
					{
						xfree(idx);
						SetLastError(e);
						return FALSE;
					}
					if (done[idx[k]])
						break;                  /* STARTCOPY and ENDCOPY were sent for it */
				}
			}
		}
		if (!done[idx[k]])
			notify(cb, ctx, end, (UINT_PTR) &fp, 0);
	}
	xfree(idx);
	notify(cb, ctx, SPFILENOTIFY_ENDSUBQUEUE, op, 0);
	return TRUE;
}

static BOOL commit_queue(fqueue* q, PSP_FILE_CALLBACK_A cb, PVOID ctx)
{
	BOOL ok;
	if (!notify(cb, ctx, SPFILENOTIFY_STARTQUEUE, 0, 0))
	{
		/* Windows 98 SE still sends ENDQUEUE (measured) */
		notify(cb, ctx, SPFILENOTIFY_ENDQUEUE, FALSE, 0);
		SetLastError(ERROR_OPERATION_ABORTED);
		return FALSE;
	}
	ok = commit_ops(q, FILEOP_DELETE, cb, ctx) && commit_ops(q, FILEOP_RENAME, cb, ctx) && commit_ops(q, FILEOP_COPY, cb, ctx);
	notify(cb, ctx, SPFILENOTIFY_ENDQUEUE, ok, 0);
	if (ok)
		SetLastError(NO_ERROR);
	return ok;
}

X95 BOOL WINAPI x95_SetupCommitFileQueueA(HWND Owner, HSPFILEQ QueueHandle, PSP_FILE_CALLBACK_A MsgHandler, PVOID Context)
{
	fqueue* q = to_queue(QueueHandle);
	if (!q)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	return commit_queue(q, MsgHandler, Context);
}

X95 BOOL WINAPI x95_SetupCommitFileQueue(HWND Owner, HSPFILEQ QueueHandle, PSP_FILE_CALLBACK_A MsgHandler, PVOID Context)
{
	return x95_SetupCommitFileQueueA(Owner, QueueHandle, MsgHandler, Context);
}

static BOOL scan_queue(fqueue* q, DWORD Flags, PSP_FILE_CALLBACK_A cb, PVOID ctx, PDWORD Result)
{
	int i, n, *idx;
	if (!Result || !(Flags & (SPQ_SCAN_FILE_PRESENCE | SPQ_SCAN_USE_CALLBACK)) ||
			((Flags & SPQ_SCAN_FILE_PRESENCE) && (Flags & SPQ_SCAN_USE_CALLBACK)) || ((Flags & SPQ_SCAN_USE_CALLBACK) && !cb))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*Result = (Flags & SPQ_SCAN_FILE_PRESENCE) ? 1 : 0;
	idx = (int*) xalloc((q->n + 1) * sizeof(int));
	if (!idx)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	n = op_order(q, FILEOP_COPY, idx);
	for (i = 0 ; i < n ; i++)
	{
		char dst[MAX_PATH];
		op_target(&q->ops[idx[i]], dst);
		if (Flags & SPQ_SCAN_USE_CALLBACK)
		{
			UINT r = cb(ctx, SPFILENOTIFY_QUEUESCAN, (UINT_PTR) dst, 0);
			if (r)
			{
				xfree(idx);
				SetLastError(r);
				return FALSE;
			}
		}
		else if (GetFileAttributesA(dst) == 0xFFFFFFFF)
			*Result = 0;
	}
	xfree(idx);
	SetLastError(NO_ERROR);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupScanFileQueueA(HSPFILEQ FileQueue, DWORD Flags, HWND Window, PSP_FILE_CALLBACK_A CallbackRoutine,
		PVOID CallbackContext, PDWORD Result)
{
	fqueue* q = to_queue(FileQueue);
	if (!q)
	{
		SetLastError(FileQueue ? ERROR_INVALID_HANDLE : ERROR_INVALID_PARAMETER);   /* NULL: as Windows 98 SE */
		return FALSE;
	}
	return scan_queue(q, Flags, CallbackRoutine, CallbackContext, Result);
}

X95 BOOL WINAPI x95_SetupScanFileQueue(HSPFILEQ FileQueue, DWORD Flags, HWND Window, PSP_FILE_CALLBACK_A CallbackRoutine,
		PVOID CallbackContext, PDWORD Result)
{
	return x95_SetupScanFileQueueA(FileQueue, Flags, Window, CallbackRoutine, CallbackContext, Result);
}

/******************************** prompts ********************************/

static void error_text(UINT e, char* out, DWORD size)
{
	if (!FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, out, size, NULL))
		sprintf(out, "Error %u.", e);
}

static BOOL path_has(const char* dir, const char* file)
{
	char p[MAX_PATH];
	char actual[MAX_PATH];
	DWORD ss, ds;
	UINT t;
	if (!file || !*file)
		return GetFileAttributesA(dir) != 0xFFFFFFFF;
	lstrcpynA(p, dir ? dir : "", sizeof(p));
	path_cat(p, file, sizeof(p));
	return !compression_info(p, actual, &ss, &ds, &t);
}

static UINT path_out(const char* path, PSTR buf, DWORD size, PDWORD req)
{
	DWORD n = lstrlenA(path) + 1;
	if (req)
		*req = n;
	if (buf)
	{
		if (size < n)
			return DPROMPT_BUFFERTOOSMALL;
		lstrcpyA(buf, path);
	}
	return DPROMPT_SUCCESS;
}

X95 UINT WINAPI x95_SetupPromptForDiskA(HWND hwndParent, PCSTR DialogTitle, PCSTR DiskName, PCSTR PathToSource, PCSTR FileSought,
		PCSTR TagFile, DWORD DiskPromptStyle, PSTR PathBuffer, DWORD PathBufferSize, PDWORD PathRequiredSize)
{
	char text[1024];
	const char* path = PathToSource ? PathToSource : "A:\\";
	if (!FileSought)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return DPROMPT_CANCEL;
	}
	if ((DiskPromptStyle & IDF_CHECKFIRST) && path_has(path, TagFile ? TagFile : FileSought))
		return path_out(path, PathBuffer, PathBufferSize, PathRequiredSize);
	for (;;)
	{
		int r;
		sprintf(text, "Insert %s and click Retry.\n\nThe file %s is needed from %s.", DiskName ? DiskName : "the disk",
				FileSought, path);
		r = MessageBoxA(hwndParent, text, DialogTitle ? DialogTitle : "Files Needed",
				((DiskPromptStyle & IDF_NOSKIP) ? MB_RETRYCANCEL : MB_ABORTRETRYIGNORE) | MB_ICONEXCLAMATION);
		if (r == IDRETRY)
		{
			if (path_has(path, TagFile ? TagFile : FileSought))
				return path_out(path, PathBuffer, PathBufferSize, PathRequiredSize);
			continue;
		}
		if (r == IDIGNORE)
			return DPROMPT_SKIPFILE;
		return DPROMPT_CANCEL;
	}
}

static UINT error_prompt(HWND hwnd, const char* title, const char* what, UINT e, DWORD style)
{
	char text[1024], et[512];
	int r;
	error_text(e, et, sizeof(et));
	sprintf(text, "%s\n\n%s", what, et);
	r = MessageBoxA(hwnd, text, title ? title : "Error", ((style & IDF_NOSKIP) ? MB_RETRYCANCEL : MB_ABORTRETRYIGNORE) |
			MB_ICONSTOP);
	return r == IDRETRY ? DPROMPT_SUCCESS : r == IDIGNORE ? DPROMPT_SKIPFILE : DPROMPT_CANCEL;
}

X95 UINT WINAPI x95_SetupCopyErrorA(HWND hwndParent, PCSTR DialogTitle, PCSTR DiskName, PCSTR PathToSource, PCSTR SourceFile,
		PCSTR TargetPathFile, UINT Win32ErrorCode, DWORD Style, PSTR PathBuffer, DWORD PathBufferSize, PDWORD PathRequiredSize)
{
	char what[MAX_PATH * 2 + 64];
	UINT r;
	sprintf(what, "The file %s could not be copied from %s to %s.", SourceFile ? SourceFile : "",
			PathToSource ? PathToSource : "", TargetPathFile ? TargetPathFile : "");
	r = error_prompt(hwndParent, DialogTitle ? DialogTitle : "Copy Error", what, Win32ErrorCode, Style);
	if (r == DPROMPT_SUCCESS)
		return path_out(PathToSource ? PathToSource : "", PathBuffer, PathBufferSize, PathRequiredSize);
	return r;
}

X95 UINT WINAPI x95_SetupDeleteErrorA(HWND hwndParent, PCSTR DialogTitle, PCSTR File, UINT Win32ErrorCode, DWORD Style)
{
	char what[MAX_PATH + 64];
	sprintf(what, "The file %s could not be deleted.", File ? File : "");
	return error_prompt(hwndParent, DialogTitle ? DialogTitle : "Delete Error", what, Win32ErrorCode, Style);
}

X95 UINT WINAPI x95_SetupRenameErrorA(HWND hwndParent, PCSTR DialogTitle, PCSTR SourceFile, PCSTR TargetFile, UINT Win32ErrorCode,
		DWORD Style)
{
	char what[MAX_PATH * 2 + 64];
	sprintf(what, "The file %s could not be renamed to %s.", SourceFile ? SourceFile : "", TargetFile ? TargetFile : "");
	return error_prompt(hwndParent, DialogTitle ? DialogTitle : "Rename Error", what, Win32ErrorCode, Style);
}

X95 INT WINAPI x95_SetupPromptReboot(HSPFILEQ FileQueue, HWND Owner, BOOL ScanOnly)
{
	fqueue* q = NULL;
	INT r = 0;
	if (FileQueue && FileQueue != INVALID_HANDLE_VALUE)
	{
		if (!(q = to_queue(FileQueue)))
		{
			SetLastError(ERROR_INVALID_HANDLE);
			return -1;
		}
		r = q->flags & SPFILEQ_FILE_IN_USE;
		if (ScanOnly || !r)
			return r;
	}
	else if (ScanOnly)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return -1;
	}
	r |= SPFILEQ_REBOOT_RECOMMENDED;
	if (MessageBoxA(Owner, "You must restart your computer before the new settings will take effect.\n\n"
			"Do you want to restart your computer now?", "System Settings Change", MB_YESNO | MB_ICONQUESTION) == IDYES)
	{
		if (ExitWindowsEx(EWX_REBOOT, 0))
			r |= SPFILEQ_REBOOT_IN_PROGRESS;
	}
	return r;
}

/******************************** the default queue callback ********************************/

typedef struct
{
	DWORD magic;
	HWND owner, progress;
	UINT msg;
	BOOL quiet;
} defctx;

#define DEFCTX_MAGIC 0x43443935

X95 PVOID WINAPI x95_SetupInitDefaultQueueCallbackEx(HWND OwnerWindow, HWND AlternateProgressWindow, UINT ProgressMessage,
		DWORD Reserved1, PVOID Reserved2)
{
	defctx* c = (defctx*) xalloc(sizeof(defctx));
	if (!c)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	c->magic = DEFCTX_MAGIC;
	c->owner = OwnerWindow;
	c->quiet = OwnerWindow == (HWND) INVALID_HANDLE_VALUE;
	if (c->quiet)
		c->owner = NULL;
	c->progress = AlternateProgressWindow == (HWND) INVALID_HANDLE_VALUE ? NULL : AlternateProgressWindow;
	c->msg = ProgressMessage;
	return c;
}

X95 PVOID WINAPI x95_SetupInitDefaultQueueCallback(HWND OwnerWindow)
{
	return x95_SetupInitDefaultQueueCallbackEx(OwnerWindow, NULL, 0, 0, NULL);
}

X95 VOID WINAPI x95_SetupTermDefaultQueueCallback(PVOID Context)
{
	defctx* c = (defctx*) Context;
	if (c && !IsBadReadPtr(c, sizeof(*c)) && c->magic == DEFCTX_MAGIC)
	{
		c->magic = 0;
		xfree(c);
	}
}

static UINT prompt_to_fileop(UINT r)
{
	return r == DPROMPT_SUCCESS ? FILEOP_RETRY : r == DPROMPT_SKIPFILE ? FILEOP_SKIP : FILEOP_ABORT;
}

X95 UINT WINAPI x95_SetupDefaultQueueCallbackA(PVOID Context, UINT Notification, UINT_PTR Param1, UINT_PTR Param2)
{
	defctx* c = (defctx*) Context;
	FILEPATHS_A* fp = (FILEPATHS_A*) Param1;
	if (c && (IsBadReadPtr(c, sizeof(*c)) || c->magic != DEFCTX_MAGIC))
		c = NULL;
	switch (Notification)
	{
	case SPFILENOTIFY_STARTQUEUE:
		/* Windows 98 SE's default callback opens its progress window here and fails when it cannot: with the
		   owner INVALID_HANDLE_VALUE (Windows 2000's "no UI") it answers FALSE and the queue is not committed
		   (measured under wine, where it answers ENDQUEUE by waiting for that window forever) */
		if (c && c->quiet)
			return FALSE;
		return TRUE;
	case SPFILENOTIFY_STARTSUBQUEUE:
		if (c && c->progress)
			SendMessageA(c->progress, c->msg, 0, Param2);
		return TRUE;
	case SPFILENOTIFY_ENDQUEUE:
	case SPFILENOTIFY_ENDSUBQUEUE:
		return 0;
	case SPFILENOTIFY_STARTDELETE:
	case SPFILENOTIFY_STARTRENAME:
	case SPFILENOTIFY_STARTCOPY:
		return FILEOP_DOIT;
	case SPFILENOTIFY_ENDDELETE:
	case SPFILENOTIFY_ENDRENAME:
	case SPFILENOTIFY_ENDCOPY:
		if (c && c->progress)
			SendMessageA(c->progress, c->msg, 1, 0);
		return 0;
	case SPFILENOTIFY_DELETEERROR:
		if (!c || c->quiet)
			return FILEOP_SKIP;
		return prompt_to_fileop(x95_SetupDeleteErrorA(c->owner, NULL, fp->Target, fp->Win32Error, 0));
	case SPFILENOTIFY_RENAMEERROR:
		if (!c || c->quiet)
			return FILEOP_SKIP;
		return prompt_to_fileop(x95_SetupRenameErrorA(c->owner, NULL, fp->Source, fp->Target, fp->Win32Error, 0));
	case SPFILENOTIFY_COPYERROR:
	{
		char dir[MAX_PATH], *p;
		UINT r;
		if (!c || c->quiet)
			return FILEOP_SKIP;
		lstrcpynA(dir, fp->Source ? fp->Source : "", sizeof(dir));
		if ((p = strrchr(dir, '\\')))
			*p = 0;
		r = x95_SetupCopyErrorA(c->owner, NULL, NULL, dir, fp->Source ? (strrchr(fp->Source, '\\') ? strrchr(fp->Source, '\\') + 1 :
				fp->Source) : "", fp->Target, fp->Win32Error, 0, (PSTR) Param2, Param2 ? MAX_PATH : 0, NULL);
		if (r == DPROMPT_SUCCESS && Param2 && lstrcmpiA((char*) Param2, dir))
			return FILEOP_NEWPATH;
		return prompt_to_fileop(r);
	}
	case SPFILENOTIFY_NEEDMEDIA:
	{
		SOURCE_MEDIA_A* m = (SOURCE_MEDIA_A*) Param1;
		UINT r;
		if (path_has(m->SourcePath, m->SourceFile))
			return FILEOP_DOIT;
		if (!c || c->quiet)
			return FILEOP_SKIP;
		r = x95_SetupPromptForDiskA(c->owner, NULL, m->Description, m->SourcePath, m->SourceFile, m->Tagfile,
				IDF_CHECKFIRST, (PSTR) Param2, Param2 ? MAX_PATH : 0, NULL);
		if (r == DPROMPT_SUCCESS)
			return Param2 && lstrcmpiA((char*) Param2, m->SourcePath) ? FILEOP_NEWPATH : FILEOP_DOIT;
		return r == DPROMPT_SKIPFILE ? FILEOP_SKIP : FILEOP_ABORT;
	}
	}
	return 0;
}

X95 UINT WINAPI x95_SetupDefaultQueueCallback(PVOID Context, UINT Notification, UINT_PTR Param1, UINT_PTR Param2)
{
	return x95_SetupDefaultQueueCallbackA(Context, Notification, Param1, Param2);
}

/******************************** installing INF sections ********************************/

static HKEY reg_root(const char* s, HKEY hkr)
{
	if (!lstrcmpiA(s, "HKCR") || !lstrcmpiA(s, "HKEY_CLASSES_ROOT")) return HKEY_CLASSES_ROOT;
	if (!lstrcmpiA(s, "HKCU") || !lstrcmpiA(s, "HKEY_CURRENT_USER")) return HKEY_CURRENT_USER;
	if (!lstrcmpiA(s, "HKLM") || !lstrcmpiA(s, "HKEY_LOCAL_MACHINE")) return HKEY_LOCAL_MACHINE;
	if (!lstrcmpiA(s, "HKU") || !lstrcmpiA(s, "HKEY_USERS")) return HKEY_USERS;
	if (!lstrcmpiA(s, "HKR")) return hkr;
	return NULL;
}

/* one AddReg line: root, subkey, value name, flags, value... */
static BOOL add_reg_line(inf_line* l, HKEY hkr)
{
	HKEY root, k;
	const char *sub, *name;
	DWORD flags, type;
	BYTE* data = NULL;
	DWORD n = 0;
	int i;
	LONG e;
	if (l->nfields < 1 || !(root = reg_root(l->fields[0], hkr)))
		return TRUE;                    /* an unknown root or HKR without a key: nothing to do */
	sub = l->nfields > 1 ? l->fields[1] : "";
	name = l->nfields > 2 && l->fields[2][0] ? l->fields[2] : NULL;
	flags = l->nfields > 3 ? strtoul(l->fields[3], NULL, 0) : 0;
	if (RegCreateKeyExA(root, sub, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL))
		return FALSE;
	if ((flags & FLG_ADDREG_KEYONLY) || l->nfields <= 2)
	{
		/* only the key */
		RegCloseKey(k);
		return TRUE;
	}
	if (flags & FLG_ADDREG_DELVAL)
	{
		RegDeleteValueA(k, name ? name : "");
		RegCloseKey(k);
		return TRUE;
	}
	if ((flags & FLG_ADDREG_NOCLOBBER) && !RegQueryValueExA(k, name ? name : "", NULL, NULL, NULL, NULL))
	{
		RegCloseKey(k);
		return TRUE;
	}
	if ((flags & FLG_ADDREG_OVERWRITEONLY) && RegQueryValueExA(k, name ? name : "", NULL, NULL, NULL, NULL))
	{
		RegCloseKey(k);
		return TRUE;
	}
	switch (flags & FLG_ADDREG_TYPE_MASK)
	{
	case FLG_ADDREG_TYPE_SZ: type = REG_SZ; break;
	case FLG_ADDREG_TYPE_MULTI_SZ: type = REG_MULTI_SZ; break;
	case FLG_ADDREG_TYPE_EXPAND_SZ: type = REG_EXPAND_SZ; break;
	case FLG_ADDREG_TYPE_BINARY: type = REG_BINARY; break;
	case FLG_ADDREG_TYPE_DWORD: type = REG_DWORD; break;
	case FLG_ADDREG_TYPE_NONE: type = REG_NONE; break;
	default: type = (flags >> 16) & 0xFFFF; flags |= FLG_ADDREG_BINVALUETYPE; break;   /* a type number, binary data */
	}
	if (type == REG_SZ || type == REG_EXPAND_SZ)
	{
		const char* v = l->nfields > 4 ? l->fields[4] : "";
		n = lstrlenA(v) + 1;
		data = (BYTE*) xstrdup(v);
	}
	else if (type == REG_MULTI_SZ)
	{
		DWORD o = 0;
		for (i = 4 ; i < l->nfields ; i++)
			n += lstrlenA(l->fields[i]) + 1;
		if (flags & FLG_ADDREG_APPEND)
		{
			/* the existing strings first, the new ones that are not there yet after them */
			DWORD sz = 0, t;
			BYTE* old;
			if (!RegQueryValueExA(k, name ? name : "", NULL, &t, NULL, &sz) && sz && (old = (BYTE*) xalloc(sz + n + 2)))
			{
				RegQueryValueExA(k, name ? name : "", NULL, &t, old, &sz);
				o = sz ? sz - 1 : 0;
				if (o && old[o - 1])
					old[o++] = 0;
				for (i = 4 ; i < l->nfields ; i++)
				{
					const char* p = (char*) old;
					BOOL have = FALSE;
					while (*p && p < (char*) old + o)
					{
						if (!lstrcmpiA(p, l->fields[i]))
							have = TRUE;
						p += lstrlenA(p) + 1;
					}
					if (!have)
					{
						lstrcpyA((char*) old + o, l->fields[i]);
						o += lstrlenA(l->fields[i]) + 1;
					}
				}
				old[o++] = 0;
				data = old;
				n = o;
			}
		}
		if (!data)
		{
			data = (BYTE*) xalloc(n + 1);
			for (i = 4, o = 0 ; i < l->nfields ; i++)
			{
				lstrcpyA((char*) data + o, l->fields[i]);
				o += lstrlenA(l->fields[i]) + 1;
			}
			data[o++] = 0;
			n = o;
		}
	}
	else if (type == REG_DWORD && l->nfields == 5)
	{
		/* a number; "1,0,0,0" (bytes) is the binary form below */
		DWORD v = strtoul(l->fields[4], NULL, 0);
		data = (BYTE*) xalloc(4);
		memcpy(data, &v, 4);
		n = 4;
	}
	else
	{
		/* bytes in hex */
		data = (BYTE*) xalloc(l->nfields + 1);
		for (i = 4 ; i < l->nfields ; i++)
			data[n++] = (BYTE) strtoul(l->fields[i], NULL, 16);
	}
	e = RegSetValueExA(k, name ? name : "", 0, type, data, n);
	xfree(data);
	RegCloseKey(k);
	if (e)
		SetLastError(e);
	return !e;
}

static BOOL del_reg_line(inf_line* l, HKEY hkr)
{
	HKEY root, k;
	if (l->nfields < 2 || !(root = reg_root(l->fields[0], hkr)))
		return TRUE;
	if (l->nfields > 2)
	{
		if (!RegOpenKeyExA(root, l->fields[1], 0, KEY_ALL_ACCESS, &k))
		{
			RegDeleteValueA(k, l->fields[2]);
			RegCloseKey(k);
		}
	}
	else
		RegDeleteKeyA(root, l->fields[1]);       /* Windows 9x deletes the subkeys with it */
	return TRUE;
}

/* the sections listed by a directive (Key = sec1, sec2, ...) of an install section */
typedef BOOL (*line_fn)(inf_file*, const char* section, void* arg);

static BOOL each_listed(inf_file* f, const char* install, const char* directive, line_fn fn, void* arg)
{
	inf_section* s = find_section(f, install);
	int i, k;
	if (!s)
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	for (i = 0 ; i < s->n ; i++)
	{
		inf_line* l = &f->sec[section_index(f, install)].lines[i];
		if (!l->key || lstrcmpiA(l->key, directive))
			continue;
		for (k = 0 ; k < l->nfields ; k++)
		{
			char name[MAX_PATH];
			if (!l->fields[k][0])
				continue;
			lstrcpynA(name, l->fields[k], sizeof(name));
			if (!fn(f, name, arg))
				return FALSE;
			l = &f->sec[section_index(f, install)].lines[i];
		}
	}
	return TRUE;
}

static BOOL reg_section(inf_file* f, const char* section, void* arg)
{
	HKEY hkr = ((HKEY*) arg)[0];
	BOOL del = ((HKEY*) arg)[1] != NULL;
	inf_section* s = find_section(f, section);
	int i;
	if (!s)
		return TRUE;                    /* a listed section that is missing is skipped */
	for (i = 0 ; i < s->n ; i++)
		if (!(del ? del_reg_line(&s->lines[i], hkr) : add_reg_line(&s->lines[i], hkr)))
			return FALSE;
	return TRUE;
}

BOOL do_registry(inf_file* f, const char* section, HKEY hkr)
{
	HKEY arg[2];
	arg[0] = hkr;
	arg[1] = (HKEY) 1;
	if (!each_listed(f, section, "DelReg", reg_section, arg))
		return FALSE;
	arg[1] = NULL;
	return each_listed(f, section, "AddReg", reg_section, arg);
}

/* UpdateInis: "file, section, old entry, new entry[, flags]" */
static BOOL ini_section(inf_file* f, const char* section, void* arg)
{
	inf_section* s = find_section(f, section);
	int i;
	for (i = 0 ; s && i < s->n ; i++)
	{
		inf_line* l = &s->lines[i];
		char file[MAX_PATH], key[MAX_PATH], *eq;
		if (l->nfields < 2)
			continue;
		if (strchr(l->fields[0], '\\') || strchr(l->fields[0], ':'))
			lstrcpynA(file, l->fields[0], sizeof(file));
		else
		{
			GetWindowsDirectoryA(file, sizeof(file));
			path_cat(file, l->fields[0], sizeof(file));
		}
		if (l->nfields > 2 && l->fields[2][0])
		{
			/* the old entry goes */
			lstrcpynA(key, l->fields[2], sizeof(key));
			if ((eq = strchr(key, '=')))
				*eq = 0;
			WritePrivateProfileStringA(l->fields[1], key, NULL, file);
		}
		if (l->nfields > 3 && l->fields[3][0])
		{
			lstrcpynA(key, l->fields[3], sizeof(key));
			if ((eq = strchr(key, '=')))
			{
				*eq = 0;
				WritePrivateProfileStringA(l->fields[1], key, eq + 1, file);
			}
			else
				WritePrivateProfileStringA(l->fields[1], key, "", file);
		}
	}
	return TRUE;
}

/* RegisterDlls / UnregisterDlls: "dirid, subdir, file, flags[, timeout]" */
static BOOL regsvr_section(inf_file* f, const char* section, void* arg)
{
	BOOL reg = arg != NULL;
	inf_section* s = find_section(f, section);
	int i;
	for (i = 0 ; s && i < s->n ; i++)
	{
		inf_line* l = &s->lines[i];
		char path[MAX_PATH];
		DWORD flags;
		HMODULE m;
		if (l->nfields < 4 || !dirid_path(f, strtoul(l->fields[0], NULL, 10), path, sizeof(path)))
			continue;
		path_cat(path, l->fields[1], sizeof(path));
		path_cat(path, l->fields[2], sizeof(path));
		flags = strtoul(l->fields[3], NULL, 0);
		if (!(flags & FLG_REGSVR_DLLREGISTER))
			continue;
		if ((m = LoadLibraryA(path)))
		{
			HRESULT (WINAPI *fn)(void) = (HRESULT (WINAPI *)(void)) GetProcAddress(m, reg ? "DllRegisterServer" :
					"DllUnregisterServer");
			if (fn)
				fn();
			FreeLibrary(m);
		}
	}
	return TRUE;
}

typedef struct { fqueue* q; inf_file* layout; const char* root; DWORD style; } fileargs;

static BOOL copy_listed(inf_file* f, const char* section, void* arg)
{
	fileargs* a = (fileargs*) arg;
	if (section[0] == '@')
	{
		/* a single file into DefaultDestDir */
		char dir[MAX_PATH];
		target_dir(f, NULL, dir, sizeof(dir));
		return queue_inf_copy(a->q, a->layout, a->root, section + 1, dir, section + 1, a->style | SP_COPY_NEWER);
	}
	if (!find_section(f, section))
		return TRUE;
	return queue_copy_section(a->q, a->root, f, a->layout, section, a->style);
}

static BOOL del_listed(inf_file* f, const char* section, void* arg)
{
	return !find_section(f, section) || queue_list_section(((fileargs*) arg)->q, f, section, FILEOP_DELETE);
}

static BOOL ren_listed(inf_file* f, const char* section, void* arg)
{
	return !find_section(f, section) || queue_list_section(((fileargs*) arg)->q, f, section, FILEOP_RENAME);
}

static BOOL queue_install_files(fqueue* q, inf_file* f, inf_file* layout, const char* section, const char* root, DWORD style)
{
	fileargs a;
	a.q = q;
	a.layout = layout ? layout : f;
	a.root = root;
	a.style = style;
	return each_listed(f, section, "CopyFiles", copy_listed, &a) && each_listed(f, section, "DelFiles", del_listed, &a) &&
			each_listed(f, section, "RenFiles", ren_listed, &a);
}

X95 BOOL WINAPI x95_SetupInstallFilesFromInfSectionA(HINF InfHandle, HINF LayoutInfHandle, HSPFILEQ FileQueue, PCSTR SectionName,
		PCSTR SourceRootPath, UINT CopyFlags)
{
	inf_file* f = to_inf(InfHandle);
	fqueue* q = to_queue(FileQueue);
	if (!f || !q)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!SectionName)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return queue_install_files(q, f, LayoutInfHandle ? to_inf(LayoutInfHandle) : NULL, SectionName, SourceRootPath, CopyFlags);
}

static BOOL install_section(HWND Owner, inf_file* f, const char* section, UINT Flags, HKEY hkr, const char* root,
		UINT CopyFlags, PSP_FILE_CALLBACK_A cb, PVOID ctx, HDEVINFO set, PSP_DEVINFO_DATA dev)
{
	HKEY own = NULL;
	BOOL ok = TRUE;
	if (!find_section(f, section))
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	if (Flags & SPINST_FILES)
	{
		fqueue* q = (fqueue*) x95_SetupOpenFileQueue();
		if (q == INVALID_HANDLE_VALUE)
			return FALSE;
		ok = queue_install_files(q, f, NULL, section, root, CopyFlags) && commit_queue(q, cb, ctx);
		x95_SetupCloseFileQueue(q);
		if (!ok)
			return FALSE;
	}
	if (Flags & SPINST_INIFILES)
		each_listed(f, section, "UpdateInis", ini_section, NULL);
	if (Flags & SPINST_REGISTRY)
	{
		if (!hkr && set && dev)
		{
			/* HKR of a device's install section is its driver key */
			own = x95_SetupDiCreateDevRegKeyA(set, dev, DICS_FLAG_GLOBAL, 0, DIREG_DRV, NULL, NULL);
			if (own == (HKEY) INVALID_HANDLE_VALUE)
				own = NULL;
			hkr = own;
		}
		ok = do_registry(f, section, hkr);
		if (own)
			RegCloseKey(own);
		if (!ok)
			return FALSE;
	}
	if (Flags & SPINST_UNREGSVR)
		each_listed(f, section, "UnregisterDlls", regsvr_section, NULL);
	if (Flags & SPINST_REGSVR)
		each_listed(f, section, "RegisterDlls", regsvr_section, (void*) 1);
	SetLastError(NO_ERROR);
	return TRUE;
}

/* the flags Windows 98 SE's SetupInstallFromInfSection takes (measured; others: ERROR_INVALID_FLAGS): its
   SPINST_ALL (LOGCONFIG, INIFILES, REGISTRY, INI2REG, FILES = 0x1F), SPINST_LOGCONFIG_IS_FORCED and
   SPINST_LOGCONFIGS_ARE_OVERRIDES - not SPINST_BITREG/REGSVR/UNREGSVR (later setupapi.h files' SPINST_ALL is 0x3FF)
   nor SPINST_SINGLESECTION */
#define SPINST_FLAGS_98 0x0006001F

static BOOL install_from_section(HWND Owner, HINF InfHandle, PCSTR SectionName, UINT Flags, HKEY RelativeKeyRoot,
		PCSTR SourceRootPath, UINT CopyFlags, PSP_FILE_CALLBACK_A MsgHandler, PVOID Context, HDEVINFO DeviceInfoSet,
		PSP_DEVINFO_DATA DeviceInfoData, BOOL check_flags)
{
	inf_file* f = to_inf(InfHandle);
	/* Windows 98 SE (measured): with nothing to do it succeeds - no flags (error code untouched), a NULL handle
	   (ERROR_INVALID_HANDLE set), a missing section (ERROR_LINE_NOT_FOUND set: each directive is looked up) */
	if (!InfHandle)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return TRUE;
	}
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (check_flags && (Flags & ~SPINST_FLAGS_98))
	{
		SetLastError(ERROR_INVALID_FLAGS);
		return FALSE;
	}
	if (!Flags)
		return TRUE;
	if (!SectionName || ((Flags & SPINST_FILES) && !MsgHandler))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!find_section(f, SectionName))
	{
		SetLastError(ERROR_LINE_NOT_FOUND);
		return TRUE;
	}
	return install_section(Owner, f, SectionName, Flags, RelativeKeyRoot, SourceRootPath, CopyFlags, MsgHandler, Context,
			DeviceInfoSet == INVALID_HANDLE_VALUE ? NULL : DeviceInfoSet, DeviceInfoData);
}

X95 BOOL WINAPI x95_SetupInstallFromInfSectionA(HWND Owner, HINF InfHandle, PCSTR SectionName, UINT Flags, HKEY RelativeKeyRoot,
		PCSTR SourceRootPath, UINT CopyFlags, PSP_FILE_CALLBACK_A MsgHandler, PVOID Context, HDEVINFO DeviceInfoSet,
		PSP_DEVINFO_DATA DeviceInfoData)
{
	return install_from_section(Owner, InfHandle, SectionName, Flags, RelativeKeyRoot, SourceRootPath, CopyFlags, MsgHandler,
			Context, DeviceInfoSet, DeviceInfoData, TRUE);
}

/* rundll32 setupapi,InstallHinfSection <section> <reboot mode> <inf path> */
static void install_hinf(HWND Window, const char* cmd)
{
	char section[MAX_PATH], path[MAX_PATH], root[MAX_PATH], *p;
	const char* s = cmd;
	int i = 0;
	DWORD mode;
	HINF inf;
	PVOID ctx;
	BOOL ok;
	if (!cmd)
		return;
	while (*s == ' ')
		s++;
	while (*s && *s != ' ' && i < MAX_PATH - 1)
		section[i++] = *s++;
	section[i] = 0;
	mode = strtoul(s, (char**) &s, 10);
	while (*s == ' ')
		s++;
	lstrcpynA(path, s, sizeof(path));
	if (path[0] == '"')
	{
		memmove(path, path + 1, lstrlenA(path));
		if ((p = strchr(path, '"')))
			*p = 0;
	}
	inf = (HINF) x95_SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
	if (inf == INVALID_HANDLE_VALUE)
		return;
	dirid_path(to_inf(inf), DIRID_SRCPATH, root, sizeof(root));
	ctx = x95_SetupInitDefaultQueueCallback(Window);
	ok = install_from_section(Window, inf, section, SPINST_ALL, NULL, root, SP_COPY_NEWER,
			(PSP_FILE_CALLBACK_A) x95_SetupDefaultQueueCallbackA, ctx, NULL, NULL, FALSE);
	x95_SetupTermDefaultQueueCallback(ctx);
	x95_SetupCloseInfFile(inf);
	if (!ok)
		return;
	switch (mode & 0x7F)
	{
	case 1:                             /* restart, without asking */
		ExitWindowsEx(EWX_REBOOT, 0);
		break;
	case 2:                             /* always ask */
		x95_SetupPromptReboot(NULL, Window, FALSE);
		break;
	}
}

X95 VOID WINAPI x95_InstallHinfSectionA(HWND Window, HINSTANCE ModuleHandle, PCSTR CommandLine, INT ShowCommand)
{
	install_hinf(Window, CommandLine);
}

X95 VOID WINAPI x95_InstallHinfSection(HWND Window, HINSTANCE ModuleHandle, PCSTR CommandLine, INT ShowCommand)
{
	install_hinf(Window, CommandLine);
}

X95 VOID WINAPI x95_InstallHinfSectionW(HWND Window, HINSTANCE ModuleHandle, PCWSTR CommandLine, INT ShowCommand)
{
	char* a = w2a(CommandLine);
	install_hinf(Window, a);
	xfree(a);
}

/* one file, without a queue: from an INF copy line (InfContext) or given by name */
static BOOL install_file(HINF InfHandle, PINFCONTEXT InfContext, const char* SourceFile, const char* SourcePathRoot,
		const char* DestinationName, DWORD CopyStyle, PBOOL FileWasInUse)
{
	char src[MAX_PATH], dst[MAX_PATH], sub[MAX_PATH];
	BOOL in_use = FALSE;
	DWORD e;
	if (FileWasInUse)
		*FileWasInUse = FALSE;
	if (InfContext)
	{
		inf_file* f = to_inf(InfContext->CurrentInf);
		inf_line* l = ctx_line(InfContext);
		const char *d, *s;
		UINT id;
		if (!f || !l)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		d = l->nfields ? l->fields[0] : l->key;
		s = l->nfields > 1 && l->fields[1][0] ? l->fields[1] : d;
		if (SourcePathRoot)
			lstrcpynA(src, SourcePathRoot, sizeof(src));
		else
			dirid_path(f, DIRID_SRCPATH, src, sizeof(src));
		if (source_location(to_inf(InfHandle) ? to_inf(InfHandle) : f, s, &id, sub, sizeof(sub)))
			path_cat(src, sub, sizeof(src));
		path_cat(src, s, sizeof(src));
		if (DestinationName)
			lstrcpynA(dst, DestinationName, sizeof(dst));
		else
		{
			target_dir(f, f->sec[InfContext->Section].name, dst, sizeof(dst));
			path_cat(dst, d, sizeof(dst));
		}
	}
	else
	{
		if (!SourceFile || !DestinationName)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		src[0] = 0;
		if (SourcePathRoot && !(CopyStyle & SP_COPY_SOURCE_ABSOLUTE))
			lstrcpynA(src, SourcePathRoot, sizeof(src));
		path_cat(src, SourceFile, sizeof(src));
		lstrcpynA(dst, DestinationName, sizeof(dst));
	}
	e = copy_one(src, dst, CopyStyle, &in_use);
	if (FileWasInUse)
		*FileWasInUse = in_use;
	if (e == COPY_SKIPPED)
	{
		/* not copied by the version or overwrite rules: FALSE with no error */
		SetLastError(NO_ERROR);
		return FALSE;
	}
	if (e)
	{
		SetLastError(e);
		return FALSE;
	}
	if (CopyStyle & SP_COPY_DELETESOURCE)
		DeleteFileA(src);
	SetLastError(NO_ERROR);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupInstallFileExA(HINF InfHandle, PINFCONTEXT InfContext, PCSTR SourceFile, PCSTR SourcePathRoot,
		PCSTR DestinationName, DWORD CopyStyle, PSP_FILE_CALLBACK_A CopyMsgHandler, PVOID Context, PBOOL FileWasInUse)
{
	return install_file(InfHandle, InfContext, SourceFile, SourcePathRoot, DestinationName, CopyStyle, FileWasInUse);
}

X95 BOOL WINAPI x95_SetupInstallFileA(HINF InfHandle, PINFCONTEXT InfContext, PCSTR SourceFile, PCSTR SourcePathRoot,
		PCSTR DestinationName, DWORD CopyStyle, PSP_FILE_CALLBACK_A CopyMsgHandler, PVOID Context)
{
	return install_file(InfHandle, InfContext, SourceFile, SourcePathRoot, DestinationName, CopyStyle, NULL);
}

/******************************** disk space lists ********************************/

typedef struct { char* path; LONGLONG delta; UINT op; } dsentry;
typedef struct { char drive[4]; LONGLONG adjust; } dsdrive;
typedef struct
{
	DWORD magic;
	UINT flags;
	int n, cap, nd;
	dsentry* e;
	dsdrive d[26];
} dslist;

#define DS_MAGIC 0x53443935

static dslist* to_ds(HDSKSPC h)
{
	dslist* s = (dslist*) h;
	if (!s || IsBadReadPtr(s, sizeof(*s)) || s->magic != DS_MAGIC)
		return NULL;
	return s;
}

static HDSKSPC create_ds(UINT flags)
{
	dslist* s = (dslist*) xalloc(sizeof(dslist));
	if (!s)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	s->magic = DS_MAGIC;
	s->flags = flags;
	return (HDSKSPC) s;
}

X95 HDSKSPC WINAPI x95_SetupCreateDiskSpaceListA(PVOID Reserved1, DWORD Reserved2, UINT Flags)
{
	HDSKSPC d;
	/* Windows 98 SE (measured): other flags are accepted, a Reserved1 fails without an error code, success
	   clears the error code */
	if (Reserved1)
		return NULL;
	if (Reserved2)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	d = create_ds(Flags & (SPDSL_IGNORE_DISK | SPDSL_DISALLOW_NEGATIVE_ADJUST));
	if (d)
		SetLastError(NO_ERROR);
	return d;
}

X95 HDSKSPC WINAPI x95_SetupDuplicateDiskSpaceListA(HDSKSPC DiskSpace, PVOID Reserved1, DWORD Reserved2, UINT Flags)
{
	dslist *s = to_ds(DiskSpace), *c;
	int i;
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return NULL;
	}
	if (Reserved1 || Reserved2 || Flags)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	if (!(c = (dslist*) create_ds(s->flags)))
		return NULL;
	memcpy(c->d, s->d, sizeof(c->d));
	c->nd = s->nd;
	for (i = 0 ; i < s->n ; i++)
	{
		if (c->n == c->cap)
		{
			c->cap = c->cap ? c->cap * 2 : 16;
			c->e = (dsentry*) xrealloc(c->e, c->cap * sizeof(dsentry));
		}
		c->e[c->n] = s->e[i];
		c->e[c->n++].path = xstrdup(s->e[i].path);
	}
	return (HDSKSPC) c;
}

X95 BOOL WINAPI x95_SetupDestroyDiskSpaceList(HDSKSPC DiskSpace)
{
	dslist* s = to_ds(DiskSpace);
	int i;
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	for (i = 0 ; i < s->n ; i++)
		xfree(s->e[i].path);
	xfree(s->e);
	s->magic = 0;
	xfree(s);
	return TRUE;
}

/* drives are kept (and listed by SetupQueryDrivesInDiskSpaceList) in lower case, "c:", as Windows 98 SE lists them
   (measured) */
static char low(char c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static dsdrive* ds_drive(dslist* s, const char* path, BOOL add)
{
	char d[4];
	int i;
	if (!path || !path[0] || path[1] != ':')
		return NULL;
	d[0] = low(path[0]);
	d[1] = ':';
	d[2] = 0;
	for (i = 0 ; i < s->nd ; i++)
		if (!lstrcmpA(s->d[i].drive, d))
			return &s->d[i];
	if (!add || s->nd >= 26)
		return NULL;
	lstrcpyA(s->d[s->nd].drive, d);
	s->d[s->nd].adjust = 0;
	return &s->d[s->nd++];
}

static DWORD cluster_size(const char* path)
{
	char root[4];
	DWORD spc, bps, fc, tc;
	lstrcpynA(root, path, 3);
	lstrcatA(root, "\\");
	if (GetDiskFreeSpaceA(root, &spc, &bps, &fc, &tc) && spc && bps)
		return spc * bps;
	return 4096;
}

static LONGLONG round_up(LONGLONG v, DWORD c)
{
	return v > 0 ? (v + c - 1) / c * c : v;
}

static BOOL ds_add(dslist* s, const char* file, LONGLONG size, UINT op)
{
	char full[MAX_PATH], *fp;
	WIN32_FIND_DATAA fd;
	HANDLE h;
	LONGLONG old = 0;
	DWORD cs;
	int i;
	if ((op != FILEOP_COPY && op != FILEOP_DELETE) || !GetFullPathNameA(file, sizeof(full), full, &fp) || full[1] != ':')
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	cs = cluster_size(full);
	if (!(s->flags & SPDSL_IGNORE_DISK) && (h = FindFirstFileA(full, &fd)) != INVALID_HANDLE_VALUE)
	{
		old = round_up(((LONGLONG) fd.nFileSizeHigh << 32) | fd.nFileSizeLow, cs);
		FindClose(h);
	}
	ds_drive(s, full, TRUE);
	for (i = 0 ; i < s->n ; i++)
		if (!lstrcmpiA(s->e[i].path, full))
			break;
	if (i == s->n)
	{
		if (s->n == s->cap)
		{
			void* p = xrealloc(s->e, (s->cap ? s->cap * 2 : 16) * sizeof(dsentry));
			if (!p)
			{
				SetLastError(ERROR_NOT_ENOUGH_MEMORY);
				return FALSE;
			}
			s->e = (dsentry*) p;
			s->cap = s->cap ? s->cap * 2 : 16;
		}
		s->e[i].path = xstrdup(full);
		s->n++;
	}
	s->e[i].op = op;
	s->e[i].delta = op == FILEOP_COPY ? round_up(size, cs) - old : -old;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupAddToDiskSpaceListA(HDSKSPC DiskSpace, PCSTR TargetFilespec, LONGLONG FileSize, UINT Operation,
		PVOID Reserved1, UINT Reserved2)
{
	dslist* s = to_ds(DiskSpace);
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!TargetFilespec || Reserved1 || Reserved2)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return ds_add(s, TargetFilespec, FileSize, Operation);
}

static BOOL ds_remove(dslist* s, const char* file, UINT op)
{
	char full[MAX_PATH], *fp;
	int i;
	if (!GetFullPathNameA(file, sizeof(full), full, &fp))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	for (i = 0 ; i < s->n ; i++)
		if (!lstrcmpiA(s->e[i].path, full) && s->e[i].op == op)
		{
			xfree(s->e[i].path);
			s->e[i] = s->e[--s->n];
			return TRUE;
		}
	SetLastError(ERROR_INVALID_DRIVE);
	return FALSE;
}

X95 BOOL WINAPI x95_SetupRemoveFromDiskSpaceListA(HDSKSPC DiskSpace, PCSTR TargetFilespec, UINT Operation, PVOID Reserved1,
		UINT Reserved2)
{
	dslist* s = to_ds(DiskSpace);
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!TargetFilespec || Reserved1 || Reserved2)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return ds_remove(s, TargetFilespec, Operation);
}

/* the files of a copy or delete section, in its target folder; sizes from [SourceDisksFiles] */
static BOOL ds_section(dslist* s, inf_file* f, inf_file* layout, const char* section, UINT op, BOOL add)
{
	inf_section* sec = find_section(f, section);
	char dir[MAX_PATH];
	int i;
	if (!sec)
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	target_dir(f, section, dir, sizeof(dir));
	for (i = 0 ; i < sec->n ; i++)
	{
		inf_line* l = &sec->lines[i];
		const char* d = l->nfields ? l->fields[0] : l->key;
		const char* src = l->nfields > 1 && l->fields[1][0] ? l->fields[1] : d;
		char path[MAX_PATH];
		inf_line* sl = NULL;
		LONGLONG size = 0;
		if (!d || !*d)
			continue;
		lstrcpyA(path, dir);
		path_cat(path, d, sizeof(path));
		if (op == FILEOP_COPY)
		{
			inf_section* sdf = find_section(layout, "SourceDisksFiles");
			int k;
			for (k = 0 ; sdf && k < sdf->n ; k++)
				if (sdf->lines[k].key && !lstrcmpiA(sdf->lines[k].key, src))
					sl = &sdf->lines[k];
			if (sl && sl->nfields > 2)
				size = strtoul(sl->fields[2], NULL, 10);
		}
		if (add)
			ds_add(s, path, size, op);
		else
			ds_remove(s, path, op);
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupAddSectionToDiskSpaceListA(HDSKSPC DiskSpace, HINF InfHandle, HINF ListInfHandle, PCSTR SectionName,
		UINT Operation, PVOID Reserved1, UINT Reserved2)
{
	dslist* s = to_ds(DiskSpace);
	inf_file* f = to_inf(InfHandle);
	inf_file* l = ListInfHandle ? to_inf(ListInfHandle) : f;
	if (!s || !f || !l)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!SectionName || Reserved1 || Reserved2)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return ds_section(s, l, f, SectionName, Operation, TRUE);
}

X95 BOOL WINAPI x95_SetupRemoveSectionFromDiskSpaceListA(HDSKSPC DiskSpace, HINF InfHandle, HINF ListInfHandle,
		PCSTR SectionName, UINT Operation, PVOID Reserved1, UINT Reserved2)
{
	dslist* s = to_ds(DiskSpace);
	inf_file* f = to_inf(InfHandle);
	inf_file* l = ListInfHandle ? to_inf(ListInfHandle) : f;
	if (!s || !f || !l)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!SectionName || Reserved1 || Reserved2)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return ds_section(s, l, f, SectionName, Operation, FALSE);
}

typedef struct { dslist* s; inf_file* layout; BOOL add; UINT op; } dsargs;

static BOOL ds_listed(inf_file* f, const char* section, void* arg)
{
	dsargs* a = (dsargs*) arg;
	if (!find_section(f, section))
		return TRUE;
	return ds_section(a->s, f, a->layout, section, a->op, a->add);
}

static BOOL ds_install_section(HDSKSPC DiskSpace, HINF InfHandle, HINF LayoutInfHandle, const char* SectionName, BOOL add)
{
	dsargs a;
	inf_file* f = to_inf(InfHandle);
	if (!(a.s = to_ds(DiskSpace)) || !f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!SectionName)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	a.layout = LayoutInfHandle ? to_inf(LayoutInfHandle) : f;
	if (!a.layout)
		a.layout = f;
	a.add = add;
	a.op = FILEOP_COPY;
	if (!each_listed(f, SectionName, "CopyFiles", ds_listed, &a))
		return FALSE;
	a.op = FILEOP_DELETE;
	return each_listed(f, SectionName, "DelFiles", ds_listed, &a);
}

X95 BOOL WINAPI x95_SetupAddInstallSectionToDiskSpaceListA(HDSKSPC DiskSpace, HINF InfHandle, HINF LayoutInfHandle,
		PCSTR SectionName, PVOID Reserved1, UINT Reserved2)
{
	return ds_install_section(DiskSpace, InfHandle, LayoutInfHandle, SectionName, TRUE);
}

X95 BOOL WINAPI x95_SetupRemoveInstallSectionFromDiskSpaceListA(HDSKSPC DiskSpace, HINF InfHandle, HINF LayoutInfHandle,
		PCSTR SectionName, PVOID Reserved1, UINT Reserved2)
{
	return ds_install_section(DiskSpace, InfHandle, LayoutInfHandle, SectionName, FALSE);
}

X95 BOOL WINAPI x95_SetupAdjustDiskSpaceListA(HDSKSPC DiskSpace, LPCSTR DriveRoot, LONGLONG Amount, PVOID Reserved1, UINT Reserved2)
{
	dslist* s = to_ds(DiskSpace);
	dsdrive* d;
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (Reserved1 || Reserved2 || !DriveRoot || ((s->flags & SPDSL_DISALLOW_NEGATIVE_ADJUST) && Amount < 0))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(d = ds_drive(s, DriveRoot, TRUE)))
	{
		SetLastError(ERROR_INVALID_DRIVE);
		return FALSE;
	}
	d->adjust += Amount;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupQuerySpaceRequiredOnDriveA(HDSKSPC DiskSpace, PCSTR DriveSpec, LONGLONG* SpaceRequired, PVOID Reserved1,
		UINT Reserved2)
{
	dslist* s = to_ds(DiskSpace);
	dsdrive* d;
	LONGLONG total;
	int i;
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!DriveSpec || !SpaceRequired || Reserved1 || Reserved2)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(d = ds_drive(s, DriveSpec, FALSE)))
	{
		SetLastError(ERROR_INVALID_DRIVE);
		return FALSE;
	}
	total = d->adjust;
	for (i = 0 ; i < s->n ; i++)
		if (low(s->e[i].path[0]) == low(DriveSpec[0]))
			total += s->e[i].delta;
	*SpaceRequired = total;
	return TRUE;
}

static char* ds_drives(dslist* s)
{
	char* l = (char*) xalloc(26 * 4 + 2);
	int i, o = 0;
	for (i = 0 ; l && i < s->nd ; i++)
	{
		lstrcpyA(l + o, s->d[i].drive);
		o += lstrlenA(s->d[i].drive) + 1;
	}
	return l;
}

X95 BOOL WINAPI x95_SetupQueryDrivesInDiskSpaceListA(HDSKSPC DiskSpace, PSTR ReturnBuffer, DWORD ReturnBufferSize,
		PDWORD RequiredSize)
{
	dslist* s = to_ds(DiskSpace);
	char* l;
	BOOL r;
	if (!s)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	l = ds_drives(s);
	r = out_multi_a(l, ReturnBuffer, ReturnBufferSize, RequiredSize);
	xfree(l);
	return r;
}

/******************************** source lists ********************************/

/* the system list is HKLM\...\Setup "Installation Sources"; a temporary list replaces it for this process */
static const char setup_key[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Setup";
static char* temp_list;                 /* a multi-string, while set */
static BOOL temp_active;

static char* read_sources(void)
{
	HKEY k;
	DWORD sz = 0, t;
	char* l = NULL;
	if (temp_active)
	{
		DWORD n = multi_len(temp_list);
		l = (char*) xalloc(n + 2);
		if (l && temp_list)
			memcpy(l, temp_list, n);
		return l;
	}
	if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, setup_key, 0, KEY_READ, &k))
	{
		if (!RegQueryValueExA(k, "Installation Sources", NULL, &t, NULL, &sz) && sz)
		{
			l = (char*) xalloc(sz + 2);
			if (l)
				RegQueryValueExA(k, "Installation Sources", NULL, &t, (BYTE*) l, &sz);
		}
		RegCloseKey(k);
	}
	return l ? l : (char*) xalloc(2);
}

static BOOL write_sources(const char* l)
{
	HKEY k;
	LONG e;
	if (temp_active)
	{
		DWORD n = multi_len(l);
		xfree(temp_list);
		temp_list = (char*) xalloc(n + 2);
		if (temp_list)
			memcpy(temp_list, l, n);
		return TRUE;
	}
	if ((e = RegCreateKeyExA(HKEY_LOCAL_MACHINE, setup_key, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL)))
	{
		SetLastError(e);
		return FALSE;
	}
	e = RegSetValueExA(k, "Installation Sources", 0, REG_MULTI_SZ, (const BYTE*) l, multi_len(l));
	RegCloseKey(k);
	if (e)
		SetLastError(e);
	return !e;
}

static BOOL source_list_edit(DWORD Flags, const char* src, BOOL add)
{
	char *l = read_sources(), *n, *p, *o;
	BOOL r;
	if (!src || !l)
	{
		xfree(l);
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	n = (char*) xalloc(multi_len(l) + lstrlenA(src) + 4);
	o = n;
	if (add && !(Flags & SRCLIST_APPEND))
	{
		lstrcpyA(o, src);
		o += lstrlenA(src) + 1;
	}
	for (p = l ; *p ; p += lstrlenA(p) + 1)
		if (lstrcmpiA(p, src))
		{
			lstrcpyA(o, p);
			o += lstrlenA(p) + 1;
		}
	if (add && (Flags & SRCLIST_APPEND))
	{
		lstrcpyA(o, src);
		o += lstrlenA(src) + 1;
	}
	*o = 0;
	r = write_sources(n);
	xfree(l);
	xfree(n);
	return r;
}

X95 BOOL WINAPI x95_SetupAddToSourceListA(DWORD Flags, PCSTR Source)
{
	return source_list_edit(Flags, Source, TRUE);
}

X95 BOOL WINAPI x95_SetupRemoveFromSourceListA(DWORD Flags, PCSTR Source)
{
	return source_list_edit(Flags, Source, FALSE);
}

/* the list as an array of strings, freed with SetupFreeSourceList */
X95 BOOL WINAPI x95_SetupQuerySourceListA(DWORD Flags, PCSTR** List, PUINT Count)
{
	char *l, *p;
	UINT n = 0, i = 0;
	PCSTR* arr;
	if (!List || !Count)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	l = read_sources();
	for (p = l ; *p ; p += lstrlenA(p) + 1)
		n++;
	arr = (PCSTR*) xalloc((n + 1) * sizeof(PCSTR));
	for (p = l ; *p ; p += lstrlenA(p) + 1)
		arr[i++] = xstrdup(p);
	xfree(l);
	*List = arr;
	*Count = n;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupFreeSourceListA(PCSTR** List, UINT Count)
{
	UINT i;
	if (!List)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	for (i = 0 ; *List && i < Count ; i++)
		xfree((void*) (*List)[i]);
	xfree((void*) *List);
	*List = NULL;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupFreeSourceListW(PCWSTR** List, UINT Count)
{
	return x95_SetupFreeSourceListA((PCSTR**) List, Count);
}

/* SRCLIST_TEMPORARY: this list until SetupCancelTemporarySourceList; otherwise the system list */
static BOOL set_source_list(DWORD Flags, char* multi)
{
	BOOL r;
	if (Flags & SRCLIST_TEMPORARY)
	{
		xfree(temp_list);
		temp_list = multi;
		temp_active = TRUE;
		return TRUE;
	}
	temp_active = FALSE;
	r = write_sources(multi);
	xfree(multi);
	return r;
}

X95 BOOL WINAPI x95_SetupSetSourceListA(DWORD Flags, PCSTR* SourceList, UINT SourceCount)
{
	UINT i;
	DWORD n = 1, o = 0;
	char* m;
	/* Windows 98 SE (measured): one of SRCLIST_SYSTEM/USER/TEMPORARY is needed; success clears the error code */
	if ((!SourceList && SourceCount) || !(Flags & (SRCLIST_SYSTEM | SRCLIST_USER | SRCLIST_TEMPORARY)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	SetLastError(NO_ERROR);
	for (i = 0 ; i < SourceCount ; i++)
		n += lstrlenA(SourceList[i]) + 1;
	m = (char*) xalloc(n + 1);
	for (i = 0 ; i < SourceCount ; i++)
	{
		lstrcpyA(m + o, SourceList[i]);
		o += lstrlenA(SourceList[i]) + 1;
	}
	m[o] = 0;
	return set_source_list(Flags, m);
}

X95 BOOL WINAPI x95_SetupCancelTemporarySourceList(void)
{
	BOOL was = temp_active;
	temp_active = FALSE;
	xfree(temp_list);
	temp_list = NULL;
	return was;
}

/******************************** the setup log ********************************/

/* SETUPACT.LOG (everything) and SETUPERR.LOG (errors) in the Windows folder */
static HANDLE log_act = INVALID_HANDLE_VALUE, log_err = INVALID_HANDLE_VALUE;

static HANDLE open_log(const char* name, BOOL erase)
{
	char path[MAX_PATH];
	HANDLE h;
	GetWindowsDirectoryA(path, sizeof(path));
	path_cat(path, name, sizeof(path));
	h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, erase ? CREATE_ALWAYS : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h != INVALID_HANDLE_VALUE)
		SetFilePointer(h, 0, NULL, FILE_END);
	return h;
}

X95 BOOL WINAPI x95_SetupOpenLog(BOOL Erase)
{
	if (log_act == INVALID_HANDLE_VALUE)
		log_act = open_log("SETUPACT.LOG", Erase);
	if (log_err == INVALID_HANDLE_VALUE)
		log_err = open_log("SETUPERR.LOG", Erase);
	return log_act != INVALID_HANDLE_VALUE && log_err != INVALID_HANDLE_VALUE;
}

X95 VOID WINAPI x95_SetupCloseLog(void)
{
	if (log_act != INVALID_HANDLE_VALUE)
		CloseHandle(log_act);
	if (log_err != INVALID_HANDLE_VALUE)
		CloseHandle(log_err);
	log_act = log_err = INVALID_HANDLE_VALUE;
}

X95 BOOL WINAPI x95_SetupLogErrorA(LPCSTR MessageString, LogSeverity Severity)
{
	static const char* sev[] = { "Information", "Warning", "Error", "Fatal error" };
	char line[1024];
	DWORD w, n;
	BOOL ok;
	if (log_act == INVALID_HANDLE_VALUE || !MessageString)
		return FALSE;               /* Windows 98 SE sets no error code (measured) */
	if ((DWORD) Severity > LogSevFatalError)
		SetLastError(ERROR_INVALID_PARAMETER);      /* and still writes the line (measured) */
	lstrcpyA(line, Severity < 4 ? sev[Severity] : "Message");
	lstrcatA(line, ": ");
	lstrcpynA(line + lstrlenA(line), MessageString, sizeof(line) - lstrlenA(line));
	n = lstrlenA(line);
	ok = WriteFile(log_act, line, n, &w, NULL);
	if (Severity >= LogSevError && log_err != INVALID_HANDLE_VALUE)
		ok = WriteFile(log_err, line, n, &w, NULL) && ok;
	return ok;
}

X95 BOOL WINAPI x95_SetupLogErrorW(LPCWSTR MessageString, LogSeverity Severity)
{
	char* a = w2a(MessageString);
	BOOL r = x95_SetupLogErrorA(a, Severity);
	xfree(a);
	return r;
}

/******************************** services, classes, the master INF ********************************/

/* Windows 9x has no service control manager: a section with (valid) AddService or DelService lines fails as the
   service functions fail there; one without them has nothing to do */
static BOOL install_services(HINF InfHandle, const char* SectionName)
{
	inf_file* f = to_inf(InfHandle);
	inf_section* s;
	int i;
	if (!f)
	{
		/* Windows 98 SE: a NULL handle has no such section (measured) */
		SetLastError(InfHandle ? ERROR_INVALID_HANDLE : ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	if (!SectionName || !(s = find_section(f, SectionName)))
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	for (i = 0 ; i < s->n ; i++)
	{
		inf_line* l = &s->lines[i];
		if (l->key && !lstrcmpiA(l->key, "AddService"))
		{
			/* Windows 98 SE checks the line first (measured under wine, whose service manager then creates the
			   service): no install section named - ERROR_INVALID_PARAMETER; a section that is missing or lacks
			   the entries a service needs (ServiceType, StartType, ErrorControl, ServiceBinary - the required
			   ones of the documentation; a section with none of them was measured) -
			   ERROR_BAD_SERVICE_INSTALLSECT. A valid line fails as the service functions fail on Windows 9x */
			static const char* need[] = { "ServiceType", "StartType", "ErrorControl", "ServiceBinary", NULL };
			const char* sec = l->nfields >= 3 ? l->fields[2] : NULL;
			int k;
			if (!sec || !*sec)
			{
				SetLastError(ERROR_INVALID_PARAMETER);
				return FALSE;
			}
			for (k = 0 ; need[k] ; k++)
				if (!find_section(f, sec) || !inf_value(f, sec, need[k]))
				{
					SetLastError(ERROR_BAD_SERVICE_INSTALLSECT);
					return FALSE;
				}
			SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
			return FALSE;
		}
		if (l->key && !lstrcmpiA(l->key, "DelService"))
		{
			SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
			return FALSE;
		}
	}
	SetLastError(NO_ERROR);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupInstallServicesFromInfSectionA(HINF InfHandle, PCSTR SectionName, DWORD Flags)
{
	return install_services(InfHandle, SectionName);
}

X95 BOOL WINAPI x95_SetupInstallServicesFromInfSectionExA(HINF InfHandle, PCSTR SectionName, DWORD Flags, HDEVINFO DeviceInfoSet,
		PSP_DEVINFO_DATA DeviceInfoData, PVOID Reserved1, PVOID Reserved2)
{
	return install_services(InfHandle, SectionName);
}

/* LAYOUT.INF, the system's list of source files */
X95 HINF WINAPI x95_SetupOpenMasterInf(void)
{
	return x95_SetupOpenInfFileA("LAYOUT.INF", NULL, INF_STYLE_WIN4, NULL);
}

X95 BOOL WINAPI x95_pSetupIsGuidNull(const GUID* Guid)
{
	static const GUID null_guid = { 0 };
	return !memcmp(Guid, &null_guid, sizeof(GUID));
}

/* a class from an INF: its key Services\Class\<[Version] Class> (Windows 95 keeps classes by name), the
   [ClassInstall32] section (else [ClassInstall]) installed with HKR = that key, and the key Services\Class\<ClassGUID>
   made as well (Windows 98 SE, measured: with both sections [ClassInstall32] is the one installed, and the GUID key is
   there afterwards; what 98 SE puts into that key is not measured, it is left empty); with DI_NOVCP the files go to
   the caller's queue */
DWORD WINAPI x95_pSetupGuidFromString(PCSTR String, LPGUID Guid);

static BOOL install_class(HWND hwnd, const char* name, DWORD Flags, HSPFILEQ FileQueue)
{
	HINF inf;
	inf_file* f;
	const char *cls, *sec;
	char path[MAX_PATH];
	HKEY k;
	BOOL ok;
	if (!name)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if ((Flags & DI_NOVCP) && !to_queue(FileQueue))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	inf = x95_SetupOpenInfFileA(name, NULL, INF_STYLE_WIN4, NULL);
	if (inf == INVALID_HANDLE_VALUE)
		return FALSE;
	f = to_inf(inf);
	cls = inf_value(f, "Version", "Class");
	sec = find_section(f, "ClassInstall32") ? "ClassInstall32" : find_section(f, "ClassInstall") ? "ClassInstall" : NULL;
	if (!cls || !*cls || lstrlenA(cls) > MAX_CLASS_NAME_LEN)
	{
		x95_SetupCloseInfFile(inf);
		SetLastError(ERROR_INVALID_CLASS);
		return FALSE;
	}
	sprintf(path, "System\\CurrentControlSet\\Services\\Class\\%s", cls);
	if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL))
	{
		x95_SetupCloseInfFile(inf);
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	{
		const char* g = inf_value(f, "Version", "ClassGUID");
		GUID gd;
		HKEY gk;
		if (g && x95_pSetupGuidFromString(g, &gd) == NO_ERROR)
		{
			char gp[MAX_PATH];
			sprintf(gp, "System\\CurrentControlSet\\Services\\Class\\%s", g);
			if (!RegCreateKeyExA(HKEY_LOCAL_MACHINE, gp, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &gk, NULL))
				RegCloseKey(gk);
		}
	}
	ok = TRUE;
	if (sec)
	{
		if (Flags & DI_NOVCP)
			ok = queue_install_files(to_queue(FileQueue), f, NULL, sec, NULL, 0) &&
					install_section(hwnd, f, sec, SPINST_ALL & ~SPINST_FILES, k, NULL, 0, NULL, NULL, NULL, NULL);
		else
		{
			PVOID ctx = x95_SetupInitDefaultQueueCallback(hwnd);
			ok = install_section(hwnd, f, sec, SPINST_ALL, k, NULL, 0, (PSP_FILE_CALLBACK_A) x95_SetupDefaultQueueCallbackA,
					ctx, NULL, NULL);
			x95_SetupTermDefaultQueueCallback(ctx);
		}
	}
	RegCloseKey(k);
	x95_SetupCloseInfFile(inf);
	if (ok)
		SetLastError(NO_ERROR);
	return ok;
}

X95 BOOL WINAPI x95_SetupDiInstallClassA(HWND hwndParent, PCSTR InfFileName, DWORD Flags, HSPFILEQ FileQueue)
{
	return install_class(hwndParent, InfFileName, Flags, FileQueue);
}

/* the Ex form also installs device interface classes (InterfaceClassGuid): Windows 95 has none */
X95 BOOL WINAPI x95_SetupDiInstallClassExA(HWND hwndParent, PCSTR InfFileName, DWORD Flags, HSPFILEQ FileQueue,
		const GUID* InterfaceClassGuid, PVOID Reserved1, PVOID Reserved2)
{
	if (InterfaceClassGuid)
	{
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	return install_class(hwndParent, InfFileName, Flags, FileQueue);
}

