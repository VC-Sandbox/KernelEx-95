/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Build-machine check of CABINET.DLL's FDI and FCI (aux95/cabinet):
 *   cabtest OUTDIR CAB...      extracts each cabinet (and the rest of its set) with the FDI interface and prints
 *                              every file with its size;
 *   cabtest -c CAB COMP RESERVE FILE...   makes a cabinet with the FCI interface (COMP: the TCOMP value, e.g. 0
 *                              none, 1 MSZIP, 0x1503 LZX 21, 0x1572 Quantum 7/21; a new folder every 4 files;
 *                              RESERVE bytes reserved in each structure);
 *   cabtest -r WORKDIR FILE... round trip: for every compression type (none, MSZIP, LZX windows 15..21, Quantum
 *                              memory 10..21 and levels 1..7) FCI makes a cabinet of all the files, then FDI, 7-Zip
 *                              (7z, when installed) and libmspack (libmspack.so.0 through dlopen, when installed)
 *                              extract it and every file must come back byte for byte; then FDITruncateCabinet
 *                              is checked the same way. Exit code 0 only when everything matched;
 *   cabtest -x NAME CAB        prints the cabinet as a C string constant NAME (for verify/k98cab.c).
 *  cc -O2 -Iaux95/cabinet -o cabtest tools/cabtest.c aux95/cabinet/{fdi,fci,mszip,lzx,lzxc,qtmc,quantum,lzmatch}.c -ldl
 */
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <time.h>
#include <sys/stat.h>
#include "k95fdi.h"

static char outdir[512], next_cab[256], cabdir[512], tmpdir[512] = "/tmp";
static int nfiles, nerr, quiet;

static void* m_alloc(ULONG n) { return malloc(n); }
static void m_free(void* p) { free(p); }
static INT_PTR f_open(char* name, int oflag, int pmode)
{
	int fl = (oflag & 3) == 0 ? O_RDONLY : (oflag & 3) == 1 ? O_WRONLY : O_RDWR;
	if (oflag & 0x100) fl |= O_CREAT;
	if (oflag & 0x200) fl |= O_TRUNC;
	return open(name, fl, 0644);
}
static UINT f_read(INT_PTR h, void* p, UINT n) { return (UINT) read((int) h, p, n); }
static UINT f_write(INT_PTR h, void* p, UINT n) { return (UINT) write((int) h, p, n); }
static int f_close(INT_PTR h) { return close((int) h); }
static long f_seek(INT_PTR h, long d, int t) { return (long) lseek((int) h, d, t); }

static INT_PTR note(int type, k95_FDINOTIFICATION* n)
{
	char path[1024], *p;
	switch (type)
	{
	case fdintCABINET_INFO:
		if (!next_cab[0])
			strcpy(next_cab, n->psz1[0] ? n->psz1 : "-");   /* the cabinet FDICopy was started on */
		if (!quiet)
			printf("# cabinet set %u #%u next '%s'\n", n->setID, n->iCabinet, n->psz1);
		return 0;
	case fdintPARTIAL_FILE:
		printf("# partial %s\n", n->psz1);
		return 0;
	case fdintCOPY_FILE:
		snprintf(path, sizeof(path), "%s/%s", outdir, n->psz1);
		for (p = path + strlen(outdir) + 1 ; *p ; p++)
			if (*p == '\\')
			{
				*p = 0;
				mkdir(path, 0755);
				*p = '/';
			}
		return f_open(path, 0x301 | 0x8000, 0);
	case fdintCLOSE_FILE_INFO:
		if (!quiet)
			printf("%s %ld\n", n->psz1, (long) lseek((int) n->hf, 0, SEEK_CUR));
		close((int) n->hf);
		nfiles++;
		return 1;
	case fdintNEXT_CABINET:
		printf("# next cabinet %s (fdie %d)\n", n->psz1, n->fdie);
		return n->fdie ? -1 : 0;
	}
	return 0;
}

