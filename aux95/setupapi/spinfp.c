/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SETUPAPI.DLL for Windows 95: INF files - SetupOpenInfFile, SetupOpenAppendInfFile and the line/field functions,
 *  following the INF syntax (sections, keys, comma-separated fields, quotes, line continuation, %strings% from
 *  [Strings], %dirid% directories) with Windows 98's parsing quirks.
 */
#include "spint.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/******************************** INF files ********************************/

#define INF_MAGIC 0x46494E39    /* "9NIF" */
#define SUB_MAGIC 0x42554E39    /* "9NUB" */

/* An appended file's lines join the first file's sections, but (as in Windows 98 SE, measured) a context of one
   of its lines carries a handle of that file as CurrentInf (not the HINF) and the line's number within that file's
   part of the section. That handle is an inf_sub; the functions that take a context accept it. */
struct inf_sub { DWORD magic; inf_file* f; int file; };

inf_file* to_inf(HINF h)
{
	inf_file* f = (inf_file*) h;
	if (!f || h == INVALID_HANDLE_VALUE || IsBadReadPtr(f, sizeof(DWORD)))
		return NULL;
	if (f->magic == SUB_MAGIC && !IsBadReadPtr(f, sizeof(struct inf_sub)))
		f = ((struct inf_sub*) h)->f;
	if (IsBadReadPtr(f, sizeof(*f)) || f->magic != INF_MAGIC)
		return NULL;
	return f;
}

/* the file a context's CurrentInf names: 0 the first, else the appended one's index */
static int ctx_file(PVOID cur)
{
	struct inf_sub* u = (struct inf_sub*) cur;
	return u && u->magic == SUB_MAGIC ? u->file : 0;
}

/* a context for line gi of section sec */
static void make_ctx(inf_file* f, int sec, int gi, PINFCONTEXT c)
{
	int k = f->sec[sec].lines[gi].file, j, n = 0;
	for (j = 0 ; j < gi ; j++)
		if (f->sec[sec].lines[j].file == k)
			n++;
	c->Inf = (PVOID) f;
	c->CurrentInf = k && f->subs && f->subs[k] ? (PVOID) f->subs[k] : (PVOID) f;
	c->Section = sec;
	c->Line = n;
}

/* the index in the joined section of the line a context names, -1 if none */
static int ctx_index(inf_file* f, PINFCONTEXT c)
{
	int k = ctx_file(c->CurrentInf), j, n = 0;
	if ((int) c->Section < 0 || (int) c->Section >= f->n)
		return -1;
	for (j = 0 ; j < f->sec[c->Section].n ; j++)
		if (f->sec[c->Section].lines[j].file == k && n++ == (int) c->Line)
			return j;
	return -1;
}

inf_section* find_section(inf_file* f, const char* name)
{
	int i;
	for (i = 0 ; i < f->n ; i++)
		if (!lstrcmpiA(f->sec[i].name, name))
			return &f->sec[i];
	return NULL;
}

static inf_section* add_section(inf_file* f, const char* name)
{
	inf_section* s = find_section(f, name);
	if (s)
		return s;                                   /* sections of the same name are one section */
	if (f->n == f->cap)
	{
		int c = f->cap ? f->cap * 2 : 16;
		void* p = xrealloc(f->sec, c * sizeof(inf_section));
		if (!p)
			return NULL;
		f->sec = (inf_section*) p;
		f->cap = c;
	}
	s = &f->sec[f->n++];
	memset(s, 0, sizeof(*s));
	s->name = xstrdup(name);
	return s;
}

/* one raw field: trimmed, quotes removed ("" inside quotes is a quote) */
static char* clean_field(const char* b, const char* e)
{
	char* r = (char*) xalloc(e - b + 1);
	int o = 0;
	BOOL q = FALSE;
	while (b < e && (*b == ' ' || *b == '\t'))
		b++;
	while (e > b && (e[-1] == ' ' || e[-1] == '\t'))
		e--;
	for ( ; b < e ; b++)
	{
		if (*b == '"')
		{
			if (q && b + 1 < e && b[1] == '"')
			{
				r[o++] = '"';
				b++;
			}
			else
				q = !q;
			continue;
		}
		r[o++] = *b;
	}
	r[o] = 0;
	return r;
}

