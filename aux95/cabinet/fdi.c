/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  FDI (file decompression interface) of CABINET.DLL for Windows 95, from the cabinet file format description
 *  (CFHEADER, CFFOLDER, CFFILE, CFDATA) and the documented FDI interface: all file access goes through the
 *  caller's callbacks, files come out one by one with the fdint notifications. Compression: none, MSZIP, LZX,
 *  Quantum (quantum.c; a Quantum memory outside 10..21 is FDIERROR_BAD_COMPR_TYPE). FDITruncateCabinet removes
 *  folders and their files from a cabinet. What Windows 98 SE's CABINET.DLL (5.00) was measured to
 *  do is done the same way (verify/k98cab.c):
 *   - fdintENUMERATE before the first file (cb = offset of the file list, iFolder = number of files) and after
 *     the last one (cb = offset after the last CFFILE read, iFolder = 0; not for a cabinet without files);
 *   - a file that runs into the next cabinet is finished there (fdintNEXT_CABINET, fdintCABINET_INFO of that
 *     cabinet), then FDICopy goes on with that cabinet's list: the files continued from the previous cabinet
 *     it had not finished yet, up to the first other file. FDICopy on that next cabinet reports the continued
 *     files as fdintPARTIAL_FILE and extracts the rest;
 *   - iFolder of fdintCOPY_FILE is the CFFILE value as stored (0xFFFD..0xFFFF included);
 *   - the notification structure is kept between notifications: each sets only its own fields;
 *   - the ERF is written on failures only; FDIIsCabinet reads the 36 bytes of the fixed header only.
 *  Plain C - also built on the build machine for cabtest.
 */
#include "k95fdi.h"

typedef struct
{
	k95_ERF* erf;
	PFNALLOC alloc;
	PFNFREE release;
	PFNOPEN open;
	PFNREAD read;
	PFNWRITE write;
	PFNCLOSE close;
	PFNSEEK seek;
	k95_FDINOTIFICATION n;          /* kept between notifications */
	/* the folder being decompressed */
	int comp;                       /* 0 none, 1 MSZIP, 2 Quantum, 3 LZX */
	mszip_state* mszip;
	lzx_state* lzx;
	qtm_state* qtm;
	u8 *inbuf, *outbuf;
	unsigned outlen, outpos;        /* the current uncompressed block and how much of it was used */
	u32 folder_pos;                 /* uncompressed bytes of the folder before outbuf */
	/* where its data blocks come from */
	INT_PTR hf;
	unsigned blocks_left;
	u32 next_block;                 /* file offset of the next CFDATA */
	int cbdata_res;                 /* reserved bytes per CFDATA */
	unsigned split_len;             /* the first part of a data block split between cabinets (in inbuf) */
	char next_name[256], next_disk[256], path[256];
} fdi_ctx;

static u16 rd16(const u8* p) { return (u16) (p[0] | (p[1] << 8)); }
static u32 rd32(const u8* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32) p[3] << 24); }

static void set_err(fdi_ctx* c, int code)
{
	if (c->erf)
	{
		c->erf->erfOper = code;
		c->erf->erfType = 0;
		c->erf->fError = 1;
	}
}

HFDI k95_FDICreate(PFNALLOC pfnalloc, PFNFREE pfnfree, PFNOPEN pfnopen, PFNREAD pfnread, PFNWRITE pfnwrite,
		PFNCLOSE pfnclose, PFNSEEK pfnseek, int cpuType, k95_ERF* perf)
{
	fdi_ctx* c;
	if (!pfnalloc || !pfnfree || !pfnopen || !pfnread || !pfnwrite || !pfnclose || !pfnseek)
		return NULL;
	c = (fdi_ctx*) pfnalloc(sizeof(fdi_ctx));
	if (!c)
	{
		if (perf)
		{
			perf->erfOper = FDIERROR_ALLOC_FAIL;
			perf->erfType = 0;
			perf->fError = 1;
		}
		return NULL;
	}
	memset(c, 0, sizeof(*c));
	c->erf = perf;
	c->alloc = pfnalloc;
	c->release = pfnfree;
	c->open = pfnopen;
	c->read = pfnread;
	c->write = pfnwrite;
	c->close = pfnclose;
	c->seek = pfnseek;
	c->hf = -1;
	return (HFDI) c;
}

