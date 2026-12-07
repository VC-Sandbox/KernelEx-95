/*
 *  KernelEx
 *
 *  win95 port: CP_UTF8 (65001) and CP_UTF7 (65000) for MultiByteToWideChar/WideCharToMultiByte, IsValidCodePage and
 *  GetCPInfo. Windows 98 added both code pages to KERNEL32; Windows 95 rejects them (error 87), so programs that
 *  read UTF-8 (installers' configuration, for one: 7-Zip SFX of Opera 11 and Firefox 8) failed on 95. This is
 *  KernelEx's own code, written from Windows 98 SE's measured behaviour (verify/k98utf.c, verify/k98utfz.c:
 *  20000 random cases; tools/utfcheck.c compares this file against the 98 log on the build machine), including
 *  98's quirks: no 4-byte forms (16-bit accumulator), invalid bytes skipped, surrogates encoded one by one,
 *  UTF-7 direct bytes sign-extended. Plain C, no Windows headers: also compiled into tools/utfcheck.c.
 *
 *  This file is part of KernelEx source code. KernelEx is free software; you can redistribute it and/or modify it
 *  under the terms of the GNU General Public License as published by the Free Software Foundation; version 2 of
 *  the License.
 */

#include "k95utf.h"

/* ------------------------------------------------------------------ UTF-8 */

/* 98's decoder (measured, 5000 random cases equal): it builds each character in the caller's output slot -
 * a lead byte stores its bits below the leading ones, each trail byte shifts the slot left by 6 (16 bits wide, so
 * 4-byte forms lose their top bits) and adds its 6 bits, reading whatever the slot held; an ASCII byte is stored
 * and counted but does not cancel a pending sequence; a lead byte inside a sequence ends it (the partial
 * character counts) and is itself skipped; a trail byte outside a sequence is skipped. The buffer is checked
 * for room at every trail byte and when a lead byte ends a sequence. Size queries (dn 0) keep the character
 * in a local. */
static int utf8_m2w(const unsigned char* s, int n, unsigned short* d, int dn)
{
	int i, o = 0, trail = 0;
	unsigned short wch = 0;
	for (i = 0; i < n; i++) {
		unsigned b = s[i];
		if (b < 0x80) {
			if (dn) { if (o >= dn) return -1; d[o] = (unsigned short) b; }
			o++;
		} else if (!(b & 0x40)) {
			if (dn && o >= dn) return -1;
			if (!trail) continue;
			if (dn) d[o] = (unsigned short) (d[o] << 6 | (b & 0x3f));
			else wch = (unsigned short) (wch << 6 | (b & 0x3f));
			if (--trail == 0) o++;
		} else if (trail) {
			if (dn && o >= dn) return -1;
			trail = 0;
			o++;
		} else {
			unsigned char t = (unsigned char) b;
			int ones = 0;
			while (t & 0x80) { t = (unsigned char) (t << 1); ones++; }
			trail = ones - 1;
			wch = (unsigned short) (t >> ones);
			if (dn) { if (o >= dn) return -1; d[o] = wch; }
		}
	}
	return o;
}

static int utf8_w2m(const unsigned short* s, int n, unsigned char* d, int dn)
{
	int i, o = 0;
	for (i = 0; i < n; i++) {
		unsigned c = s[i];
		int k = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
		if (dn) {
			if (o + k > dn) return -1;
			if (k == 1) d[o] = (unsigned char) c;
			else if (k == 2) { d[o] = (unsigned char) (0xc0 | c >> 6); d[o + 1] = (unsigned char) (0x80 | (c & 0x3f)); }
			else {
				d[o] = (unsigned char) (0xe0 | c >> 12); d[o + 1] = (unsigned char) (0x80 | ((c >> 6) & 0x3f));
				d[o + 2] = (unsigned char) (0x80 | (c & 0x3f));
			}
		}
		o += k;
	}
	return o;
}

/* ------------------------------------------------------------------ UTF-7 */

static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64val(unsigned b)
{
	if (b >= 'A' && b <= 'Z') return (int) (b - 'A');
	if (b >= 'a' && b <= 'z') return (int) (b - 'a' + 26);
	if (b >= '0' && b <= '9') return (int) (b - '0' + 52);
	if (b == '+') return 62;
	if (b == '/') return 63;
	return -1;
}

/* bytes 80-FF inside a base64 run: 98 takes them as digits too - value 0, except 80, EC, F0, F4, F8 and FC, which
 * are 1 (measured for all 128 bytes, verify/k98utf.c "U7HI"; 98 reads its digit table with a sign-extended index) */
static int u7hi(unsigned b)
{
	return b == 0x80 || b == 0xec || b == 0xf0 || b == 0xf4 || b == 0xf8 || b == 0xfc;
}

