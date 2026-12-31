/*
 *  k98icm - Image Color Management 2.0, MSCMS.DLL (GPL v2). Windows 98 SE has ICM 2.0 (MSCMS.DLL 5.00.1977.1 with
 *  58 exports, ICM32.DLL 2.0 as its colour matching module); Windows 95 has only ICM 1.0 (ICM32.DLL 4.00.408 for
 *  GDI) and no MSCMS.DLL, and KernelEx 95 serves its own to the programs it runs (aux95/mscms, inventory item ICM2).
 *  Calls every MSCMS function and logs its answers, so a log of 98 SE's MSCMS and one of KernelEx 95's can be
 *  compared line by line:
 *    [dir]     GetColorDirectoryA/W (buffer sizes, a machine name)
 *    [std]     Get/SetStandardColorSpaceProfileA/W (restored afterwards)
 *    [open]    OpenColorProfileA/W: file, name only, memory, bad types, access and creation modes, bad data
 *    [prof]    for each test profile: header, tag table, every element (size, CRC-32, first bytes), reference
 *              flags, IsColorProfileValid/TagPresent, GetColorProfileFromHandle
 *    [edit]    SetColorProfileHeader/Element/ElementSize/ElementReference on a memory copy and on a new file
 *    [lcs]     CreateProfileFromLogColorSpaceA/W (sRGB, calibrated RGB, bad structures): the profile it makes
 *    [xform]   CreateColorTransformA/W and CreateMultiProfileTransform (RGB, gray, CMYK, LUT profiles, intents,
 *              flags, proofing, bad arguments), GetCMMInfo, TranslateColors of a fixed colour set into each output
 *              type, TranslateBitmapBits in the bitmap formats, CheckColors, CheckBitmapBits, DeleteColorTransform
 *    [link]    CreateDeviceLinkProfile
 *    [cmm]     RegisterCMMA/W, SelectCMM, UnregisterCMMA/W (the ICMatchers registry values the probe made)
 *    [inst]    InstallColorProfileA/W, EnumColorProfilesA/W, Associate/DisassociateColorProfileWithDeviceA/W
 *              (printers by a temporary printer key, the monitor by the names it may have), UninstallColorProfile;
 *              the registry values and files the probe made, removed at the end
 *    [named]   ConvertColorNameToIndex, ConvertIndexToColorName, GetNamedProfileInfo on profiles that are not named
 *    [ps2]     GetPS2ColorSpaceArray, GetPS2ColorRenderingIntent, GetPS2ColorRenderingDictionary
 *    [misc]    EnumerateMonitors, GenerateCopyFilePaths, SpoolerCopyFileEvent, InternalGet/SetDeviceConfig (zero and
 *              simple arguments; guarded: an access violation prints "fault")
 *    [edit2]   (round 11, last) single-step profile edits with the tag table after each (98 SE's in-place layout)
 *  Test profiles: "sRGB Color Space Profile.icm" and MNB22G18.ICM from the colour directory, or from beside the EXE
 *  when the system lacks them (95 has no sRGB profile: copy 98 SE's next to k98icm.exe), and five profiles the probe
 *  builds itself from the ICC specification (matrix/TRC RGB with a gamma and with a 256-entry curve, gray, an RGB
 *  scanner profile with 16-bit LUTs to Lab, a CMYK printer profile with 8-bit LUTs and a gamut tag). Lines starting
 *  "info" hold machine state (paths, installed profiles), not answers.
 *  "k98icm xform" runs only [dir] and [xform]. Log k98icm.log beside the EXE.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wno-multichar -Wl,--subsystem,console:4.0 -o k98icm.exe k98icm.c
 *         -ladvapi32 -lversion
 */
#include <windows.h>
#include <icm.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>
#include <stddef.h>

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)

/******************************** guarded calls ********************************/

static jmp_buf jb;
static volatile int guarded;
static DWORD fs0;
static LONG WINAPI filter(EXCEPTION_POINTERS* e)
{
	if (guarded)
	{
		guarded = 0;
		longjmp(jb, 1);
	}
	return EXCEPTION_CONTINUE_SEARCH;
}
static void fs_save(void) { __asm__ volatile("movl %%fs:0, %0" : "=r"(fs0)); }
static void fs_restore(void) { __asm__ volatile("movl %0, %%fs:0" : : "r"(fs0)); }

static DWORD le;
static int flt;
/* var = expr, guarded; le = the last error after it (0x5555 before), flt = 1 when it faulted */
#define CALL(var, expr) do { flt = 0; fs_save(); SetLastError(0x5555); \
	if (setjmp(jb)) { flt = 1; fs_restore(); *(DWORD*) &(var) = 0; } \
	else { guarded = 1; var = (expr); guarded = 0; } le = GetLastError(); } while (0)

static char rbuf[8][64];
static int rk;
/* the answer as text */
static const char* R(DWORD r)
{
	rk = (rk + 1) & 7;
	if (flt)
		return "fault";
	sprintf(rbuf[rk], "%lu err %lu", r, le);
	return rbuf[rk];
}
/* a handle answer: NULL or not */
static const char* RH(HANDLE h)
{
	rk = (rk + 1) & 7;
	if (flt)
		return "fault";
	sprintf(rbuf[rk], "%s err %lu", h ? "handle" : "NULL", le);
	return rbuf[rk];
}

/******************************** MSCMS ********************************/

static HMODULE ms;
#define FN(ret, name, args) static ret (WINAPI* p##name) args;
FN(BOOL, AssociateColorProfileWithDeviceA, (PCSTR, PCSTR, PCSTR))
FN(BOOL, AssociateColorProfileWithDeviceW, (PCWSTR, PCWSTR, PCWSTR))
FN(BOOL, CheckBitmapBits, (HTRANSFORM, PVOID, BMFORMAT, DWORD, DWORD, DWORD, PBYTE, PBMCALLBACKFN, LPARAM))
FN(BOOL, CheckColors, (HTRANSFORM, PCOLOR, DWORD, COLORTYPE, PBYTE))
FN(BOOL, CloseColorProfile, (HPROFILE))
FN(BOOL, ConvertColorNameToIndex, (HPROFILE, PCOLOR_NAME, PDWORD, DWORD))
FN(BOOL, ConvertIndexToColorName, (HPROFILE, PDWORD, PCOLOR_NAME, DWORD))
FN(HTRANSFORM, CreateColorTransformA, (LPLOGCOLORSPACEA, HPROFILE, HPROFILE, DWORD))
FN(HTRANSFORM, CreateColorTransformW, (LPLOGCOLORSPACEW, HPROFILE, HPROFILE, DWORD))
FN(BOOL, CreateDeviceLinkProfile, (PHPROFILE, DWORD, PDWORD, DWORD, DWORD, PBYTE*, DWORD))
FN(HTRANSFORM, CreateMultiProfileTransform, (PHPROFILE, DWORD, PDWORD, DWORD, DWORD, DWORD))
FN(BOOL, CreateProfileFromLogColorSpaceA, (LPLOGCOLORSPACEA, PBYTE*))
FN(BOOL, CreateProfileFromLogColorSpaceW, (LPLOGCOLORSPACEW, PBYTE*))
FN(BOOL, DeleteColorTransform, (HTRANSFORM))
FN(BOOL, DisassociateColorProfileFromDeviceA, (PCSTR, PCSTR, PCSTR))
FN(BOOL, DisassociateColorProfileFromDeviceW, (PCWSTR, PCWSTR, PCWSTR))
FN(BOOL, EnumColorProfilesA, (PCSTR, PENUMTYPEA, PBYTE, PDWORD, PDWORD))
FN(BOOL, EnumColorProfilesW, (PCWSTR, PENUMTYPEW, PBYTE, PDWORD, PDWORD))
FN(DWORD, EnumerateMonitors, (DWORD, DWORD, DWORD))
FN(BOOL, GenerateCopyFilePaths, (DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))
FN(DWORD, GetCMMInfo, (HTRANSFORM, DWORD))
FN(BOOL, GetColorDirectoryA, (PCSTR, PSTR, PDWORD))
FN(BOOL, GetColorDirectoryW, (PCWSTR, PWSTR, PDWORD))
FN(BOOL, GetColorProfileElement, (HPROFILE, TAGTYPE, DWORD, PDWORD, PVOID, PBOOL))
FN(BOOL, GetColorProfileElementTag, (HPROFILE, DWORD, PTAGTYPE))
FN(BOOL, GetColorProfileFromHandle, (HPROFILE, PBYTE, PDWORD))
FN(BOOL, GetColorProfileHeader, (HPROFILE, PPROFILEHEADER))
FN(BOOL, GetCountColorProfileElements, (HPROFILE, PDWORD))
FN(BOOL, GetNamedProfileInfo, (HPROFILE, PNAMED_PROFILE_INFO))
FN(BOOL, GetPS2ColorRenderingDictionary, (HPROFILE, DWORD, PBYTE, PDWORD, PBOOL))
FN(BOOL, GetPS2ColorRenderingIntent, (HPROFILE, DWORD, PBYTE, PDWORD))
FN(BOOL, GetPS2ColorSpaceArray, (HPROFILE, DWORD, DWORD, PBYTE, PDWORD, PBOOL))
FN(BOOL, GetStandardColorSpaceProfileA, (PCSTR, DWORD, PSTR, PDWORD))
FN(BOOL, GetStandardColorSpaceProfileW, (PCWSTR, DWORD, PWSTR, PDWORD))
FN(BOOL, InstallColorProfileA, (PCSTR, PCSTR))
FN(BOOL, InstallColorProfileW, (PCWSTR, PCWSTR))
FN(BOOL, InternalGetDeviceConfig, (DWORD, DWORD, DWORD, DWORD, DWORD))
FN(BOOL, InternalSetDeviceConfig, (DWORD, DWORD, DWORD, DWORD, DWORD))
FN(BOOL, IsColorProfileTagPresent, (HPROFILE, TAGTYPE, PBOOL))
FN(BOOL, IsColorProfileValid, (HPROFILE, PBOOL))
FN(HPROFILE, OpenColorProfileA, (PPROFILE, DWORD, DWORD, DWORD))
FN(HPROFILE, OpenColorProfileW, (PPROFILE, DWORD, DWORD, DWORD))
FN(BOOL, RegisterCMMA, (PCSTR, DWORD, PCSTR))
FN(BOOL, RegisterCMMW, (PCWSTR, DWORD, PCWSTR))
FN(BOOL, SelectCMM, (DWORD))
FN(BOOL, SetColorProfileElement, (HPROFILE, TAGTYPE, DWORD, PDWORD, PVOID))
FN(BOOL, SetColorProfileElementReference, (HPROFILE, TAGTYPE, TAGTYPE))
FN(BOOL, SetColorProfileElementSize, (HPROFILE, TAGTYPE, DWORD))
FN(BOOL, SetColorProfileHeader, (HPROFILE, PPROFILEHEADER))
FN(BOOL, SetStandardColorSpaceProfileA, (PCSTR, DWORD, PCSTR))
FN(BOOL, SetStandardColorSpaceProfileW, (PCWSTR, DWORD, PCWSTR))
FN(BOOL, SpoolerCopyFileEvent, (DWORD, DWORD, DWORD))
FN(BOOL, TranslateBitmapBits, (HTRANSFORM, PVOID, BMFORMAT, DWORD, DWORD, DWORD, PVOID, BMFORMAT, DWORD, PBMCALLBACKFN, LPARAM))
FN(BOOL, TranslateColors, (HTRANSFORM, PCOLOR, DWORD, COLORTYPE, PCOLOR, COLORTYPE))
FN(BOOL, UninstallColorProfileA, (PCSTR, PCSTR, BOOL))
FN(BOOL, UninstallColorProfileW, (PCWSTR, PCWSTR, BOOL))
FN(BOOL, UnregisterCMMA, (PCSTR, DWORD))
FN(BOOL, UnregisterCMMW, (PCWSTR, DWORD))

static struct { const char* name; void** p; } fns[] = {
#define E(n) { #n, (void**) &p##n },
	E(AssociateColorProfileWithDeviceA) E(AssociateColorProfileWithDeviceW) E(CheckBitmapBits) E(CheckColors)
	E(CloseColorProfile) E(ConvertColorNameToIndex) E(ConvertIndexToColorName) E(CreateColorTransformA)
	E(CreateColorTransformW) E(CreateDeviceLinkProfile) E(CreateMultiProfileTransform)
	E(CreateProfileFromLogColorSpaceA) E(CreateProfileFromLogColorSpaceW) E(DeleteColorTransform)
	E(DisassociateColorProfileFromDeviceA) E(DisassociateColorProfileFromDeviceW) E(EnumColorProfilesA)
	E(EnumColorProfilesW) E(EnumerateMonitors) E(GenerateCopyFilePaths) E(GetCMMInfo) E(GetColorDirectoryA)
	E(GetColorDirectoryW) E(GetColorProfileElement) E(GetColorProfileElementTag) E(GetColorProfileFromHandle)
	E(GetColorProfileHeader) E(GetCountColorProfileElements) E(GetNamedProfileInfo)
	E(GetPS2ColorRenderingDictionary) E(GetPS2ColorRenderingIntent) E(GetPS2ColorSpaceArray)
	E(GetStandardColorSpaceProfileA) E(GetStandardColorSpaceProfileW) E(InstallColorProfileA)
	E(InstallColorProfileW) E(InternalGetDeviceConfig) E(InternalSetDeviceConfig) E(IsColorProfileTagPresent)
	E(IsColorProfileValid) E(OpenColorProfileA) E(OpenColorProfileW) E(RegisterCMMA) E(RegisterCMMW) E(SelectCMM)
	E(SetColorProfileElement) E(SetColorProfileElementReference) E(SetColorProfileElementSize)
	E(SetColorProfileHeader) E(SetStandardColorSpaceProfileA) E(SetStandardColorSpaceProfileW)
	E(SpoolerCopyFileEvent) E(TranslateBitmapBits) E(TranslateColors) E(UninstallColorProfileA)
	E(UninstallColorProfileW) E(UnregisterCMMA) E(UnregisterCMMW)
#undef E
};

/******************************** helpers ********************************/

static DWORD crc_tab[256];
static DWORD crc32(const void* p, DWORD n)
{
	const BYTE* b = (const BYTE*) p;
	DWORD c = 0xffffffff;
	if (!crc_tab[1])
	{
		DWORD i, k, v;
		for (i = 0 ; i < 256 ; i++)
		{
			for (v = i, k = 0 ; k < 8 ; k++)
				v = v & 1 ? 0xedb88320 ^ (v >> 1) : v >> 1;
			crc_tab[i] = v;
		}
	}
	while (n--)
		c = crc_tab[(c ^ *b++) & 0xff] ^ (c >> 8);
	return ~c;
}

static const char* hex(const void* p, DWORD n)
{
	static char b[2][1100];
	static int k;
	DWORD i;
	char* s;
	k ^= 1;
	s = b[k];
	if (n > 512)
		n = 512;
	for (i = 0 ; i < n ; i++)
		s += sprintf(s, "%02x", ((const BYTE*) p)[i]);
	*s = 0;
	return b[k];
}

static const char* sig(DWORD v)
{
	static char b[4][16];
	static int k;
	int i;
	k = (k + 1) & 3;
	for (i = 0 ; i < 4 ; i++)
	{
		char c = (char) (v >> (24 - 8 * i));
		b[k][i] = c >= 32 && c < 127 ? c : '.';
	}
	sprintf(b[k] + 4, "(%08lx)", v);
	return b[k];
}

static char color_dir[MAX_PATH], exe_dir[MAX_PATH], sys_dir[MAX_PATH];

/* a path in the colour directory, the EXE folder or SYSTEM as <COLOR>\..., <EXE>\..., <SYSTEM>\... */
static const char* rel(const char* p)
{
	static char b[2][MAX_PATH + 16];
	static int k;
	size_t n;
	k ^= 1;
	if ((n = strlen(color_dir)) && !strnicmp(p, color_dir, n))
		sprintf(b[k], "<COLOR>%s", p + n);
	else if ((n = strlen(exe_dir)) && !strnicmp(p, exe_dir, n))
		sprintf(b[k], "<EXE>%s", p + n);
	else if ((n = strlen(sys_dir)) && !strnicmp(p, sys_dir, n))
		sprintf(b[k], "<SYSTEM>%s", p + n);
	else
		sprintf(b[k], "%s", p);
	return b[k];
}

static const char* relw(const WCHAR* w)
{
	static char a[MAX_PATH * 2];
	WideCharToMultiByte(CP_ACP, 0, w, -1, a, sizeof(a), NULL, NULL);
	return rel(a);
}

static WCHAR* wide(const char* a)
{
	static WCHAR b[4][MAX_PATH];
	static int k;
	k = (k + 1) & 3;
	MultiByteToWideChar(CP_ACP, 0, a, -1, b[k], MAX_PATH);
	return b[k];
}

static BYTE* read_file(const char* path, DWORD* size)
{
	HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	BYTE* d;
	DWORD n;
	if (f == INVALID_HANDLE_VALUE)
		return NULL;
	*size = GetFileSize(f, NULL);
	d = (BYTE*) malloc(*size + 1);
	if (!ReadFile(f, d, *size, &n, NULL) || n != *size)
	{
		free(d);
		d = NULL;
	}
	CloseHandle(f);
	return d;
}

static BOOL write_file(const char* path, const void* d, DWORD size)
{
	HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	DWORD n;
	BOOL ok;
	if (f == INVALID_HANDLE_VALUE)
		return FALSE;
	ok = WriteFile(f, d, size, &n, NULL) && n == size;
	CloseHandle(f);
	return ok;
}

static void file_info(const char* what, const char* path)
{
	DWORD n;
	BYTE* d = read_file(path, &n);
	if (!d)
	{
		P("%s: no file (%lu)", what, GetLastError());
		return;
	}
	P("%s: %lu bytes crc %08lx", what, n, crc32(d, n));
	P("  head %s", hex(d, n < 160 ? n : 160));
	free(d);
}

/******************************** ICC profiles built by the probe ********************************/

typedef struct { BYTE* d; DWORD n, cap; DWORD tags; DWORD sig[24], off[24], len[24]; } ICCB;

static void ib_need(ICCB* b, DWORD n)
{
	if (b->n + n > b->cap)
	{
		b->cap = (b->n + n) * 2 + 4096;
		b->d = (BYTE*) realloc(b->d, b->cap);
	}
}
static void be32(BYTE* p, DWORD v) { p[0] = (BYTE) (v >> 24); p[1] = (BYTE) (v >> 16); p[2] = (BYTE) (v >> 8); p[3] = (BYTE) v; }
static void be16(BYTE* p, WORD v) { p[0] = (BYTE) (v >> 8); p[1] = (BYTE) v; }
static void ib_u32(ICCB* b, DWORD v) { ib_need(b, 4); be32(b->d + b->n, v); b->n += 4; }
static void ib_u16(ICCB* b, WORD v) { ib_need(b, 2); be16(b->d + b->n, v); b->n += 2; }
static void ib_u8(ICCB* b, BYTE v) { ib_need(b, 1); b->d[b->n++] = v; }
static void ib_pad(ICCB* b) { while (b->n & 3) ib_u8(b, 0); }
static void ib_begin_tag(ICCB* b, DWORD s) { ib_pad(b); b->sig[b->tags] = s; b->off[b->tags] = b->n; }
static void ib_end_tag(ICCB* b) { b->len[b->tags] = b->n - b->off[b->tags]; b->tags++; }

/* header and tag table are written by ib_finish; the tag data starts after room for 24 tags */
static void ib_start(ICCB* b)
{
	memset(b, 0, sizeof(*b));
	ib_need(b, 128 + 4 + 24 * 12);
	memset(b->d, 0, 128 + 4 + 24 * 12);
	b->n = 128 + 4 + 24 * 12;
}