static void free_decomp(fdi_ctx* c)
{
	if (c->lzx)
		lzx_destroy(c->lzx);
	if (c->qtm)
		qtm_destroy(c->qtm);
	if (c->mszip)
		c->release(c->mszip);
	if (c->inbuf)
		c->release(c->inbuf);
	if (c->outbuf)
		c->release(c->outbuf);
	c->lzx = NULL;
	c->qtm = NULL;
	c->mszip = NULL;
	c->inbuf = c->outbuf = NULL;
}

int k95_FDIDestroy(HFDI hfdi)
{
	fdi_ctx* c = (fdi_ctx*) hfdi;
	if (!c)
		return 0;
	free_decomp(c);
	if (c->hf != -1)
		c->close(c->hf);
	c->release(c);
	return 1;
}

/******************************** headers ********************************/

typedef struct
{
	u32 cbCabinet, coffFiles;
	u16 cFolders, cFiles, flags, setID, iCabinet;
	int cbhdr_res, cbfolder_res, cbdata_res;
	u32 first_folder;               /* file offset of the first CFFOLDER */
	char prev[256], prev_disk[256], next[256], next_disk[256];
} cab_hdr;

static int read_str(fdi_ctx* c, INT_PTR hf, char* out, int size, unsigned* len)
{
	int n = 0;
	char ch;
	*len = 0;
	for (;;)
	{
		if (c->read(hf, &ch, 1) != 1)
			return -1;
		(*len)++;
		if (n < size - 1)
			out[n++] = ch;
		if (!ch)
			break;
	}
	out[n] = 0;
	return 0;
}

static int read_fixed(fdi_ctx* c, INT_PTR hf, cab_hdr* h)
{
	u8 b[36];
	if (c->read(hf, b, 36) != 36 || memcmp(b, "MSCF", 4))
		return FDIERROR_NOT_A_CABINET;
	if (b[25] != 1 || b[24] != 3)
		return FDIERROR_UNKNOWN_CABINET_VERSION;
	memset(h, 0, sizeof(*h));
	h->cbCabinet = rd32(b + 8);
	h->coffFiles = rd32(b + 16);
	h->cFolders = rd16(b + 26);
	h->cFiles = rd16(b + 28);
	h->flags = rd16(b + 30);
	h->setID = rd16(b + 32);
	h->iCabinet = rd16(b + 34);
	return 0;
}

static int read_header(fdi_ctx* c, INT_PTR hf, cab_hdr* h)
{
	u8 r[4];
	unsigned len;
	int e = read_fixed(c, hf, h);
	if (e)
		return e;
	if (h->flags & 4)
	{
		if (c->read(hf, r, 4) != 4)
			return FDIERROR_CORRUPT_CABINET;
		h->cbhdr_res = rd16(r);
		h->cbfolder_res = r[2];
		h->cbdata_res = r[3];
		if (h->cbhdr_res && c->seek(hf, h->cbhdr_res, 1) == -1)
			return FDIERROR_CORRUPT_CABINET;
	}
	if (h->flags & 1)
		if (read_str(c, hf, h->prev, 256, &len) || read_str(c, hf, h->prev_disk, 256, &len))
			return FDIERROR_CORRUPT_CABINET;
	if (h->flags & 2)
		if (read_str(c, hf, h->next, 256, &len) || read_str(c, hf, h->next_disk, 256, &len))
			return FDIERROR_CORRUPT_CABINET;
	h->first_folder = (u32) c->seek(hf, 0, 1);
	return 0;
}

int k95_FDIIsCabinet(HFDI hfdi, INT_PTR hf, k95_FDICABINETINFO* pfdici)
{
	fdi_ctx* c = (fdi_ctx*) hfdi;
	cab_hdr h;
	if (!c || !pfdici || read_fixed(c, hf, &h))
		return 0;
	pfdici->cbCabinet = (long) h.cbCabinet;
	pfdici->cFolders = h.cFolders;
	pfdici->cFiles = h.cFiles;
	pfdici->setID = h.setID;
	pfdici->iCabinet = h.iCabinet;
	pfdici->fReserve = (h.flags & 4) != 0;
	pfdici->hasprev = h.flags & 1;
	pfdici->hasnext = h.flags & 2;          /* (2, as Windows 98's: the flag bit as it is) */
	return 1;
}

