/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  MSCMS.DLL for Windows 95: Image Color Management 2.0 (inventory item ICM2). Windows 98 SE has ICM 2.0
 *  (MSCMS.DLL 5.00.1977.1 with 58 exports, ICM32.DLL 2.0 as its colour matching module); Microsoft never shipped
 *  ICM 2.0 for Windows 95 (95 has ICM 1.0 only: ICM32.DLL 4.00.408, used by GDI), so programs importing MSCMS.DLL
 *  did not start (the Flash Player 11.2 setup). KernelEx-95 serves this DLL to the programs it runs (KnownDLLs95).
 *
 *  Written from the public ICC specification (ICC.1:1998-09, profile format 2.x) and Microsoft's public ICM 2.0
 *  documentation; every answer where those leave room was measured by calling Windows 98 SE's MSCMS.DLL as a
 *  black box (under wine reporting Windows 98, with 98's ICM32.DLL beside it) with verify/k98icm.c. No Microsoft
 *  code was looked at. This file: handles, profiles (open, header, tags, edits, validity), profiles from a
 *  LOGCOLORSPACE, and the transform entry points (the colour matching itself is in cmm.c, devices, directories
 *  and the registry in device.c).
 *
 *  Profiles are kept as Windows 98 SE keeps them: the bytes of the ICC profile, checked when used, not when opened
 *  (measured: a file profile always opens, a text file too; the header functions then fail with
 *  ERROR_INVALID_PROFILE; a memory profile is checked at once and copied - the caller's buffer is never changed).
 *  The header's own size field is the profile's size (GetColorProfileFromHandle, the file written on close).
 *  A header is usable while the image has 132 bytes, the size field is at least 132 and the signature is "acsp".
 *  Edits (SetColorProfileElementSize/Reference, SetColorProfileElement on a shared tag) move the bytes in place
 *  as 98 SE does (described before set_size).
 */
#include "mscms.h"
#include <string.h>

static CRITICAL_SECTION cs;
static HANDLE heap;

void* k95_alloc(DWORD n) { return HeapAlloc(heap, HEAP_ZERO_MEMORY, n ? n : 1); }
void* k95_realloc(void* p, DWORD n) { return p ? HeapReAlloc(heap, HEAP_ZERO_MEMORY, p, n ? n : 1) : k95_alloc(n); }
void k95_free(void* p) { if (p) HeapFree(heap, 0, p); }
void k95_lock(void) { EnterCriticalSection(&cs); }
void k95_unlock(void) { LeaveCriticalSection(&cs); }

/******************************** handles ********************************/

/* a handle is (index + 1) * 8 + 0x4B950000 into this table; anything else is ERROR_INVALID_PARAMETER as on 98 SE */
#define HBASE 0x4B950000
static struct { void* obj; int type; } *htab;
static DWORD hcount;

HANDLE k95_handle_new(void* obj, int type)
{
	DWORD i;
	HANDLE h = NULL;
	k95_lock();
	for (i = 0 ; i < hcount && htab[i].obj ; i++)
		;
	if (i == hcount && hcount < 0x8000)
	{
		void* t = k95_realloc(htab, (hcount + 64) * sizeof(*htab));
		if (t)
		{
			htab = t;
			hcount += 64;
		}
	}
	if (i < hcount)
	{
		htab[i].obj = obj;
		htab[i].type = type;
		h = (HANDLE) (HBASE + (i + 1) * 8);
	}
	k95_unlock();
	if (!h)
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
	return h;
}

static int hindex(HANDLE h)
{
	DWORD v = (DWORD) h - HBASE;
	if ((DWORD) h < HBASE || v & 7 || v / 8 == 0 || v / 8 > hcount)
		return -1;
	return v / 8 - 1;
}

void* k95_handle_get(HANDLE h, int type)
{
	int i;
	void* o = NULL;
	k95_lock();
	i = hindex(h);
	if (i >= 0 && htab[i].obj && htab[i].type == type)
		o = htab[i].obj;
	k95_unlock();
	if (!o)
		SetLastError(ERROR_INVALID_PARAMETER);
	return o;
}

void k95_handle_free(HANDLE h)
{
	int i;
	k95_lock();
	if ((i = hindex(h)) >= 0)
		htab[i].obj = NULL;
	k95_unlock();
}

/******************************** profiles ********************************/

BOOL k95_prof_header_ok(const K95PROF* p)
{
	return p->size >= 132 && be32(p->data) >= 132 && be32(p->data + 36) == 'acsp';
}

DWORD k95_prof_count(const K95PROF* p)
{
	return be32(p->data + 128);
}

/* the table entry of tag sig (the first one), inside the image; FALSE when there is none */
static BOOL find_entry(const K95PROF* p, DWORD sig, K95TAG* t)
{
	DWORD n = k95_prof_count(p), i;
	for (i = 0 ; i < n && 132 + 12 * (i + 1) <= p->size ; i++)
	{
		const BYTE* e = p->data + 132 + 12 * i;
		if (be32(e) == sig)
		{
			t->sig = sig;
			t->off = be32(e + 4);
			t->len = be32(e + 8);
			return TRUE;
		}
	}
	return FALSE;
}

BOOL k95_prof_tag(const K95PROF* p, DWORD sig, K95TAG* t)
{
	return k95_prof_header_ok(p) && find_entry(p, sig, t);
}

/* a tag's data when it lies inside the image */
const BYTE* k95_prof_tag_data(const K95PROF* p, DWORD sig, DWORD* len)
{
	K95TAG t;
	if (!k95_prof_tag(p, sig, &t) || t.off > p->size || t.len > p->size - t.off)
		return NULL;
	*len = t.len;
	return p->data + t.off;
}

/* another table entry points at the same data */
static BOOL shared(const K95PROF* p, const K95TAG* t)
{
	DWORD n = k95_prof_count(p), i;
	for (i = 0 ; i < n && 132 + 12 * (i + 1) <= p->size ; i++)
	{
		const BYTE* e = p->data + 132 + 12 * i;
		if (be32(e) != t->sig && be32(e + 4) == t->off)
			return TRUE;
	}
	return FALSE;
}

K95PROF* k95_prof_from_handle(HPROFILE h)
{
	return (K95PROF*) k95_handle_get(h, K95H_PROFILE);
}

/* a tag of the class's required set is there (ICC.1:1998-09 6.3; the sets Windows 98 SE asks for were measured:
 * desc, cprt and wtpt for every device class, the matrix/TRC tags only with RGB data, kTRC only with gray data,
 * output profiles need all six LUTs and gamt, input profiles A2B0 without B2A0) */
static BOOL has(const K95PROF* p, DWORD sig)
{
	K95TAG t;
	return find_entry(p, sig, &t);
}

BOOL k95_required_tags(const K95PROF* p)
{
	DWORD cls = be32(p->data + 12), space = be32(p->data + 16);
	BOOL matrix = space == 'RGB ' && has(p, 'rXYZ') && has(p, 'gXYZ') && has(p, 'bXYZ') && has(p, 'rTRC')
	              && has(p, 'gTRC') && has(p, 'bTRC');
	BOOL gray = space == 'GRAY' && has(p, 'kTRC');
	if (!has(p, 'desc') || !has(p, 'cprt'))
		return FALSE;
	switch (cls)
	{
	case 'scnr':
		return has(p, 'wtpt') && (matrix || gray || has(p, 'A2B0'));
	case 'mntr':
		return has(p, 'wtpt') && (matrix || gray || (has(p, 'A2B0') && has(p, 'B2A0')));
	case 'prtr':
		return has(p, 'wtpt') && (gray || (has(p, 'A2B0') && has(p, 'A2B1') && has(p, 'A2B2') && has(p, 'B2A0')
		       && has(p, 'B2A1') && has(p, 'B2A2') && has(p, 'gamt')));
	case 'link':
		return has(p, 'A2B0') && has(p, 'pseq');
	case 'spac':
		return has(p, 'wtpt') && has(p, 'A2B0') && has(p, 'B2A0');
	case 'abst':
		return has(p, 'wtpt') && has(p, 'A2B0');
	case 'nmcl':
		return has(p, 'wtpt') && has(p, 'ncl2');
	}
	return FALSE;
}

static K95PROF* new_prof(DWORD size)
{
	K95PROF* p = (K95PROF*) k95_alloc(sizeof(K95PROF));
	if (!p)
		return NULL;
	p->data = (BYTE*) k95_alloc(size < 132 ? 132 : size);
	if (!p->data)
	{
		k95_free(p);
		return NULL;
	}
	p->size = size;
	p->file = INVALID_HANDLE_VALUE;
	return p;
}

static void free_prof(K95PROF* p)
{
	if (p->file != INVALID_HANDLE_VALUE)
		CloseHandle(p->file);
	k95_free(p->data);
	k95_free(p);
}

/* "name" without a folder is a file in the colour directory */
static void profile_path(const char* name, char* path)
{
	if (*name && !strchr(name, '\\') && !strchr(name, '/') && !strchr(name, ':') && k95_color_dir(path, MAX_PATH)
	    && strlen(path) + strlen(name) + 2 <= MAX_PATH)
	{
		strcat(path, "\\");
		strcat(path, name);
	}
	else
		lstrcpynA(path, name, MAX_PATH);
}

/* Windows 95 has no "sRGB Color Space Profile.icm" (98 SE's standard profile; GetStandardColorSpaceProfile still
 * names it, as 98 SE does): reading that file when it is missing gives this profile of KernelEx's own, built from
 * IEC 61966-2-1 (the sRGB curve as 1024 points, the primaries adapted to D50 with the Bradford transform as ICC
 * publishes them). Nothing is written to the system. */
static const char srgb_desc[] = "sRGB IEC61966-2.1 (KernelEx)";
static const char srgb_cprt[] = "No copyright, use freely";

static const BYTE* builtin_srgb(DWORD* n)
{
	static BYTE* d;
	static DWORD size;
	k95_lock();
	if (!d)
	{
		static const DWORD sigs[9] = { 'desc', 'cprt', 'wtpt', 'rXYZ', 'gXYZ', 'bXYZ', 'rTRC', 'gTRC', 'bTRC' };
		static const LONG xyz[4][3] = {
			{ 63190, 65536, 54061 },             /* D50: 0.9642, 1, 0.8249 */
			{ 28579, 14582, 913 },               /* 0.4360747 0.2225045 0.0139322 */
			{ 25236, 46981, 6364 },              /* 0.3850649 0.7168786 0.0971045 */
			{ 9377, 3973, 46804 } };             /* 0.1430804 0.0606169 0.7141733 */
		DWORD off[9], len[9], i, o = 132 + 9 * 12;
		len[0] = 12 + sizeof(srgb_desc) + 8 + 3 + 67;
		len[1] = 8 + sizeof(srgb_cprt);
		for (i = 2 ; i < 6 ; i++)
			len[i] = 20;
		len[6] = len[7] = len[8] = 12 + 2 * 1024;
		for (i = 0 ; i < 9 ; i++)
		{
			o = (o + 3) & ~3;
			off[i] = i > 6 ? off[6] : o;
			if (i <= 6)
				o += len[i];
		}
		size = (o + 3) & ~3;
		if ((d = (BYTE*) k95_alloc(size)) != NULL)
		{
			put32(d, size);
			put32(d + 8, 0x02100000);
			put32(d + 12, 'mntr');
			put32(d + 16, 'RGB ');
			put32(d + 20, 'XYZ ');
			put16(d + 24, 1999);
			put16(d + 26, 1);
			put16(d + 28, 1);
			put32(d + 36, 'acsp');
			put32(d + 40, 'MSFT');
			put32(d + 48, 'IEC ');
			put32(d + 52, 'sRGB');
			put32(d + 68, 0xf6d6);
			put32(d + 72, 0x10000);
			put32(d + 76, 0xd32d);
			put32(d + 128, 9);
			for (i = 0 ; i < 9 ; i++)
			{
				put32(d + 132 + 12 * i, sigs[i]);
				put32(d + 136 + 12 * i, off[i]);
				put32(d + 140 + 12 * i, len[i]);
			}
			put32(d + off[0], 'desc');
			put32(d + off[0] + 8, sizeof(srgb_desc));
			memcpy(d + off[0] + 12, srgb_desc, sizeof(srgb_desc));
			put32(d + off[1], 'text');
			memcpy(d + off[1] + 8, srgb_cprt, sizeof(srgb_cprt));
			for (i = 0 ; i < 4 ; i++)
			{
				put32(d + off[2 + i], 'XYZ ');
				put32(d + off[2 + i] + 8, xyz[i][0]);
				put32(d + off[2 + i] + 12, xyz[i][1]);
				put32(d + off[2 + i] + 16, xyz[i][2]);
			}
			put32(d + off[6], 'curv');
			put32(d + off[6] + 8, 1024);
			for (i = 0 ; i < 1024 ; i++)
			{
				double v = i / 1023.0, y = v <= 0.04045 ? v / 12.92 : k95_pow((v + 0.055) / 1.055, 2.4);
				put16(d + off[6] + 12 + 2 * i, (WORD) (y * 65535 + 0.5));
			}
		}
	}
	k95_unlock();
	*n = size;
	return d;
}

/* the standard sRGB profile's file name (in the colour directory) */
static BOOL is_std_srgb(const char* path)
{
	char p[MAX_PATH];
	if (!k95_color_dir(p, MAX_PATH - 32))
		return FALSE;
	strcat(p, "\\sRGB Color Space Profile.icm");
	return !lstrcmpiA(p, path);
}

HPROFILE k95_open_profile(PPROFILE prof, DWORD access, DWORD share, DWORD create, BOOL wide)
{
	K95PROF* p;
	HPROFILE h;
	if (!prof || (access != PROFILE_READ && access != PROFILE_READWRITE) || !prof->pProfileData)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	if (prof->dwType == PROFILE_MEMBUFFER)
	{
		const BYTE* d = (const BYTE*) prof->pProfileData;
		DWORD n = prof->cbDataSize;
		if (IsBadReadPtr(d, 4))
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return NULL;
		}
		if (!n)                                  /* measured: size 0 is the header's size */
			n = be32(d);
		if (n < 132 || be32(d) > n || IsBadReadPtr(d, n) || be32(d + 36) != 'acsp' || be32(d) < 132)
		{
			SetLastError(ERROR_INVALID_PROFILE);
			return NULL;
		}
		if (!(p = new_prof(n)))
			return NULL;
		memcpy(p->data, d, n);
	}
	else if (prof->dwType == PROFILE_FILENAME)
	{
		char name[MAX_PATH], path[MAX_PATH];
		HANDLE f;
		BOOL created;
		DWORD n, got;
		if (create < CREATE_NEW || create > TRUNCATE_EXISTING)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return NULL;
		}
		if (wide)
		{
			if (!WideCharToMultiByte(CP_ACP, 0, (LPCWSTR) prof->pProfileData, -1, name, sizeof(name), NULL, NULL))
				return NULL;
		}
		else
			lstrcpynA(name, (const char*) prof->pProfileData, sizeof(name));
		profile_path(name, path);
		f = CreateFileA(path, access == PROFILE_READWRITE ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ, share, NULL,
		                create, FILE_ATTRIBUTE_NORMAL, NULL);
		if (f == INVALID_HANDLE_VALUE)
		{
			DWORD e = GetLastError(), n;
			PROFILE m;
			if ((e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) && access == PROFILE_READ
			    && (create == OPEN_EXISTING || create == OPEN_ALWAYS) && is_std_srgb(path)
			    && (m.pProfileData = (PVOID) builtin_srgb(&n)) != NULL)
			{
				m.dwType = PROFILE_MEMBUFFER;
				m.cbDataSize = n;
				return k95_open_profile(&m, access, share, create, FALSE);
			}
			SetLastError(e);
			return NULL;
		}
		n = GetFileSize(f, NULL);
		created = create == CREATE_NEW || create == CREATE_ALWAYS || create == TRUNCATE_EXISTING
		          || (create == OPEN_ALWAYS && !n);
		if (created)
		{
			/* a new profile: Windows 98 SE's (measured) - size 132, the version bytes 00 00 00 02, "acsp" */
			if (!(p = new_prof(132)))
			{
				CloseHandle(f);
				return NULL;
			}
			put32(p->data, 132);
			p->data[11] = 2;
			put32(p->data + 36, 'acsp');
			p->dirty = TRUE;
		}
		else
		{
			if (!n || n == 0xffffffff || !(p = new_prof(n)))
			{
				CloseHandle(f);
				SetLastError(ERROR_INVALID_PROFILE);
				return NULL;
			}
			if (!ReadFile(f, p->data, n, &got, NULL) || got != n)
			{
				CloseHandle(f);
				free_prof(p);
				SetLastError(ERROR_INVALID_PROFILE);
				return NULL;
			}
		}
		if (access == PROFILE_READWRITE)
			p->file = f;
		else
			CloseHandle(f);
		SetLastError(0);                         /* measured: 0 after every file opened, OPEN_ALWAYS too */
	}
	else
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	p->access = access;
	if (!(h = k95_handle_new(p, K95H_PROFILE)))
		free_prof(p);
	return h;
}

