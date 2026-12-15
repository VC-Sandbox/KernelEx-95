/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USER32 AlignRects for Windows 95 (see k95.h): arranges the monitor rectangles of a multi-monitor layout (the
 *  display control panel's monitor picture) - AlignRects(rects, count, primary, flags), answer TRUE.
 *  Windows 98's USER32 export is a flat thunk into 16-bit USER.EXE code; Windows 95's USER.EXE has nothing of that
 *  kind to call (unlike DrawMenuBarTemp), and neither Wine (dlls/user32/misc.c) nor ReactOS
 *  (win32ss/user/user32/misc/stubs.c) implements it - both are stubs returning FALSE, and no other public source
 *  documents its rules. So the rules here are derived only from what Windows 98 SE answers (verify/k98stub.c, three
 *  layouts x flags 0..3; verify/k98alr.c measures many more):
 *
 *    flags bit 0 clear  every rectangle other than the primary one is moved onto an 8-pixel grid counted from the
 *                       primary rectangle's top-left corner (sizes are kept). 98 moved 100 -> 96, 700 -> 696,
 *                       900 -> 896: the nearest grid line, a value exactly between two lines goes to the lower one.
 *    flags bit 1 clear  overlaps are removed and gaps closed: the primary rectangle stays, the others are attached
 *                       one by one (nearest first) to the ones already placed, each by the smallest move (|dx| + |dy|)
 *                       that leaves it overlapping none of them and touching one: an overlapping rectangle is
 *                       pushed out to the nearer side, one that touches nothing slides straight to the nearest
 *                       edge (98: 600 -> 640 next to 0..640, 700 -> 640, 900 -> 800).
 *    the grid comes first, so a rectangle that is attached afterwards lands exactly on its neighbour's edge.
 *
 *  Not covered by the 98 measurements so far (verify/k98alr.c records them; this code makes a reasoned choice):
 *  the rounding rule itself (every value 98 rounded lies exactly halfway between two grid lines, so rounding down,
 *  truncating and "nearest, ties down" all give 98's three answers; [snap] decides it), the grid origin (the primary
 *  rectangle was always at 0,0), the order of grid and attaching (either order gives the same 12 answers), whether
 *  the move is the smallest |dx| + |dy| or along one axis only (98 only ever moved along one axis),
 *  which rectangle of several moves, ties between equal moves, whether touching at a corner counts as attached
 *  (here it does, so a rectangle diagonally away moves until the corners meet), flags bits 2.. (ignored), empty
 *  rectangles (left alone), coordinates beyond 16 bits (kept), negative grid values (rounded the same way, ties
 *  towards minus infinity) and NULL / count 0 / a primary index outside the array / an unwritable array (FALSE,
 *  ERROR_INVALID_PARAMETER). On success the last error is left alone, as on 98.
 */

#include "k95.h"
#include <string.h>

#define K95_ALR_GRID 8
#define K95_ALR_MAX 64     /* more rectangles than any machine has monitors: the rest are only snapped */

static LONG alr_floor_div(LONG a, LONG b)
{
	LONG q = a / b;
	if ((a % b) != 0 && ((a < 0) != (b < 0)))
		q--;
	return q;
}

/* nearest grid line relative to origin; exactly halfway goes to the lower line */
static LONG alr_snap(LONG v, LONG origin)
{
	return origin + alr_floor_div(v - origin + (K95_ALR_GRID / 2 - 1), K95_ALR_GRID) * K95_ALR_GRID;
}

static void alr_offset(RECT* r, LONG dx, LONG dy)
{
	r->left += dx;
	r->right += dx;
	r->top += dy;
	r->bottom += dy;
}

static BOOL alr_empty(const RECT* r)
{
	return r->right <= r->left || r->bottom <= r->top;
}

static BOOL alr_overlap(const RECT* a, const RECT* b)
{
	return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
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

static LONG alr_dist(const RECT* a, const RECT* b)
{
	return alr_gap(a->left, a->right, b->left, b->right) + alr_gap(a->top, a->bottom, b->top, b->bottom);
}

/* does r (not one of the placed rectangles) overlap or touch the placed ones? */
static void alr_test(const RECT* r, const RECT* rects, const BYTE* placed, DWORD n, DWORD self, BOOL* over, BOOL* touch)
{
	DWORD i;
	*over = *touch = FALSE;
	for (i = 0 ; i < n ; i++)
		if (placed[i] == 1 && i != self)
		{
			if (alr_overlap(r, &rects[i]))
				*over = TRUE;
			else if (alr_dist(r, &rects[i]) == 0)
				*touch = TRUE;
		}
}

/* the smallest move of rects[self] that leaves it overlapping none of the placed rectangles and touching at least
 * one of them (an edge or a corner): its left edge stays or goes against a placed rectangle's left or right side,
 * the same for its top edge; the first candidate wins a tie (staying, then right/left, then below/above). Moving it
 * right of the rightmost placed rectangle, level with the primary, always qualifies. */
static void alr_place(RECT* rects, const BYTE* placed, DWORD n, DWORD self, DWORD primary)
{
	RECT* r = &rects[self];
	LONG w = r->right - r->left, h = r->bottom - r->top, xs[2 * K95_ALR_MAX + 1], ys[2 * K95_ALR_MAX + 1];
	LONG bx = 0, by = 0, cost = -1, rightmost = rects[primary].right;
	DWORD nx = 0, ny = 0, i, j;
	xs[nx++] = r->left;
	ys[ny++] = r->top;
	for (i = 0 ; i < n ; i++)
		if (placed[i] == 1 && i != self)
		{
			xs[nx++] = rects[i].right;
			xs[nx++] = rects[i].left - w;
			ys[ny++] = rects[i].bottom;
			ys[ny++] = rects[i].top - h;
			if (rects[i].right > rightmost)
				rightmost = rects[i].right;
		}
	for (i = 0 ; i < nx ; i++)
		for (j = 0 ; j < ny ; j++)
		{
			LONG dx = xs[i] - r->left, dy = ys[j] - r->top, c = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
			RECT t;
			BOOL over, touch;
			if (cost >= 0 && c >= cost)
				continue;
			t = *r;
			alr_offset(&t, dx, dy);
			alr_test(&t, rects, placed, n, self, &over, &touch);
			if (!over && touch)
			{
				cost = c;
				bx = dx;
				by = dy;
			}
		}
	if (cost < 0)
	{
		bx = rightmost - r->left;
		by = rects[primary].top - r->top;
	}
	alr_offset(r, bx, by);
}

static void alr_arrange(RECT* rects, DWORD count, DWORD primary)
{
	BYTE placed[K95_ALR_MAX];
	DWORD n = count < K95_ALR_MAX ? count : K95_ALR_MAX, done, i, j;
	memset(placed, 0, sizeof(placed));
	placed[primary] = 1;
	for (done = 1 ; done < n ; done++)
	{
		DWORD best = n;
		LONG bd = 0;
		/* the unplaced rectangle nearest to the placed ones (lowest index on ties) */
		for (i = 0 ; i < n ; i++)
		{
			LONG d = -1;
			if (placed[i])
				continue;
			if (alr_empty(&rects[i]))
			{
				placed[i] = 2;      /* empty: left where it is, takes no part */
				continue;
			}
			for (j = 0 ; j < n ; j++)
				if (placed[j] == 1)
				{
					LONG dd = alr_dist(&rects[i], &rects[j]);
					if (d < 0 || dd < d)
						d = dd;
				}
			if (best == n || d < bd)
			{
				best = i;
				bd = d;
			}
		}
		if (best == n)
			break;
		alr_place(rects, placed, n, best, primary);
		placed[best] = 1;
	}
}

K95API("USER32", BOOL, AlignRects, 16, (LPRECT rects, DWORD count, DWORD primary, DWORD flags))
{
	DWORD i;
	if (!rects || !count || primary >= count || count > 0x07ffffff || IsBadWritePtr(rects, count * sizeof(RECT)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(flags & 1))
		for (i = 0 ; i < count ; i++)
			if (i != primary)
			{
				RECT* r = &rects[i];
				alr_offset(r, alr_snap(r->left, rects[primary].left) - r->left,
				           alr_snap(r->top, rects[primary].top) - r->top);
			}
	if (!(flags & 2) && primary < K95_ALR_MAX)
		alr_arrange(rects, count, primary);
	return TRUE;
}