static void add_line(inf_section* s, char* text)
{
	inf_line* l;
	char *p, *eq = NULL, *start;
	BOOL q = FALSE;
	if (!s)
		return;
	/* a key only when the "=" comes before the first comma: "49000,49001=Dir,5" has none, its fields are 49000,
	   49001=Dir and 5 (Windows 98 SE, measured with verify/k98inf.c; Media Player 7.1's setup reads such lines) */
	for (p = text ; *p ; p++)
	{
		if (*p == '"')
			q = !q;
		else if (*p == ',' && !q)
			break;
		else if (*p == '=' && !q)
		{
			eq = p;
			break;
		}
	}
	if (s->n == s->cap)
	{
		int c = s->cap ? s->cap * 2 : 16;
		void* np = xrealloc(s->lines, c * sizeof(inf_line));
		if (!np)
			return;
		s->lines = (inf_line*) np;
		s->cap = c;
	}
	l = &s->lines[s->n++];
	memset(l, 0, sizeof(*l));
	if (eq)
		l->key = clean_field(text, eq);
	start = eq ? eq + 1 : text;
	q = FALSE;
	for (p = start ; ; p++)
	{
		if (*p == '"')
			q = !q;
		if ((*p == ',' && !q) || !*p)
		{
			char** nf = (char**) xrealloc(l->fields, (l->nfields + 1) * sizeof(char*));
			if (!nf)
				return;
			l->fields = nf;
			l->fields[l->nfields++] = clean_field(start, p);
			if (!*p)
				break;
			start = p + 1;
		}
	}
	/* a line "key =" with nothing after it has one empty field; a line of only spaces has none. A line of one value is
	   its own key: found by it, field 0 is the value (Windows 98 SE, measured) */
	if (!l->key && l->nfields == 1)
		l->key = xstrdup(l->fields[0]);
}

/* %name% from [Strings]; %% is a percent sign; %<number>% not in [Strings] is that directory ID's path. A path that
   ends in a backslash (a drive's root) loses it before another one. An ID of SetupSetDirectoryId that is not set stays
   as it is until the first one is set, then it is empty (Windows 98 SE, measured). *user: the text names such an ID */
static char* substitute(inf_file* f, const char* s, BOOL* user)
{
	inf_section* str = find_section(f, "Strings");
	char out[4096];
	int o = 0;
	while (*s && o < (int) sizeof(out) - 1)
	{
		if (*s == '%')
		{
			const char* e = strchr(s + 1, '%');
			if (e == s + 1)
			{
				out[o++] = '%';
				s += 2;
				continue;
			}
			if (e)
			{
				char name[256], dir[MAX_PATH];
				int i, found = 0;
				lstrcpynA(name, s + 1, min(e - s, (int) sizeof(name)));
				for (i = 0 ; str && i < str->n ; i++)
					if (str->lines[i].key && !lstrcmpiA(str->lines[i].key, name) && str->lines[i].nfields)
					{
						const char* v = str->lines[i].fields[0];
						while (*v && o < (int) sizeof(out) - 1)
							out[o++] = *v++;
						found = 1;
						break;
					}
				if (!found && name[0] >= '0' && name[0] <= '9')
				{
					char* end;
					DWORD id = strtoul(name, &end, 10);
					BOOL own = !*end && id >= DIRID_USER && id != (DWORD) DIRID_ABSOLUTE;
					if (own && user)
						*user = TRUE;
					if (!*end && (dirid_path(f, id, dir, sizeof(dir)) || (own && f->dirset)))
					{
						const char* v = dir;
						int n = lstrlenA(dir);
						if (n && dir[n - 1] == '\\' && e[1] == '\\')
							dir[n - 1] = 0;
						while (*v && o < (int) sizeof(out) - 1)
							out[o++] = *v++;
						found = 1;
					}
				}
				if (found)
				{
					s = e + 1;
					continue;
				}
			}
		}
		out[o++] = *s++;
	}
	out[o] = 0;
	return xstrdup(out);
}

/* f->synerr and f->synline (1-based) for the first syntax error Windows 98 SE refuses (measured): a line before the
   first section (ERROR_EXPECTED_SECTION_NAME), a section line without "]" (ERROR_BAD_SECTION_NAME_LINE). Such lines
   are skipped and the rest is read, so the file's style is known. */
static void syntax_error(inf_file* f, DWORD err, UINT line)
{
	if (!f->synerr)
	{
		f->synerr = err;
		f->synline = line;
	}
}

