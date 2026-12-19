/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  LZX compression for FCI (tcompTYPE_LZX, window 2^15..2^21), written for KernelEx from the LZX format as the
 *  decoder in lzx.c reads it (Microsoft's published LZX description). Each data block of the folder (32 KB, the
 *  last one shorter) becomes one LZX frame holding one LZX block: a verbatim block (Huffman trees sent as changes
 *  to the previous block's through a pretree; matches found by lzmatch.c over the whole window, the three
 *  repeated offsets used where they fit), or an uncompressed block when that is smaller. Matches stay inside
 *  their frame; every frame ends on a 16-bit boundary, so each data block decodes on its own as FDI and other
 *  readers expect. The E8 call translation is on with a translation size of 12000000, as in every LZX folder of the
 *  Windows 98 SE CD's cabinets (their first frame header, measured): each frame's E8 xx xx xx xx relative call
 *  targets are turned into absolute ones before matching, the inverse of what the decoder (lzx.c) undoes.
 */
#include "k95cab.h"

#define NUM_CHARS 256
#define MAX_MAIN (256 + 50 * 8)
#define NUM_LENGTH 249
#define MIN_MATCH 2
#define MAX_MATCH 257
/* the format allows offsets up to the window size - 3; one less keeps clear of a 7-Zip bug (25.01: its 4-byte
   match copy goes wrong when the window wraps and the source starts 3 bytes after the destination) */
#define MAX_DIST_GAP 4
/* the E8 translation size Microsoft's cabinets carry */
#define E8_SIZE 12000000

typedef struct
{
	u16 main;                       /* main tree symbol */
	u16 len;                        /* length tree symbol, or 0xFFFF */
	u32 extra;                      /* verbatim offset bits */
	u8 nextra;
} token;

struct lzxc
{
	void* (*alloc)(unsigned long);
	void (*release)(void*);
	lzm* m;
	u32 window_size, pos;           /* pos: bytes of the folder compressed so far */
	u32 frames;                     /* frames written so far (the translation stops after 32768) */
	u8* e8buf;                      /* the current frame with its calls translated */
	int main_elements, first;
	u32 R0, R1, R2;
	u8 main_len[MAX_MAIN], length_len[NUM_LENGTH];  /* the previous block's lengths (the decoder's) */
	token* tok;
	unsigned ntok;
	/* the bit writer: 16-bit little-endian words, most significant bit first */
	u8* out;
	unsigned opos, olimit;
	u32 acc;
	int nacc;
};

static u8 extra_bits[52];
static u32 position_base[52];
static int tables_ready;

static void make_tables(void)
{
	int i, j = 0;
	if (tables_ready)
		return;
	for (i = 0 ; i < 51 ; i += 2)
	{
		extra_bits[i] = (u8) j;
		extra_bits[i + 1] = (u8) j;
		if (i != 0 && j < 17)
			j++;
	}
	position_base[0] = 0;
	for (i = 0 ; i < 51 ; i++)
		position_base[i + 1] = position_base[i] + (1u << extra_bits[i]);
	tables_ready = 1;
}

lzxc* lzxc_create(int window_bits, void* (*alloc)(unsigned long), void (*release)(void*))
{
	lzxc* s;
	int slots;
	if (window_bits < 15 || window_bits > 21)
		return NULL;
	make_tables();
	s = (lzxc*) alloc(sizeof(lzxc));
	if (!s)
		return NULL;
	memset(s, 0, sizeof(*s));
	s->alloc = alloc;
	s->release = release;
	s->window_size = 1u << window_bits;
	slots = window_bits == 20 ? 42 : window_bits == 21 ? 50 : window_bits * 2;
	s->main_elements = 256 + (slots << 3);
	s->m = lzm_create(s->window_size, window_bits >= 19 ? 48 : 64, alloc, release);
	s->tok = (token*) alloc(32768 * sizeof(token));
	s->e8buf = (u8*) alloc(32768);
	if (!s->m || !s->tok || !s->e8buf)
	{
		lzxc_destroy(s);
		return NULL;
	}
	s->R0 = s->R1 = s->R2 = 1;
	s->first = 1;
	return s;
}

