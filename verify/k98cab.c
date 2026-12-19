/*
 *  k98cab - CABINET.DLL test (GPL v2): FDI on cabinets of the Windows 98 SE CD (LZX cabinet set PRECOPY1/2,
 *  MSZIP WIN98_OL, CHL99 with reserved fields; put them next to the EXE), with every notification logged and a
 *  CRC-32 of each file extracted, error cases, and FCI (two linked cabinets made from generated files, extracted
 *  again), FCI with LZX windows and Quantum levels/memory (cabinet layout without the compressed sizes, files
 *  extracted again), cabinets KernelEx's LZX and Quantum compressors made (k98cab_e.h) extracted with FDI, and
 *  FDITruncateCabinet on uncompressed cabinets (CRC of the truncated file), Extract/DeleteExtractedFiles with
 *  every SESSION field printed, the LZX stream header (E8 translation) of every LZX folder. Windows 98 SE's own DLL, or on
 *  Windows 95 KernelEx's aux95 one: the lines must match, except the FCI cabinet sizes (another compressor).
 *  Output k98cab.log in the EXE's folder. "k98cab qbad 0" .. "k98cab qbad 3" each try one Quantum level/memory
 *  outside the documented range (appended to k98cab_qbad.log; run each on its own, 98 may hang on them).
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98cab.exe k98cab.c -lcabinet
 */
#include <windows.h>
#include <fdi.h>
#include <fci.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>

static FILE* g;
static char dir[MAX_PATH], outdir[MAX_PATH], next_cab[256];
static int skip_odd, abort_at, ncopy;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)

static unsigned crc_tab[256];
static unsigned crc_file(const char* path, long* size)
{
	unsigned c = 0xffffffff;
	unsigned char b[4096];
	int n, i;
	FILE* f = fopen(path, "rb");
	*size = 0;
	if (!f)
		return 0;
	while ((n = (int) fread(b, 1, sizeof(b), f)) > 0)
	{
		for (i = 0 ; i < n ; i++)
			c = crc_tab[(c ^ b[i]) & 0xff] ^ (c >> 8);
		*size += n;
	}
	fclose(f);
	return ~c;
}

static FNALLOC(m_alloc) { return malloc(cb); }
static FNFREE(m_free) { free(pv); }
/* io_trace: every callback FDI makes is logged (FDITruncateCabinet: how it reads and rewrites the file) */
static int io_trace;
static FNOPEN(f_open)
{
	int r = _open(pszFile, oflag, pmode);
	if (io_trace)
	{
		const char* s = strrchr(pszFile, '\\');
		P("   io open %s oflag %04x pmode %04x = %s", s ? s + 1 : pszFile, oflag, pmode, r == -1 ? "-1" : "handle");
	}
	return r;
}
static FNREAD(f_read)
{
	UINT r = _read((int) hf, pv, cb);
	if (io_trace)
		P("   io read %u = %u", cb, r);
	return r;
}
static FNWRITE(f_write)
{
	UINT r = _write((int) hf, pv, cb);
	if (io_trace)
		P("   io write %u = %u", cb, r);
	return r;
}
static FNCLOSE(f_close)
{
	int r = _close((int) hf);
	if (io_trace)
		P("   io close = %d", r);
	return r;
}
static FNSEEK(f_seek)
{
	long r = _lseek((int) hf, dist, seektype);
	if (io_trace)
		P("   io seek %ld %d = %ld", dist, seektype, r);
	return r;
}

static const char* nm(const char* s) { return s ? s : "(null)"; }

static FNFDINOTIFY(note)
{
	char path[MAX_PATH];
	switch (fdint)
	{
	case fdintCABINET_INFO:
		P("  CABINET_INFO next '%s' disk '%s' set %u #%u", nm(pfdin->psz1), nm(pfdin->psz2), pfdin->setID, pfdin->iCabinet);
		if (!next_cab[0])
			strcpy(next_cab, pfdin->psz1 && pfdin->psz1[0] ? pfdin->psz1 : "-");
		return 0;
	case fdintPARTIAL_FILE:
		P("  PARTIAL_FILE %s prev '%s' '%s'", nm(pfdin->psz1), nm(pfdin->psz2), nm(pfdin->psz3));
		return 0;
	case fdintCOPY_FILE:
		ncopy++;
		P("  COPY_FILE %s cb %ld date %04x time %04x attr %04x folder %u", nm(pfdin->psz1), pfdin->cb, pfdin->date,
				pfdin->time, pfdin->attribs, pfdin->iFolder);
		if (abort_at && ncopy == abort_at)
			return -1;
		if (skip_odd && (ncopy & 1))
			return 0;
		sprintf(path, "%s%s", outdir, pfdin->psz1);
		return _open(path, _O_BINARY | _O_CREAT | _O_TRUNC | _O_WRONLY, _S_IREAD | _S_IWRITE);
	case fdintCLOSE_FILE_INFO:
	{
		long size;
		unsigned crc;
		_close((int) pfdin->hf);
		sprintf(path, "%s%s", outdir, pfdin->psz1);
		crc = crc_file(path, &size);
		P("  CLOSE_FILE_INFO %s size %ld crc %08x date %04x time %04x attr %04x cb %ld", nm(pfdin->psz1), size, crc,
				pfdin->date, pfdin->time, pfdin->attribs, pfdin->cb);
		DeleteFileA(path);
		return TRUE;
	}
	case fdintNEXT_CABINET:
		P("  NEXT_CABINET '%s' disk '%s' fdie %d", nm(pfdin->psz1), nm(pfdin->psz2), pfdin->fdie);
		return pfdin->fdie ? -1 : 0;
	case fdintENUMERATE:
		/* (the other fields are left from earlier notifications) */
		P("  ENUMERATE cb %ld set %u #%u folder %u", pfdin->cb, pfdin->setID, pfdin->iCabinet, pfdin->iFolder);
		return 0;
	}
	P("  notification %d", fdint);
	return 0;
}

static void copy_set(HFDI h, ERF* erf, const char* first)
{
	char name[256];
	strcpy(name, first);
	for (;;)
	{
		BOOL r;
		next_cab[0] = 0;
		r = FDICopy(h, name, dir, 0, note, NULL, NULL);
		P(" FDICopy %s = %d erf %d %d %d", name, r, erf->erfOper, erf->erfType, erf->fError);
		if (!r || !strcmp(next_cab, "-") || !next_cab[0])
			break;
		strcpy(name, next_cab);
	}
}