static void parse_inf(inf_file* f, char* text)
{
	inf_section* cur = NULL;
	char* p = text;
	char line[8192];
	const char* sig;
	int i, j, k;
	UINT lineno = 1, start;
	/* only LF ends a line, a CR anywhere is dropped (Windows 98 SE and 95's 4.00, verify/k98infcr.c): the INF inside IE 6's
	   shdoc401.dll continues lines with "\" CR CR LF */
	char* w = text;
	for ( ; *p ; p++)
		if (*p != '\r')
			*w++ = *p;
	*w = 0;
	p = text;
	while (*p)
	{
		/* one logical line: comments cut, a trailing backslash continues it */
		int o = 0;
		BOOL q = FALSE, more;
		start = lineno;
		do
		{
			BOOL comment = FALSE;
			more = FALSE;
			while (*p && *p != '\n' && *p != '\r')
			{
				if (*p == '"')
					q = !q;
				if (*p == ';' && !q)
					comment = TRUE;
				if (!comment && o < (int) sizeof(line) - 1)
					line[o++] = *p;
				p++;
			}
			while (o > 0 && (line[o - 1] == ' ' || line[o - 1] == '\t'))
				o--;
			if (o > 0 && line[o - 1] == '\\' && !q)
			{
				/* a continued line joins the next one with no space between (as Windows 98) */
				o--;
				while (o > 0 && (line[o - 1] == ' ' || line[o - 1] == '\t'))
					o--;
				more = TRUE;
			}
			if (*p == '\r' || *p == '\n')
				lineno++;
			if (*p == '\r')
				p++;
			if (*p == '\n')
				p++;
			if (more)
				while (*p == ' ' || *p == '\t')
					p++;
		}
		while (more && *p);
		line[o] = 0;
		{
			char* t = line;
			while (*t == ' ' || *t == '\t')
				t++;
			if (!*t)
				continue;
			if (*t == '[')
			{
				char* e = strchr(t, ']');
				char* name;
				if (!e)
				{
					syntax_error(f, ERROR_BAD_SECTION_NAME_LINE, start);
					continue;
				}
				*e = 0;
				name = clean_field(t + 1, e);
				cur = add_section(f, name);
				xfree(name);
				continue;
			}
			if (!cur)
			{
				syntax_error(f, ERROR_EXPECTED_SECTION_NAME, start);
				continue;
			}
			add_line(cur, t);
		}
	}
	/* substitute strings everywhere but in [Strings] */
	for (i = 0 ; i < f->n ; i++)
	{
		if (!lstrcmpiA(f->sec[i].name, "Strings"))
			continue;
		for (j = 0 ; j < f->sec[i].n ; j++)
		{
			inf_line* l = &f->sec[i].lines[j];
			BOOL user = FALSE;
			char* key = l->key ? substitute(f, l->key, &user) : NULL;
			char** raw = (char**) xalloc((l->nfields + 1) * sizeof(char*));
			if (raw)
				raw[0] = l->key;
			else
				xfree(l->key);
			l->key = key;
			for (k = 0 ; k < l->nfields ; k++)
			{
				char* n = substitute(f, l->fields[k], &user);
				if (raw)
					raw[k + 1] = l->fields[k];
				else
					xfree(l->fields[k]);
				l->fields[k] = n;
			}
			if (user)
				l->raw = raw;
			else if (raw)
			{
				for (k = 0 ; k <= l->nfields ; k++)
					xfree(raw[k]);
				xfree(raw);
			}
		}
	}
	/* a Windows 95 / NT 4 style INF has [Version] with one of these signatures */
	sig = inf_value(f, "Version", "Signature");
	f->style = (sig && (!lstrcmpiA(sig, "$Chicago$") || !lstrcmpiA(sig, "$Windows NT$") || !lstrcmpiA(sig, "$Windows 95$"))) ?
			INF_STYLE_WIN4 : INF_STYLE_OLDNT;
}

void inf_dirids(inf_file* f)
{
	int i, j, k;
	for (i = 0 ; i < f->n ; i++)
		for (j = 0 ; j < f->sec[i].n ; j++)
		{
			inf_line* l = &f->sec[i].lines[j];
			if (!l->raw)
				continue;
			if (l->raw[0])
			{
				xfree(l->key);
				l->key = substitute(f, l->raw[0], NULL);
			}
			for (k = 0 ; k < l->nfields ; k++)
			{
				xfree(l->fields[k]);
				l->fields[k] = substitute(f, l->raw[k + 1], NULL);
			}
		}
}