static void ib_xyz(ICCB* b, DWORD s, LONG x, LONG y, LONG z)
{
	ib_begin_tag(b, s); ib_u32(b, 'XYZ '); ib_u32(b, 0); ib_u32(b, x); ib_u32(b, y); ib_u32(b, z); ib_end_tag(b);
}
static void ib_desc(ICCB* b, const char* text)
{
	DWORD n = strlen(text) + 1, i;
	ib_begin_tag(b, 'desc'); ib_u32(b, 'desc'); ib_u32(b, 0); ib_u32(b, n);
	for (i = 0 ; i < n ; i++)
		ib_u8(b, text[i]);
	ib_u32(b, 0); ib_u32(b, 0); ib_u16(b, 0); ib_u8(b, 0);
	for (i = 0 ; i < 67 ; i++)
		ib_u8(b, 0);
	ib_end_tag(b);
}
static void ib_text(ICCB* b, DWORD s, const char* text)
{
	DWORD n = strlen(text) + 1, i;
	ib_begin_tag(b, s); ib_u32(b, 'text'); ib_u32(b, 0);
	for (i = 0 ; i < n ; i++)
		ib_u8(b, text[i]);
	ib_end_tag(b);
}
static void ib_gamma(ICCB* b, DWORD s, WORD g88)
{
	ib_begin_tag(b, s); ib_u32(b, 'curv'); ib_u32(b, 0); ib_u32(b, 1); ib_u16(b, g88); ib_end_tag(b);
}
/* a 256-entry curve: integer power approximation y = x^g by repeated table (exact in integers) */
static void ib_curve(ICCB* b, DWORD s, const WORD* t, DWORD n)
{
	DWORD i;
	ib_begin_tag(b, s); ib_u32(b, 'curv'); ib_u32(b, 0); ib_u32(b, n);
	for (i = 0 ; i < n ; i++)
		ib_u16(b, t[i]);
	ib_end_tag(b);
}
static void ib_ref(ICCB* b, DWORD s, DWORD to)
{
	DWORD i;
	for (i = 0 ; i < b->tags ; i++)
		if (b->sig[i] == to)
		{
			b->sig[b->tags] = s; b->off[b->tags] = b->off[i]; b->len[b->tags] = b->len[i]; b->tags++;
			return;
		}
}

static DWORD ib_finish(ICCB* b, DWORD cls, DWORD space, DWORD pcs, DWORD model)
{
	DWORD i, tt = 128 + 4 + b->tags * 12, shift = (24 - b->tags) * 12;
	BYTE* h = b->d;
	ib_pad(b);
	/* close the gap left for unused tag table entries */
	memmove(h + tt, h + 128 + 4 + 24 * 12, b->n - (128 + 4 + 24 * 12));
	b->n -= shift;
	memset(h, 0, 128);
	be32(h, b->n); be32(h + 4, 'K98T'); be32(h + 8, 0x02100000); be32(h + 12, cls); be32(h + 16, space);
	be32(h + 20, pcs);
	be16(h + 24, 1999); be16(h + 26, 4); be16(h + 28, 23); be16(h + 30, 12); be16(h + 32, 0); be16(h + 34, 0);
	be32(h + 36, 'acsp'); be32(h + 40, 'MSFT'); be32(h + 48, 'K98T'); be32(h + 52, model);
	be32(h + 68, 0xf6d6); be32(h + 72, 0x10000); be32(h + 76, 0xd32d); be32(h + 80, 'K98T');
	be32(h + 128, b->tags);
	for (i = 0 ; i < b->tags ; i++)
	{
		be32(h + 132 + 12 * i, b->sig[i]);
		be32(h + 136 + 12 * i, b->off[i] - shift);
		be32(h + 140 + 12 * i, b->len[i]);
	}
	return b->n;
}

/* own matrix/TRC display profiles: sRGB's D50 primaries with gamma 2.2, and wider primaries with a 256-entry
 * gamma 1.8 table (computed in integers: t = x^1.8 by x*x^0.8 is not integral, so a fixed table from a
 * cubic fit is used: the values only need to be the same on every system) */
static DWORD make_matrix(BYTE** out, int wide_gamut)
{
	ICCB b;
	ib_start(&b);
	ib_desc(&b, wide_gamut ? "k98icm wide RGB 1.8" : "k98icm RGB 2.2");
	ib_text(&b, 'cprt', "no copyright, test data");
	ib_xyz(&b, 'wtpt', 0xf6d6, 0x10000, 0xd32d);
	if (!wide_gamut)
	{
		ib_xyz(&b, 'rXYZ', 0x6fa2, 0x38f5, 0x0390);
		ib_xyz(&b, 'gXYZ', 0x6299, 0xb785, 0x18da);
		ib_xyz(&b, 'bXYZ', 0x24a0, 0x0f84, 0xb6cf);
		ib_gamma(&b, 'rTRC', 0x0233);
		ib_ref(&b, 'gTRC', 'rTRC');
		ib_ref(&b, 'bTRC', 'rTRC');
	}
	else
	{
		WORD t[256];
		DWORD i;
		ib_xyz(&b, 'rXYZ', 0x9c18, 0x4fa5, 0x04fc);
		ib_xyz(&b, 'gXYZ', 0x348f, 0xa02c, 0x0f97);
		ib_xyz(&b, 'bXYZ', 0x2631, 0x1030, 0xbe9a);
		for (i = 0 ; i < 256 ; i++)    /* x^1.8 ~ 0.2x^2 + 0.8x^1.75..: use (4x^2 + x^3)/5 in 16.16 integers */
		{
			unsigned long long x = i * 65535ULL / 255;
			t[i] = (WORD) ((4 * x * x / 65535 + x * x / 65535 * x / 65535) / 5);
		}
		ib_curve(&b, 'rTRC', t, 256);
		for (i = 0 ; i < 256 ; i++)
			t[i] = (WORD) (i * 257);
		ib_curve(&b, 'gTRC', t, 256);
		ib_curve(&b, 'bTRC', t, 2);         /* a 2-entry linear curve */
	}
	ib_finish(&b, 'mntr', 'RGB ', 'XYZ ', wide_gamut ? 2 : 1);
	*out = b.d;
	return b.n;
}

static DWORD make_gray(BYTE** out)
{
	ICCB b;
	ib_start(&b);
	ib_desc(&b, "k98icm gray 2.2");
	ib_text(&b, 'cprt', "no copyright, test data");
	ib_xyz(&b, 'wtpt', 0xf6d6, 0x10000, 0xd32d);
	ib_gamma(&b, 'kTRC', 0x0233);
	ib_finish(&b, 'mntr', 'GRAY', 'XYZ ', 3);
	*out = b.d;
	return b.n;
}

/* lut16 (mft2): in -> out with a grid of g points per input; input and output tables of 2 entries (linear), the
 * identity matrix; clut(i, gridpoint coordinates in 0..65535) fills the table */
typedef void (*CLUTFN)(const DWORD* in, WORD* out);
static void ib_mft2(ICCB* b, DWORD s, int in, int out, int grid, CLUTFN f)
{
	int i, n = 1, k;
	DWORD c[8];
	WORD o[8];
	ib_begin_tag(b, s); ib_u32(b, 'mft2'); ib_u32(b, 0);
	ib_u8(b, (BYTE) in); ib_u8(b, (BYTE) out); ib_u8(b, (BYTE) grid); ib_u8(b, 0);
	for (i = 0 ; i < 9 ; i++)
		ib_u32(b, i % 4 ? 0 : 0x10000);
	ib_u16(b, 2); ib_u16(b, 2);
	for (i = 0 ; i < in ; i++)
	{
		ib_u16(b, 0); ib_u16(b, 0xffff);
	}
	for (i = 0 ; i < in ; i++)
		n *= grid;
	for (k = 0 ; k < n ; k++)
	{
		int r = k;
		for (i = in - 1 ; i >= 0 ; i--)
		{
			c[i] = (r % grid) * 65535 / (grid - 1);
			r /= grid;
		}
		f(c, o);
		for (i = 0 ; i < out ; i++)
			ib_u16(b, o[i]);
	}
	for (i = 0 ; i < out ; i++)
	{
		ib_u16(b, 0); ib_u16(b, 0xffff);
	}
	ib_end_tag(b);
}
/* lut8 (mft1): 256-entry linear input and output tables */
static void ib_mft1(ICCB* b, DWORD s, int in, int out, int grid, CLUTFN f)
{
	int i, j, n = 1, k;
	DWORD c[8];
	WORD o[8];
	ib_begin_tag(b, s); ib_u32(b, 'mft1'); ib_u32(b, 0);
	ib_u8(b, (BYTE) in); ib_u8(b, (BYTE) out); ib_u8(b, (BYTE) grid); ib_u8(b, 0);
	for (i = 0 ; i < 9 ; i++)
		ib_u32(b, i % 4 ? 0 : 0x10000);
	for (i = 0 ; i < in ; i++)
		for (j = 0 ; j < 256 ; j++)
			ib_u8(b, (BYTE) j);
	for (i = 0 ; i < in ; i++)
		n *= grid;
	for (k = 0 ; k < n ; k++)
	{
		int r = k;
		for (i = in - 1 ; i >= 0 ; i--)
		{
			c[i] = (r % grid) * 65535 / (grid - 1);
			r /= grid;
		}
		f(c, o);
		for (i = 0 ; i < out ; i++)
			ib_u8(b, (BYTE) (o[i] >> 8));
	}
	for (i = 0 ; i < out ; i++)
		for (j = 0 ; j < 256 ; j++)
			ib_u8(b, (BYTE) j);
	ib_end_tag(b);
}

/* integer colour formulas for the LUT profiles (Lab in ICC v2 16-bit encoding: L 0..0xff00, a/b 0x8000 = 0) */
static WORD clampw(long long v) { return (WORD) (v < 0 ? 0 : v > 65535 ? 65535 : v); }
static void rgb2lab(const DWORD* c, WORD* o)
{
	long long r = c[0], gg = c[1], bb = c[2];
	o[0] = clampw((r * 30 + gg * 59 + bb * 11) * 0xff00 / (100 * 65535LL));
	o[1] = clampw(0x8000 + (r - gg) / 3);
	o[2] = clampw(0x8000 + (gg - bb) / 3);
}
static void lab2rgb(const DWORD* c, WORD* o)
{
	long long L = (long long) c[0] * 65535 / 0xff00, a = ((long long) c[1] - 0x8000) * 3, bb = ((long long) c[2] - 0x8000) * 3;
	/* the inverse of rgb2lab: r = g + a, b = g - b', L = 0.3r + 0.59g + 0.11b = g + 0.3a - 0.11b' */
	long long gg = L - (30 * a - 11 * bb) / 100, r = gg + a, b2 = gg - bb;
	o[0] = clampw(r); o[1] = clampw(gg); o[2] = clampw(b2);
}
static void cmyk2lab(const DWORD* c, WORD* o)
{
	long long k = 65535 - (long long) c[3];
	DWORD t[3];
	t[0] = (DWORD) ((65535 - (long long) c[0]) * k / 65535);
	t[1] = (DWORD) ((65535 - (long long) c[1]) * k / 65535);
	t[2] = (DWORD) ((65535 - (long long) c[2]) * k / 65535);
	rgb2lab(t, o);
}
static void lab2cmyk(const DWORD* c, WORD* o)
{
	WORD rgb[3];
	long long m;
	lab2rgb(c, rgb);
	m = rgb[0] > rgb[1] ? rgb[0] : rgb[1];
	if (rgb[2] > m)
		m = rgb[2];
	o[3] = (WORD) (65535 - m);
	o[0] = clampw(m ? (m - rgb[0]) * 65535 / m : 0);
	o[1] = clampw(m ? (m - rgb[1]) * 65535 / m : 0);
	o[2] = clampw(m ? (m - rgb[2]) * 65535 / m : 0);
}
static void lab2gamut(const DWORD* c, WORD* o)
{
	long a = (long) c[1] - 0x8000, bb = (long) c[2] - 0x8000;
	o[0] = (a > 0x4000 || a < -0x4000 || bb > 0x4000 || bb < -0x4000) ? 0xff00 : 0;
}

static DWORD make_lutrgb(BYTE** out)
{
	ICCB b;
	ib_start(&b);
	ib_desc(&b, "k98icm RGB scanner LUT");
	ib_text(&b, 'cprt', "no copyright, test data");
	ib_xyz(&b, 'wtpt', 0xf6d6, 0x10000, 0xd32d);
	ib_mft2(&b, 'A2B0', 3, 3, 5, rgb2lab);
	ib_mft2(&b, 'B2A0', 3, 3, 9, lab2rgb);
	ib_finish(&b, 'scnr', 'RGB ', 'Lab ', 4);
	*out = b.d;
	return b.n;
}

static DWORD make_cmyk(BYTE** out)
{
	ICCB b;
	ib_start(&b);
	ib_desc(&b, "k98icm CMYK printer LUT");
	ib_text(&b, 'cprt', "no copyright, test data");
	ib_xyz(&b, 'wtpt', 0xf6d6, 0x10000, 0xd32d);
	ib_mft1(&b, 'A2B0', 4, 3, 3, cmyk2lab);
	ib_mft1(&b, 'B2A0', 3, 4, 5, lab2cmyk);
	ib_mft1(&b, 'gamt', 3, 1, 5, lab2gamut);
	ib_ref(&b, 'A2B1', 'A2B0');
	ib_ref(&b, 'B2A1', 'B2A0');
	ib_ref(&b, 'A2B2', 'A2B0');
	ib_ref(&b, 'B2A2', 'B2A0');
	ib_finish(&b, 'prtr', 'CMYK', 'Lab ', 5);
	*out = b.d;
	return b.n;
}

/******************************** profiles ********************************/

static HPROFILE open_mem(const void* d, DWORD n, DWORD access)
{
	PROFILE p;
	HPROFILE h;
	p.dwType = PROFILE_MEMBUFFER;
	p.pProfileData = (PVOID) d;
	p.cbDataSize = n;
	CALL(h, pOpenColorProfileA(&p, access, FILE_SHARE_READ, OPEN_EXISTING));
	return flt ? NULL : h;
}

static HPROFILE open_file(const char* path, DWORD access, DWORD share, DWORD create)
{
	PROFILE p;
	HPROFILE h;
	p.dwType = PROFILE_FILENAME;
	p.pProfileData = (PVOID) path;
	p.cbDataSize = strlen(path) + 1;
	CALL(h, pOpenColorProfileA(&p, access, share, create));
	return flt ? NULL : h;
}

static void close_prof(HPROFILE h)
{
	BOOL r;
	if (h)
		CALL(r, pCloseColorProfile(h));
}

static void print_header(const char* what, HPROFILE h)
{
	PROFILEHEADER ph;
	BOOL r;
	memset(&ph, 0xcc, sizeof(ph));
	CALL(r, pGetColorProfileHeader(h, &ph));
	P("%s GetColorProfileHeader -> %s", what, R(r));
	if (!r || flt)
		return;
	P("  size %lu cmm %s version %08lx class %s space %s pcs %s", ph.phSize, sig(ph.phCMMType), ph.phVersion,
	  sig(ph.phClass), sig(ph.phDataColorSpace), sig(ph.phConnectionSpace));
	P("  date %08lx %08lx %08lx signature %s platform %s flags %08lx manufacturer %s model %08lx", ph.phDateTime[0],
	  ph.phDateTime[1], ph.phDateTime[2], sig(ph.phSignature), sig(ph.phPlatform), ph.phProfileFlags,
	  sig(ph.phManufacturer), ph.phModel);
	P("  attributes %08lx %08lx intent %lu illuminant %ld %ld %ld creator %s reserved %s", ph.phAttributes[0],
	  ph.phAttributes[1], ph.phRenderingIntent, ph.phIlluminant.ciexyzX, ph.phIlluminant.ciexyzY,
	  ph.phIlluminant.ciexyzZ, sig(ph.phCreator), hex(ph.phReserved, 44));
}

/* every element of a profile */
static void print_profile(const char* what, HPROFILE h)
{
	DWORD n = 0, i, t, size, crc;
	BOOL r, ref, valid, pres;
	BYTE* buf;
	print_header(what, h);
	CALL(r, pGetCountColorProfileElements(h, &n));
	P("%s GetCountColorProfileElements -> %s count %lu", what, R(r), n);
	valid = 77;
	CALL(r, pIsColorProfileValid(h, &valid));
	P("%s IsColorProfileValid -> %s valid %d", what, R(r), valid);
	for (i = 0 ; i <= n + 1 && i < 40 ; i++)
	{
		t = 0x77777777;
		CALL(r, pGetColorProfileElementTag(h, i, &t));
		if (i == 0 || i > n || !r)
		{
			P("%s GetColorProfileElementTag(%lu) -> %s tag %08lx", what, i, R(r), t);
			if (!r)
				continue;
		}
		size = 0;
		ref = 77;
		CALL(r, pGetColorProfileElement(h, t, 0, &size, NULL, &ref));
		P("%s element %s size query -> %s size %lu ref %d", what, sig(t), R(r), size, ref);
		if (!size || size > 1000000)
			continue;
		buf = (BYTE*) malloc(size + 16);
		memset(buf, 0xcc, size + 16);
		ref = 77;
		CALL(r, pGetColorProfileElement(h, t, 0, &size, buf, &ref));
		crc = crc32(buf, size);
		P("%s element %s -> %s size %lu ref %d crc %08lx head %s", what, sig(t), R(r), size, ref, crc,
		  hex(buf, size < 24 ? size : 24));
		pres = 77;
		CALL(r, pIsColorProfileTagPresent(h, t, &pres));
		if (!r || pres != 1)
			P("%s IsColorProfileTagPresent(%s) -> %s present %d", what, sig(t), R(r), pres);
		free(buf);
	}
	pres = 77;
	CALL(r, pIsColorProfileTagPresent(h, 'zzzz', &pres));
	P("%s IsColorProfileTagPresent(zzzz) -> %s present %d", what, R(r), pres);
	size = 0;
	CALL(r, pGetColorProfileFromHandle(h, NULL, &size));
	P("%s GetColorProfileFromHandle(NULL) -> %s size %lu", what, R(r), size);
	if (size && size < 4000000)
	{
		DWORD s2 = size;
		buf = (BYTE*) malloc(size + 16);
		CALL(r, pGetColorProfileFromHandle(h, buf, &s2));
		P("%s GetColorProfileFromHandle -> %s size %lu crc %08lx", what, R(r), s2, crc32(buf, s2));
		s2 = size - 1;
		CALL(r, pGetColorProfileFromHandle(h, buf, &s2));
		P("%s GetColorProfileFromHandle(size - 1) -> %s size %lu", what, R(r), s2);
		free(buf);
	}
}

