/*
 *  k98cdup - CryptDuplicateHash / CryptDuplicateKey (GPL v2). CRYPTDUP: KernelEx 95 failed both with
 *  ERROR_CALL_NOT_IMPLEMENTED; 98 SE's ADVAPI32 asks the provider (CPDuplicateHash/Key). Run on 98 SE and on 95
 *  (with Internet Explorer 5's providers) and diff the logs.
 *  For the base (PROV_RSA_FULL) and, when present, the enhanced provider: MD5 and SHA-1 duplicated after part of the
 *  data, both continued with different data (the digests of the copy and the original are printed and compared
 *  with fresh hashes of the same data), a duplicate of a finished hash, of a duplicate, a hash duplicated after the
 *  original is destroyed, HMAC (SHA-1 over an RC4 key from a hashed password), MAC; argument errors (reserved
 *  pointer, flags, NULL output, a bad handle); CryptDuplicateKey on an RC4 key (and whether the copy decrypts what
 *  the original encrypted; after the HMAC lines: whether a copy made in the middle of the key stream continues it,
 *  and CryptDuplicateKey's argument errors). Parity round 4: [genkey] (random RC4 and exportable RC2 session keys
 *  from CryptGenKey) and [userkey] (a key container "k98cdup probe" made with CRYPT_NEWKEYSET, its key exchange
 *  pair from CryptGetUserKey, an RC4 key made in it and one imported with the pair; the container is deleted
 *  again): duplicate, whether the copy decrypts, argument errors and which check comes first when several are
 *  wrong. These lines come after the earlier ones, so older logs still diff line by line. Parity round 8: [genprop]
 *  lines (after all of those, before "done"): the KP_ parameters of CryptGenKey session keys and their copies for
 *  RC4/RC2/DES/3DES and several flags, and in a second container whether they export as a SIMPLEBLOB.
 *  Parity round 8b: [provider] lines (before "done"): each provider's image from the registry and its file version -
 *  the base provider's limits (56-bit RC2/RC4, DES) depend on the RSABASE.DLL version installed, not on KernelEx.
 *  Parity round 9: [import] lines (after [provider], before "done"): which forms of outside key material each
 *  provider takes in a CRYPT_VERIFYCONTEXT handle, and how it derives 3DES from a SHA-1 hash.
 *  Parity round 10: [gen3des] lines (after [import], before "done"): 3DES and 3DES-112 CryptGenKey keys duplicated,
 *  the copy decrypting what the original encrypts.
 *    k98cdup          (log k98cdup.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98cdup.exe k98cdup.c
 */
#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef BOOL (WINAPI *duph_t)(HCRYPTHASH, DWORD*, DWORD, HCRYPTHASH*);
typedef BOOL (WINAPI *dupk_t)(HCRYPTKEY, DWORD*, DWORD, HCRYPTKEY*);

static FILE* g;
static duph_t duph;
static dupk_t dupk;

static void hex(const BYTE* b, DWORD n)
{
	DWORD i;
	for (i = 0 ; i < n ; i++)
		fprintf(g, "%02x", b[i]);
}

static DWORD digest(HCRYPTHASH h, BYTE* v)
{
	DWORD n = 64;
	if (!CryptGetHashParam(h, HP_HASHVAL, v, &n, 0))
		return 0;
	return n;
}

/* a fresh hash of a then b */
static DWORD fresh(HCRYPTPROV p, ALG_ID alg, HCRYPTKEY key, const char* a, const char* b, BYTE* v, BOOL hmac)
{
	HCRYPTHASH h;
	DWORD n = 0;
	if (!CryptCreateHash(p, alg, key, 0, &h))
		return 0;
	if (hmac)
	{
		HMAC_INFO hi;
		memset(&hi, 0, sizeof(hi));
		hi.HashAlgid = CALG_SHA1;
		CryptSetHashParam(h, HP_HMAC_INFO, (BYTE*) &hi, 0);
	}
	CryptHashData(h, (const BYTE*) a, lstrlenA(a), 0);
	if (b)
		CryptHashData(h, (const BYTE*) b, lstrlenA(b), 0);
	n = digest(h, v);
	CryptDestroyHash(h);
	return n;
}

static void one(HCRYPTPROV p, const char* pname, const char* aname, ALG_ID alg, HCRYPTKEY key, BOOL hmac)
{
	HCRYPTHASH h, d = 0, d2 = 0;
	BYTE v1[64], v2[64], f1[64], f2[64];
	DWORD n1, n2, m1, m2;
	BOOL r;
	if (!CryptCreateHash(p, alg, key, 0, &h))
	{
		fprintf(g, "%s %s: CryptCreateHash failed %08lx\n", pname, aname, GetLastError());
		return;
	}
	if (hmac)
	{
		HMAC_INFO hi;
		memset(&hi, 0, sizeof(hi));
		hi.HashAlgid = CALG_SHA1;
		if (!CryptSetHashParam(h, HP_HMAC_INFO, (BYTE*) &hi, 0))
			fprintf(g, "%s %s: HP_HMAC_INFO failed %08lx\n", pname, aname, GetLastError());
	}
	CryptHashData(h, (const BYTE*) "The quick brown fox ", 20, 0);
	SetLastError(0x12345678);
	r = duph(h, NULL, 0, &d);
	fprintf(g, "%s %s: CryptDuplicateHash -> %d error %08lx\n", pname, aname, r, r ? 0 : GetLastError());
	if (r)
	{
		CryptHashData(h, (const BYTE*) "jumps", 5, 0);
		CryptHashData(d, (const BYTE*) "sleeps", 6, 0);
		/* a duplicate of the duplicate, before it is finished */
		r = duph(d, NULL, 0, &d2);
		fprintf(g, "%s %s: duplicate of the duplicate -> %d\n", pname, aname, r);
		n1 = digest(h, v1);
		n2 = digest(d, v2);
		m1 = fresh(p, alg, key, "The quick brown fox ", "jumps", f1, hmac);
		m2 = fresh(p, alg, key, "The quick brown fox ", "sleeps", f2, hmac);
		fprintf(g, "%s %s: original %s, copy %s, copy ", pname, aname,
			n1 && n1 == m1 && !memcmp(v1, f1, n1) ? "= fresh" : "DIFFERS",
			n2 && n2 == m2 && !memcmp(v2, f2, n2) ? "= fresh" : "DIFFERS");
		hex(v2, n2);
		fputc('\n', g);
		if (d2)
		{
			BYTE v3[64];
			DWORD n3 = digest(d2, v3);
			fprintf(g, "%s %s: copy of copy %s\n", pname, aname, n3 == n2 && !memcmp(v3, v2, n3) ? "= copy" : "DIFFERS");
			CryptDestroyHash(d2);
		}
		/* a finished hash */
		d2 = 0;
		SetLastError(0x12345678);
		r = duph(h, NULL, 0, &d2);
		fprintf(g, "%s %s: duplicate of a finished hash -> %d error %08lx", pname, aname, r, r ? 0 : GetLastError());
		if (r)
		{
			BYTE v3[64];
			DWORD n3 = digest(d2, v3);
			SetLastError(0x12345678);
			fprintf(g, ", its value %s, CryptHashData on it -> %d error %08lx", n3 == n1 && !memcmp(v3, v1, n3) ?
				"= original" : "DIFFERS", CryptHashData(d2, (const BYTE*) "x", 1, 0), GetLastError());
			CryptDestroyHash(d2);
		}
		fputc('\n', g);
		CryptDestroyHash(d);
	}
	/* duplicate, destroy the original, use the copy */
	CryptDestroyHash(h);
	if (CryptCreateHash(p, alg, key, 0, &h))
	{
		if (hmac)
		{
			HMAC_INFO hi;
			memset(&hi, 0, sizeof(hi));
			hi.HashAlgid = CALG_SHA1;
			CryptSetHashParam(h, HP_HMAC_INFO, (BYTE*) &hi, 0);
		}
		CryptHashData(h, (const BYTE*) "The quick brown fox ", 20, 0);
		d = 0;
		r = duph(h, NULL, 0, &d);
		CryptDestroyHash(h);
		if (r)
		{
			CryptHashData(d, (const BYTE*) "jumps", 5, 0);
			n2 = digest(d, v2);
			m1 = fresh(p, alg, key, "The quick brown fox ", "jumps", f1, hmac);
			fprintf(g, "%s %s: copy after the original was destroyed %s\n", pname, aname,
				n2 && n2 == m1 && !memcmp(v2, f1, n2) ? "= fresh" : "DIFFERS");
			CryptDestroyHash(d);
		}
	}
}