void inf_free(inf_file* f)
{
	int i, j, k;
	for (i = 0 ; i < f->n ; i++)
	{
		for (j = 0 ; j < f->sec[i].n ; j++)
		{
			for (k = 0 ; k < f->sec[i].lines[j].nfields ; k++)
				xfree(f->sec[i].lines[j].fields[k]);
			xfree(f->sec[i].lines[j].fields);
			xfree(f->sec[i].lines[j].key);
			if (f->sec[i].lines[j].raw)
			{
				for (k = 0 ; k <= f->sec[i].lines[j].nfields ; k++)
					xfree(f->sec[i].lines[j].raw[k]);
				xfree(f->sec[i].lines[j].raw);
			}
		}
		xfree(f->sec[i].lines);
		xfree(f->sec[i].name);
	}
	xfree(f->sec);
	for (i = 0 ; i < f->nfiles ; i++)
	{
		xfree(f->files[i]);
		if (f->subs && f->subs[i])
		{
			f->subs[i]->magic = 0;
			xfree(f->subs[i]);
		}
	}
	xfree(f->files);
	xfree(f->subs);
	for (i = 0 ; i < f->ndirids ; i++)
		xfree(f->dirids[i].path);
	xfree(f->dirids);
	f->magic = 0;
	xfree(f);
}

const char* inf_value(inf_file* f, const char* section, const char* key)
{
	inf_section* s = find_section(f, section);
	int i;
	for (i = 0 ; s && i < s->n ; i++)
		if (s->lines[i].key && !lstrcmpiA(s->lines[i].key, key) && s->lines[i].nfields)
			return s->lines[i].fields[0];
	return NULL;
}

/* read and parse one file; NULL with CreateFile's error when it cannot be opened, ERROR_FILE_INVALID for an empty
   file (Windows 98 SE, measured) */
