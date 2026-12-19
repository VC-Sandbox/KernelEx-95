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
 *  and CryptDuplicateKey's argument errors).
 *    k98cdup          (log k98cdup.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98cdup.exe k98cdup.c
 */
#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#include <string.h>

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
	}
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