static INT_PTR c_open(char* name, int oflag, int pmode, int* err, void* pv) { return f_open(name, oflag, pmode); }
static UINT c_read(INT_PTR h, void* p, UINT n, int* err, void* pv) { return f_read(h, p, n); }
static UINT c_write(INT_PTR h, void* p, UINT n, int* err, void* pv) { return f_write(h, p, n); }
static int c_close(INT_PTR h, int* err, void* pv) { return f_close(h); }
static long c_seek(INT_PTR h, long d, int t, int* err, void* pv) { return f_seek(h, d, t); }
static int c_delete(char* name, int* err, void* pv) { return unlink(name); }
static BOOL c_temp(char* name, int cb, void* pv) { static int n; snprintf(name, cb, "%s/fcitmp%d_%d", tmpdir, (int) getpid(), n++); unlink(name); return 1; }
static int c_placed(k95_CCAB* cc, char* name, long cb, BOOL cont, void* pv) { if (!quiet) printf("placed %s %ld in %s\n", name, cb, cc->szCab); return 0; }
static long c_status(UINT t, ULONG a, ULONG b, void* pv) { if (t == statusCabinet && !quiet) printf("cabinet %lu\n", a); return 0; }
static INT_PTR c_openinfo(char* name, USHORT* d, USHORT* t, USHORT* a, int* err, void* pv)
{
	*d = 0x2d86; *t = 0x6000; *a = 0x20;
	return f_open(name, 0, 0);
}

static int make(int argc, char** argv)
{
	k95_ERF erf;
	k95_CCAB cc;
	HFCI h;
	int i, comp = (int) strtol(argv[3], NULL, 0);
	memset(&cc, 0, sizeof(cc));
	cc.cbReserveCFHeader = cc.cbReserveCFFolder = cc.cbReserveCFData = atoi(argv[4]);
	cc.setID = 1234;
	strcpy(cc.szCab, argv[2]);
	h = k95_FCICreate(&erf, c_placed, m_alloc, m_free, c_open, c_read, c_write, c_close, c_seek, c_delete, c_temp, &cc, NULL);
	if (!h)
		return printf("FCICreate %d\n", erf.erfOper), 1;
	for (i = 5 ; i < argc ; i++)
	{
		char* base = strrchr(argv[i], '/');
		if (!k95_FCIAddFile(h, argv[i], base ? base + 1 : argv[i], 0, NULL, c_status, c_openinfo, (USHORT) comp))
			return printf("FCIAddFile %s %d\n", argv[i], erf.erfOper), 1;
		if ((i - 4) % 4 == 0 && !k95_FCIFlushFolder(h, NULL, c_status))
			return printf("FCIFlushFolder %d\n", erf.erfOper), 1;
	}
	if (!k95_FCIFlushCabinet(h, 0, NULL, c_status))
		return printf("FCIFlushCabinet %d\n", erf.erfOper), 1;
	k95_FCIDestroy(h);
	return 0;
}

/******************************** round trip ********************************/

/* libmspack's CAB decompressor: the part of its public interface (mspack.h, LGPL 2.1) used here */
struct mspack_file_ { struct mspack_file_* next; char* filename; unsigned int length; int attribs; char th, tm, ts, dd, dm;
	int dy; void* folder; unsigned int offset; };
struct mspack_cabinet { struct mspack_cabinet* next; const char* filename; off_t base_offset; unsigned int length;
	void *prevcab, *nextcab; char *prevname, *nextname, *previnfo, *nextinfo; struct mspack_file_* files; void* folders;
	unsigned short set_id, set_index, header_resv; int flags; };
struct mspack_cabd
{
	struct mspack_cabinet* (*open)(struct mspack_cabd* self, const char* filename);
	void (*close)(struct mspack_cabd* self, struct mspack_cabinet* cab);
	void* search;
	void* append;
	void* prepend;
	int (*extract)(struct mspack_cabd* self, struct mspack_file_* file, const char* filename);
	int (*set_param)(struct mspack_cabd* self, int param, int value);
	int (*last_error)(struct mspack_cabd* self);
};
static struct mspack_cabd* (*mspack_create)(void*);
static void (*mspack_destroy)(struct mspack_cabd*);

static u8* load(const char* path, long* size)
{
	FILE* f = fopen(path, "rb");
	u8* p;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	*size = ftell(f);
	fseek(f, 0, SEEK_SET);
	p = (u8*) malloc(*size + 1);
	if (fread(p, 1, *size, f) != (size_t) *size)
	{
		free(p);
		p = NULL;
	}
	fclose(f);
	return p;
}

/* 1 when the two files have the same bytes */
static int same(const char* a, const char* b)
{
	long na, nb;
	u8 *pa = load(a, &na), *pb = load(b, &nb);
	int r = pa && pb && na == nb && !memcmp(pa, pb, na);
	free(pa);
	free(pb);
	return r;
}

static long fsize(const char* path)
{
	struct stat st;
	return stat(path, &st) ? -1 : (long) st.st_size;
}