X95 HPROFILE WINAPI x95_OpenColorProfileA(PPROFILE prof, DWORD access, DWORD share, DWORD create)
{
	return k95_open_profile(prof, access, share, create, FALSE);
}

X95 HPROFILE WINAPI x95_OpenColorProfileW(PPROFILE prof, DWORD access, DWORD share, DWORD create)
{
	return k95_open_profile(prof, access, share, create, TRUE);
}

/* the profile's bytes as GetColorProfileFromHandle gives them: the header's size, zeros past the image */
static void copy_out(const K95PROF* p, BYTE* buf, DWORD n)
{
	DWORD k = n < p->size ? n : p->size;
	memcpy(buf, p->data, k);
	if (n > k)
		memset(buf + k, 0, n - k);
}

/* n bytes of the image from off; bytes past the image (only an edited profile has entries reaching there) as zeros */
static void img_read(const K95PROF* p, DWORD off, DWORD n, BYTE* buf)
{
	DWORD k = off < p->size ? p->size - off : 0;
	if (k > n)
		k = n;
	memcpy(buf, p->data + off, k);
	memset(buf + k, 0, n - k);
}

static DWORD header_size(const K95PROF* p)
{
	return p->size >= 4 ? be32(p->data) : 0;
}

X95 BOOL WINAPI x95_CloseColorProfile(HPROFILE h)
{
	K95PROF* p = k95_prof_from_handle(h);
	if (!p)
		return FALSE;
	k95_handle_free(h);
	if (p->file != INVALID_HANDLE_VALUE && p->dirty)
	{
		DWORD n = header_size(p), w;
		BYTE* b = (BYTE*) k95_alloc(n);
		if (b)
		{
			copy_out(p, b, n);
			SetFilePointer(p->file, 0, NULL, FILE_BEGIN);
			WriteFile(p->file, b, n, &w, NULL);
			SetEndOfFile(p->file);
			k95_free(b);
		}
	}
	free_prof(p);
	return TRUE;
}

