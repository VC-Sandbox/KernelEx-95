/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Compressors and decompressors of the cabinet formats (CAB) used by CABINET.DLL for Windows 95: MSZIP (deflate),
 *  LZX and Quantum. Plain C without Windows calls, so they are also built and checked on the build machine
 *  (tools/cabtest.c).
 */
#ifndef __K95CAB_H
#define __K95CAB_H

#include <stddef.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

/* MSZIP: each data block is "CK" + a deflate stream that may refer to the 32 KB before it (the previous block) */
typedef struct
{
	u8 window[32768 * 2];       /* history of the folder: the previous block, then the current one */
	unsigned hist;              /* bytes of history before the current block (0 or 32768) */
} mszip_state;

void mszip_reset(mszip_state* s);
/* in: the block's bytes (after nothing - "CK" included), out: its uncompressed bytes (outlen of them); 0 on success */
int mszip_block(mszip_state* s, const u8* in, unsigned inlen, u8* out, unsigned outlen);

/* MSZIP compression of one block (up to 32 KB) on its own: "CK" + deflate; returns the size written to out
   (at most n + 12 bytes) */
unsigned mszip_compress(const u8* in, unsigned n, u8* out, void* work);
#define MSZIP_WORK_SIZE ((32768 + 65536) * 2)

/* LZX: a folder is one LZX stream cut into data blocks of 32 KB output each */
typedef struct lzx_state lzx_state;

lzx_state* lzx_create(int window_bits, void* (*alloc)(unsigned long), void (*release)(void*));
void lzx_destroy(lzx_state* s);
void lzx_reset(lzx_state* s);
/* one data block: its compressed bytes in, outlen uncompressed bytes out; 0 on success */
int lzx_block(lzx_state* s, const u8* in, unsigned inlen, u8* out, unsigned outlen);

/* Quantum: a folder is one Quantum stream cut into data blocks of 32 KB output each; each block starts the
   arithmetic coder again, the models and the window go on through the folder (quantum.c) */
typedef struct { u16 sym, cumfreq; } qtm_modelsym;
typedef struct { int shiftsleft, entries; qtm_modelsym* syms; } qtm_model;
typedef struct
{
	/* 0..3 literals (64 each), 4 matches of 3 bytes, 5 of 4 bytes, 6 longer ones (offset), 7 their length,
	   8 the selector (literal 0..3 or match 4..6) */
	qtm_model m[9];
	qtm_modelsym s0[65], s1[65], s2[65], s3[65], s4[25], s5[37], s6[43], s6len[28], s7[8];
} qtm_models;
extern const u32 qtm_position_base[42];
extern const u8 qtm_extra_bits[42];
extern const u8 qtm_length_base[27];
extern const u8 qtm_length_extra[27];
void qtm_init_models(qtm_models* q, int window_bits);
void qtm_update_model(qtm_model* m);

typedef struct qtm_state qtm_state;
qtm_state* qtm_create(int window_bits, void* (*alloc)(unsigned long), void (*release)(void*));
void qtm_destroy(qtm_state* s);
int qtm_block(qtm_state* s, const u8* in, unsigned inlen, u8* out, unsigned outlen);

/* the LZ77 match finder of the LZX and Quantum compressors (lzmatch.c): positions are counted from the start of
   the folder; data is added a block at a time and the last "window" bytes stay searchable */
typedef struct lzm lzm;
lzm* lzm_create(u32 window, int chain, void* (*alloc)(unsigned long), void (*release)(void*));
void lzm_destroy(lzm* m);
/* adds n (at most 32768) bytes; returns where they are in the match finder's buffer */
const u8* lzm_append(lzm* m, const u8* data, unsigned n);
/* the byte at position pos (one that is still in the buffer) */
const u8* lzm_at(lzm* m, u32 pos);
/* the longest match (at least 3 bytes, at most maxlen, at most maxdist back) for position pos, or 0; positions
   must be asked for in increasing order */
unsigned lzm_find(lzm* m, u32 pos, unsigned maxlen, u32 maxdist, u32* dist);

/* the compressors: one per folder; each call compresses one data block (n <= 32768 bytes, 32768 except for the
   last one of the folder) into out (room for COMP_OUT_MAX bytes) and returns its size, 0 when out of room */
#define COMP_OUT_MAX (32768 + 6144)
typedef struct lzxc lzxc;
lzxc* lzxc_create(int window_bits, void* (*alloc)(unsigned long), void (*release)(void*));
void lzxc_destroy(lzxc* s);
unsigned lzxc_block(lzxc* s, const u8* in, unsigned n, u8* out);

typedef struct qtmc qtmc;
qtmc* qtmc_create(int window_bits, int level, void* (*alloc)(unsigned long), void (*release)(void*));
void qtmc_destroy(qtmc* s);
unsigned qtmc_block(qtmc* s, const u8* in, unsigned n, u8* out);

#endif