static void t_fdi(void)
{
	ERF erf;
	HFDI h;
	FDICABINETINFO ci;
	static const char* cabs[] = { "PRECOPY1.CAB", "PRECOPY2.CAB", "WIN98_OL.CAB", "CHL99.CAB", "K98CAB.EXE", NULL };
	int i;
	memset(&erf, 0x55, sizeof(erf));
	h = FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, cpuUNKNOWN, &erf);
	P("FDICreate %s erf %d %d %d", h ? "ok" : "NULL", erf.erfOper, erf.erfType, erf.fError);
	for (i = 0 ; cabs[i] ; i++)
	{
		char path[MAX_PATH];
		int fh;
		BOOL r;
		sprintf(path, "%s%s", dir, cabs[i]);
		fh = _open(path, _O_BINARY | _O_RDONLY);
		memset(&ci, 0x55, sizeof(ci));
		memset(&erf, 0x55, sizeof(erf));
		r = FDIIsCabinet(h, fh, &ci);
		P("FDIIsCabinet %s = %d: cb %ld folders %u files %u set %u #%u reserve %d prev %d next %d erf %d %d %d", cabs[i],
				r, ci.cbCabinet, ci.cFolders, ci.cFiles, ci.setID, ci.iCabinet, ci.fReserve, ci.hasprev, ci.hasnext,
				erf.erfOper, erf.erfType, erf.fError);
		P(" position after %ld", _lseek(fh, 0, SEEK_CUR));
		_close(fh);
	}
	P("WIN98_66 to WIN98_67 (three files continued):");
	copy_set(h, &erf, "WIN98_66.CAB");
	P("set from PRECOPY1:");
	copy_set(h, &erf, "PRECOPY1.CAB");
	FDIDestroy(h);
	h = FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, cpuUNKNOWN, &erf);
	P("PRECOPY2 on its own:");
	copy_set(h, &erf, "PRECOPY2.CAB");
	P("WIN98_OL:");
	copy_set(h, &erf, "WIN98_OL.CAB");
	P("CHL99, every other file skipped:");
	skip_odd = 1;
	copy_set(h, &erf, "CHL99.CAB");
	skip_odd = 0;
	P("CHL99, aborted at the third file:");
	ncopy = 0;
	abort_at = 3;
	copy_set(h, &erf, "CHL99.CAB");
	abort_at = 0;
	P("missing cabinet:");
	memset(&erf, 0x55, sizeof(erf));
	copy_set(h, &erf, "NOSUCH.CAB");
	P("not a cabinet:");
	memset(&erf, 0x55, sizeof(erf));
	copy_set(h, &erf, "K98CAB.EXE");
	P("FDIDestroy %d", FDIDestroy(h));
}

/******************************** FCI ********************************/

static FNFCIFILEPLACED(fci_placed)
{
	P("  placed %s %ld cont %d in %s #%d disk %d", pszFile, cbFile, fContinuation, pccab->szCab, pccab->iCab, pccab->iDisk);
	return 0;
}
static FNFCIALLOC(fci_alloc) { return malloc(cb); }
static FNFCIFREE(fci_free) { free(memory); }
static FNFCIOPEN(fci_open) { int h = _open(pszFile, oflag, pmode); if (h == -1) *err = errno; return h; }
static FNFCIREAD(fci_read) { return _read((int) hf, memory, cb); }
static FNFCIWRITE(fci_write) { return _write((int) hf, memory, cb); }
static FNFCICLOSE(fci_close) { return _close((int) hf); }
static FNFCISEEK(fci_seek) { return _lseek((int) hf, dist, seektype); }
static FNFCIDELETE(fci_delete) { return DeleteFileA(pszFile) ? 0 : -1; }
static int ntemp;
static FNFCIGETTEMPFILE(fci_temp)
{
	char path[MAX_PATH];
	sprintf(path, "%sFCITMP%d.TMP", dir, ntemp++);
	DeleteFileA(path);
	if ((int) strlen(path) >= cbTempName)
		return FALSE;
	strcpy(pszTempName, path);
	return TRUE;
}
static int nstatus[3];
static char stlog[4096];
static FNFCISTATUS(fci_status)
{
	if (typeStatus < 3)
		nstatus[typeStatus]++;
	if (strlen(stlog) < sizeof(stlog) - 64)
	{
		if (typeStatus == statusCabinet)
			sprintf(stlog + strlen(stlog), " C(%s)", cb1 == cb2 ? "=" : cb1 < cb2 ? "<" : ">");
		else
			sprintf(stlog + strlen(stlog), " %c", typeStatus == statusFile ? 'f' : typeStatus == statusFolder ? 'F' : '?');
	}
	if (typeStatus == statusCabinet)
		return cb2;
	return 0;
}
static void stflush(const char* what)
{
	P("  status during %s:%s", what, stlog);
	stlog[0] = 0;
}
static const char* fci_prefix = "FCI";
static FNFCIGETNEXTCABINET(fci_next)
{
	P("  next cabinet asked: #%d disk %d '%s' prev size>0 %d", pccab->iCab, pccab->iDisk, pccab->szCab, cbPrevCab > 0);
	sprintf(pccab->szCab, "%s%d.CAB", fci_prefix, pccab->iCab);
	sprintf(pccab->szDisk, "DISK%d", pccab->iCab);
	return TRUE;
}
static FNFCIGETOPENINFO(fci_openinfo)
{
	BY_HANDLE_FILE_INFORMATION bhfi;
	FILETIME ft;
	HANDLE h = CreateFileA(pszName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
	{
		*err = ENOENT;
		return -1;
	}
	GetFileInformationByHandle(h, &bhfi);
	CloseHandle(h);
	*pdate = 0x2d86;    /* a fixed date: the log compares across machines */
	*ptime = 0x6000;
	*pattribs = (USHORT) (bhfi.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
			FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE));
	(void) ft;
	return _open(pszName, _O_RDONLY | _O_BINARY);
}

static void make_file(const char* name, int size, int kind)
{
	char path[MAX_PATH];
	FILE* f;
	int i;
	unsigned x = 12345;
	sprintf(path, "%s%s", dir, name);
	f = fopen(path, "wb");
	for (i = 0 ; i < size ; i++)
	{
		x = x * 1103515245 + 12345;
		fputc(kind == 0 ? 'a' + i % 26 : kind == 1 ? (int) (x >> 16) & 0xff : "the cabinet of FCI "[i % 19], f);
	}
	fclose(f);
}