X95 BOOL WINAPI x95_GetColorProfileFromHandle(HPROFILE h, PBYTE buf, PDWORD size)
{
	K95PROF* p = k95_prof_from_handle(h);
	DWORD n;
	if (!p)
		return FALSE;
	if (!size)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	n = header_size(p);
	if (!buf || *size < n)
	{
		*size = n;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	copy_out(p, buf, n);
	*size = n;
	return TRUE;
}

/* the header in host byte order (every DWORD swapped, the reserved bytes as they are) */
static void header_out(const BYTE* d, PPROFILEHEADER ph)
{
	DWORD i, *o = (DWORD*) ph;
	for (i = 0 ; i < 21 ; i++)
		o[i] = be32(d + 4 * i);
	memcpy(ph->phReserved, d + 84, 44);
}

static void header_in(BYTE* d, const PROFILEHEADER* ph)
{
	DWORD i;
	const DWORD* s = (const DWORD*) ph;
	for (i = 0 ; i < 21 ; i++)
		put32(d + 4 * i, s[i]);
	memcpy(d + 84, ph->phReserved, 44);
}

X95 BOOL WINAPI x95_GetColorProfileHeader(HPROFILE h, PPROFILEHEADER ph)
{
	K95PROF* p = k95_prof_from_handle(h);
	if (!p)
		return FALSE;
	if (!ph)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	header_out(p->data, ph);
	return TRUE;
}

X95 BOOL WINAPI x95_SetColorProfileHeader(HPROFILE h, PPROFILEHEADER ph)
{
	K95PROF* p = k95_prof_from_handle(h);
	if (!p)
		return FALSE;
	if (!ph)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (p->access != PROFILE_READWRITE)
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	if (p->size < 132)
	{
		BYTE* d = (BYTE*) k95_realloc(p->data, 132);
		if (!d)
			return FALSE;
		p->data = d;
		p->size = 132;
	}
	header_in(p->data, ph);
	p->dirty = TRUE;
	return TRUE;
}

X95 BOOL WINAPI x95_GetCountColorProfileElements(HPROFILE h, PDWORD count)
{
	K95PROF* p = k95_prof_from_handle(h);
	if (!p)
		return FALSE;
	if (!count)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	*count = k95_prof_count(p);
	return TRUE;
}

X95 BOOL WINAPI x95_GetColorProfileElementTag(HPROFILE h, DWORD index, PTAGTYPE tag)
{
	K95PROF* p = k95_prof_from_handle(h);
	if (!p)
		return FALSE;
	if (!tag || !index)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	if (index > k95_prof_count(p))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (index > (p->size - 132) / 12)          /* 12 * index can wrap */
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	*tag = be32(p->data + 132 + 12 * (index - 1));
	return TRUE;
}

X95 BOOL WINAPI x95_IsColorProfileTagPresent(HPROFILE h, TAGTYPE tag, PBOOL present)
{
	K95PROF* p = k95_prof_from_handle(h);
	K95TAG t;
	if (!p)
		return FALSE;
	if (!present)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	*present = find_entry(p, tag, &t);
	return TRUE;
}

X95 BOOL WINAPI x95_IsColorProfileValid(HPROFILE h, PBOOL valid)
{
	K95PROF* p = k95_prof_from_handle(h);
	if (!p)
		return FALSE;
	if (!valid)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	/* measured: an unusable header is TRUE with FALSE, missing required tags FALSE with FALSE */
	if (!k95_prof_header_ok(p))
	{
		*valid = FALSE;
		return TRUE;
	}
	*valid = k95_required_tags(p);
	return *valid;
}

X95 BOOL WINAPI x95_GetColorProfileElement(HPROFILE h, TAGTYPE tag, DWORD offset, PDWORD size, PVOID buf, PBOOL ref)
{
	K95PROF* p = k95_prof_from_handle(h);
	K95TAG t;
	DWORD n;
	if (!p)
		return FALSE;
	if (!size || !ref)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	if (!find_entry(p, tag, &t))
	{
		SetLastError(ERROR_TAG_NOT_FOUND);
		return FALSE;
	}
	if ((t.off > p->size || t.len > p->size - t.off) && !p->k95_edited)
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	if (!buf)
	{
		*ref = shared(p, &t);
		*size = t.len;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	if (offset >= t.len)                       /* measured: the offset of the end too */
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*ref = shared(p, &t);
	n = t.len - offset;
	if (n > *size)
		n = *size;
	img_read(p, t.off + offset, n, (BYTE*) buf);
	*size = n;
	return TRUE;
}

/* checks shared by the Set functions: the handle, write access, a usable header */
static K95PROF* writable(HPROFILE h)
{
	K95PROF* p = k95_prof_from_handle(h);
	if (!p)
		return NULL;
	if (p->access != PROFILE_READWRITE)
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return NULL;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return NULL;
	}
	return p;
}

static BOOL set_size(K95PROF* p, TAGTYPE tag, DWORD size);
static BOOL img_need(K95PROF* p, DWORD n);

X95 BOOL WINAPI x95_SetColorProfileElement(HPROFILE h, TAGTYPE tag, DWORD offset, PDWORD size, PVOID buf)
{
	K95PROF* p;
	K95TAG t;
	DWORD n;
	if (!size || !buf)
	{
		if (k95_prof_from_handle(h))
			SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(p = writable(h)))
		return FALSE;
	if (!p->k95_edited && be32(p->data) > p->size)
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	if (!find_entry(p, tag, &t))
	{
		SetLastError(ERROR_TAG_NOT_FOUND);
		return FALSE;
	}
	if ((t.off > p->size || t.len > p->size - t.off) && !p->k95_edited)
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	/* a shared tag: 98 SE first resizes the tag with the swapped name (see the edits below), then writes into the
	 * shared data */
	if (shared(p, &t))
	{
		if (!set_size(p, (tag >> 24) | (tag >> 8 & 0xff00) | (tag << 8 & 0xff0000) | (tag << 24), t.len))
			return FALSE;
		find_entry(p, tag, &t);
	}
	if (offset >= t.len)                       /* measured: the offset of the end too */
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	n = t.len - offset;
	if (n > *size)
		n = *size;
	/* in an edited profile an entry can reach past the size field (see set_size): 98 SE writes there and reads the
	 * bytes back, so the image grows to hold them (never past what an image may hold; dropped beyond that) */
	if (t.off <= 0x40000000 && offset <= 0x40000000 && t.off + offset + n > p->size)
	{
		DWORD le = GetLastError();
		img_need(p, t.off + offset + n);
		SetLastError(le);
	}
	if (t.off + offset < p->size)
		memcpy(p->data + t.off + offset, buf, n < p->size - (t.off + offset) ? n : p->size - (t.off + offset));
	*size = n;
	p->dirty = TRUE;
	return TRUE;
}

/* Edits that change the tag table work on the bytes in place, as Windows 98 SE's MSCMS does (measured as a black
 * box with verify/k98icm.c [edit] and single-step edit sequences; T is the header's size field, R4 rounds up to 4):
 * - a new tag (SetColorProfileElementSize of a missing tag): its table entry is added at the end of the table, the
 *   data behind the table moves 12 bytes up, every offset grows by 12; its zeroed data starts at R4(T + 12); T
 *   becomes that offset plus the size (not rounded).
 * - SetColorProfileElementReference: the entry is added the same way with the other tag's (moved) offset and size;
 *   T becomes R4(T) + 12.
 * - resizing a tag no other entry shares: the data behind it moves by R4(new) - R4(old), so do the offsets behind
 *   it and T; its size becomes the new one.
 * - resizing a shared tag: it gets a new zeroed block of the new size at R4(T), T = its end, but its table entry
 *   keeps the old size.
 * - removing (size 0) a tag no other entry shares: its R4(size) bytes and its entry go, T = R4(T) - R4(size) - 12;
 *   removing a shared tag removes only its entry, T - 12.
 * - SetColorProfileElement on a shared tag first resizes a tag named with the bytes of the tag swapped ('rTRC' ->
 *   'CRTr') to the tag's size (added when missing), then writes into the shared data.
 * An entry can be left pointing past T this way (a shared tag shrunk, the last tag grown within its padding); 98 SE
 * then reads and writes past its buffer. Here, in an edited profile, bytes never written past the image read as
 * zeros (98's buffer gave zeros under wine) and SetColorProfileElement grows the image so what it writes there reads
 * back, as on 98 SE (the closest safe answer: 98 SE's write itself overruns its heap block). Before the first edit,
 * a size field larger than the image is
 * ERROR_INVALID_PROFILE, as on 98 SE; a size field inside the tag table (98 SE faults) is ERROR_INVALID_PROFILE. */
#define R4(x) (((x) + 3) & ~3)

/* the image holds at least n bytes (zeros added) */
static BOOL img_need(K95PROF* p, DWORD n)
{
	BYTE* d;
	if (n <= p->size)
		return TRUE;
	if (n > 0x40000000 || !(d = (BYTE*) k95_realloc(p->data, n)))
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	memset(d + p->size, 0, n - p->size);
	p->data = d;
	p->size = n;
	return TRUE;
}

/* the size field and the tag count of a profile about to be edited; FALSE (error set) when it cannot be */
static BOOL edit_begin(K95PROF* p, DWORD* t, DWORD* n)
{
	*t = be32(p->data);
	*n = k95_prof_count(p);
	if ((!p->k95_edited && *t > p->size) || *n > (*t - 132) / 12)
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	return img_need(p, *t);
}

/* the end of an edit: the new size field, zeros past it */
static BOOL edit_end(K95PROF* p, DWORD t)
{
	put32(p->data, t);
	p->k95_edited = TRUE;
	p->dirty = TRUE;
	if (!img_need(p, t))
		return FALSE;
	memset(p->data + t, 0, p->size - t);
	return TRUE;
}

/* every table entry's offset moves by delta (only those above "above" when that is not ~0) */
static void edit_shift(K95PROF* p, DWORD n, DWORD above, DWORD delta)
{
	DWORD i;
	for (i = 0 ; i < n ; i++)
	{
		BYTE* e = p->data + 132 + 12 * i;
		DWORD o = be32(e + 4);
		if (above == ~0u || o > above)
			put32(e + 4, o + delta);
	}
}

static int entry_index(const K95PROF* p, DWORD n, DWORD sig)
{
	DWORD i;
	for (i = 0 ; i < n ; i++)
		if (be32(p->data + 132 + 12 * i) == sig)
			return i;
	return -1;
}

/* a new table entry (sig, offset, size) at the end of the table; the data behind it moves up 12 bytes */
static BOOL edit_add_entry(K95PROF* p, DWORD t, DWORD n, DWORD sig, DWORD off, DWORD len, DWORD need)
{
	DWORD tend = 132 + 12 * n;
	if (!img_need(p, need > t + 12 ? need : t + 12))
		return FALSE;
	memmove(p->data + tend + 12, p->data + tend, t - tend);
	edit_shift(p, n, ~0u, 12);
	put32(p->data + tend, sig);
	put32(p->data + tend + 4, off);
	put32(p->data + tend + 8, len);
	put32(p->data + 128, n + 1);
	return TRUE;
}

static BOOL set_size(K95PROF* p, TAGTYPE tag, DWORD size)
{
	DWORD t, n, o, l, tend;
	K95TAG tg;
	int i;
	BYTE* e;
	if (!edit_begin(p, &t, &n))
		return FALSE;
	i = entry_index(p, n, tag);
	if (i < 0)
	{
		DWORD off = R4(t + 12);
		if (!size)
		{
			SetLastError(ERROR_TAG_NOT_FOUND);
			return FALSE;
		}
		if (size > 0x40000000 || !edit_add_entry(p, t, n, tag, off, size, off + size))
		{
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return FALSE;
		}
		memset(p->data + t + 12, 0, off + size - (t + 12));
		return edit_end(p, off + size);
	}
	e = p->data + 132 + 12 * i;
	tg.sig = tag;
	tg.off = o = be32(e + 4);
	l = be32(e + 8);
	tend = 132 + 12 * n;
	if (o > 0x40000000 || l > 0x40000000)
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	if (shared(p, &tg))
	{
		if (!size)
		{
			/* only the entry goes */
			memmove(e, e + 12, t - (132 + 12 * (i + 1)));
			put32(p->data + 128, n - 1);
			edit_shift(p, n - 1, ~0u, (DWORD) -12);
			return edit_end(p, t - 12);
		}
		else
		{
			DWORD off = R4(t);
			if (size > 0x40000000 || !img_need(p, off + size))
				return FALSE;
			memset(p->data + t, 0, off + size - t);
			put32(p->data + 132 + 12 * i + 4, off);
			return edit_end(p, off + size);
		}
	}
	if (!size)
	{
		DWORD t4 = R4(t), l4 = R4(l), src = o + l4, nt;
		if (t4 < l4 + 12 || t4 - l4 - 12 < tend - 12 || !img_need(p, t4))
		{
			SetLastError(ERROR_INVALID_PROFILE);
			return FALSE;
		}
		if (t4 > src)                          /* o < src, both below 2^31 */
			memmove(p->data + o, p->data + src, t4 - src);
		edit_shift(p, n, o, (DWORD) -(LONG) l4);
		nt = t4 - l4;
		e = p->data + 132 + 12 * i;
		memmove(e, e + 12, nt - (132 + 12 * (i + 1)));
		put32(p->data + 128, n - 1);
		edit_shift(p, n - 1, ~0u, (DWORD) -12);
		return edit_end(p, nt - 12);
	}
	else
	{
		DWORD l4 = R4(l), s4 = R4(size), src = o + l4, dst = o + s4, cnt = t > src ? t - src : 0, nt = t + s4 - l4;
		if (size > 0x40000000 || t + s4 < l4 || nt < tend)
		{
			SetLastError(ERROR_INVALID_PROFILE);
			return FALSE;
		}
		if ((cnt && !img_need(p, dst + cnt)) || !img_need(p, nt))
			return FALSE;
		memmove(p->data + dst, p->data + src, cnt);
		if (s4 > l4 && src < p->size)
			memset(p->data + src, 0, s4 - l4 < p->size - src ? s4 - l4 : p->size - src);
		edit_shift(p, n, o, s4 - l4);
		put32(p->data + 132 + 12 * i + 8, size);
		return edit_end(p, nt);
	}
}

X95 BOOL WINAPI x95_SetColorProfileElementSize(HPROFILE h, TAGTYPE tag, DWORD size)
{
	K95PROF* p = writable(h);
	if (!p)
		return FALSE;
	return set_size(p, tag, size);
}

X95 BOOL WINAPI x95_SetColorProfileElementReference(HPROFILE h, TAGTYPE tag, TAGTYPE ref)
{
	K95PROF* p = writable(h);
	DWORD t, n;
	int r;
	if (!p)
		return FALSE;
	if (!edit_begin(p, &t, &n))
		return FALSE;
	if (entry_index(p, n, tag) >= 0)
	{
		SetLastError(ERROR_DUPLICATE_TAG);
		return FALSE;
	}
	if ((r = entry_index(p, n, ref)) < 0)
	{
		SetLastError(ERROR_TAG_NOT_FOUND);
		return FALSE;
	}
	{
		const BYTE* e = p->data + 132 + 12 * r;
		if (!edit_add_entry(p, t, n, tag, be32(e + 4) + 12, be32(e + 8), R4(t) + 12))
			return FALSE;
	}
	memset(p->data + t + 12, 0, R4(t) - t);
	return edit_end(p, R4(t) + 12);                /* measured: the size field rounded up first */
}

/******************************** a profile from a LOGCOLORSPACE ********************************/

/* Windows 98 SE's (measured byte for byte, verify/k98icm.c [lcs]): a 538-byte 'scnr' RGB profile with the
 * endpoints adapted to D50 by scaling each XYZ component with D50 / (sum of the three endpoints), gamma curves
 * from the 8.16 gammas, the intent from lcsIntent; the colour space type, signature, version and size fields are
 * not looked at. The copyright text is KernelEx's own (98 SE's names its colour matching module's makers). */
static const BYTE lcs_desc[] = "LogColorSpProfile      ";
static const char lcs_cprt[] = "Made by KernelEx from a logical colour space.  ";

static BOOL lcs_profile(const LOGCOLORSPACEA* l, PBYTE* out)
{
	static const DWORD sigs[9] = { 'desc', 'wtpt', 'rXYZ', 'gXYZ', 'bXYZ', 'rTRC', 'gTRC', 'bTRC', 'cprt' };
	static const DWORD offs[9] = { 240, 354, 374, 394, 414, 434, 450, 466, 482 };
	static const DWORD lens[9] = { 114, 20, 20, 20, 20, 16, 16, 16, 56 };
	static const LONG d50[3] = { 0x3db573ea, 0x40000000, 0x34cb295e };   /* 0.9642, 1, 0.8249 in 2.30 */
	const CIEXYZ* ep = &l->lcsEndpoints.ciexyzRed;
	/* measured: GlobalSize of 98 SE's buffer is below its size - 98 SE hands out a locked moveable block (its DLL
	 * under wine: GlobalHandle(buffer) differs from the buffer, GlobalFlags lock count 1) */
	HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 538);
	BYTE* d = g ? (BYTE*) GlobalLock(g) : NULL;
	DWORD i, c, gam[3];
	if (!d)
	{
		if (g)
			GlobalFree(g);
		return FALSE;
	}
	put32(d, 538);
	put32(d + 4, 'Win ');
	put32(d + 8, 0x02000000);
	put32(d + 12, 'scnr');
	put32(d + 16, 'RGB ');
	put32(d + 20, 'XYZ ');
	k95_now(d + 24);
	put32(d + 36, 'acsp');
	put32(d + 40, 'MSFT');
	put32(d + 48, 'MSFT');
	switch (l->lcsIntent)
	{
	case LCS_GM_BUSINESS: put32(d + 64, INTENT_SATURATION); break;
	case LCS_GM_GRAPHICS: put32(d + 64, INTENT_RELATIVE_COLORIMETRIC); break;
	case LCS_GM_ABS_COLORIMETRIC: put32(d + 64, INTENT_ABSOLUTE_COLORIMETRIC); break;
	}
	for (c = 0 ; c < 3 ; c++)
		put32(d + 68 + 4 * c, d50[c] >> 14);
	put32(d + 80, 'UJK ');
	put32(d + 128, 9);
	for (i = 0 ; i < 9 ; i++)
	{
		put32(d + 132 + 12 * i, sigs[i]);
		put32(d + 136 + 12 * i, offs[i]);
		put32(d + 140 + 12 * i, lens[i]);
	}
	/* desc: the same text as ASCII and as Macintosh ScriptCode */
	put32(d + 240, 'desc');
	put32(d + 248, 24);
	memcpy(d + 252, lcs_desc, 24);
	d[286] = 24;
	memcpy(d + 287, lcs_desc, 24);
	put32(d + 354, 'XYZ ');
	for (c = 0 ; c < 3 ; c++)
		put32(d + 362 + 4 * c, d50[c] >> 14);
	for (i = 0 ; i < 3 ; i++)
	{
		put32(d + 374 + 20 * i, 'XYZ ');
		for (c = 0 ; c < 3 ; c++)
		{
			LONG s = (&ep[0].ciexyzX)[c] + (&ep[1].ciexyzX)[c] + (&ep[2].ciexyzX)[c];
			LONG v = MulDiv((&ep[i].ciexyzX)[c], d50[c], s);
			put32(d + 382 + 20 * i + 4 * c, (DWORD) (v + 8192) >> 14);
		}
	}
	gam[0] = l->lcsGammaRed;
	gam[1] = l->lcsGammaGreen;
	gam[2] = l->lcsGammaBlue;
	for (i = 0 ; i < 3 ; i++)
	{
		put32(d + 434 + 16 * i, 'curv');
		put32(d + 442 + 16 * i, 1);
		put16(d + 446 + 16 * i, (WORD) (gam[i] >> 8));
	}
	put32(d + 482, 'text');
	memcpy(d + 490, lcs_cprt, 48);
	*out = d;
	return TRUE;
}

