/*
 *  KernelEx - win95 port: CP_UTF8/CP_UTF7 conversions as Windows 98 SE does them (see k95utf.c). Plain C.
 */
#ifndef K95UTF_H
#define K95UTF_H

#define K95UTF_CP_UTF7 65000
#define K95UTF_CP_UTF8 65001

#ifdef __cplusplus
extern "C" {
#endif
int k95utf_supported(unsigned cp);
/* return value as MultiByteToWideChar/WideCharToMultiByte; *err = the error to set (0: leave the last error) */
int k95utf_m2w(unsigned cp, unsigned flags, const char* src, int srclen, unsigned short* dst, int dstlen,
		unsigned* err);
int k95utf_w2m(unsigned cp, unsigned flags, const unsigned short* src, int srclen, char* dst, int dstlen,
		int has_defchar, int has_useddef, unsigned* err);
void k95utf_cpinfo(unsigned cp, unsigned* maxcharsize, unsigned char defchar[2], unsigned char leadbyte[12]);
#ifdef __cplusplus
}
#endif
#endif