/* element access corner cases on one profile */
static void element_cases(HPROFILE h, DWORD t)
{
	DWORD size, tt;
	BOOL r, ref, b;
	BYTE buf[64];
	size = 8; ref = 77; memset(buf, 0xcc, sizeof(buf));
	CALL(r, pGetColorProfileElement(h, t, 0, &size, buf, &ref));
	P("GetColorProfileElement(%s, offset 0, size 8) -> %s size %lu ref %d data %s", sig(t), R(r), size, ref, hex(buf, 12));
	size = 8; ref = 77; memset(buf, 0xcc, sizeof(buf));
	CALL(r, pGetColorProfileElement(h, t, 4, &size, buf, &ref));
	P("GetColorProfileElement(%s, offset 4, size 8) -> %s size %lu ref %d data %s", sig(t), R(r), size, ref, hex(buf, 12));
	size = 64; ref = 77; memset(buf, 0xcc, sizeof(buf));
	CALL(r, pGetColorProfileElement(h, t, 16, &size, buf, &ref));
	P("GetColorProfileElement(%s, offset 16, size 64) -> %s size %lu ref %d data %s", sig(t), R(r), size, ref, hex(buf, 12));
	size = 64; ref = 77;
	CALL(r, pGetColorProfileElement(h, t, 100000, &size, buf, &ref));
	P("GetColorProfileElement(%s, offset 100000) -> %s size %lu ref %d", sig(t), R(r), size, ref);
	size = 0; ref = 77;
	CALL(r, pGetColorProfileElement(h, t, 0, &size, buf, &ref));
	P("GetColorProfileElement(%s, size 0, buffer) -> %s size %lu ref %d", sig(t), R(r), size, ref);
	size = 64; ref = 77;
	CALL(r, pGetColorProfileElement(h, 'zzzz', 0, &size, buf, &ref));
	P("GetColorProfileElement(zzzz) -> %s size %lu ref %d", R(r), size, ref);
	size = 64;
	CALL(r, pGetColorProfileElement(h, t, 0, &size, buf, NULL));
	P("GetColorProfileElement(%s, ref NULL) -> %s size %lu", sig(t), R(r), size);
	ref = 77;
	CALL(r, pGetColorProfileElement(h, t, 0, NULL, buf, &ref));
	P("GetColorProfileElement(%s, size NULL) -> %s ref %d", sig(t), R(r), ref);
	CALL(r, pGetCountColorProfileElements(h, NULL));
	P("GetCountColorProfileElements(NULL) -> %s", R(r));
	CALL(r, pGetColorProfileElementTag(h, 1, NULL));
	P("GetColorProfileElementTag(1, NULL) -> %s", R(r));
	CALL(r, pIsColorProfileTagPresent(h, t, NULL));
	P("IsColorProfileTagPresent(NULL) -> %s", R(r));
	CALL(r, pIsColorProfileValid(h, NULL));
	P("IsColorProfileValid(NULL) -> %s", R(r));
	CALL(r, pGetColorProfileHeader(h, NULL));
	P("GetColorProfileHeader(NULL) -> %s", R(r));
	size = 10;
	CALL(r, pGetColorProfileFromHandle(h, NULL, NULL));
	P("GetColorProfileFromHandle(NULL, NULL) -> %s", R(r));
	tt = 0;
	CALL(r, pGetColorProfileElementTag(h, 0x7fffffff, &tt));
	P("GetColorProfileElementTag(0x7fffffff) -> %s tag %08lx", R(r), tt);
	(void) b;
}

/* functions on handles that are not profiles */
static void bad_handles(void)
{
	static const struct { const char* name; HPROFILE h; } hs[] = {
		{ "NULL", NULL }, { "0x1234", (HPROFILE) 0x1234 }, { "-1", (HPROFILE) -1 } };
	DWORD i, n, size;
	BOOL r, b;
	PROFILEHEADER ph;
	BYTE buf[16];
	for (i = 0 ; i < 3 ; i++)
	{
		const char* w = hs[i].name;
		CALL(r, pGetCountColorProfileElements(hs[i].h, &n));
		P("GetCountColorProfileElements(%s) -> %s", w, R(r));
		CALL(r, pGetColorProfileHeader(hs[i].h, &ph));
		P("GetColorProfileHeader(%s) -> %s", w, R(r));
		CALL(r, pIsColorProfileValid(hs[i].h, &b));
		P("IsColorProfileValid(%s) -> %s", w, R(r));
		size = 16;
		CALL(r, pGetColorProfileElement(hs[i].h, 'desc', 0, &size, buf, &b));
		P("GetColorProfileElement(%s) -> %s", w, R(r));
		size = 16;
		CALL(r, pGetColorProfileFromHandle(hs[i].h, buf, &size));
		P("GetColorProfileFromHandle(%s) -> %s size %lu", w, R(r), size);
		CALL(r, pCloseColorProfile(hs[i].h));
		P("CloseColorProfile(%s) -> %s", w, R(r));
		CALL(r, pDeleteColorTransform((HTRANSFORM) hs[i].h));
		P("DeleteColorTransform(%s) -> %s", w, R(r));
	}
}

/******************************** sections ********************************/

static BYTE *own[5];
static DWORD own_n[5];
static const char* own_name[5] = { "own RGB 2.2", "own wide RGB", "own gray", "own RGB LUT", "own CMYK LUT" };
static char srgb_path[MAX_PATH], mnb_path[MAX_PATH];
static BYTE *srgb_d, *mnb_d;
static DWORD srgb_n, mnb_n;

static void t_dir(void)
{
	char b[MAX_PATH];
	WCHAR w[MAX_PATH];
	DWORD n;
	BOOL r;
	P("[dir]");
	n = 0;
	CALL(r, pGetColorDirectoryA(NULL, NULL, &n));
	P("GetColorDirectoryA(NULL buffer) -> %s size %lu", R(r), n);
	n = 0; strcpy(b, "xx");
	CALL(r, pGetColorDirectoryA(NULL, b, &n));
	P("GetColorDirectoryA(size 0) -> %s size %lu buffer %s", R(r), n, b);
	n = 5; strcpy(b, "xx");
	CALL(r, pGetColorDirectoryA(NULL, b, &n));
	P("GetColorDirectoryA(size 5) -> %s size %lu buffer %s", R(r), n, b);
	n = sizeof(b); b[0] = 0;
	CALL(r, pGetColorDirectoryA(NULL, b, &n));
	P("GetColorDirectoryA -> %s size %s", R(r), n == strlen(b) + 1 ? "length + 1" : n == strlen(b) ? "length" : "other");
	if (r)
		strcpy(color_dir, b);
	P("info: colour directory %s (size %lu)", b, n);
	sprintf(b, "%s\\COLOR", sys_dir);
	P("colour directory %s SYSTEM\\COLOR", !lstrcmpiA(b, color_dir) ? "is" : "is not");
	n = sizeof(b);
	CALL(r, pGetColorDirectoryA("\\\\K98ICM", b, &n));
	P("GetColorDirectoryA(machine) -> %s size %lu", R(r), n);
	CALL(r, pGetColorDirectoryA(NULL, b, NULL));
	P("GetColorDirectoryA(size NULL) -> %s", R(r));
	n = 0;
	CALL(r, pGetColorDirectoryW(NULL, NULL, &n));
	P("GetColorDirectoryW(NULL buffer) -> %s size %lu", R(r), n);
	n = 4;
	CALL(r, pGetColorDirectoryW(NULL, w, &n));
	P("GetColorDirectoryW(size 4) -> %s size %lu", R(r), n);
	n = sizeof(w); w[0] = 0;
	CALL(r, pGetColorDirectoryW(NULL, w, &n));
	P("GetColorDirectoryW -> %s size %s path %s", R(r), n == (lstrlenW(w) + 1) * 2 ? "2 * (length + 1)" :
	  n == (DWORD) lstrlenW(w) * 2 ? "2 * length" : "other", r ? relw(w) : "-");
	n = sizeof(w);
	CALL(r, pGetColorDirectoryW(wide("\\\\K98ICM"), w, &n));
	P("GetColorDirectoryW(machine) -> %s size %lu", R(r), n);
}

static void t_std(void)
{
	static const DWORD ids[] = { LCS_sRGB, LCS_WINDOWS_COLOR_SPACE, LCS_CALIBRATED_RGB, 0, 'K98T' };
	char b[MAX_PATH], save[MAX_PATH];
	WCHAR w[MAX_PATH];
	DWORD n, i;
	BOOL r, saved, had_value;
	P("[std]");
	for (i = 0 ; i < sizeof(ids) / sizeof(ids[0]) ; i++)
	{
		n = sizeof(b); strcpy(b, "xx");
		CALL(r, pGetStandardColorSpaceProfileA(NULL, ids[i], b, &n));
		P("GetStandardColorSpaceProfileA(%s) -> %s size %s path %s", sig(ids[i]), R(r),
		  r && n == strlen(b) + 1 ? "length + 1" : r && n == strlen(b) ? "length" : r ? "other" : "-", r ? rel(b) : b);
	}
	n = 0;
	CALL(r, pGetStandardColorSpaceProfileA(NULL, LCS_sRGB, NULL, &n));
	P("GetStandardColorSpaceProfileA(sRGB, NULL buffer) -> %s size %lu", R(r), n);
	n = 3; strcpy(b, "xx");
	CALL(r, pGetStandardColorSpaceProfileA(NULL, LCS_sRGB, b, &n));
	P("GetStandardColorSpaceProfileA(sRGB, size 3) -> %s size %lu buffer %s", R(r), n, b);
	CALL(r, pGetStandardColorSpaceProfileA(NULL, LCS_sRGB, b, NULL));
	P("GetStandardColorSpaceProfileA(sRGB, size NULL) -> %s", R(r));
	n = sizeof(b);
	CALL(r, pGetStandardColorSpaceProfileA("\\\\K98ICM", LCS_sRGB, b, &n));
	P("GetStandardColorSpaceProfileA(machine) -> %s", R(r));
	n = sizeof(w); w[0] = 0;
	CALL(r, pGetStandardColorSpaceProfileW(NULL, LCS_sRGB, w, &n));
	P("GetStandardColorSpaceProfileW(sRGB) -> %s size %s path %s", R(r), r && n == (lstrlenW(w) + 1) * 2 ?
	  "2 * (length + 1)" : r && n == (DWORD) lstrlenW(w) * 2 ? "2 * length" : r ? "other" : "-", r ? relw(w) : "-");
	n = 0;
	CALL(r, pGetStandardColorSpaceProfileW(NULL, LCS_sRGB, NULL, &n));
	P("GetStandardColorSpaceProfileW(sRGB, NULL buffer) -> %s size %lu", R(r), n);
	/* set: remember sRGB's (and whether the registry had a value for it), set another, read it back, restore */
	n = sizeof(save);
	CALL(saved, pGetStandardColorSpaceProfileA(NULL, LCS_sRGB, save, &n));
	had_value = FALSE;
	{
		HKEY k;
		if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\ICM\\RegisteredProfiles", &k))
		{
			had_value = RegQueryValueExA(k, "sRGB", NULL, NULL, NULL, NULL) == ERROR_SUCCESS;
			RegCloseKey(k);
		}
	}
	sprintf(b, "%s\\k98icm std.icm", color_dir);
	CALL(r, pSetStandardColorSpaceProfileA(NULL, LCS_sRGB, b));
	P("SetStandardColorSpaceProfileA(sRGB, <COLOR>\\k98icm std.icm (no file)) -> %s", R(r));
	CALL(r, pSetStandardColorSpaceProfileA(NULL, LCS_sRGB, mnb_path));
	P("SetStandardColorSpaceProfileA(sRGB, %s) -> %s", rel(mnb_path), R(r));
	n = sizeof(b); b[0] = 0;
	CALL(r, pGetStandardColorSpaceProfileA(NULL, LCS_sRGB, b, &n));
	P("  GetStandardColorSpaceProfileA(sRGB) -> %s path %s", R(r), rel(b));
	CALL(r, pSetStandardColorSpaceProfileA(NULL, 'K98T', mnb_path));
	P("SetStandardColorSpaceProfileA(K98T) -> %s", R(r));
	n = sizeof(b); b[0] = 0;
	CALL(r, pGetStandardColorSpaceProfileA(NULL, 'K98T', b, &n));
	P("  GetStandardColorSpaceProfileA(K98T) -> %s path %s", R(r), rel(b));
	CALL(r, pSetStandardColorSpaceProfileA(NULL, LCS_sRGB, NULL));
	P("SetStandardColorSpaceProfileA(sRGB, NULL) -> %s", R(r));
	CALL(r, pSetStandardColorSpaceProfileA("\\\\K98ICM", LCS_sRGB, mnb_path));
	P("SetStandardColorSpaceProfileA(machine) -> %s", R(r));
	CALL(r, pSetStandardColorSpaceProfileW(NULL, LCS_sRGB, wide(mnb_path)));
	P("SetStandardColorSpaceProfileW(sRGB) -> %s", R(r));
	if (saved)
	{
		CALL(r, pSetStandardColorSpaceProfileA(NULL, LCS_sRGB, save));
		P("SetStandardColorSpaceProfileA(sRGB, restore) -> %s", R(r));
	}
	n = sizeof(b); b[0] = 0;
	CALL(r, pGetStandardColorSpaceProfileA(NULL, LCS_sRGB, b, &n));
	P("  GetStandardColorSpaceProfileA(sRGB) -> %s path %s", R(r), rel(b));
	/* where Set keeps it: the value the probe made is listed and removed */
	{
		HKEY k;
		DWORD type, dn = sizeof(b);
		LONG e = RegOpenKeyA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\ICM\\RegisteredProfiles", &k);
		P("ICM\\RegisteredProfiles %s", e ? "missing" : "present");
		if (!e)
		{
			b[0] = 0;
			e = RegQueryValueExA(k, "K98T", NULL, &type, (BYTE*) b, &dn);
			P("  K98T: %s type %lu \"%s\"", e ? "no value" : "value", e ? 0 : type, e ? "" : rel(b));
			RegDeleteValueA(k, "K98T");
			if (!had_value)
				RegDeleteValueA(k, "sRGB");      /* the system had none: leave none */
			RegCloseKey(k);
		}
	}
}