void lzxc_destroy(lzxc* s)
{
	if (!s)
		return;
	if (s->m)
		lzm_destroy(s->m);
	if (s->tok)
		s->release(s->tok);
	if (s->e8buf)
		s->release(s->e8buf);
	s->release(s);
}

/******************************** bits ********************************/

static void putbits(lzxc* s, u32 v, int n)
{
	if (n > 16)
	{
		putbits(s, v >> 16, n - 16);
		v &= 0xFFFF;
		n = 16;
	}
	s->acc = (s->acc << n) | (v & ((1u << n) - 1));
	s->nacc += n;
	if (s->nacc >= 16)
	{
		u32 w = (s->acc >> (s->nacc - 16)) & 0xFFFF;
		s->nacc -= 16;
		if (s->opos + 2 <= s->olimit)
		{
			s->out[s->opos] = (u8) w;
			s->out[s->opos + 1] = (u8) (w >> 8);
		}
		s->opos += 2;
	}
}

/* to the next 16-bit boundary */
static void align16(lzxc* s)
{
	if (s->nacc)
		putbits(s, 0, 16 - s->nacc);
}

/******************************** Huffman ********************************/

/* code lengths (at most maxlen) for n symbols from their frequencies; a single used symbol gets a partner so
   that the code is complete (decoders refuse incomplete codes), no used symbol leaves all lengths 0 */
static void huff_lengths(const u32* freq_in, int n, int maxlen, u8* len)
{
	u32 freq[MAX_MAIN];
	u16 sym[MAX_MAIN];
	u32 w[2 * MAX_MAIN];
	u16 parent[2 * MAX_MAIN];
	int i, used = 0;
	for (i = 0 ; i < n ; i++)
	{
		freq[i] = freq_in[i];
		len[i] = 0;
		if (freq[i])
			used++;
	}
	if (!used)
		return;
	if (used == 1)
	{
		for (i = 0 ; i < n ; i++)
			if (freq[i])
				break;
		freq[i ? 0 : 1] = 1;
		used = 2;
	}
	for (;;)
	{
		int k = 0, leaf, node, next, maxd = 0;
		/* the used symbols by increasing frequency (insertion sort: n is small) */
		for (i = 0 ; i < n ; i++)
			if (freq[i])
			{
				int j = k++;
				while (j > 0 && freq[sym[j - 1]] > freq[i])
				{
					sym[j] = sym[j - 1];
					j--;
				}
				sym[j] = (u16) i;
			}
		/* two queues: leaves (sorted) and inner nodes (made in increasing weight) */
		for (i = 0 ; i < k ; i++)
			w[i] = freq[sym[i]];
		leaf = 0;
		node = k;
		next = k;
		while (next < 2 * k - 1)
		{
			int a, b;
			a = (leaf < k && (node >= next || w[leaf] <= w[node])) ? leaf++ : node++;
			b = (leaf < k && (node >= next || w[leaf] <= w[node])) ? leaf++ : node++;
			w[next] = w[a] + w[b];
			parent[a] = parent[b] = (u16) next;
			next++;
		}
		/* depths: the root is the last node */
		{
			u8 depth[2 * MAX_MAIN];
			depth[2 * k - 2] = 0;
			for (i = 2 * k - 3 ; i >= 0 ; i--)
			{
				depth[i] = (u8) (depth[parent[i]] + 1);
				if (i < k && depth[i] > maxd)
					maxd = depth[i];
			}
			if (maxd <= maxlen)
			{
				for (i = 0 ; i < k ; i++)
					len[sym[i]] = depth[i];
				return;
			}
		}
		/* too deep: flatten the frequencies and try again */
		for (i = 0 ; i < n ; i++)
			if (freq[i])
				freq[i] = (freq[i] >> 1) | 1;
	}
}