static void errors(HCRYPTPROV p)
{
	HCRYPTHASH h, d;
	DWORD res = 0;
	if (!CryptCreateHash(p, CALG_MD5, 0, 0, &h))
		return;
	d = 0;
	SetLastError(0x12345678);
	fprintf(g, "reserved pointer -> %d", duph(h, &res, 0, &d));
	fprintf(g, " error %08lx\n", GetLastError());
	SetLastError(0x12345678);
	fprintf(g, "flags 1 -> %d", duph(h, NULL, 1, &d));
	fprintf(g, " error %08lx\n", GetLastError());
	SetLastError(0x12345678);
	fprintf(g, "NULL output -> %d", duph(h, NULL, 0, NULL));
	fprintf(g, " error %08lx\n", GetLastError());
	SetLastError(0x12345678);
	fprintf(g, "handle 0 -> %d", duph(0, NULL, 0, &d));
	fprintf(g, " error %08lx\n", GetLastError());
	CryptDestroyHash(h);
}

static void keys(HCRYPTPROV p, const char* pname)
{
	HCRYPTHASH h;
	HCRYPTKEY k, d = 0;
	BYTE buf[32] = "secret text 1234";
	DWORD n = 16;
	BOOL r;
	if (!CryptCreateHash(p, CALG_MD5, 0, 0, &h))
		return;
	CryptHashData(h, (const BYTE*) "password", 8, 0);
	if (!CryptDeriveKey(p, CALG_RC4, h, 0, &k))
	{
		fprintf(g, "%s: CryptDeriveKey failed %08lx\n", pname, GetLastError());
		CryptDestroyHash(h);
		return;
	}
	CryptDestroyHash(h);
	SetLastError(0x12345678);
	r = dupk ? dupk(k, NULL, 0, &d) : FALSE;
	fprintf(g, "%s: CryptDuplicateKey(RC4) -> %d error %08lx\n", pname, r, r ? 0 : GetLastError());
	if (r)
	{
		CryptEncrypt(k, 0, TRUE, 0, buf, &n, sizeof(buf));
		n = 16;
		CryptDecrypt(d, 0, TRUE, 0, buf, &n);
		fprintf(g, "%s: the copy decrypts %s\n", pname, memcmp(buf, "secret text 1234", 16) ? "WRONGLY" : "right");
		CryptDestroyKey(d);
	}
	/* MAC and HMAC over this key */
	one(p, pname, "HMAC-SHA1", CALG_HMAC, k, TRUE);
	if (r && dupk)
	{
		/* a copy made in the middle of the key stream continues it */
		n = 5;
		memcpy(buf, "abcde", 5);
		CryptEncrypt(k, 0, FALSE, 0, buf, &n, sizeof(buf));
		d = 0;
		if (dupk(k, NULL, 0, &d))
		{
			BYTE b2[8];
			memcpy(buf, "fghij", 5);
			memcpy(b2, "fghij", 5);
			n = 5;
			CryptEncrypt(k, 0, FALSE, 0, buf, &n, sizeof(buf));
			n = 5;
			CryptEncrypt(d, 0, FALSE, 0, b2, &n, sizeof(b2));
			fprintf(g, "%s: copy in mid-stream %s\n", pname, memcmp(buf, b2, 5) ? "starts again" : "continues");
			CryptDestroyKey(d);
		}
		else
			fprintf(g, "%s: copy in mid-stream -> 0 error %08lx\n", pname, GetLastError());
	}
	/* argument errors (CRYPTDUP: not measured for keys before) */
	if (dupk)
	{
		DWORD res = 0;
		SetLastError(0x12345678);
		r = dupk(k, &res, 0, &d);
		fprintf(g, "%s: key reserved pointer -> %d error %08lx\n", pname, r, GetLastError());
		if (r)
			CryptDestroyKey(d);
		SetLastError(0x12345678);
		r = dupk(k, NULL, 1, &d);
		fprintf(g, "%s: key flags 1 -> %d error %08lx\n", pname, r, GetLastError());
		if (r)
			CryptDestroyKey(d);
		SetLastError(0x12345678);
		r = dupk(k, NULL, 0, NULL);
		fprintf(g, "%s: key NULL output -> %d error %08lx\n", pname, r, GetLastError());
		SetLastError(0x12345678);
		r = dupk(0, NULL, 0, &d);
		fprintf(g, "%s: key handle 0 -> %d error %08lx\n", pname, r, GetLastError());
	}
	CryptDestroyKey(k);
}