static void t_open(void)
{
	PROFILE p;
	HPROFILE h;
	BOOL r;
	char path[MAX_PATH];
	BYTE* d;
	DWORD i;
	static const struct { DWORD access, share, create; } m[] = {
		{ PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING }, { PROFILE_READWRITE, 0, OPEN_EXISTING },
		{ 0, FILE_SHARE_READ, OPEN_EXISTING }, { 3, FILE_SHARE_READ, OPEN_EXISTING },
		{ PROFILE_READ, FILE_SHARE_READ, 0 }, { PROFILE_READ, FILE_SHARE_READ, CREATE_NEW },
		{ PROFILE_READ, FILE_SHARE_READ, OPEN_ALWAYS }, { PROFILE_READ, FILE_SHARE_READ, 9 } };
	P("[open]");
	/* memory */
	for (i = 0 ; i < sizeof(m) / sizeof(m[0]) ; i++)
	{
		p.dwType = PROFILE_MEMBUFFER; p.pProfileData = own[0]; p.cbDataSize = own_n[0];
		CALL(h, pOpenColorProfileA(&p, m[i].access, m[i].share, m[i].create));
		P("OpenColorProfileA(memory, access %lu share %lu creation %lu) -> %s", m[i].access, m[i].share, m[i].create, RH(h));
		close_prof(h);
	}
	/* file */
	for (i = 0 ; i < sizeof(m) / sizeof(m[0]) ; i++)
	{
		h = open_file(mnb_path, m[i].access, m[i].share, m[i].create);
		P("OpenColorProfileA(file, access %lu share %lu creation %lu) -> %s", m[i].access, m[i].share, m[i].create, RH(h));
		close_prof(h);
	}
	h = open_file("MNB22G18.ICM", PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("OpenColorProfileA(name only MNB22G18.ICM) -> %s", RH(h));
	close_prof(h);
	h = open_file("sRGB Color Space Profile.icm", PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("OpenColorProfileA(name only sRGB Color Space Profile.icm) -> %s", RH(h));
	close_prof(h);
	sprintf(path, "%s\\k98icm none.icm", exe_dir);
	h = open_file(path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("OpenColorProfileA(missing file) -> %s", RH(h));
	close_prof(h);
	h = open_file("", PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("OpenColorProfileA(empty name) -> %s", RH(h));
	close_prof(h);
	sprintf(path, "%s\\k98icm text.icm", exe_dir);
	write_file(path, "this is not a profile, just some text that is longer than the 128 bytes of an ICC header ..."
	           "this is not a profile, just some text that is longer than the 128 bytes of an ICC header ...", 186);
	h = open_file(path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("OpenColorProfileA(text file) -> %s", RH(h));
	if (h)
	{
		PROFILEHEADER ph;
		DWORD c = 0, size = 0;
		BOOL v = 77;
		CALL(r, pGetColorProfileHeader(h, &ph));
		P("  GetColorProfileHeader -> %s", R(r));
		CALL(r, pGetCountColorProfileElements(h, &c));
		P("  GetCountColorProfileElements -> %s", R(r));
		CALL(r, pIsColorProfileValid(h, &v));
		P("  IsColorProfileValid -> %s valid %d", R(r), v);
		CALL(r, pGetColorProfileFromHandle(h, NULL, &size));
		P("  GetColorProfileFromHandle(NULL) -> %s size %lu", R(r), size);
	}
	close_prof(h);
	/* files shorter than a header, and a profile file with trailing bytes */
	{
		static const DWORD sizes[] = { 1, 100, 127, 128, 131 };
		BYTE* d2 = (BYTE*) calloc(1, own_n[0] + 64);
		memcpy(d2, own[0], own_n[0]);
		for (i = 0 ; i < 6 ; i++)
		{
			DWORD n = i < 5 ? sizes[i] : own_n[0] + 64;
			write_file(path, d2, n);
			h = open_file(path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
			P("OpenColorProfileA(file of %s bytes) -> %s", i < 5 ? (sprintf(rbuf[0], "%lu", n), rbuf[0]) : "profile + 64", RH(h));
			if (h)
			{
				PROFILEHEADER ph;
				DWORD size = 0;
				CALL(r, pGetColorProfileHeader(h, &ph));
				P("  GetColorProfileHeader -> %s", R(r));
				CALL(r, pGetColorProfileFromHandle(h, NULL, &size));
				P("  GetColorProfileFromHandle(NULL) -> %s size %lu", R(r), size);
			}
			close_prof(h);
		}
		free(d2);
	}
	DeleteFileA(path);
	sprintf(path, "%s\\k98icm empty.icm", exe_dir);
	write_file(path, "", 0);
	h = open_file(path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("OpenColorProfileA(empty file, read) -> %s", RH(h));
	close_prof(h);
	h = open_file(path, PROFILE_READWRITE, 0, OPEN_EXISTING);
	P("OpenColorProfileA(empty file, read/write) -> %s", RH(h));
	close_prof(h);
	DeleteFileA(path);
	/* the profile type, data and size */
	p.dwType = 3; p.pProfileData = own[0]; p.cbDataSize = own_n[0];
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(type 3) -> %s", RH(h));
	close_prof(h);
	p.dwType = 0;
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(type 0) -> %s", RH(h));
	close_prof(h);
	p.dwType = PROFILE_MEMBUFFER; p.pProfileData = NULL;
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory NULL) -> %s", RH(h));
	close_prof(h);
	p.pProfileData = own[0]; p.cbDataSize = 0;
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory size 0) -> %s", RH(h));
	close_prof(h);
	p.cbDataSize = 100;
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory size 100) -> %s", RH(h));
	close_prof(h);
	p.cbDataSize = 132;
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory size 132 < header size) -> %s", RH(h));
	if (h)
		print_header("  size 132", h);
	close_prof(h);
	p.cbDataSize = own_n[0] + 100;
	d = (BYTE*) calloc(1, own_n[0] + 100);
	memcpy(d, own[0], own_n[0]);
	p.pProfileData = d;
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory size + 100) -> %s", RH(h));
	close_prof(h);
	p.cbDataSize = own_n[0];
	d[36] = 'x';
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory, signature xcsp) -> %s", RH(h));
	if (h)
	{
		BOOL v = 77;
		CALL(r, pIsColorProfileValid(h, &v));
		P("  IsColorProfileValid -> %s valid %d", R(r), v);
	}
	close_prof(h);
	memcpy(d, own[0], own_n[0]);
	d[3] += 4;                            /* header size larger than the data */
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory, header size + 4) -> %s", RH(h));
	close_prof(h);
	memcpy(d, own[0], own_n[0]);
	d[131] = 200;                         /* 200 tags */
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory, 200 tags) -> %s", RH(h));
	if (h)
	{
		BOOL v = 77;
		DWORD c = 0;
		CALL(r, pIsColorProfileValid(h, &v));
		P("  IsColorProfileValid -> %s valid %d", R(r), v);
		CALL(r, pGetCountColorProfileElements(h, &c));
		P("  GetCountColorProfileElements -> %s count %lu", R(r), c);
	}
	close_prof(h);
	memcpy(d, own[0], own_n[0]);
	d[8] = 4;                             /* version 4 */
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory, version 4) -> %s", RH(h));
	close_prof(h);
	memcpy(d, own[0], own_n[0]);
	be32(d + 136, own_n[0] - 8);          /* first tag past the end */
	CALL(h, pOpenColorProfileA(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(memory, tag past the end) -> %s", RH(h));
	if (h)
	{
		BOOL v = 77;
		CALL(r, pIsColorProfileValid(h, &v));
		P("  IsColorProfileValid -> %s valid %d", R(r), v);
	}
	close_prof(h);
	free(d);
	CALL(h, pOpenColorProfileA(NULL, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileA(NULL) -> %s", RH(h));
	/* W */
	p.dwType = PROFILE_FILENAME; p.pProfileData = wide(mnb_path); p.cbDataSize = (lstrlenW(wide(mnb_path)) + 1) * 2;
	p.pProfileData = wide(mnb_path);
	CALL(h, pOpenColorProfileW(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileW(file) -> %s", RH(h));
	if (h)
		print_header("  W file", h);
	close_prof(h);
	p.dwType = PROFILE_MEMBUFFER; p.pProfileData = own[2]; p.cbDataSize = own_n[2];
	CALL(h, pOpenColorProfileW(&p, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING));
	P("OpenColorProfileW(memory) -> %s", RH(h));
	close_prof(h);
	/* closed twice */
	h = open_mem(own[0], own_n[0], PROFILE_READ);
	CALL(r, pCloseColorProfile(h));
	P("CloseColorProfile -> %s", R(r));
	CALL(r, pCloseColorProfile(h));
	P("CloseColorProfile(again) -> %s", R(r));
	bad_handles();
}

static void t_prof(void)
{
	HPROFILE h;
	DWORD i;
	P("[prof]");
	h = open_file(srgb_path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("open sRGB -> %s", RH(h));
	if (h)
	{
		print_profile("sRGB", h);
		element_cases(h, 'rXYZ');
		element_cases(h, 'gTRC');
	}
	close_prof(h);
	h = open_file(mnb_path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("open MNB22G18 -> %s", RH(h));
	if (h)
		print_profile("MNB22G18", h);
	close_prof(h);
	/* which tags IsColorProfileValid wants: the own profiles with one tag renamed (its data stays) */
	{
		static const struct { int prof; DWORD tag; } drop[] = {
			{ 0, 'desc' }, { 0, 'cprt' }, { 0, 'wtpt' }, { 0, 'rXYZ' }, { 0, 'bTRC' }, { 2, 'kTRC' }, { 2, 'cprt' },
			{ 2, 'wtpt' }, { 3, 'A2B0' }, { 3, 'B2A0' }, { 3, 'wtpt' }, { 4, 'gamt' }, { 4, 'B2A2' }, { 4, 'A2B1' },
			{ 4, 'cprt' } };
		for (i = 0 ; i < sizeof(drop) / sizeof(drop[0]) ; i++)
		{
			BYTE* d2 = (BYTE*) malloc(own_n[drop[i].prof]);
			DWORD k, n;
			BOOL v = 77, r;
			memcpy(d2, own[drop[i].prof], own_n[drop[i].prof]);
			n = d2[131];
			for (k = 0 ; k < n ; k++)
				if ((DWORD) (d2[132 + 12 * k] << 24 | d2[133 + 12 * k] << 16 | d2[134 + 12 * k] << 8 | d2[135 + 12 * k]) == drop[i].tag)
					be32(d2 + 132 + 12 * k, 'zzzz');
			h = open_mem(d2, own_n[drop[i].prof], PROFILE_READ);
			if (h)
			{
				CALL(r, pIsColorProfileValid(h, &v));
				P("%s without %s: IsColorProfileValid -> %s valid %d", own_name[drop[i].prof], sig(drop[i].tag), R(r), v);
			}
			else
				P("%s without %s: open -> %s", own_name[drop[i].prof], sig(drop[i].tag), RH(h));
			close_prof(h);
			free(d2);
		}
		/* class link, abst, spac, nmcl with the matrix profile's tags; a v4 profile; data space Lab */
		{
			static const DWORD cls[] = { 'link', 'abst', 'spac', 'nmcl', 'scnr', 'prtr', 'K98T' };
			BYTE* d2 = (BYTE*) malloc(own_n[0]);
			BOOL v, r;
			for (i = 0 ; i < sizeof(cls) / sizeof(cls[0]) ; i++)
			{
				memcpy(d2, own[0], own_n[0]);
				be32(d2 + 12, cls[i]);
				h = open_mem(d2, own_n[0], PROFILE_READ);
				v = 77;
				if (h)
					CALL(r, pIsColorProfileValid(h, &v));
				P("own RGB 2.2 as class %s: open %s IsColorProfileValid -> %s valid %d", sig(cls[i]), RH(h), h ? R(r) : "-", v);
				close_prof(h);
			}
			memcpy(d2, own[0], own_n[0]);
			be32(d2 + 16, 'Lab ');
			h = open_mem(d2, own_n[0], PROFILE_READ);
			v = 77;
			if (h)
				CALL(r, pIsColorProfileValid(h, &v));
			P("own RGB 2.2 with data space Lab: open %s IsColorProfileValid -> %s valid %d", RH(h), h ? R(r) : "-", v);
			close_prof(h);
			memcpy(d2, own[0], own_n[0]);
			be32(d2 + 8, 0x04200000);
			h = open_mem(d2, own_n[0], PROFILE_READ);
			v = 77;
			if (h)
				CALL(r, pIsColorProfileValid(h, &v));
			P("own RGB 2.2 as version 4.2: open %s IsColorProfileValid -> %s valid %d", RH(h), h ? R(r) : "-", v);
			close_prof(h);
			free(d2);
		}
	}
	for (i = 0 ; i < 5 ; i++)
	{
		P("%s: %lu bytes crc %08lx", own_name[i], own_n[i], crc32(own[i], own_n[i]));
		h = open_mem(own[i], own_n[i], PROFILE_READ);
		P("open %s -> %s", own_name[i], RH(h));
		if (h)
			print_profile(own_name[i], h);
		close_prof(h);
	}
}

/* the profile after edits, as GetColorProfileFromHandle gives it */
static void dump_from_handle(const char* what, HPROFILE h)
{
	DWORD size = 0, i, n;
	BOOL r;
	BYTE* b;
	CALL(r, pGetColorProfileFromHandle(h, NULL, &size));
	if (!size || size > 100000)
	{
		P("%s GetColorProfileFromHandle(NULL) -> %s size %lu", what, R(r), size);
		return;
	}
	b = (BYTE*) calloc(1, size);
	CALL(r, pGetColorProfileFromHandle(h, b, &size));
	P("%s GetColorProfileFromHandle -> %s size %lu crc %08lx", what, R(r), size, crc32(b, size));
	if (!r)
	{
		free(b);
		return;
	}
	P("  header %s", hex(b, 128));
	n = size >= 132 ? (b[128] << 24 | b[129] << 16 | b[130] << 8 | b[131]) : 0;
	for (i = 0 ; i < n && 144 + 12 * i <= size && i < 40 ; i++)
	{
		const BYTE* t = b + 132 + 12 * i;
		DWORD off = t[4] << 24 | t[5] << 16 | t[6] << 8 | t[7], len = t[8] << 24 | t[9] << 16 | t[10] << 8 | t[11];
		P("  tag %s offset %lu size %lu data %s", sig(t[0] << 24 | t[1] << 16 | t[2] << 8 | t[3]), off, len,
		  off < size && off + len <= size ? hex(b + off, len < 32 ? len : 32) : "(outside)");
	}
	free(b);
}

static void t_edit(void)
{
	HPROFILE h;
	BOOL r, ref;
	DWORD size, n;
	BYTE* copy;
	BYTE data[64];
	PROFILEHEADER ph;
	char path[MAX_PATH];
	P("[edit]");
	copy = (BYTE*) malloc(own_n[0]);
	memcpy(copy, own[0], own_n[0]);
	/* read-only memory profile */
	h = open_mem(copy, own_n[0], PROFILE_READ);
	memcpy(data, "text\0\0\0\0edited text", 20);
	size = 20;
	CALL(r, pSetColorProfileElement(h, 'cprt', 0, &size, data));
	P("SetColorProfileElement(read-only) -> %s", R(r));
	CALL(r, pSetColorProfileElementSize(h, 'cprt', 40));
	P("SetColorProfileElementSize(read-only) -> %s", R(r));
	CALL(r, pSetColorProfileElementReference(h, 'K98A', 'cprt'));
	P("SetColorProfileElementReference(read-only) -> %s", R(r));
	CALL(r, pGetColorProfileHeader(h, &ph));
	CALL(r, pSetColorProfileHeader(h, &ph));
	P("SetColorProfileHeader(read-only) -> %s", R(r));
	close_prof(h);
	/* read/write memory profile */
	h = open_mem(copy, own_n[0], PROFILE_READWRITE);
	P("open read/write memory -> %s", RH(h));
	if (h)
	{
		size = 20;
		CALL(r, pSetColorProfileElement(h, 'cprt', 0, &size, data));
		P("SetColorProfileElement(cprt, 20 bytes) -> %s size %lu", R(r), size);
		size = 6;
		CALL(r, pSetColorProfileElement(h, 'cprt', 8, &size, "EDITED"));
		P("SetColorProfileElement(cprt, offset 8, 6 bytes) -> %s size %lu", R(r), size);
		size = 30;
		CALL(r, pSetColorProfileElement(h, 'cprt', 30, &size, data));
		P("SetColorProfileElement(cprt, offset 30 past the end) -> %s size %lu", R(r), size);
		size = 12;
		CALL(r, pSetColorProfileElement(h, 'K98B', 0, &size, data));
		P("SetColorProfileElement(new tag K98B) -> %s size %lu", R(r), size);
		CALL(r, pSetColorProfileElementSize(h, 'K98C', 24));
		P("SetColorProfileElementSize(new tag K98C, 24) -> %s", R(r));
		size = 24; ref = 77; memset(data, 0xcc, 32);
		CALL(r, pGetColorProfileElement(h, 'K98C', 0, &size, data, &ref));
		P("  GetColorProfileElement(K98C) -> %s size %lu ref %d data %s", R(r), size, ref, hex(data, 24));
		CALL(r, pSetColorProfileElementSize(h, 'wtpt', 12));
		P("SetColorProfileElementSize(wtpt, 12) -> %s", R(r));
		CALL(r, pSetColorProfileElementReference(h, 'K98A', 'cprt'));
		P("SetColorProfileElementReference(K98A -> cprt) -> %s", R(r));
		size = 0; ref = 77;
		CALL(r, pGetColorProfileElement(h, 'K98A', 0, &size, NULL, &ref));
		P("  GetColorProfileElement(K98A) -> %s size %lu ref %d", R(r), size, ref);
		size = 0; ref = 77;
		CALL(r, pGetColorProfileElement(h, 'cprt', 0, &size, NULL, &ref));
		P("  GetColorProfileElement(cprt) -> %s size %lu ref %d", R(r), size, ref);
		CALL(r, pSetColorProfileElementReference(h, 'K98D', 'zzzz'));
		P("SetColorProfileElementReference(K98D -> zzzz) -> %s", R(r));
		CALL(r, pSetColorProfileElementReference(h, 'cprt', 'desc'));
		P("SetColorProfileElementReference(cprt -> desc, existing) -> %s", R(r));
		size = 4;
		CALL(r, pSetColorProfileElement(h, 'rTRC', 0, &size, "curv"));
		P("SetColorProfileElement(rTRC, shared with gTRC/bTRC) -> %s", R(r));
		size = 0; ref = 77;
		CALL(r, pGetColorProfileElement(h, 'gTRC', 0, &size, NULL, &ref));
		P("  GetColorProfileElement(gTRC) -> %s size %lu ref %d", R(r), size, ref);
		CALL(r, pSetColorProfileElementSize(h, 'K98B', 0));
		P("SetColorProfileElementSize(K98B, 0: remove) -> %s", R(r));
		CALL(r, pGetCountColorProfileElements(h, &n));
		P("  GetCountColorProfileElements -> %s count %lu", R(r), n);
		CALL(r, pSetColorProfileElementSize(h, 'K98C', 0));
		P("SetColorProfileElementSize(K98C, 0) -> %s", R(r));
		CALL(r, pGetCountColorProfileElements(h, &n));
		P("  GetCountColorProfileElements -> %s count %lu", R(r), n);
		CALL(r, pSetColorProfileElementSize(h, 'K98E', 6));
		P("SetColorProfileElementSize(new tag K98E, 6) -> %s", R(r));
		CALL(r, pSetColorProfileElementSize(h, 'K98A', 40));
		P("SetColorProfileElementSize(K98A shared with cprt, 40) -> %s", R(r));
		size = 0; ref = 77;
		CALL(r, pGetColorProfileElement(h, 'cprt', 0, &size, NULL, &ref));
		P("  GetColorProfileElement(cprt) -> %s size %lu ref %d", R(r), size, ref);
		CALL(r, pSetColorProfileElementSize(h, 'desc', 200));
		P("SetColorProfileElementSize(desc, 200) -> %s", R(r));
		CALL(r, pGetColorProfileHeader(h, &ph));
		ph.phModel = 0x12345678;
		ph.phRenderingIntent = 2;
		ph.phSize = 4000;
		CALL(r, pSetColorProfileHeader(h, &ph));
		P("SetColorProfileHeader(model, intent, size 4000) -> %s", R(r));
		print_header("  after edits", h);
		CALL(r, pSetColorProfileHeader(h, NULL));
		P("SetColorProfileHeader(NULL) -> %s", R(r));
		CALL(r, pSetColorProfileElement(h, 'cprt', 0, NULL, data));
		P("SetColorProfileElement(size NULL) -> %s", R(r));
		size = 4;
		CALL(r, pSetColorProfileElement(h, 'cprt', 0, &size, NULL));
		P("SetColorProfileElement(buffer NULL) -> %s", R(r));
		size = 4;
		CALL(r, pSetColorProfileElement(h, 'cprt', 100, &size, data));
		P("SetColorProfileElement(cprt, offset 100) -> %s size %lu", R(r), size);
		dump_from_handle("edited memory", h);
		P("caller's buffer %s", memcmp(copy, own[0], own_n[0]) ? "changed" : "unchanged");
		ph.phSize = 1;
		CALL(r, pSetColorProfileHeader(h, &ph));
		P("SetColorProfileHeader(size 1) -> %s", R(r));
		CALL(r, pGetColorProfileHeader(h, &ph));
		P("  GetColorProfileHeader -> %s", R(r));
		CALL(r, pGetCountColorProfileElements(h, &n));
		P("  GetCountColorProfileElements -> %s count %lu", R(r), n);
		size = 0;
		CALL(r, pGetColorProfileFromHandle(h, NULL, &size));
		P("  GetColorProfileFromHandle(NULL) -> %s size %lu", R(r), size);
		ph.phSize = 300;
		ph.phSignature = 'xcsp';
		CALL(r, pSetColorProfileHeader(h, &ph));
		P("SetColorProfileHeader(size 300, signature xcsp) -> %s", R(r));
		CALL(r, pGetColorProfileHeader(h, &ph));
		P("  GetColorProfileHeader -> %s", R(r));
		CALL(r, pGetCountColorProfileElements(h, &n));
		P("  GetCountColorProfileElements -> %s count %lu", R(r), n);
	}
	close_prof(h);
	free(copy);
	/* a new file */
	sprintf(path, "%s\\k98icm new.icm", exe_dir);
	DeleteFileA(path);
	h = open_file(path, PROFILE_READWRITE, 0, CREATE_NEW);
	P("OpenColorProfileA(new file, read/write, CREATE_NEW) -> %s", RH(h));
	if (h)
	{
		print_header("  new", h);
		CALL(r, pGetCountColorProfileElements(h, &n));
		P("  GetCountColorProfileElements -> %s count %lu", R(r), n);
		size = 0;
		CALL(r, pGetColorProfileFromHandle(h, NULL, &size));
		P("  GetColorProfileFromHandle(NULL) -> %s size %lu", R(r), size);
		memset(&ph, 0, sizeof(ph));
		ph.phSize = 128;
		ph.phCMMType = 'K98T'; ph.phVersion = 0x02100000; ph.phClass = 'mntr'; ph.phDataColorSpace = 'GRAY';
		ph.phConnectionSpace = 'XYZ '; ph.phSignature = 'acsp'; ph.phPlatform = 'MSFT';
		CALL(r, pSetColorProfileHeader(h, &ph));
		P("  SetColorProfileHeader -> %s", R(r));
		memcpy(data, "curv\0\0\0\0\0\0\0\1\2\063", 14);
		size = 14;
		CALL(r, pSetColorProfileElement(h, 'kTRC', 0, &size, data));
		P("  SetColorProfileElement(kTRC) -> %s", R(r));
		memcpy(data, "XYZ \0\0\0\0\0\0\xf6\xd6\0\1\0\0\0\0\xd3\x2d", 20);
		size = 20;
		CALL(r, pSetColorProfileElement(h, 'wtpt', 0, &size, data));
		P("  SetColorProfileElement(wtpt) -> %s", R(r));
		dump_from_handle("new", h);
	}
	close_prof(h);
	file_info("new file after close", path);
	h = open_file(path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	P("open the new file -> %s", RH(h));
	if (h)
		print_profile("new file", h);
	close_prof(h);
	/* an existing file opened read/write, changed and closed */
	write_file(path, own[2], own_n[2]);
	h = open_file(path, PROFILE_READWRITE, 0, OPEN_EXISTING);
	if (h)
	{
		size = 20;
		CALL(r, pSetColorProfileElement(h, 'cprt', 0, &size, "text\0\0\0\0edited text"));
		P("SetColorProfileElement(file cprt) -> %s", R(r));
	}
	close_prof(h);
	file_info("edited file after close", path);
	DeleteFileA(path);
}

static void init_lcs(LOGCOLORSPACEA* l, DWORD type)
{
	memset(l, 0, sizeof(*l));
	l->lcsSignature = LCS_SIGNATURE;
	l->lcsVersion = 0x400;
	l->lcsSize = sizeof(*l);
	l->lcsCSType = type;
	l->lcsIntent = LCS_GM_IMAGES;
	/* endpoints in FXPT2DOT30: Rec. 709 primaries at Y 0.2126/0.7152/0.0722, D65 */
	l->lcsEndpoints.ciexyzRed.ciexyzX = 0x1a63cad1;   l->lcsEndpoints.ciexyzRed.ciexyzY = 0x0d9b26d8;
	l->lcsEndpoints.ciexyzRed.ciexyzZ = 0x0128c1a0;   l->lcsEndpoints.ciexyzGreen.ciexyzX = 0x16e2d4b8;
	l->lcsEndpoints.ciexyzGreen.ciexyzY = 0x2dc5a9c3; l->lcsEndpoints.ciexyzGreen.ciexyzZ = 0x07a1af31;
	l->lcsEndpoints.ciexyzBlue.ciexyzX = 0x0b8c4b4e;  l->lcsEndpoints.ciexyzBlue.ciexyzY = 0x049f1e6a;
	l->lcsEndpoints.ciexyzBlue.ciexyzZ = 0x3cd1e3e6;
	l->lcsGammaRed = l->lcsGammaGreen = l->lcsGammaBlue = 0x00023333;   /* 2.2 in 8.16 */
}

static void lcs_profile(const char* what, LOGCOLORSPACEA* l, BOOL w)
{
	BYTE* buf = (BYTE*) 0x1234;
	BOOL r;
	HPROFILE h;
	if (w)
	{
		LOGCOLORSPACEW lw;
		memcpy(&lw, l, offsetof(LOGCOLORSPACEW, lcsFilename));
		lw.lcsSize = sizeof(lw);
		MultiByteToWideChar(CP_ACP, 0, l->lcsFilename, -1, lw.lcsFilename, MAX_PATH);
		CALL(r, pCreateProfileFromLogColorSpaceW(&lw, &buf));
	}
	else
		CALL(r, pCreateProfileFromLogColorSpaceA(l, &buf));
	P("CreateProfileFromLogColorSpace%c(%s) -> %s buffer %s", w ? 'W' : 'A', what, R(r), !buf ? "NULL" :
	  buf == (BYTE*) 0x1234 ? "unchanged" : "set");
	if (!r || flt || !buf || buf == (BYTE*) 0x1234)
		return;
	{
		DWORD n = buf[0] << 24 | buf[1] << 16 | buf[2] << 8 | buf[3];
		P("  GlobalSize %s header size %lu crc %08lx", GlobalSize(buf) >= n ? ">= size" : "< size", n, crc32(buf, n));
		h = open_mem(buf, n, PROFILE_READ);
		if (h)
		{
			print_profile("  lcs", h);
			dump_from_handle("  lcs", h);
		}
		close_prof(h);
		/* new (round 7): whether the caller's GlobalFree takes the buffer (98 SE hands out a locked moveable block) */
		P("  GlobalFree(buffer) -> %s", GlobalFree(buf) ? "not freed" : "NULL");
		return;
	}
	GlobalFree(buf);
}

static void t_lcs(void)
{
	LOGCOLORSPACEA l;
	BYTE* buf;
	BOOL r;
	P("[lcs]");
	init_lcs(&l, LCS_sRGB);
	lcs_profile("sRGB", &l, FALSE);
	init_lcs(&l, LCS_WINDOWS_COLOR_SPACE);
	lcs_profile("windows colour space", &l, FALSE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	lcs_profile("calibrated RGB, gamma 2.2", &l, FALSE);
	l.lcsGammaRed = 0x10000; l.lcsGammaGreen = 0x1cccc; l.lcsGammaBlue = 0x30000;
	l.lcsIntent = LCS_GM_BUSINESS;
	lcs_profile("calibrated RGB, gamma 1/1.8/3, business", &l, FALSE);
	l.lcsIntent = LCS_GM_GRAPHICS;
	lcs_profile("calibrated RGB, graphics", &l, FALSE);
	l.lcsIntent = LCS_GM_ABS_COLORIMETRIC;
	lcs_profile("calibrated RGB, absolute", &l, FALSE);
	l.lcsIntent = 0;
	lcs_profile("calibrated RGB, intent 0", &l, FALSE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	lcs_profile("W calibrated RGB", &l, TRUE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	l.lcsGammaRed = l.lcsGammaGreen = l.lcsGammaBlue = 0;
	lcs_profile("calibrated RGB, gamma 0", &l, FALSE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	memset(&l.lcsEndpoints, 0, sizeof(l.lcsEndpoints));
	lcs_profile("calibrated RGB, zero endpoints", &l, FALSE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	l.lcsSignature = 0;
	lcs_profile("bad signature", &l, FALSE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	l.lcsVersion = 0x300;
	lcs_profile("version 0x300", &l, FALSE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	l.lcsSize = 20;
	lcs_profile("size 20", &l, FALSE);
	init_lcs(&l, 'K98T');
	lcs_profile("type K98T", &l, FALSE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	l.lcsIntent = 77;
	lcs_profile("intent 77", &l, FALSE);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	strcpy(l.lcsFilename, mnb_path);
	lcs_profile("calibrated RGB with a file name", &l, FALSE);
	CALL(r, pCreateProfileFromLogColorSpaceA(NULL, &buf));
	P("CreateProfileFromLogColorSpaceA(NULL) -> %s", R(r));
	init_lcs(&l, LCS_CALIBRATED_RGB);
	CALL(r, pCreateProfileFromLogColorSpaceA(&l, NULL));
	P("CreateProfileFromLogColorSpaceA(buffer NULL) -> %s", R(r));
}

/******************************** transforms ********************************/

static const WORD rgb_set[][3] = {
	{ 0, 0, 0 }, { 65535, 65535, 65535 }, { 65535, 0, 0 }, { 0, 65535, 0 }, { 0, 0, 65535 },
	{ 32768, 32768, 32768 }, { 16384, 32768, 49152 }, { 0x1234, 0xabcd, 0x7777 }, { 65535, 65535, 0 },
	{ 0, 65535, 65535 }, { 51400, 12850, 25700 }, { 257, 514, 771 }, { 0xfffe, 1, 0x8001 } };
#define NSET (sizeof(rgb_set) / sizeof(rgb_set[0]))

static const char* ctype_name(COLORTYPE t)
{
	static const char* n[] = { "?", "GRAY", "RGB", "XYZ", "Yxy", "Lab", "3_CHANNEL", "CMYK", "5_CHANNEL",
		"6_CHANNEL", "7_CHANNEL", "8_CHANNEL", "NAMED" };
	return (DWORD) t < 13 ? n[t] : "bad";
}

static void print_colors(const char* what, const COLOR* c, DWORD n, COLORTYPE t)
{
	char line[2000], *s = line;
	DWORD i;
	for (i = 0 ; i < n ; i++)
	{
		switch (t)
		{
		case COLOR_GRAY: s += sprintf(s, " %u", c[i].gray.gray); break;
		case COLOR_CMYK: s += sprintf(s, " %u/%u/%u/%u", c[i].cmyk.cyan, c[i].cmyk.magenta, c[i].cmyk.yellow,
		                             c[i].cmyk.black); break;
		case COLOR_5_CHANNEL: case COLOR_6_CHANNEL: case COLOR_7_CHANNEL: case COLOR_8_CHANNEL: case COLOR_NAMED:
			s += sprintf(s, " %s", hex(c[i].hifi.channel, 8)); break;
		default: s += sprintf(s, " %u/%u/%u", c[i].rgb.red, c[i].rgb.green, c[i].rgb.blue); break;
		}
	}
	P("%s%s", what, line);
}

static void translate(const char* what, HTRANSFORM x, COLORTYPE in, COLORTYPE out)
{
	COLOR ci[NSET], co[NSET];
	DWORD i;
	BOOL r;
	char w[200];
	memset(ci, 0, sizeof(ci));
	for (i = 0 ; i < NSET ; i++)
	{
		if (in == COLOR_GRAY)
			ci[i].gray.gray = rgb_set[i][1];
		else if (in == COLOR_CMYK)
		{
			ci[i].cmyk.cyan = rgb_set[i][0]; ci[i].cmyk.magenta = rgb_set[i][1]; ci[i].cmyk.yellow = rgb_set[i][2];
			ci[i].cmyk.black = (WORD) (i * 4000);
		}
		else
		{
			ci[i].rgb.red = rgb_set[i][0]; ci[i].rgb.green = rgb_set[i][1]; ci[i].rgb.blue = rgb_set[i][2];
		}
	}
	memset(co, 0xcc, sizeof(co));
	CALL(r, pTranslateColors(x, ci, NSET, in, co, out));
	sprintf(w, "%s TranslateColors(%s -> %s) -> %s:", what, ctype_name(in), ctype_name(out), R(r));
	if (r && !flt)
		print_colors(w, co, NSET, out);
	else
		P("%s", w);
}

static const BYTE pix8[] = { 0, 0, 0, 255, 255, 255, 255, 0, 0, 0, 255, 0, 0, 0, 255, 128, 128, 128, 64, 128, 192,
	18, 205, 119, 255, 255, 0, 0, 255, 255, 200, 50, 100, 1, 2, 3 };   /* 12 pixels, RGB order */

static DWORD fmt_bytes(BMFORMAT f)
{
	switch (f)
	{
	case BM_x555RGB: case BM_565RGB: case BM_x555XYZ: case BM_x555Yxy: case BM_x555Lab: case BM_x555G3CH: return 2;
	case BM_RGBTRIPLETS: case BM_BGRTRIPLETS: case BM_XYZTRIPLETS: case BM_YxyTRIPLETS: case BM_LabTRIPLETS:
	case BM_G3CHTRIPLETS: return 3;
	case BM_GRAY: return 1;
	case BM_16b_GRAY: return 2;
	case BM_16b_RGB: case BM_16b_XYZ: case BM_16b_Yxy: case BM_16b_Lab: case BM_16b_G3CH: return 6;
	case BM_5CHANNEL: return 5;
	case BM_6CHANNEL: return 6;
	case BM_7CHANNEL: return 7;
	case BM_8CHANNEL: return 8;
	default: return 4;
	}
}

/* 12 pixels as a 4x3 bitmap in format f (from the RGB pixel list) */
static void make_bits(BYTE* d, BMFORMAT f, DWORD stride)
{
	DWORD i, x, y;
	memset(d, 0, stride * 3);
	for (y = 0 ; y < 3 ; y++)
		for (x = 0 ; x < 4 ; x++)
		{
			const BYTE* s = pix8 + 3 * (y * 4 + x);
			BYTE* o = d + y * stride + x * fmt_bytes(f);
			WORD v;
			i = y * 4 + x;
			switch (f)
			{
			case BM_x555RGB: v = (WORD) ((s[0] >> 3) << 10 | (s[1] >> 3) << 5 | s[2] >> 3); o[0] = (BYTE) v; o[1] = (BYTE) (v >> 8); break;
			case BM_565RGB: v = (WORD) ((s[0] >> 3) << 11 | (s[1] >> 2) << 5 | s[2] >> 3); o[0] = (BYTE) v; o[1] = (BYTE) (v >> 8); break;
			case BM_RGBTRIPLETS: o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; break;
			case BM_BGRTRIPLETS: o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; break;
			case BM_xRGBQUADS: o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; o[3] = 0x5a; break;
			case BM_xBGRQUADS: o[0] = 0x5a; o[1] = s[0]; o[2] = s[1]; o[3] = s[2]; break;
			case BM_CMYKQUADS: o[0] = (BYTE) (255 - s[0]); o[1] = (BYTE) (255 - s[1]); o[2] = (BYTE) (255 - s[2]); o[3] = (BYTE) (i * 20); break;
			case BM_KYMCQUADS: o[3] = (BYTE) (255 - s[0]); o[2] = (BYTE) (255 - s[1]); o[1] = (BYTE) (255 - s[2]); o[0] = (BYTE) (i * 20); break;
			case BM_GRAY: o[0] = s[1]; break;
			case BM_16b_GRAY: o[0] = s[0]; o[1] = s[1]; break;
			case BM_16b_RGB: o[0] = s[2]; o[1] = s[2]; o[2] = s[1]; o[3] = s[1]; o[4] = s[0]; o[5] = s[0]; break;
			case BM_10b_RGB: { DWORD q = (DWORD) s[0] << 2 | (DWORD) s[1] << 12 | (DWORD) s[2] << 22; memcpy(o, &q, 4); } break;
			default: o[0] = s[0]; o[1] = s[1]; o[2] = s[2]; break;
			}
		}
}

static const char* fmt_name(BMFORMAT f)
{
	switch (f)
	{
	case BM_x555RGB: return "x555RGB"; case BM_565RGB: return "565RGB"; case BM_RGBTRIPLETS: return "RGBTRIPLETS";
	case BM_BGRTRIPLETS: return "BGRTRIPLETS"; case BM_xRGBQUADS: return "xRGBQUADS"; case BM_xBGRQUADS: return "xBGRQUADS";
	case BM_CMYKQUADS: return "CMYKQUADS"; case BM_KYMCQUADS: return "KYMCQUADS"; case BM_GRAY: return "GRAY";
	case BM_16b_GRAY: return "16b_GRAY"; case BM_16b_RGB: return "16b_RGB"; case BM_10b_RGB: return "10b_RGB";
	case BM_LabTRIPLETS: return "LabTRIPLETS"; case BM_XYZTRIPLETS: return "XYZTRIPLETS"; case BM_16b_Lab: return "16b_Lab";
	case BM_NAMED_INDEX: return "NAMED_INDEX";
	default: { static char b[16]; sprintf(b, "%04x", f); return b; }
	}
}

static DWORD cb_calls, cb_last;
static BOOL WINAPI bm_callback(ULONG done, ULONG total, LPARAM lp)
{
	cb_calls++;
	cb_last = done << 16 | (total & 0xffff);
	return (BOOL) lp;
}

static void bits(const char* what, HTRANSFORM x, BMFORMAT in, BMFORMAT out, DWORD instride, DWORD outstride,
                 PBMCALLBACKFN cb, LPARAM lp)
{
	BYTE src[3 * 64], dst[3 * 64 + 16];
	BOOL r;
	DWORD os = outstride ? outstride : ((4 * fmt_bytes(out) + 3) & ~3);
	make_bits(src, in, instride ? instride : (4 * fmt_bytes(in) + 3) & ~3);
	memset(dst, 0xcc, sizeof(dst));
	cb_calls = 0; cb_last = 0;
	CALL(r, pTranslateBitmapBits(x, src, in, 4, 3, instride, dst, out, outstride, cb, lp));
	P("%s TranslateBitmapBits(%s stride %lu -> %s stride %lu%s) -> %s callback %lu last %08lx", what, fmt_name(in),
	  instride, fmt_name(out), outstride, cb ? lp ? ", callback" : ", callback FALSE" : "", R(r), cb_calls, cb_last);
	if (r && !flt)
	{
		P("  %s", hex(dst, os));
		P("  %s", hex(dst + os, os));
		P("  %s ... %s", hex(dst + 2 * os, os), hex(dst + 3 * os, 4));
	}
}

static void check(const char* what, HTRANSFORM x, COLORTYPE in)
{
	COLOR ci[NSET];
	BYTE res[NSET + 4], src[3 * 64];
	DWORD i;
	BOOL r;
	char line[400], *s;
	memset(ci, 0, sizeof(ci));
	for (i = 0 ; i < NSET ; i++)
	{
		ci[i].rgb.red = rgb_set[i][0]; ci[i].rgb.green = rgb_set[i][1]; ci[i].rgb.blue = rgb_set[i][2];
	}
	memset(res, 0xcc, sizeof(res));
	CALL(r, pCheckColors(x, ci, NSET, in, res));
	s = line;
	for (i = 0 ; i < NSET + 1 ; i++)
		s += sprintf(s, " %u", res[i]);
	P("%s CheckColors(%s) -> %s:%s", what, ctype_name(in), R(r), line);
	make_bits(src, BM_RGBTRIPLETS, 12);
	memset(res, 0xcc, sizeof(res));
	cb_calls = 0;
	CALL(r, pCheckBitmapBits(x, src, BM_RGBTRIPLETS, 4, 3, 0, res, bm_callback, 1));
	s = line;
	for (i = 0 ; i < 13 ; i++)
		s += sprintf(s, " %u", res[i]);
	P("%s CheckBitmapBits(RGBTRIPLETS) -> %s callback %lu:%s", what, R(r), cb_calls, line);
}

static void cmm_info(const char* what, HTRANSFORM x)
{
	DWORD i, v;
	char line[300], *s = line;
	for (i = 0 ; i <= 7 ; i++)
	{
		CALL(v, pGetCMMInfo(x, i));
		s += sprintf(s, " %lu:%s", i, flt ? "fault" : sig(v));
	}
	P("%s GetCMMInfo%s", what, line);
}

static void del(const char* what, HTRANSFORM x)
{
	BOOL r;
	if (!x)
		return;
	CALL(r, pDeleteColorTransform(x));
	P("%s DeleteColorTransform -> %s", what, R(r));
}

static HTRANSFORM multi(const char* what, HPROFILE* hp, DWORD n, DWORD* intents, DWORD ni, DWORD flags, DWORD cmm)
{
	HTRANSFORM x;
	CALL(x, pCreateMultiProfileTransform(hp, n, intents, ni, flags, cmm));
	P("%s CreateMultiProfileTransform -> %s", what, RH(x));
	return flt ? NULL : x;
}

static HPROFILE hs_srgb, hs_mnb, hs_own[5];

static void t_xform(void)
{
	LOGCOLORSPACEA l;
	LOGCOLORSPACEW lw;
	HTRANSFORM x;
	HPROFILE hp[4];
	DWORD it[4] = { 0, 0, 0, 0 }, i;
	BOOL r;
	P("[xform]");
	init_lcs(&l, LCS_sRGB);
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, 0));
	P("CreateColorTransformA(sRGB -> sRGB profile) -> %s", RH(x));
	if (x)
	{
		cmm_info("sRGB->sRGB", x);
		cmm_info("NULL transform", NULL);
		translate("sRGB->sRGB", x, COLOR_RGB, COLOR_RGB);
		translate("sRGB->sRGB", x, COLOR_RGB, COLOR_XYZ);
		translate("sRGB->sRGB", x, COLOR_RGB, COLOR_CMYK);
		translate("sRGB->sRGB", x, COLOR_GRAY, COLOR_RGB);
		translate("sRGB->sRGB", x, COLOR_3_CHANNEL, COLOR_3_CHANNEL);
		translate("sRGB->sRGB", x, (COLORTYPE) 0, COLOR_RGB);
		translate("sRGB->sRGB", x, COLOR_RGB, (COLORTYPE) 77);
		check("sRGB->sRGB", x, COLOR_RGB);
		bits("sRGB->sRGB", x, BM_RGBTRIPLETS, BM_RGBTRIPLETS, 0, 0, NULL, 0);
		bits("sRGB->sRGB", x, BM_RGBTRIPLETS, BM_xRGBQUADS, 0, 0, NULL, 0);
		bits("sRGB->sRGB", x, BM_xRGBQUADS, BM_BGRTRIPLETS, 0, 0, bm_callback, 1);
		bits("sRGB->sRGB", x, BM_x555RGB, BM_565RGB, 0, 0, NULL, 0);
		bits("sRGB->sRGB", x, BM_565RGB, BM_x555RGB, 0, 0, NULL, 0);
		bits("sRGB->sRGB", x, BM_xBGRQUADS, BM_RGBTRIPLETS, 16, 13, NULL, 0);
		bits("sRGB->sRGB", x, BM_16b_RGB, BM_16b_RGB, 0, 0, NULL, 0);
		bits("sRGB->sRGB", x, BM_10b_RGB, BM_RGBTRIPLETS, 0, 0, NULL, 0);
		bits("sRGB->sRGB", x, BM_RGBTRIPLETS, BM_GRAY, 0, 0, NULL, 0);
		bits("sRGB->sRGB", x, BM_RGBTRIPLETS, BM_CMYKQUADS, 0, 0, NULL, 0);
		bits("sRGB->sRGB", x, BM_RGBTRIPLETS, BM_RGBTRIPLETS, 0, 0, bm_callback, 0);
		bits("sRGB->sRGB", x, BM_RGBTRIPLETS, BM_RGBTRIPLETS, 5, 0, NULL, 0);
		bits("sRGB->sRGB", x, (BMFORMAT) 0x7777, BM_RGBTRIPLETS, 0, 0, NULL, 0);
		CALL(r, pTranslateBitmapBits(x, NULL, BM_RGBTRIPLETS, 4, 3, 0, NULL, BM_RGBTRIPLETS, 0, NULL, 0));
		P("sRGB->sRGB TranslateBitmapBits(NULL) -> %s", R(r));
		CALL(r, pTranslateColors(x, NULL, 1, COLOR_RGB, NULL, COLOR_RGB));
		P("sRGB->sRGB TranslateColors(NULL) -> %s", R(r));
		{
			COLOR c[1];
			c[0].rgb.red = 1;
			CALL(r, pTranslateColors(x, c, 0, COLOR_RGB, c, COLOR_RGB));
			P("sRGB->sRGB TranslateColors(count 0) -> %s", R(r));
		}
		del("sRGB->sRGB", x);
		del("sRGB->sRGB (again)", x);
	}
	init_lcs(&l, LCS_CALIBRATED_RGB);
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, 0));
	P("CreateColorTransformA(calibrated 709 gamma 2.2 -> sRGB) -> %s", RH(x));
	if (x)
	{
		translate("cal->sRGB", x, COLOR_RGB, COLOR_RGB);
		bits("cal->sRGB", x, BM_RGBTRIPLETS, BM_RGBTRIPLETS, 0, 0, NULL, 0);
	}
	del("cal->sRGB", x);
	l.lcsGammaRed = 0x10000; l.lcsGammaGreen = 0x1cccc; l.lcsGammaBlue = 0x30000;
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, 0));
	P("CreateColorTransformA(calibrated gamma 1/1.8/3 -> sRGB) -> %s", RH(x));
	if (x)
		translate("cal2->sRGB", x, COLOR_RGB, COLOR_RGB);
	del("cal2->sRGB", x);
	init_lcs(&l, LCS_sRGB);
	CALL(x, pCreateColorTransformA(&l, hs_mnb, NULL, 0));
	P("CreateColorTransformA(sRGB -> MNB22G18) -> %s", RH(x));
	if (x)
	{
		cmm_info("sRGB->MNB", x);
		translate("sRGB->MNB", x, COLOR_RGB, COLOR_RGB);
		bits("sRGB->MNB", x, BM_RGBTRIPLETS, BM_RGBTRIPLETS, 0, 0, NULL, 0);
	}
	del("sRGB->MNB", x);
	CALL(x, pCreateColorTransformA(&l, hs_srgb, hs_mnb, 0));
	P("CreateColorTransformA(sRGB -> sRGB, target MNB22G18) -> %s", RH(x));
	if (x)
		translate("proof", x, COLOR_RGB, COLOR_RGB);
	del("proof", x);
	CALL(x, pCreateColorTransformA(&l, hs_srgb, hs_mnb, PROOF_MODE));
	P("CreateColorTransformA(target MNB22G18, PROOF_MODE) -> %s", RH(x));
	del("proof2", x);
	for (i = 0 ; i < 5 ; i++)
	{
		char w[64];
		sprintf(w, "sRGB->%s", own_name[i]);
		CALL(x, pCreateColorTransformA(&l, hs_own[i], NULL, ENABLE_GAMUT_CHECKING));
		P("CreateColorTransformA(sRGB -> %s, gamut checking) -> %s", own_name[i], RH(x));
		if (!x)
			continue;
		translate(w, x, COLOR_RGB, i == 2 ? COLOR_GRAY : i == 4 ? COLOR_CMYK : COLOR_RGB);
		check(w, x, COLOR_RGB);
		bits(w, x, BM_RGBTRIPLETS, i == 2 ? BM_GRAY : i == 4 ? BM_CMYKQUADS : BM_RGBTRIPLETS, 0, 0, NULL, 0);
		if (i == 1)
		{
			/* the byte orders of the formats, on a transform that is not the identity */
			bits(w, x, BM_16b_RGB, BM_RGBTRIPLETS, 0, 0, NULL, 0);
			bits(w, x, BM_10b_RGB, BM_RGBTRIPLETS, 0, 0, NULL, 0);
			bits(w, x, BM_xBGRQUADS, BM_RGBTRIPLETS, 0, 0, NULL, 0);
			bits(w, x, BM_BGRTRIPLETS, BM_xRGBQUADS, 0, 0, NULL, 0);
			bits(w, x, BM_RGBTRIPLETS, BM_16b_RGB, 0, 0, NULL, 0);
			bits(w, x, BM_RGBTRIPLETS, BM_10b_RGB, 0, 0, NULL, 0);
			bits(w, x, BM_RGBTRIPLETS, BM_xBGRQUADS, 0, 0, NULL, 0);
		}
		if (i == 4)
			bits(w, x, BM_RGBTRIPLETS, BM_KYMCQUADS, 0, 0, NULL, 0);
		del(w, x);
	}
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, USE_RELATIVE_COLORIMETRIC));
	P("CreateColorTransformA(USE_RELATIVE_COLORIMETRIC) -> %s", RH(x));
	del("rel", x);
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, FAST_TRANSLATE));
	P("CreateColorTransformA(FAST_TRANSLATE) -> %s", RH(x));
	del("fast", x);
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, 0x80000000));
	P("CreateColorTransformA(flags 0x80000000) -> %s", RH(x));
	del("flags", x);
	CALL(x, pCreateColorTransformA(&l, NULL, NULL, 0));
	P("CreateColorTransformA(no destination) -> %s", RH(x));
	if (x)
		translate("sRGB->none", x, COLOR_RGB, COLOR_RGB);
	del("sRGB->none", x);
	CALL(x, pCreateColorTransformA(NULL, hs_srgb, NULL, 0));
	P("CreateColorTransformA(NULL colour space) -> %s", RH(x));
	del("null", x);
	init_lcs(&l, LCS_sRGB);
	l.lcsSignature = 0;
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, 0));
	P("CreateColorTransformA(bad signature) -> %s", RH(x));
	del("badsig", x);
	init_lcs(&l, 'K98T');
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, 0));
	P("CreateColorTransformA(type K98T) -> %s", RH(x));
	del("k98t", x);
	init_lcs(&l, LCS_CALIBRATED_RGB);
	strcpy(l.lcsFilename, mnb_path);
	CALL(x, pCreateColorTransformA(&l, hs_srgb, NULL, 0));
	P("CreateColorTransformA(calibrated with a file name MNB22G18) -> %s", RH(x));
	if (x)
		translate("file->sRGB", x, COLOR_RGB, COLOR_RGB);
	del("file->sRGB", x);
	CALL(x, pCreateColorTransformA(&l, (HPROFILE) 0x1234, NULL, 0));
	P("CreateColorTransformA(bad destination handle) -> %s", RH(x));
	del("bad", x);
	init_lcs(&l, LCS_sRGB);
	memcpy(&lw, &l, offsetof(LOGCOLORSPACEW, lcsFilename));
	lw.lcsSize = sizeof(lw);
	lw.lcsFilename[0] = 0;
	CALL(x, pCreateColorTransformW(&lw, hs_srgb, NULL, 0));
	P("CreateColorTransformW(sRGB -> sRGB) -> %s", RH(x));
	if (x)
		translate("W sRGB->sRGB", x, COLOR_RGB, COLOR_RGB);
	del("W", x);

	/* multi-profile */
	hp[0] = hs_srgb; hp[1] = hs_mnb;
	x = multi("sRGB+MNB", hp, 2, it, 1, 0, INDEX_DONT_CARE);
	if (x)
	{
		cmm_info("sRGB+MNB", x);
		translate("sRGB+MNB", x, COLOR_RGB, COLOR_RGB);
		check("sRGB+MNB", x, COLOR_RGB);
	}
	del("sRGB+MNB", x);
	for (i = 0 ; i < 4 ; i++)
	{
		char w[64];
		it[0] = i;
		sprintf(w, "sRGB+MNB intent %lu", i);
		x = multi(w, hp, 2, it, 1, 0, INDEX_DONT_CARE);
		if (x)
			translate(w, x, COLOR_RGB, COLOR_RGB);
		del(w, x);
	}
	it[0] = 0;
	it[1] = 3;
	x = multi("sRGB+MNB intents 0,3", hp, 2, it, 2, 0, INDEX_DONT_CARE);
	del("sRGB+MNB intents 0,3", x);
	x = multi("sRGB+MNB 3 intents", hp, 2, it, 3, 0, INDEX_DONT_CARE);
	del("sRGB+MNB 3 intents", x);
	it[1] = 0;
	x = multi("sRGB+MNB 0 intents", hp, 2, it, 0, 0, INDEX_DONT_CARE);
	del("sRGB+MNB 0 intents", x);
	x = multi("sRGB+MNB intents NULL", hp, 2, NULL, 1, 0, INDEX_DONT_CARE);
	del("sRGB+MNB intents NULL", x);
	it[0] = 77;
	x = multi("sRGB+MNB intent 77", hp, 2, it, 1, 0, INDEX_DONT_CARE);
	del("sRGB+MNB intent 77", x);
	it[0] = 0;
	x = multi("sRGB+MNB cmm Win", hp, 2, it, 1, 0, CMM_WINDOWS_DEFAULT);
	del("sRGB+MNB cmm Win", x);
	x = multi("sRGB+MNB cmm K98T", hp, 2, it, 1, 0, 'K98T');
	del("sRGB+MNB cmm K98T", x);
	x = multi("sRGB+MNB cmm Lino", hp, 2, it, 1, 0, 'Lino');
	del("sRGB+MNB cmm Lino", x);
	x = multi("sRGB only", hp, 1, it, 1, 0, INDEX_DONT_CARE);
	if (x)
	{
		translate("sRGB only", x, COLOR_RGB, COLOR_XYZ);
		translate("sRGB only", x, COLOR_RGB, COLOR_Lab);
		translate("sRGB only", x, COLOR_RGB, COLOR_RGB);
	}
	del("sRGB only", x);
	x = multi("none", hp, 0, it, 1, 0, INDEX_DONT_CARE);
	del("none", x);
	x = multi("NULL list", NULL, 2, it, 1, 0, INDEX_DONT_CARE);
	del("NULL list", x);
	hp[1] = NULL;
	x = multi("sRGB+NULL", hp, 2, it, 1, 0, INDEX_DONT_CARE);
	del("sRGB+NULL", x);
	for (i = 0 ; i < 5 ; i++)
	{
		char w[64];
		hp[0] = hs_srgb; hp[1] = hs_own[i];
		sprintf(w, "sRGB+%s", own_name[i]);
		x = multi(w, hp, 2, it, 1, ENABLE_GAMUT_CHECKING, INDEX_DONT_CARE);
		if (x)
		{
			translate(w, x, COLOR_RGB, i == 2 ? COLOR_GRAY : i == 4 ? COLOR_CMYK : COLOR_RGB);
			check(w, x, COLOR_RGB);
		}
		del(w, x);
		hp[0] = hs_own[i]; hp[1] = hs_srgb;
		sprintf(w, "%s+sRGB", own_name[i]);
		x = multi(w, hp, 2, it, 1, 0, INDEX_DONT_CARE);
		if (x)
		{
			COLORTYPE in = i == 2 ? COLOR_GRAY : i == 4 ? COLOR_CMYK : COLOR_RGB;
			translate(w, x, in, COLOR_RGB);
			if (i == 4)
				bits(w, x, BM_CMYKQUADS, BM_RGBTRIPLETS, 0, 0, NULL, 0);
			if (i == 4)
				bits(w, x, BM_KYMCQUADS, BM_xRGBQUADS, 0, 0, NULL, 0);
			if (i == 2)
				bits(w, x, BM_GRAY, BM_RGBTRIPLETS, 0, 0, NULL, 0);
		}
		del(w, x);
	}
	hp[0] = hs_own[0]; hp[1] = hs_own[1];
	x = multi("own RGB 2.2+own wide RGB", hp, 2, it, 1, 0, INDEX_DONT_CARE);
	if (x)
		translate("own RGB 2.2+own wide RGB", x, COLOR_RGB, COLOR_RGB);
	del("own RGB 2.2+own wide RGB", x);
	hp[0] = hs_own[3]; hp[1] = hs_own[4];
	x = multi("own RGB LUT+own CMYK LUT", hp, 2, it, 1, 0, INDEX_DONT_CARE);
	if (x)
		translate("own RGB LUT+own CMYK LUT", x, COLOR_RGB, COLOR_CMYK);
	del("own RGB LUT+own CMYK LUT", x);
	hp[0] = hs_srgb; hp[1] = hs_own[4]; hp[2] = hs_mnb;
	x = multi("sRGB+CMYK+MNB", hp, 3, it, 1, 0, INDEX_DONT_CARE);
	if (x)
		translate("sRGB+CMYK+MNB", x, COLOR_RGB, COLOR_RGB);
	del("sRGB+CMYK+MNB", x);
	hp[0] = hs_srgb; hp[1] = hs_own[4]; hp[2] = hs_own[4];
	x = multi("sRGB+CMYK+CMYK", hp, 3, it, 1, 0, INDEX_DONT_CARE);
	del("sRGB+CMYK+CMYK", x);
	hp[0] = hs_own[4]; hp[1] = hs_own[4];
	x = multi("CMYK+CMYK", hp, 2, it, 1, 0, INDEX_DONT_CARE);
	if (x)
		translate("CMYK+CMYK", x, COLOR_CMYK, COLOR_CMYK);
	del("CMYK+CMYK", x);
}

