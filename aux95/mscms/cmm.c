/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  MSCMS.DLL for Windows 95: the colour matching module (CMM) behind CreateColorTransform,
 *  CreateMultiProfileTransform, TranslateColors, TranslateBitmapBits, CheckColors, CheckBitmapBits and
 *  CreateDeviceLinkProfile. KernelEx's own, written from the ICC specification (ICC.1:1998-09: matrix/TRC
 *  profiles, lut8 'mft1' and lut16 'mft2' tags, curv and the ICC.1:2001 parametric curves, the PCS encodings,
 *  the media-relative and ICC-absolute intents) - Windows 98 SE uses ICM32.DLL 2.0 (Linotype-Hell) here.
 *
 *  A transform is a chain of stages evaluated in double precision: each profile adds device -> PCS (A2Bn or the
 *  matrix/TRC or gray TRC model), PCS -> device (B2An or the inverse model), both for a profile in the middle
 *  (proofing), its A2B0 for a device link or an abstract profile; XYZ <-> Lab joins PCS of either kind. Curves are
 *  sampled into 4097-entry tables (with inverses) when the transform is made. TranslateColors evaluates the chain
 *  per colour with 16-bit results; TranslateBitmapBits uses a 33-point (3 channels) or 9-point (4 channels) grid
 *  of the chain with interpolation, or 256-entry tables for one channel.
 *  Measured against Windows 98 SE (verify/k98icm.c; 98's CMM under wine) and against Little CMS (wine's MSCMS):
 *  98 SE's CMM works with 8-bit precision inside (TranslateColors of sRGB -> sRGB gives 0x8080 for 0x8000), this
 *  one with 16 bits, so colours differ by up to about 1/255 from 98 SE's - on 98 SE the same transform gives
 *  different values with other profiles of the same colours too. Answers copied from 98 SE: the colour types
 *  given to TranslateColors are not looked at (the transform's spaces are used), CheckColors and CheckBitmapBits
 *  fail with -203 unless the transform was made with ENABLE_GAMUT_CHECKING, a bitmap format of another channel
 *  count fails with -209, one profile that is not a device link with -208; gamut answers are 0 (in gamut) to 255,
 *  from the last profile's gamt tag, else 255 when the colour had to be clipped; for a gray destination without
 *  gamt 98 SE gives the gray value, and so does this one.
 */
#include "mscms.h"
#include <string.h>

#define MAXCH 8
#define CURVE_N 4096                         /* curve tables have CURVE_N + 1 entries */

static const double d50[3] = { 0.9642, 1.0, 0.8249 };

/******************************** x87 helpers (no C library here) ********************************/

static double k_log2(double x)
{
	double r;
	__asm__ ("fld1\n\tfxch\n\tfyl2x" : "=t"(r) : "0"(x));
	return r;
}

static double k_exp2(double x)
{
	double i, f, r;
	__asm__ ("frndint" : "=t"(i) : "0"(x));
	f = x - i;
	__asm__ ("f2xm1" : "=t"(r) : "0"(f));
	r += 1;
	__asm__ ("fscale" : "=t"(r) : "0"(r), "u"(i));
	return r;
}

double k95_pow(double x, double y)
{
	if (x <= 0)
		return 0;
	if (y == 1)
		return x;
	return k_exp2(y * k_log2(x));
}

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static WORD to16(double v) { v = clamp01(v); return (WORD) (v * 65535 + 0.5); }
static BYTE to8(double v) { v = clamp01(v); return (BYTE) (v * 255 + 0.5); }
static double s15(const BYTE* p) { return (double) (LONG) be32(p) / 65536.0; }

/******************************** curves ********************************/

typedef struct { WORD f[CURVE_N + 1], inv[CURVE_N + 1]; } CURVE;

static double curve_eval(const WORD* t, double x)
{
	double p, fr;
	int i;
	x = clamp01(x);
	p = x * CURVE_N;
	i = (int) p;
	if (i >= CURVE_N)
		return t[CURVE_N] / 65535.0;
	fr = p - i;
	return (t[i] + (t[i + 1] - t[i]) * fr) / 65535.0;
}

/* the inverse of a sampled curve (increasing or decreasing; flat parts take their first point) */
static void curve_invert(CURVE* c)
{
	DWORD j;
	int up = c->f[CURVE_N] >= c->f[0];
	for (j = 0 ; j <= CURVE_N ; j++)
	{
		DWORD y = (j * 65535 + CURVE_N / 2) / CURVE_N, lo = 0, hi = CURVE_N, m;
		double x;
		/* the first index whose value reaches y */
		while (lo < hi)
		{
			m = (lo + hi) / 2;
			if (up ? c->f[m] < y : c->f[m] > y)
				lo = m + 1;
			else
				hi = m;
		}
		if (lo == 0)
			x = 0;
		else
		{
			double a = c->f[lo - 1], b = c->f[lo];
			x = (lo - 1 + (b != a ? (y - a) / (b - a) : 0)) / CURVE_N;
		}
		c->inv[j] = to16(x);
	}
}

/* a curv or para tag (len bytes at d) as a sampled curve; FALSE when it is neither */
static BOOL curve_from_tag(CURVE* c, const BYTE* d, DWORD len)
{
	DWORD i;
	if (len >= 12 && be32(d) == 'curv')
	{
		DWORD n = be32(d + 8);
		if (n > (len - 12) / 2)                 /* 2 * n can wrap */
			return FALSE;
		for (i = 0 ; i <= CURVE_N ; i++)
		{
			double x = (double) i / CURVE_N, y;
			if (n == 0)
				y = x;
			else if (n == 1)
				y = k95_pow(x, be16(d + 12) / 256.0);
			else
			{
				double p = x * (n - 1), fr;
				DWORD k = (DWORD) p;
				if (k >= n - 1)
					y = be16(d + 12 + 2 * (n - 1)) / 65535.0;
				else
				{
					fr = p - k;
					y = (be16(d + 12 + 2 * k) * (1 - fr) + be16(d + 14 + 2 * k) * fr) / 65535.0;
				}
			}
			c->f[i] = to16(y);
		}
	}
	else if (len >= 12 && be32(d) == 'para')
	{
		static const DWORD np[5] = { 1, 3, 4, 5, 7 };
		DWORD type = be16(d + 8);
		double g[7] = { 1, 1, 0, 0, 0, 0, 0 };
		if (type > 4 || len < 12 + 4 * np[type])
			return FALSE;
		for (i = 0 ; i < np[type] ; i++)
			g[i] = s15(d + 12 + 4 * i);
		for (i = 0 ; i <= CURVE_N ; i++)
		{
			double x = (double) i / CURVE_N, y;
			switch (type)
			{
			case 0: y = k95_pow(x, g[0]); break;
			/* a = 0 would divide by zero (a program may run with x87 exceptions unmasked): the curve is then
			 * its lower part, as in Little CMS */
			case 1: y = g[1] != 0 && x >= -g[2] / g[1] ? k95_pow(g[1] * x + g[2], g[0]) : 0; break;
			case 2: y = g[1] != 0 && x >= -g[2] / g[1] ? k95_pow(g[1] * x + g[2], g[0]) + g[3] : g[3]; break;
			case 3: y = x >= g[4] ? k95_pow(g[1] * x + g[2], g[0]) : g[3] * x; break;
			default: y = x >= g[4] ? k95_pow(g[1] * x + g[2], g[0]) + g[5] : g[3] * x + g[6]; break;
			}
			c->f[i] = to16(y);
		}
	}
	else
		return FALSE;
	curve_invert(c);
	return TRUE;
}

static void curve_identity(CURVE* c)
{
	DWORD i;
	for (i = 0 ; i <= CURVE_N ; i++)
		c->f[i] = c->inv[i] = (WORD) ((i * 65535 + CURVE_N / 2) / CURVE_N);
}

/******************************** stages ********************************/

enum { ST_CURVES, ST_MATRIX, ST_LUT, ST_XYZ2LAB, ST_LAB2XYZ, ST_SCALE, ST_GRAY2XYZ, ST_XYZ2GRAY, ST_GAMUT_CLIP };

/* PCS encodings of a LUT's PCS side */
enum { PCS_NONE, PCS_XYZ, PCS_LAB8, PCS_LAB16 };

typedef struct
{
	int type;
	DWORD in, out;
	CURVE* curves[MAXCH];                    /* ST_CURVES (inverse when inv) */
	BOOL inv;
	double m[12];                            /* ST_MATRIX: 3x3 and an offset; ST_SCALE: three factors */
	/* ST_LUT */
	BOOL lut16, use_matrix;
	DWORD grid, nin_tab, nout_tab;
	const BYTE* tab;                         /* the tag's bytes (kept in the transform) */
	const BYTE* in_tab;
	const BYTE* clut;
	const BYTE* out_tab;
	int pcs_in, pcs_out;                     /* the LUT's PCS encodings on either side */
} STAGE;

struct K95XFORM
{
	STAGE st[48];
	DWORD nst;
	DWORD in_ch, out_ch;                     /* channels of the first and last colour space */
	DWORD out_space;                         /* the last colour space signature */
	BOOL gamut;                              /* ENABLE_GAMUT_CHECKING */
	int gamut_stage;                         /* the stage before the last profile's PCS -> device part, or -1 */
	BOOL gray_out;                           /* the destination is a gray profile without gamt */
	STAGE gamt;                              /* the last profile's gamt LUT (type ST_LUT) when it has one */
	BOOL has_gamt;
	BYTE* copies[24];                        /* tag data copied from the profiles */
	DWORD ncopies;
	CURVE* curves[48];
	DWORD ncurves;
	/* bitmap tables, made on first use */
	WORD* grid3;                             /* 33^3 or 9^4 points, out_ch values each */
	DWORD grid_n;
	WORD* tab1;                              /* one input channel: 256 points */
	BYTE* gam3;                              /* gamut answers on the grid */
};

static DWORD space_channels(DWORD s)
{
	switch (s)
	{
	case 'GRAY': return 1;
	case 'CMYK': case '4CLR': return 4;
	case '2CLR': return 2;
	case '5CLR': return 5;
	case '6CLR': return 6;
	case '7CLR': return 7;
	case '8CLR': return 8;
	}
	return 3;
}

static double lut_in(const STAGE* s, DWORD c, double v)
{
	/* an input table: nin_tab entries, linear interpolation */
	double p = clamp01(v) * (s->nin_tab - 1), fr;
	DWORD k = (DWORD) p;
	const BYTE* t = s->in_tab + c * s->nin_tab * (s->lut16 ? 2 : 1);
	if (k >= s->nin_tab - 1)
		return (s->lut16 ? be16(t + 2 * (s->nin_tab - 1)) / 65535.0 : t[s->nin_tab - 1] / 255.0);
	fr = p - k;
	if (s->lut16)
		return (be16(t + 2 * k) * (1 - fr) + be16(t + 2 * k + 2) * fr) / 65535.0;
	return (t[k] * (1 - fr) + t[k + 1] * fr) / 255.0;
}

static double lut_out(const STAGE* s, DWORD c, double v)
{
	double p = clamp01(v) * (s->nout_tab - 1), fr;
	DWORD k = (DWORD) p;
	const BYTE* t = s->out_tab + c * s->nout_tab * (s->lut16 ? 2 : 1);
	if (k >= s->nout_tab - 1)
		return (s->lut16 ? be16(t + 2 * (s->nout_tab - 1)) / 65535.0 : t[s->nout_tab - 1] / 255.0);
	fr = p - k;
	if (s->lut16)
		return (be16(t + 2 * k) * (1 - fr) + be16(t + 2 * k + 2) * fr) / 65535.0;
	return (t[k] * (1 - fr) + t[k + 1] * fr) / 255.0;
}

static double clut_val(const STAGE* s, DWORD idx, DWORD o)
{
	return s->lut16 ? be16(s->clut + 2 * (idx * s->out + o)) / 65535.0 : s->clut[idx * s->out + o] / 255.0;
}

/* multilinear interpolation in the colour lookup table */
static void clut_eval(const STAGE* s, const double* in, double* out)
{
	DWORD base = 0, stride[MAXCH], i, o, corner, g = s->grid;
	double fr[MAXCH];
	DWORD lo[MAXCH];
	for (i = s->in, o = 1 ; i-- > 0 ; )
	{
		double p = clamp01(in[i]) * (g - 1);
		stride[i] = o;
		o *= g;
		lo[i] = (DWORD) p;
		if (lo[i] >= g - 1)
			lo[i] = g - 2;
		fr[i] = p - lo[i];
		base += lo[i] * stride[i];
	}
	for (o = 0 ; o < s->out ; o++)
		out[o] = 0;
	for (corner = 0 ; corner < (1u << s->in) ; corner++)
	{
		double w = 1;
		DWORD idx = base;
		for (i = 0 ; i < s->in ; i++)
			if (corner & (1 << i))
			{
				w *= fr[i];
				idx += stride[i];
			}
			else
				w *= 1 - fr[i];
		if (w == 0)
			continue;
		for (o = 0 ; o < s->out ; o++)
			out[o] += w * clut_val(s, idx, o);
	}
}

/* PCS values <-> the 0..1 values of a LUT (ICC.1 6.5.5/6.5.6/6.5.7: lut8 Lab 0..255 = L 0..100, a/b -128..127;
 * lut16 Lab 0..0xFF00 = L 0..100, 0x8000 = a/b 0; XYZ 0x8000 = 1.0) */
static void pcs_decode(int enc, const double* v, double* o)
{
	switch (enc)
	{
	case PCS_XYZ:
		o[0] = v[0] * 65535.0 / 32768.0; o[1] = v[1] * 65535.0 / 32768.0; o[2] = v[2] * 65535.0 / 32768.0;
		break;
	case PCS_LAB8:
		o[0] = v[0] * 100; o[1] = v[1] * 255 - 128; o[2] = v[2] * 255 - 128;
		break;
	case PCS_LAB16:
		o[0] = v[0] * 65535.0 / 65280.0 * 100; o[1] = v[1] * 65535.0 / 256.0 - 128; o[2] = v[2] * 65535.0 / 256.0 - 128;
		break;
	default:
		o[0] = v[0]; o[1] = v[1]; o[2] = v[2];
	}
}

static void pcs_encode(int enc, const double* v, double* o)
{
	switch (enc)
	{
	case PCS_XYZ:
		o[0] = v[0] * 32768.0 / 65535.0; o[1] = v[1] * 32768.0 / 65535.0; o[2] = v[2] * 32768.0 / 65535.0;
		break;
	case PCS_LAB8:
		o[0] = v[0] / 100; o[1] = (v[1] + 128) / 255; o[2] = (v[2] + 128) / 255;
		break;
	case PCS_LAB16:
		o[0] = v[0] / 100 * 65280.0 / 65535.0; o[1] = (v[1] + 128) * 256.0 / 65535.0; o[2] = (v[2] + 128) * 256.0 / 65535.0;
		break;
	default:
		o[0] = v[0]; o[1] = v[1]; o[2] = v[2];
	}
	o[0] = clamp01(o[0]); o[1] = clamp01(o[1]); o[2] = clamp01(o[2]);
}

static double lab_f(double t)
{
	return t > 216.0 / 24389.0 ? k95_pow(t, 1.0 / 3.0) : (24389.0 / 27.0 * t + 16) / 116;
}

static double lab_finv(double t)
{
	return t > 6.0 / 29.0 ? t * t * t : (116 * t - 16) * 27.0 / 24389.0;
}

static void xyz2lab(const double* x, double* l)
{
	double fx = lab_f(x[0] / d50[0]), fy = lab_f(x[1] / d50[1]), fz = lab_f(x[2] / d50[2]);
	l[0] = 116 * fy - 16;
	l[1] = 500 * (fx - fy);
	l[2] = 200 * (fy - fz);
}

static void lab2xyz(const double* l, double* x)
{
	double fy = (l[0] + 16) / 116, fx = fy + l[1] / 500, fz = fy - l[2] / 200;
	x[0] = d50[0] * lab_finv(fx);
	x[1] = d50[1] * lab_finv(fy);
	x[2] = d50[2] * lab_finv(fz);
}

static void stage_eval(BOOL* clipped, const STAGE* s, double* v)
{
	double t[MAXCH], u[MAXCH];
	DWORD i;
	switch (s->type)
	{
	case ST_CURVES:
		for (i = 0 ; i < s->in ; i++)
		{
			if (s->inv && (v[i] < -1.0 / 1024 || v[i] > 1 + 1.0 / 1024))
				*clipped = TRUE;
			v[i] = curve_eval(s->inv ? s->curves[i]->inv : s->curves[i]->f, v[i]);
		}
		break;
	case ST_MATRIX:
		for (i = 0 ; i < 3 ; i++)
			t[i] = s->m[3 * i] * v[0] + s->m[3 * i + 1] * v[1] + s->m[3 * i + 2] * v[2] + s->m[9 + i];
		v[0] = t[0]; v[1] = t[1]; v[2] = t[2];
		break;
	case ST_SCALE:
		v[0] *= s->m[0]; v[1] *= s->m[1]; v[2] *= s->m[2];
		break;
	case ST_XYZ2LAB:
		xyz2lab(v, t);
		v[0] = t[0]; v[1] = t[1]; v[2] = t[2];
		break;
	case ST_LAB2XYZ:
		lab2xyz(v, t);
		v[0] = t[0]; v[1] = t[1]; v[2] = t[2];
		break;
	case ST_GRAY2XYZ:
		t[0] = v[0];
		v[0] = t[0] * d50[0]; v[1] = t[0] * d50[1]; v[2] = t[0] * d50[2];
		break;
	case ST_XYZ2GRAY:
		break;                               /* Y is the gray value: v[1] -> v[0] below */
	case ST_LUT:
		if (s->pcs_in)
			pcs_encode(s->pcs_in, v, t);
		else
			for (i = 0 ; i < s->in ; i++)
				t[i] = clamp01(v[i]);
		if (s->use_matrix)
		{
			for (i = 0 ; i < 3 ; i++)
				u[i] = clamp01(s->m[3 * i] * t[0] + s->m[3 * i + 1] * t[1] + s->m[3 * i + 2] * t[2]);
			t[0] = u[0]; t[1] = u[1]; t[2] = u[2];
		}
		for (i = 0 ; i < s->in ; i++)
			t[i] = lut_in(s, i, t[i]);
		clut_eval(s, t, u);
		for (i = 0 ; i < s->out ; i++)
			u[i] = lut_out(s, i, u[i]);
		if (s->pcs_out)
			pcs_decode(s->pcs_out, u, v);
		else
			for (i = 0 ; i < s->out ; i++)
				v[i] = u[i];
		break;
	}
	if (s->type == ST_XYZ2GRAY)
		v[0] = v[1];
}

/* the whole chain; v holds the input (0..1 each) and receives the output */
static void eval(K95XFORM* x, double* v, BYTE* gamut)
{
	DWORD i;
	BOOL clipped = FALSE;
	for (i = 0 ; i < x->nst ; i++)
	{
		if (gamut && (int) i == x->gamut_stage && x->has_gamt)
		{
			double g[MAXCH];
			memcpy(g, v, sizeof(g));
			stage_eval(&clipped, &x->gamt, g);
			*gamut = to8(g[0]);
		}
		stage_eval(&clipped, &x->st[i], v);
	}
	if (gamut && !x->has_gamt)
		*gamut = x->gray_out ? to8(v[0]) : clipped ? 255 : 0;
}

/******************************** building a transform ********************************/

static STAGE* add(K95XFORM* x, int type, DWORD in, DWORD out)
{
	STAGE* s;
	if (x->nst >= sizeof(x->st) / sizeof(x->st[0]))
		return NULL;
	s = &x->st[x->nst++];
	memset(s, 0, sizeof(*s));
	s->type = type;
	s->in = in;
	s->out = out;
	return s;
}

static const BYTE* keep(K95XFORM* x, const BYTE* d, DWORD len)
{
	BYTE* c;
	if (x->ncopies >= sizeof(x->copies) / sizeof(x->copies[0]) || !(c = (BYTE*) k95_alloc(len)))
		return NULL;
	memcpy(c, d, len);
	x->copies[x->ncopies++] = c;
	return c;
}

static CURVE* new_curve(K95XFORM* x)
{
	CURVE* c;
	if (x->ncurves >= sizeof(x->curves) / sizeof(x->curves[0]) || !(c = (CURVE*) k95_alloc(sizeof(CURVE))))
		return NULL;
	x->curves[x->ncurves++] = c;
	return c;
}

/* a lut8/lut16 tag as a stage; pcs_in / pcs_out: is that side the PCS (of the profile's PCS kind) */
static BOOL lut_stage(K95XFORM* x, STAGE* s, const K95PROF* p, DWORD sig, BOOL pcs_in, BOOL pcs_out)
{
	DWORD len, n, i, pts;
	const BYTE* d = k95_prof_tag_data(p, sig, &len);
	BOOL xyz = be32(p->data + 20) == 'XYZ ';
	if (!d || len < 48)
		return FALSE;
	memset(s, 0, sizeof(*s));
	s->type = ST_LUT;
	if (be32(d) == 'mft2')
		s->lut16 = TRUE;
	else if (be32(d) != 'mft1')
		return FALSE;
	s->in = d[8];
	s->out = d[9];
	s->grid = d[10];
	if (!s->in || s->in > MAXCH || !s->out || s->out > MAXCH || s->grid < 2)
		return FALSE;
	for (i = 0 ; i < 9 ; i++)
		s->m[i] = s15(d + 12 + 4 * i);
	if (s->lut16)
	{
		if (len < 52)
			return FALSE;
		s->nin_tab = be16(d + 48);
		s->nout_tab = be16(d + 50);
		n = 52;
	}
	else
	{
		s->nin_tab = s->nout_tab = 256;
		n = 48;
	}
	if (s->nin_tab < 2 || s->nout_tab < 2 || (pcs_in && s->in != 3) || (pcs_out && s->out != 3))
		return FALSE;
	for (pts = 1, i = 0 ; i < s->in ; i++)
		if ((pts *= s->grid) > 0x1000000)       /* checked each step: 255^8 wraps a DWORD */
			return FALSE;
	if (len < n + (s->in * s->nin_tab + pts * s->out + s->out * s->nout_tab) * (s->lut16 ? 2 : 1))
		return FALSE;
	if (!(d = keep(x, d, len)))
		return FALSE;
	s->tab = d;
	s->in_tab = d + n;
	s->clut = s->in_tab + s->in * s->nin_tab * (s->lut16 ? 2 : 1);
	s->out_tab = s->clut + pts * s->out * (s->lut16 ? 2 : 1);
	s->pcs_in = pcs_in ? (xyz ? PCS_XYZ : s->lut16 ? PCS_LAB16 : PCS_LAB8) : PCS_NONE;
	s->pcs_out = pcs_out ? (xyz ? PCS_XYZ : s->lut16 ? PCS_LAB16 : PCS_LAB8) : PCS_NONE;
	/* the matrix applies to XYZ input only (ICC.1 6.5.6) */
	s->use_matrix = s->in == 3 && s->pcs_in == PCS_XYZ;
	return TRUE;
}

static BOOL add_lut(K95XFORM* x, const K95PROF* p, DWORD sig, BOOL pcs_in, BOOL pcs_out)
{
	STAGE* s = add(x, ST_LUT, 0, 0);
	if (!s || !lut_stage(x, s, p, sig, pcs_in, pcs_out))
		return FALSE;
	return TRUE;
}

static BOOL tag_curve(K95XFORM* x, const K95PROF* p, DWORD sig, CURVE** out)
{
	DWORD len;
	const BYTE* d = k95_prof_tag_data(p, sig, &len);
	CURVE* c;
	if (!d || !(c = new_curve(x)) || !curve_from_tag(c, d, len))
		return FALSE;
	*out = c;
	return TRUE;
}

static BOOL tag_xyz(const K95PROF* p, DWORD sig, double* v)
{
	DWORD len;
	const BYTE* d = k95_prof_tag_data(p, sig, &len);
	if (!d || len < 20 || be32(d) != 'XYZ ')
		return FALSE;
	v[0] = s15(d + 8); v[1] = s15(d + 12); v[2] = s15(d + 16);
	return TRUE;
}

static BOOL invert3(const double* m, double* r)
{
	double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
	if (det > -1e-12 && det < 1e-12)
		return FALSE;
	r[0] = (m[4] * m[8] - m[5] * m[7]) / det;
	r[1] = (m[2] * m[7] - m[1] * m[8]) / det;
	r[2] = (m[1] * m[5] - m[2] * m[4]) / det;
	r[3] = (m[5] * m[6] - m[3] * m[8]) / det;
	r[4] = (m[0] * m[8] - m[2] * m[6]) / det;
	r[5] = (m[2] * m[3] - m[0] * m[5]) / det;
	r[6] = (m[3] * m[7] - m[4] * m[6]) / det;
	r[7] = (m[1] * m[6] - m[0] * m[7]) / det;
	r[8] = (m[0] * m[4] - m[1] * m[3]) / det;
	return TRUE;
}

static BOOL is_matrix(const K95PROF* p)
{
	K95TAG t;
	return be32(p->data + 16) == 'RGB ' && k95_prof_tag(p, 'rXYZ', &t) && k95_prof_tag(p, 'gXYZ', &t)
	       && k95_prof_tag(p, 'bXYZ', &t) && k95_prof_tag(p, 'rTRC', &t) && k95_prof_tag(p, 'gTRC', &t)
	       && k95_prof_tag(p, 'bTRC', &t);
}

static BOOL is_gray(const K95PROF* p)
{
	K95TAG t;
	return be32(p->data + 16) == 'GRAY' && k95_prof_tag(p, 'kTRC', &t);
}

/* the LUT tag of an intent, falling back to the perceptual one */
static DWORD lut_tag(const K95PROF* p, BOOL a2b, DWORD intent)
{
	K95TAG t;
	DWORD n = intent == INTENT_SATURATION ? 2 : intent == INTENT_PERCEPTUAL || intent > 3 ? 0 : 1;
	DWORD sig = (a2b ? 'A2B0' : 'B2A0') + n;
	if (k95_prof_tag(p, sig, &t))
		return sig;
	sig = a2b ? 'A2B0' : 'B2A0';
	return k95_prof_tag(p, sig, &t) ? sig : 0;
}

/* the PCS the chain is in: 'XYZ ' or 'Lab ' (as values, XYZ with Y 1 = D50 white, Lab as L*a*b*) */
static BOOL to_pcs(K95XFORM* x, DWORD* cur, DWORD want)
{
	if (*cur == want)
		return TRUE;
	if (*cur == 'XYZ ' && want == 'Lab ')
		return add(x, ST_XYZ2LAB, 3, 3) != NULL && (*cur = want);
	if (*cur == 'Lab ' && want == 'XYZ ')
		return add(x, ST_LAB2XYZ, 3, 3) != NULL && (*cur = want);
	return FALSE;
}

/* media white point scaling for the absolute intent: XYZ * wtpt / D50 (or back) */
static BOOL abs_scale(K95XFORM* x, const K95PROF* p, DWORD* cur, BOOL to_abs)
{
	double w[3];
	STAGE* s;
	if (!tag_xyz(p, 'wtpt', w) || w[0] <= 0 || w[1] <= 0 || w[2] <= 0)
		return TRUE;
	if (!to_pcs(x, cur, 'XYZ ') || !(s = add(x, ST_SCALE, 3, 3)))
		return FALSE;
	s->m[0] = to_abs ? w[0] / d50[0] : d50[0] / w[0];
	s->m[1] = to_abs ? w[1] / d50[1] : d50[1] / w[1];
	s->m[2] = to_abs ? w[2] / d50[2] : d50[2] / w[2];
	return TRUE;
}

/* device -> PCS; *cur receives the PCS */
static BOOL dev_to_pcs(K95XFORM* x, const K95PROF* p, DWORD intent, DWORD* cur)
{
	DWORD sig = lut_tag(p, TRUE, intent), pcs = be32(p->data + 20);
	if (pcs != 'XYZ ' && pcs != 'Lab ')
		return FALSE;
	if (sig)
	{
		if (!add_lut(x, p, sig, FALSE, TRUE))
			return FALSE;
		*cur = pcs;
	}
	else if (is_matrix(p))
	{
		STAGE* s = add(x, ST_CURVES, 3, 3);
		double c[9];
		DWORD i;
		if (!s || !tag_curve(x, p, 'rTRC', &s->curves[0]) || !tag_curve(x, p, 'gTRC', &s->curves[1])
		    || !tag_curve(x, p, 'bTRC', &s->curves[2]) || !tag_xyz(p, 'rXYZ', c) || !tag_xyz(p, 'gXYZ', c + 3)
		    || !tag_xyz(p, 'bXYZ', c + 6) || !(s = add(x, ST_MATRIX, 3, 3)))
			return FALSE;
		for (i = 0 ; i < 3 ; i++)
		{
			s->m[3 * i] = c[i]; s->m[3 * i + 1] = c[3 + i]; s->m[3 * i + 2] = c[6 + i];
		}
		*cur = 'XYZ ';
	}
	else if (is_gray(p))
	{
		STAGE* s = add(x, ST_CURVES, 1, 1);
		if (!s || !tag_curve(x, p, 'kTRC', &s->curves[0]) || !add(x, ST_GRAY2XYZ, 1, 3))
			return FALSE;
		*cur = 'XYZ ';
	}
	else
		return FALSE;
	if (intent == INTENT_ABSOLUTE_COLORIMETRIC)
		return abs_scale(x, p, cur, TRUE);
	return TRUE;
}

/* PCS -> device */
static BOOL pcs_to_dev(K95XFORM* x, const K95PROF* p, DWORD intent, DWORD* cur)
{
	DWORD sig = lut_tag(p, FALSE, intent), pcs = be32(p->data + 20);
	if (pcs != 'XYZ ' && pcs != 'Lab ')
		return FALSE;
	if (intent == INTENT_ABSOLUTE_COLORIMETRIC && !abs_scale(x, p, cur, FALSE))
		return FALSE;
	if (sig)
	{
		if (!to_pcs(x, cur, pcs) || !add_lut(x, p, sig, TRUE, FALSE))
			return FALSE;
	}
	else if (is_matrix(p))
	{
		STAGE* s;
		double c[9], m[9];
		DWORD i;
		if (!to_pcs(x, cur, 'XYZ ') || !tag_xyz(p, 'rXYZ', c) || !tag_xyz(p, 'gXYZ', c + 3) || !tag_xyz(p, 'bXYZ', c + 6))
			return FALSE;
		for (i = 0 ; i < 3 ; i++)
		{
			m[3 * i] = c[i]; m[3 * i + 1] = c[3 + i]; m[3 * i + 2] = c[6 + i];
		}
		if (!(s = add(x, ST_MATRIX, 3, 3)) || !invert3(m, s->m))
			return FALSE;
		if (!(s = add(x, ST_CURVES, 3, 3)) || !tag_curve(x, p, 'rTRC', &s->curves[0])
		    || !tag_curve(x, p, 'gTRC', &s->curves[1]) || !tag_curve(x, p, 'bTRC', &s->curves[2]))
			return FALSE;
		s->inv = TRUE;
	}
	else if (is_gray(p))
	{
		STAGE* s;
		if (!to_pcs(x, cur, 'XYZ ') || !add(x, ST_XYZ2GRAY, 3, 1) || !(s = add(x, ST_CURVES, 1, 1))
		    || !tag_curve(x, p, 'kTRC', &s->curves[0]))
			return FALSE;
		s->inv = TRUE;
	}
	else
		return FALSE;
	*cur = be32(p->data + 16);
	return TRUE;
}

void k95_cmm_delete(K95XFORM* x)
{
	DWORD i;
	if (!x)
		return;
	for (i = 0 ; i < x->ncopies ; i++)
		k95_free(x->copies[i]);
	for (i = 0 ; i < x->ncurves ; i++)
		k95_free(x->curves[i]);
	k95_free(x->grid3);
	k95_free(x->tab1);
	k95_free(x->gam3);
	k95_free(x);
}

K95XFORM* k95_cmm_create(K95PROF** profs, DWORD n, const DWORD* intents, DWORD ni, DWORD flags, DWORD* err)
{
	K95XFORM* x = (K95XFORM*) k95_alloc(sizeof(K95XFORM));
	DWORD i, cur = 0, cls, intent = 0;
	BOOL ok = TRUE;
	if (!x)
	{
		*err = ERROR_NOT_ENOUGH_MEMORY;
		return NULL;
	}
	x->gamut_stage = -1;
	for (i = 0 ; i < n ; i++)
		if (!k95_prof_header_ok(profs[i]))
		{
			*err = ERROR_INVALID_PROFILE;
			k95_free(x);
			return NULL;
		}
	cls = be32(profs[0]->data + 12);
	if (n == 1 && cls != 'link')
	{
		*err = K95_ERR_ONE_PROFILE;
		k95_free(x);
		return NULL;
	}
	x->in_ch = space_channels(be32(profs[0]->data + 16));
	for (i = 0 ; ok && i < n ; i++)
	{
		const K95PROF* p = profs[i];
		intent = intents[i < ni ? i : ni - 1];
		cls = be32(p->data + 12);
		if (!k95_required_tags(p))
			ok = FALSE;
		else if (cls == 'link')
		{
			/* device -> device; only first, or after a device space of the link's input */
			if (i > 0 && cur != be32(p->data + 16))
				ok = FALSE;
			else
				ok = add_lut(x, p, 'A2B0', FALSE, FALSE);
			cur = be32(p->data + 20);
		}
		else if (cls == 'abst')
		{
			DWORD pcs = be32(p->data + 20);
			if (i == 0)
				cur = pcs;
			ok = to_pcs(x, &cur, pcs) && add_lut(x, p, 'A2B0', TRUE, TRUE);
		}
		else if (i == 0)
			ok = dev_to_pcs(x, p, intent, &cur);
		else
		{
			if (i == n - 1)
			{
				x->gamut_stage = x->nst;
				if (k95_prof_tag_data(p, 'gamt', &cls))
				{
					DWORD pcs = be32(p->data + 20);
					ok = to_pcs(x, &cur, pcs) && lut_stage(x, &x->gamt, p, 'gamt', TRUE, FALSE);
					x->has_gamt = ok;
					x->gamut_stage = x->nst;
				}
				else
					x->gray_out = is_gray(p);
			}
			if (ok)
				ok = pcs_to_dev(x, p, intent, &cur);
			/* a profile in the middle goes back to the PCS with the next profile's intent (proofing: the
			 * target is rendered to the destination with that one) */
			if (ok && i < n - 1)
				ok = dev_to_pcs(x, p, intents[i + 1 < ni ? i + 1 : ni - 1], &cur);
		}
	}
	if (!ok)
	{
		*err = K95_ERR_BAD_LUT;
		k95_cmm_delete(x);
		return NULL;
	}
	x->out_space = cur;
	/* measured: gamut checks need a gamt tag, a matrix/TRC or a gray destination; others fail with -203 */
	if (n > 1 && !x->has_gamt && !x->gray_out && !is_matrix(profs[n - 1]))
		flags &= ~ENABLE_GAMUT_CHECKING;
	x->out_ch = cur == 'XYZ ' || cur == 'Lab ' ? 3 : space_channels(cur);
	x->gamut = (flags & ENABLE_GAMUT_CHECKING) != 0;
	return x;
}

DWORD k95_cmm_in_channels(const K95XFORM* x) { return x->in_ch; }
DWORD k95_cmm_out_channels(const K95XFORM* x) { return x->out_ch; }

/******************************** colours ********************************/

static void color_in(const K95XFORM* x, const COLOR* c, double* v)
{
	DWORD i;
	if (x->in_ch > 4)
		for (i = 0 ; i < x->in_ch ; i++)
			v[i] = c->hifi.channel[i] / 255.0;
	else
		for (i = 0 ; i < x->in_ch ; i++)
			v[i] = ((const WORD*) c)[i] / 65535.0;
}

/* a PCS result in the ICC 16-bit encodings (XYZ 0x8000 = 1.0, Lab 0xFF00 = L 100, 0x8000 = a/b 0) */
static void color_out(const K95XFORM* x, const double* v, COLOR* c)
{
	DWORD i;
	double e[3];
	memset(c, 0, sizeof(*c));
	if (x->out_space == 'XYZ ' || x->out_space == 'Lab ')
	{
		pcs_encode(x->out_space == 'XYZ ' ? PCS_XYZ : PCS_LAB16, v, e);
		for (i = 0 ; i < 3 ; i++)
			((WORD*) c)[i] = to16(e[i]);
	}
	else if (x->out_ch > 4)
		for (i = 0 ; i < x->out_ch ; i++)
			c->hifi.channel[i] = to8(v[i]);
	else
		for (i = 0 ; i < x->out_ch ; i++)
			((WORD*) c)[i] = to16(v[i]);
}

BOOL k95_cmm_translate(K95XFORM* x, const COLOR* in, DWORD n, COLOR* out)
{
	DWORD i;
	double v[MAXCH];
	for (i = 0 ; i < n ; i++)
	{
		memset(v, 0, sizeof(v));
		color_in(x, in + i, v);
		eval(x, v, NULL);
		color_out(x, v, out + i);
	}
	return TRUE;
}

BOOL k95_cmm_check(K95XFORM* x, const COLOR* in, DWORD n, BYTE* result)
{
	DWORD i;
	double v[MAXCH];
	if (!x->gamut)
	{
		SetLastError(K95_ERR_NO_GAMUT);
		return FALSE;
	}
	for (i = 0 ; i < n ; i++)
	{
		memset(v, 0, sizeof(v));
		color_in(x, in + i, v);
		eval(x, v, result + i);
	}
	return TRUE;
}

/******************************** bitmaps ********************************/

/* bytes per pixel and channels of a format; 0 when unknown */
static DWORD fmt_info(BMFORMAT f, DWORD* ch)
{
	switch (f)
	{
	case BM_x555RGB: case BM_565RGB: case BM_x555XYZ: case BM_x555Yxy: case BM_x555Lab: case BM_x555G3CH:
		*ch = 3; return 2;
	case BM_RGBTRIPLETS: case BM_BGRTRIPLETS: case BM_XYZTRIPLETS: case BM_YxyTRIPLETS: case BM_LabTRIPLETS:
	case BM_G3CHTRIPLETS:
		*ch = 3; return 3;
	case BM_xRGBQUADS: case BM_xBGRQUADS: case BM_xG3CHQUADS: case BM_10b_RGB: case BM_10b_XYZ: case BM_10b_Yxy:
	case BM_10b_Lab: case BM_10b_G3CH:
		*ch = 3; return 4;
	case BM_CMYKQUADS: case BM_KYMCQUADS:
		*ch = 4; return 4;
	case BM_16b_RGB: case BM_16b_XYZ: case BM_16b_Yxy: case BM_16b_Lab: case BM_16b_G3CH:
		*ch = 3; return 6;
	case BM_GRAY: *ch = 1; return 1;
	case BM_16b_GRAY: *ch = 1; return 2;
	case BM_5CHANNEL: *ch = 5; return 5;
	case BM_6CHANNEL: *ch = 6; return 6;
	case BM_7CHANNEL: *ch = 7; return 7;
	case BM_8CHANNEL: *ch = 8; return 8;
	default: *ch = 0; return 0;
	}
}

/* one pixel as 16-bit channel values. The names give the channels from the most significant byte of the pixel
 * read as a little-endian number (Wine's mapping; measured on 98 SE with verify/k98icm.c: BM_RGBTRIPLETS is
 * blue, green, red in memory like a DIB, BM_xRGBQUADS blue, green, red, unused - left as it is when written,
 * BM_10b_RGB blue in the low ten bits); CMYKQUADS and KYMCQUADS follow the same rule */
static void px_read(BMFORMAT f, const BYTE* p, WORD* c)
{
	DWORD v, i;
	switch (f)
	{
	case BM_x555RGB: case BM_x555XYZ: case BM_x555Yxy: case BM_x555Lab: case BM_x555G3CH:
		v = p[0] | p[1] << 8;
		c[0] = (WORD) (((v >> 10) & 31) * 65535 / 31); c[1] = (WORD) (((v >> 5) & 31) * 65535 / 31);
		c[2] = (WORD) ((v & 31) * 65535 / 31);
		break;
	case BM_565RGB:
		v = p[0] | p[1] << 8;
		c[0] = (WORD) (((v >> 11) & 31) * 65535 / 31); c[1] = (WORD) (((v >> 5) & 63) * 65535 / 63);
		c[2] = (WORD) ((v & 31) * 65535 / 31);
		break;
	case BM_RGBTRIPLETS: case BM_xRGBQUADS: case BM_XYZTRIPLETS: case BM_YxyTRIPLETS: case BM_LabTRIPLETS:
	case BM_G3CHTRIPLETS: case BM_xG3CHQUADS:
		c[0] = p[2] * 257; c[1] = p[1] * 257; c[2] = p[0] * 257;
		break;
	case BM_BGRTRIPLETS: case BM_xBGRQUADS:
		c[0] = p[0] * 257; c[1] = p[1] * 257; c[2] = p[2] * 257;
		break;
	case BM_10b_RGB: case BM_10b_XYZ: case BM_10b_Yxy: case BM_10b_Lab: case BM_10b_G3CH:
		v = p[0] | p[1] << 8 | p[2] << 16 | (DWORD) p[3] << 24;
		c[0] = (WORD) (((v >> 20) & 1023) * 65535 / 1023); c[1] = (WORD) (((v >> 10) & 1023) * 65535 / 1023);
		c[2] = (WORD) ((v & 1023) * 65535 / 1023);
		break;
	case BM_16b_RGB: case BM_16b_XYZ: case BM_16b_Yxy: case BM_16b_Lab: case BM_16b_G3CH:
		c[0] = (WORD) (p[4] | p[5] << 8); c[1] = (WORD) (p[2] | p[3] << 8); c[2] = (WORD) (p[0] | p[1] << 8);
		break;
	case BM_CMYKQUADS:
		c[0] = p[3] * 257; c[1] = p[2] * 257; c[2] = p[1] * 257; c[3] = p[0] * 257;
		break;
	case BM_16b_GRAY:
		c[0] = (WORD) (p[0] | p[1] << 8);
		break;
	default:                                 /* KYMCQUADS, GRAY, the n-channel formats: in memory order */
		{
			DWORD ch;
			fmt_info(f, &ch);
			for (i = 0 ; i < ch ; i++)
				c[i] = p[i] * 257;
		}
	}
}

static void px_write(BMFORMAT f, BYTE* p, const WORD* c)
{
	DWORD v, i;
	switch (f)
	{
	case BM_x555RGB: case BM_x555XYZ: case BM_x555Yxy: case BM_x555Lab: case BM_x555G3CH:
		v = (c[0] * 31 + 32767) / 65535 << 10 | (c[1] * 31 + 32767) / 65535 << 5 | (c[2] * 31 + 32767) / 65535;
		p[0] = (BYTE) v; p[1] = (BYTE) (v >> 8);
		break;
	case BM_565RGB:
		v = (c[0] * 31 + 32767) / 65535 << 11 | (c[1] * 63 + 32767) / 65535 << 5 | (c[2] * 31 + 32767) / 65535;
		p[0] = (BYTE) v; p[1] = (BYTE) (v >> 8);
		break;
	case BM_RGBTRIPLETS: case BM_xRGBQUADS: case BM_XYZTRIPLETS: case BM_YxyTRIPLETS: case BM_LabTRIPLETS:
	case BM_G3CHTRIPLETS: case BM_xG3CHQUADS:
		p[2] = (BYTE) ((c[0] + 128) / 257); p[1] = (BYTE) ((c[1] + 128) / 257); p[0] = (BYTE) ((c[2] + 128) / 257);
		break;
	case BM_BGRTRIPLETS: case BM_xBGRQUADS:
		p[0] = (BYTE) ((c[0] + 128) / 257); p[1] = (BYTE) ((c[1] + 128) / 257); p[2] = (BYTE) ((c[2] + 128) / 257);
		break;
	case BM_10b_RGB: case BM_10b_XYZ: case BM_10b_Yxy: case BM_10b_Lab: case BM_10b_G3CH:
		v = (c[0] * 1023 + 32767) / 65535 << 20 | (c[1] * 1023 + 32767) / 65535 << 10 | (c[2] * 1023 + 32767) / 65535;
		p[0] = (BYTE) v; p[1] = (BYTE) (v >> 8); p[2] = (BYTE) (v >> 16); p[3] = (BYTE) (v >> 24);
		break;
	case BM_16b_RGB: case BM_16b_XYZ: case BM_16b_Yxy: case BM_16b_Lab: case BM_16b_G3CH:
		p[4] = (BYTE) c[0]; p[5] = (BYTE) (c[0] >> 8); p[2] = (BYTE) c[1]; p[3] = (BYTE) (c[1] >> 8);
		p[0] = (BYTE) c[2]; p[1] = (BYTE) (c[2] >> 8);
		break;
	case BM_CMYKQUADS:
		p[3] = (BYTE) ((c[0] + 128) / 257); p[2] = (BYTE) ((c[1] + 128) / 257); p[1] = (BYTE) ((c[2] + 128) / 257);
		p[0] = (BYTE) ((c[3] + 128) / 257);
		break;
	case BM_16b_GRAY:
		p[0] = (BYTE) c[0]; p[1] = (BYTE) (c[0] >> 8);
		break;
	default:
		{
			DWORD ch;
			fmt_info(f, &ch);
			for (i = 0 ; i < ch ; i++)
				p[i] = (BYTE) ((c[i] + 128) / 257);
		}
	}
}

/* the grid of the chain for 3 or 4 input channels (with gamut answers), or 256 points for one */
static BOOL make_grid(K95XFORM* x)
{
	DWORD g = x->in_ch == 3 ? 33 : x->in_ch == 4 ? 9 : 256, pts = 1, i, k, o;
	double v[MAXCH];
	WORD* grid;
	BYTE* gam;
	/* made once under the lock and published complete: other threads may translate with this transform */
	k95_lock();
	if (x->grid3)
	{
		k95_unlock();
		return TRUE;
	}
	for (i = 0 ; i < x->in_ch ; i++)
		pts *= g;
	if (x->in_ch == 1)
		pts = 256;
	grid = (WORD*) k95_alloc(pts * x->out_ch * sizeof(WORD));
	gam = (BYTE*) k95_alloc(pts);
	if (!grid || !gam)
	{
		k95_free(grid);
		k95_free(gam);
		k95_unlock();
		return FALSE;
	}
	for (k = 0 ; k < pts ; k++)
	{
		DWORD r = k;
		memset(v, 0, sizeof(v));
		for (i = x->in_ch ; i-- > 0 ; )
		{
			v[i] = (double) (r % g) / (g - 1);
			r /= g;
		}
		eval(x, v, gam + k);
		if (x->out_space == 'XYZ ' || x->out_space == 'Lab ')
		{
			double e[3];
			pcs_encode(x->out_space == 'XYZ ' ? PCS_XYZ : PCS_LAB16, v, e);
			memcpy(v, e, sizeof(e));
		}
		for (o = 0 ; o < x->out_ch ; o++)
			grid[k * x->out_ch + o] = to16(v[o]);
	}
	x->grid_n = g;
	x->gam3 = gam;
	x->grid3 = grid;
	k95_unlock();
	return TRUE;
}

/* a pixel through the grid: tetrahedral interpolation for 3 channels, multilinear for 4, the table for 1 */
static void grid_px(K95XFORM* x, const WORD* in, WORD* out, BYTE* gam)
{
	DWORD g = x->grid_n, o, oc = x->out_ch;
	if (x->in_ch == 1)
	{
		DWORD k = (in[0] + 128) / 257;
		for (o = 0 ; o < oc ; o++)
			out[o] = x->grid3[k * oc + o];
		*gam = x->gam3[k];
		return;
	}
	if (x->in_ch == 3)
	{
		DWORD i0[3], f[3], b, s0, s1, s2, c1, c2;
		const WORD* t = x->grid3;
		DWORD i;
		for (i = 0 ; i < 3 ; i++)
		{
			DWORD p = in[i] * (g - 1);          /* in 1/65535 grid steps */
			i0[i] = p / 65535;
			f[i] = p % 65535;
			if (i0[i] >= g - 1)
			{
				i0[i] = g - 2;
				f[i] = 65535;
			}
		}
		s0 = g * g; s1 = g; s2 = 1;
		b = i0[0] * s0 + i0[1] * s1 + i0[2] * s2;
		/* the tetrahedron of the cube: order the fractions */
		{
			DWORD a = 0, m = 1, z = 2, tmp;
			DWORD st[3] = { s0, s1, s2 };
			if (f[a] < f[m]) { tmp = a; a = m; m = tmp; }
			if (f[m] < f[z]) { tmp = m; m = z; z = tmp; }
			if (f[a] < f[m]) { tmp = a; a = m; m = tmp; }
			c1 = b + st[a];
			c2 = c1 + st[m];
			for (o = 0 ; o < oc ; o++)
			{
				long v0 = t[b * oc + o], v1 = t[c1 * oc + o], v2 = t[c2 * oc + o], v3 = t[(c2 + st[z]) * oc + o];
				long long r = (long long) v0 * 65535 + (long long) (v1 - v0) * f[a] + (long long) (v2 - v1) * f[m]
				              + (long long) (v3 - v2) * f[z];
				r = (r + 32767) / 65535;
				out[o] = (WORD) (r < 0 ? 0 : r > 65535 ? 65535 : r);
			}
			*gam = x->gam3[(f[a] > 32767 ? c1 : b) + 0];
			if (f[m] > 32767)
				*gam = x->gam3[c2];
		}
		return;
	}
	{
		/* 4 channels (and more: the nearest point of the first four) */
		DWORD i0[4], f[4], corner, i, st[4];
		double acc[MAXCH];
		st[3] = 1; st[2] = g; st[1] = g * g; st[0] = g * g * g;
		for (i = 0 ; i < 4 ; i++)
		{
			DWORD p = in[i] * (g - 1);
			i0[i] = p / 65535;
			f[i] = p % 65535;
			if (i0[i] >= g - 1)
			{
				i0[i] = g - 2;
				f[i] = 65535;
			}
		}
		for (o = 0 ; o < oc ; o++)
			acc[o] = 0;
		for (corner = 0 ; corner < 16 ; corner++)
		{
			double w = 1;
			DWORD idx = 0;
			for (i = 0 ; i < 4 ; i++)
			{
				DWORD bit = corner >> i & 1;
				w *= bit ? f[i] / 65535.0 : 1 - f[i] / 65535.0;
				idx += (i0[i] + bit) * st[i];
			}
			for (o = 0 ; o < oc ; o++)
				acc[o] += w * x->grid3[idx * oc + o];
		}
		for (o = 0 ; o < oc ; o++)
			out[o] = (WORD) (acc[o] + 0.5);
		*gam = x->gam3[i0[0] * st[0] + i0[1] * st[1] + i0[2] * st[2] + i0[3] * st[3]];
	}
}

BOOL k95_cmm_bits(K95XFORM* x, const void* src, BMFORMAT sf, DWORD w, DWORD h, DWORD ss, void* dst, BMFORMAT df, DWORD ds,
                  PBMCALLBACKFN cb, LPARAM lp, BOOL check)
{
	DWORD sb, sch, db = 0, dch = 0, xx, y;
	unsigned long long sext, dext;
	WORD in[MAXCH], out[MAXCH];
	BYTE gam;
	sb = fmt_info(sf, &sch);
	if (!check)
		db = fmt_info(df, &dch);
	if (!sb || (!check && !db))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (check && !x->gamut)
	{
		SetLastError(K95_ERR_NO_GAMUT);
		return FALSE;
	}
	if (sch != x->in_ch || (!check && dch != x->out_ch))
	{
		SetLastError(K95_ERR_BAD_FORMAT);
		return FALSE;
	}
	if (!ss)
		ss = (w * sb + 3) & ~3;
	if (!ds)
		ds = check ? w : (w * db + 3) & ~3;
	sext = (unsigned long long) ss * (h ? h - 1 : 0) + (unsigned long long) w * sb;
	dext = (unsigned long long) ds * (h ? h - 1 : 0) + (unsigned long long) w * (check ? 1 : db);
	if (sext > 0x7fffffff || dext > 0x7fffffff || (unsigned long long) w * sb > 0x7fffffff
	    || IsBadReadPtr(src, (UINT) sext) || IsBadWritePtr(dst, (UINT) dext))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (x->in_ch <= 4 && !make_grid(x))
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	memset(in, 0, sizeof(in));
	for (y = 0 ; y < h ; y++)
	{
		const BYTE* s = (const BYTE*) src + y * ss;
		BYTE* d = (BYTE*) dst + y * ds;
		for (xx = 0 ; xx < w ; xx++, s += sb)
		{
			px_read(sf, s, in);
			if (x->in_ch <= 4)
				grid_px(x, in, out, &gam);
			else
			{
				double v[MAXCH];
				DWORD i;
				for (i = 0 ; i < MAXCH ; i++)
					v[i] = in[i] / 65535.0;
				eval(x, v, &gam);
				for (i = 0 ; i < x->out_ch ; i++)
					out[i] = to16(v[i]);
			}
			if (check)
				d[xx] = gam;
			else
				px_write(df, d + xx * db, out);
		}
	}
	(void) cb;
	(void) lp;
	return TRUE;
}

/******************************** device links ********************************/

/* a 'link' profile of the transform in Windows 98 SE's layout (98 SE's MSCMS called as a black box under wine,
 * its profiles read back byte for byte; verify/k98icm.c [link] on 98 SE gives the same size): the header ('Win ',
 * version 2.0, class link, the first profile's colour space, the last one's as PCS, the time, MSFT, the intent, D50,
 * creator 'UJK '), then desc, wtpt, cprt, pseq and A2B0 in that order, each starting on a 4-byte boundary (zero
 * padding, none after the last one):
 *   desc  114 bytes, "DeviceLink profile" as ASCII and ScriptCode (98 SE's name; the same form as its LCS profile)
 *   wtpt  D50
 *   cprt  56 bytes of text: KernelEx's own (98 SE's names its colour module's makers)
 *   pseq  per profile its header's manufacturer, model and attributes, technology 0, then its dmnd and dmdd tags
 *         copied as they are (bytes the profile itself holds, whatever they contain), or for a missing tag a
 *         90-byte 'desc' with only the ASCII count 1
 *   A2B0  identity matrix; lut8 (mft1) with 256-entry tables, or lut16 (mft2) with 256 input and 1024 output
 *         entries for BEST_MODE; grid points by input channels: 1: 128, 3: 32 (16 for PROOF_MODE), 4: 16 (8 for
 *         PROOF_MODE). KernelEx's tables are the identity and the grid holds its own module's colours (98 SE's
 *         module shapes its input tables and has its own colours: the colour values stay KernelEx's).
 * Other channel counts were not measured: 5 grid points. */
static const char link_desc[] = "DeviceLink profile     ";
static const char link_cprt[] = "Made by KernelEx from a device link transform. ";
#define EMPTY_DESC 90

static DWORD link_grid(DWORD in, DWORD mode)
{
	switch (in)
	{
	case 1: return 128;
	case 3: return mode == PROOF_MODE ? 16 : 32;
	case 4: return mode == PROOF_MODE ? 8 : 16;
	}
	return 5;
}

/* bytes a pseq entry's description takes: the profile's tag as it is, or the empty one */
static const BYTE* pseq_desc(K95PROF* p, DWORD sig, DWORD* len)
{
	const BYTE* d = k95_prof_tag_data(p, sig, len);
	if (!d)
		*len = EMPTY_DESC;
	return d;
}

BYTE* k95_cmm_device_link(K95XFORM* x, K95PROF** profs, DWORD n, DWORD intent, DWORD flags, DWORD* size)
{
	DWORD in = x->in_ch, out = x->out_ch, mode = LOWORD(flags), g = link_grid(in, mode), pts = 1, i, k, o;
	DWORD lut16 = mode == BEST_MODE, ient = 256, oent = lut16 ? 1024 : 256, esz = lut16 ? 2 : 1;
	DWORD dlen = 114, clen = 56, plen = 12, llen, off, a2b;
	double total;
	HGLOBAL hg;
	BYTE *d, *p;
	double v[MAXCH];
	for (i = 0 ; i < in ; i++)
		pts *= g;
	for (i = 0 ; i < n ; i++)
	{
		DWORD l1, l2;
		pseq_desc(profs[i], 'dmnd', &l1);
		pseq_desc(profs[i], 'dmdd', &l2);
		if (l1 > 0x10000000 || l2 > 0x10000000 || plen > 0x40000000)
			return NULL;
		plen += 20 + l1 + l2;
	}
	llen = (lut16 ? 52 : 48) + esz * (in * ient + pts * out + out * oent);
	off = 132 + 5 * 12;                                  /* 192 */
	a2b = off + ((dlen + 3) & ~3) + ((20 + 3) & ~3) + ((clen + 3) & ~3);
	total = (double) a2b + ((plen + 3) & ~3) + llen + 3;
	if (total > 0x7fffffff)
		return NULL;
	a2b += (plen + 3) & ~3;
	*size = (a2b + llen + 3) & ~3;
	/* measured: a locked moveable block (98 SE's DLL under wine: GlobalHandle(buffer) differs from the buffer) */
	if (!(hg = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, *size)))
		return NULL;
	if (!(d = (BYTE*) GlobalLock(hg)))
	{
		GlobalFree(hg);
		return NULL;
	}
	put32(d, *size);
	put32(d + 4, 'Win ');
	put32(d + 8, 0x02000000);
	put32(d + 12, 'link');
	put32(d + 16, be32(profs[0]->data + 16));
	put32(d + 20, x->out_space);
	k95_now(d + 24);
	put32(d + 36, 'acsp');
	put32(d + 40, 'MSFT');
	put32(d + 48, 'MSFT');
	put32(d + 64, intent < 4 ? intent : 0);
	put32(d + 68, 0xf6d5);
	put32(d + 72, 0x10000);
	put32(d + 76, 0xd32c);
	put32(d + 80, 'UJK ');
	put32(d + 128, 5);
	/* desc: the same text as ASCII and as Macintosh ScriptCode */
	p = d + off;
	put32(p, 'desc');
	put32(p + 8, sizeof(link_desc));
	memcpy(p + 12, link_desc, sizeof(link_desc));
	p[12 + sizeof(link_desc) + 8 + 2] = (BYTE) sizeof(link_desc);
	memcpy(p + 12 + sizeof(link_desc) + 8 + 3, link_desc, sizeof(link_desc));
	put32(d + 132, 'desc'); put32(d + 136, off); put32(d + 140, dlen);
	off += (dlen + 3) & ~3;
	/* wtpt */
	p = d + off;
	put32(p, 'XYZ ');
	put32(p + 8, 0xf6d5); put32(p + 12, 0x10000); put32(p + 16, 0xd32c);
	put32(d + 144, 'wtpt'); put32(d + 148, off); put32(d + 152, 20);
	off += 20;
	/* cprt */
	p = d + off;
	put32(p, 'text');
	memcpy(p + 8, link_cprt, sizeof(link_cprt));
	put32(d + 156, 'cprt'); put32(d + 160, off); put32(d + 164, clen);
	off += (clen + 3) & ~3;
	/* pseq */
	p = d + off;
	put32(p, 'pseq');
	put32(p + 8, n);
	for (i = 0, k = 12 ; i < n ; i++)
	{
		static const DWORD sigs[2] = { 'dmnd', 'dmdd' };
		DWORD j;
		memcpy(p + k, profs[i]->data + 48, 16);  /* manufacturer, model, attributes; technology 0 */
		k += 20;
		for (j = 0 ; j < 2 ; j++)
		{
			DWORD len;
			const BYTE* t = pseq_desc(profs[i], sigs[j], &len);
			if (t)
				memcpy(p + k, t, len);
			else
			{
				put32(p + k, 'desc');
				put32(p + k + 8, 1);
			}
			k += len;
		}
	}
	put32(d + 168, 'pseq'); put32(d + 172, off); put32(d + 176, plen);
	/* A2B0 */
	p = d + a2b;
	put32(p, lut16 ? 'mft2' : 'mft1');
	p[8] = (BYTE) in; p[9] = (BYTE) out; p[10] = (BYTE) g;
	put32(p + 12, 0x10000); put32(p + 28, 0x10000); put32(p + 44, 0x10000);
	if (lut16)
	{
		put16(p + 48, (WORD) ient); put16(p + 50, (WORD) oent);
	}
	k = lut16 ? 52 : 48;
	for (i = 0 ; i < in ; i++)
		for (o = 0 ; o < ient ; o++, k += esz)
			if (lut16)
				put16(p + k, (WORD) (o * 257));
			else
				p[k] = (BYTE) o;
	for (i = 0 ; i < pts ; i++)
	{
		DWORD r = i, c;
		memset(v, 0, sizeof(v));
		for (c = in ; c-- > 0 ; )
		{
			v[c] = (double) (r % g) / (g - 1);
			r /= g;
		}
		eval(x, v, NULL);
		if (x->out_space == 'XYZ ' || x->out_space == 'Lab ')
		{
			double e[3];
			pcs_encode(x->out_space == 'XYZ ' ? PCS_XYZ : lut16 ? PCS_LAB16 : PCS_LAB8, v, e);
			memcpy(v, e, sizeof(e));
		}
		for (o = 0 ; o < out ; o++, k += esz)
			if (lut16)
				put16(p + k, to16(v[o]));
			else
				p[k] = to8(v[o]);
	}
	for (o = 0 ; o < out ; o++)
		for (i = 0 ; i < oent ; i++, k += esz)
			if (lut16)
				put16(p + k, (WORD) ((i * 65535 + (oent - 1) / 2) / (oent - 1)));
			else
				p[k] = (BYTE) i;
	put32(d + 180, 'A2B0'); put32(d + 184, a2b); put32(d + 188, llen);
	return d;
}
