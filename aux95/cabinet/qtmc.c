/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Quantum compression for FCI (tcompTYPE_QUANTUM, level 1..7, memory 2^10..2^21), written for KernelEx as the
 *  inverse of the decoder's model (quantum.c, ported from libmspack): the same adaptive models updated the same
 *  way, an arithmetic encoder (16-bit low/high with underflow bits, the counterpart of the decoder's) and matches
 *  from lzmatch.c. Each data block of the folder is one Quantum frame: the coder starts again, the models and the
 *  window go on. The raw extra bits of matches sit in the bit stream where the decoder reads them: after the
 *  16 bits it holds ahead plus the bits its coder has shifted in so far, so they are queued and put in when the
 *  coder's output reaches that place. A frame ends with the coder's closing bits and zero bits up to what the
 *  decoder will have read, then two more zero bits and zeros to a byte boundary: what 7-Zip's decoder checks
 *  a Quantum frame from Microsoft's compressor ends with (libmspack skips zero bytes after a frame).
 *  The level sets how hard the match finder looks.
 */
#include "k95cab.h"

#define MAX_MATCH 259
#define MAX_RAW 16384

typedef struct { u32 at, val; int n; } raw_bits;

struct qtmc
{
	void (*release)(void*);
	lzm* m;
	u32 window_size, pos;
	int window_bits;
	qtm_models q;
	/* the arithmetic coder of the frame */
	u16 low, high;
	u32 pending, shifts;
	/* output: arithmetic bits (t of them so far) with the raw bits queued for their place */
	u8* out;
	unsigned opos, olimit;
	u32 acc;
	int nacc;
	u32 t;
	raw_bits* raw;
	unsigned nraw, rawpos;
};

qtmc* qtmc_create(int window_bits, int level, void* (*alloc)(unsigned long), void (*release)(void*))
{
	qtmc* s;
	if (window_bits < 10 || window_bits > 21 || level < 1 || level > 7)
		return NULL;
	s = (qtmc*) alloc(sizeof(qtmc));
	if (!s)
		return NULL;
	memset(s, 0, sizeof(*s));
	s->release = release;
	s->window_bits = window_bits;
	s->window_size = 1u << window_bits;
	qtm_init_models(&s->q, window_bits);
	s->m = lzm_create(s->window_size, 4 << level, alloc, release);
	s->raw = (raw_bits*) alloc(MAX_RAW * sizeof(raw_bits));
	if (!s->m || !s->raw)
	{
		qtmc_destroy(s);
		return NULL;
	}
	return s;
}

void qtmc_destroy(qtmc* s)
{
	if (!s)
		return;
	if (s->m)
		lzm_destroy(s->m);
	if (s->raw)
		s->release(s->raw);
	s->release(s);
}

/******************************** bits ********************************/

static void out_bits(qtmc* s, u32 v, int n)
{
	while (n--)
	{
		s->acc = (s->acc << 1) | ((v >> n) & 1);
		if (++s->nacc == 8)
		{
			if (s->opos < s->olimit)
				s->out[s->opos] = (u8) s->acc;
			s->opos++;
			s->nacc = 0;
			s->acc = 0;
		}
	}
}

/* raw bits queued for their place */
static void flush_raw(qtmc* s)
{
	while (s->rawpos < s->nraw && s->raw[s->rawpos].at <= s->t)
	{
		out_bits(s, s->raw[s->rawpos].val, s->raw[s->rawpos].n);
		s->rawpos++;
	}
}

/* one bit of the arithmetic coder's output */
static void arith_bit(qtmc* s, int b)
{
	flush_raw(s);
	out_bits(s, (u32) b, 1);
	s->t++;
}

static void bit_plus_pending(qtmc* s, int b)
{
	arith_bit(s, b);
	for ( ; s->pending ; s->pending--)
		arith_bit(s, !b);
}

/* raw bits the decoder reads now: after its 16 bits ahead and the bits shifted in so far */
static int put_raw(qtmc* s, u32 val, int n)
{
	if (!n)
		return 1;
	if (s->nraw == MAX_RAW)
		return 0;
	s->raw[s->nraw].at = 16 + s->shifts;
	s->raw[s->nraw].val = val;
	s->raw[s->nraw].n = n;
	s->nraw++;
	return 1;
}

static void encode(qtmc* s, qtm_model* m, int sym)
{
	u32 range = (u32) (s->high - s->low) + 1, total = m->syms[0].cumfreq;
	int k = 0;
	while (m->syms[k].sym != sym)
		k++;
	s->high = (u16) (s->low + (m->syms[k].cumfreq * range) / total - 1);
	s->low = (u16) (s->low + (m->syms[k + 1].cumfreq * range) / total);
	do
		m->syms[k].cumfreq += 8;
	while (k-- > 0);
	if (m->syms[0].cumfreq > 3800)
		qtm_update_model(m);
	for (;;)
	{
		if (!((s->low ^ s->high) & 0x8000))
			bit_plus_pending(s, s->high >> 15);
		else if ((s->low & 0x4000) && !(s->high & 0x4000))
		{
			s->pending++;
			s->low &= 0x3FFF;
			s->high |= 0x4000;
		}
		else
			break;
		s->low = (u16) (s->low << 1);
		s->high = (u16) ((s->high << 1) | 1);
		s->shifts++;
	}
}

/******************************** matches ********************************/

static int slot_of(u32 d)
{
	int slot = 0;
	while (slot < 41 && qtm_position_base[slot + 1] <= d)
		slot++;
	return slot;
}

/* a match of len bytes at distance dist as the decoder reads it; 0 when the queue of raw bits is full */
static int encode_match(qtmc* s, unsigned len, u32 dist)
{
	u32 d = dist - 1;
	int slot = slot_of(d);
	if (len == 3 || len == 4)
	{
		encode(s, &s->q.m[8], len + 1);
		encode(s, &s->q.m[len + 1], slot);
		return put_raw(s, d - qtm_position_base[slot], qtm_extra_bits[slot]);
	}
	{
		unsigned l = len - 5;
		int ls = 26;
		if (l < 254)
			for (ls = 0 ; ls < 25 && qtm_length_base[ls + 1] <= l ; ls++)
				;
		encode(s, &s->q.m[8], 6);
		encode(s, &s->q.m[7], ls);
		if (!put_raw(s, l - qtm_length_base[ls], qtm_length_extra[ls]))
			return 0;
		encode(s, &s->q.m[6], slot);
		return put_raw(s, d - qtm_position_base[slot], qtm_extra_bits[slot]);
	}
}

/* what the models can say: 3-byte matches up to the slots of model 4, 4-byte ones of model 5 */
static unsigned usable(qtmc* s, unsigned len, u32 dist)
{
	u32 lim4 = qtm_position_base[s->q.m[4].entries], lim5 = qtm_position_base[s->q.m[5].entries];
	if (len >= 5)
		return len;
	if (len == 4 && dist <= lim5 && dist <= 65536)
		return 4;
	if (len >= 3 && dist <= lim4 && dist <= 1024)
		return 3;
	return 0;
}

unsigned qtmc_block(qtmc* s, const u8* in, unsigned n, u8* out)
{
	const u8* data;
	unsigned i = 0, have_next = 0, next_len = 0;
	u32 next_dist = 0, maxdist = s->window_size - 1;
	if (!n || n > 32768)
		return 0;
	data = lzm_append(s->m, in, n);
	s->out = out;
	s->opos = 0;
	s->olimit = COMP_OUT_MAX;
	s->acc = 0;
	s->nacc = 0;
	s->t = 0;
	s->nraw = s->rawpos = 0;
	s->low = 0;
	s->high = 0xFFFF;
	s->pending = 0;
	s->shifts = 0;
	while (i < n)
	{
		u32 pos = s->pos + i, dist = 0;
		unsigned maxlen = n - i > MAX_MATCH ? MAX_MATCH : n - i, len;
		/* (a window smaller than a frame: no match across its end, as the decoder writes it in one go) */
		if (s->window_size < 32768 && maxlen > s->window_size - (pos & (s->window_size - 1)))
			maxlen = s->window_size - (pos & (s->window_size - 1));
		if (have_next)
		{
			len = next_len;
			dist = next_dist;
			have_next = 0;
		}
		else
		{
			len = lzm_find(s->m, pos, maxlen, maxdist, &dist);
			len = usable(s, len, dist);
		}
		if (len && len < 32 && i + 1 < n)
		{
			unsigned ml = n - i - 1 > MAX_MATCH ? MAX_MATCH : n - i - 1;
			if (s->window_size < 32768 && ml > s->window_size - ((pos + 1) & (s->window_size - 1)))
				ml = s->window_size - ((pos + 1) & (s->window_size - 1));
			next_len = lzm_find(s->m, pos + 1, ml, maxdist, &next_dist);
			next_len = usable(s, next_len, next_dist);
			have_next = 1;
			if (next_len > len + 1)
				len = 0;
		}
		if (!len)
		{
			encode(s, &s->q.m[8], data[i] >> 6);
			encode(s, &s->q.m[data[i] >> 6], data[i]);
			i++;
			continue;
		}
		if (!encode_match(s, len, dist))
			return 0;
		i += len;
		have_next = 0;
	}
	/* the end of the frame: the coder's closing bits, zeros up to what the decoder reads, a byte boundary */
	s->pending++;
	bit_plus_pending(s, (s->low & 0x4000) != 0);
	while (s->t < 16 + s->shifts)
		arith_bit(s, 0);
	flush_raw(s);
	/* then at least two more zero bits up to a byte boundary: the end of a frame as Microsoft's compressor
	   leaves it (7-Zip checks for exactly that; libmspack skips zero bytes after a frame) */
	out_bits(s, 0, 2);
	if (s->nacc)
		out_bits(s, 0, 8 - s->nacc);
	s->pos += n;
	return s->opos <= s->olimit ? s->opos : 0;
}