static void t_link(void)
{
	HPROFILE hp[3];
	DWORD it[3] = { 0, 0, 0 };
	BYTE* buf;
	BOOL r;
	HPROFILE h;
	P("[link]");
	hp[0] = hs_srgb; hp[1] = hs_mnb;
	buf = (BYTE*) 0x1234;
	CALL(r, pCreateDeviceLinkProfile(hp, 2, it, 1, 0, &buf, INDEX_DONT_CARE));
	P("CreateDeviceLinkProfile(sRGB, MNB) -> %s buffer %s", R(r), buf == (BYTE*) 0x1234 ? "unchanged" : buf ? "set" : "NULL");
	if (r && !flt && buf && buf != (BYTE*) 0x1234)
	{
		DWORD n = buf[0] << 24 | buf[1] << 16 | buf[2] << 8 | buf[3];
		h = open_mem(buf, n, PROFILE_READ);
		if (h)
		{
			HTRANSFORM x;
			print_header("  link", h);
			dump_from_handle("  link", h);
			x = multi("link", &h, 1, it, 1, 0, INDEX_DONT_CARE);
			if (x)
				translate("link", x, COLOR_RGB, COLOR_RGB);
			del("link", x);
		}
		close_prof(h);
		GlobalFree(buf);
	}
	buf = (BYTE*) 0x1234;
	CALL(r, pCreateDeviceLinkProfile(hp, 1, it, 1, 0, &buf, INDEX_DONT_CARE));
	P("CreateDeviceLinkProfile(one profile) -> %s", R(r));
	CALL(r, pCreateDeviceLinkProfile(hp, 2, it, 1, 0, NULL, INDEX_DONT_CARE));
	P("CreateDeviceLinkProfile(buffer NULL) -> %s", R(r));
	CALL(r, pCreateDeviceLinkProfile(NULL, 2, it, 1, 0, &buf, INDEX_DONT_CARE));
	P("CreateDeviceLinkProfile(NULL list) -> %s", R(r));
}