/* parity round 4: keys that were not derived or imported - CryptGenKey (random RC4 and RC2 session keys) and
 * CryptGetUserKey (the container's key exchange pair). How 98 SE answers decides whether KernelEx 95 must
 * duplicate them (95: ERROR_CALL_NOT_IMPLEMENTED, no record to rebuild them from) */
static void dupcheck(HCRYPTKEY k, const char* pname, const char* kname)
{
	HCRYPTKEY d = 0;
	BYTE buf[32] = "secret text 1234", b2[32];
	DWORD n, res = 0;
	BOOL r;
	SetLastError(0x12345678);
	r = dupk(k, NULL, 0, &d);
	fprintf(g, "%s %s: CryptDuplicateKey -> %d error %08lx\n", pname, kname, r, r ? 0 : GetLastError());
	if (r)
	{
		n = 16;
		SetLastError(0x12345678);
		if (!CryptEncrypt(k, 0, TRUE, 0, buf, &n, sizeof(buf)))
			fprintf(g, "%s %s: CryptEncrypt failed %08lx\n", pname, kname, GetLastError());
		else
		{
			memcpy(b2, buf, n);
			SetLastError(0x12345678);
			if (!CryptDecrypt(d, 0, TRUE, 0, b2, &n))
				fprintf(g, "%s %s: CryptDecrypt on the copy failed %08lx\n", pname, kname, GetLastError());
			else
				fprintf(g, "%s %s: the copy decrypts %s\n", pname, kname,
					n == 16 && !memcmp(b2, "secret text 1234", 16) ? "right" : "WRONGLY");
		}
		SetLastError(0x12345678);
		r = CryptDestroyKey(d);
		fprintf(g, "%s %s: CryptDestroyKey(copy) -> %d error %08lx\n", pname, kname, r, r ? 0 : GetLastError());
	}
	SetLastError(0x12345678);
	r = dupk(k, &res, 0, &d);
	fprintf(g, "%s %s: reserved pointer -> %d error %08lx\n", pname, kname, r, GetLastError());
	if (r)
		CryptDestroyKey(d);
	SetLastError(0x12345678);
	r = dupk(k, NULL, 1, &d);
	fprintf(g, "%s %s: flags 1 -> %d error %08lx\n", pname, kname, r, GetLastError());
	if (r)
		CryptDestroyKey(d);
	SetLastError(0x12345678);
	r = dupk(k, NULL, 0, NULL);
	fprintf(g, "%s %s: NULL output -> %d error %08lx\n", pname, kname, r, GetLastError());
	/* several wrong at once (which check comes first) */
	SetLastError(0x12345678);
	r = dupk(0, &res, 1, NULL);
	fprintf(g, "%s %s: handle 0 + reserved + flags + NULL output -> %d error %08lx\n", pname, kname, r, GetLastError());
	SetLastError(0x12345678);
	r = dupk(0, NULL, 1, &d);
	fprintf(g, "%s %s: handle 0 + flags -> %d error %08lx\n", pname, kname, r, GetLastError());
	SetLastError(0x12345678);
	r = dupk(0, NULL, 0, NULL);
	fprintf(g, "%s %s: handle 0 + NULL output -> %d error %08lx\n", pname, kname, r, GetLastError());
	SetLastError(0x12345678);
	r = dupk(k, &res, 1, &d);
	fprintf(g, "%s %s: reserved + flags -> %d error %08lx\n", pname, kname, r, GetLastError());
	if (r)
		CryptDestroyKey(d);
}

static void genkeys(HCRYPTPROV p, const char* pname)
{
	HCRYPTKEY k;
	if (!dupk)
		return;
	SetLastError(0x12345678);
	if (CryptGenKey(p, CALG_RC4, 0, &k))
	{
		dupcheck(k, pname, "[genkey] RC4");
		CryptDestroyKey(k);
	}
	else
		fprintf(g, "%s [genkey] RC4: CryptGenKey failed %08lx\n", pname, GetLastError());
	SetLastError(0x12345678);
	if (CryptGenKey(p, CALG_RC2, CRYPT_EXPORTABLE, &k))
	{
		dupcheck(k, pname, "[genkey] RC2 exportable");
		CryptDestroyKey(k);
	}
	else
		fprintf(g, "%s [genkey] RC2 exportable: CryptGenKey failed %08lx\n", pname, GetLastError());
}

/* a named key container of its own (made, used and deleted again) for CryptGetUserKey */
static void userkey(const char* name, const char* pname)
{
	static const char cont[] = "k98cdup probe";
	HCRYPTPROV p;
	HCRYPTKEY k, x, d;
	BOOL r;
	if (!dupk)
		return;
	CryptAcquireContextA(&p, cont, name, PROV_RSA_FULL, CRYPT_DELETEKEYSET);    /* a leftover of an earlier run */
	SetLastError(0x12345678);
	if (!CryptAcquireContextA(&p, cont, name, PROV_RSA_FULL, CRYPT_NEWKEYSET))
	{
		fprintf(g, "%s [userkey]: CryptAcquireContext(NEWKEYSET) failed %08lx\n", pname, GetLastError());
		return;
	}
	SetLastError(0x12345678);
	if (!CryptGenKey(p, AT_KEYEXCHANGE, CRYPT_EXPORTABLE, &x))
		fprintf(g, "%s [userkey]: CryptGenKey(AT_KEYEXCHANGE) failed %08lx\n", pname, GetLastError());
	else
	{
		CryptDestroyKey(x);
		SetLastError(0x12345678);
		if (!CryptGetUserKey(p, AT_KEYEXCHANGE, &k))
			fprintf(g, "%s [userkey]: CryptGetUserKey failed %08lx\n", pname, GetLastError());
		else
		{
			d = 0;
			SetLastError(0x12345678);
			r = dupk(k, NULL, 0, &d);
			fprintf(g, "%s [userkey] exchange pair: CryptDuplicateKey -> %d error %08lx\n", pname, r,
				r ? 0 : GetLastError());
			if (r)
			{
				/* the copy is the same pair: its public key blob equals the original's */
				BYTE b1[1024], b2[1024];
				DWORD n1 = sizeof(b1), n2 = sizeof(b2);
				BOOL e1 = CryptExportKey(k, 0, PUBLICKEYBLOB, 0, b1, &n1);
				BOOL e2 = CryptExportKey(d, 0, PUBLICKEYBLOB, 0, b2, &n2);
				fprintf(g, "%s [userkey] exchange pair: public key of the copy %s\n", pname,
					!e1 || !e2 ? "not exported" : n1 == n2 && !memcmp(b1, b2, n1) ? "= original" : "DIFFERS");
				CryptDestroyKey(d);
			}
			SetLastError(0x12345678);
			r = dupk(k, NULL, 0, NULL);
			fprintf(g, "%s [userkey] exchange pair: NULL output -> %d error %08lx\n", pname, r, GetLastError());
			/* a session key imported with the pair, then duplicated, and one generated in this container */
			{
				HCRYPTKEY s, i;
				BYTE blob[512];
				DWORD n = sizeof(blob);
				if (CryptGenKey(p, CALG_RC4, CRYPT_EXPORTABLE, &s))
				{
					dupcheck(s, pname, "[userkey] RC4 in the container");
					if (CryptExportKey(s, k, SIMPLEBLOB, 0, blob, &n) && CryptImportKey(p, blob, n, k, 0, &i))
					{
						dupcheck(i, pname, "[userkey] RC4 imported with the pair");
						CryptDestroyKey(i);
					}
					else
						fprintf(g, "%s [userkey]: SIMPLEBLOB export/import failed %08lx\n", pname, GetLastError());
					CryptDestroyKey(s);
				}
			}
			CryptDestroyKey(k);
		}
	}
	CryptReleaseContext(p, 0);
	SetLastError(0x12345678);
	r = CryptAcquireContextA(&p, cont, name, PROV_RSA_FULL, CRYPT_DELETEKEYSET);
	fprintf(g, "%s [userkey]: container deleted -> %d\n", pname, r);
}