/******************************** folder data ********************************/

static int start_folder(fdi_ctx* c, INT_PTR hf, const cab_hdr* h, int index, int reset)
{
	u8 f[8];
	int type;
	if (c->seek(hf, (long) (h->first_folder + index * (8 + h->cbfolder_res)), 0) == -1 || c->read(hf, f, 8) != 8)
		return FDIERROR_CORRUPT_CABINET;
	type = rd16(f + 6);
	c->next_block = rd32(f);
	c->blocks_left = rd16(f + 4);
	c->cbdata_res = h->cbdata_res;
	if (!reset)
		return 0;
	free_decomp(c);
	c->comp = type & 15;
	c->inbuf = (u8*) c->alloc(65536 + 16);
	c->outbuf = (u8*) c->alloc(32768);
	if (!c->inbuf || !c->outbuf)
		return FDIERROR_ALLOC_FAIL;
	if (c->comp == 1)
	{
		c->mszip = (mszip_state*) c->alloc(sizeof(mszip_state));
		if (!c->mszip)
			return FDIERROR_ALLOC_FAIL;
		mszip_reset(c->mszip);
	}
	else if (c->comp == 3)
	{
		c->lzx = lzx_create((type >> 8) & 0x1f, c->alloc, c->release);
		if (!c->lzx)
			return FDIERROR_ALLOC_FAIL;
	}
	else if (c->comp == 2)
	{
		int bits = (type >> 8) & 0x1f;
		if (bits < 10 || bits > 21)
			return FDIERROR_BAD_COMPR_TYPE;
		c->qtm = qtm_create(bits, c->alloc, c->release);
		if (!c->qtm)
			return FDIERROR_ALLOC_FAIL;
	}
	else if (c->comp != 0)
		return FDIERROR_BAD_COMPR_TYPE;
	c->outlen = c->outpos = 0;
	c->folder_pos = 0;
	c->split_len = 0;
	return 0;
}

/* the next uncompressed block of the folder; 1 when the folder goes on in the next cabinet, <0 on errors */
static int next_block(fdi_ctx* c)
{
	u8 hdr[8];
	unsigned cb, cbu;
	if (!c->blocks_left)
		return 1;
	if (c->seek(c->hf, (long) c->next_block, 0) == -1 || c->read(c->hf, hdr, 8) != 8)
		return -FDIERROR_CORRUPT_CABINET;
	cb = rd16(hdr + 4);
	cbu = rd16(hdr + 6);
	if (c->cbdata_res && c->seek(c->hf, c->cbdata_res, 1) == -1)
		return -FDIERROR_CORRUPT_CABINET;
	if (c->split_len + cb > 65536 || c->read(c->hf, c->inbuf + c->split_len, cb) != cb)
		return -FDIERROR_CORRUPT_CABINET;
	c->next_block += 8 + c->cbdata_res + cb;
	c->blocks_left--;
	if (!cbu)
	{
		/* split: the rest of this block is the first block of the next cabinet */
		c->split_len += cb;
		return 1;
	}
	cb += c->split_len;
	c->split_len = 0;
	c->folder_pos += c->outlen;
	if (c->comp == 0)
	{
		if (cb != cbu)
			return -FDIERROR_CORRUPT_CABINET;
		memcpy(c->outbuf, c->inbuf, cbu);
	}
	else if (c->comp == 1)
	{
		if (mszip_block(c->mszip, c->inbuf, cb, c->outbuf, cbu))
			return -FDIERROR_CORRUPT_CABINET;
	}
	else if (c->comp == 2)
	{
		if (qtm_block(c->qtm, c->inbuf, cb, c->outbuf, cbu))
			return -FDIERROR_CORRUPT_CABINET;
	}
	else
	{
		memset(c->inbuf + cb, 0, 16);
		if (lzx_block(c->lzx, c->inbuf, cb, c->outbuf, cbu))
			return -FDIERROR_CORRUPT_CABINET;
	}
	c->outlen = cbu;
	c->outpos = 0;
	return 0;
}

