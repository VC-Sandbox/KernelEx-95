/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SETUPAPI.DLL for Windows 95: what the parts (setupapi.c: classes, device information sets, INF parsing;
 *  spinf.c: INF information, sources, target directories, compressed files; spqueue.c: file queues, installing
 *  INF sections, prompts, logs) share.
 */
#ifndef __SPINT_H
#define __SPINT_H

#include "../aux95.h"
#include <setupapi.h>
#include <cfgmgr32.h>

void* xalloc(DWORD n);
void* xrealloc(void* p, DWORD n);
void xfree(void* p);
char* xstrdup(const char* s);
char* w2a(LPCWSTR w);
BOOL out_a(const char* s, PSTR buf, DWORD size, PDWORD req);
BOOL out_w(const char* s, PWSTR buf, DWORD size, PDWORD req);
/* a multi-string (double zero at the end) to a buffer; size in characters, req as for out_a */
BOOL out_multi_a(const char* s, PSTR buf, DWORD size, PDWORD req);
BOOL out_multi_w(const char* s, PWSTR buf, DWORD size, PDWORD req);
/* the same for the Setup* INF functions: a NULL buffer asks for the size and succeeds; keep: the error code stays
   as it was on success (else cleared) */
BOOL outq_a(const char* s, PSTR buf, DWORD size, PDWORD req, BOOL keep);
BOOL outq_w(const char* s, PWSTR buf, DWORD size, PDWORD req, BOOL keep);
BOOL outq_multi_a(const char* s, PSTR buf, DWORD size, PDWORD req, BOOL keep);
BOOL outq_multi_w(const char* s, PWSTR buf, DWORD size, PDWORD req, BOOL keep);
DWORD multi_len(const char* s);           /* characters including the final zero */
char* multi_w2a(LPCWSTR w);

/* INF files as parsed */
/* file: index in files; raw: NULL, or the key and the fields before substitution of a line that names a directory ID
   of SetupSetDirectoryId (nfields + 1 strings, the key may be NULL), see inf_dirids */
typedef struct { char* key; int nfields; char** fields; int file; char** raw; } inf_line;
typedef struct { char* name; int n, cap; inf_line* lines; } inf_section;
typedef struct inf_file
{
	DWORD magic;
	int n, cap;
	inf_section* sec;
	char* path;                     /* the first file's full path */
	int nfiles;                     /* 1 + the files appended */
	char** files;
	struct inf_sub** subs;          /* per appended file: the handle its contexts carry as CurrentInf */
	DWORD style;                    /* INF_STYLE_WIN4 or INF_STYLE_OLDNT */
	struct dirid { DWORD id; char* path; } *dirids;   /* SetupSetDirectoryId */
	int ndirids;
	BOOL dirset;                    /* SetupSetDirectoryId has set one: the IDs it does not know are empty now */
	DWORD synerr;                   /* the first syntax error (0: none) and its line, see inf_read */
	UINT synline;
} inf_file;

inf_file* to_inf(HINF h);
inf_section* find_section(inf_file* f, const char* name);
int section_index(inf_file* f, const char* name);
const char* line_field(inf_line* l, DWORD i);     /* 0: the key, 1..: the fields, NULL past the end */
inf_line* ctx_line(PINFCONTEXT c);
/* the value (field 1) of "key = value" in a section, or NULL */
const char* inf_value(inf_file* f, const char* section, const char* key);
/* a file read and parsed alone (no INF folder search), NULL with the last error set (a syntax error: its line number
   in *errline when errline is not NULL, else 0) */
inf_file* inf_load(const char* path);
inf_file* inf_load_ex(const char* path, UINT* errline);
/* the same, but a file with a syntax error is returned too (synerr/synline set): Windows 98 SE checks the style
   before the syntax, and lists such files by their style */
inf_file* inf_read(const char* path);
HINF inf_open(PCSTR FileName, PCSTR InfClass, DWORD InfStyle, PUINT ErrorLine, BOOL utf16);
void inf_free(inf_file* f);
/* fill the directory IDs of SetupSetDirectoryId into the lines that name them */
void inf_dirids(inf_file* f);

HINF WINAPI x95_SetupOpenInfFileA(PCSTR FileName, PCSTR InfClass, DWORD InfStyle, PUINT ErrorLine);
void WINAPI x95_SetupCloseInfFile(HINF InfHandle);

/* directories (spinf.c) */
BOOL dirid_path(inf_file* f, DWORD id, char* out, DWORD size);
BOOL target_dir(inf_file* f, const char* section, char* out, DWORD size);
BOOL source_location(inf_file* f, const char* file, UINT* id, char* subdir, DWORD size);
BOOL source_info(inf_file* f, UINT id, DWORD what, char* out, DWORD size);
void path_cat(char* path, const char* more, DWORD size);
DWORD decompress_or_copy(const char* src, const char* dst, UINT* type);
DWORD compression_info(const char* src, char* actual, DWORD* srcsize, DWORD* dstsize, UINT* type);
DWORD cr_to_error(CONFIGRET cr, DWORD def);

/* registry directives of an install section (spqueue.c), used by SetupDiCreateDevRegKey too */
BOOL do_registry(inf_file* f, const char* section, HKEY hkr);

#endif