X95 BOOL WINAPI x95_CreateProfileFromLogColorSpaceA(LPLOGCOLORSPACEA l, PBYTE* out)
{
	if (!l || (out && IsBadWritePtr(out, 4)) || l->lcsFilename[0])
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	/* measured: a NULL buffer pointer is TRUE on 98 SE, the last error left alone. 98 SE stores its block's address
	 * through the NULL pointer (its DLL under wine faults writing address 0; 9x lets the write through) and loses
	 * the block: only the answer is copied, nothing is made or written */
	if (!out)
		return TRUE;
	return lcs_profile(l, out);
}

/* the A structure of a W one (the file name converted) */
static BOOL lcs_a(const LOGCOLORSPACEW* w, LOGCOLORSPACEA* a)
{
	memcpy(a, w, sizeof(LOGCOLORSPACEW) - sizeof(w->lcsFilename));
	a->lcsSize = sizeof(*a);
	return WideCharToMultiByte(CP_ACP, 0, w->lcsFilename, -1, a->lcsFilename, MAX_PATH, NULL, NULL) != 0
	       || !w->lcsFilename[0];
}

X95 BOOL WINAPI x95_CreateProfileFromLogColorSpaceW(LPLOGCOLORSPACEW l, PBYTE* out)
{
	LOGCOLORSPACEA a;
	if (!l || IsBadReadPtr(l, sizeof(*l)) || !lcs_a(l, &a))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return x95_CreateProfileFromLogColorSpaceA(&a, out);
}