static inf_file* inf_read_ex(const char* path, BOOL utf16)
{
	HANDLE h;
	DWORD size, got;
	char *text, full[MAX_PATH], *fp;
	inf_file* f;
	h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return NULL;
	size = GetFileSize(h, NULL);
	if (!size)
	{
		CloseHandle(h);
		SetLastError(ERROR_FILE_INVALID);
		return NULL;
	}
	text = (char*) xalloc(size + 2);
	f = (inf_file*) xalloc(sizeof(inf_file));
	if (!text || !f || !ReadFile(h, text, size, &got, NULL))
	{
		CloseHandle(h);
		xfree(text);
		xfree(f);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	CloseHandle(h);
	text[got] = 0;
	if (utf16 && got >= 2 && (BYTE) text[0] == 0xFF && (BYTE) text[1] == 0xFE)
	{
		/* a file in UTF-16, for SetupOpenInfFileW */
		int n = WideCharToMultiByte(CP_ACP, 0, (WCHAR*) (text + 2), (got - 2) / 2, NULL, 0, NULL, NULL);
		char* a = (char*) xalloc(n + 2);
		if (!a)
		{
			xfree(text);
			xfree(f);
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return NULL;
		}
		WideCharToMultiByte(CP_ACP, 0, (WCHAR*) (text + 2), (got - 2) / 2, a, n, NULL, NULL);
		xfree(text);
		text = a;
		got = n;
		text[got] = 0;
	}
	{
		/* Ctrl+Z ends the text (Windows 98 SE reads a file of only that as empty, measured) */
		char* z = (char*) memchr(text, 0x1A, got);
		if (z)
			*z = 0;
	}
	if (!GetFullPathNameA(path, sizeof(full), full, &fp))
		lstrcpynA(full, path, sizeof(full));
	f->magic = INF_MAGIC;
	f->files = (char**) xalloc(sizeof(char*));
	f->files[0] = xstrdup(full);
	f->nfiles = 1;
	f->path = f->files[0];
	parse_inf(f, text);
	xfree(text);
	return f;
}

inf_file* inf_read(const char* path)
{
	return inf_read_ex(path, FALSE);
}

/* as inf_read, and a syntax error fails (its line in *errline) */
inf_file* inf_load_ex(const char* path, UINT* errline)
{
	inf_file* f = inf_read(path);
	if (errline)
		*errline = 0;
	if (f && f->synerr)
	{
		DWORD e = f->synerr;
		if (errline)
			*errline = f->synline;
		inf_free(f);
		SetLastError(e);
		return NULL;
	}
	return f;
}

inf_file* inf_load(const char* path)
{
	return inf_load_ex(path, NULL);
}

/* a plain name is looked for in the INF folder */
static void inf_search(PCSTR FileName, char* path)
{
	if (!strchr(FileName, '\\') && !strchr(FileName, ':') && GetFileAttributesA(FileName) == 0xFFFFFFFF)
	{
		GetWindowsDirectoryA(path, MAX_PATH - 16 - lstrlenA(FileName));
		lstrcatA(path, "\\INF\\");
		lstrcatA(path, FileName);
	}
	else
		lstrcpynA(path, FileName, MAX_PATH);
}

X95 HINF WINAPI x95_SetupOpenInfFileA(PCSTR FileName, PCSTR InfClass, DWORD InfStyle, PUINT ErrorLine)
{
	return inf_open(FileName, InfClass, InfStyle, ErrorLine, FALSE);
}

HINF inf_open(PCSTR FileName, PCSTR InfClass, DWORD InfStyle, PUINT ErrorLine, BOOL utf16)
{
	char path[MAX_PATH];
	inf_file* f;
	UINT el;
	/* Windows 98 SE (measured): *ErrorLine is written only when the call fails (0, or a syntax error's line) */
	if (!FileName)
	{
		if (ErrorLine)
			*ErrorLine = 0;
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	inf_search(FileName, path);
	if (!(f = inf_read_ex(path, utf16)))
	{
		if (ErrorLine)
			*ErrorLine = 0;
		return INVALID_HANDLE_VALUE;
	}
	/* a file of another style than asked for is refused (a [Version] signature makes it WIN4, else OLDNT), before
	   syntax errors are reported */
	el = 0;
	if (!(f->style & InfStyle) || f->synerr)
	{
		DWORD e = (f->style & InfStyle) ? f->synerr : ERROR_WRONG_INF_STYLE;
		if (e != ERROR_WRONG_INF_STYLE)
			el = f->synline;
		inf_free(f);
		if (ErrorLine)
			*ErrorLine = el;
		SetLastError(e);
		return INVALID_HANDLE_VALUE;
	}
	if (InfClass && *InfClass)
	{
		/* the file must be of that class ([Version] Class=) */
		inf_section* v = find_section(f, "Version");
		int i;
		BOOL ok = FALSE;
		for (i = 0 ; v && i < v->n ; i++)
			if (v->lines[i].key && !lstrcmpiA(v->lines[i].key, "Class") && v->lines[i].nfields &&
					!lstrcmpiA(v->lines[i].fields[0], InfClass))
				ok = TRUE;
		if (!ok)
		{
			inf_free(f);
			if (ErrorLine)
				*ErrorLine = 0;
			SetLastError(ERROR_CLASS_MISMATCH);
			return INVALID_HANDLE_VALUE;
		}
	}
	return (HINF) f;
}

/* appending: the other file is parsed alone (its own [Strings]) and its sections join the first file's - a
   section both have continues with the appended file's lines, so lookups, line counts and line indexes run over
   all files in the order they were opened, as documented for appended INF files */
static BOOL append_file(inf_file* f, const char* name, PUINT ErrorLine)
{
	char path[MAX_PATH], *p;
	inf_file* a;
	int i, j;
	/* a plain name: the first file's folder, else where SetupOpenInfFile looks */
	path[0] = 0;
	if (!strchr(name, '\\') && !strchr(name, ':') && f->path && lstrlenA(f->path) + lstrlenA(name) < MAX_PATH)
	{
		lstrcpyA(path, f->path);
		if ((p = strrchr(path, '\\')))
			lstrcpyA(p + 1, name);
		if (GetFileAttributesA(path) == 0xFFFFFFFF)
			path[0] = 0;
	}
	if (!path[0])
		inf_search(name, path);
	if (!(a = inf_read(path)))
		return FALSE;
	if (a->style != INF_STYLE_WIN4 || a->synerr)
	{
		/* Windows 98 SE appends only WIN4 files (measured); then syntax errors */
		DWORD e = a->style != INF_STYLE_WIN4 ? ERROR_WRONG_INF_STYLE : a->synerr;
		if (ErrorLine && e != ERROR_WRONG_INF_STYLE)
			*ErrorLine = a->synline;
		inf_free(a);
		SetLastError(e);
		return FALSE;
	}
	for (i = 0 ; i < a->n ; i++)
	{
		inf_section* s = add_section(f, a->sec[i].name);
		if (!s)
			break;
		for (j = 0 ; j < a->sec[i].n ; j++)
		{
			if (s->n == s->cap)
			{
				int c = s->cap ? s->cap * 2 : 16;
				void* np = xrealloc(s->lines, c * sizeof(inf_line));
				if (!np)
					break;
				s->lines = (inf_line*) np;
				s->cap = c;
			}
			s->lines[s->n] = a->sec[i].lines[j];
			s->lines[s->n++].file = f->nfiles;
		}
		a->sec[i].n = 0;              /* the lines moved */
	}
	f->files = (char**) xrealloc(f->files, (f->nfiles + 1) * sizeof(char*));
	f->subs = (struct inf_sub**) xrealloc(f->subs, (f->nfiles + 1) * sizeof(struct inf_sub*));
	if (f->subs && (f->subs[f->nfiles] = (struct inf_sub*) xalloc(sizeof(struct inf_sub))))
	{
		f->subs[f->nfiles]->magic = SUB_MAGIC;
		f->subs[f->nfiles]->f = f;
		f->subs[f->nfiles]->file = f->nfiles;
	}
	f->files[f->nfiles++] = xstrdup(a->path);
	f->path = f->files[0];
	inf_free(a);
	return TRUE;
}

X95 BOOL WINAPI x95_SetupOpenAppendInfFileA(PCSTR FileName, HINF InfHandle, PUINT ErrorLine)
{
	inf_file* f = to_inf(InfHandle);
	if (ErrorLine)
		*ErrorLine = 0;
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (f->style != INF_STYLE_WIN4)
	{
		/* nothing is appended to an old-style INF (Windows 98 SE, measured) */
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!FileName)
	{
		/* the LayoutFile entries of [Version] */
		inf_section* v = find_section(f, "Version");
		int i, k, n = v ? v->n : 0;
		BOOL any = FALSE;
		for (i = 0 ; i < n ; i++)
		{
			inf_line* l = &v->lines[i];
			if (!l->key || lstrcmpiA(l->key, "LayoutFile"))
				continue;
			for (k = 0 ; k < l->nfields ; k++)
			{
				char name[MAX_PATH];
				lstrcpynA(name, l->fields[k], sizeof(name));
				if (!append_file(f, name, ErrorLine))
					return FALSE;
				any = TRUE;
				v = find_section(f, "Version");     /* appending may move the sections */
				l = &v->lines[i];
			}
		}
		if (!any)
		{
			SetLastError(ERROR_LINE_NOT_FOUND);
			return FALSE;
		}
		SetLastError(NO_ERROR);
		return TRUE;
	}
	if (!append_file(f, FileName, ErrorLine))
		return FALSE;
	SetLastError(NO_ERROR);
	return TRUE;
}

X95 void WINAPI x95_SetupCloseInfFile(HINF InfHandle)
{
	inf_file* f = to_inf(InfHandle);
	if (f)
		inf_free(f);
}

/* INFCONTEXT: Inf, CurrentInf, Section (index), Line (index) */
inf_line* ctx_line(PINFCONTEXT c)
{
	inf_file* f = c ? to_inf(c->CurrentInf) : NULL;
	int i = f ? ctx_index(f, c) : -1;
	return i < 0 ? NULL : &f->sec[c->Section].lines[i];
}

static BOOL find_line(inf_file* f, int sec, int from, const char* key, PINFCONTEXT c)
{
	int i;
	if (sec < 0)
	{
		SetLastError(ERROR_LINE_NOT_FOUND);       /* also for a missing section (as Windows 98) */
		return FALSE;
	}
	for (i = from ; i < f->sec[sec].n ; i++)
		if (!key || (f->sec[sec].lines[i].key && !lstrcmpiA(f->sec[sec].lines[i].key, key)))
		{
			make_ctx(f, sec, i, c);
			SetLastError(NO_ERROR);          /* as Windows 98 SE */
			return TRUE;
		}
	SetLastError(ERROR_LINE_NOT_FOUND);
	return FALSE;
}

int section_index(inf_file* f, const char* name)
{
	inf_section* s = name ? find_section(f, name) : NULL;
	return s ? (int) (s - f->sec) : -1;
}

X95 BOOL WINAPI x95_SetupFindFirstLineA(HINF InfHandle, PCSTR Section, PCSTR Key, PINFCONTEXT Context)
{
	inf_file* f = to_inf(InfHandle);
	INFCONTEXT c;
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);     /* as Windows 98 SE */
		return FALSE;
	}
	/* Windows 98 SE (measured): a found line with a NULL context is TRUE with NO_ERROR, nothing written */
	if (!Context)
	{
		if (!find_line(f, section_index(f, Section), 0, Key, &c))
			return FALSE;
		SetLastError(NO_ERROR);
		return TRUE;
	}
	return find_line(f, section_index(f, Section), 0, Key, Context);
}