/* canonical codes as the decoder builds them: by length, then by symbol */
static void huff_codes(const u8* len, int n, u16* code)
{
	u16 count[17], next[17];
	int i;
	u32 c = 0;
	memset(count, 0, sizeof(count));
	for (i = 0 ; i < n ; i++)
		count[len[i]]++;
	count[0] = 0;
	for (i = 1 ; i <= 16 ; i++)
	{
		c = (c + count[i - 1]) << 1;
		next[i] = (u16) c;
	}
	for (i = 0 ; i < n ; i++)
		if (len[i])
			code[i] = next[len[i]]++;
}

/* code lengths [first, last) of a tree as changes to the previous ones (the symbols of the pretree) */
typedef struct { u8 sym, extra_n, sym2; u8 extra; } pre_item;

static int pre_items(const u8* prev, const u8* len, int first, int last, pre_item* it)
{
	int i = first, n = 0;
	while (i < last)
	{
		int v = len[i], r = 1;
		if (v == 0)
		{
			while (i + r < last && len[i + r] == 0 && r < 51)
				r++;
			if (r >= 20)
			{
				it[n].sym = 18;
				it[n].extra = (u8) (r - 20);
				it[n].extra_n = 5;
				it[n++].sym2 = 0xFF;
				i += r;
				continue;
			}
			if (r >= 4)
			{
				it[n].sym = 17;
				it[n].extra = (u8) (r - 4);
				it[n].extra_n = 4;
				it[n++].sym2 = 0xFF;
				i += r;
				continue;
			}
		}
		else
		{
			while (i + r < last && len[i + r] == v && r < 5)
				r++;
			if (r >= 4)
			{
				it[n].sym = 19;
				it[n].extra = (u8) (r - 4);
				it[n].extra_n = 1;
				it[n++].sym2 = (u8) ((prev[i] - v + 17) % 17);
				i += r;
				continue;
			}
		}
		it[n].sym = (u8) ((prev[i] - v + 17) % 17);
		it[n].extra_n = 0;
		it[n++].sym2 = 0xFF;
		i++;
	}
	return n;
}

static void write_lengths(lzxc* s, const u8* prev, const u8* len, int first, int last)
{
	pre_item it[MAX_MAIN];
	u32 freq[20];
	u8 plen[20];
	u16 pcode[20];
	int n = pre_items(prev, len, first, last, it), i;
	memset(freq, 0, sizeof(freq));
	for (i = 0 ; i < n ; i++)
	{
		freq[it[i].sym]++;
		if (it[i].sym2 != 0xFF)
			freq[it[i].sym2]++;
	}
	huff_lengths(freq, 20, 15, plen);
	huff_codes(plen, 20, pcode);
	for (i = 0 ; i < 20 ; i++)
		putbits(s, plen[i], 4);
	for (i = 0 ; i < n ; i++)
	{
		putbits(s, pcode[it[i].sym], plen[it[i].sym]);
		if (it[i].extra_n)
			putbits(s, it[i].extra, it[i].extra_n);
		if (it[i].sym2 != 0xFF)
			putbits(s, pcode[it[i].sym2], plen[it[i].sym2]);
	}
}

/******************************** parsing ********************************/

static void add_match(lzxc* s, unsigned len, u32 dist)
{
	token* t = &s->tok[s->ntok++];
	int slot;
	u32 f;
	if (dist == s->R0)
		slot = 0;
	else if (dist == s->R1)
	{
		slot = 1;
		s->R1 = s->R0;
		s->R0 = dist;
	}
	else if (dist == s->R2)
	{
		slot = 2;
		s->R2 = s->R0;
		s->R0 = dist;
	}
	else
	{
		f = dist + 2;
		for (slot = 3 ; position_base[slot + 1] <= f ; slot++)
			;
		t->extra = f - position_base[slot];
		t->nextra = extra_bits[slot];
		s->R2 = s->R1;
		s->R1 = s->R0;
		s->R0 = dist;
	}
	if (slot < 3)
		t->nextra = 0;
	len -= MIN_MATCH;
	t->main = (u16) (NUM_CHARS + (slot << 3) + (len < 7 ? len : 7));
	t->len = len >= 7 ? (u16) (len - 7) : 0xFFFF;
}