/******************************** registry ********************************/

#define ICMKEY "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\ICM"

/* values under key (and its subkeys) whose name or data contains "k98" (case-insensitive) */
static void reg_find(HKEY root, const char* key, int depth)
{
	HKEY k;
	DWORD i;
	char name[260], sub[600];
	BYTE data[1024];
	if (RegOpenKeyExA(root, key, 0, KEY_READ, &k))
		return;
	for (i = 0 ; ; i++)
	{
		DWORD nn = sizeof(name), dn = sizeof(data) - 2, type;
		char low[1300];
		if (RegEnumValueA(k, i, name, &nn, NULL, &type, data, &dn))
			break;
		data[dn] = data[dn + 1] = 0;
		sprintf(low, "%s|%s", name, type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ ? (char*) data : "");
		CharLowerA(low);
		if (strstr(low, "k98"))
		{
			if (type == REG_SZ || type == REG_EXPAND_SZ)
				P("  reg %s\\%s: \"%s\" type %lu \"%s\"", key, *key ? "" : "", name, type, rel((char*) data));
			else
				P("  reg %s: \"%s\" type %lu size %lu %s", key, name, type, dn, hex(data, dn < 64 ? dn : 64));
		}
	}
	for (i = 0 ; depth < 3 ; i++)
	{
		if (RegEnumKeyA(k, i, name, sizeof(name)))
			break;
		sprintf(sub, "%s%s%s", key, *key ? "\\" : "", name);
		{
			char low[600];
			strcpy(low, name);
			CharLowerA(low);
			if (strstr(low, "k98"))
				P("  reg key %s", sub);
		}
		reg_find(root, sub, depth + 1);
	}
	RegCloseKey(k);
}

/* every key and value under ICM (names only for keys with more than 30 values) as info lines */
static void reg_list(const char* key, int depth)
{
	HKEY k;
	DWORD i;
	char name[260], sub[600];
	BYTE data[600];
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &k))
	{
		P("info: no key %s", key);
		return;
	}
	for (i = 0 ; i < 30 ; i++)
	{
		DWORD nn = sizeof(name), dn = sizeof(data) - 2, type;
		if (RegEnumValueA(k, i, name, &nn, NULL, &type, data, &dn))
			break;
		data[dn] = data[dn + 1] = 0;
		if (type == REG_SZ)
			P("info:   %s: \"%s\" = \"%s\"", key, name, rel((char*) data));
		else
			P("info:   %s: \"%s\" type %lu %s", key, name, type, hex(data, dn < 48 ? dn : 48));
	}
	for (i = 0 ; depth < 3 ; i++)
	{
		if (RegEnumKeyA(k, i, name, sizeof(name)))
			break;
		sprintf(sub, "%s\\%s", key, name);
		P("info: key %s", sub);
		reg_list(sub, depth + 1);
	}
	RegCloseKey(k);
}