/* kind 3: words picked by the same generator (text that compresses, with matches near and far) */
static void make_salad(const char* name, int size)
{
	static const char* words[16] = { "cabinet", "folder", "quantum", "window", "the", "of", "and", "data", "block",
			"file", "Windows", "98", "95", "match", "frame", "bits" };
	char path[MAX_PATH];
	FILE* f;
	int i = 0;
	unsigned x = 12345;
	sprintf(path, "%s%s", dir, name);
	f = fopen(path, "wb");
	while (i < size)
	{
		const char* w;
		x = x * 1103515245 + 12345;
		for (w = words[(x >> 16) & 15] ; *w && i < size ; w++, i++)
			fputc(*w, f);
		if (i < size)
		{
			fputc((x >> 20) & 7 ? ' ' : '\n', f);
			i++;
		}
	}
	fclose(f);
}

static void t_fci(void)
{
	ERF erf;
	CCAB cc;
	HFCI h;
	char src[MAX_PATH];
	static const struct { const char* name; int size, kind; TCOMP comp; } files[] = {
		{ "ALPHA.TXT", 100000, 0, tcompTYPE_MSZIP }, { "RANDOM.BIN", 70000, 1, tcompTYPE_MSZIP },
		{ "EMPTY.TXT", 0, 0, tcompTYPE_MSZIP }, { "TEXT.TXT", 5000, 2, tcompTYPE_NONE },
		{ "LZX.TXT", 40000, 2, tcompTYPE_LZX | tcompLZX_WINDOW_LO }, { NULL, 0, 0, 0 } };
	int i;
	memset(&cc, 0, sizeof(cc));
	cc.cb = 0x7fffffff;
	cc.cbFolderThresh = 0x7fffffff;
	cc.setID = 4321;
	cc.iCab = 1;
	cc.iDisk = 1;
	strcpy(cc.szCab, "FCI1.CAB");
	strcpy(cc.szDisk, "DISK1");
	strcpy(cc.szCabPath, dir);
	memset(&erf, 0x55, sizeof(erf));
	h = FCICreate(&erf, fci_placed, fci_alloc, fci_free, fci_open, fci_read, fci_write, fci_close, fci_seek,
			fci_delete, fci_temp, &cc, NULL);
	P("FCICreate %s erf %d %d %d", h ? "ok" : "NULL", erf.erfOper, erf.erfType, erf.fError);
	if (!h)
		return;
	for (i = 0 ; files[i].name ; i++)
	{
		BOOL r;
		make_file(files[i].name, files[i].size, files[i].kind);
		sprintf(src, "%s%s", dir, files[i].name);
		r = FCIAddFile(h, src, (char*) files[i].name, i == 3, fci_next, fci_status, fci_openinfo, files[i].comp);
		P(" FCIAddFile %s = %d erf %d %d %d", files[i].name, r, erf.erfOper, erf.erfType, erf.fError);
		stflush("FCIAddFile");
		if (i == 1)
		{
			r = FCIFlushFolder(h, fci_next, fci_status);
			P(" FCIFlushFolder = %d erf %d %d", r, erf.erfOper, erf.fError);
			stflush("FCIFlushFolder");
		}
		if (i == 2)
		{
			r = FCIFlushCabinet(h, TRUE, fci_next, fci_status);
			P(" FCIFlushCabinet(next) = %d erf %d %d", r, erf.erfOper, erf.fError);
			stflush("FCIFlushCabinet");
		}
	}
	{
		BOOL r;
		memset(&erf, 0x55, sizeof(erf));
		sprintf(src, "%sNOSUCH.TXT", dir);
		r = FCIAddFile(h, src, "NOSUCH.TXT", FALSE, fci_next, fci_status, fci_openinfo, tcompTYPE_MSZIP);
		P(" FCIAddFile missing = %d erf %d %d %d", r, erf.erfOper, erf.erfType, erf.fError);
		stflush("FCIAddFile");
		memset(&erf, 0x55, sizeof(erf));
		sprintf(src, "%sTEXT.TXT", dir);
		r = FCIAddFile(h, src, "BAD.TXT", FALSE, fci_next, fci_status, fci_openinfo, 0x000F);
		P(" FCIAddFile type 0x0F = %d erf %d %d %d", r, erf.erfOper, erf.erfType, erf.fError);
		stflush("FCIAddFile");
		memset(&erf, 0x55, sizeof(erf));
		r = FCIFlushCabinet(h, FALSE, fci_next, fci_status);
		P(" FCIFlushCabinet = %d erf %d %d %d", r, erf.erfOper, erf.erfType, erf.fError);
		stflush("FCIFlushCabinet");
		r = FCIFlushCabinet(h, FALSE, fci_next, fci_status);
		P(" FCIFlushCabinet again (nothing added) = %d erf %d %d %d", r, erf.erfOper, erf.erfType, erf.fError);
		stflush("FCIFlushCabinet");
	}
	P(" FCIDestroy = %d", FCIDestroy(h));
	/* numbering: a set started at iCab 5, three cabinets, the last one empty-flushed */
	memset(&erf, 0x55, sizeof(erf));
	cc.iCab = 5;
	cc.iDisk = 7;
	strcpy(cc.szCab, "FCI5.CAB");
	strcpy(cc.szDisk, "DISK7");
	h = FCICreate(&erf, fci_placed, fci_alloc, fci_free, fci_open, fci_read, fci_write, fci_close, fci_seek,
			fci_delete, fci_temp, &cc, NULL);
	for (i = 0 ; i < 3 ; i++)
	{
		BOOL r;
		sprintf(src, "%sTEXT.TXT", dir);
		r = FCIAddFile(h, src, "T.TXT", FALSE, fci_next, fci_status, fci_openinfo, tcompTYPE_MSZIP);
		P(" set 5: FCIAddFile = %d", r);
		r = FCIFlushCabinet(h, i < 2, fci_next, fci_status);
		P(" set 5: FCIFlushCabinet(%d) = %d", i < 2, r);
		stflush("set 5");
	}
	FCIDestroy(h);
	/* numbering after failing adds; bad compression types */
	{
		static const struct { const char* cab; TCOMP bad; } t[] = { { "FCIA", 0 }, { "FCIB", 4 }, { "FCIC", 0x0E },
				{ "FCID", 0x0F }, { "FCIE", 0x1003 }, { NULL, 0 } };
		/* (not 0x0E03 or 0x0013: an LZX window outside 15..21 fails with FCIERR_MCI_FAIL and 98's next FCI call
		   crashes) */
		int j;
		for (j = 0 ; t[j].cab ; j++)
		{
			BOOL r;
			int k;
			cc.iCab = 1;
			cc.iDisk = 1;
			fci_prefix = t[j].cab;
			sprintf(cc.szCab, "%s1.CAB", t[j].cab);
			h = FCICreate(&erf, fci_placed, fci_alloc, fci_free, fci_open, fci_read, fci_write, fci_close, fci_seek,
					fci_delete, fci_temp, &cc, NULL);
			sprintf(src, "%sTEXT.TXT", dir);
			FCIAddFile(h, src, "T.TXT", FALSE, fci_next, fci_status, fci_openinfo, tcompTYPE_MSZIP);
			FCIFlushCabinet(h, TRUE, fci_next, fci_status);
			memset(&erf, 0x55, sizeof(erf));
			if (t[j].bad)
				r = FCIAddFile(h, src, "BAD.TXT", FALSE, fci_next, fci_status, fci_openinfo, t[j].bad);
			else
			{
				sprintf(src, "%sNOSUCH.TXT", dir);
				r = FCIAddFile(h, src, "BAD.TXT", FALSE, fci_next, fci_status, fci_openinfo, tcompTYPE_MSZIP);
			}
			P(" %s: failing FCIAddFile type %x = %d erf %d %d %d", t[j].cab, t[j].bad, r, erf.erfOper, erf.erfType, erf.fError);
			sprintf(src, "%sTEXT.TXT", dir);
			memset(&erf, 0x55, sizeof(erf));
			r = FCIAddFile(h, src, "T2.TXT", FALSE, fci_next, fci_status, fci_openinfo, tcompTYPE_NONE);
			P(" %s: FCIAddFile after = %d erf %d %d %d", t[j].cab, r, erf.erfOper, erf.erfType, erf.fError);
			memset(&erf, 0x55, sizeof(erf));
			r = FCIFlushCabinet(h, FALSE, fci_next, fci_status);
			P(" %s: FCIFlushCabinet = %d erf %d %d %d", t[j].cab, r, erf.erfOper, erf.erfType, erf.fError);
			stflush(t[j].cab);
			FCIDestroy(h);
			for (k = 1 ; k <= 3 ; k++)
			{
				FDICABINETINFO ci;
				char path[MAX_PATH];
				int fh;
				ERF e3;
				HFDI d = FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, cpuUNKNOWN, &e3);
				sprintf(path, "%s%s%d.CAB", dir, t[j].cab, k);
				fh = _open(path, _O_BINARY | _O_RDONLY);
				if (fh != -1)
				{
					memset(&ci, 0, sizeof(ci));
					FDIIsCabinet(d, fh, &ci);
					P("  %s%d.CAB: folders %u files %u set %u #%u prev %d next %d", t[j].cab, k, ci.cFolders, ci.cFiles,
							ci.setID, ci.iCabinet, ci.hasprev, ci.hasnext);
					_close(fh);
				}
				FDIDestroy(d);
			}
		}
	}
	P(" status calls: files>0 %d folders>0 %d cabinets %d", nstatus[0] > 0, nstatus[1] > 0, nstatus[2]);
	for (i = 0 ; files[i].name ; i++)
	{
		long size;
		unsigned crc;
		sprintf(src, "%s%s", dir, files[i].name);
		crc = crc_file(src, &size);
		P(" source %s size %ld crc %08x", files[i].name, size, crc);
	}
	{
		ERF e2;
		HFDI d = FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, cpuUNKNOWN, &e2);
		P("FCI cabinets extracted again:");
		memset(&e2, 0x55, sizeof(e2));
		copy_set(d, &e2, "FCI1.CAB");
		copy_set(d, &e2, "FCI5.CAB");
		FDIDestroy(d);
	}
}

