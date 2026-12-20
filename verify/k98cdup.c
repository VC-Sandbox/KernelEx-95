/*
 *  k98cdup - CryptDuplicateHash / CryptDuplicateKey (GPL v2). CRYPTDUP: KernelEx-95 failed both with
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
 * CryptGetUserKey (the container's key exchange pair). How 98 SE answers decides whether KernelEx-95 must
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

/* parity round 8: what a caller sees of CryptGenKey session keys and of their copies (KernelEx-95 now makes them from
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
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
