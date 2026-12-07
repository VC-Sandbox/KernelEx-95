/*
 *  k98utfz.h - deterministic case generator for k98utfz (GPL v2): random inputs for MultiByteToWideChar and
 *  WideCharToMultiByte with CP_UTF8/CP_UTF7, shared by the Windows test program and the build-machine check
 *  (tools/utfcheck.c), so both see the same cases.
 */
#ifndef K98UTFZ_H
#define K98UTFZ_H

typedef struct {
	unsigned cp;            /* 65001 or 65000 */
	unsigned flags;
	int inlen;              /* -1: NUL-terminated */
	int outlen;             /* cch / cb; 0 = size query */
	int defs;               /* W2M: bit 0 lpDefaultChar, bit 1 lpUsedDefaultChar */
	int n;                  /* input units (without the terminating NUL) */
	unsigned char mb[24];   /* M2W input (n bytes + NUL) */
	unsigned short wc[24];  /* W2M input (n units + NUL) */
} utfz_case;

static unsigned utfz_seed;
static unsigned utfz_rand(void)
{
	utfz_seed ^= utfz_seed << 13; utfz_seed ^= utfz_seed >> 17; utfz_seed ^= utfz_seed << 5;
	return utfz_seed;
}
#define UTFZ_R(n) (utfz_rand() % (n))

static unsigned char utfz_byte8(void)
{
	unsigned r = UTFZ_R(100);
	if (r < 20) return (unsigned char) (0x20 + UTFZ_R(0x5f));
	if (r < 48) return (unsigned char) (0x80 + UTFZ_R(0x40));
	if (r < 62) return (unsigned char) (0xc0 + UTFZ_R(0x20));
	if (r < 76) return (unsigned char) (0xe0 + UTFZ_R(0x10));
	if (r < 86) return (unsigned char) (0xf0 + UTFZ_R(0x08));
	if (r < 93) return (unsigned char) (0xf8 + UTFZ_R(0x08));
	if (r < 97) return (unsigned char) (1 + UTFZ_R(0x1f));
	return 0;
}

static unsigned char utfz_byte7(void)
{
	static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	unsigned r = UTFZ_R(100);
	if (r < 15) return '+';
	if (r < 25) return '-';
	if (r < 65) return (unsigned char) b64[UTFZ_R(64)];
	if (r < 80) return (unsigned char) (0x20 + UTFZ_R(0x5f));
	if (r < 88) return (unsigned char) (0x80 + UTFZ_R(0x80));
	if (r < 95) return (unsigned char) (1 + UTFZ_R(0x1f));
	return 0;
}

static unsigned short utfz_wide(void)
{
	unsigned r = UTFZ_R(100);
	if (r < 30) return (unsigned short) (0x20 + UTFZ_R(0x5f));
	if (r < 40) return (unsigned short) (0x80 + UTFZ_R(0x780));
	if (r < 55) return (unsigned short) (0x800 + UTFZ_R(0xd000));
	if (r < 67) return (unsigned short) (0xd800 + UTFZ_R(0x400));
	if (r < 79) return (unsigned short) (0xdc00 + UTFZ_R(0x400));
	if (r < 87) return (unsigned short) (0xe000 + UTFZ_R(0x2000));
	if (r < 91) return (unsigned short) (0xfffe + UTFZ_R(2));
	if (r < 96) return (unsigned short) (1 + UTFZ_R(0x1f));
	return 0;
}

/* case i of kind m (0: M2W, 1: W2M) for code page cp; the sequence must be generated in order from utfz_seed = 1 */
static void utfz_make(utfz_case* c, int m, unsigned cp)
{
	unsigned r; int i;
	c->cp = cp;
	c->n = (int) UTFZ_R(13);
	c->defs = 0;
	for (i = 0; i < c->n; i++) {
		if (m == 0) c->mb[i] = cp == 65001 ? utfz_byte8() : utfz_byte7();
		else c->wc[i] = utfz_wide();
	}
	c->mb[c->n] = 0; c->wc[c->n] = 0;
	r = UTFZ_R(100);
	c->inlen = r < 50 ? -1 : (int) UTFZ_R(c->n + 1);
	r = UTFZ_R(100);
	c->outlen = r < 60 ? (m == 0 ? 64 : 96) : r < 75 ? 0 : 1 + (int) UTFZ_R(m == 0 ? 8 : 12);
	r = UTFZ_R(100);
	c->flags = r < 85 ? 0 : r < 95 ? (m == 0 ? 8 : 0x80) : (unsigned[]) { 1, 2, 4, 0x200, 0x40, 0x400 }[UTFZ_R(6)];
	if (m == 1) { r = UTFZ_R(100); c->defs = r < 92 ? 0 : 1 + (int) UTFZ_R(3); }
}

#define UTFZ_COUNT 5000   /* per kind and code page */
#endif