/* FCI: a cabinet of the files (named f00000.. in it), a new folder every per_folder files */
static int rt_make(const char* cab, int nf, char** files, USHORT comp, int reserve, int per_folder)
{
	k95_ERF erf;
	k95_CCAB cc;
	HFCI h;
	int i;
	const char* slash = strrchr(cab, '/');
	memset(&cc, 0, sizeof(cc));
	cc.cbReserveCFHeader = cc.cbReserveCFFolder = cc.cbReserveCFData = reserve;
	cc.cb = 0x7fffffff;
	cc.setID = 77;
	memcpy(cc.szCabPath, cab, slash - cab + 1);
	strcpy(cc.szCab, slash + 1);
	h = k95_FCICreate(&erf, c_placed, m_alloc, m_free, c_open, c_read, c_write, c_close, c_seek, c_delete, c_temp, &cc,
			NULL);
	if (!h)
		return printf("  FCICreate failed %d\n", erf.erfOper), 0;
	for (i = 0 ; i < nf ; i++)
	{
		char name[32];
		sprintf(name, "f%05d", i);
		if (!k95_FCIAddFile(h, files[i], name, 0, NULL, c_status, c_openinfo, comp))
			return printf("  FCIAddFile %s failed %d\n", files[i], erf.erfOper), 0;
		if (per_folder && (i + 1) % per_folder == 0 && !k95_FCIFlushFolder(h, NULL, c_status))
			return printf("  FCIFlushFolder failed %d\n", erf.erfOper), 0;
	}
	if (!k95_FCIFlushCabinet(h, 0, NULL, c_status))
		return printf("  FCIFlushCabinet failed %d\n", erf.erfOper), 0;
	k95_FCIDestroy(h);
	return 1;
}

/* the files f00000.. extracted to dir compared with the sources; returns the number that differ */
static int rt_compare(const char* dir, int nf, char** files, const char* who)
{
	int i, bad = 0;
	for (i = 0 ; i < nf ; i++)
	{
		char path[1024];
		snprintf(path, sizeof(path), "%s/f%05d", dir, i);
		if (!same(path, files[i]))
		{
			if (bad < 5)
				printf("  %s: f%05d (%s) differs\n", who, i, files[i]);
			bad++;
		}
	}
	return bad;
}

static int rt_fdi(const char* work, const char* cabname)
{
	k95_ERF erf;
	HFDI h = k95_FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, 0, &erf);
	char dir[600];
	int r;
	snprintf(outdir, sizeof(outdir), "%s/fdi", work);
	snprintf(dir, sizeof(dir), "%s/", work);
	mkdir(outdir, 0755);
	r = k95_FDICopy(h, (char*) cabname, dir, 0, note, NULL, NULL);
	if (!r)
		printf("  FDICopy failed %d\n", erf.erfOper);
	k95_FDIDestroy(h);
	return r;
}

/* libmspack: extracts every file of the cabinet into dir; returns the failures, -1 when libmspack is not there */
static int rt_mspack(const char* cab, const char* dir, int expect_files)
{
	static void* lib;
	struct mspack_cabd* d;
	struct mspack_cabinet* c;
	struct mspack_file_* f;
	int bad = 0;
	if (!lib)
	{
		lib = dlopen("libmspack.so.0", RTLD_NOW);
		if (!lib)
			return -1;
		mspack_create = (struct mspack_cabd* (*)(void*)) dlsym(lib, "mspack_create_cab_decompressor");
		mspack_destroy = (void (*)(struct mspack_cabd*)) dlsym(lib, "mspack_destroy_cab_decompressor");
	}
	if (!mspack_create || !mspack_destroy || !(d = mspack_create(NULL)))
		return -1;
	mkdir(dir, 0755);
	c = d->open(d, cab);
	if (!c && expect_files == 0 && d->last_error(d) == 8 /* MSPACK_ERR_DATAFORMAT */)
	{
		/* (libmspack takes no cabinet without folders) */
		mspack_destroy(d);
		return 0;
	}
	if (!c)
	{
		printf("  libmspack: open failed %d\n", d->last_error(d));
		mspack_destroy(d);
		return 1;
	}
	for (f = c->files ; f ; f = f->next)
	{
		char path[1024];
		int e;
		snprintf(path, sizeof(path), "%s/%s", dir, f->filename);
		if ((e = d->extract(d, f, path)) != 0)
		{
			if (bad < 5)
				printf("  libmspack: %s error %d\n", f->filename, e);
			bad++;
		}
	}
	d->close(d, c);
	mspack_destroy(d);
	return bad;
}

static int have_7z(void)
{
	static int have = -1;
	if (have < 0)
		have = system("7z i >/dev/null 2>&1") == 0;
	return have;
}

static int have_mspack(void)
{
	void* lib = dlopen("libmspack.so.0", RTLD_NOW);
	return lib != NULL;
}

