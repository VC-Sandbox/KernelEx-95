/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  LZ77 match finder of the LZX and Quantum compressors (FCI): hash chains over 3-byte prefixes. Positions are
 *  absolute (bytes from the start of the folder); the chain links of the last "window" positions are kept in
 *  prev[pos & (window - 1)], so no table has to be moved when the buffer slides. The buffer keeps at least the
 *  last "window" bytes before the block being added.
 */
#include "k95cab.h"

/* 2^16 hash chains, 2^18 for windows of 512 KB and more (shorter chains to walk on data without matches) */
#define HASH_BITS(m) ((m)->window >= (1u << 19) ? 18 : 16)

struct lzm
{
	void (*release)(void*);
	u8* buf;
	u32 bufsize, base, end;         /* buf[0] is position base; data up to end */
	u32 window;
	u32* head;                      /* position + 1 of the newest entry of each hash, 0 none */
	u32* prev;                      /* position + 1 of the entry before (same hash), by position & (window - 1) */
	u32 ins;                        /* next position to enter */
	int hshift;                     /* 32 - hash bits */
	int chain;
};

lzm* lzm_create(u32 window, int chain, void* (*alloc)(unsigned long), void (*release)(void*))
{
	lzm* m = (lzm*) alloc(sizeof(lzm));
	if (!m)
		return NULL;
	memset(m, 0, sizeof(*m));
	m->release = release;
	m->window = window;
	m->chain = chain;
	m->bufsize = (window > 32768 ? window : 32768) * 2;
	m->buf = (u8*) alloc(m->bufsize);
	m->hshift = 32 - HASH_BITS(m);
	m->head = (u32*) alloc((1u << HASH_BITS(m)) * sizeof(u32));
	m->prev = (u32*) alloc(window * sizeof(u32));
	if (!m->buf || !m->head || !m->prev)
	{
		lzm_destroy(m);
		return NULL;
	}
	memset(m->head, 0, (1u << HASH_BITS(m)) * sizeof(u32));
	return m;
}

void lzm_destroy(lzm* m)
{
	if (!m)
		return;
	if (m->buf)
		m->release(m->buf);
	if (m->head)
		m->release(m->head);
	if (m->prev)
		m->release(m->prev);
	m->release(m);
}

const u8* lzm_append(lzm* m, const u8* data, unsigned n)
{
	if (m->end - m->base + n > m->bufsize)
	{
		/* keep the last window bytes */
		u32 keep = m->end - m->base < m->window ? m->end - m->base : m->window;
		memmove(m->buf, m->buf + (m->end - keep - m->base), keep);
		m->base = m->end - keep;
	}
	memcpy(m->buf + (m->end - m->base), data, n);
	m->end += n;
	return m->buf + (m->end - n - m->base);
}

const u8* lzm_at(lzm* m, u32 pos)
{
	return m->buf + (pos - m->base);
}

static u32 hash3(const lzm* m, const u8* p)
{
	return ((((u32) p[0] << 16) | ((u32) p[1] << 8) | p[2]) * 2654435761u) >> m->hshift;
}

/* enters positions up to and including pos (those with 3 bytes of data) */
static void insert_upto(lzm* m, u32 pos)
{
	while (m->ins <= pos && m->ins + 3 <= m->end)
	{
		u32 h = hash3(m, m->buf + (m->ins - m->base));
		m->prev[m->ins & (m->window - 1)] = m->head[h];
		m->head[h] = m->ins + 1;
		m->ins++;
	}
}

unsigned lzm_find(lzm* m, u32 pos, unsigned maxlen, u32 maxdist, u32* dist)
{
	const u8 *cur, *cand;
	u32 c, best_dist = 0;
	unsigned best = 0;
	int chain = m->chain;
	if (pos)
		insert_upto(m, pos - 1);
	if (maxlen < 3 || pos + 3 > m->end || m->ins != pos)
	{
		insert_upto(m, pos);
		return 0;
	}
	cur = m->buf + (pos - m->base);
	c = m->head[hash3(m, cur)];
	while (c && chain--)
	{
		u32 cp = c - 1, d = pos - cp;
		unsigned len;
		if (cp >= pos || d > maxdist || cp < m->base)
			break;
		cand = m->buf + (cp - m->base);
		if (cand[best] == cur[best] && cand[0] == cur[0] && cand[1] == cur[1])
		{
			for (len = 2 ; len < maxlen && cand[len] == cur[len] ; len++)
				;
			if (len > best)
			{
				best = len;
				best_dist = d;
				if (len >= maxlen)
					break;
			}
		}
		c = m->prev[cp & (m->window - 1)];
	}
	insert_upto(m, pos);
	if (best < 3)
		return 0;
	*dist = best_dist;
	return best;
}
