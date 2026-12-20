/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  MSCMS.DLL for Windows 95 (ICM 2.0, inventory item ICM2): internal declarations shared by mscms.c (handles,
 *  profiles, the API), cmm.c (the colour matching module) and device.c (colour directory, registry, devices).
 */
#ifndef __K95_MSCMS_H
#define __K95_MSCMS_H

#include "../aux95.h"
#include <icm.h>

/* error codes Windows 98 SE's MSCMS leaves (measured, verify/k98icm.c); the negative ones come from its colour
 * matching module */
#define K95_ERR_NO_GAMUT      ((DWORD) -203)   /* CheckColors/CheckBitmapBits on a transform without gamut checking */
#define K95_ERR_BAD_FORMAT    ((DWORD) -209)   /* TranslateBitmapBits into a format of another channel count */
#define K95_ERR_ONE_PROFILE   ((DWORD) -208)   /* CreateMultiProfileTransform with one profile that is not a link */
#define K95_ERR_BAD_LUT       2301             /* a transform the module cannot build */

/* memory */
void* k95_alloc(DWORD n);                      /* zero-filled; NULL when out of memory */
void* k95_realloc(void* p, DWORD n);
void k95_free(void* p);

/* big-endian access */
static __inline DWORD be32(const BYTE* p) { return (DWORD) p[0] << 24 | (DWORD) p[1] << 16 | (DWORD) p[2] << 8 | p[3]; }
static __inline WORD be16(const BYTE* p) { return (WORD) (p[0] << 8 | p[1]); }
static __inline void put32(BYTE* p, DWORD v) { p[0] = (BYTE) (v >> 24); p[1] = (BYTE) (v >> 16); p[2] = (BYTE) (v >> 8); p[3] = (BYTE) v; }
static __inline void put16(BYTE* p, WORD v) { p[0] = (BYTE) (v >> 8); p[1] = (BYTE) v; }

/* a profile: the bytes of an ICC profile as Windows 98 SE keeps them (header fields in the file's byte order) */
typedef struct
{
	BYTE* data;                                /* the image */
	DWORD size;                                /* bytes of the image */
	DWORD access;                              /* PROFILE_READ / PROFILE_READWRITE */
	HANDLE file;                               /* a profile file opened for writing, else INVALID_HANDLE_VALUE */
	BOOL dirty;                                /* changed since it was opened (written back on close) */
	BOOL k95_edited;                           /* the tag table was edited (no size field check against the image) */
} K95PROF;

/* a tag of a profile */
typedef struct { DWORD sig, off, len; } K95TAG;

/* handles */
#define K95H_PROFILE   1
#define K95H_TRANSFORM 2
HANDLE k95_handle_new(void* obj, int type);
void* k95_handle_get(HANDLE h, int type);      /* NULL (ERROR_INVALID_PARAMETER set) when h is not of that type */
void k95_handle_free(HANDLE h);
void k95_lock(void);
void k95_unlock(void);

/* profiles (mscms.c) */
BOOL k95_prof_header_ok(const K95PROF* p);
DWORD k95_prof_count(const K95PROF* p);
BOOL k95_prof_tag(const K95PROF* p, DWORD sig, K95TAG* t);     /* found and inside the image */
const BYTE* k95_prof_tag_data(const K95PROF* p, DWORD sig, DWORD* len);
K95PROF* k95_prof_from_handle(HPROFILE h);
HPROFILE k95_open_profile(PPROFILE prof, DWORD access, DWORD share, DWORD create, BOOL wide);
BOOL k95_required_tags(const K95PROF* p);

/* the colour matching module (cmm.c) */
typedef struct K95XFORM K95XFORM;
K95XFORM* k95_cmm_create(K95PROF** profs, DWORD n, const DWORD* intents, DWORD nintents, DWORD flags, DWORD* err);
void k95_cmm_delete(K95XFORM* x);
BOOL k95_cmm_translate(K95XFORM* x, const COLOR* in, DWORD n, COLOR* out);
BOOL k95_cmm_check(K95XFORM* x, const COLOR* in, DWORD n, BYTE* result);
BOOL k95_cmm_bits(K95XFORM* x, const void* src, BMFORMAT sf, DWORD w, DWORD h, DWORD ss, void* dst, BMFORMAT df, DWORD ds,
                  PBMCALLBACKFN cb, LPARAM lp, BOOL check);
DWORD k95_cmm_in_channels(const K95XFORM* x);
DWORD k95_cmm_out_channels(const K95XFORM* x);
BYTE* k95_cmm_device_link(K95XFORM* x, K95PROF** profs, DWORD n, DWORD intent, DWORD flags, DWORD* size);
double k95_pow(double x, double y);

/* Windows 95 itself (this DLL is served on 95 only; under wine for testing it reports 98) */
static __inline BOOL k95_is_win95(void)
{
	DWORD v = GetVersion();
	return LOBYTE(LOWORD(v)) == 4 && HIBYTE(LOWORD(v)) == 0;
}

/* devices, directories and the registry (device.c) */
BOOL k95_color_dir(char* buf, DWORD size);     /* the colour directory without a trailing backslash */
void k95_sig_name(DWORD sig, char* s);          /* 'mntr' -> "mntr" */
void k95_now(BYTE* p);                          /* the current date and time as an ICC dateTimeNumber */

#endif