/* the length of a match at the given offset (0 when the offset reaches before the folder) */
static unsigned match_len(lzxc* s, const u8* cur, u32 pos, u32 dist, unsigned maxlen)
{
	const u8* p;
	unsigned n = 0;
	if (dist > pos || dist > s->window_size - MAX_DIST_GAP)
		return 0;
	p = cur - dist;
	while (n < maxlen && p[n] == cur[n])
		n++;
	return n;
}

static void parse(lzxc* s, const u8* data, unsigned n)
{
	u32 start = s->pos;
	unsigned i = 0, have_next = 0, next_len = 0;
	u32 next_dist = 0;
	s->ntok = 0;
	while (i < n)
	{
		unsigned maxlen = n - i > MAX_MATCH ? MAX_MATCH : n - i, len, rlen = 0, k;
		u32 pos = start + i, dist = 0, rdist = 0, R[3];
		int rep = 0;
		if (have_next)
		{
			len = next_len;
			dist = next_dist;
			have_next = 0;
		}
		else
			len = lzm_find(s->m, pos, maxlen, s->window_size - MAX_DIST_GAP, &dist);
		/* the repeated offsets cost less than a new offset */
		R[0] = s->R0;
		R[1] = s->R1;
		R[2] = s->R2;
		for (k = 0 ; k < 3 ; k++)
		{
			unsigned l = match_len(s, data + i, pos, R[k], maxlen);
			if (l > rlen)
			{
				rlen = l;
				rdist = R[k];
			}
		}
		if (rlen >= MIN_MATCH && rlen + 1 >= len)
		{
			len = rlen;
			dist = rdist;
			rep = 1;
		}
		else if (len < 3 || (len == 3 && dist > 65536))
			len = 0;
		if (len && !rep && len < 32 && i + 1 < n)
		{
			/* lazy matching: a literal and a longer match from the next byte may be better */
			unsigned ml = n - i - 1 > MAX_MATCH ? MAX_MATCH : n - i - 1;
			next_len = lzm_find(s->m, pos + 1, ml, s->window_size - MAX_DIST_GAP, &next_dist);
			have_next = 1;
			if (next_len > len + 1)
				len = 0;
		}
		if (!len)
		{
			/* a literal (have_next, if set, is for the next byte) */
			s->tok[s->ntok].main = data[i];
			s->tok[s->ntok].len = 0xFFFF;
			s->tok[s->ntok].nextra = 0;
			s->ntok++;
			i++;
			continue;
		}
		add_match(s, len, dist);
		i += len;
		have_next = 0;
	}
}

/******************************** blocks ********************************/

/* the E8 translation of one frame (n bytes starting at folder position pos): a relative call target that the
   decoder can map back becomes absolute; the same positions and range tests as the decoder's inverse in lzx.c */
static const u8* e8_translate(lzxc* s, const u8* in, unsigned n)
{
	unsigned i;
	int curpos = (int) s->pos;
	if (s->frames >= 32768 || n <= 10)
		return in;
	memcpy(s->e8buf, in, n);
	for (i = 0 ; i < n - 10 ; )
	{
		u8* p = s->e8buf + i;
		int rel, abs_off;
		if (*p != 0xE8)
		{
			i++;
			curpos++;
			continue;
		}
		rel = (int) (p[1] | (p[2] << 8) | (p[3] << 16) | ((u32) p[4] << 24));
		if (rel >= -curpos && rel < E8_SIZE)
		{
			abs_off = rel < E8_SIZE - curpos ? rel + curpos : rel - E8_SIZE;
			p[1] = (u8) abs_off;
			p[2] = (u8) (abs_off >> 8);
			p[3] = (u8) (abs_off >> 16);
			p[4] = (u8) (abs_off >> 24);
		}
		i += 5;
		curpos += 5;
	}
	return s->e8buf;
}