/* every extractor on the cabinet (holding files f00000..); returns the number of failures */
static int rt_check(const char* work, const char* cabname, int nf, char** files, char* summary)
{
	char cmd[2048], dir[600], cab[600];
	int bad = 0, r;
	snprintf(cab, sizeof(cab), "%s/%s", work, cabname);
	snprintf(cmd, sizeof(cmd), "rm -rf '%s/fdi' '%s/7z' '%s/ms'", work, work, work);
	if (system(cmd))
		return 1;
	if (!rt_fdi(work, cabname))
		bad++;
	snprintf(dir, sizeof(dir), "%s/fdi", work);
	r = rt_compare(dir, nf, files, "FDI");
	bad += r;
	sprintf(summary + strlen(summary), " FDI %s", r ? "BAD" : "ok");
	if (have_7z())
	{
		snprintf(cmd, sizeof(cmd), "7z x -y '-o%s/7z' '%s' >/dev/null 2>&1", work, cab);
		if (system(cmd))
		{
			printf("  7z failed\n");
			bad++;
		}
		snprintf(dir, sizeof(dir), "%s/7z", work);
		mkdir(dir, 0755);
		r = rt_compare(dir, nf, files, "7-Zip");
		bad += r;
		sprintf(summary + strlen(summary), " 7z %s", r ? "BAD" : "ok");
	}
	snprintf(dir, sizeof(dir), "%s/ms", work);
	r = rt_mspack(cab, dir, nf);
	if (r >= 0)
	{
		r += rt_compare(dir, nf, files, "libmspack");
		bad += r;
		sprintf(summary + strlen(summary), " libmspack %s", r ? "BAD" : "ok");
	}
	return bad;
}

/* FDITruncateCabinet: a cabinet of 4 folders cut at each folder (and past the end); what stays must extract the
   same, nothing else may */
static int rt_truncate(const char* work, int nf, char** files, USHORT comp)
{
	int cut, bad = 0, per = (nf + 3) / 4;
	if (nf < 4)
		return 0;
	for (cut = 0 ; cut <= 5 ; cut++)
	{
		char cab[600], path[1024], summary[256] = "";
		k95_ERF erf;
		HFDI h;
		int r, keepn = cut * per > nf ? nf : cut * per, b;
		long before;
		snprintf(cab, sizeof(cab), "%s/tr.cab", work);
		if (!rt_make(cab, nf, files, comp, cut & 1 ? 3 : 0, per))
			return bad + 1;
		before = fsize(cab);
		h = k95_FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, 0, &erf);
		r = k95_FDITruncateCabinet(h, cab, (USHORT) cut);
		k95_FDIDestroy(h);
		if (!r)
		{
			printf("  FDITruncateCabinet(%d) failed %d\n", cut, erf.erfOper);
			bad++;
			continue;
		}
		b = rt_check(work, "tr.cab", keepn, files, summary);
		snprintf(path, sizeof(path), "%s/fdi/f%05d", work, keepn);
		if (keepn < nf && fsize(path) >= 0)
		{
			printf("  truncated at %d: f%05d still there\n", cut, keepn);
			b++;
		}
		printf(" FDITruncateCabinet(%d) comp %04x reserve %d: %d of %d files, %ld -> %ld bytes:%s%s\n", cut, comp,
				cut & 1 ? 3 : 0, keepn, nf, before, fsize(cab), summary, b ? " FAILED" : "");
		bad += b;
	}
	return bad;
}

