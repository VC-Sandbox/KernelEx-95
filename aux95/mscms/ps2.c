/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  MSCMS.DLL for Windows 95: PostScript Level 2 colour space arrays (CSA), colour rendering dictionaries (CRD) and
 *  rendering intents of profiles, for printer drivers. KernelEx's own PostScript, written from the PostScript
 *  Language Reference (2nd edition, 4.8.3 CIE-based colour spaces, 6.2 CIE-based colour to device colour) and
 *  ICC.1 (the ps2i / ps2sN / ps2CRDn tags hold a profile's own PostScript). Windows 98 SE's text differs (other
 *  procedures and table sizes); which kinds a profile gets and the errors were measured (verify/k98icm.c [ps2]):
 *    CSA: a gray profile CSA_A and CSA_GRAY; an RGB profile CSA_ABC, CSA_RGB and CSA_Lab, CSA_DEF too when it has
 *         an A2B0 table (then all four from that table); a CMYK profile CSA_DEFG and CSA_CMYK; anything else
 *         ERROR_TAG_NOT_PRESENT. A size query
 *         (no buffer) is TRUE with the size (98 SE answers an upper bound there).
 *    CRD: from the profile's B2An table of the intent (B2A1 for the absolute one, no fallback) or its gray TRC;
 *         without that table (a matrix/TRC RGB profile always) ERROR_INVALID_PROFILE.
 *    intent: only from a ps2i tag; without one ERROR_TAG_NOT_PRESENT.
 *  The text is ASCII (the binary flag is answered FALSE). The colours are KernelEx's CMM's (cmm.c).
 */
#include "mscms.h"
#include <string.h>
#include <stdio.h>

typedef struct { char* b; DWORD n, cap; BOOL fail; } PSOUT;

static void put(PSOUT* o, const char* s)
{
	DWORD l = strlen(s);
	if (o->fail)
		return;
	if (o->n + l + 1 > o->cap)
	{
		char* b = (char*) k95_realloc(o->b, o->cap * 2 + l + 4096);
		if (!b)
		{
			o->fail = TRUE;
			return;
		}
		o->b = b;
		o->cap = o->cap * 2 + l + 4096;
	}
	memcpy(o->b + o->n, s, l + 1);
	o->n += l;
}

static void putf(PSOUT* o, double v)
{
	char s[32];
	long i = (long) (v * 100000 + (v < 0 ? -0.5 : 0.5));
	sprintf(s, "%s%ld.%05ld ", i < 0 ? "-" : "", (i < 0 ? -i : i) / 100000, (i < 0 ? -i : i) % 100000);
	put(o, s);
}

static double s15(const BYTE* p) { return (double) (LONG) be32(p) / 65536.0; }

static BOOL xyz_tag(const K95PROF* p, DWORD sig, double* v)
{
	DWORD len;
	const BYTE* d = k95_prof_tag_data(p, sig, &len);
	if (!d || len < 20 || be32(d) != 'XYZ ')
		return FALSE;
	v[0] = s15(d + 8); v[1] = s15(d + 12); v[2] = s15(d + 16);
	return TRUE;
}

static void white(const K95PROF* p, double* w)
{
	if (!xyz_tag(p, 'wtpt', w))
	{
		w[0] = 0.9642; w[1] = 1; w[2] = 0.8249;
	}
}

/* a 256-entry lookup procedure of a 1-D function sampled through a 1-channel transform chain */
static void proc_table(PSOUT* o, const WORD* t, DWORD n)
{
	DWORD i;
	char s[16];
	put(o, "{ 0 max 1 min ");
	sprintf(s, "%lu", n - 1);
	put(o, s);
	put(o, " mul round cvi [");
	for (i = 0 ; i < n ; i++)
	{
		sprintf(s, "%s%u", i % 16 ? " " : "\n", t[i]);
		put(o, s);
	}
	put(o, " ] exch get 65535 div } bind");
}

/* a curve tag sampled at 256 points */
static BOOL curve_samples(const K95PROF* p, DWORD sig, WORD* t)
{
	DWORD len, i, n;
	const BYTE* d = k95_prof_tag_data(p, sig, &len);
	if (!d || len < 12 || be32(d) != 'curv')
		return FALSE;
	n = be32(d + 8);
	if (n > (len - 12) / 2)                     /* 2 * n can wrap */
		return FALSE;
	for (i = 0 ; i < 256 ; i++)
	{
		double x = i / 255.0, y;
		if (n == 0)
			y = x;
		else if (n == 1)
			y = k95_pow(x, be16(d + 12) / 256.0);
		else
		{
			double q = x * (n - 1);
			DWORD k = (DWORD) q;
			if (k >= n - 1)
				y = be16(d + 12 + 2 * (n - 1)) / 65535.0;
			else
				y = (be16(d + 12 + 2 * k) * (1 - (q - k)) + be16(d + 14 + 2 * k) * (q - k)) / 65535.0;
		}
		t[i] = (WORD) (y * 65535 + 0.5);
	}
	return TRUE;
}

static void dict_tail(PSOUT* o, const double* w)
{
	put(o, "/WhitePoint [");
	putf(o, w[0]); putf(o, w[1]); putf(o, w[2]);
	put(o, "]\n/BlackPoint [0 0 0]\n");
}

static void hexbyte(PSOUT* o, BYTE v)
{
	static const char h[] = "0123456789ABCDEF";
	char s[3];
	s[0] = h[v >> 4];
	s[1] = h[v & 15];
	s[2] = 0;
	put(o, s);
}

/* the sampled colours of a transform: grid^in points, out channels, as hex strings (one per first-channel step) */
static BOOL table_strings(PSOUT* o, HTRANSFORM x, DWORD in, DWORD out, DWORD grid, BOOL pcs_xyz_half)
{
	extern BOOL WINAPI x95_TranslateColors(HTRANSFORM, PCOLOR, DWORD, COLORTYPE, PCOLOR, COLORTYPE);
	DWORD per = 1, i, j, k;
	COLOR* ci, *co;
	for (i = 1 ; i < in ; i++)
		per *= grid;
	ci = (COLOR*) k95_alloc(per * sizeof(COLOR));
	co = (COLOR*) k95_alloc(per * sizeof(COLOR));
	if (!ci || !co)
	{
		k95_free(ci);
		k95_free(co);
		return FALSE;
	}
	put(o, "[\n");
	for (i = 0 ; i < grid ; i++)
	{
		for (j = 0 ; j < per ; j++)
		{
			DWORD r = j, c;
			memset(&ci[j], 0, sizeof(COLOR));
			((WORD*) &ci[j])[0] = (WORD) (i * 65535 / (grid - 1));
			for (c = in ; c-- > 1 ; )
			{
				((WORD*) &ci[j])[c] = (WORD) ((r % grid) * 65535 / (grid - 1));
				r /= grid;
			}
		}
		x95_TranslateColors(x, ci, per, COLOR_RGB, co, COLOR_RGB);
		put(o, "<");
		for (j = 0 ; j < per ; j++)
		{
			if (j && !(j % 12))
				put(o, "\n");
			for (k = 0 ; k < out ; k++)
				hexbyte(o, (BYTE) ((((WORD*) &co[j])[k] + 128) / 257));
		}
		put(o, ">\n");
	}
	put(o, "]");
	k95_free(ci);
	k95_free(co);
	(void) pcs_xyz_half;
	return !o->fail;
}

/* a transform from the profile to XYZ (through an abstract identity: the profile, then a built XYZ profile) */
static HTRANSFORM to_xyz(HPROFILE h, DWORD intent, BOOL from_xyz);

static BOOL csa(HPROFILE h, K95PROF* p, DWORD intent, DWORD type, PSOUT* o)
{
	DWORD space = be32(p->data + 16);
	double w[3];
	DWORD len;
	BOOL has_lut, has_mat;
	white(p, w);
	if (space == 'GRAY' && (type == CSA_A || type == CSA_GRAY))
	{
		WORD t[256];
		if (!curve_samples(p, 'kTRC', t))
			return FALSE;
		put(o, "%** KernelEx CIEBasedA CSA\n[ /CIEBasedA <<\n/DecodeA ");
		proc_table(o, t, 256);
		put(o, "\n/MatrixA [");
		putf(o, w[0]); putf(o, w[1]); putf(o, w[2]);
		put(o, "]\n/RangeLMN [0 ");
		putf(o, w[0]); put(o, "0 "); putf(o, w[1]); put(o, "0 "); putf(o, w[2]);
		put(o, "]\n");
		dict_tail(o, w);
		put(o, ">> ]\n");
		return TRUE;
	}
	has_lut = k95_prof_tag_data(p, 'A2B0', &len) != NULL;
	has_mat = k95_prof_tag_data(p, 'rXYZ', &len) && k95_prof_tag_data(p, 'rTRC', &len);
	/* measured (MNB22G18 has both): CSA_ABC from the matrix, CSA_DEF/RGB/Lab from the table */
	if (space == 'RGB ' && has_mat && (type == CSA_ABC || (!has_lut && (type == CSA_RGB || type == CSA_Lab))))
	{
		WORD t[3][256];
		double c[9];
		DWORD i;
		if (!curve_samples(p, 'rTRC', t[0]) || !curve_samples(p, 'gTRC', t[1]) || !curve_samples(p, 'bTRC', t[2])
		    || !xyz_tag(p, 'rXYZ', c) || !xyz_tag(p, 'gXYZ', c + 3) || !xyz_tag(p, 'bXYZ', c + 6))
			return FALSE;
		put(o, "%** KernelEx CIEBasedABC CSA\n[ /CIEBasedABC <<\n/DecodeABC [\n");
		for (i = 0 ; i < 3 ; i++)
		{
			proc_table(o, t[i], 256);
			put(o, "\n");
		}
		put(o, "]\n/MatrixABC [");
		for (i = 0 ; i < 9 ; i++)
			putf(o, c[i]);
		put(o, "]\n/RangeLMN [0 2 0 2 0 2]\n");
		dict_tail(o, w);
		put(o, ">> ]\n");
		return TRUE;
	}
	if ((space == 'RGB ' && has_lut && (type == CSA_ABC || type == CSA_RGB || type == CSA_Lab || type == CSA_DEF))
	    || (space == 'CMYK' && (type == CSA_DEFG || type == CSA_CMYK)))
	{
		DWORD in = space == 'CMYK' ? 4 : 3, grid = in == 4 ? 9 : 17;
		HTRANSFORM x = to_xyz(h, intent, FALSE);
		extern BOOL WINAPI x95_DeleteColorTransform(HTRANSFORM);
		BOOL ok;
		if (!x)
			return FALSE;
		put(o, in == 4 ? "%** KernelEx CIEBasedDEFG CSA\n[ /CIEBasedDEFG <<\n/Table [" :
		                 "%** KernelEx CIEBasedDEF CSA\n[ /CIEBasedDEF <<\n/Table [");
		{
			char s[48];
			if (in == 4)
				sprintf(s, "%lu %lu %lu %lu\n", grid, grid, grid, grid);
			else
				sprintf(s, "%lu %lu %lu\n", grid, grid, grid);
			put(o, s);
		}
		ok = table_strings(o, x, in, 3, grid, TRUE);
		x95_DeleteColorTransform(x);
		if (!ok)
			return FALSE;
		put(o, " ]\n/RangeABC [0 1 0 1 0 1]\n/DecodeABC [{2 mul} bind {2 mul} bind {2 mul} bind]\n"
		       "/RangeLMN [0 2 0 2 0 2]\n");
		dict_tail(o, w);
		put(o, ">> ]\n");
		return TRUE;
	}
	SetLastError(ERROR_TAG_NOT_PRESENT);
	return FALSE;
}

/* an XYZ profile of its own: "RGB" = X/2, Y/2, Z/2 (identity matrix of 2.0, linear curves), PCS XYZ */
static const BYTE* xyz_profile(DWORD* n)
{
	static BYTE d[132 + 9 * 12 + 4 * 20 + 5 * 12];
	static DWORD size;
	static const DWORD sigs[9] = { 'rXYZ', 'gXYZ', 'bXYZ', 'rTRC', 'gTRC', 'bTRC', 'wtpt', 'desc', 'cprt' };
	DWORD i, off = 132 + 9 * 12;
	/* built once under the lock: another thread may be reading it */
	k95_lock();
	if (size)
	{
		k95_unlock();
		*n = size;
		return d;
	}
	put32(d + 4, 'K95X');
	put32(d + 8, 0x02100000);
	put32(d + 12, 'mntr');
	put32(d + 16, 'RGB ');
	put32(d + 20, 'XYZ ');
	put32(d + 36, 'acsp');
	put32(d + 128, 9);
	for (i = 0 ; i < 9 ; i++)
	{
		DWORD len = i < 3 || i == 6 ? 20 : 12;
		put32(d + 132 + 12 * i, sigs[i]);
		put32(d + 136 + 12 * i, off);
		put32(d + 140 + 12 * i, len);
		if (i >= 3 && i < 6)
			put32(d + off, 'curv');
		else if (i >= 7)
			put32(d + off, 'text');
		else
		{
			put32(d + off, 'XYZ ');
			if (i < 3)
				put32(d + off + 8 + 4 * i, 0x20000);
			else
			{
				put32(d + off + 8, 0xf6d6); put32(d + off + 12, 0x10000); put32(d + off + 16, 0xd32d);
			}
		}
		off += len;
	}
	put32(d, off);
	size = off;
	k95_unlock();
	*n = off;
	return d;
}

static HTRANSFORM to_xyz(HPROFILE h, DWORD intent, BOOL from_xyz)
{
	extern HTRANSFORM WINAPI x95_CreateMultiProfileTransform(PHPROFILE, DWORD, PDWORD, DWORD, DWORD, DWORD);
	extern BOOL WINAPI x95_CloseColorProfile(HPROFILE);
	PROFILE pr;
	HPROFILE hx, list[2];
	HTRANSFORM x;
	DWORD it = intent, n;
	pr.dwType = PROFILE_MEMBUFFER;
	pr.pProfileData = (PVOID) xyz_profile(&n);
	pr.cbDataSize = n;
	if (!(hx = k95_open_profile(&pr, PROFILE_READ, 0, OPEN_EXISTING, FALSE)))
		return NULL;
	list[0] = from_xyz ? hx : h;
	list[1] = from_xyz ? h : hx;
	x = x95_CreateMultiProfileTransform(list, 2, &it, 1, 0, 0);
	x95_CloseColorProfile(hx);
	return x;
}

static BOOL crd(HPROFILE h, K95PROF* p, DWORD intent, PSOUT* o)
{
	DWORD space = be32(p->data + 16), len, out;
	double w[3];
	HTRANSFORM x;
	BOOL ok;
	extern BOOL WINAPI x95_DeleteColorTransform(HTRANSFORM);
	white(p, w);
	/* measured: the B2A table of the intent itself (B2A1 for both colorimetric ones), no fallback */
	if (space != 'GRAY' && !k95_prof_tag_data(p, intent == INTENT_PERCEPTUAL ? 'B2A0' : intent == INTENT_SATURATION ?
	                                          'B2A2' : 'B2A1', &len))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	out = space == 'GRAY' ? 1 : space == 'CMYK' ? 4 : 3;
	if (!(x = to_xyz(h, intent, TRUE)))
		return FALSE;
	put(o, "%** KernelEx CRD\n<<\n/ColorRenderingType 1\n");
	dict_tail(o, w);
	put(o, "/MatrixPQR [1 0 0 0 1 0 0 0 1]\n/RangePQR [0 2 0 2 0 2]\n"
	       "/TransformPQR [{4 index 0 get div 2 index 0 get mul 4 {exch pop} repeat} bind\n"
	       "{4 index 1 get div 2 index 1 get mul 4 {exch pop} repeat} bind\n"
	       "{4 index 2 get div 2 index 2 get mul 4 {exch pop} repeat} bind]\n"
	       "/RangeLMN [0 2 0 2 0 2]\n/EncodeABC [{2 div} bind {2 div} bind {2 div} bind]\n/RangeABC [0 1 0 1 0 1]\n"
	       "/RenderTable [17 17 17\n");
	ok = table_strings(o, x, 3, out, 17, FALSE);
	x95_DeleteColorTransform(x);
	if (!ok)
		return FALSE;
	{
		char s[16];
		DWORD i;
		sprintf(s, " %lu ", out);
		put(o, s);
		for (i = 0 ; i < out ; i++)
			put(o, "{255 div} bind ");
	}
	put(o, "]\n>>\n");
	return TRUE;
}

/* the text into the caller's buffer */
static BOOL answer(PSOUT* o, PBYTE buf, PDWORD size, PBOOL binary)
{
	if (o->fail)
	{
		k95_free(o->b);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	if (!buf)
	{
		*size = o->n;
		k95_free(o->b);
		return TRUE;
	}
	if (*size < o->n)
	{
		*size = o->n;
		k95_free(o->b);
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(buf, o->b, o->n);
	*size = o->n;
	if (binary)
		*binary = FALSE;
	k95_free(o->b);
	return TRUE;
}

/* a profile's own PostScript (ps2i, ps2sN, ps2CRDn: the 'data' type, ICC.1 6.5.3) */
static BOOL own_ps(K95PROF* p, DWORD sig, PSOUT* o)
{
	DWORD len;
	const BYTE* d = k95_prof_tag_data(p, sig, &len);
	char* s;
	if (!d || len < 12 || be32(d) != 'data')
		return FALSE;
	if (!(s = (char*) k95_alloc(len - 12 + 1)))
		return FALSE;
	memcpy(s, d + 12, len - 12);
	put(o, s);
	k95_free(s);
	return TRUE;
}

X95 BOOL WINAPI x95_GetPS2ColorSpaceArray(HPROFILE h, DWORD intent, DWORD type, PBYTE buf, PDWORD size, PBOOL binary)
{
	K95PROF* p = k95_prof_from_handle(h);
	PSOUT o = { NULL, 0, 0, FALSE };
	if (!p)
		return FALSE;
	if (!size || intent > 3)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	if (!own_ps(p, 'ps2s', &o))
	{
		DWORD len;
		if (!csa(h, p, intent, type, &o))
		{
			k95_free(o.b);
			return FALSE;
		}
		/* measured: 98 SE leaves error 0 after a colour space array it made, ERROR_TAG_NOT_PRESENT when an
		 * RGB or Lab array came from the matrix of a profile without A2B0 (it looked for the table first) */
		SetLastError((type == CSA_RGB || type == CSA_Lab) && be32(p->data + 16) == 'RGB '
		             && !k95_prof_tag_data(p, 'A2B0', &len) ? ERROR_TAG_NOT_PRESENT : 0);
	}
	return answer(&o, buf, size, binary);
}

X95 BOOL WINAPI x95_GetPS2ColorRenderingDictionary(HPROFILE h, DWORD intent, PBYTE buf, PDWORD size, PBOOL binary)
{
	K95PROF* p = k95_prof_from_handle(h);
	PSOUT o = { NULL, 0, 0, FALSE };
	DWORD le;
	if (!p)
		return FALSE;
	if (!size || intent > 3)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	le = GetLastError();
	if (!own_ps(p, 'psd0' + intent, &o) && !crd(h, p, intent, &o))
	{
		k95_free(o.b);
		return FALSE;
	}
	/* measured: 98 SE leaves the last error as it was after a dictionary it made (the transforms built for it
	 * here set their own) */
	SetLastError(le);
	return answer(&o, buf, size, binary);
}

X95 BOOL WINAPI x95_GetPS2ColorRenderingIntent(HPROFILE h, DWORD intent, PBYTE buf, PDWORD size)
{
	K95PROF* p = k95_prof_from_handle(h);
	PSOUT o = { NULL, 0, 0, FALSE };
	if (!p)
		return FALSE;
	if (!size || intent > 3)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_prof_header_ok(p))
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	if (!own_ps(p, 'ps2i', &o))
	{
		k95_free(o.b);
		SetLastError(ERROR_TAG_NOT_PRESENT);
		return FALSE;
	}
	return answer(&o, buf, size, NULL);
}