/******************************** LZX, Quantum, FDITruncateCabinet ********************************/

static unsigned rd16(const unsigned char* p) { return p[0] | (p[1] << 8); }
static unsigned long rd32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned long) p[3] << 24); }

/* the CFDATA checksum (cabinet format description) */
static unsigned long cab_sum(const unsigned char* p, unsigned n, unsigned long seed)
{
	unsigned long sum = seed, ul = 0;
	unsigned i;
	for (i = 0 ; i + 4 <= n ; i += 4)
		sum ^= rd32(p + i);
	switch (n & 3)
	{
	case 3: ul |= (unsigned long) p[i++] << 16;   /* fall through */
	case 2: ul |= (unsigned long) p[i++] << 8;    /* fall through */
	case 1: ul |= p[i];
	}
	return sum ^ ul;
}

/* the layout of a cabinet as far as it does not depend on how well the data was compressed: header fields, each
   folder's typeCompress, number of data blocks and their uncompressed sizes, whether the checksums are right */
static void cab_layout(const char* name)
{
	char path[MAX_PATH];
	unsigned char* b;
	long size, n;
	FILE* f;
	unsigned flags, nfold, i, hres = 0, fres = 0, dres = 0;
	unsigned long pos;
	sprintf(path, "%s%s", dir, name);
	f = fopen(path, "rb");
	if (!f)
	{
		P("  %s: missing", name);
		return;
	}
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = (unsigned char*) malloc(size + 1);
	n = (long) fread(b, 1, size, f);
	fclose(f);
	if (n < 36 || memcmp(b, "MSCF", 4))
	{
		P("  %s: not a cabinet (%ld bytes)", name, n);
		free(b);
		return;
	}
	flags = rd16(b + 30);
	nfold = rd16(b + 26);
	P("  %s: cbCabinet=size %d folders %u files %u flags %x set %u #%u", name, rd32(b + 8) == (unsigned long) n, nfold,
			rd16(b + 28), flags, rd16(b + 32), rd16(b + 34));
	pos = 36;
	if (flags & 4)
	{
		hres = rd16(b + 36);
		fres = b[38];
		dres = b[39];
		pos += 4 + hres;
	}
	if (flags & 1)
	{
		pos += strlen((char*) b + pos) + 1;
		pos += strlen((char*) b + pos) + 1;
	}
	if (flags & 2)
	{
		pos += strlen((char*) b + pos) + 1;
		pos += strlen((char*) b + pos) + 1;
	}
	for (i = 0 ; i < nfold && pos + 8 <= (unsigned long) n ; i++, pos += 8 + fres)
	{
		unsigned long at = rd32(b + pos), unc = 0, full = 0;
		unsigned k, blocks = rd16(b + pos + 4), sums = 1, last = 0;
		for (k = 0 ; k < blocks && at + 8 <= (unsigned long) n ; k++)
		{
			unsigned cb = rd16(b + at + 4), cbu = rd16(b + at + 6);
			if (at + 8 + dres + cb > (unsigned long) n)
				break;
			if (rd32(b + at) && rd32(b + at) != cab_sum(b + at + 4, 4, cab_sum(b + at + 8 + dres, cb, 0)))
				sums = 0;
			unc += cbu;
			if (cbu == 32768)
				full++;
			last = cbu;
			at += 8 + dres + cb;
		}
		P("   folder %u: typeCompress %04x blocks %u (%lu of 32768, last %u) uncompressed %lu checksums %s", i,
				rd16(b + pos + 6), blocks, full, last, unc, sums ? "ok" : "BAD");
		/* an LZX folder's stream header (the first bits of its first data block): the E8 call translation bit and
		   its translation size */
		if ((rd16(b + pos + 6) & 15) == 3 && rd32(b + pos) + 8 + dres + 6 <= (unsigned long) n)
		{
			const unsigned char* d = b + rd32(b + pos) + 8 + dres;
			unsigned long w0 = rd16(d), w1 = rd16(d + 2), w2 = rd16(d + 4);
			if (w0 & 0x8000)
				P("   folder %u: LZX E8 translation on, size %lu", i, ((w0 & 0x7FFF) << 17) | (w1 << 1) | (w2 >> 15));
			else
				P("   folder %u: LZX E8 translation off", i);
		}
	}
	free(b);
}