X95 BOOL WINAPI x95_SetupFindNextLine(PINFCONTEXT ContextIn, PINFCONTEXT ContextOut)
{
	inf_file* f = ContextIn ? to_inf(ContextIn->CurrentInf) : NULL;
	INFCONTEXT c;
	if (!f || !ContextOut)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (ctx_index(f, ContextIn) < 0)
	{
		SetLastError(ERROR_LINE_NOT_FOUND);
		return FALSE;
	}
	if (!find_line(f, ContextIn->Section, ctx_index(f, ContextIn) + 1, NULL, &c))
		return FALSE;
	*ContextOut = c;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupFindNextMatchLineA(PINFCONTEXT ContextIn, PCSTR Key, PINFCONTEXT ContextOut)
{
	inf_file* f = ContextIn ? to_inf(ContextIn->CurrentInf) : NULL;
	INFCONTEXT c;
	if (!f || !ContextOut)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (ctx_index(f, ContextIn) < 0)
	{
		SetLastError(ERROR_LINE_NOT_FOUND);
		return FALSE;
	}
	if (!find_line(f, ContextIn->Section, ctx_index(f, ContextIn) + 1, Key, &c))
		return FALSE;
	*ContextOut = c;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupGetLineByIndexA(HINF InfHandle, PCSTR Section, DWORD Index, PINFCONTEXT Context)
{
	inf_file* f = to_inf(InfHandle);
	int s;
	if (!f || !Context)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	s = section_index(f, Section);
	if (s < 0)
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return FALSE;
	}
	if ((int) Index >= f->sec[s].n)
	{
		SetLastError(ERROR_LINE_NOT_FOUND);
		return FALSE;
	}
	make_ctx(f, s, Index, Context);
	SetLastError(NO_ERROR);                  /* as Windows 98 SE */
	return TRUE;
}

X95 LONG WINAPI x95_SetupGetLineCountA(HINF InfHandle, PCSTR Section)
{
	inf_file* f = to_inf(InfHandle);
	int s;
	if (!f)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return -1;
	}
	s = section_index(f, Section);
	if (s < 0)
	{
		SetLastError(ERROR_SECTION_NOT_FOUND);
		return -1;
	}
	SetLastError(NO_ERROR);                  /* as Windows 98 SE */
	return f->sec[s].n;
}