/******************************** FDICopy ********************************/

typedef struct { u32 size, off, end; u16 folder, date, time, attr; char name[256]; } cab_file;

typedef struct
{
	PFNFDINOTIFY notify;
	void* pv;
	cab_hdr h;                      /* the cabinet whose list is being gone through */
	cab_file* files;
	int switched;
} copy_run;

static INT_PTR notify(fdi_ctx* c, copy_run* r, int type)
{
	c->n.pv = r->pv;
	return r->notify(type, &c->n);
}

/* the file list of the cabinet hf (header h); entries' "end" is the offset after each */
static int load_files(fdi_ctx* c, INT_PTR hf, const cab_hdr* h, cab_file** out)
{
	cab_file* files = (cab_file*) c->alloc(h->cFiles * sizeof(cab_file) + 1);
	u32 pos = h->coffFiles;
	int i;
	*out = files;
	if (!files)
		return FDIERROR_ALLOC_FAIL;
	if (c->seek(hf, (long) h->coffFiles, 0) == -1)
		return FDIERROR_CORRUPT_CABINET;
	for (i = 0 ; i < h->cFiles ; i++)
	{
		u8 b[16];
		unsigned len;
		if (c->read(hf, b, 16) != 16 || read_str(c, hf, files[i].name, 256, &len))
			return FDIERROR_CORRUPT_CABINET;
		files[i].size = rd32(b);
		files[i].off = rd32(b + 4);
		files[i].folder = rd16(b + 8);
		files[i].date = rd16(b + 10);
		files[i].time = rd16(b + 12);
		files[i].attr = rd16(b + 14);
		pos += 16 + len;
		files[i].end = pos;
	}
	return 0;
}

static void cabinet_info(fdi_ctx* c, const cab_hdr* h)
{
	strcpy(c->next_name, h->next);
	strcpy(c->next_disk, h->next_disk);
	c->n.psz1 = c->next_name;
	c->n.psz2 = c->next_disk;
	c->n.psz3 = c->path;
	c->n.setID = h->setID;
	c->n.iCabinet = h->iCabinet;
}

/* move to the next cabinet of the set for a folder that goes on there */
static int switch_cabinet(fdi_ctx* c, copy_run* r)
{
	char full[512], name[256], disk[256];
	INT_PTR hf;
	cab_hdr nh;
	int e, fdie = FDIERROR_NONE;
	strcpy(name, c->next_name);
	strcpy(disk, c->next_disk);
	for (;;)
	{
		c->n.psz1 = name;
		c->n.psz2 = disk;
		c->n.psz3 = c->path;
		c->n.fdie = fdie;
		if (notify(c, r, fdintNEXT_CABINET) == -1)
			return FDIERROR_USER_ABORT;
		strcpy(full, c->path);
		strcat(full, name);
		hf = c->open(full, 0x8000 /* _O_BINARY */, 0);
		if (hf == -1)
		{
			fdie = FDIERROR_CABINET_NOT_FOUND;   /* asked again */
			continue;
		}
		e = read_header(c, hf, &nh);
		if (e || nh.setID != r->h.setID || nh.iCabinet != r->h.iCabinet + 1)
		{
			c->close(hf);
			fdie = e ? e : FDIERROR_WRONG_CABINET;
			continue;
		}
		break;
	}
	c->close(c->hf);
	c->hf = hf;
	r->h = nh;
	r->switched = 1;
	cabinet_info(c, &nh);
	if (notify(c, r, fdintCABINET_INFO) == -1)
		return FDIERROR_USER_ABORT;
	/* its first folder goes on with ours */
	return start_folder(c, hf, &nh, 0, 0);
}

/* bytes of the folder up to pos (skipping) or a file's bytes to out */
static int pump(fdi_ctx* c, copy_run* r, u32 upto, INT_PTR out)
{
	while (c->folder_pos + c->outpos < upto)
	{
		u32 avail, want;
		if (c->outpos == c->outlen)
		{
			int k = next_block(c);
			if (k < 0)
				return -k;
			if (k == 1)
			{
				int e;
				if (!(r->h.flags & 2))
					return FDIERROR_CORRUPT_CABINET;
				e = switch_cabinet(c, r);
				if (e)
					return e;
			}
			continue;
		}
		avail = c->outlen - c->outpos;
		want = upto - (c->folder_pos + c->outpos);
		if (want > avail)
			want = avail;
		if (out && c->write(out, c->outbuf + c->outpos, want) != want)
			return FDIERROR_TARGET_FILE;
		c->outpos += want;
	}
	return 0;
}