static void t_cmm(void)
{
	BOOL r;
	HTRANSFORM x;
	HPROFILE hp[2];
	DWORD it[1] = { 0 };
	char path[MAX_PATH];
	P("[cmm]");
	CALL(r, pRegisterCMMA(NULL, 'K98T', "k98icmx.dll"));
	P("RegisterCMMA(K98T, k98icmx.dll (no file)) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	sprintf(path, "%s\\k98icm.exe", exe_dir);
	CALL(r, pRegisterCMMA(NULL, 'K98U', path));
	P("RegisterCMMA(K98U, <EXE>\\k98icm.exe) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	CALL(r, pRegisterCMMA("\\\\K98ICM", 'K98V', "k98icmx.dll"));
	P("RegisterCMMA(machine) -> %s", R(r));
	CALL(r, pRegisterCMMA(NULL, 'K98V', NULL));
	P("RegisterCMMA(NULL dll) -> %s", R(r));
	CALL(r, pRegisterCMMA(NULL, 0, "k98icmx.dll"));
	P("RegisterCMMA(id 0) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	CALL(r, pRegisterCMMW(NULL, 'K98W', wide("k98icmw.dll")));
	P("RegisterCMMW(K98W) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	CALL(r, pRegisterCMMA(NULL, 'K98I', "icm32.dll"));
	P("RegisterCMMA(K98I, icm32.dll) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	{
		HKEY k;
		if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, ICMKEY "\\ICMatchers", &k))
		{
			char v[MAX_PATH];
			DWORD i;
			for (i = 0 ; ; i++)
			{
				char vn[64];
				DWORD nn = sizeof(vn), dn = sizeof(v), type;
				if (RegEnumValueA(k, i, vn, &nn, NULL, &type, (BYTE*) v, &dn))
					break;
				P("  ICMatchers \"%s\" type %lu \"%s\"", vn, type, type == REG_SZ ? rel(v) : "");
			}
			RegCloseKey(k);
		}
	}
	CALL(r, pSelectCMM('K98I'));
	P("SelectCMM(K98I) -> %s", R(r));
	{
		HTRANSFORM x2;
		DWORD it2[1] = { 0 };
		HPROFILE hp2[2];
		hp2[0] = hs_srgb; hp2[1] = hs_mnb;
		x2 = multi("cmm K98I", hp2, 2, it2, 1, 0, 'K98I');
		if (x2)
			cmm_info("cmm K98I", x2);
		del("cmm K98I", x2);
		x2 = multi("after SelectCMM(K98I)", hp2, 2, it2, 1, 0, INDEX_DONT_CARE);
		if (x2)
			cmm_info("after SelectCMM(K98I)", x2);
		del("after SelectCMM(K98I)", x2);
	}
	CALL(r, pUnregisterCMMA(NULL, 'K98I'));
	P("UnregisterCMMA(K98I) -> %s", R(r));
	CALL(r, pSelectCMM('K98T'));
	P("SelectCMM(K98T) -> %s", R(r));
	hp[0] = hs_srgb; hp[1] = hs_mnb;
	x = multi("after SelectCMM(K98T)", hp, 2, it, 1, 0, INDEX_DONT_CARE);
	if (x)
		cmm_info("after SelectCMM(K98T)", x);
	del("after SelectCMM(K98T)", x);
	CALL(r, pSelectCMM('K98X'));
	P("SelectCMM(K98X, not registered) -> %s", R(r));
	CALL(r, pSelectCMM('Lino'));
	P("SelectCMM(Lino) -> %s", R(r));
	CALL(r, pSelectCMM('Win '));
	P("SelectCMM(Win) -> %s", R(r));
	CALL(r, pSelectCMM(0));
	P("SelectCMM(0) -> %s", R(r));
	x = multi("after SelectCMM(0)", hp, 2, it, 1, 0, INDEX_DONT_CARE);
	if (x)
		cmm_info("after SelectCMM(0)", x);
	del("after SelectCMM(0)", x);
	CALL(r, pUnregisterCMMA(NULL, 'K98T'));
	P("UnregisterCMMA(K98T) -> %s", R(r));
	CALL(r, pUnregisterCMMA(NULL, 'K98T'));
	P("UnregisterCMMA(K98T, again) -> %s", R(r));
	CALL(r, pUnregisterCMMA(NULL, 'K98U'));
	P("UnregisterCMMA(K98U) -> %s", R(r));
	CALL(r, pUnregisterCMMA(NULL, 0));
	P("UnregisterCMMA(0) -> %s", R(r));
	CALL(r, pUnregisterCMMA("\\\\K98ICM", 'K98W'));
	P("UnregisterCMMA(machine) -> %s", R(r));
	CALL(r, pUnregisterCMMW(NULL, 'K98W'));
	P("UnregisterCMMW(K98W) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	P("cmm registry checked");
}

static void enum_profiles(const char* what, ENUMTYPEA* e, const char* want)
{
	DWORD size = 0, n = 77, i;
	BOOL r;
	BYTE* b;
	char* s;
	int found = 0;
	CALL(r, pEnumColorProfilesA(NULL, e, NULL, &size, &n));
	P("%s EnumColorProfilesA(NULL buffer) -> %s count %lu", what, R(r), n);
	if (!size || size > 1000000)
		return;
	b = (BYTE*) malloc(size + 2);
	{
		DWORD s1 = 3, n1 = 77;
		CALL(r, pEnumColorProfilesA(NULL, e, b, &s1, &n1));
		P("%s EnumColorProfilesA(size 3) -> %s count %lu size %s", what, R(r), n1, s1 == size ? "same" : "other");
	}
	n = 77;
	CALL(r, pEnumColorProfilesA(NULL, e, b, &size, &n));
	P("%s EnumColorProfilesA -> %s", what, R(r));
	if (r && !flt)
	{
		char line[2000] = "";
		for (i = 0, s = (char*) b ; i < n && *s ; i++, s += strlen(s) + 1)
		{
			if (want && !lstrcmpiA(s, want))
				found = 1;
			if (strlen(line) < 1800)
				sprintf(line + strlen(line), " [%s]", rel(s));
		}
		P("%s %s k98icm profile; names %s", what, found ? "with" : "without", strchr(b, '\\') ? "with paths" : "only");
		P("info: %s count %lu size %lu:%s", what, n, size, line);
	}
	free(b);
}

/* every value of this name below key (the monitor's profile list) */
static void find_value(const char* key, const char* value, int depth)
{
	HKEY k;
	DWORD i, type, dn;
	char name[260], sub[700];
	BYTE data[600];
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &k))
		return;
	dn = sizeof(data);
	if (!RegQueryValueExA(k, value, NULL, &type, data, &dn))
	{
		P("info: %s \"%s\"", key, value);
		P("  value %s type %lu size %lu %s", value, type, dn, hex(data, dn < 80 ? dn : 80));
	}
	for (i = 0 ; depth < 6 ; i++)
	{
		if (RegEnumKeyA(k, i, name, sizeof(name)))
			break;
		sprintf(sub, "%s\\%s", key, name);
		find_value(sub, value, depth + 1);
	}
	RegCloseKey(k);
}

/* the temporary printer's keys and values */
static void dump_printer(void)
{
	static const char* keys[] = { "System\\CurrentControlSet\\Control\\Print\\Printers\\K98ICM printer",
		"System\\CurrentControlSet\\Control\\Print\\Printers\\K98ICM printer\\PrinterDriverData" };
	DWORD i, j;
	for (j = 0 ; j < 2 ; j++)
	{
		HKEY k2;
		if (RegOpenKeyA(HKEY_LOCAL_MACHINE, keys[j], &k2))
			continue;
		for (i = 0 ; ; i++)
		{
			char vn[260];
			BYTE vd[600];
			DWORD nn = sizeof(vn), dn = sizeof(vd), type;
			if (RegEnumValueA(k2, i, vn, &nn, NULL, &type, vd, &dn))
				break;
			if (j == 0 && !strcmp(vn, "Name"))
				continue;
			P("  printer%s \"%s\" type %lu size %lu %s", j ? " PrinterDriverData" : "", vn, type, dn,
			  hex(vd, dn < 80 ? dn : 80));
		}
		RegCloseKey(k2);
	}
}

static void t_inst(void)
{
	char src[MAX_PATH], src2[MAX_PATH], dst[MAX_PATH], key[300], name[64];
	BOOL r;
	ENUMTYPEA e;
	HKEY k;
	DWORD i;
	P("[inst]");
	sprintf(src, "%s\\k98icm1.icm", exe_dir);
	sprintf(src2, "%s\\k98icm2.icm", exe_dir);
	write_file(src, own[0], own_n[0]);
	write_file(src2, own[4], own_n[4]);
	sprintf(dst, "%s\\k98icm1.icm", color_dir);
	P("info: registry before");
	reg_list(ICMKEY, 0);
	CALL(r, pInstallColorProfileA(NULL, src));
	P("InstallColorProfileA(<EXE>\\k98icm1.icm) -> %s", R(r));
	P("  file in the colour directory: %s", GetFileAttributesA(dst) != 0xffffffff ? "yes" : "no");
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	CALL(r, pInstallColorProfileA(NULL, src));
	P("InstallColorProfileA(again) -> %s", R(r));
	CALL(r, pInstallColorProfileA(NULL, "k98icm1.icm"));
	P("InstallColorProfileA(name only, installed) -> %s", R(r));
	CALL(r, pInstallColorProfileA(NULL, "k98icm3.icm"));
	P("InstallColorProfileA(name only, missing) -> %s", R(r));
	CALL(r, pInstallColorProfileA(NULL, NULL));
	P("InstallColorProfileA(NULL) -> %s", R(r));
	CALL(r, pInstallColorProfileA("\\\\K98ICM", src));
	P("InstallColorProfileA(machine) -> %s", R(r));
	{
		char txt[MAX_PATH];
		sprintf(txt, "%s\\k98icm text.icm", exe_dir);
		write_file(txt, "not a profile", 13);
		CALL(r, pInstallColorProfileA(NULL, txt));
		P("InstallColorProfileA(text file) -> %s", R(r));
		DeleteFileA(txt);
		sprintf(txt, "%s\\k98icm text.icm", color_dir);
		P("  text file in the colour directory: %s", GetFileAttributesA(txt) != 0xffffffff ? "yes" : "no");
		DeleteFileA(txt);
	}
	{
		BYTE* d3 = (BYTE*) malloc(own_n[0]);
		char src3[MAX_PATH];
		memcpy(d3, own[0], own_n[0]);
		be32(d3 + 12, 'scnr'); be32(d3 + 44, 0x00010002); be32(d3 + 48, 'K98M'); be32(d3 + 52, 0x01020304);
		be32(d3 + 56, 0x11223344); be32(d3 + 60, 0x55667788); be32(d3 + 64, 2); be32(d3 + 80, 'K98C');
		sprintf(src3, "%s\\k98icm3.icm", exe_dir);
		write_file(src3, d3, own_n[0]);
		free(d3);
		CALL(r, pInstallColorProfileA(NULL, src3));
		P("InstallColorProfileA(<EXE>\\k98icm3.icm, scnr, flags/manufacturer/model/attributes set) -> %s", R(r));
		reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
		DeleteFileA(src3);
	}
	/* the first DWORD of the registry value: profiles of other spaces and classes */
	{
		static const struct { int prof; DWORD cls; const char* file; } v[] = {
			{ 2, 0, "k98icm5.icm" }, { 4, 'mntr', "k98icm6.icm" }, { 3, 0, "k98icm7.icm" }, { 1, 0, "k98icm8.icm" },
			{ 2, 'prtr', "k98icm9.icm" }, { 4, 'scnr', "k98icma.icm" }, { 4, 0, "k98icmb.icm" }, { 4, 0, "k98icmc.icm" } };
		DWORD k;
		for (k = 0 ; k < 8 ; k++)
		{
			char sp[MAX_PATH];
			BYTE* d4 = (BYTE*) malloc(own_n[v[k].prof]);
			memcpy(d4, own[v[k].prof], own_n[v[k].prof]);
			if (v[k].cls)
				be32(d4 + 12, v[k].cls);
			if (k == 6)
				be32(d4 + 16, 'RGB ');           /* the CMYK printer profile claiming RGB data */
			sprintf(sp, "%s\\%s", exe_dir, v[k].file);
			write_file(sp, d4, own_n[v[k].prof]);
			free(d4);
			if (k == 0)
				CALL(r, pInstallColorProfileW(NULL, wide(sp)));
			else
				CALL(r, pInstallColorProfileA(NULL, sp));
			P("InstallColorProfile%c(%s: %s%s%s) -> %s", k ? 'A' : 'W', v[k].file, own_name[v[k].prof], v[k].cls ? " as " : "",
			  v[k].cls ? sig(v[k].cls) : "", R(r));
			reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
			CALL(r, pUninstallColorProfileA(NULL, v[k].file, TRUE));
			P("  UninstallColorProfileA(delete) -> %s", R(r));
			DeleteFileA(sp);
		}
	}
	CALL(r, pInstallColorProfileW(NULL, wide(src2)));
	P("InstallColorProfileW(<EXE>\\k98icm2.icm) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	/* a file copied into the colour directory without installing it */
	{
		char loose[MAX_PATH];
		sprintf(loose, "%s\\k98icm loose.icm", color_dir);
		write_file(loose, own[2], own_n[2]);
	}
	memset(&e, 0, sizeof(e));
	e.dwSize = sizeof(e);
	e.dwVersion = ENUM_TYPE_VERSION;
	enum_profiles("no fields", &e, "k98icm1.icm");
	e.dwFields = ET_CLASS; e.dwClass = CLASS_MONITOR;
	enum_profiles("class mntr", &e, "k98icm1.icm");
	e.dwClass = CLASS_PRINTER;
	enum_profiles("class prtr", &e, "k98icm2.icm");
	e.dwFields = ET_DATACOLORSPACE; e.dwDataColorSpace = SPACE_GRAY;
	enum_profiles("space GRAY", &e, "k98icm loose.icm");
	e.dwFields = ET_CMMTYPE; e.dwCMMType = 'K98T';
	enum_profiles("cmm K98T", &e, "k98icm1.icm");
	e.dwFields = ET_MODEL | ET_MANUFACTURER; e.dwModel = 5; e.dwManufacturer = 'K98T';
	enum_profiles("manufacturer K98T model 5", &e, "k98icm2.icm");
	e.dwFields = ET_DEVICENAME; e.pDeviceName = "K98ICM no device";
	enum_profiles("device name unknown", &e, NULL);
	e.dwFields = 0; e.dwVersion = 0x200;
	enum_profiles("version 0x200", &e, NULL);
	e.dwVersion = ENUM_TYPE_VERSION; e.dwSize = 8;
	enum_profiles("size 8", &e, NULL);
	{
		DWORD size = 100, n;
		CALL(r, pEnumColorProfilesA(NULL, NULL, NULL, &size, &n));
		P("EnumColorProfilesA(NULL enum) -> %s", R(r));
		e.dwSize = sizeof(e);
		CALL(r, pEnumColorProfilesA(NULL, &e, NULL, NULL, &n));
		P("EnumColorProfilesA(size NULL) -> %s", R(r));
		size = 0; n = 77;
		CALL(r, pEnumColorProfilesA(NULL, &e, NULL, &size, NULL));
		P("EnumColorProfilesA(count NULL) -> %s", R(r));
		CALL(r, pEnumColorProfilesA("\\\\K98ICM", &e, NULL, &size, &n));
		P("EnumColorProfilesA(machine) -> %s", R(r));
	}
	{
		ENUMTYPEW ew;
		DWORD size = 0, n = 77;
		memset(&ew, 0, sizeof(ew));
		ew.dwSize = sizeof(ew); ew.dwVersion = ENUM_TYPE_VERSION;
		CALL(r, pEnumColorProfilesW(NULL, &ew, NULL, &size, &n));
		P("EnumColorProfilesW(NULL buffer) -> %s count %s", R(r), n == 77 ? "unchanged" : "set");
	}
	/* associations: a temporary printer key (98 keeps printers there), the display names */
	sprintf(key, "System\\CurrentControlSet\\Control\\Print\\Printers\\K98ICM printer");
	if (!RegCreateKeyA(HKEY_LOCAL_MACHINE, key, &k))
	{
		HKEY k2;
		RegSetValueExA(k, "Name", 0, REG_SZ, (BYTE*) "K98ICM printer", 15);
		if (!RegCreateKeyA(k, "PrinterDriverData", &k2))
			RegCloseKey(k2);
		RegCloseKey(k);
	}
	CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm2.icm", "K98ICM printer"));
	P("AssociateColorProfileWithDeviceA(k98icm2.icm, K98ICM printer) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	dump_printer();
	e.dwSize = sizeof(e); e.dwVersion = ENUM_TYPE_VERSION;
	e.dwFields = ET_DEVICENAME; e.pDeviceName = "K98ICM printer";
	enum_profiles("device K98ICM printer", &e, "k98icm2.icm");
	e.dwFields = ET_DEVICENAME | ET_DEVICECLASS; e.dwDeviceClass = CLASS_PRINTER;
	enum_profiles("device K98ICM printer class prtr", &e, "k98icm2.icm");
	CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm1.icm", "K98ICM printer"));
	P("AssociateColorProfileWithDeviceA(k98icm1.icm (mntr), K98ICM printer) -> %s", R(r));
	dump_printer();
	CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm3.icm", "K98ICM printer"));
	P("AssociateColorProfileWithDeviceA(k98icm3.icm (scnr), K98ICM printer) -> %s", R(r));
	dump_printer();
	e.dwFields = ET_DEVICENAME; e.pDeviceName = "K98ICM printer";
	enum_profiles("device K98ICM printer (2 associated)", &e, "k98icm3.icm");
	e.dwFields = ET_DEVICENAME | ET_CLASS; e.dwClass = CLASS_SCANNER;
	enum_profiles("device K98ICM printer, class scnr", &e, "k98icm3.icm");
	CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm3.icm", "K98ICM printer"));
	P("AssociateColorProfileWithDeviceA(not installed, K98ICM printer) -> %s", R(r));
	CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm2.icm", "K98ICM no device"));
	P("AssociateColorProfileWithDeviceA(unknown device) -> %s", R(r));
	CALL(r, pAssociateColorProfileWithDeviceA(NULL, NULL, "K98ICM printer"));
	P("AssociateColorProfileWithDeviceA(NULL profile) -> %s", R(r));
	CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm2.icm", NULL));
	P("AssociateColorProfileWithDeviceA(NULL device) -> %s", R(r));
	CALL(r, pAssociateColorProfileWithDeviceA("\\\\K98ICM", "k98icm2.icm", "K98ICM printer"));
	P("AssociateColorProfileWithDeviceA(machine) -> %s", R(r));
	CALL(r, pUninstallColorProfileA(NULL, "k98icm2.icm", FALSE));
	P("UninstallColorProfileA(k98icm2.icm, associated) -> %s", R(r));
	CALL(r, pDisassociateColorProfileFromDeviceA(NULL, "k98icm2.icm", "K98ICM printer"));
	P("DisassociateColorProfileFromDeviceA(k98icm2.icm, K98ICM printer) -> %s", R(r));
	CALL(r, pDisassociateColorProfileFromDeviceA(NULL, "k98icm2.icm", "K98ICM printer"));
	P("DisassociateColorProfileFromDeviceA(again) -> %s", R(r));
	CALL(r, pDisassociateColorProfileFromDeviceA(NULL, "k98icm1.icm", "K98ICM printer"));
	P("DisassociateColorProfileFromDeviceA(k98icm1.icm) -> %s", R(r));
	dump_printer();
	CALL(r, pDisassociateColorProfileFromDeviceA(NULL, "k98icm3.icm", "K98ICM printer"));
	P("DisassociateColorProfileFromDeviceA(k98icm3.icm) -> %s", R(r));
	dump_printer();
	CALL(r, pAssociateColorProfileWithDeviceW(NULL, wide("k98icm2.icm"), wide("K98ICM printer")));
	P("AssociateColorProfileWithDeviceW -> %s", R(r));
	CALL(r, pDisassociateColorProfileFromDeviceW(NULL, wide("k98icm2.icm"), wide("K98ICM printer")));
	P("DisassociateColorProfileFromDeviceW -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\Print\\Printers\\K98ICM printer", 0);
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\Print\\Printers\\K98ICM printer\\PrinterDriverData");
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, key);
	/* the display: names it may have */
	{
		static const char* names[] = { "DISPLAY", "Display", "\\\\.\\DISPLAY1", "Monitor", "Default Monitor" };
		char desc[260], mon[600];
		DWORD msize = sizeof(mon), mcount = 0;
		HKEY mk;
		DWORD dn = sizeof(desc);
		desc[0] = 0;
		if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Services\\Class\\Monitor\\0000", &mk))
		{
			RegQueryValueExA(mk, "DriverDesc", NULL, NULL, (BYTE*) desc, &dn);
			RegCloseKey(mk);
		}
		P("info: monitor 0000 DriverDesc \"%s\"", desc);
		mon[0] = 0;
		if (pEnumerateMonitors)
		{
			CALL(r, pEnumerateMonitors((DWORD) mon, (DWORD) &msize, (DWORD) &mcount));
			P("info: EnumerateMonitors -> %s count %lu first \"%s\"", R(r), mcount, mon);
		}
		/* new (round 7): the monitors Config Manager has devnodes for (present) and every Enum\MONITOR entry */
		{
			HKEY cm, d;
			char sub[64], hw[300];
			DWORD j, hn, ht;
			if (!RegOpenKeyA(HKEY_DYN_DATA, "Config Manager\\Enum", &cm))
			{
				for (j = 0 ; !RegEnumKeyA(cm, j, sub, sizeof(sub)) ; j++)
					if (!RegOpenKeyA(cm, sub, &d))
					{
						hn = sizeof(hw);
						if (!RegQueryValueExA(d, "HardWareKey", NULL, &ht, (BYTE*) hw, &hn) && !_strnicmp(hw, "MONITOR\\", 8))
							P("info: present devnode HardWareKey \"%s\"", hw);
						RegCloseKey(d);
					}
				RegCloseKey(cm);
			}
			if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, "Enum\\MONITOR", &cm))
			{
				for (j = 0 ; !RegEnumKeyA(cm, j, sub, sizeof(sub)) ; j++)
				{
					DWORD q;
					if (RegOpenKeyA(cm, sub, &d))
						continue;
					for (q = 0 ; !RegEnumKeyA(d, q, hw, sizeof(hw)) ; q++)
						P("info: registry Enum\\MONITOR\\%s\\%s", sub, hw);
					RegCloseKey(d);
				}
				RegCloseKey(cm);
			}
		}
		for (i = 0 ; i < 7 ; i++)
		{
			const char* n = i < 5 ? names[i] : i == 5 ? desc : mon;
			if (!*n)
				continue;
			CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm1.icm", n));
			P("AssociateColorProfileWithDeviceA(k98icm1.icm, %s) -> %s", i < 5 ? n : i == 5 ? "<monitor DriverDesc>" :
			  "<first EnumerateMonitors name>", R(r));
			if (r && !flt)
			{
				find_value("System\\CurrentControlSet", "ICMProfile", 0);
				find_value("Enum", "ICMProfile", 0);
				e.dwSize = sizeof(e); e.dwVersion = ENUM_TYPE_VERSION;
				e.dwFields = ET_DEVICENAME; e.pDeviceName = n;
				enum_profiles("  device", &e, "k98icm1.icm");
				CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm2.icm", n));
				P("  AssociateColorProfileWithDeviceA(k98icm2.icm (prtr)) -> %s", R(r));
				CALL(r, pAssociateColorProfileWithDeviceA(NULL, "k98icm3.icm", n));
				P("  AssociateColorProfileWithDeviceA(k98icm3.icm (scnr)) -> %s", R(r));
				find_value("System\\CurrentControlSet", "ICMProfile", 0);
				find_value("Enum", "ICMProfile", 0);
				CALL(r, pDisassociateColorProfileFromDeviceA(NULL, "k98icm2.icm", n));
				P("  DisassociateColorProfileFromDeviceA(k98icm2.icm) -> %s", R(r));
				CALL(r, pDisassociateColorProfileFromDeviceA(NULL, "k98icm3.icm", n));
				P("  DisassociateColorProfileFromDeviceA(k98icm3.icm) -> %s", R(r));
				CALL(r, pDisassociateColorProfileFromDeviceA(NULL, "k98icm1.icm", n));
				P("  DisassociateColorProfileFromDeviceA -> %s", R(r));
				find_value("System\\CurrentControlSet", "ICMProfile", 0);
			}
		}
	}
	CALL(r, pUninstallColorProfileA(NULL, "k98icm1.icm", TRUE));
	P("UninstallColorProfileA(k98icm1.icm, delete) -> %s", R(r));
	P("  file in the colour directory: %s", GetFileAttributesA(dst) != 0xffffffff ? "yes" : "no");
	CALL(r, pUninstallColorProfileA(NULL, "k98icm1.icm", TRUE));
	P("UninstallColorProfileA(again) -> %s", R(r));
	CALL(r, pUninstallColorProfileA(NULL, src2, FALSE));
	P("UninstallColorProfileA(<EXE>\\k98icm2.icm full path, keep) -> %s", R(r));
	sprintf(dst, "%s\\k98icm2.icm", color_dir);
	P("  k98icm2.icm in the colour directory: %s", GetFileAttributesA(dst) != 0xffffffff ? "yes" : "no");
	CALL(r, pUninstallColorProfileW(NULL, wide("k98icm2.icm"), FALSE));
	P("UninstallColorProfileW(k98icm2.icm, keep) -> %s", R(r));
	P("  k98icm2.icm in the colour directory: %s", GetFileAttributesA(dst) != 0xffffffff ? "yes" : "no");
	CALL(r, pUninstallColorProfileA(NULL, "k98icm3.icm", TRUE));
	P("UninstallColorProfileA(k98icm3.icm, delete) -> %s", R(r));
	CALL(r, pUninstallColorProfileA(NULL, "k98icm loose.icm", TRUE));
	P("UninstallColorProfileA(loose file, not installed, delete) -> %s", R(r));
	CALL(r, pUninstallColorProfileA(NULL, NULL, TRUE));
	P("UninstallColorProfileA(NULL) -> %s", R(r));
	CALL(r, pUninstallColorProfileA("\\\\K98ICM", "k98icm2.icm", TRUE));
	P("UninstallColorProfileA(machine) -> %s", R(r));
	reg_find(HKEY_LOCAL_MACHINE, ICMKEY, 0);
	P("install registry checked");
	/* clean up whatever is left */
	DeleteFileA(dst);
	sprintf(dst, "%s\\k98icm1.icm", color_dir);
	DeleteFileA(dst);
	sprintf(dst, "%s\\k98icm loose.icm", color_dir);
	DeleteFileA(dst);
	sprintf(dst, "%s\\k98icm3.icm", color_dir);
	DeleteFileA(dst);
	DeleteFileA(src);
	DeleteFileA(src2);
	(void) name;
}

