/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Quantum decompression for CABINET.DLL, and the adaptive models the compressor (qtmc.c) shares with it.
 *
 *  Ported from libmspack's qtmd.c:
 *    (C) 2003-2023 Stuart Caie. The Quantum method was created by David Stafford, adapted by Microsoft
 *    Corporation. The decompressor is based on an implementation by Matthew Russotto, used with permission.
 *    libmspack is free software; you can redistribute it and/or modify it under the terms of the GNU Lesser
 *    General Public License (LGPL) version 2.1.
 *  As LGPL 2.1 section 3 allows, this file is distributed under the GNU General Public License version 2 like the
 *  rest of KernelEx. Changes from libmspack: written against the cabinet data blocks FDI reads (each block of up
 *  to 32 KB output starts the arithmetic decoder again on its own bytes, as Quantum frames do; bits past a
 *  block's end read as zeros), windows smaller than a block handled by writing the output and the window side
 *  by side, the models in a structure qtmc.c also uses.
 *
 *  The format: a 2^10..2^21 byte window; an arithmetic coder with 16-bit low/high/code values reading bits most
 *  significant first; nine adaptive models (cumulative frequencies, +8 per coded symbol, rescaled above 3800);
 *  selector 0..3 = a literal from one of four 64-symbol models, 4 = a 3-byte match, 5 = a 4-byte match, 6 = a
 *  5..259 byte match with its length from a model; match offsets as position slots plus extra bits.
 */
#include "k95cab.h"

const u32 qtm_position_base[42] = {
	0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096,
	6144, 8192, 12288, 16384, 24576, 32768, 49152, 65536, 98304, 131072, 196608, 262144, 393216, 524288, 786432,
	1048576, 1572864
};
const u8 qtm_extra_bits[42] = {
	0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14, 15,
	15, 16, 16, 17, 17, 18, 18, 19, 19
};
const u8 qtm_length_base[27] = {
	0, 1, 2, 3, 4, 5, 6, 8, 10, 12, 14, 18, 22, 26, 30, 38, 46, 54, 62, 78, 94, 110, 126, 158, 190, 222, 254
};
const u8 qtm_length_extra[27] = {
	0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
};

/******************************** models ********************************/

static void init_model(qtm_model* m, qtm_modelsym* syms, int start, int len)
{
	int i;
	m->shiftsleft = 4;
	m->entries = len;
	m->syms = syms;
	for (i = 0 ; i <= len ; i++)
	{
		syms[i].sym = (u16) (start + i);
		syms[i].cumfreq = (u16) (len - i);
	}
}

void qtm_init_models(qtm_models* q, int window_bits)
{
	int i = window_bits * 2;
	init_model(&q->m[0], q->s0, 0, 64);
	init_model(&q->m[1], q->s1, 64, 64);
	init_model(&q->m[2], q->s2, 128, 64);
	init_model(&q->m[3], q->s3, 192, 64);
	init_model(&q->m[4], q->s4, 0, i > 24 ? 24 : i);
	init_model(&q->m[5], q->s5, 0, i > 36 ? 36 : i);
	init_model(&q->m[6], q->s6, 0, i);
	init_model(&q->m[7], q->s6len, 0, 27);
	init_model(&q->m[8], q->s7, 0, 7);
}

/* the frequencies halved; every 50th time instead turned into plain frequencies, halved, sorted (decreasing,
   an in-place selection sort: its order of equal ones is part of the format) and made cumulative again */
void qtm_update_model(qtm_model* m)
{
	qtm_modelsym tmp;
	int i, j;
	if (--m->shiftsleft)
	{
		for (i = m->entries - 1 ; i >= 0 ; i--)
		{
			m->syms[i].cumfreq >>= 1;
			if (m->syms[i].cumfreq <= m->syms[i + 1].cumfreq)
				m->syms[i].cumfreq = m->syms[i + 1].cumfreq + 1;
		}
	}
	else
	{
		m->shiftsleft = 50;
		for (i = 0 ; i < m->entries ; i++)
		{
			m->syms[i].cumfreq -= m->syms[i + 1].cumfreq;
			m->syms[i].cumfreq++;
			m->syms[i].cumfreq >>= 1;
		}
		for (i = 0 ; i < m->entries - 1 ; i++)
			for (j = i + 1 ; j < m->entries ; j++)
				if (m->syms[i].cumfreq < m->syms[j].cumfreq)
				{
					tmp = m->syms[i];
					m->syms[i] = m->syms[j];
					m->syms[j] = tmp;
				}
		for (i = m->entries - 1 ; i >= 0 ; i--)
			m->syms[i].cumfreq += m->syms[i + 1].cumfreq;
	}
}

/******************************** decoder ********************************/

struct qtm_state
{
	void (*release)(void*);
	u8* window;
	u32 window_size, window_posn;
	qtm_models q;
	/* the current data block */
	const u8* in;
	unsigned inlen, ipos;
	u32 bitbuf;
	int bits;
	u16 H, L, C;
};

qtm_state* qtm_create(int window_bits, void* (*alloc)(unsigned long), void (*release)(void*))
{
	qtm_state* s;
	if (window_bits < 10 || window_bits > 21)
		return NULL;
	s = (qtm_state*) alloc(sizeof(qtm_state));
	if (!s)
		return NULL;
	memset(s, 0, sizeof(*s));
	s->release = release;
	s->window_size = 1u << window_bits;
	s->window = (u8*) alloc(s->window_size);
	if (!s->window)
	{
		release(s);
		return NULL;
	}
	memset(s->window, 0, s->window_size);
	qtm_init_models(&s->q, window_bits);
	return s;
}

void qtm_destroy(qtm_state* s)
{
	if (s)
	{
		s->release(s->window);
		s->release(s);
	}
}

/* n (<= 24) bits, most significant first; zeros past the end of the block */
static u32 qbits(qtm_state* s, int n)
{
	u32 v;
	if (!n)
		return 0;
	while (s->bits < n)
	{
		u32 b = s->ipos < s->inlen ? s->in[s->ipos] : 0;
		s->ipos++;
		s->bitbuf |= b << (24 - s->bits);
		s->bits += 8;
	}
	v = s->bitbuf >> (32 - n);
	s->bitbuf <<= n;
	s->bits -= n;
	return v;
}

static int get_symbol(qtm_state* s, qtm_model* m)
{
	u32 range, symf;
	u16 H = s->H, L = s->L, C = s->C;
	int i, sym;
	range = ((H - L) & 0xFFFF) + 1;
	symf = ((((u32) ((C - L + 1) & 0x1FFFF)) * m->syms[0].cumfreq - 1) / range) & 0xFFFF;
	for (i = 1 ; i < m->entries ; i++)
		if (m->syms[i].cumfreq <= symf)
			break;
	sym = m->syms[i - 1].sym;
	range = (u32) (H - L) + 1;
	symf = m->syms[0].cumfreq;
	H = (u16) (L + (m->syms[i - 1].cumfreq * range) / symf - 1);
	L = (u16) (L + (m->syms[i].cumfreq * range) / symf);
	do
		m->syms[--i].cumfreq += 8;
	while (i > 0);
	if (m->syms[0].cumfreq > 3800)
		qtm_update_model(m);
	for (;;)
	{
		if ((L & 0x8000) != (H & 0x8000))
		{
			if ((L & 0x4000) && !(H & 0x4000))
			{
				/* underflow */
				C ^= 0x4000;
				L &= 0x3FFF;
				H |= 0x4000;
			}
			else
				break;
		}
		L <<= 1;
		H = (u16) ((H << 1) | 1);
		C = (u16) ((C << 1) | qbits(s, 1));
	}
	s->H = H;
	s->L = L;
	s->C = C;
	return sym;
}

static void qput(qtm_state* s, u8 b)
{
	s->window[s->window_posn] = b;
	s->window_posn = (s->window_posn + 1) & (s->window_size - 1);
}

int qtm_block(qtm_state* s, const u8* in, unsigned inlen, u8* out, unsigned outlen)
{
	unsigned done = 0;
	if (outlen > 32768)
		return -1;
	s->in = in;
	s->inlen = inlen;
	s->ipos = 0;
	s->bitbuf = 0;
	s->bits = 0;
	s->H = 0xFFFF;
	s->L = 0;
	s->C = (u16) qbits(s, 16);
	while (done < outlen)
	{
		int selector = get_symbol(s, &s->q.m[8]), sym, len;
		u32 offset, src;
		if (selector < 4)
		{
			u8 b = (u8) get_symbol(s, &s->q.m[selector]);
			qput(s, b);
			out[done++] = b;
			continue;
		}
		if (selector == 4 || selector == 5)
		{
			sym = get_symbol(s, &s->q.m[selector]);
			offset = qtm_position_base[sym] + qbits(s, qtm_extra_bits[sym]) + 1;
			len = selector - 1;
		}
		else if (selector == 6)
		{
			sym = get_symbol(s, &s->q.m[7]);
			len = qtm_length_base[sym] + (int) qbits(s, qtm_length_extra[sym]) + 5;
			sym = get_symbol(s, &s->q.m[6]);
			offset = qtm_position_base[sym] + qbits(s, qtm_extra_bits[sym]) + 1;
		}
		else
			return -1;
		/* matches do not go past the end of a block */
		if (done + len > outlen || offset > s->window_size)
			return -1;
		src = (s->window_posn - offset) & (s->window_size - 1);
		while (len--)
		{
			u8 b = s->window[src];
			src = (src + 1) & (s->window_size - 1);
			qput(s, b);
			out[done++] = b;
		}
	}
	return 0;
}