/* a context that names no open INF (NULL among them): ERROR_INVALID_HANDLE (Windows 98 SE, measured with NULL) */
static BOOL ctx_inf_ok(PINFCONTEXT c)
{
	return c && to_inf(c->CurrentInf);
}

X95 DWORD WINAPI x95_SetupGetFieldCount(PINFCONTEXT Context)
{
	inf_line* l = ctx_line(Context);
	if (!l)
	{
		SetLastError(ctx_inf_ok(Context) ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE);
		return 0;
	}
	return l->nfields;
}

/* field 0 is the key; a line without a key has none (as Windows 98) */
const char* line_field(inf_line* l, DWORD i)
{
	if (!i)
		return l->key;
	return (int) i <= l->nfields ? l->fields[i - 1] : NULL;
}

X95 BOOL WINAPI x95_SetupGetStringFieldA(PINFCONTEXT Context, DWORD FieldIndex, PSTR ReturnBuffer, DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	inf_line* l = ctx_line(Context);
	const char* s = l ? line_field(l, FieldIndex) : NULL;
	if (!s)
	{
		/* a field past the end and no context: FALSE with NO_ERROR (Windows 98 SE, measured) */
		SetLastError(NO_ERROR);
		return FALSE;
	}
	return outq_a(s, ReturnBuffer, ReturnBufferSize, RequiredSize, FALSE);
}