static unsigned crc_of(const char* name, long* size)
{
	char path[MAX_PATH];
	sprintf(path, "%s%s", dir, name);
	return crc_file(path, size);
}

static HFCI fci_new(CCAB* cc, ERF* erf, const char* cab, int reserve)
{
	memset(cc, 0, sizeof(*cc));
	cc->cbReserveCFHeader = cc->cbReserveCFFolder = cc->cbReserveCFData = reserve;
	cc->cb = 0x7fffffff;
	cc->cbFolderThresh = 0x7fffffff;
	cc->setID = 555;
	cc->iCab = 1;
	cc->iDisk = 1;
	strcpy(cc->szCab, cab);
	strcpy(cc->szDisk, "DISK1");
	strcpy(cc->szCabPath, dir);
	return FCICreate(erf, fci_placed, fci_alloc, fci_free, fci_open, fci_read, fci_write, fci_close, fci_seek,
			fci_delete, fci_temp, cc, NULL);
}

/* FCI with LZX windows and Quantum levels/memory sizes; the cabinets' layout, then FDI on them */
static void t_newcomp(void)
{
	static const struct { const char* cab; TCOMP comp; } t[] = {
		{ "FCIL15.CAB", TCOMPfromLZXWindow(15) }, { "FCIL18.CAB", TCOMPfromLZXWindow(18) },
		{ "FCIL21.CAB", TCOMPfromLZXWindow(21) },
		{ "FCIQ1A.CAB", TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 1, 10) },
		{ "FCIQ4F.CAB", TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 4, 15) },
		{ "FCIQ7L.CAB", TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 7, 21) },
		{ "FCIQ2L.CAB", TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 2, 21) },
		{ "FCIQ7A.CAB", TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 7, 10) },
		{ "FCIQMX.CAB", 0 },   /* Quantum, LZX and MSZIP folders in one cabinet */
		{ NULL, 0 } };
	static const struct { const char* name; int size, kind; } files[] = {
		{ "SALAD.TXT", 70000, 3 }, { "ALPHA2.TXT", 33000, 0 }, { "RAND2.BIN", 40001, 1 }, { "ONE.TXT", 1, 2 },
		{ "PHRASE.TXT", 65536, 2 }, { NULL, 0, 0 } };
	int i, j;
	char src[MAX_PATH];
	P("FCI with LZX and Quantum:");
	for (j = 0 ; files[j].name ; j++)
	{
		long size;
		unsigned crc;
		if (files[j].kind == 3)
			make_salad(files[j].name, files[j].size);
		else
			make_file(files[j].name, files[j].size, files[j].kind);
		crc = crc_of(files[j].name, &size);
		P(" source %s size %ld crc %08x", files[j].name, size, crc);
	}
	for (i = 0 ; t[i].cab ; i++)
	{
		ERF erf;
		CCAB cc;
		HFCI h;
		BOOL r;
		memset(&erf, 0x55, sizeof(erf));
		h = fci_new(&cc, &erf, t[i].cab, 0);
		if (!h)
		{
			P(" %s: FCICreate failed %d", t[i].cab, erf.erfOper);
			continue;
		}
		for (j = 0 ; files[j].name ; j++)
		{
			TCOMP comp = t[i].comp;
			if (!comp)
				comp = j < 2 ? TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 5, 16) : j < 4 ? TCOMPfromLZXWindow(16)
						: tcompTYPE_MSZIP;
			sprintf(src, "%s%s", dir, files[j].name);
			memset(&erf, 0x55, sizeof(erf));
			r = FCIAddFile(h, src, (char*) files[j].name, FALSE, fci_next, fci_status, fci_openinfo, comp);
			P(" %s: FCIAddFile %s comp %04x = %d erf %d %d %d", t[i].cab, files[j].name, comp, r, erf.erfOper,
					erf.erfType, erf.fError);
			if (j == 2 && t[i].comp)
			{
				r = FCIFlushFolder(h, fci_next, fci_status);
				P(" %s: FCIFlushFolder = %d", t[i].cab, r);
			}
		}
		memset(&erf, 0x55, sizeof(erf));
		r = FCIFlushCabinet(h, FALSE, fci_next, fci_status);
		P(" %s: FCIFlushCabinet = %d erf %d %d %d", t[i].cab, r, erf.erfOper, erf.erfType, erf.fError);
		stlog[0] = 0;
		P(" FCIDestroy = %d", FCIDestroy(h));
		cab_layout(t[i].cab);
	}
	{
		ERF e2;
		HFDI d = FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, cpuUNKNOWN, &e2);
		P("extracted again:");
		for (i = 0 ; t[i].cab ; i++)
		{
			memset(&e2, 0x55, sizeof(e2));
			copy_set(d, &e2, t[i].cab);
		}
		FDIDestroy(d);
	}
}

/* cabinets made on the build machine by KernelEx's FCI (tools/cabtest.c -c, then -x): LZX 21, Quantum 7/21 and
   Quantum 3/12; each with SALAD.TXT 36000 (kind 3), PHRASE.TXT 40000 (kind 2), ONE.TXT 1, EMPTY.TXT 0 in one
   folder, RAND.BIN 3001 (kind 1) in a second one. Windows 98's FDI must give back the same files (CRCs). */