static int roundtrip(int argc, char** argv)
{
	static const struct { const char* what; USHORT comp; int reserve, per_folder; } cfg[] = {
		{ "none", 0x0000, 0, 0 }, { "MSZIP", 0x0001, 0, 50 }, { "MSZIP reserve", 0x0001, 9, 7 },
		{ "LZX 15", 0x0F03, 0, 0 }, { "LZX 16", 0x1003, 0, 100 }, { "LZX 17", 0x1103, 4, 0 },
		{ "LZX 18", 0x1203, 0, 33 }, { "LZX 19", 0x1303, 0, 0 }, { "LZX 20", 0x1403, 255, 0 },
		{ "LZX 21", 0x1503, 0, 0 },
		{ "Quantum 1/10", 0x0A12, 0, 0 }, { "Quantum 2/11", 0x0B22, 0, 0 }, { "Quantum 3/12", 0x0C32, 0, 64 },
		{ "Quantum 4/13", 0x0D42, 0, 0 }, { "Quantum 5/14", 0x0E52, 2, 0 }, { "Quantum 6/15", 0x0F62, 0, 0 },
		{ "Quantum 7/16", 0x1072, 0, 0 }, { "Quantum 1/17", 0x1112, 0, 10 }, { "Quantum 2/18", 0x1222, 0, 0 },
		{ "Quantum 4/19", 0x1342, 0, 0 }, { "Quantum 5/20", 0x1452, 0, 0 }, { "Quantum 7/21", 0x1572, 0, 0 },
		{ "Quantum 1/21", 0x1512, 0, 0 },
		{ NULL, 0, 0, 0 } };
	const char* work = argv[2];
	char** files = argv + 3;
	int nf = argc - 3, i, bad = 0;
	long total = 0;
	const char* only = getenv("CABTEST_ONLY");
	quiet = 1;
	strcpy(tmpdir, work);
	for (i = 0 ; i < nf ; i++)
		total += fsize(files[i]);
	printf("round trip of %d files, %ld bytes; 7-Zip %s, libmspack %s\n", nf, total, have_7z() ? "yes" : "not installed",
			have_mspack() ? "yes" : "not installed");
	for (i = 0 ; cfg[i].what ; i++)
	{
		char cab[600], summary[256] = "";
		clock_t t0 = clock();
		double secs;
		int b;
		if (only && !strstr(cfg[i].what, only))
			continue;
		snprintf(cab, sizeof(cab), "%s/rt.cab", work);
		if (!rt_make(cab, nf, files, cfg[i].comp, cfg[i].reserve, cfg[i].per_folder))
		{
			printf(" %-14s FCI FAILED\n", cfg[i].what);
			bad++;
			continue;
		}
		secs = (double) (clock() - t0) / CLOCKS_PER_SEC;
		b = rt_check(work, "rt.cab", nf, files, summary);
		printf(" %-14s %04x: %10ld bytes (%5.1f%%) in %5.1f s:%s%s\n", cfg[i].what, cfg[i].comp, fsize(cab),
				100.0 * fsize(cab) / (total ? total : 1), secs, summary, b ? " FAILED" : "");
		fflush(stdout);
		bad += b;
	}
	if (!only || strstr("truncate", only))
	{
		bad += rt_truncate(work, nf > 40 ? 40 : nf, files, 0x0001);
		bad += rt_truncate(work, nf > 40 ? 40 : nf, files, 0x1203);
		bad += rt_truncate(work, nf > 40 ? 40 : nf, files, 0x1252);
	}
	printf("# %d failures\n", bad);
	return bad != 0;
}

/* a cabinet as a C string constant */
static int dump(const char* name, const char* cab)
{
	long n, i;
	u8* p = load(cab, &n);
	int col = 0, prev_oct = 0;
	if (!p)
		return 1;
	printf("static const unsigned char %s[%ld] =\n\t\"", name, n);
	for (i = 0 ; i < n ; i++)
	{
		int c = p[i], esc = c < 32 || c > 126 || c == '"' || c == '\\' || c == '?';
		if (col > 110)
		{
			printf("\"\n\t\"");
			col = 0;
			prev_oct = 0;
		}
		/* (a digit right after an octal escape would join it) */
		if (esc || (prev_oct && c >= '0' && c <= '7'))
		{
			col += printf("\\%o", c);
			prev_oct = 1;
		}
		else
		{
			putchar(c);
			col++;
			prev_oct = 0;
		}
	}
	printf("\";\n");
	free(p);
	return 0;
}

int main(int argc, char** argv)
{
	k95_ERF erf;
	HFDI h = k95_FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, 0, &erf);
	int i;
	if (!strcmp(argv[1], "-c"))
		return make(argc, argv);
	if (!strcmp(argv[1], "-r") && argc > 3)
		return roundtrip(argc, argv);
	if (!strcmp(argv[1], "-x") && argc == 4)
		return dump(argv[2], argv[3]);
	strcpy(outdir, argv[1]);
	for (i = 2 ; i < argc ; i++)
	{
		char name[256], *slash = strrchr(argv[i], '/');
		strcpy(cabdir, argv[i]);
		cabdir[slash ? slash - argv[i] + 1 : 0] = 0;
		strcpy(name, slash ? slash + 1 : argv[i]);
		for (;;)
		{
			next_cab[0] = 0;
			if (!k95_FDICopy(h, name, cabdir, 0, note, NULL, NULL))
			{
				printf("# FDICopy %s failed: %d\n", name, erf.erfOper);
				nerr++;
				break;
			}
			if (!strcmp(next_cab, "-"))
				break;
			strcpy(name, next_cab);
		}
	}
	k95_FDIDestroy(h);
	printf("# %d files, %d errors\n", nfiles, nerr);
	return nerr != 0;
}