X95 BOOL WINAPI x95_SetupGetIntField(PINFCONTEXT Context, DWORD FieldIndex, PINT IntegerValue)
{
	inf_line* l = ctx_line(Context);
	const char* s = l ? line_field(l, FieldIndex) : NULL;
	char* end;
	long v;
	if (!s || !IntegerValue)
	{
		SetLastError(l || ctx_inf_ok(Context) ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE);
		return FALSE;
	}
	/* decimal, or hex with 0x: "077" is 77 (as Windows 98) */
	{
		const char* t = s;
		int neg = 0;
		if (*t == '-' || *t == '+')
			neg = *t++ == '-';
		if (t[0] == '0' && (t[1] == 'x' || t[1] == 'X'))
			v = (long) strtoul(t + 2, &end, 16);
		else
			v = strtol(t, &end, 10);
		if (end == t + (t[0] == '0' && (t[1] | 0x20) == 'x' ? 2 : 0))
			end = (char*) s;
		if (neg)
			v = -v;
	}
	if (end == s || *end)
	{
		SetLastError(ERROR_INVALID_DATA);
		return FALSE;
	}
	*IntegerValue = (INT) v;
	SetLastError(NO_ERROR);
	return TRUE;
}

static BOOL line_text(PINFCONTEXT c, HINF inf, const char* sec, const char* key, char* out, DWORD size)
{
	INFCONTEXT tmp;
	inf_line* l;
	int i, o = 0;
	if (!c && (!inf || !sec))
	{
		SetLastError(ERROR_INVALID_PARAMETER);      /* as Windows 98 SE */
		return FALSE;
	}
	if (!c)
	{
		if (!x95_SetupFindFirstLineA(inf, sec, key, &tmp))
			return FALSE;
		c = &tmp;
	}
	if (!(l = ctx_line(c)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	out[0] = 0;
	for (i = 0 ; i < l->nfields ; i++)
	{
		int n = lstrlenA(l->fields[i]);
		if (o + n + 2 >= (int) size)
			break;
		if (i)
			out[o++] = ',';
		memcpy(out + o, l->fields[i], n + 1);
		o += n;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetupGetLineTextA(PINFCONTEXT Context, HINF InfHandle, PCSTR Section, PCSTR Key, PSTR ReturnBuffer,
		DWORD ReturnBufferSize, PDWORD RequiredSize)
{
	char t[4096];
	if (!line_text(Context, InfHandle, Section, Key, t, sizeof(t)))
		return FALSE;
	/* the error code stays for a context, a line looked up by section and key clears it (Windows 98 SE, measured) */
	return outq_a(t, ReturnBuffer, ReturnBufferSize, RequiredSize, Context != NULL);
}

X95 BOOL WINAPI x95_SetupGetMultiSzFieldA(PINFCONTEXT Context, DWORD FieldIndex, PSTR ReturnBuffer, DWORD ReturnBufferSize, LPDWORD RequiredSize)
{
	inf_line* l = ctx_line(Context);
	DWORD n = 1, i;
	if (!l || !FieldIndex)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	for (i = FieldIndex ; (int) i <= l->nfields ; i++)
		n += lstrlenA(l->fields[i - 1]) + 1;
	if (RequiredSize)
		*RequiredSize = n;
	if (!ReturnBuffer)
		return TRUE;                /* the size only; the error code stays (Windows 98 SE, measured) */
	if (ReturnBufferSize < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	n = 0;
	for (i = FieldIndex ; (int) i <= l->nfields ; i++)
	{
		lstrcpyA(ReturnBuffer + n, l->fields[i - 1]);
		n += lstrlenA(l->fields[i - 1]) + 1;
	}
	ReturnBuffer[n] = 0;
	return TRUE;
}

X95 BOOL WINAPI x95_SetupGetBinaryField(PINFCONTEXT Context, DWORD FieldIndex, PBYTE ReturnBuffer, DWORD ReturnBufferSize, LPDWORD RequiredSize)
{
	inf_line* l = ctx_line(Context);
	DWORD n, i;
	if (!l || !FieldIndex)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	n = (int) FieldIndex <= l->nfields ? l->nfields - FieldIndex + 1 : 0;
	if (RequiredSize)
		*RequiredSize = n;
	if (!ReturnBuffer)
		return TRUE;                /* the size only; the error code stays (Windows 98 SE, measured) */
	if (ReturnBufferSize < n)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	for (i = 0 ; i < n ; i++)
	{
		char* end;
		unsigned long v = strtoul(l->fields[FieldIndex - 1 + i], &end, 16);
		if (*end || v > 255)
		{
			SetLastError(ERROR_INVALID_DATA);
			return FALSE;
		}
		ReturnBuffer[i] = (BYTE) v;
	}
	return TRUE;                    /* the error code stays (Windows 98 SE, measured) */
}

