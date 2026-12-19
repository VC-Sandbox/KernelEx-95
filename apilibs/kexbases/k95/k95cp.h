/*
 *  KernelEx - win95 port: Windows 98 SE's single-byte code pages for KernelEx programs (k95cp.c). Plain C.
 */
#ifndef K95CP_H
#define K95CP_H

#define K95CP_MAX 20   /* entries of k95cptab.h */

#ifdef __cplusplus
extern "C" {
#endif
/* the table index of a code page (CP_ACP/CP_OEMCP/CP_THREAD_ACP resolved), or -1 when KernelEx has no table */
int k95cp_find(unsigned cp);
/* 1 when the code page number (resolved) is one of KernelEx's */
int k95cp_known(unsigned cp);
/* list of KernelEx's code pages (for EnumSystemCodePages) */
int k95cp_count(void);
unsigned k95cp_id(int i);
/* the conversions; return value and last error as MultiByteToWideChar/WideCharToMultiByte (0 / *err) */
int k95cp_m2w(int idx, unsigned cp, unsigned flags, const char* src, int srclen, unsigned short* dst, int dstlen,
		unsigned* err);
int k95cp_w2m(int idx, unsigned cp, unsigned flags, const unsigned short* src, int srclen, char* dst, int dstlen,
		const char* defchar, int* useddef, unsigned* err);
#ifdef __cplusplus
}
#endif
#endif