static int copy_file(fdi_ctx* c, copy_run* r, const cab_file* f)
{
	INT_PTR out;
	int e;
	c->n.cb = (long) f->size;
	c->n.psz1 = (char*) f->name;
	c->n.date = f->date;
	c->n.time = f->time;
	c->n.attribs = f->attr;
	c->n.iFolder = f->folder;
	out = notify(c, r, fdintCOPY_FILE);
	if (out == -1)
		return FDIERROR_USER_ABORT;
	/* to the file's start, then its bytes (or past them when the caller skips it) */
	e = pump(c, r, f->off, 0);
	if (!e)
		e = pump(c, r, f->off + f->size, out);
	if (e)
	{
		if (out)
			c->close(out);
		return e;
	}
	if (out)
	{
		c->n.hf = out;
		c->n.psz1 = (char*) f->name;
		c->n.date = f->date;
		c->n.time = f->time;
		c->n.attribs = f->attr;
		c->n.cb = (f->attr & 0x40) != 0;   /* _A_EXEC: run after extracting */
		if (!notify(c, r, fdintCLOSE_FILE_INFO))
			return FDIERROR_TARGET_FILE;
	}
	return 0;
}

int k95_FDICopy(HFDI hfdi, char* pszCabinet, char* pszCabPath, int flags, PFNFDINOTIFY pfnfdin, PFNFDIDECRYPT pfnfdid,
		void* pvUser)
{
	fdi_ctx* c = (fdi_ctx*) hfdi;
	char full[512];
	INT_PTR hf;
	copy_run r;
	int e, i, folder = -1, continuing = 0;
	u32 enum_pos;
	if (!c || !pszCabinet || !pfnfdin)
		return 0;
	memset(&r, 0, sizeof(r));
	r.notify = pfnfdin;
	r.pv = pvUser;
	strcpy(full, pszCabPath ? pszCabPath : "");
	strcat(full, pszCabinet);
	strcpy(c->path, pszCabPath ? pszCabPath : "");
	hf = c->open(full, 0x8000, 0);
	if (hf == -1)
	{
		set_err(c, FDIERROR_CABINET_NOT_FOUND);
		return 0;
	}
	e = read_header(c, hf, &r.h);
	if (e)
	{
		c->close(hf);
		set_err(c, e);
		return 0;
	}
	c->hf = hf;
	cabinet_info(c, &r.h);
	if (notify(c, &r, fdintCABINET_INFO) == -1)
	{
		e = FDIERROR_USER_ABORT;
		goto done;
	}
	e = load_files(c, hf, &r.h, &r.files);
	if (e)
		goto done;
	c->n.cb = (long) r.h.coffFiles;
	c->n.iFolder = r.h.cFiles;
	if (notify(c, &r, fdintENUMERATE) == -1)
	{
		e = FDIERROR_USER_ABORT;
		goto done;
	}
	enum_pos = r.h.cFiles ? r.files[r.h.cFiles - 1].end : r.h.coffFiles;
	for (i = 0 ; i < r.h.cFiles ; i++)
	{
		cab_file* f = &r.files[i];
		int prev = f->folder == 0xFFFD || f->folder == 0xFFFF;
		if (continuing)
		{
			/* the list of the cabinet a folder went on in: its continued files up to the first other one */
			if (!prev)
			{
				enum_pos = f->end;
				break;
			}
			if (f->off < c->folder_pos + c->outpos)
				continue;                        /* extracted before the switch */
		}
		else if (prev)
		{
			c->n.psz1 = f->name;
			c->n.psz2 = r.h.prev;
			c->n.psz3 = r.h.prev_disk;
			if (notify(c, &r, fdintPARTIAL_FILE) == -1)
			{
				e = FDIERROR_USER_ABORT;
				goto done;
			}
			continue;
		}
		else
		{
			int fold = f->folder == 0xFFFE ? r.h.cFolders - 1 : f->folder;
			if (fold != folder)
			{
				e = start_folder(c, c->hf, &r.h, fold, 1);
				if (e)
					goto done;
				folder = fold;
			}
		}
		e = copy_file(c, &r, f);
		if (e)
			goto done;
		if (r.switched)
		{
			/* go on with the list of the cabinet now open */
			r.switched = 0;
			c->release(r.files);
			r.files = NULL;
			e = load_files(c, c->hf, &r.h, &r.files);
			if (e)
				goto done;
			continuing = 1;
			enum_pos = r.h.cFiles ? r.files[r.h.cFiles - 1].end : r.h.coffFiles;
			i = -1;
		}
	}
	c->n.cb = (long) enum_pos;
	c->n.iFolder = 0;
	if (r.h.cFiles && notify(c, &r, fdintENUMERATE) == -1)   /* (one ENUMERATE only for a cabinet without files) */
		e = FDIERROR_USER_ABORT;
done:
	if (r.files)
		c->release(r.files);
	if (c->hf != -1)
		c->close(c->hf);
	c->hf = -1;
	if (e)
	{
		set_err(c, e);
		return 0;
	}
	return 1;
}

