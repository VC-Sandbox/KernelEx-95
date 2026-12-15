/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USER32 AlignRects for Windows 95 (see k95.h): arranges the monitor rectangles of a multi-monitor layout (the
 *  display control panel's monitor picture) - AlignRects(rects, count, primary, flags).
 *  Windows 98's USER32 export is a flat thunk into 16-bit USER.EXE code; Windows 95's USER.EXE has nothing of that
 *  kind to call (unlike DrawMenuBarTemp), and neither Wine (dlls/user32/misc.c) nor ReactOS
 *  (win32ss/user/user32/misc/stubs.c) implements it - both are stubs returning FALSE, and no public source
 *  documents its rules. So every rule here is derived from what Windows 98 SE answers to verify/k98alr.c (4816
 *  calls; its 98 log is the reference, and this code built into the probe gives the same log for all of them).
 *  Nothing of 98's USER.EXE code was looked at.
 *
 *  What 98 does (all measured):
 *    arguments   count 0: FALSE. rects NULL or 0x10 (count 1 or 2): TRUE, nothing done. A buffer that is not
 *                writable for count rectangles (read-only, or count 3 / 1000 on a 2-rectangle buffer at the end
 *                of the committed memory) and counts 80000000h / FFFFFFFFh: FALSE, nothing written. The last
 *                error is never changed. The primary index is not used at all: every index (also 2, 3 and
 *                FFFFFFFFh on 2 rectangles) gives the same answer. Only flags bits 0..2 count.
 *    16 bits     coordinates are cut to 16 bits on the way in and out (40000 comes back as -25536).
 *    origin      at the end everything is moved so that rectangle 0 starts at 0,0 - with every flag.
 *    bit 0 clear grid: left and top go to the nearest multiple of 8 (exactly halfway goes down, also below 0:
 *                -12 -> -16, -4 -> -8, 4 -> 0, 12 -> 8), width and height are cut down to a multiple of 8
 *                (641 x 479 -> 640 x 472); absolute grid, rectangle 0 included, before the origin move.
 *                While the grid is on, the arranging below counts centers in grid units (coordinate / 8,
 *                center = (a + b) / 2 rounded down), which decides near ties.
 *    bit 1 clear overlaps are removed, then (bit 2 clear) gaps are closed:
 *      overlaps  repeat: take the first overlapping pair i < j in index order and push one of them out:
 *                c = center of the bounding box of all rectangles. The pair is "deep" when the center of one
 *                lies inside the other (edges count); then it is pushed along the axis where the centers lie
 *                further apart (equal: horizontally), otherwise along the axis with the smaller move (equal:
 *                horizontally). It goes to the side its center lies on; centers level on that axis: away
 *                from c (on c: right / down). The rectangle that moves is the one whose center lies further
 *                from c along that axis (equal: j).
 *      gaps      start with the rectangle whose center is nearest to c (|dx| + |dy|; equal: the lowest
 *                index) and add the others one by one: of all pairs (placed, not placed) that do not overlap,
 *                take one that touches (edge or corner), else one that faces (their x or y ranges overlap),
 *                else any, the smallest gap (x gap + y gap) first, equal: the earliest placed rectangle, then
 *                the lowest index; the new rectangle alone moves straight next to the placed one: along the
 *                axis of the gap, diagonally to the corner when both axes have a gap.
 *                A pair that overlaps (a placed rectangle moved onto one not yet placed) counts as "any" with
 *                gap 0, and the new rectangle goes to the right of the placed one, its y kept (generated
 *                layout C4081: rectangle 1 moves up onto rectangle 2, which then goes right of it rather than
 *                into the corner of rectangle 3).
 *                A move that would leave the new rectangle deep in another one (overlapping, with the center of
 *                one inside the other as for overlaps above; a plain overlap does not count) is not made: the
 *                next pair is taken (generated layout C4785: rectangle 2 would cover rectangle 0, not yet
 *                placed, so rectangles 1 and 0 are placed first and 2 then goes next to 0). Measured only
 *                against a rectangle not yet placed; that placed ones count too, and that a touching pair
 *                (no move) is checked as well, is this code's choice.
 *                Other overlaps the move leaves are kept: 98 itself leaves them in some layouts (generated
 *                layout C3762: 320,1000,640,1200 over 0,0,1280,1024), and so does this code.
 *    bit 2 set   overlaps are still removed, gaps are left.
 *
 *  Not decided by the measurements (this code's choice): rounding of the halved centers below zero (rounding
 *  down and truncating both give 98's log), which pointers below 64 KB count as "nothing done" (NULL and 0x10 are
 *  measured), the largest count 98 accepts (8 is measured; here the arranging stops at K95_ALR_MAX and larger
 *  arrays are only put on the grid and moved to the origin), intermediate values beyond 16 bits while arranging,
 *  and a loop limit for pushing (this code needs at most 5 pushes on the log's layouts; how many 98 makes is not
 *  measured). The two gap rules for overlaps rest on one layout each (C4081 and C4785, with every primary and
 *  flags 0 and 1); another rule giving the same answers there would fit the log too - for C4785, skipping deep
 *  pairs and pushing the older rectangle out of the new one afterwards does. Which side of a placed rectangle an
 *  overlapping one goes to when it lies further right (C4081 has it on the left) and what happens when every
 *  move would leave a deep overlap (here: the first one is made) are not measured.
 */

#include "k95.h"
#include <string.h>

#define K95_ALR_MAX 64      /* more rectangles than any machine has monitors */
#define K95_ALR_PUSHES 4096 /* loop limit for removing overlaps */

typedef struct { LONG l, t, r, b; } ALRRECT;

static LONG alr_floordiv(LONG a, LONG b)   /* b > 0 */
{
	LONG q = a / b;
	if (a % b != 0 && a < 0)
		q--;
	return q;
}

static LONG alr_s16(LONG v)
{
	return (LONG) (SHORT) (WORD) v;
}

static LONG alr_abs(LONG v)
{
	return v < 0 ? -v : v;
}

static void alr_offset(ALRRECT* r, LONG dx, LONG dy)
{
	r->l += dx;
	r->r += dx;
	r->t += dy;
	r->b += dy;
}

static BOOL alr_overlap(const ALRRECT* a, const ALRRECT* b)
{
	return a->l < b->r && b->l < a->r && a->t < b->b && b->t < a->b;
}

/* gap between the projections on one axis (0 when they meet or overlap) */
static LONG alr_gap(LONG a0, LONG a1, LONG b0, LONG b1)
{
	if (a0 >= b1)
		return a0 - b1;
	if (b0 >= a1)
		return b0 - a1;
	return 0;
}

/* centers in units of u pixels (8 while the grid is on) */
static void alr_center(const ALRRECT* r, LONG u, LONG* x, LONG* y)
{
	*x = alr_floordiv(alr_floordiv(r->l, u) + alr_floordiv(r->r, u), 2);
	*y = alr_floordiv(alr_floordiv(r->t, u) + alr_floordiv(r->b, u), 2);
}

static BOOL alr_inside(LONG x, LONG y, const ALRRECT* r, LONG u)
{
	return alr_floordiv(r->l, u) <= x && x <= alr_floordiv(r->r, u)
		&& alr_floordiv(r->t, u) <= y && y <= alr_floordiv(r->b, u);
}

/* center of the bounding box of all rectangles */
static void alr_bbcenter(const ALRRECT* a, DWORD n, LONG u, LONG* x, LONG* y)
{
	ALRRECT bb = a[0];
	DWORD i;
	for (i = 1 ; i < n ; i++)
	{
		if (a[i].l < bb.l) bb.l = a[i].l;
		if (a[i].t < bb.t) bb.t = a[i].t;
		if (a[i].r > bb.r) bb.r = a[i].r;
		if (a[i].b > bb.b) bb.b = a[i].b;
	}
	alr_center(&bb, u, x, y);
}

/* push b out of a (they overlap); px, py: center of all; returns the axis (0 x, 1 y) */
static int alr_push(const ALRRECT* a, ALRRECT* b, LONG px, LONG py, LONG u)
{
	LONG ax, ay, bx, by, dx, dy, sx, sy, mx, my;
	BOOL deep, alongx;
	alr_center(a, u, &ax, &ay);
	alr_center(b, u, &bx, &by);
	dx = bx - ax;
	dy = by - ay;
	deep = alr_inside(ax, ay, b, u) || alr_inside(bx, by, a, u);
	sx = dx ? (dx > 0 ? 1 : -1) : (bx >= px ? 1 : -1);
	sy = dy ? (dy > 0 ? 1 : -1) : (by >= py ? 1 : -1);
	mx = sx > 0 ? a->r - b->l : b->r - a->l;
	my = sy > 0 ? a->b - b->t : b->b - a->t;
	alongx = deep ? alr_abs(dx) >= alr_abs(dy) : mx <= my;
	if (alongx)
		alr_offset(b, sx * mx, 0);
	else
		alr_offset(b, 0, sy * my);
	return alongx ? 0 : 1;
}

static void alr_overlaps(ALRRECT* a, DWORD n, LONG u)
{
	DWORD k, i, j;
	for (k = 0 ; k < K95_ALR_PUSHES ; k++)
	{
		BOOL found = FALSE;
		for (i = 0 ; i < n && !found ; i++)
			for (j = i + 1 ; j < n && !found ; j++)
				if (alr_overlap(&a[i], &a[j]))
				{
					LONG px, py, ix, iy, jx, jy, di, dj;
					ALRRECT nb = a[j];
					int axis;
					found = TRUE;
					alr_bbcenter(a, n, u, &px, &py);
					axis = alr_push(&a[i], &nb, px, py, u);
					alr_center(&a[i], u, &ix, &iy);
					alr_center(&a[j], u, &jx, &jy);
					di = axis ? alr_abs(iy - py) : alr_abs(ix - px);
					dj = axis ? alr_abs(jy - py) : alr_abs(jx - px);
					if (di > dj)
						alr_push(&a[j], &a[i], px, py, u);
					else
						a[j] = nb;
				}
		if (!found)
			break;
	}
}

/* move b straight (or diagonally) next to a; b overlapping a goes to the right of a */
static void alr_close(const ALRRECT* a, ALRRECT* b)
{
	LONG dx = 0, dy = 0;
	if (alr_overlap(a, b))
	{
		alr_offset(b, a->r - b->l, 0);
		return;
	}
	if (b->l > a->r)
		dx = a->r - b->l;
	else if (b->r < a->l)
		dx = a->l - b->r;
	if (b->t > a->b)
		dy = a->b - b->t;
	else if (b->b < a->t)
		dy = a->t - b->b;
	alr_offset(b, dx, dy);
}

/* a and b overlap and the center of one lies inside the other */
static BOOL alr_deep(const ALRRECT* a, const ALRRECT* b, LONG u)
{
	LONG ax, ay, bx, by;
	if (!alr_overlap(a, b))
		return FALSE;
	alr_center(a, u, &ax, &ay);
	alr_center(b, u, &bx, &by);
	return alr_inside(ax, ay, b, u) || alr_inside(bx, by, a, u);
}

/* candidate pair (placed order[k], not placed j): kind 0 touching, 1 facing, 2 other or overlapping */
typedef struct { int kind; LONG gap; DWORD k, j; } ALRCAND;

static int alr_candcmp(const ALRCAND* x, const ALRCAND* y)
{
	if (x->kind != y->kind)
		return x->kind < y->kind ? -1 : 1;
	if (x->gap != y->gap)
		return x->gap < y->gap ? -1 : 1;
	if (x->k != y->k)
		return x->k < y->k ? -1 : 1;
	if (x->j != y->j)
		return x->j < y->j ? -1 : 1;
	return 0;
}

static void alr_gaps(ALRRECT* a, DWORD n, LONG u)
{
	BYTE placed[K95_ALR_MAX];
	DWORD order[K95_ALR_MAX], np = 1, s = 0, k, j, m;
	LONG px, py, best = -1;
	memset(placed, 0, sizeof(placed));
	alr_bbcenter(a, n, u, &px, &py);
	for (k = 0 ; k < n ; k++)
	{
		LONG x, y, d;
		alr_center(&a[k], u, &x, &y);
		d = alr_abs(x - px) + alr_abs(y - py);
		if (best < 0 || d < best)
		{
			best = d;
			s = k;
		}
	}
	order[0] = s;
	placed[s] = 1;
	while (np < n)
	{
		ALRCAND first, last, c;
		ALRRECT nb;
		BOOL havefirst = FALSE, havelast = FALSE;
		/* the pairs in order of preference; a move that would leave the moved rectangle deep in another one
		   (placed or not) is skipped for the next pair; if every move does, the first is made */
		for (;;)
		{
			ALRCAND bc;
			BOOL have = FALSE, deep = FALSE;
			for (k = 0 ; k < np ; k++)
			{
				DWORD i = order[k];
				for (j = 0 ; j < n ; j++)
				{
					LONG gx, gy;
					if (placed[j])
						continue;
					gx = alr_gap(a[i].l, a[i].r, a[j].l, a[j].r);
					gy = alr_gap(a[i].t, a[i].b, a[j].t, a[j].b);
					if (alr_overlap(&a[i], &a[j]))
						c.kind = 2;
					else if (!gx && !gy)
						c.kind = 0;     /* touching */
					else if ((a[i].l < a[j].r && a[j].l < a[i].r) || (a[i].t < a[j].b && a[j].t < a[i].b))
						c.kind = 1;     /* facing: the x or the y ranges overlap */
					else
						c.kind = 2;
					c.gap = gx + gy;
					c.k = k;
					c.j = j;
					if (havelast && alr_candcmp(&c, &last) <= 0)
						continue;
					if (!have || alr_candcmp(&c, &bc) < 0)
					{
						bc = c;
						have = TRUE;
					}
				}
			}
			if (!have)
			{
				c = first;
				break;
			}
			if (!havefirst)
			{
				first = bc;
				havefirst = TRUE;
			}
			c = bc;
			nb = a[c.j];
			if (c.kind)
				alr_close(&a[order[c.k]], &nb);
			for (m = 0 ; m < n && !deep ; m++)
				if (m != c.j && alr_deep(&nb, &a[m], u))
					deep = TRUE;
			if (!deep)
				break;
			last = c;
			havelast = TRUE;
		}
		if (c.kind)
			alr_close(&a[order[c.k]], &a[c.j]);
		placed[c.j] = 1;
		order[np++] = c.j;
	}
}

K95API("USER32", BOOL, AlignRects, 16, (LPRECT rects, DWORD count, DWORD primary, DWORD flags))
{
	ALRRECT a[K95_ALR_MAX];
	DWORD i, n;
	LONG u, dx, dy;
	(void) primary;
	if (!count)
		return FALSE;
	if ((ULONG_PTR) rects < 0x10000)
		return TRUE;
	if (count > 0x07ffffff || IsBadWritePtr(rects, count * sizeof(RECT)))
		return FALSE;
	for (i = 0 ; i < count ; i += n)
	{
		DWORD k;
		n = count - i < K95_ALR_MAX ? count - i : K95_ALR_MAX;
		for (k = 0 ; k < n ; k++)
		{
			ALRRECT* r = &a[k];
			r->l = alr_s16(rects[i + k].left);
			r->t = alr_s16(rects[i + k].top);
			r->r = alr_s16(rects[i + k].right);
			r->b = alr_s16(rects[i + k].bottom);
			if (!(flags & 1))
			{
				LONG l = alr_floordiv(r->l + 3, 8) * 8, t = alr_floordiv(r->t + 3, 8) * 8;
				r->r = l + alr_floordiv(r->r - r->l, 8) * 8;
				r->b = t + alr_floordiv(r->b - r->t, 8) * 8;
				r->l = l;
				r->t = t;
			}
		}
		if (i == 0)
		{
			if (count <= K95_ALR_MAX && !(flags & 2))
			{
				u = (flags & 1) ? 1 : 8;
				alr_overlaps(a, n, u);
				if (!(flags & 4))
					alr_gaps(a, n, u);
			}
			dx = -a[0].l;
			dy = -a[0].t;
		}
		for (k = 0 ; k < n ; k++)
		{
			rects[i + k].left = alr_s16(a[k].l + dx);
			rects[i + k].top = alr_s16(a[k].t + dy);
			rects[i + k].right = alr_s16(a[k].r + dx);
			rects[i + k].bottom = alr_s16(a[k].b + dy);
		}
	}
	return TRUE;
}