/******************************** transforms ********************************/

typedef struct { K95XFORM* x; } XOBJ;

static HTRANSFORM new_transform(K95PROF** profs, DWORD n, const DWORD* intents, DWORD ni, DWORD flags)
{
	DWORD err = 0;
	K95XFORM* x = k95_cmm_create(profs, n, intents, ni, flags, &err);
	HTRANSFORM h;
	if (!x)
	{
		SetLastError(err);
		return NULL;
	}
	if (!(h = k95_handle_new(x, K95H_TRANSFORM)))
		k95_cmm_delete(x);
	else
		SetLastError(0);                     /* measured: 98 SE leaves 0 after every transform it makes */
	return h;
}

/* the profile standing for a colour space: its file when it names one, a profile made from its endpoints and
 * gammas for LCS_CALIBRATED_RGB, else the standard colour space profile of its type (sRGB for the Windows one) */
static HPROFILE lcs_open(const LOGCOLORSPACEA* l)
{
	PROFILE pr;
	char path[MAX_PATH];
	if (l->lcsFilename[0])
	{
		pr.dwType = PROFILE_FILENAME;
		pr.pProfileData = (PVOID) l->lcsFilename;
		pr.cbDataSize = strlen(l->lcsFilename) + 1;
		return k95_open_profile(&pr, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING, FALSE);
	}
	if (l->lcsCSType != LCS_CALIBRATED_RGB)
	{
		/* measured: another type is a standard colour space profile (an unknown one ERROR_FILE_NOT_FOUND) */
		DWORD n = sizeof(path);
		extern BOOL WINAPI x95_GetStandardColorSpaceProfileA(PCSTR, DWORD, PSTR, PDWORD);
		if (!x95_GetStandardColorSpaceProfileA(NULL, l->lcsCSType, path, &n))
			return NULL;
		pr.dwType = PROFILE_FILENAME;
		pr.pProfileData = path;
		pr.cbDataSize = strlen(path) + 1;
		return k95_open_profile(&pr, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING, FALSE);
	}
	{
		BYTE* d;
		HPROFILE h;
		LOGCOLORSPACEA c = *l;
		if (!lcs_profile(&c, &d))
			return NULL;
		pr.dwType = PROFILE_MEMBUFFER;
		pr.pProfileData = d;
		pr.cbDataSize = be32(d);
		h = k95_open_profile(&pr, PROFILE_READ, 0, OPEN_EXISTING, FALSE);
		{
			HGLOBAL g = GlobalHandle(d);
			GlobalUnlock(g);
			GlobalFree(g);
		}
		return h;
	}
}