#include "k98cab_e.h"

static void t_embedded(void)
{
	static const struct { const char* cab; const unsigned char* data; unsigned size; } t[] = {
		{ "EMBLZX.CAB", emb_lzx21, sizeof(emb_lzx21) }, { "EMBQ7.CAB", emb_q7_21, sizeof(emb_q7_21) },
		{ "EMBQ3.CAB", emb_q3_12, sizeof(emb_q3_12) }, { "EMBE8.CAB", emb_e8_lzx21, sizeof(emb_e8_lzx21) },
		{ NULL, NULL, 0 } };
	ERF e2;
	HFDI d = FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, cpuUNKNOWN, &e2);
	int i;
	P("cabinets from KernelEx's FCI (build machine):");
	for (i = 0 ; t[i].cab ; i++)
	{
		char path[MAX_PATH];
		FILE* f;
		sprintf(path, "%s%s", dir, t[i].cab);
		f = fopen(path, "wb");
		fwrite(t[i].data, 1, t[i].size, f);
		fclose(f);
		cab_layout(t[i].cab);
		memset(&e2, 0x55, sizeof(e2));
		copy_set(d, &e2, t[i].cab);
		DeleteFileA(path);
	}
	/* FDI on Quantum folders with a memory outside 10..21 (EMBQ3 with both CFFOLDERs' typeCompress changed;
	   no reserve, no set names: the CFFOLDERs are at 36 and 44) */
	for (i = 0 ; i < 4 ; i++)
	{
		static const unsigned short qt[4] = { 0x0932, 0x1632, 0x1F32, 0x0C82 };
		static unsigned char b[sizeof(emb_q3_12)];
		char path[MAX_PATH];
		FILE* f;
		memcpy(b, emb_q3_12, sizeof(b));
		b[42] = b[50] = (unsigned char) qt[i];
		b[43] = b[51] = (unsigned char) (qt[i] >> 8);
		sprintf(path, "%sEMBQBAD.CAB", dir);
		f = fopen(path, "wb");
		fwrite(b, 1, sizeof(b), f);
		fclose(f);
		P(" EMBQBAD.CAB typeCompress %04x:", qt[i]);
		memset(&e2, 0x55, sizeof(e2));
		copy_set(d, &e2, "EMBQBAD.CAB");
		DeleteFileA(path);
	}
	FDIDestroy(d);
}

/* FDITruncateCabinet on uncompressed cabinets of 3 folders (the same bytes from 98's FCI and KernelEx's), so the
   truncated file's CRC can be compared */
static void t_truncate(void)
{
	static const struct { const char* cab; int cut, reserve; } t[] = {
		{ "TRUNC1.CAB", 1, 0 }, { "TRUNC2.CAB", 2, 5 }, { "TRUNC0.CAB", 0, 0 }, { "TRUNC3.CAB", 3, 0 },
		{ "TRUNC9.CAB", 9, 0 }, { NULL, 0, 0 } };
	static const char* names[] = { "ALPHA2.TXT", "ONE.TXT", "PHRASE.TXT", "RAND2.BIN", "SALAD.TXT", NULL };
	int i, j;
	P("FDITruncateCabinet:");
	for (i = 0 ; t[i].cab ; i++)
	{
		ERF erf;
		CCAB cc;
		HFCI h = fci_new(&cc, &erf, t[i].cab, t[i].reserve);
		HFDI d;
		char path[MAX_PATH], src[MAX_PATH];
		BOOL r;
		long size;
		unsigned crc;
		if (!h)
			continue;
		for (j = 0 ; names[j] ; j++)
		{
			sprintf(src, "%s%s", dir, names[j]);
			FCIAddFile(h, src, (char*) names[j], FALSE, fci_next, fci_status, fci_openinfo, tcompTYPE_NONE);
			if (j == 1 || j == 3)
				FCIFlushFolder(h, fci_next, fci_status);
		}
		FCIFlushCabinet(h, FALSE, fci_next, fci_status);
		FCIDestroy(h);
		stlog[0] = 0;
		crc = crc_of(t[i].cab, &size);
		P(" %s before: size %ld crc %08x", t[i].cab, size, crc);
		d = FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, cpuUNKNOWN, &erf);
		sprintf(path, "%s%s", dir, t[i].cab);
		memset(&erf, 0x55, sizeof(erf));
		io_trace = 1;
		r = FDITruncateCabinet(d, path, (USHORT) t[i].cut);
		io_trace = 0;
		P(" FDITruncateCabinet(%s, %d) = %d erf %d %d %d", t[i].cab, t[i].cut, r, erf.erfOper, erf.erfType, erf.fError);
		crc = crc_of(t[i].cab, &size);
		P(" %s after: size %ld crc %08x", t[i].cab, size, crc);
		cab_layout(t[i].cab);
		memset(&erf, 0x55, sizeof(erf));
		copy_set(d, &erf, t[i].cab);
		FDIDestroy(d);
	}
	{
		ERF erf;
		HFDI d = FDICreate(m_alloc, m_free, f_open, f_read, f_write, f_close, f_seek, cpuUNKNOWN, &erf);
		char path[MAX_PATH];
		BOOL r;
		sprintf(path, "%sNOSUCH.CAB", dir);
		memset(&erf, 0x55, sizeof(erf));
		r = FDITruncateCabinet(d, path, 0);
		P(" FDITruncateCabinet(missing) = %d erf %d %d %d", r, erf.erfOper, erf.erfType, erf.fError);
		sprintf(path, "%sALPHA2.TXT", dir);
		memset(&erf, 0x55, sizeof(erf));
		r = FDITruncateCabinet(d, path, 0);
		P(" FDITruncateCabinet(not a cabinet) = %d erf %d %d %d", r, erf.erfOper, erf.erfType, erf.fError);
		FDIDestroy(d);
	}
}

/* "k98cab qbad N": one Quantum level/memory outside the documented range (98's FCI may hang or crash on these,
   as it does after a bad LZX window, so each is a run of its own, logged to k98cab_qbad.log) */