static int utf7_m2w(const unsigned char* s, int n, unsigned short* d, int dn)
{
	int i, o = 0, inb = 0, bits = 0, first = 0;
	unsigned acc = 0;
#define PUT(c) do { if (dn) { if (o >= dn) return -1; d[o] = (unsigned short) (c); } o++; } while (0)
	for (i = 0; i < n; i++) {
		unsigned b = s[i];
		if (inb) {
			int v = b < 0x80 ? b64val(b) : u7hi(b);
			if (dn && o >= dn) return -1;   /* room checked at every digit (measured) */
			if (v >= 0) {
				first = 0;
				acc = (acc << 6) | (unsigned) v; bits += 6;
				if (bits >= 16) { bits -= 16; PUT((acc >> bits) & 0xffff); }
				continue;
			}
			inb = 0;
			if (b == '-') { if (first) PUT('+'); continue; }
		}
		if (b == '+') { if (dn && o >= dn) return -1; inb = 1; first = 1; bits = 0; acc = 0; continue; }
		PUT((unsigned short) (short) (signed char) b);
	}
#undef PUT
	return o;
}

static int utf7_direct(unsigned c)
{
	if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return 1;
	switch (c) {
	case '\'': case '(': case ')': case ',': case '-': case '.': case '/': case ':': case '?':
	case ' ': case '\t': case '\r': case '\n': case 0:   /* RFC 2152 set D only - 98 encodes set O (measured) */
		return 1;
	}
	return 0;
}

/* 98's encoder (measured): RFC 2152 set D, space, tab, CR, LF and NUL are written directly, '+' as "+-" (it closes a
 * base64 run first), everything else in base64; a run is always closed with '-', and room for the last digit and
 * the '-' is checked at once, before either is written */
static int utf7_w2m(const unsigned short* s, int n, unsigned char* d, int dn)
{
	int i, o = 0, inb = 0, bits = 0;
	unsigned acc = 0;
#define PUT(c) do { if (dn) { if (o >= dn) return -1; d[o] = (unsigned char) (c); } o++; } while (0)
#define CLOSE() do { if (inb) { \
		if (dn && o + (bits ? 2 : 1) > dn) return -1; \
		if (bits) PUT(b64[(acc << (6 - bits)) & 0x3f]); \
		PUT('-'); inb = 0; bits = 0; } } while (0)
	for (i = 0; i < n; i++) {
		unsigned c = s[i];
		if (c < 0x80 && (c == '+' || utf7_direct(c))) {
			CLOSE();
			PUT(c);
			if (c == '+') PUT('-');
			continue;
		}
		if (!inb) { PUT('+'); inb = 1; bits = 0; acc = 0; }
		acc = (acc << 16) | c; bits += 16;
		while (bits >= 6) { bits -= 6; PUT(b64[(acc >> bits) & 0x3f]); }
	}
	/* end of the input inside a run with no bits left: 98 counts the closing '-' even when the buffer is full,
	 * without writing it and without an error (measured; with bits left it fails with 122 as above) */
	if (inb && !bits && dn && o >= dn) return o + 1;
	CLOSE();
#undef CLOSE
#undef PUT
	return o;
}

/* ------------------------------------------------------------------ entry points */

int k95utf_supported(unsigned cp)
{
	return cp == K95UTF_CP_UTF8 || cp == K95UTF_CP_UTF7;
}

int k95utf_m2w(unsigned cp, unsigned flags, const char* src, int srclen, unsigned short* dst, int dstlen,
		unsigned* err)
{
	int r;
	*err = 0;
	if (!src || srclen == 0 || dstlen < 0 || (dstlen && !dst)) { *err = 87; return 0; }
	if (flags) { *err = 1004; return 0; }
	if (srclen < 0) { srclen = 0; while (src[srclen]) srclen++; srclen++; }
	r = cp == K95UTF_CP_UTF8 ? utf8_m2w((const unsigned char*) src, srclen, dst, dstlen)
			: utf7_m2w((const unsigned char*) src, srclen, dst, dstlen);
	if (r < 0) { *err = 122; return 0; }
	return r;
}

int k95utf_w2m(unsigned cp, unsigned flags, const unsigned short* src, int srclen, char* dst, int dstlen,
		int has_defchar, int has_useddef, unsigned* err)
{
	int r;
	*err = 0;
	if (!src || srclen == 0 || dstlen < 0 || (dstlen && !dst)) { *err = 87; return 0; }
	if (has_defchar || has_useddef) { *err = 87; return 0; }   /* before the flags (measured) */
	if (flags) { *err = 1004; return 0; }
	if (srclen < 0) { srclen = 0; while (src[srclen]) srclen++; srclen++; }
	r = cp == K95UTF_CP_UTF8 ? utf8_w2m(src, srclen, (unsigned char*) dst, dstlen)
			: utf7_w2m(src, srclen, (unsigned char*) dst, dstlen);
	if (r < 0) { *err = 122; return 0; }
	return r;
}

void k95utf_cpinfo(unsigned cp, unsigned* maxcharsize, unsigned char defchar[2], unsigned char leadbyte[12])
{
	int i;
	*maxcharsize = cp == K95UTF_CP_UTF8 ? 3 : 5;
	defchar[0] = '?'; defchar[1] = 0;
	for (i = 0; i < 12; i++) leadbyte[i] = 0;
}