static DWORD lcs_intent(DWORD gm)
{
	switch (gm)
	{
	case LCS_GM_BUSINESS: return INTENT_SATURATION;
	case LCS_GM_GRAPHICS: return INTENT_RELATIVE_COLORIMETRIC;
	case LCS_GM_ABS_COLORIMETRIC: return INTENT_ABSOLUTE_COLORIMETRIC;
	}
	return INTENT_PERCEPTUAL;
}

X95 HTRANSFORM WINAPI x95_CreateColorTransformA(LPLOGCOLORSPACEA l, HPROFILE dest, HPROFILE target, DWORD flags)
{
	K95PROF* p[3];
	DWORD it[3], n = 0;
	HPROFILE src;
	HTRANSFORM x;
	if (!l || IsBadReadPtr(l, sizeof(*l)) || l->lcsSignature != LCS_SIGNATURE || !dest)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	if (!k95_prof_from_handle(dest) || (target && !k95_prof_from_handle(target)))
		return NULL;
	if (!(src = lcs_open(l)))
		return NULL;
	p[n++] = k95_prof_from_handle(src);
	if (target)
		p[n++] = k95_prof_from_handle(target);
	p[n++] = k95_prof_from_handle(dest);
	/* proofing (Microsoft's documentation of CreateColorTransform and USE_RELATIVE_COLORIMETRIC): the target is
	 * rendered to the destination with the absolute colorimetric intent unless the flag asks for the relative one */
	it[0] = it[1] = it[2] = lcs_intent(l->lcsIntent);
	if (target)
		it[2] = flags & USE_RELATIVE_COLORIMETRIC ? INTENT_RELATIVE_COLORIMETRIC : INTENT_ABSOLUTE_COLORIMETRIC;
	x = new_transform(p, n, it, n, flags);
	x95_CloseColorProfile(src);
	if (x)
		SetLastError(0);
	return x;
}