static void t_qbad(int n)
{
	static const TCOMP bad[] = { TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 0, 15),
			TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 8, 15), TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 4, 9),
			TCOMPfromTypeLevelMemory(tcompTYPE_QUANTUM, 4, 22), 0 };
	ERF erf;
	CCAB cc;
	HFCI h;
	char src[MAX_PATH];
	BOOL r;
	if (n < 0 || n >= 4)
		return;
	make_file("QBAD.TXT", 5000, 2);
	h = fci_new(&cc, &erf, "FCIQBAD.CAB", 0);
	sprintf(src, "%sQBAD.TXT", dir);
	P("qbad %d: FCIAddFile comp %04x ...", n, bad[n]);
	memset(&erf, 0x55, sizeof(erf));
	r = FCIAddFile(h, src, "QBAD.TXT", FALSE, fci_next, fci_status, fci_openinfo, bad[n]);
	P("qbad %d: FCIAddFile = %d erf %d %d %d", n, r, erf.erfOper, erf.erfType, erf.fError);
	P("qbad %d: FCIAddFile MSZIP after ...", n);
	memset(&erf, 0x55, sizeof(erf));
	r = FCIAddFile(h, src, "QBAD2.TXT", FALSE, fci_next, fci_status, fci_openinfo, tcompTYPE_MSZIP);
	P("qbad %d: FCIAddFile MSZIP after = %d erf %d %d %d", n, r, erf.erfOper, erf.erfType, erf.fError);
	P("qbad %d: FCIFlushCabinet ...", n);
	memset(&erf, 0x55, sizeof(erf));
	r = FCIFlushCabinet(h, FALSE, fci_next, fci_status);
	P("qbad %d: FCIFlushCabinet = %d erf %d %d %d", n, r, erf.erfOper, erf.erfType, erf.fError);
	P("qbad %d: FCIDestroy = %d", n, FCIDestroy(h));
	cab_layout("FCIQBAD.CAB");
}

/******************************** Extract, DeleteExtractedFiles ********************************/

/* the SESSION structure of the cabinet headers (Wine's cabinet.h layout) */
typedef struct k98_FILELIST { char* FileName; struct k98_FILELIST* next; BOOL DoExtract; } k98_FILELIST;
typedef struct
{
	INT FileSize;
	ERF Error;
	k98_FILELIST* FileList;
	INT FileCount;
	INT Operation;
	CHAR Destination[MAX_PATH];
	CHAR CurrentFile[MAX_PATH];
	CHAR Reserved[MAX_PATH];
	k98_FILELIST* FilterList;
} k98_SESSION;

/* a path with the probe's folder shown as <dir> */
static const char* rel(const char* p)
{
	static char b[2][MAX_PATH + 8];
	static int k;
	size_t n = strlen(dir);
	k ^= 1;
	if (!_strnicmp(p, dir, n))
		sprintf(b[k], "<dir>\\%s", p + n);
	else
		sprintf(b[k], "%.260s", p);
	return b[k];
}

static void ex_show(const char* what, HRESULT hr, k98_SESSION* s)
{
	k98_FILELIST* f;
	int i;
	P(" %s = %08lx FileSize %d FileCount %d Operation %d erf %d %d %d", what, (unsigned long) hr, s->FileSize,
			s->FileCount, s->Operation, s->Error.erfOper, s->Error.erfType, s->Error.fError);
	P("  CurrentFile '%s' Reserved[0] %02x FileList %s FilterList %s", rel(s->CurrentFile), (unsigned char) s->Reserved[0],
			s->FileList ? "set" : "NULL", s->FilterList ? "set" : "NULL");
	for (f = s->FileList, i = 0 ; f && i < 20 ; f = f->next, i++)
		P("  list %d '%s' DoExtract %d", i, f->FileName ? rel(f->FileName) : "(null)", f->DoExtract);
}

static void ex_files(const char* sub)
{
	static const char* names[] = { "SALAD.TXT", "PHRASE.TXT", "ONE.TXT", "EMPTY.TXT", "RAND.BIN", NULL };
	char path[MAX_PATH];
	int i;
	for (i = 0 ; names[i] ; i++)
	{
		long size;
		unsigned crc;
		DWORD a;
		sprintf(path, "%s%s\\%s", dir, sub, names[i]);
		a = GetFileAttributesA(path);
		if (a == (DWORD) -1)
		{
			P("  file %s\\%s: none", sub, names[i]);
			continue;
		}
		crc = crc_file(path, &size);
		P("  file %s\\%s: size %ld crc %08x attr %02lx", sub, names[i], size, crc, a & 0xff);
	}
}

static void ex_clean(const char* sub)
{
	static const char* names[] = { "SALAD.TXT", "PHRASE.TXT", "ONE.TXT", "EMPTY.TXT", "RAND.BIN", NULL };
	char path[MAX_PATH];
	int i;
	for (i = 0 ; names[i] ; i++)
	{
		sprintf(path, "%s%s\\%s", dir, sub, names[i]);
		SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
		DeleteFileA(path);
	}
	sprintf(path, "%s%s", dir, sub);
	RemoveDirectoryA(path);
}