static void t_named(void)
{
	COLOR_NAME names[2];
	DWORD idx[2] = { 1, 2 };
	NAMED_PROFILE_INFO ni;
	BOOL r;
	P("[named]");
	strcpy(names[0], "red");
	strcpy(names[1], "green");
	CALL(r, pConvertColorNameToIndex(hs_srgb, names, idx, 2));
	P("ConvertColorNameToIndex(sRGB) -> %s", R(r));
	CALL(r, pConvertIndexToColorName(hs_srgb, idx, names, 2));
	P("ConvertIndexToColorName(sRGB) -> %s", R(r));
	CALL(r, pGetNamedProfileInfo(hs_srgb, &ni));
	P("GetNamedProfileInfo(sRGB) -> %s", R(r));
	CALL(r, pGetNamedProfileInfo(hs_srgb, NULL));
	P("GetNamedProfileInfo(sRGB, NULL) -> %s", R(r));
	CALL(r, pGetNamedProfileInfo(NULL, &ni));
	P("GetNamedProfileInfo(NULL) -> %s", R(r));
	CALL(r, pConvertColorNameToIndex(NULL, names, idx, 2));
	P("ConvertColorNameToIndex(NULL) -> %s", R(r));
}

static void t_ps2(void)
{
	static const struct { const char* name; HPROFILE* h; } ps[] = {
		{ "sRGB", &hs_srgb }, { "MNB22G18", &hs_mnb }, { "own gray", &hs_own[2] }, { "own CMYK", &hs_own[4] } };
	DWORD i, j, size;
	BOOL r, bin;
	BYTE* b;
	P("[ps2]");
	for (i = 0 ; i < 4 ; i++)
	{
		HPROFILE h = *ps[i].h;
		for (j = 0 ; j < 4 ; j++)
		{
			size = 0;
			CALL(r, pGetPS2ColorRenderingIntent(h, j, NULL, &size));
			P("%s GetPS2ColorRenderingIntent(%lu, NULL) -> %s size %lu", ps[i].name, j, R(r), size);
			if (size && size < 100000)
			{
				b = (BYTE*) calloc(1, size + 1);
				CALL(r, pGetPS2ColorRenderingIntent(h, j, b, &size));
				P("%s GetPS2ColorRenderingIntent(%lu) -> %s size %lu \"%s\"", ps[i].name, j, R(r), size, b);
				free(b);
			}
		}
		for (j = 0 ; j < 4 ; j += 3)
		{
			size = 0; bin = 77;
			CALL(r, pGetPS2ColorRenderingDictionary(h, j, NULL, &size, &bin));
			P("%s GetPS2ColorRenderingDictionary(%lu, NULL) -> %s size %lu binary %d", ps[i].name, j, R(r), size, bin);
			if (size && size < 2000000)
			{
				b = (BYTE*) calloc(1, size + 1);
				bin = FALSE;
				CALL(r, pGetPS2ColorRenderingDictionary(h, j, b, &size, &bin));
				P("%s GetPS2ColorRenderingDictionary(%lu, ASCII) -> %s size %lu crc %08lx head %.60s", ps[i].name, j,
				  R(r), size, crc32(b, size), b);
				free(b);
			}
		}
		for (j = 1 ; j <= 8 ; j++)
		{
			size = 0; bin = 77;
			CALL(r, pGetPS2ColorSpaceArray(h, 0, j, NULL, &size, &bin));
			P("%s GetPS2ColorSpaceArray(CSA %lu, NULL) -> %s size %lu binary %d", ps[i].name, j, R(r), size, bin);
			if (r && size && size < 2000000)
			{
				b = (BYTE*) calloc(1, size + 1);
				bin = FALSE;
				CALL(r, pGetPS2ColorSpaceArray(h, 0, j, b, &size, &bin));
				P("%s GetPS2ColorSpaceArray(CSA %lu, ASCII) -> %s size %lu crc %08lx head %.60s", ps[i].name, j, R(r),
				  size, crc32(b, size), b);
				free(b);
			}
		}
	}
	size = 0;
	CALL(r, pGetPS2ColorRenderingIntent(NULL, 0, NULL, &size));
	P("GetPS2ColorRenderingIntent(NULL) -> %s", R(r));
	CALL(r, pGetPS2ColorRenderingIntent(hs_srgb, 0, NULL, NULL));
	P("GetPS2ColorRenderingIntent(size NULL) -> %s", R(r));
	CALL(r, pGetPS2ColorRenderingIntent(hs_srgb, 9, NULL, &size));
	P("GetPS2ColorRenderingIntent(intent 9) -> %s size %lu", R(r), size);
}

static void t_misc(void)
{
	DWORD r, a[8];
	char buf[600];
	P("[misc]");
	memset(a, 0, sizeof(a));
	if (!pEnumerateMonitors)
		return;
	CALL(r, pEnumerateMonitors(0, 0, 0));
	P("EnumerateMonitors(0, 0, 0) -> %s", R(r));
	memset(buf, 0, sizeof(buf));
	a[0] = sizeof(buf);
	CALL(r, pEnumerateMonitors((DWORD) buf, (DWORD) &a[0], (DWORD) &a[1]));
	P("EnumerateMonitors(buffer, &size, &count) -> %s size %lu count %lu data %s", R(r), a[0], a[1], hex(buf, 32));
	if (r && a[0] <= sizeof(buf))         /* round 10: the whole list (98 SE and 95 differ in size) */
	{
		DWORD i;
		char t[700];
		for (i = 0 ; i < a[0] && i < sizeof(t) - 1 ; i++)
			t[i] = buf[i] ? buf[i] : '|';
		t[i] = 0;
		P("  EnumerateMonitors list: %s", t);
	}
	CALL(r, pInternalGetDeviceConfig(0, 0, 0, 0, 0));
	P("InternalGetDeviceConfig(0, 0, 0, 0, 0) -> %s", R(r));
	CALL(r, pInternalSetDeviceConfig(0, 0, 0, 0, 0));
	P("InternalSetDeviceConfig(0, 0, 0, 0, 0) -> %s", R(r));
	CALL(r, pGenerateCopyFilePaths(0, 0, 0, 0, 0, 0, 0, 0, 0));
	P("GenerateCopyFilePaths(zeros) -> %s", R(r));
	CALL(r, pSpoolerCopyFileEvent(0, 0, 0));
	P("SpoolerCopyFileEvent(0, 0, 0) -> %s", R(r));
	CALL(r, pSpoolerCopyFileEvent((DWORD) L"K98ICM printer", (DWORD) L"COLOR", 1));
	P("SpoolerCopyFileEvent(K98ICM printer, COLOR, 1) -> %s", R(r));
}

/******************************** main ********************************/

static void find_profile(const char* name, char* path, BYTE** d, DWORD* n)
{
	sprintf(path, "%s\\%s", color_dir, name);
	*d = read_file(path, n);
	if (*d)
	{
		P("info: %s from the colour directory", name);
		return;
	}
	sprintf(path, "%s\\%s", exe_dir, name);
	*d = read_file(path, n);
	P("info: %s %s", name, *d ? "from beside the EXE" : "not found");
}

/* [edit2] (round 11, after every older line): single-step edits on a memory copy of the own RGB profile, the tag
 * table and size field after each - the in-place layout rules of 98 SE (new tags, resizes, removals with unaligned
 * sizes, shared tags resized and written, references, the offset of a tag's end) */
static void e2_table(HPROFILE h)
{
	DWORD size = 0, i, n;
	BYTE* b;
	BOOL r;
	CALL(r, pGetColorProfileFromHandle(h, NULL, &size));
	if (!size || size > 100000)
	{
		P("    size %lu", size);
		return;
	}
	b = (BYTE*) calloc(1, size);
	CALL(r, pGetColorProfileFromHandle(h, b, &size));
	n = size >= 132 ? (DWORD) (b[128] << 24 | b[129] << 16 | b[130] << 8 | b[131]) : 0;
	P("    size %lu count %lu", size, n);
	for (i = 0 ; i < n && 144 + 12 * i <= size && i < 40 ; i++)
	{
		const BYTE* t = b + 132 + 12 * i;
		DWORD off = t[4] << 24 | t[5] << 16 | t[6] << 8 | t[7], len = t[8] << 24 | t[9] << 16 | t[10] << 8 | t[11];
		P("    %s %lu %lu %s", sig(t[0] << 24 | t[1] << 16 | t[2] << 8 | t[3]), off, len,
		  off < size && len <= size - off ? hex(b + off, len < 16 ? len : 16) : "(past the end)");
	}
	free(b);
}

static void t_edit2(void)
{
	static const struct { char op; DWORD tag, a, b; } steps[] = {
		/* op: S SetColorProfileElementSize(tag, a), E SetColorProfileElement(tag, offset a, b bytes),
		 * R SetColorProfileElementReference(tag, a), G GetColorProfileElement(tag, offset a, b bytes), O open */
		{ 'O' }, { 'E', 'rTRC', 0, 4 }, { 'E', 'rTRC', 2, 4 }, { 'E', 'bTRC', 0, 14 }, { 'S', 'CRTr', 0 },
		{ 'E', 'rTRC', 0, 4 },
		{ 'O' }, { 'E', 'gTRC', 20, 4 }, { 'E', 'gTRC', 14, 4 }, { 'E', 'gTRC', 10, 8 }, { 'G', 'gTRC', 14, 4 },
		{ 'O' }, { 'S', 'CRTg', 4 }, { 'E', 'gTRC', 0, 4 },
		{ 'O' }, { 'R', 'K98A', 'cprt' }, { 'S', 'K98A', 40 },
		{ 'O' }, { 'R', 'K98A', 'cprt' }, { 'S', 'K98A', 16 }, { 'G', 'K98A', 0, 4 }, { 'S', 'K98A', 24 },
		{ 'S', 'K98B', 4 }, { 'S', 'K98A', 0 },
		{ 'O' }, { 'R', 'K98A', 'cprt' }, { 'S', 'cprt', 40 },
		{ 'O' }, { 'S', 'gTRC', 20 }, { 'S', 'rTRC', 8 },
		{ 'O' }, { 'S', 'K98C', 24 }, { 'S', 'K98D', 5 }, { 'S', 'desc', 200 }, { 'S', 'wtpt', 8 }, { 'S', 'K98C', 0 },
		{ 'S', 'K98C', 30 },
		{ 'O' }, { 'S', 'rTRC', 0 }, { 'S', 'wtpt', 0 }, { 'S', 'desc', 0 }, { 'S', 'cprt', 0 },
		{ 'O' }, { 'S', 'desc', 101 }, { 'S', 'cprt', 33 }, { 'S', 'bXYZ', 21 }, { 'S', 'rXYZ', 0 },
		{ 'O' }, { 'S', 'K98Z', 5 }, { 'S', 'K98Z', 7 }, { 'S', 'K98Z', 9 }, { 'S', 'K98Z', 2 }, { 'S', 'K98Y', 3 },
		{ 'S', 'K98Y', 0 }, { 'S', 'K98Z', 0 },
		{ 'O' }, { 'S', 'K98Z', 5 }, { 'S', 'rTRC', 0 }, { 'E', 'gTRC', 0, 4 }, { 'R', 'K98Q', 'K98Z' },
		{ 'S', 'K98Q', 0 }, { 'S', 'K98Z', 0 },
	};
	HPROFILE h = NULL;
	BYTE data[64], *copy = NULL;
	DWORD i, size;
	BOOL r, ref;
	P("[edit2]");
	memcpy(data, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz", 62);
	for (i = 0 ; i < sizeof(steps) / sizeof(steps[0]) ; i++)
	{
		switch (steps[i].op)
		{
		case 'O':
			close_prof(h);
			free(copy);
			copy = (BYTE*) malloc(own_n[0]);
			memcpy(copy, own[0], own_n[0]);
			h = open_mem(copy, own_n[0], PROFILE_READWRITE);
			P("open read/write memory (own RGB 2.2) -> %s", RH(h));
			break;
		case 'S':
			CALL(r, pSetColorProfileElementSize(h, steps[i].tag, steps[i].a));
			P("  SetColorProfileElementSize(%s, %lu) -> %s", sig(steps[i].tag), steps[i].a, R(r));
			break;
		case 'E':
			size = steps[i].b;
			CALL(r, pSetColorProfileElement(h, steps[i].tag, steps[i].a, &size, data));
			P("  SetColorProfileElement(%s, offset %lu, %lu bytes) -> %s size %lu", sig(steps[i].tag), steps[i].a,
			  steps[i].b, R(r), size);
			break;
		case 'R':
			CALL(r, pSetColorProfileElementReference(h, steps[i].tag, steps[i].a));
			P("  SetColorProfileElementReference(%s -> %s) -> %s", sig(steps[i].tag), sig(steps[i].a), R(r));
			break;
		case 'G':
			size = steps[i].b;
			ref = 77;
			memset(data + 32, 0xcc, 32);
			CALL(r, pGetColorProfileElement(h, steps[i].tag, steps[i].a, &size, data + 32, &ref));
			P("  GetColorProfileElement(%s, offset %lu, %lu bytes) -> %s size %lu ref %d data %s", sig(steps[i].tag),
			  steps[i].a, steps[i].b, R(r), size, ref, hex(data + 32, steps[i].b));
			continue;
		}
		if (h)
			e2_table(h);
	}
	close_prof(h);
	free(copy);
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	OSVERSIONINFOA v;
	DWORD i, missing = 0;
	GetModuleFileNameA(NULL, log, sizeof(log));
	s = strrchr(log, '\\');
	*s = 0;
	strcpy(exe_dir, log);
	strcpy(s, "\\k98icm.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	SetUnhandledExceptionFilter(filter);
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
	v.dwOSVersionInfoSize = sizeof(v);
	GetVersionExA(&v);
	P("k98icm: Windows %lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber & 0xffff);
	GetSystemDirectoryA(sys_dir, sizeof(sys_dir));
	ms = LoadLibraryA("MSCMS.DLL");
	P("LoadLibraryA(MSCMS.DLL) -> %s (%lu)", ms ? "loaded" : "NULL", ms ? 0 : GetLastError());
	if (!ms)
	{
		fclose(g);
		return 0;
	}
	{
		char path[MAX_PATH], vb[4096];
		DWORD hh, vn;
		VS_FIXEDFILEINFO* fi;
		UINT fl;
		GetModuleFileNameA(ms, path, sizeof(path));
		vn = GetFileVersionInfoSizeA(path, &hh);
		if (vn && vn <= sizeof(vb) && GetFileVersionInfoA(path, 0, sizeof(vb), vb) && VerQueryValueA(vb, "\\", (void**) &fi, &fl))
			P("info: %s version %u.%02u.%u.%u", rel(path), HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
			  HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
		else
			P("info: %s", rel(path));
	}
	for (i = 0 ; i < sizeof(fns) / sizeof(fns[0]) ; i++)
		if (!(*fns[i].p = (void*) GetProcAddress(ms, fns[i].name)))
		{
			P("missing %s", fns[i].name);
			missing++;
		}
	P("exports: %lu of %lu", (DWORD) (sizeof(fns) / sizeof(fns[0])) - missing, (DWORD) (sizeof(fns) / sizeof(fns[0])));
	if (missing > 2)                      /* Windows Vista and later lack the 98-only ones */
	{
		fclose(g);
		return 0;
	}
	own_n[0] = make_matrix(&own[0], 0);
	own_n[1] = make_matrix(&own[1], 1);
	own_n[2] = make_gray(&own[2]);
	own_n[3] = make_lutrgb(&own[3]);
	own_n[4] = make_cmyk(&own[4]);
	t_dir();
	if (!*color_dir)
		sprintf(color_dir, "%s\\COLOR", sys_dir);
	find_profile("sRGB Color Space Profile.icm", srgb_path, &srgb_d, &srgb_n);
	find_profile("MNB22G18.ICM", mnb_path, &mnb_d, &mnb_n);
	if (argc > 1 && !strcmp(argv[1], "dump"))
	{
		/* writes the probe's own test profiles beside the EXE (for checking them with other tools) */
		for (i = 0 ; i < 5 ; i++)
		{
			char p[MAX_PATH];
			sprintf(p, "%s\\k98own%lu.icm", exe_dir, i);
			write_file(p, own[i], own_n[i]);
		}
	}
	if (argc < 2 || strcmp(argv[1], "xform"))     /* "k98icm xform": the transforms only */
	{
		t_std();
		t_open();
		t_prof();
		t_edit();
		t_lcs();
	}
	hs_srgb = open_file(srgb_path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	hs_mnb = open_file(mnb_path, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING);
	for (i = 0 ; i < 5 ; i++)
		hs_own[i] = open_mem(own[i], own_n[i], PROFILE_READ);
	P("test profiles open: sRGB %d MNB22G18 %d own %d%d%d%d%d", !!hs_srgb, !!hs_mnb, !!hs_own[0], !!hs_own[1],
	  !!hs_own[2], !!hs_own[3], !!hs_own[4]);
	t_xform();
	if (argc < 2 || strcmp(argv[1], "xform"))
	{
		t_link();
		t_named();
		t_ps2();
		t_cmm();
		t_inst();
		t_misc();
		t_edit2();
	}
	close_prof(hs_srgb);
	close_prof(hs_mnb);
	for (i = 0 ; i < 5 ; i++)
		close_prof(hs_own[i]);
	P("k98icm: done");
	fclose(g);
	return 0;
}