X95 HTRANSFORM WINAPI x95_CreateColorTransformW(LPLOGCOLORSPACEW l, HPROFILE dest, HPROFILE target, DWORD flags)
{
	LOGCOLORSPACEA a;
	if (!l || IsBadReadPtr(l, sizeof(*l)) || !lcs_a(l, &a))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	return x95_CreateColorTransformA(&a, dest, target, flags);
}

X95 HTRANSFORM WINAPI x95_CreateMultiProfileTransform(PHPROFILE list, DWORD n, PDWORD intents, DWORD ni, DWORD flags,
                                                       DWORD cmm)
{
	K95PROF** p;
	DWORD i;
	HTRANSFORM x;
	/* measured: a colour matching module other than the default one is refused (none is registered on 98 SE) */
	if (!list || !n || n > 0x0fffffff || !intents || !ni || ni > n || cmm != INDEX_DONT_CARE
	    || IsBadReadPtr(list, n * sizeof(HPROFILE))
	    || IsBadReadPtr(intents, ni * sizeof(DWORD)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	if (!(p = (K95PROF**) k95_alloc(n * sizeof(K95PROF*))))
		return NULL;
	for (i = 0 ; i < n ; i++)
		if (!(p[i] = k95_prof_from_handle(list[i])))
		{
			k95_free(p);
			return NULL;
		}
	x = new_transform(p, n, intents, ni, flags);
	k95_free(p);
	return x;
}

X95 BOOL WINAPI x95_DeleteColorTransform(HTRANSFORM h)
{
	K95XFORM* x = (K95XFORM*) k95_handle_get(h, K95H_TRANSFORM);
	if (!x)
		return FALSE;
	k95_handle_free(h);
	k95_cmm_delete(x);
	return TRUE;
}

X95 BOOL WINAPI x95_TranslateColors(HTRANSFORM h, PCOLOR in, DWORD n, COLORTYPE ti, PCOLOR out, COLORTYPE to)
{
	K95XFORM* x = (K95XFORM*) k95_handle_get(h, K95H_TRANSFORM);
	if (!x)
		return FALSE;
	/* measured: the colour types are not looked at, the transform's own spaces are used */
	if (!in || !out || !n || n > 0x0fffffff || IsBadReadPtr(in, n * sizeof(COLOR))
	    || IsBadWritePtr(out, n * sizeof(COLOR)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return k95_cmm_translate(x, in, n, out);
}

X95 BOOL WINAPI x95_CheckColors(HTRANSFORM h, PCOLOR in, DWORD n, COLORTYPE ti, PBYTE result)
{
	K95XFORM* x = (K95XFORM*) k95_handle_get(h, K95H_TRANSFORM);
	if (!x)
		return FALSE;
	if (!in || !result || !n || n > 0x0fffffff || IsBadReadPtr(in, n * sizeof(COLOR)) || IsBadWritePtr(result, n))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return k95_cmm_check(x, in, n, result);
}

X95 BOOL WINAPI x95_TranslateBitmapBits(HTRANSFORM h, PVOID src, BMFORMAT sf, DWORD w, DWORD ht, DWORD ss, PVOID dst,
                                        BMFORMAT df, DWORD ds, PBMCALLBACKFN cb, LPARAM lp)
{
	K95XFORM* x = (K95XFORM*) k95_handle_get(h, K95H_TRANSFORM);
	if (!x)
		return FALSE;
	if (!src || !dst)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return k95_cmm_bits(x, src, sf, w, ht, ss, dst, df, ds, cb, lp, FALSE);
}

X95 BOOL WINAPI x95_CheckBitmapBits(HTRANSFORM h, PVOID src, BMFORMAT sf, DWORD w, DWORD ht, DWORD ss, PBYTE result,
                                    PBMCALLBACKFN cb, LPARAM lp)
{
	K95XFORM* x = (K95XFORM*) k95_handle_get(h, K95H_TRANSFORM);
	if (!x)
		return FALSE;
	if (!src || !result)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return k95_cmm_bits(x, src, sf, w, ht, ss, result, BM_GRAY, 0, cb, lp, TRUE);
}

/* measured on 98 SE for every transform: the default module answers ('Win ', Windows 4.0, version 1.0) */
X95 DWORD WINAPI x95_GetCMMInfo(HTRANSFORM h, DWORD info)
{
	if (!k95_handle_get(h, K95H_TRANSFORM))
		return 0;                            /* measured: 0 for every info of no transform */
	switch (info)
	{
	case CMM_WIN_VERSION: return 0x00040000;
	case CMM_IDENT: return CMM_WINDOWS_DEFAULT;
	case CMM_DLL_VERSION: return 0x00010000;
	}
	return 0;
}

X95 BOOL WINAPI x95_CreateDeviceLinkProfile(PHPROFILE list, DWORD n, PDWORD intents, DWORD ni, DWORD flags,
                                            PBYTE* out, DWORD cmm)
{
	K95PROF** p;
	K95XFORM* x;
	DWORD i, err = 0, size;
	BYTE* d;
	/* measured: a NULL buffer pointer is TRUE with error 0 on 98 SE (the answer only; nothing is written through it) */
	if (!list || n < 2 || n > 0x0fffffff || !intents || !ni || ni > n || cmm != INDEX_DONT_CARE
	    || IsBadReadPtr(list, n * sizeof(HPROFILE)) || (out && IsBadWritePtr(out, sizeof(*out))))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(p = (K95PROF**) k95_alloc(n * sizeof(K95PROF*))))
		return FALSE;
	for (i = 0 ; i < n ; i++)
		if (!(p[i] = k95_prof_from_handle(list[i])))
		{
			k95_free(p);
			return FALSE;
		}
	if (!(x = k95_cmm_create(p, n, intents, ni, flags, &err)))
	{
		k95_free(p);
		SetLastError(err);
		return FALSE;
	}
	d = k95_cmm_device_link(x, p, n, intents[0], flags, &size);
	k95_cmm_delete(x);
	/* measured (98 SE's DLL under wine): 0, or ERROR_TAG_NOT_FOUND (2012) when the last profile has no dmdd tag - the
	 * last of the description lookups for the sequence tag decides */
	err = k95_prof_tag_data(p[n - 1], 'dmdd', &i) ? 0 : ERROR_TAG_NOT_FOUND;
	k95_free(p);
	if (!d)
		return FALSE;
	if (out)
		*out = d;
	else
	{
		HGLOBAL g = GlobalHandle(d);
		GlobalUnlock(g);
		GlobalFree(g);
	}
	SetLastError(err);
	return TRUE;
}

/******************************** named colour profiles ********************************/

/* named colour profiles ('nmcl' with an ncl2 tag, ICC.1 6.5.12): the colours are read from the tag; a profile of
 * another class gets Windows 98 SE's answer, error 2302 (measured) */
static const BYTE* ncl2(HPROFILE h, DWORD* count, DWORD* stride, DWORD* nd)
{
	K95PROF* p = k95_prof_from_handle(h);
	const BYTE* d;
	DWORD len;
	if (!p)
		return NULL;
	if (!k95_prof_header_ok(p) || be32(p->data + 12) != 'nmcl' || !(d = k95_prof_tag_data(p, 'ncl2', &len)) || len < 84
	    || be32(d) != 'ncl2')
	{
		SetLastError(2302);
		return NULL;
	}
	*count = be32(d + 12);
	*nd = be32(d + 16);
	*stride = 32 + 6 + 2 * *nd;
	if (*nd > 8 || *count > (len - 84) / *stride)
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return NULL;
	}
	return d;
}

X95 BOOL WINAPI x95_GetNamedProfileInfo(HPROFILE h, PNAMED_PROFILE_INFO info)
{
	DWORD n, stride, nd;
	const BYTE* d;
	if (!info)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(d = ncl2(h, &n, &stride, &nd)))
		return FALSE;
	info->dwFlags = be32(d + 8);
	info->dwCount = n;
	info->dwCountDevCoordinates = nd;
	memcpy(info->szPrefix, d + 20, 32);
	memcpy(info->szSuffix, d + 52, 32);
	info->szPrefix[31] = info->szSuffix[31] = 0;
	return TRUE;
}

X95 BOOL WINAPI x95_ConvertColorNameToIndex(HPROFILE h, PCOLOR_NAME names, PDWORD idx, DWORD count)
{
	DWORD n, stride, nd, i, k;
	const BYTE* d;
	if (!names || !idx || !count)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(d = ncl2(h, &n, &stride, &nd)))
		return FALSE;
	for (i = 0 ; i < count ; i++)
	{
		for (k = 0 ; k < n ; k++)
			if (!strncmp((const char*) d + 84 + k * stride, names[i], 32))
				break;
		if (k == n)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		idx[i] = k + 1;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_ConvertIndexToColorName(HPROFILE h, PDWORD idx, PCOLOR_NAME names, DWORD count)
{
	DWORD n, stride, nd, i;
	const BYTE* d;
	if (!names || !idx || !count)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(d = ncl2(h, &n, &stride, &nd)))
		return FALSE;
	for (i = 0 ; i < count ; i++)
	{
		if (!idx[i] || idx[i] > n)
		{
			SetLastError(ERROR_INVALID_COLORINDEX);
			return FALSE;
		}
		memcpy(names[i], d + 84 + (idx[i] - 1) * stride, 32);
		names[i][31] = 0;
	}
	return TRUE;
}

/******************************** DLL ********************************/

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	if (reason == DLL_PROCESS_ATTACH)
	{
		heap = GetProcessHeap();
		InitializeCriticalSection(&cs);
		DisableThreadLibraryCalls(inst);
	}
	else if (reason == DLL_PROCESS_DETACH)
		DeleteCriticalSection(&cs);
	return TRUE;
}