unsigned lzxc_block(lzxc* s, const u8* in, unsigned n, u8* out)
{
	const u8* data;
	u32 freq_main[MAX_MAIN], freq_len[NUM_LENGTH];
	u8 main_len[MAX_MAIN], length_len[NUM_LENGTH];
	u16 main_code[MAX_MAIN], len_code[NUM_LENGTH];
	u32 R0 = s->R0, R1 = s->R1, R2 = s->R2;
	unsigned i, stored;
	if (!n || n > 32768)
		return 0;
	data = lzm_append(s->m, e8_translate(s, in, n), n);
	parse(s, data, n);
	memset(freq_main, 0, sizeof(freq_main));
	memset(freq_len, 0, sizeof(freq_len));
	for (i = 0 ; i < s->ntok ; i++)
	{
		freq_main[s->tok[i].main]++;
		if (s->tok[i].len != 0xFFFF)
			freq_len[s->tok[i].len]++;
	}
	huff_lengths(freq_main, s->main_elements, 16, main_len);
	huff_lengths(freq_len, NUM_LENGTH, 16, length_len);
	huff_codes(main_len, s->main_elements, main_code);
	huff_codes(length_len, NUM_LENGTH, len_code);
	/* a verbatim block */
	s->out = out;
	s->opos = 0;
	s->olimit = COMP_OUT_MAX;
	s->acc = 0;
	s->nacc = 0;
	if (s->first)
	{
		putbits(s, 1, 1);               /* E8 translation, with its size */
		putbits(s, E8_SIZE, 32);
	}
	putbits(s, 1, 3);
	putbits(s, n >> 8, 16);
	putbits(s, n & 0xFF, 8);
	write_lengths(s, s->main_len, main_len, 0, NUM_CHARS);
	write_lengths(s, s->main_len, main_len, NUM_CHARS, s->main_elements);
	write_lengths(s, s->length_len, length_len, 0, NUM_LENGTH);
	for (i = 0 ; i < s->ntok && s->opos < COMP_OUT_MAX ; i++)
	{
		token* t = &s->tok[i];
		putbits(s, main_code[t->main], main_len[t->main]);
		if (t->len != 0xFFFF)
			putbits(s, len_code[t->len], length_len[t->len]);
		if (t->nextra)
			putbits(s, t->extra, t->nextra);
	}
	align16(s);
	stored = (s->first ? 8 : 4) + 12 + n + (n & 1);   /* the header: 2 words, 4 with the first frame's E8 size */
	if (s->opos < stored)
	{
		memcpy(s->main_len, main_len, sizeof(main_len));
		memcpy(s->length_len, length_len, sizeof(length_len));
		s->first = 0;
		s->pos += n;
		s->frames++;
		return s->opos;
	}
	/* an uncompressed block: the repeated offsets as they were, then the bytes */
	s->R0 = R0;
	s->R1 = R1;
	s->R2 = R2;
	s->opos = 0;
	s->acc = 0;
	s->nacc = 0;
	if (s->first)
	{
		putbits(s, 1, 1);
		putbits(s, E8_SIZE, 32);
	}
	putbits(s, 3, 3);
	putbits(s, n >> 8, 16);
	putbits(s, n & 0xFF, 8);
	/* to the next 16-bit boundary; a whole padding word when already there */
	if (s->nacc)
		align16(s);
	else
		putbits(s, 0, 16);
	for (i = 0 ; i < 4 ; i++)
		out[s->opos + i] = (u8) (R0 >> (8 * i));
	for (i = 0 ; i < 4 ; i++)
		out[s->opos + 4 + i] = (u8) (R1 >> (8 * i));
	for (i = 0 ; i < 4 ; i++)
		out[s->opos + 8 + i] = (u8) (R2 >> (8 * i));
	s->opos += 12;
	memcpy(out + s->opos, data, n);
	s->opos += n;
	if (n & 1)
		out[s->opos++] = 0;             /* the padding byte after an odd-sized block */
	s->first = 0;
	s->pos += n;
	s->frames++;
	return s->opos;
}