/******************************** FDITruncateCabinet ********************************/

/* Removes folder iFolderToDelete and the ones after it, with their files, from the cabinet (as the cabinet SDK
   describes it: "truncate a cabinet, deleting folders from a given folder onward"). The cabinet is read through
   the FDI callbacks, the part that stays (header with the reserved area and the cabinet names as they were,
   the folders before iFolderToDelete, their files, their data blocks) is put together in memory, and the file
   is written again from the start, opened with _O_TRUNC (the FDI callbacks have no other way to make a file
   shorter). Files continued from the previous cabinet belong to folder 0, files continued into the next one to
   the last folder. A folder number at or past the number of folders leaves the cabinet as it is (TRUE). What
   Windows 98 SE's does with these cases is logged by verify/k98cab.c. */
/* the folder a file is in: continued from the previous cabinet = folder 0, into the next = the last one */
static unsigned kept_folder(const cab_hdr* h, unsigned folder)
{
	if (folder == 0xFFFD)
		return 0;
	if (folder == 0xFFFE || folder == 0xFFFF)
		return h->cFolders - 1;
	return folder;
}

int k95_FDITruncateCabinet(HFDI hfdi, char* pszCabinetName, USHORT iFolderToDelete)
{
	fdi_ctx* c = (fdi_ctx*) hfdi;
	INT_PTR hf;
	cab_hdr h;
	cab_file* files = NULL;
	u8 *img = NULL, *f;
	u32 hdr_len, size, pos, *data_off = NULL, *data_len = NULL;
	unsigned i, keep, nfiles = 0, files_len = 0;
	int e, opened;
	if (!c || !pszCabinetName)
		return 0;
	hf = c->open(pszCabinetName, 0x8000 /* _O_BINARY */, 0);
	if (hf == -1)
	{
		set_err(c, FDIERROR_CABINET_NOT_FOUND);
		return 0;
	}
	opened = 1;
	e = read_header(c, hf, &h);
	if (!e)
		e = load_files(c, hf, &h, &files);
	if (e)
		goto fail;
	if (iFolderToDelete >= h.cFolders)
	{
		c->release(files);
		c->close(hf);
		return 1;
	}
	keep = iFolderToDelete;
	/* the files that stay, and the size of their entries */
	for (i = 0 ; i < h.cFiles ; i++)
	{
		if (kept_folder(&h, files[i].folder) < keep)
		{
			nfiles++;
			files_len += 16 + strlen(files[i].name) + 1;
		}
	}
	/* the kept folders' data: where it is and how long (walking their CFDATA headers) */
	data_off = (u32*) c->alloc((keep + 1) * sizeof(u32));
	data_len = (u32*) c->alloc((keep + 1) * sizeof(u32));
	if (!data_off || !data_len)
	{
		e = FDIERROR_ALLOC_FAIL;
		goto fail;
	}
	size = 0;
	for (i = 0 ; i < keep ; i++)
	{
		u8 fb[8], db[8];
		unsigned b, blocks;
		u32 at;
		if (c->seek(hf, (long) (h.first_folder + i * (8 + h.cbfolder_res)), 0) == -1 || c->read(hf, fb, 8) != 8)
		{
			e = FDIERROR_CORRUPT_CABINET;
			goto fail;
		}
		data_off[i] = at = rd32(fb);
		blocks = rd16(fb + 4);
		for (b = 0 ; b < blocks ; b++)
		{
			if (c->seek(hf, (long) at, 0) == -1 || c->read(hf, db, 8) != 8)
			{
				e = FDIERROR_CORRUPT_CABINET;
				goto fail;
			}
			at += 8 + h.cbdata_res + rd16(db + 4);
		}
		data_len[i] = at - data_off[i];
		size += data_len[i];
	}
	/* the new cabinet: header as it was (up to the first CFFOLDER), the kept CFFOLDERs, CFFILEs, data */
	hdr_len = h.first_folder;
	pos = hdr_len + keep * (8 + h.cbfolder_res) + files_len;
	size += pos;
	img = (u8*) c->alloc(size + 1);
	if (!img)
	{
		e = FDIERROR_ALLOC_FAIL;
		goto fail;
	}
	if (c->seek(hf, 0, 0) == -1 || c->read(hf, img, hdr_len) != hdr_len)
	{
		e = FDIERROR_CORRUPT_CABINET;
		goto fail;
	}
	img[8] = (u8) size; img[9] = (u8) (size >> 8); img[10] = (u8) (size >> 16); img[11] = (u8) (size >> 24);
	{
		u32 coff = hdr_len + keep * (8 + h.cbfolder_res);
		img[16] = (u8) coff; img[17] = (u8) (coff >> 8); img[18] = (u8) (coff >> 16); img[19] = (u8) (coff >> 24);
	}
	img[26] = (u8) keep; img[27] = (u8) (keep >> 8);
	img[28] = (u8) nfiles; img[29] = (u8) (nfiles >> 8);
	f = img + hdr_len;
	for (i = 0 ; i < keep ; i++)
	{
		/* the CFFOLDER as it was (reserved bytes included), its data at the new place */
		if (c->seek(hf, (long) (h.first_folder + i * (8 + h.cbfolder_res)), 0) == -1 ||
				c->read(hf, f, 8 + h.cbfolder_res) != (UINT) (8 + h.cbfolder_res))
		{
			e = FDIERROR_CORRUPT_CABINET;
			goto fail;
		}
		f[0] = (u8) pos; f[1] = (u8) (pos >> 8); f[2] = (u8) (pos >> 16); f[3] = (u8) (pos >> 24);
		pos += data_len[i];
		f += 8 + h.cbfolder_res;
	}
	for (i = 0 ; i < h.cFiles ; i++)
	{
		unsigned n;
		if (kept_folder(&h, files[i].folder) >= keep)
			continue;
		/* the CFFILE as it was */
		n = files[i].end - (i ? files[i - 1].end : h.coffFiles);
		if (c->seek(hf, (long) (files[i].end - n), 0) == -1 || c->read(hf, f, n) != n)
		{
			e = FDIERROR_CORRUPT_CABINET;
			goto fail;
		}
		f += n;
	}
	for (i = 0 ; i < keep ; i++)
	{
		if (c->seek(hf, (long) data_off[i], 0) == -1 || c->read(hf, f, data_len[i]) != data_len[i])
		{
			e = FDIERROR_CORRUPT_CABINET;
			goto fail;
		}
		f += data_len[i];
	}
	c->close(hf);
	hf = c->open(pszCabinetName, 0x8000 | 0x0002 | 0x0100 | 0x0200, 0x0100 | 0x0080);   /* _O_RDWR|_O_CREAT|_O_TRUNC */
	if (hf == -1)
	{
		opened = 0;
		e = FDIERROR_TARGET_FILE;
		goto fail;
	}
	if (c->write(hf, img, size) != size)
		e = FDIERROR_TARGET_FILE;
fail:
	if (opened)
		c->close(hf);
	if (files)
		c->release(files);
	if (data_off)
		c->release(data_off);
	if (data_len)
		c->release(data_len);
	if (img)
		c->release(img);
	if (e)
	{
		set_err(c, e);
		return 0;
	}
	return 1;
}