static void prov(const char* name, const char* tag)
{
	HCRYPTPROV p;
	if (!CryptAcquireContextA(&p, NULL, name, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
	{
		fprintf(g, "%s: CryptAcquireContext failed %08lx\n", tag, GetLastError());
		return;
	}
	one(p, tag, "MD5", CALG_MD5, 0, FALSE);
	one(p, tag, "SHA1", CALG_SHA1, 0, FALSE);
	keys(p, tag);
	errors(p);
	genkeys(p, tag);
	CryptReleaseContext(p, 0);
	userkey(name, tag);
}

/* parity round 8: what a caller sees of CryptGenKey session keys and of their copies (KernelEx 95 now makes them from
 * material of its own): every KP_ parameter (the salt as its length and whether it is all zero, the copy's salt
 * compared with the original's), for several algorithms and flags; in a container with a key exchange pair also
 * whether the key can be exported as a SIMPLEBLOB (CRYPT_EXPORTABLE kept as asked) */
static void kprops(HCRYPTKEY k, const char* tag, const char* what)
{
	static const DWORD params[] = { KP_ALGID, KP_BLOCKLEN, KP_KEYLEN, KP_PERMISSIONS, KP_IV, KP_PADDING, KP_MODE,
		KP_MODE_BITS, KP_EFFECTIVE_KEYLEN, KP_SALT };
	BYTE v[256];
	DWORD i, j, n;
	BOOL r, zero;
	fprintf(g, "%s %s:", tag, what);
	for (i = 0 ; i < sizeof(params) / sizeof(params[0]) ; i++)
	{
		n = sizeof(v);
		memset(v, 0, sizeof(v));
		SetLastError(0x12345678);
		r = CryptGetKeyParam(k, params[i], v, &n, 0);
		if (!r)
			fprintf(g, " %lu:e%08lx", params[i], GetLastError());
		else if (params[i] == KP_SALT || params[i] == KP_IV)
		{
			for (zero = TRUE, j = 0 ; j < n && j < sizeof(v) ; j++)
				if (v[j])
					zero = FALSE;
			fprintf(g, " %lu:n%lu%s", params[i], n, zero ? "z" : "x");
		}
		else
			fprintf(g, " %lu:%08lx", params[i], n >= 4 ? *(DWORD*) v : 0);
	}
	fprintf(g, "\n");
}

static void genprop1(HCRYPTPROV p, HCRYPTKEY x, const char* tag, ALG_ID alg, DWORD flags)
{
	HCRYPTKEY k, d;
	char what[64];
	BYTE s1[256], s2[256], blob[512];
	DWORD n1 = sizeof(s1), n2 = sizeof(s2), n = sizeof(blob);
	BOOL r;
	sprintf(what, "[genprop] %04x flags %08lx", (unsigned) alg, flags);
	SetLastError(0x12345678);
	if (!CryptGenKey(p, alg, flags, &k))
	{
		fprintf(g, "%s %s: CryptGenKey failed %08lx\n", tag, what, GetLastError());
		return;
	}
	kprops(k, tag, what);
	if (x)
	{
		SetLastError(0x12345678);
		r = CryptExportKey(k, x, SIMPLEBLOB, 0, blob, &n);
		fprintf(g, "%s %s: SIMPLEBLOB export -> %d error %08lx\n", tag, what, r, r ? 0 : GetLastError());
	}
	d = 0;
	SetLastError(0x12345678);
	r = dupk ? dupk(k, NULL, 0, &d) : FALSE;
	fprintf(g, "%s %s: CryptDuplicateKey -> %d error %08lx\n", tag, what, r, r ? 0 : GetLastError());
	if (r)
	{
		strcat(what, " copy");
		kprops(d, tag, what);
		r = CryptGetKeyParam(k, KP_SALT, s1, &n1, 0) && CryptGetKeyParam(d, KP_SALT, s2, &n2, 0);
		fprintf(g, "%s %s: salt %s\n", tag, what, !r ? "not read" : n1 == n2 && !memcmp(s1, s2, n1) ? "= original" :
			"DIFFERS");
		CryptDestroyKey(d);
	}
	CryptDestroyKey(k);
}

static void genprops(const char* name, const char* tag)
{
	static const ALG_ID algs[] = { CALG_RC4, CALG_RC2, CALG_DES, CALG_3DES_112, CALG_3DES };
	static const DWORD flags[] = { 0, CRYPT_EXPORTABLE, CRYPT_CREATE_SALT, CRYPT_NO_SALT,
		CRYPT_EXPORTABLE | CRYPT_CREATE_SALT, 0x00380000, 0x00800000 | CRYPT_EXPORTABLE };
	static const char cont[] = "k98cdup probe 2";
	HCRYPTPROV p;
	HCRYPTKEY x;
	int i, j;
	if (!CryptAcquireContextA(&p, NULL, name, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
	{
		fprintf(g, "%s [genprop]: CryptAcquireContext failed %08lx\n", tag, GetLastError());
		return;
	}
	for (i = 0 ; i < (int) (sizeof(algs) / sizeof(algs[0])) ; i++)
		for (j = 0 ; j < (int) (sizeof(flags) / sizeof(flags[0])) ; j++)
			genprop1(p, 0, tag, algs[i], flags[j]);
	CryptReleaseContext(p, 0);
	CryptAcquireContextA(&p, cont, name, PROV_RSA_FULL, CRYPT_DELETEKEYSET);
	if (!CryptAcquireContextA(&p, cont, name, PROV_RSA_FULL, CRYPT_NEWKEYSET))
	{
		fprintf(g, "%s [genprop container]: CryptAcquireContext(NEWKEYSET) failed %08lx\n", tag, GetLastError());
		return;
	}
	if (!CryptGenKey(p, AT_KEYEXCHANGE, 0, &x))
		fprintf(g, "%s [genprop container]: CryptGenKey(AT_KEYEXCHANGE) failed %08lx\n", tag, GetLastError());
	else
	{
		for (i = 0 ; i < 2 ; i++)
			for (j = 0 ; j < 2 ; j++)
				genprop1(p, x, tag, algs[i], flags[j]);
		CryptDestroyKey(x);
	}
	CryptReleaseContext(p, 0);
	fprintf(g, "%s [genprop container]: deleted -> %d\n", tag,
		CryptAcquireContextA(&p, cont, name, PROV_RSA_FULL, CRYPT_DELETEKEYSET));
}

/* parity round 8b: which provider DLL answered (its image from the registry, its file version), so that a [genprop]
 * difference between two systems can be told apart from a different provider version */
typedef DWORD (WINAPI *gfvis_t)(LPCSTR, LPDWORD);
typedef BOOL (WINAPI *gfvi_t)(LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *vqv_t)(LPCVOID, LPCSTR, LPVOID*, PUINT);

static void provinfo(const char* name, const char* tag)
{
	char key[256], img[MAX_PATH], exp[MAX_PATH], full[MAX_PATH], *fp;
	HKEY k;
	DWORD n = sizeof(img), type, sz, dummy;
	HMODULE v = LoadLibraryA("VERSION.DLL");
	gfvis_t gfvis = v ? (gfvis_t) GetProcAddress(v, "GetFileVersionInfoSizeA") : NULL;
	gfvi_t gfvi = v ? (gfvi_t) GetProcAddress(v, "GetFileVersionInfoA") : NULL;
	vqv_t vqv = v ? (vqv_t) GetProcAddress(v, "VerQueryValueA") : NULL;
	VS_FIXEDFILEINFO* ffi;
	UINT fn;
	BYTE* buf;
	sprintf(key, "SOFTWARE\\Microsoft\\Cryptography\\Defaults\\Provider\\%s", name);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &k))
	{
		fprintf(g, "%s [provider]: not registered\n", tag);
		return;
	}
	img[0] = 0;
	if (RegQueryValueExA(k, "Image Path", NULL, &type, (BYTE*) img, &n))
		img[0] = 0;
	RegCloseKey(k);
	img[sizeof(img) - 1] = 0;
	n = ExpandEnvironmentStringsA(img, exp, sizeof(exp));      /* 0 or too long: exp was not written */
	if (!n || n > sizeof(exp))
		strcpy(exp, img);
	fp = strrchr(exp, '\\');
	fprintf(g, "%s [provider]: image %s", tag, fp ? fp + 1 : exp);
	n = SearchPathA(NULL, exp, NULL, sizeof(full), full, &fp);
	if (!n || n >= sizeof(full))      /* not found or too long: full was not written */
		strcpy(full, exp);
	sz = gfvis && gfvi && vqv ? gfvis(full, &dummy) : 0;
	buf = sz ? (BYTE*) malloc(sz) : NULL;
	if (buf && gfvi(full, 0, sz, buf) && vqv(buf, "\\", (LPVOID*) &ffi, &fn) && fn >= sizeof(*ffi))
		fprintf(g, " version %lu.%lu.%lu.%lu\n", ffi->dwFileVersionMS >> 16, ffi->dwFileVersionMS & 0xffff,
			ffi->dwFileVersionLS >> 16, ffi->dwFileVersionLS & 0xffff);
	else
		fprintf(g, " version not read\n");
	free(buf);
}

/* parity round 9: which forms of outside key material each provider takes in a CRYPT_VERIFYCONTEXT handle (the
 * handle 98 SE's [genkey]/[genprop] keys live in). KernelEx 95 makes CryptGenKey session keys from material of its
 * own so that they can be copied; for keys longer than SHA-1's 160 bits (3DES) that needs a way to put more than one
 * hash value into a key. Under Wine 95's RSAENH 5.0.1877.8 refuses every import form below with NTE_PERM and derives
 * 3DES from SHA-1 by Microsoft's documented extension (only the hash's 160 bits) - these lines measure the real
 * systems. The RSA numbers are a throwaway 512-bit test key made for this probe (public: it protects nothing); "e=1"
 * is the same modulus with every exponent 1. A successful import encrypts 00112233.. 8899aabb.. in ECB mode: the
 * ciphertext shows which key it got (the key bytes 10 17 1e .. are K[i] = 0x10 + 7i) */
static const BYTE rsa_n[64] = {
	0x03, 0x27, 0xa4, 0x8f, 0xec, 0xfc, 0xe4, 0xb3, 0xb3, 0x83, 0x02, 0x97, 0xb7, 0xd3, 0xc9, 0x90,
	0xe6, 0x62, 0x94, 0x9f, 0x73, 0x67, 0x7d, 0x52, 0x95, 0xd5, 0xc7, 0x2c, 0x79, 0x2b, 0xba, 0x7e,
	0xe7, 0xb2, 0xff, 0xea, 0x9a, 0x83, 0xd4, 0x55, 0xe3, 0x03, 0x95, 0x31, 0x50, 0xfe, 0xbc, 0xd9,
	0x10, 0x7a, 0x83, 0x06, 0x3d, 0x96, 0x86, 0x86, 0x9f, 0xc7, 0xff, 0x08, 0xd3, 0x9c, 0x41, 0xc5
};
static const BYTE rsa_p[32] = {
	0x59, 0x0b, 0xc2, 0x0c, 0x05, 0x85, 0x96, 0xc2, 0xf2, 0x8e, 0xa3, 0x98, 0x46, 0x25, 0xc6, 0x3e,
	0x70, 0x8b, 0xce, 0x2b, 0x45, 0x03, 0x66, 0x19, 0x59, 0x7a, 0xa2, 0x72, 0x47, 0x35, 0x32, 0xe5
};
static const BYTE rsa_q[32] = {
	0xbb, 0x25, 0x12, 0xd6, 0xfb, 0x3c, 0xf1, 0x10, 0xad, 0xef, 0x7c, 0x86, 0x6b, 0x99, 0xb7, 0xb0,
	0x2f, 0x05, 0x93, 0x45, 0x96, 0xe3, 0x17, 0xd0, 0xe1, 0x45, 0x55, 0xb1, 0x68, 0x2c, 0x53, 0xdc
};
static const BYTE rsa_dp[32] = {
	0x11, 0x55, 0xde, 0x5c, 0xd7, 0xe9, 0x67, 0xd9, 0xf5, 0x61, 0x06, 0x61, 0x73, 0x55, 0x89, 0x83,
	0x9e, 0x2e, 0x4d, 0x91, 0xa7, 0x84, 0x2b, 0x2e, 0xb8, 0x70, 0xb5, 0x1e, 0x07, 0x04, 0xe4, 0x0c
};
static const BYTE rsa_dq[32] = {
	0x21, 0x3d, 0xf1, 0xcc, 0x14, 0x83, 0x54, 0xc7, 0x74, 0x7d, 0x5d, 0xe6, 0x8a, 0x56, 0xe4, 0xf6,
	0x39, 0x52, 0x42, 0x7e, 0xeb, 0x3b, 0x67, 0x69, 0xd4, 0xe6, 0xc6, 0x77, 0x22, 0xff, 0xf6, 0xab
};
static const BYTE rsa_qinv[32] = {
	0x8e, 0x58, 0x76, 0x2f, 0x87, 0xed, 0x63, 0x37, 0x0d, 0x9c, 0x2a, 0xfd, 0xc3, 0x99, 0xfc, 0x83,
	0x24, 0xfc, 0xba, 0xa4, 0xfe, 0x50, 0x72, 0x72, 0x15, 0xf4, 0x66, 0x5f, 0x8e, 0xc2, 0x1f, 0x49
};
static const BYTE rsa_d[64] = {
	0x31, 0x78, 0xce, 0xae, 0x42, 0x9c, 0xd4, 0xfe, 0xa8, 0xef, 0xb9, 0xf9, 0xd0, 0xf5, 0xf8, 0xcb,
	0x81, 0x74, 0x74, 0x1b, 0x5b, 0xee, 0x7e, 0x2f, 0x17, 0x84, 0xab, 0x10, 0xd8, 0x3b, 0x5e, 0x63,
	0x70, 0x2a, 0x3c, 0x30, 0xe5, 0x17, 0x81, 0xb5, 0xc6, 0x22, 0x92, 0x06, 0x46, 0xbf, 0x4a, 0xb0,
	0xbc, 0x93, 0xb3, 0xfa, 0xd2, 0xef, 0x48, 0x4b, 0x06, 0xf3, 0xcf, 0x4e, 0x58, 0x34, 0x11, 0x0b
};
static const BYTE rsa_c[64] = {
	0x41, 0x35, 0x48, 0xd6, 0xa1, 0x7a, 0x61, 0x4c, 0x57, 0x94, 0xed, 0xb3, 0xe2, 0x26, 0x42, 0x41,
	0xb1, 0xbb, 0xd2, 0x9d, 0x30, 0x16, 0x62, 0x33, 0x51, 0xa9, 0x37, 0x42, 0x7d, 0xaf, 0xfc, 0x88,
	0x5f, 0xc9, 0xd8, 0x31, 0x40, 0x25, 0xf7, 0x81, 0xb0, 0x7a, 0xa5, 0x24, 0xc1, 0xce, 0xcb, 0x46,
	0x3c, 0x12, 0xc9, 0xba, 0xf7, 0xc2, 0x71, 0x50, 0x95, 0x90, 0xa4, 0xa7, 0x49, 0x02, 0x12, 0xaa
};

static void kin_enc(HCRYPTKEY k, const char* tag, const char* what)
{
	BYTE d[16] = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
	DWORD n = 16, m = CRYPT_MODE_ECB;
	SetLastError(0x12345678);
	if (!CryptSetKeyParam(k, KP_MODE, (BYTE*) &m, 0) || !CryptEncrypt(k, 0, FALSE, 0, d, &n, sizeof(d)))
		fprintf(g, "%s [import] %s: encrypt failed %08lx\n", tag, what, GetLastError());
	else
	{
		fprintf(g, "%s [import] %s: ecb ", tag, what);
		hex(d, n);
		fprintf(g, "\n");
	}
}

/* a CryptImportKey answer; the key (if any) is destroyed unless *keep is given */
static BOOL kin_one(HCRYPTPROV p, const char* tag, const char* what, const BYTE* b, DWORD n, HCRYPTKEY pub, DWORD fl,
	BOOL enc, HCRYPTKEY* keep)
{
	HCRYPTKEY k;
	BOOL r;
	SetLastError(0x12345678);
	r = CryptImportKey(p, b, n, pub, fl, &k);
	fprintf(g, "%s [import] %s -> %d error %08lx\n", tag, what, r, r ? 0 : GetLastError());
	if (r && enc)
		kin_enc(k, tag, what);
	if (r && keep)
		*keep = k;
	else if (r)
		CryptDestroyKey(k);
	return r;
}

static DWORD kin_priv(BYTE* b, BOOL e1)
{
	static const BYTE one32[32] = { 1 }, one64[64] = { 1 };
	DWORD e = e1 ? 1 : 65537, bits = 512;
	BYTE* q = b;
	q[0] = PRIVATEKEYBLOB; q[1] = 2; q[2] = q[3] = 0;
	*(ALG_ID*) (q + 4) = CALG_RSA_KEYX;
	memcpy(q + 8, "RSA2", 4);
	memcpy(q + 12, &bits, 4);
	memcpy(q + 16, &e, 4);
	q += 20;
	memcpy(q, rsa_n, 64); q += 64;
	memcpy(q, rsa_p, 32); q += 32;
	memcpy(q, rsa_q, 32); q += 32;
	memcpy(q, e1 ? one32 : rsa_dp, 32); q += 32;
	memcpy(q, e1 ? one32 : rsa_dq, 32); q += 32;
	memcpy(q, rsa_qinv, 32); q += 32;
	memcpy(q, e1 ? one64 : rsa_d, 64); q += 64;
	return (DWORD) (q - b);
}

/* SIMPLEBLOB of the 3DES key K: under the test key (e=65537: the precomputed rsa_c) or as the padded block itself
 * (e=1: 00 02, 37 non-zero bytes, 00, K - stored little-endian) */
static DWORD kin_simple(BYTE* b, BOOL e1)
{
	BYTE blk[64];
	DWORD i;
	b[0] = SIMPLEBLOB; b[1] = 2; b[2] = b[3] = 0;
	*(ALG_ID*) (b + 4) = CALG_3DES;
	*(ALG_ID*) (b + 8) = CALG_RSA_KEYX;
	if (!e1)
	{
		memcpy(b + 12, rsa_c, 64);
		return 76;
	}
	blk[0] = 0;
	blk[1] = 2;
	for (i = 2 ; i < 39 ; i++)
		blk[i] = (BYTE) (0x40 + i);
	blk[39] = 0;
	for (i = 0 ; i < 24 ; i++)
		blk[40 + i] = (BYTE) (0x10 + 7 * i);
	for (i = 0 ; i < 64 ; i++)
		b[12 + i] = blk[63 - i];
	return 76;
}

static void keyin(const char* name, const char* tag)
{
	HCRYPTPROV p;
	HCRYPTHASH h;
	HCRYPTKEY k, e, x;
	BYTE b[400], seed[8] = "seed123";
	DWORD n, i;
	BOOL r, des3;
	struct { BLOBHEADER h; DWORD n; BYTE k[24]; } pt;
	if (!CryptAcquireContextA(&p, NULL, name, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
	{
		fprintf(g, "%s [import]: CryptAcquireContext failed %08lx\n", tag, GetLastError());
		return;
	}
	pt.h.bType = 8;       /* PLAINTEXTKEYBLOB */
	pt.h.bVersion = 2;
	pt.h.reserved = 0;
	pt.h.aiKeyAlg = CALG_3DES;
	pt.n = 24;
	for (i = 0 ; i < 24 ; i++)
		pt.k[i] = (BYTE) (0x10 + 7 * i);
	kin_one(p, tag, "PLAINTEXTKEYBLOB 3DES", (BYTE*) &pt, sizeof(pt), 0, CRYPT_EXPORTABLE, TRUE, NULL);
	pt.h.bType = 9;       /* OPAQUEKEYBLOB */
	kin_one(p, tag, "OPAQUEKEYBLOB 3DES", (BYTE*) &pt, sizeof(pt), 0, 0, TRUE, NULL);
	SetLastError(0x12345678);
	r = CryptGenKey(p, AT_KEYEXCHANGE, 0, &x);
	fprintf(g, "%s [import] CryptGenKey(AT_KEYEXCHANGE) -> %d error %08lx\n", tag, r, r ? 0 : GetLastError());
	if (r)
		CryptDestroyKey(x);
	n = kin_priv(b, FALSE);
	if (kin_one(p, tag, "PRIVATEKEYBLOB e=65537", b, n, 0, 0, FALSE, &x))
	{
		n = kin_simple(b, FALSE);
		kin_one(p, tag, "SIMPLEBLOB 3DES with the e=65537 pair", b, n, x, CRYPT_EXPORTABLE, TRUE, NULL);
		CryptDestroyKey(x);
	}
	n = kin_priv(b, TRUE);
	if (kin_one(p, tag, "PRIVATEKEYBLOB e=1", b, n, 0, 0, FALSE, &x))
	{
		n = kin_simple(b, TRUE);
		kin_one(p, tag, "SIMPLEBLOB 3DES with the e=1 pair", b, n, x, CRYPT_EXPORTABLE, TRUE, NULL);
		CryptDestroyKey(x);
	}
	/* a public key alone (its private half unknown to the provider) */
	b[0] = PUBLICKEYBLOB; b[1] = 2; b[2] = b[3] = 0;
	*(ALG_ID*) (b + 4) = CALG_RSA_KEYX;
	memcpy(b + 8, "RSA1", 4);
	n = 512; memcpy(b + 12, &n, 4);
	n = 65537; memcpy(b + 16, &n, 4);
	memcpy(b + 20, rsa_n, 64);
	if (kin_one(p, tag, "PUBLICKEYBLOB e=65537", b, 84, 0, 0, FALSE, &x))
	{
		n = kin_simple(b, FALSE);
		kin_one(p, tag, "SIMPLEBLOB 3DES with the public key", b, n, x, CRYPT_EXPORTABLE, TRUE, NULL);
		CryptDestroyKey(x);
	}
	/* a session key wrapping another (SIMPLEBLOB and the later SYMMETRICWRAPKEYBLOB, type 11) */
	if (CryptGenKey(p, CALG_RC4, CRYPT_EXPORTABLE, &k))
	{
		if (CryptCreateHash(p, CALG_SHA1, 0, 0, &h))
		{
			CryptHashData(h, seed, sizeof(seed), 0);
			if (CryptDeriveKey(p, CALG_RC4, h, CRYPT_EXPORTABLE, &e))
			{
				for (i = 0 ; i < 2 ; i++)
				{
					n = sizeof(b);
					SetLastError(0x12345678);
					r = CryptExportKey(k, e, i ? 11 : SIMPLEBLOB, 0, b, &n);
					fprintf(g, "%s [import] RC4 exported as %s with an RC4 key -> %d error %08lx\n", tag,
						i ? "type 11" : "SIMPLEBLOB", r, r ? 0 : GetLastError());
				}
				/* a blob of KernelEx's own under that session key (the export above cannot make one) */
				for (i = 0 ; i < 2 ; i++)
				{
					memset(b, 0, 52);
					b[0] = (BYTE) (i ? 11 : SIMPLEBLOB); b[1] = 2;
					*(ALG_ID*) (b + 4) = CALG_3DES;
					*(ALG_ID*) (b + 8) = CALG_RC4;
					for (n = 0 ; n < 24 ; n++)
						b[12 + n] = (BYTE) (0x10 + 7 * n);
					kin_one(p, tag, i ? "type 11 3DES under an RC4 key" : "SIMPLEBLOB 3DES under an RC4 key", b,
						i ? 52 : 36, e, CRYPT_EXPORTABLE, TRUE, NULL);
				}
				CryptDestroyKey(e);
			}
			CryptDestroyHash(h);
		}
		CryptDestroyKey(k);
	}
	/* how 3DES is made from a 160-bit hash: SHA-1 of the 8 bytes "seed123\0"; Microsoft's documented extension
	 * (SHA-1 of the value XOR 0x36 and XOR 0x5c, 64 bytes each, the first 24 bytes) gives, computed offline,
	 * ecb db0c12d57e3b2d5eccb66ecdfcd86094; an import that took K itself gives ecb ba94a501ec8ac5a7862574d6ae661670.
	 * Only where the provider makes 3DES keys: under Wine a CryptDeriveKey that 95's providers refuse faults inside
	 * them (a read at the ALG_ID + 0x10) */
	r = CryptGenKey(p, CALG_3DES, 0, &k);
	des3 = r;
	if (r)
		CryptDestroyKey(k);
	else
		fprintf(g, "%s [import] no 3DES keys: CryptGenKey failed %08lx\n", tag, GetLastError());
	if (r && CryptCreateHash(p, CALG_SHA1, 0, 0, &h))
	{
		CryptHashData(h, seed, sizeof(seed), 0);
		SetLastError(0x12345678);
		r = CryptDeriveKey(p, CALG_3DES, h, CRYPT_EXPORTABLE, &k);
		fprintf(g, "%s [import] 3DES derived from SHA-1 -> %d error %08lx\n", tag, r, r ? 0 : GetLastError());
		if (r)
		{
			kin_enc(k, tag, "3DES derived from SHA-1");
			CryptDestroyKey(k);
		}
		CryptDestroyHash(h);
	}
	/* a hash value set by CryptSetHashParam(HP_HASHVAL), the only way to give CryptDeriveKey more than 160 bits
	 * (CALG_SSL3_SHAMD5: 36 bytes). The value is K (above) and on: 10 17 1e .. Computed offline, a key from the first
	 * 24 bytes gives ecb ba94a501ec8ac5a7862574d6ae661670, the documented extension of the 20-byte SHA-1 value
	 * e76485e4adc8949b7027811897c631e9, of the 36-byte value a72dc449af02401e81da1a213212db98. Under Wine 95's
	 * RSAENH 5.0.1877.8 refuses both (error 6). The log is flushed first in case a provider faults here */
	for (i = 0 ; des3 && i < 2 ; i++)
	{
		const char* what = i ? "3DES derived from SSL3_SHAMD5 HP_HASHVAL" : "3DES derived from SHA-1 HP_HASHVAL";
		DWORD j;
		for (j = 0 ; j < 36 ; j++)
			b[j] = (BYTE) (0x10 + 7 * j);
		fflush(g);
		if (!CryptCreateHash(p, i ? CALG_SSL3_SHAMD5 : CALG_SHA1, 0, 0, &h))
		{
			fprintf(g, "%s [import] %s: CryptCreateHash failed %08lx\n", tag, what, GetLastError());
			continue;
		}
		SetLastError(0x12345678);
		r = CryptSetHashParam(h, HP_HASHVAL, b, 0);
		fprintf(g, "%s [import] %s: CryptSetHashParam -> %d error %08lx\n", tag, what, r, r ? 0 : GetLastError());
		fflush(g);
		if (r)
		{
			SetLastError(0x12345678);
			r = CryptDeriveKey(p, CALG_3DES, h, CRYPT_EXPORTABLE, &k);
			fprintf(g, "%s [import] %s -> %d error %08lx\n", tag, what, r, r ? 0 : GetLastError());
			if (r)
			{
				kin_enc(k, tag, what);
				CryptDestroyKey(k);
			}
		}
		CryptDestroyHash(h);
	}
	CryptReleaseContext(p, 0);
}

/* parity round 10: CryptGenKey session keys longer than 160 bits (3DES-192) and 3DES-112 in a CRYPT_VERIFYCONTEXT
 * handle: duplicated, whether the copy decrypts what the original encrypts, argument errors (dupcheck). KernelEx 95
 * makes them from its own 160-bit seed through CryptDeriveKey's documented SHA-1 extension */
static void gen3des(const char* name, const char* tag)
{
	static const ALG_ID algs[] = { CALG_3DES, CALG_3DES_112 };
	static const DWORD flags[] = { 0, CRYPT_EXPORTABLE, CRYPT_NO_SALT };
	HCRYPTPROV p;
	HCRYPTKEY k;
	char what[64];
	int i, j;
	if (!dupk)
		return;
	if (!CryptAcquireContextA(&p, NULL, name, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
	{
		fprintf(g, "%s [gen3des]: CryptAcquireContext failed %08lx\n", tag, GetLastError());
		return;
	}
	for (i = 0 ; i < 2 ; i++)
		for (j = 0 ; j < 3 ; j++)
		{
			sprintf(what, "[gen3des] %04x flags %08lx", (unsigned) algs[i], flags[j]);
			SetLastError(0x12345678);
			if (!CryptGenKey(p, algs[i], flags[j], &k))
				fprintf(g, "%s %s: CryptGenKey failed %08lx\n", tag, what, GetLastError());
			else
			{
				dupcheck(k, tag, what);
				CryptDestroyKey(k);
			}
		}
	CryptReleaseContext(p, 0);
}

int main(void)
{
	char path[MAX_PATH], *s;
	HMODULE a = LoadLibraryA("ADVAPI32.DLL");
	GetModuleFileNameA(NULL, path, MAX_PATH);
	s = strrchr(path, '\\');
	strcpy(s ? s + 1 : path, "k98cdup.log");
	g = fopen(path, "w");
	if (!g)
		return 1;
	fprintf(g, "GetVersion %08lx\n", GetVersion());
	duph = (duph_t) GetProcAddress(a, "CryptDuplicateHash");
	dupk = (dupk_t) GetProcAddress(a, "CryptDuplicateKey");
	fprintf(g, "CryptDuplicateHash %s, CryptDuplicateKey %s\n", duph ? "exported" : "missing",
		dupk ? "exported" : "missing");
	if (duph)
	{
		prov(MS_DEF_PROV_A, "base");
		prov(MS_ENHANCED_PROV_A, "enhanced");
		genprops(MS_DEF_PROV_A, "base");
		genprops(MS_ENHANCED_PROV_A, "enhanced");
	}
	provinfo(MS_DEF_PROV_A, "base");
	provinfo(MS_ENHANCED_PROV_A, "enhanced");
	keyin(MS_DEF_PROV_A, "base");
	keyin(MS_ENHANCED_PROV_A, "enhanced");
	gen3des(MS_DEF_PROV_A, "base");
	gen3des(MS_ENHANCED_PROV_A, "enhanced");
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