static void t_extract(void)
{
	HMODULE m = GetModuleHandleA("CABINET.DLL");
	HRESULT (WINAPI* ex)(k98_SESSION*, LPCSTR) = (void*) GetProcAddress(m, "Extract");
	HRESULT (WINAPI* del)(k98_SESSION*) = (void*) GetProcAddress(m, "DeleteExtractedFiles");
	static k98_SESSION s;
	k98_FILELIST filt;
	char cab[MAX_PATH];
	HRESULT hr;
	FILE* f;
	P("Extract and DeleteExtractedFiles:");
	if (!ex || !del)
	{
		P(" missing");
		return;
	}
	sprintf(cab, "%sEXTRACT.CAB", dir);
	f = fopen(cab, "wb");
	fwrite(emb_lzx21, 1, sizeof(emb_lzx21), f);
	fclose(f);
	ex_clean("EXA");
	ex_clean("EXB\\SUB");
	ex_clean("EXB");
	/* the list only (the destination does not exist) */
	memset(&s, 0, sizeof(s));
	s.Operation = 1;
	sprintf(s.Destination, "%sEXA", dir);
	hr = ex(&s, cab);
	ex_show("Extract FILLFILELIST", hr, &s);
	P("  destination %s", GetFileAttributesA(s.Destination) == (DWORD) -1 ? "missing" : "exists");
	/* extract with that list, the second file not wanted */
	if (s.FileList && s.FileList->next)
		s.FileList->next->DoExtract = FALSE;
	s.Operation = 2;
	hr = ex(&s, cab);
	ex_show("Extract EXTRACTFILES (list, entry 1 DoExtract 0)", hr, &s);
	ex_files("EXA");
	hr = del(&s);
	ex_show("DeleteExtractedFiles", hr, &s);
	ex_files("EXA");
	ex_clean("EXA");
	/* both at once, a filter list naming one file, a destination two folders deep */
	memset(&s, 0x00, sizeof(s));
	memset(&filt, 0, sizeof(filt));
	filt.FileName = "one.txt";
	filt.DoExtract = TRUE;
	s.FilterList = &filt;
	s.Operation = 3;
	sprintf(s.Destination, "%sEXB\\SUB", dir);
	hr = ex(&s, cab);
	ex_show("Extract FILL|EXTRACT, filter one.txt", hr, &s);
	ex_files("EXB\\SUB");
	s.FilterList = NULL;
	hr = del(&s);
	ex_show("DeleteExtractedFiles", hr, &s);
	ex_clean("EXB\\SUB");
	ex_clean("EXB");
	/* a cabinet name without a folder (current folder = the probe's) */
	SetCurrentDirectoryA(dir);
	memset(&s, 0, sizeof(s));
	s.Operation = 1;
	sprintf(s.Destination, "%sEXA", dir);
	hr = ex(&s, "EXTRACT.CAB");
	ex_show("Extract FILLFILELIST 'EXTRACT.CAB'", hr, &s);
	del(&s);
	/* errors: no such cabinet, not a cabinet */
	memset(&s, 0, sizeof(s));
	s.Operation = 1;
	sprintf(s.Destination, "%sEXA", dir);
	sprintf(cab, "%sNOSUCH.CAB", dir);
	hr = ex(&s, cab);
	ex_show("Extract missing cabinet", hr, &s);
	GetModuleFileNameA(NULL, cab, sizeof(cab));
	memset(&s, 0, sizeof(s));
	s.Operation = 3;
	sprintf(s.Destination, "%sEXA", dir);
	hr = ex(&s, cab);
	ex_show("Extract on the EXE", hr, &s);
	P("  destination %s", GetFileAttributesA(s.Destination) == (DWORD) -1 ? "missing" : "exists");
	ex_clean("EXA");
	/* everything, no list given: last. In parity run 1 CABINET 5.00.2134.1 faulted on 98 SE and on 95 alike right
	   after the second DeleteExtractedFiles, where this case came next, and the lines after it were never measured;
	   now they come first, and the line before the call shows whether the fault is in this Extract */
	sprintf(cab, "%sEXTRACT.CAB", dir);
	memset(&s, 0, sizeof(s));
	s.Operation = 2;
	sprintf(s.Destination, "%sEXA", dir);
	P(" Extract EXTRACTFILES (no list): calling");
	hr = ex(&s, cab);
	ex_show("Extract EXTRACTFILES (no list)", hr, &s);
	ex_files("EXA");
	ex_clean("EXA");
	DeleteFileA(cab);
}

int main(int argc, char** argv)
{
	char* p;
	unsigned i, k, c;
	HMODULE m;
	for (i = 0 ; i < 256 ; i++)
	{
		for (c = i, k = 0 ; k < 8 ; k++)
			c = c & 1 ? 0xedb88320 ^ (c >> 1) : c >> 1;
		crc_tab[i] = c;
	}
	GetModuleFileNameA(NULL, dir, sizeof(dir));
	p = strrchr(dir, '\\');
	p[1] = 0;
	sprintf(outdir, "%sOUT\\", dir);
	CreateDirectoryA(outdir, NULL);
	if (argc == 3 && !strcmp(argv[1], "qbad"))
	{
		char log[MAX_PATH];
		sprintf(log, "%sk98cab_qbad.log", dir);
		g = fopen(log, "a");
		t_qbad(atoi(argv[2]));
		fclose(g);
		return 0;
	}
	{
		char log[MAX_PATH];
		sprintf(log, "%sk98cab.log", dir);
		g = fopen(log, "w");
	}
	m = GetModuleHandleA("CABINET.DLL");
	P("k98cab: CABINET.DLL %s", m ? "loaded" : "NOT loaded");
	{
		typedef struct { DWORD cbSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformID; } DVI;
		HRESULT (WINAPI* dgv)(DVI*) = (void*) GetProcAddress(m, "DllGetVersion");
		DWORD (WINAPI* gdv)(void) = (void*) GetProcAddress(m, "GetDllVersion");
		DVI v;
		static const char* exports[] = { "Extract", "DeleteExtractedFiles", "FDITruncateCabinet", "FCIAddFile", NULL };
		if (dgv)
		{
			HRESULT r;
			memset(&v, 0x55, sizeof(v));
			v.cbSize = sizeof(v);
			r = dgv(&v);
			(void) r;
		}
		else
			P("DllGetVersion missing");
		if (dgv)
		{
			unsigned char b[64];
			HRESULT r;
			int k;
			char line[256] = "";
			memset(b, 0x55, sizeof(b));
			*(DWORD*) b = 20;
			r = dgv((DVI*) b);
			for (k = 0 ; k < 32 ; k++)
				sprintf(line + strlen(line), "%02x", b[k]);
			P("DllGetVersion bytes after (SUCCEEDED %d): %s", SUCCEEDED(r), line);
			memset(b, 0x55, sizeof(b));
			*(DWORD*) b = 8;
			r = dgv((DVI*) b);
			line[0] = 0;
			for (k = 0 ; k < 32 ; k++)
				sprintf(line + strlen(line), "%02x", b[k]);
			P("DllGetVersion(cbSize 8) bytes after (SUCCEEDED %d): %s", SUCCEEDED(r), line);
			memset(b, 0x55, sizeof(b));
			*(DWORD*) b = 0;
			r = dgv((DVI*) b);
			line[0] = 0;
			for (k = 0 ; k < 32 ; k++)
				sprintf(line + strlen(line), "%02x", b[k]);
			P("DllGetVersion(cbSize 0) bytes after (SUCCEEDED %d): %s", SUCCEEDED(r), line);
		}
		if (gdv)
		{
			DWORD r = gdv();
			MEMORY_BASIC_INFORMATION mbi;
			P("GetDllVersion = %08lx (module %08lx)", r, (DWORD) m);
			if (VirtualQuery((void*) r, &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT && !IsBadStringPtrA((char*) r, 64))
				P("GetDllVersion string '%.64s'", (char*) r);
		}
		for (i = 0 ; exports[i] ; i++)
			P("export %s %s", exports[i], GetProcAddress(m, exports[i]) ? "present" : "missing");
	}
	t_fdi();
	t_fci();
	t_newcomp();
	t_embedded();
	t_truncate();
	t_extract();
	P("k98cab: done");
	fclose(g);
	return 0;
}
