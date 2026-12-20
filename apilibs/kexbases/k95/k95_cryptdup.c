/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  CRYPTDUP: CryptDuplicateHash for Windows 95. Windows 98's ADVAPI32 passes it to the provider's CPDuplicateHash,
 *  which the Internet Explorer 5 base and enhanced providers have; Windows 95's ADVAPI32 (CryptoAPI 1.0) has no
 *  CryptDuplicateHash and its handles wrap the provider's in a structure of its own, whose layout is not used here.
 *  Instead, for programs KernelEx runs, the hash functions keep a record of what went into each hash object
 *  (CryptCreateHash's algorithm and key, CryptSetHashParam, CryptHashData, CryptHashSessionKey, the final
 *  CryptGetHashParam(HP_HASHVAL)), and CryptDuplicateHash builds the copy by creating a new hash on the same provider
 *  and replaying the record - the same state, through the public functions only.
 *  As on 98, the provider must have CPDuplicateHash (its DLL, from HKLM\Software\Microsoft\Cryptography\Defaults\
 *  Provider\<PP_NAME>\Image Path, exports it), else ERROR_CALL_NOT_IMPLEMENTED.
 *  Limits (reasoned, verify/k98cdup.c decides 98's answers):
 *  - a record holds up to K95_HLOG_MAX bytes of hashed data; a hash fed more (a large file) cannot be duplicated
 *    (ERROR_NOT_ENOUGH_MEMORY); all records of a process together hold at most K95_HLOG_TOTAL bytes (a hash whose
 *    record would pass that cannot be duplicated either); up to K95_HLOG_HASHES hashes per process are recorded (a
 *    later one cannot be duplicated: ERROR_INVALID_PARAMETER, as a bad handle);
 *  - only calls made through kexbases are recorded: data a system DLL (which KernelEx does not resolve) hashes into
 *    a program's hash is not in the record, so a copy made after that would not hold it;
 *  - the key a MAC/HMAC hash was created with, and a key hashed with CryptHashSessionKey, must still exist (the
 *    provider copies them itself on 98);
 *  - argument errors, as 98 SE answers them (verify/k98cdup.c, parity run 1): pdwReserved not NULL or a handle
 *    that is not a hash -> ERROR_INVALID_PARAMETER, dwFlags -> NTE_BAD_FLAGS; phHash NULL with a valid hash ->
 *    TRUE, last error untouched, no copy made (98's order of the checks beyond these is not measured).
 *  CryptDuplicateKey (below) works the same way for keys made with CryptDeriveKey or CryptImportKey: the key's record
 *  holds how it was made (for a derived key, a copy of the hash's record at that moment, so the hash may be gone)
 *  and what changed its state since (CryptSetKeyParam, and the data CryptEncrypt/CryptDecrypt ran through it - an
 *  RC4 key's position in its key stream); the copy is made again from that and fed the same data. 98 SE
 *  (verify/k98cdup.c, parity run 1): CryptDuplicateKey on an RC4 key derived from an MD5 hash succeeds and the copy
 *  decrypts what the original encrypts. Keys from CryptGenKey and CryptGetUserKey (parity round 5, 98 SE duplicates
 *  them all - verify/k98cdup.c [genkey]/[userkey], s98r3): a CryptGetUserKey pair is copied by asking for it again,
 *  a CryptGenKey session key is made by KernelEx from its own material as a derived key (gen_own, parity round 8)
 *  and copied as one (also keys longer than SHA-1's 160 bits, such as 3DES-192, parity round 10); a session key the
 *  provider had to make itself (gen_own's check failed, other flags) by a SIMPLEBLOB export/import through its container's key exchange pair (dup_generated); such a
 *  key that is not exportable or lives in a CRYPT_VERIFYCONTEXT handle (no exchange pair), keys whose record broke
 *  (more than K95_HLOG_MAX bytes, a key parameter not listed in key_param_size, the hash's record broken) and keys
 *  of a provider without CPDuplicateKey still fail with ERROR_CALL_NOT_IMPLEMENTED. Argument errors for keys as 98 SE
 *  (parity run s98r2): reserved pointer and key handle 0 ERROR_INVALID_PARAMETER, flags NTE_BAD_FLAGS, a NULL
 *  output pointer TRUE with the last error untouched for a key with a record. An imported key
 *  needs its import key (hPubKey) still to exist. Data a hash takes in through CryptEncrypt/CryptDecrypt (their
 *  hHash) now goes into the hash's record too.
 *  Windows 98/ME: none of this (Windows 95 tables only); programs KernelEx does not run use 95's ADVAPI32 as it is.
 */

#include "k95.h"
#include <wincrypt.h>
#include <string.h>

#define K95_HLOG_MAX (1024 * 1024)
#define K95_HLOG_HASHES 256
#define K95_HLOG_TOTAL (8 * 1024 * 1024)   /* all records of a process together (256 hashes x 1 MB would be 256 MB) */

enum { OP_DATA = 1, OP_PARAM = 2, OP_SESSIONKEY = 3, OP_FINAL = 4 };

typedef struct k95_hlog
{
	HCRYPTHASH h;
	HCRYPTPROV prov;
	ALG_ID alg;
	HCRYPTKEY key;
	BOOL broken;            /* more than K95_HLOG_MAX bytes (or a key parameter that cannot be recorded) */
	BYTE* ops;              /* records: BYTE op, DWORD a, DWORD b, DWORD n, n bytes */
	DWORD len, cap;
	struct k95_hlog* next;
} k95_hlog;

/* kexbases is shared: the records are per process, in k95_proc */
static k95_hlog** head(k95_proc* p)
{
	return (k95_hlog**) &p->hashlog;
}

static k95_hlog* find(k95_proc* p, HCRYPTHASH h)
{
	k95_hlog* l;
	for (l = *head(p) ; l ; l = l->next)
		if (l->h == h)
			return l;
	return NULL;
}

static void drop(k95_proc* p, HCRYPTHASH h)
{
	k95_hlog** pl;
	for (pl = head(p) ; *pl ; pl = &(*pl)->next)
		if ((*pl)->h == h)
		{
			k95_hlog* l = *pl;
			*pl = l->next;
			if (l->ops)
			{
				memset(l->ops, 0, l->cap);    /* hashed data (gen_own's key material): not left in the heap */
				HeapFree(GetProcessHeap(), 0, l->ops);
			}
			HeapFree(GetProcessHeap(), 0, l);
			return;
		}
}

static void record(HCRYPTHASH h, BYTE op, DWORD a, DWORD b, const BYTE* data, DWORD n)
{
	k95_proc* p = k95_get_proc();
	k95_hlog* l;
	DWORD need;
	if (!p)
		return;
	EnterCriticalSection(&p->cs);
	l = find(p, h);
	if (l && !l->broken)
	{
		need = l->len + 1 + 3 * sizeof(DWORD) + n;
		if (need > K95_HLOG_MAX)
		{
			l->broken = TRUE;
			if (l->ops)
				HeapFree(GetProcessHeap(), 0, l->ops);
			l->ops = NULL;
			l->len = l->cap = 0;
		}
		else
		{
			if (need > l->cap)
			{
				DWORD cap = l->cap ? l->cap * 2 : 256, total = 0;
				BYTE* o = NULL;
				k95_hlog* x;
				while (cap < need)
					cap *= 2;
				if (cap > K95_HLOG_MAX)
					cap = K95_HLOG_MAX;
				for (x = *head(p) ; x ; x = x->next)
					total += x->cap;
				if (total - l->cap + cap <= K95_HLOG_TOTAL)
					o = (BYTE*) (l->ops ? HeapReAlloc(GetProcessHeap(), 0, l->ops, cap) : HeapAlloc(GetProcessHeap(), 0, cap));
				if (!o)
				{
					/* out of memory or over the process total: this hash cannot be duplicated any more */
					l->broken = TRUE;
					if (l->ops)
						HeapFree(GetProcessHeap(), 0, l->ops);
					l->ops = NULL;
					l->len = l->cap = 0;
					LeaveCriticalSection(&p->cs);
					return;
				}
				l->ops = o;
				l->cap = cap;
			}
			l->ops[l->len] = op;
			memcpy(l->ops + l->len + 1, &a, 4);
			memcpy(l->ops + l->len + 5, &b, 4);
			memcpy(l->ops + l->len + 9, &n, 4);
			if (n)
				memcpy(l->ops + l->len + 13, data, n);
			l->len = need;
		}
	}
	LeaveCriticalSection(&p->cs);
}

K95API("ADVAPI32", BOOL, CryptCreateHash, 20, (HCRYPTPROV hProv, ALG_ID Algid, HCRYPTKEY hKey, DWORD dwFlags,
	HCRYPTHASH* phHash))
{
	BOOL r = CryptCreateHash(hProv, Algid, hKey, dwFlags, phHash);
	DWORD e = GetLastError();
	k95_proc* p;
	if (r && phHash && (p = k95_get_proc()) != NULL)
	{
		k95_hlog* l;
		int n = 0;
		EnterCriticalSection(&p->cs);
		drop(p, *phHash);   /* a handle value used again */
		for (l = *head(p) ; l ; l = l->next)
			n++;
		if (n < K95_HLOG_HASHES &&
				(l = (k95_hlog*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(k95_hlog))) != NULL)
		{
			l->h = *phHash;
			l->prov = hProv;
			l->alg = Algid;
			l->key = hKey;
			l->next = *head(p);
			*head(p) = l;
		}
		LeaveCriticalSection(&p->cs);
	}
	SetLastError(e);
	return r;
}

K95API("ADVAPI32", BOOL, CryptHashData, 16, (HCRYPTHASH hHash, CONST BYTE* pbData, DWORD dwDataLen, DWORD dwFlags))
{
	BOOL r = CryptHashData(hHash, pbData, dwDataLen, dwFlags);
	if (r)
	{
		DWORD e = GetLastError();
		record(hHash, OP_DATA, dwFlags, 0, pbData, dwDataLen);
		SetLastError(e);
	}
	return r;
}

K95API("ADVAPI32", BOOL, CryptHashSessionKey, 12, (HCRYPTHASH hHash, HCRYPTKEY hKey, DWORD dwFlags))
{
	BOOL r = CryptHashSessionKey(hHash, hKey, dwFlags);
	if (r)
	{
		DWORD e = GetLastError();
		record(hHash, OP_SESSIONKEY, (DWORD) hKey, dwFlags, NULL, 0);
		SetLastError(e);
	}
	return r;
}

K95API("ADVAPI32", BOOL, CryptSetHashParam, 16, (HCRYPTHASH hHash, DWORD dwParam, BYTE* pbData, DWORD dwFlags))
{
	DWORD hsize = 0, hn = sizeof(hsize);
	BOOL r;
	if (dwParam == HP_HASHVAL && pbData && !CryptGetHashParam(hHash, HP_HASHSIZE, (BYTE*) &hsize, &hn, 0))
		hsize = 0;
	r = CryptSetHashParam(hHash, dwParam, pbData, dwFlags);
	if (r && pbData)
	{
		DWORD e = GetLastError();
		if (dwParam == HP_HMAC_INFO)
		{
			/* HMAC_INFO holds pointers: keep the strings themselves */
			HMAC_INFO* hi = (HMAC_INFO*) pbData;
			DWORD ni = hi->pbInnerString ? hi->cbInnerString : 0, no = hi->pbOuterString ? hi->cbOuterString : 0;
			BYTE* buf = (BYTE*) HeapAlloc(GetProcessHeap(), 0, 12 + ni + no);
			if (buf)
			{
				memcpy(buf, &hi->HashAlgid, 4);
				memcpy(buf + 4, &ni, 4);
				memcpy(buf + 8, &no, 4);
				if (ni)
					memcpy(buf + 12, hi->pbInnerString, ni);
				if (no)
					memcpy(buf + 12 + ni, hi->pbOuterString, no);
				record(hHash, OP_PARAM, dwParam, dwFlags, buf, 12 + ni + no);
				HeapFree(GetProcessHeap(), 0, buf);
			}
		}
		else if (dwParam == HP_HASHVAL && hsize && hsize <= 0x40)
			record(hHash, OP_PARAM, dwParam, dwFlags, pbData, hsize);
		else
			record(hHash, OP_PARAM, dwParam, dwFlags, NULL, 0);     /* unknown size: replayed as not given */
		SetLastError(e);
	}
	return r;
}

K95API("ADVAPI32", BOOL, CryptGetHashParam, 20, (HCRYPTHASH hHash, DWORD dwParam, BYTE* pbData, DWORD* pdwDataLen,
	DWORD dwFlags))
{
	BOOL r = CryptGetHashParam(hHash, dwParam, pbData, pdwDataLen, dwFlags);
	if (r && dwParam == HP_HASHVAL && pbData)
	{
		DWORD e = GetLastError();
		record(hHash, OP_FINAL, 0, 0, NULL, 0);
		SetLastError(e);
	}
	return r;
}

K95API("ADVAPI32", BOOL, CryptDestroyHash, 4, (HCRYPTHASH hHash))
{
	BOOL r = CryptDestroyHash(hHash);
	k95_proc* p;
	if (r && (p = k95_peek_proc()) != NULL)
	{
		DWORD e = GetLastError();
		EnterCriticalSection(&p->cs);
		drop(p, hHash);
		LeaveCriticalSection(&p->cs);
		SetLastError(e);
	}
	return r;
}

/* the provider's DLL exports fn (CPDuplicateHash, CPDuplicateKey: 98 asks the provider) */
static BOOL provider_has(HCRYPTPROV prov, const char* fn)
{
	char name[256], key[400], image[MAX_PATH], exp[MAX_PATH];
	DWORD n = sizeof(name), t, ni = sizeof(image);
	HKEY k;
	HMODULE m;
	BOOL loaded = FALSE, has;
	LONG r;
	if (!CryptGetProvParam(prov, PP_NAME, (BYTE*) name, &n, 0))
		return FALSE;
	lstrcpyA(key, "Software\\Microsoft\\Cryptography\\Defaults\\Provider\\");
	lstrcatA(key, name);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
		return FALSE;
	r = RegQueryValueExA(k, "Image Path", NULL, &t, (BYTE*) image, &ni);
	RegCloseKey(k);
	if (r != ERROR_SUCCESS)
		return FALSE;
	image[sizeof(image) - 1] = 0;
	if (t == REG_EXPAND_SZ && ExpandEnvironmentStringsA(image, exp, sizeof(exp)) && exp[0])
		lstrcpyA(image, exp);
	m = GetModuleHandleA(image);
	if (!m)
	{
		const char* f = image + lstrlenA(image);
		while (f > image && f[-1] != '\\' && f[-1] != '/')
			f--;
		m = GetModuleHandleA(f);
	}
	if (!m)
	{
		m = LoadLibraryExA(image, NULL, DONT_RESOLVE_DLL_REFERENCES);
		loaded = m != NULL;
	}
	if (!m)
		return FALSE;
	has = GetProcAddress(m, fn) != NULL;
	if (loaded)
		FreeLibrary(m);
	return has;
}

static DWORD rd(const BYTE* p)
{
	DWORD v;
	memcpy(&v, p, 4);
	return v;
}

/* a new hash on prov with the record's state: created, then every recorded call made again (through the functions
 * above, so the new hash has a record of its own); FALSE with the provider's last error */
static BOOL replay_hash(HCRYPTPROV prov, ALG_ID alg, HCRYPTKEY key, const BYTE* ops, DWORD len, HCRYPTHASH* out)
{
	HCRYPTHASH nh;
	DWORD i;
	BOOL ok = TRUE;
	if (!k95_CryptCreateHash(prov, alg, key, 0, &nh))
		return FALSE;
	for (i = 0 ; ok && i < len ; )
	{
		BYTE op = ops[i];
		DWORD a = rd(ops + i + 1), b = rd(ops + i + 5), n = rd(ops + i + 9);
		BYTE* d = (BYTE*) ops + i + 13;
		switch (op)
		{
		case OP_DATA:
			ok = k95_CryptHashData(nh, d, n, a);
			break;
		case OP_SESSIONKEY:
			ok = k95_CryptHashSessionKey(nh, (HCRYPTKEY) a, b);
			break;
		case OP_PARAM:
			if (a == HP_HMAC_INFO && n >= 12)
			{
				HMAC_INFO hi;
				DWORD ni = rd(d + 4), no = rd(d + 8);
				hi.HashAlgid = rd(d);
				hi.pbInnerString = ni ? d + 12 : NULL;
				hi.cbInnerString = ni;
				hi.pbOuterString = no ? d + 12 + ni : NULL;
				hi.cbOuterString = no;
				ok = k95_CryptSetHashParam(nh, a, (BYTE*) &hi, b);
			}
			else if (n)
				ok = k95_CryptSetHashParam(nh, a, d, b);
			break;
		case OP_FINAL:
		{
			BYTE v[64];
			DWORD vn = sizeof(v);
			ok = k95_CryptGetHashParam(nh, HP_HASHVAL, v, &vn, 0);
			break;
		}
		}
		i += 13 + n;
	}
	if (!ok)
	{
		DWORD e = GetLastError();
		k95_CryptDestroyHash(nh);
		SetLastError(e);
		return FALSE;
	}
	*out = nh;
	return TRUE;
}

K95API("ADVAPI32", BOOL, CryptDuplicateHash, 16, (HCRYPTHASH hHash, DWORD* pdwReserved, DWORD dwFlags, HCRYPTHASH* phHash))
{
	k95_proc* p;
	k95_hlog* l;
	k95_hlog copy;
	BYTE* ops = NULL;
	HCRYPTHASH nh;
	BOOL ok;
	if (pdwReserved)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (dwFlags)
	{
		SetLastError(NTE_BAD_FLAGS);
		return FALSE;
	}
	if (!(p = k95_get_proc()))
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	/* take a copy of the record: the replay calls the functions above, which lock again */
	EnterCriticalSection(&p->cs);
	l = find(p, hHash);
	if (l)
	{
		copy = *l;
		if (copy.len)
		{
			ops = (BYTE*) HeapAlloc(GetProcessHeap(), 0, copy.len);
			if (ops)
				memcpy(ops, l->ops, copy.len);
		}
	}
	LeaveCriticalSection(&p->cs);
	if (!l)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!phHash)
	{
		/* 98 SE (verify/k98cdup.c, parity run 1): a NULL output pointer succeeds, last error untouched; nothing
		 * is created */
		if (ops)
			HeapFree(GetProcessHeap(), 0, ops);
		return TRUE;
	}
	if (!provider_has(copy.prov, "CPDuplicateHash"))
	{
		if (ops)
			HeapFree(GetProcessHeap(), 0, ops);
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	if (copy.broken || (copy.len && !ops))
	{
		if (ops)
			HeapFree(GetProcessHeap(), 0, ops);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	ok = replay_hash(copy.prov, copy.alg, copy.key, ops, copy.len, &nh);
	if (ops)
		HeapFree(GetProcessHeap(), 0, ops);
	if (!ok)
		return FALSE;
	*phHash = nh;
	return TRUE;
}


/* ---- CryptDuplicateKey: a record of each derived or imported key, replayed ---- */

enum { KOP_PARAM = 1, KOP_ENCRYPT = 2, KOP_DECRYPT = 3 };
enum { KEY_DERIVED = 1, KEY_IMPORTED = 2, KEY_GENERATED = 3, KEY_USER = 4 };

typedef struct k95_klog
{
	HCRYPTKEY k;
	HCRYPTPROV prov;
	int kind;
	ALG_ID alg;             /* derived: CryptDeriveKey's Algid; generated: CryptGenKey's; user: the key spec */
	DWORD flags;            /* CryptDeriveKey's / CryptImportKey's / CryptGenKey's dwFlags */
	k95_hlog hash;          /* derived: the hash's record when the key was made (its own copy of ops) */
	BYTE* blob;             /* imported: the key blob; generated: the key's salt when it was made (KP_SALT) */
	DWORD bloblen;
	HCRYPTKEY pub;          /* imported: hPubKey */
	BOOL broken;
	BYTE* ops;              /* records: BYTE op, DWORD a, DWORD b, DWORD c, DWORD n, n bytes */
	DWORD len, cap;
	struct k95_klog* next;
} k95_klog;

static k95_klog** khead(k95_proc* p)
{
	return (k95_klog**) &p->keylog;
}

static k95_klog* kfind(k95_proc* p, HCRYPTKEY k)
{
	k95_klog* l;
	for (l = *khead(p) ; l ; l = l->next)
		if (l->k == k)
			return l;
	return NULL;
}

/* the record's data (plaintext, the hash's data - gen_own's key material -, key blobs) is zeroed before it is freed */
static void kfree(k95_klog* l)
{
	if (l->ops)
	{
		memset(l->ops, 0, l->cap);
		HeapFree(GetProcessHeap(), 0, l->ops);
	}
	if (l->hash.ops)
	{
		memset(l->hash.ops, 0, l->hash.cap);
		HeapFree(GetProcessHeap(), 0, l->hash.ops);
	}
	if (l->blob)
	{
		memset(l->blob, 0, l->bloblen);
		HeapFree(GetProcessHeap(), 0, l->blob);
	}
	HeapFree(GetProcessHeap(), 0, l);
}

static void kdrop(k95_proc* p, HCRYPTKEY k)
{
	k95_klog** pl;
	for (pl = khead(p) ; *pl ; pl = &(*pl)->next)
		if ((*pl)->k == k)
		{
			k95_klog* l = *pl;
			*pl = l->next;
			kfree(l);
			return;
		}
}

/* bytes held by all records of the process (hashes and keys; p->cs held) */
static DWORD held(k95_proc* p)
{
	DWORD total = 0;
	k95_hlog* h;
	k95_klog* k;
	for (h = *head(p) ; h ; h = h->next)
		total += h->cap;
	for (k = *khead(p) ; k ; k = k->next)
		total += k->cap + k->hash.cap + k->bloblen;
	return total;
}

/* a new key record (p->cs held); NULL when the process has too many or memory is short */
static k95_klog* knew(k95_proc* p, HCRYPTKEY k, HCRYPTPROV prov, int kind, DWORD extra)
{
	k95_klog* l;
	int n = 0;
	kdrop(p, k);     /* a handle value used again */
	for (l = *khead(p) ; l ; l = l->next)
		n++;
	if (n >= K95_HLOG_HASHES || held(p) + extra > K95_HLOG_TOTAL)
		return NULL;
	l = (k95_klog*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(k95_klog));
	if (!l)
		return NULL;
	l->k = k;
	l->prov = prov;
	l->kind = kind;
	l->next = *khead(p);
	*khead(p) = l;
	return l;
}

static void kbreak(k95_klog* l)
{
	l->broken = TRUE;
	if (l->ops)
		HeapFree(GetProcessHeap(), 0, l->ops);
	l->ops = NULL;
	l->len = l->cap = 0;
}

static void krecord(HCRYPTKEY k, BYTE op, DWORD a, DWORD b, DWORD c, const BYTE* data, DWORD n, BOOL breaks)
{
	k95_proc* p = k95_peek_proc();
	k95_klog* l;
	DWORD need;
	if (!p)
		return;
	EnterCriticalSection(&p->cs);
	l = kfind(p, k);
	/* a CryptGetUserKey pair has no state data changes: only its parameters are kept (a copy is the pair again) */
	if (l && !l->broken && !(l->kind == KEY_USER && op != KOP_PARAM))
	{
		need = l->len + 1 + 4 * sizeof(DWORD) + n;
		if (breaks || n > K95_HLOG_MAX || need > K95_HLOG_MAX)
			kbreak(l);
		else
		{
			if (need > l->cap)
			{
				DWORD cap = l->cap ? l->cap * 2 : 256;
				BYTE* o = NULL;
				while (cap < need)
					cap *= 2;
				if (cap > K95_HLOG_MAX)
					cap = K95_HLOG_MAX;
				if (held(p) - l->cap + cap <= K95_HLOG_TOTAL)
					o = (BYTE*) (l->ops ? HeapReAlloc(GetProcessHeap(), 0, l->ops, cap) : HeapAlloc(GetProcessHeap(), 0, cap));
				if (!o)
				{
					kbreak(l);
					LeaveCriticalSection(&p->cs);
					return;
				}
				l->ops = o;
				l->cap = cap;
			}
			l->ops[l->len] = op;
			memcpy(l->ops + l->len + 1, &a, 4);
			memcpy(l->ops + l->len + 5, &b, 4);
			memcpy(l->ops + l->len + 9, &c, 4);
			memcpy(l->ops + l->len + 13, &n, 4);
			if (n)
				memcpy(l->ops + l->len + 17, data, n);
			l->len = need;
		}
	}
	LeaveCriticalSection(&p->cs);
}

K95API("ADVAPI32", BOOL, CryptDeriveKey, 20, (HCRYPTPROV hProv, ALG_ID Algid, HCRYPTHASH hBaseData, DWORD dwFlags,
	HCRYPTKEY* phKey))
{
	BOOL r = CryptDeriveKey(hProv, Algid, hBaseData, dwFlags, phKey);
	DWORD e = GetLastError();
	k95_proc* p;
	if (r && phKey && (p = k95_get_proc()) != NULL)
	{
		k95_hlog* h;
		k95_klog* l;
		EnterCriticalSection(&p->cs);
		h = find(p, hBaseData);
		l = knew(p, *phKey, hProv, KEY_DERIVED, h ? h->len : 0);
		if (l)
		{
			l->alg = Algid;
			l->flags = dwFlags;
			if (!h || h->broken)
				l->broken = TRUE;     /* the hash is not known (or too big): this key cannot be duplicated */
			else
			{
				l->hash = *h;
				l->hash.next = NULL;
				l->hash.ops = NULL;
				l->hash.cap = 0;
				if (h->len)
				{
					l->hash.ops = (BYTE*) HeapAlloc(GetProcessHeap(), 0, h->len);
					if (l->hash.ops)
					{
						memcpy(l->hash.ops, h->ops, h->len);
						l->hash.cap = h->len;
					}
					else
						l->broken = TRUE;
				}
			}
		}
		LeaveCriticalSection(&p->cs);
	}
	SetLastError(e);
	return r;
}

K95API("ADVAPI32", BOOL, CryptImportKey, 24, (HCRYPTPROV hProv, CONST BYTE* pbData, DWORD dwDataLen, HCRYPTKEY hPubKey,
	DWORD dwFlags, HCRYPTKEY* phKey))
{
	BOOL r = CryptImportKey(hProv, pbData, dwDataLen, hPubKey, dwFlags, phKey);
	DWORD e = GetLastError();
	k95_proc* p;
	if (r && phKey && (p = k95_get_proc()) != NULL)
	{
		k95_klog* l;
		EnterCriticalSection(&p->cs);
		l = knew(p, *phKey, hProv, KEY_IMPORTED, dwDataLen);
		if (l)
		{
			l->flags = dwFlags;
			l->pub = hPubKey;
			if (dwDataLen <= K95_HLOG_MAX && (l->blob = (BYTE*) HeapAlloc(GetProcessHeap(), 0, dwDataLen ? dwDataLen : 1)) != NULL)
			{
				memcpy(l->blob, pbData, dwDataLen);
				l->bloblen = dwDataLen;
			}
			else
				l->broken = TRUE;
		}
		LeaveCriticalSection(&p->cs);
	}
	SetLastError(e);
	return r;
}

/* the byte count of a key parameter's data (0: not one that can be recorded - the key cannot be duplicated then) */
static DWORD key_param_size(HCRYPTKEY k, DWORD param, const BYTE* data)
{
	DWORD n = 0;
	switch (param)
	{
	case KP_PADDING: case KP_MODE: case KP_MODE_BITS: case KP_PERMISSIONS: case KP_EFFECTIVE_KEYLEN:
		return sizeof(DWORD);
	case KP_IV: case KP_SALT:
		/* as long as the key's current value */
		return CryptGetKeyParam(k, param, NULL, &n, 0) && n <= 256 ? n : 0;
	}
	return 0;
}

K95API("ADVAPI32", BOOL, CryptSetKeyParam, 16, (HCRYPTKEY hKey, DWORD dwParam, BYTE* pbData, DWORD dwFlags))
{
	DWORD e0 = GetLastError(), n = pbData ? key_param_size(hKey, dwParam, pbData) : 0;
	BOOL r;
	SetLastError(e0);
	r = CryptSetKeyParam(hKey, dwParam, pbData, dwFlags);
	if (r)
	{
		DWORD e = GetLastError();
		BOOL ok = n && !IsBadReadPtr(pbData, n);
		krecord(hKey, KOP_PARAM, dwParam, dwFlags, 0, ok ? pbData : NULL, ok ? n : 0, !ok);
		SetLastError(e);
	}
	return r;
}

/* data a hash takes in through CryptEncrypt/CryptDecrypt (their hHash) */
static void hash_in(HCRYPTHASH h, const BYTE* data, DWORD n)
{
	if (h && (!n || !IsBadReadPtr(data, n)))
		record(h, OP_DATA, 0, 0, data, n);
}

/* a record wants the data of this CryptEncrypt/CryptDecrypt (the key's or the hash's) */
static BOOL wants_data(k95_proc* p, HCRYPTKEY k, HCRYPTHASH h)
{
	k95_klog* kl;
	k95_hlog* hl;
	BOOL r;
	if (!p)
		return FALSE;
	EnterCriticalSection(&p->cs);
	kl = kfind(p, k);
	hl = h ? find(p, h) : NULL;
	r = (kl && !kl->broken && kl->kind != KEY_USER) || (hl && !hl->broken);
	LeaveCriticalSection(&p->cs);
	return r;
}

K95API("ADVAPI32", BOOL, CryptEncrypt, 28, (HCRYPTKEY hKey, HCRYPTHASH hHash, BOOL Final, DWORD dwFlags, BYTE* pbData,
	DWORD* pdwDataLen, DWORD dwBufLen))
{
	BYTE* in = NULL;
	DWORD n = 0;
	BOOL r;
	k95_proc* p = k95_peek_proc();
	BOOL want = wants_data(p, hKey, hHash);
	/* the plaintext, before the provider encrypts it in place (only when a record wants it) */
	if (want && pbData && pdwDataLen && !IsBadReadPtr(pdwDataLen, 4) && (n = *pdwDataLen) != 0 && n <= K95_HLOG_MAX &&
			!IsBadReadPtr(pbData, n))
	{
		DWORD e = GetLastError();
		in = (BYTE*) HeapAlloc(GetProcessHeap(), 0, n);
		if (in)
			memcpy(in, pbData, n);
		SetLastError(e);
	}
	r = CryptEncrypt(hKey, hHash, Final, dwFlags, pbData, pdwDataLen, dwBufLen);
	if (r && pbData && want)
	{
		DWORD e = GetLastError();
		if (n && !in)
		{
			krecord(hKey, KOP_ENCRYPT, Final, dwFlags, dwBufLen, NULL, 0, TRUE);   /* not kept: no copy */
			if (hHash)
				record(hHash, OP_DATA, 0, 0, NULL, K95_HLOG_MAX + 1);          /* breaks its record */
		}
		else
		{
			krecord(hKey, KOP_ENCRYPT, Final, dwFlags, dwBufLen, in, n, FALSE);
			hash_in(hHash, in, n);
		}
		SetLastError(e);
	}
	if (in)
		HeapFree(GetProcessHeap(), 0, in);
	return r;
}

K95API("ADVAPI32", BOOL, CryptDecrypt, 24, (HCRYPTKEY hKey, HCRYPTHASH hHash, BOOL Final, DWORD dwFlags, BYTE* pbData,
	DWORD* pdwDataLen))
{
	BYTE* in = NULL;
	DWORD n = 0;
	BOOL r;
	k95_proc* p = k95_peek_proc();
	BOOL want = wants_data(p, hKey, hHash);
	if (want && pbData && pdwDataLen && !IsBadReadPtr(pdwDataLen, 4) && (n = *pdwDataLen) != 0 && n <= K95_HLOG_MAX &&
			!IsBadReadPtr(pbData, n))
	{
		DWORD e = GetLastError();
		in = (BYTE*) HeapAlloc(GetProcessHeap(), 0, n);
		if (in)
			memcpy(in, pbData, n);
		SetLastError(e);
	}
	r = CryptDecrypt(hKey, hHash, Final, dwFlags, pbData, pdwDataLen);
	if (r && pbData && want)
	{
		DWORD e = GetLastError();
		krecord(hKey, KOP_DECRYPT, Final, dwFlags, 0, in, in ? n : 0, n && !in);
		if (hHash)
		{
			if (n && !in)
				record(hHash, OP_DATA, 0, 0, NULL, K95_HLOG_MAX + 1);          /* breaks its record */
			else
				hash_in(hHash, pbData, *pdwDataLen);                             /* the plaintext */
		}
		SetLastError(e);
	}
	if (in)
		HeapFree(GetProcessHeap(), 0, in);
	return r;
}

/* a key handle that comes from elsewhere: a record of an earlier key with the same value goes */
static void key_unknown(BOOL r, HCRYPTKEY* phKey)
{
	k95_proc* p;
	if (r && phKey && (p = k95_peek_proc()) != NULL)
	{
		DWORD e = GetLastError();
		EnterCriticalSection(&p->cs);
		kdrop(p, *phKey);
		LeaveCriticalSection(&p->cs);
		SetLastError(e);
	}
}

/* a record of a key from CryptGenKey (a session key: its algorithm, flags and salt) or CryptGetUserKey (its spec);
 * other keys (CryptGenKey's key pairs) are not known */
static void key_made(BOOL r, HCRYPTPROV prov, int kind, ALG_ID alg, DWORD flags, HCRYPTKEY* phKey)
{
	k95_proc* p;
	if (!r || !phKey)
		return;
	if (kind == KEY_GENERATED && GET_ALG_CLASS(alg) != ALG_CLASS_DATA_ENCRYPT)
	{
		key_unknown(r, phKey);
		return;
	}
	if ((p = k95_get_proc()) != NULL)
	{
		DWORD e = GetLastError(), n = 0;
		BYTE salt[256];
		k95_klog* l;
		/* the salt the key was made with (CRYPT_CREATE_SALT gives a random one): the copy gets the same */
		if (kind == KEY_GENERATED && (!CryptGetKeyParam(*phKey, KP_SALT, NULL, &n, 0) || n > sizeof(salt) ||
				!CryptGetKeyParam(*phKey, KP_SALT, salt, &n, 0)))
			n = 0;
		EnterCriticalSection(&p->cs);
		l = knew(p, *phKey, prov, kind, n);
		if (l)
		{
			l->alg = alg;
			l->flags = flags;
			/* a session key made without CRYPT_EXPORTABLE can never be copied (dup_generated exports it): its
			 * record only answers the NULL output pointer as 98 SE, it keeps no data */
			if (kind == KEY_GENERATED && !(flags & CRYPT_EXPORTABLE))
				l->broken = TRUE;
			else if (n)
			{
				if ((l->blob = (BYTE*) HeapAlloc(GetProcessHeap(), 0, n)) != NULL)
				{
					memcpy(l->blob, salt, n);
					l->bloblen = n;
				}
				else
					l->broken = TRUE;
			}
		}
		LeaveCriticalSection(&p->cs);
		SetLastError(e);
	}
}

K95API("ADVAPI32", BOOL, CryptGetUserKey, 12, (HCRYPTPROV hProv, DWORD dwKeySpec, HCRYPTKEY* phUserKey))
{
	BOOL r = CryptGetUserKey(hProv, dwKeySpec, phUserKey);
	key_made(r, hProv, KEY_USER, dwKeySpec, 0, phUserKey);
	return r;
}

/* a new key with a generated key's value: exported as a SIMPLEBLOB with the key exchange pair of its container and
 * imported again with it (the provider's own functions; a key that is not exportable or a provider handle without an
 * exchange pair - CRYPT_VERIFYCONTEXT - cannot be copied so). The copy gets the original's record (salt included) */
static BOOL dup_generated(k95_proc* p, const k95_klog* src, HCRYPTKEY k, HCRYPTKEY* out)
{
	HCRYPTKEY x, nk;
	BYTE* blob;
	DWORD n = 0;
	BOOL ok = FALSE;
	if (!CryptGetUserKey(src->prov, AT_KEYEXCHANGE, &x))
		return FALSE;
	if (CryptExportKey(k, x, SIMPLEBLOB, 0, NULL, &n) && n && (blob = (BYTE*) HeapAlloc(GetProcessHeap(), 0, n)) != NULL)
	{
		if (CryptExportKey(k, x, SIMPLEBLOB, 0, blob, &n) &&
				CryptImportKey(src->prov, blob, n, x, src->flags & (CRYPT_EXPORTABLE | CRYPT_NO_SALT), &nk))
		{
			ok = !src->bloblen || CryptSetKeyParam(nk, KP_SALT, src->blob, 0);
			if (ok)
			{
				k95_klog* l;
				EnterCriticalSection(&p->cs);
				l = knew(p, nk, src->prov, KEY_GENERATED, src->bloblen);
				if (l)
				{
					l->alg = src->alg;
					l->flags = src->flags;
					if (src->bloblen)
					{
						if ((l->blob = (BYTE*) HeapAlloc(GetProcessHeap(), 0, src->bloblen)) != NULL)
						{
							memcpy(l->blob, src->blob, src->bloblen);
							l->bloblen = src->bloblen;
						}
						else
							l->broken = TRUE;
					}
				}
				LeaveCriticalSection(&p->cs);
				*out = nk;
			}
			else
				CryptDestroyKey(nk);
		}
		HeapFree(GetProcessHeap(), 0, blob);
	}
	CryptDestroyKey(x);
	return ok;
}

/* do two key pairs have the same public key (their PUBLICKEYBLOBs are equal)? FALSE when either cannot be exported */
static BOOL same_public_key(HCRYPTKEY a, HCRYPTKEY b)
{
	DWORD na = 0, nb = 0;
	BYTE *ba, *bb;
	BOOL r = FALSE;
	if (!CryptExportKey(a, 0, PUBLICKEYBLOB, 0, NULL, &na) || !CryptExportKey(b, 0, PUBLICKEYBLOB, 0, NULL, &nb) ||
			!na || na != nb)
		return FALSE;
	ba = (BYTE*) HeapAlloc(GetProcessHeap(), 0, na);
	bb = (BYTE*) HeapAlloc(GetProcessHeap(), 0, nb);
	if (ba && bb && CryptExportKey(a, 0, PUBLICKEYBLOB, 0, ba, &na) && CryptExportKey(b, 0, PUBLICKEYBLOB, 0, bb, &nb))
		r = na == nb && !memcmp(ba, bb, na);
	if (ba)
		HeapFree(GetProcessHeap(), 0, ba);
	if (bb)
		HeapFree(GetProcessHeap(), 0, bb);
	return r;
}

K95API("ADVAPI32", BOOL, CryptDestroyKey, 4, (HCRYPTKEY hKey))
{
	BOOL r = CryptDestroyKey(hKey);
	k95_proc* p;
	if (r && (p = k95_peek_proc()) != NULL)
	{
		DWORD e = GetLastError();
		EnterCriticalSection(&p->cs);
		kdrop(p, hKey);
		LeaveCriticalSection(&p->cs);
		SetLastError(e);
	}
	return r;
}

/* do two keys answer CryptGetKeyParam alike for every parameter a caller can read (the answer, its error, the length
 * and the bytes; the salt's bytes only by length when anysalt: both random then)? */
static BOOL same_key_params(HCRYPTKEY a, HCRYPTKEY b, BOOL anysalt)
{
	static const DWORD params[] = { KP_ALGID, KP_BLOCKLEN, KP_KEYLEN, KP_SALT, KP_PERMISSIONS, KP_IV, KP_PADDING,
		KP_MODE, KP_MODE_BITS, KP_EFFECTIVE_KEYLEN };
	BYTE va[256], vb[256];
	int i;
	for (i = 0 ; i < (int) (sizeof(params) / sizeof(params[0])) ; i++)
	{
		DWORD na = sizeof(va), nb = sizeof(vb), ea, eb;
		BOOL ra, rb;
		memset(va, 0, sizeof(va));
		memset(vb, 0, sizeof(vb));
		SetLastError(0);
		ra = CryptGetKeyParam(a, params[i], va, &na, 0);
		ea = GetLastError();
		SetLastError(0);
		rb = CryptGetKeyParam(b, params[i], vb, &nb, 0);
		eb = GetLastError();
		if (ra != rb || (!ra && ea != eb))
			return FALSE;
		if (ra && (na != nb || na > sizeof(va) || (!(anysalt && params[i] == KP_SALT) && memcmp(va, vb, na))))
			return FALSE;
	}
	return TRUE;
}

/* does the provider give such a key a random salt without CRYPT_CREATE_SALT? (Wine's base provider does for RC2;
 * Microsoft documents a zero salt then) - only when the reference key's salt is not all zero and a second key made
 * alike has another one; then the own key gets a random salt too, else the salts must be equal */
static BOOL random_salt(HCRYPTPROV hProv, ALG_ID Algid, DWORD dwFlags, HCRYPTKEY ref)
{
	BYTE a[256], b[256];
	DWORD na = sizeof(a), nb = sizeof(b), i;
	HCRYPTKEY ref2;
	BOOL zero = TRUE, r = FALSE;
	if (!CryptGetKeyParam(ref, KP_SALT, a, &na, 0) || !na || na > sizeof(a))
		return FALSE;
	for (i = 0 ; i < na ; i++)
		if (a[i])
			zero = FALSE;
	if (zero || !CryptGenKey(hProv, Algid, dwFlags, &ref2))
		return FALSE;
	r = CryptGetKeyParam(ref2, KP_SALT, b, &nb, 0) && nb == na && memcmp(a, b, na);
	CryptDestroyKey(ref2);
	return r;
}

/* parity round 8 (user decision 2026-12-19): 98 SE duplicates every CryptGenKey session key (verify/k98cdup.c
 * [genkey], s98r6: a random RC4 key and an exportable RC2 key in a CRYPT_VERIFYCONTEXT handle, the copy decrypts
 * right). 95's providers cannot copy such a key from outside, so for the programs KernelEx runs the key is made from
 * material KernelEx keeps: 32 bytes from the provider's CryptGenRandom, hashed with SHA-1 and turned into the key by
 * the provider's CryptDeriveKey with the caller's algorithm, length and flags (CRYPT_EXPORTABLE as asked - never
 * added; CRYPT_CREATE_SALT - or a provider whose keys get random salts anyway, seen as two reference keys with
 * different non-zero salts - as a random salt of the provider's length set with KP_SALT). The key is then a derived
 * key with a record (the hash's and the salt), which CryptDuplicateKey copies by deriving again - the way 95's
 * providers already copy derived keys (k98cdup "base: CryptDuplicateKey(RC4)" on u95h, MD5 to RC4 in a
 * CRYPT_VERIFYCONTEXT handle of the base and the enhanced provider). Proof that nothing a caller sees changes: the
 * provider makes a key with the caller's own arguments first (the reference, destroyed again), and the own key is
 * used only if CryptGetKeyParam answers alike for both for every KP_ parameter (algorithm, block and key length,
 * salt - its length when random -, permissions with CRYPT_EXPORT, IV, padding, mode, mode bits, effective key
 * length); otherwise, other flags (CRYPT_USER_PROTECTED, ...), key pairs, a provider without CPDuplicateKey (no key of
 * it can be copied) or any failure, the provider's own CryptGenKey makes the key as before (copied through
 * dup_generated when it can be). On success the last error is what the reference CryptGenKey left (*pe in: the
 * caller's; out: the provider's), so a successful call looks as the provider's own.
 * Parity round 9 (user decision: 3DES-192 from more than one hash value): not possible with 95's providers in a
 * CRYPT_VERIFYCONTEXT handle - under Wine RSABASE 5.0.1877.7 and RSAENH 5.0.1877.8 (also with Wine reporting
 * Windows 95) refuse every way in for outside key material there with NTE_PERM (PLAINTEXTKEYBLOB, OPAQUEKEYBLOB,
 * PRIVATEKEYBLOB - normal and exponent-one -, CryptGenKey(AT_KEYEXCHANGE), a SIMPLEBLOB with an imported public
 * key, a SIMPLEBLOB or type 11 blob under a derived RC4 key), refuse CryptDeriveKey after
 * CryptSetHashParam(HP_HASHVAL) (error 6, SHA-1 and SSL3_SHAMD5) and take no data into CALG_SSL3_SHAMD5;
 * CryptDeriveKey makes 3DES from a SHA-1 hash by Microsoft's documented extension of its 160 bits
 * (verify/k98cdup.c [import], the same ciphertext as the model).
 * Parity round 10 (user rule: programs KernelEx runs get 98 SE's behaviour, and 98 SE duplicates every CryptGenKey
 * session key): keys longer than 160 bits (3DES-192 in the enhanced provider) are made the same way, through that
 * documented extension - the only route real 95 takes (u95k: "enhanced [import] 3DES derived from SHA-1" succeeds,
 * the SSL3_SHAMD5 and SHA-1 HP_HASHVAL routes fail with error 87, every import form in a CRYPT_VERIFYCONTEXT
 * handle fails). Such a key holds the seed's 160 random bits (3DES's practical strength, about 112 bits because of
 * meet-in-the-middle, stays below that); it is used only when the provider's own CryptGenKey with the same
 * arguments succeeds and every KP_ answer matches, like any other own key. A key length the provider cannot derive
 * (longer than the extension's 320 bits, or an algorithm it does not extend) fails CryptDeriveKey or the KP_ check
 * and stays the provider's own */
static BOOL gen_own(HCRYPTPROV hProv, ALG_ID Algid, DWORD dwFlags, HCRYPTKEY* phKey, DWORD* pe)
{
	HCRYPTKEY ref, k = 0;
	HCRYPTHASH h;
	BYTE mat[32], salt[256];
	DWORD bits = 0, n = sizeof(bits), saltn = 0;
	BOOL ok = FALSE, rnd = (dwFlags & CRYPT_CREATE_SALT) != 0;
	if (!phKey || IsBadWritePtr(phKey, sizeof(*phKey)) || GET_ALG_CLASS(Algid) != ALG_CLASS_DATA_ENCRYPT ||
			(dwFlags & 0xffff & ~(CRYPT_EXPORTABLE | CRYPT_CREATE_SALT | CRYPT_NO_SALT)) || !k95_get_proc())
		return FALSE;
	/* the reference key, made exactly as the caller asked: the last error it leaves is the caller's on success */
	SetLastError(*pe);
	if (!CryptGenKey(hProv, Algid, dwFlags, &ref))
		return FALSE;
	*pe = GetLastError();
	/* a provider that cannot copy keys at all (no CPDuplicateKey: CryptDuplicateKey fails for every key) keeps
	 * making its own */
	if (!provider_has(hProv, "CPDuplicateKey"))
	{
		CryptDestroyKey(ref);
		return FALSE;
	}
	if (!rnd)
		rnd = random_salt(hProv, Algid, dwFlags, ref);
	if (CryptGetKeyParam(ref, KP_KEYLEN, (BYTE*) &bits, &n, 0) && n == sizeof(bits) && bits &&
			CryptGenRandom(hProv, sizeof(mat), mat))
	{
		if (k95_CryptCreateHash(hProv, CALG_SHA1, 0, 0, &h))
		{
			ok = k95_CryptHashData(h, mat, sizeof(mat), 0) &&
					k95_CryptDeriveKey(hProv, Algid, h, dwFlags & ~CRYPT_CREATE_SALT, &k);
			k95_CryptDestroyHash(h);
		}
		/* CRYPT_CREATE_SALT (or a provider that makes random salts): a random salt as long as the reference key's
		 * (the copy gets it through the record) */
		if (ok && rnd && CryptGetKeyParam(ref, KP_SALT, NULL, &saltn, 0) && saltn)
			ok = saltn <= sizeof(salt) && CryptGenRandom(hProv, saltn, salt) && k95_CryptSetKeyParam(k, KP_SALT, salt, 0);
		if (ok)
		{
			k95_proc* p = k95_get_proc();
			k95_klog* l;
			EnterCriticalSection(&p->cs);
			l = kfind(p, k);
			ok = l && !l->broken && l->kind == KEY_DERIVED;      /* a key that cannot be copied: the provider's */
			LeaveCriticalSection(&p->cs);
		}
		ok = ok && same_key_params(ref, k, rnd);
		if (!ok && k)
			k95_CryptDestroyKey(k);
		memset(mat, 0, sizeof(mat));
		memset(salt, 0, sizeof(salt));
	}
	CryptDestroyKey(ref);
	if (ok)
		*phKey = k;
	return ok;
}

K95API("ADVAPI32", BOOL, CryptGenKey, 16, (HCRYPTPROV hProv, ALG_ID Algid, DWORD dwFlags, HCRYPTKEY* phKey))
{
	DWORD e0 = GetLastError(), e = e0;
	BOOL r;
	if (gen_own(hProv, Algid, dwFlags, phKey, &e))
	{
		SetLastError(e);      /* as the provider's CryptGenKey left it for the same call */
		return TRUE;
	}
	SetLastError(e0);
	r = CryptGenKey(hProv, Algid, dwFlags, phKey);
	key_made(r, hProv, KEY_GENERATED, Algid, dwFlags, phKey);
	return r;
}

K95API("ADVAPI32", BOOL, CryptDuplicateKey, 16, (HCRYPTKEY hKey, DWORD* pdwReserved, DWORD dwFlags, HCRYPTKEY* phKey))
{
	k95_proc* p = k95_peek_proc();
	k95_klog* l;
	k95_klog copy;
	BYTE *ops = NULL, *hops = NULL, *blob = NULL;
	HCRYPTKEY nk;
	DWORD i, e0 = GetLastError();
	BOOL ok, have = FALSE;
	/* 98 SE's argument answers for a key (verify/k98cdup.c, parity run s98r2, an RC4 key from CryptDeriveKey):
	 * a reserved pointer ERROR_INVALID_PARAMETER, flags NTE_BAD_FLAGS, key handle 0 ERROR_INVALID_PARAMETER, each
	 * FALSE; a NULL output pointer TRUE with the last error untouched (nothing is created). Several wrong at once
	 * (parity run s98r3, [genkey]/[userkey]): handle 0 with flags, reserved with flags -> ERROR_INVALID_PARAMETER, so
	 * the reserved pointer and the handle are checked before the flags */
	if (pdwReserved || !hKey)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (dwFlags)
	{
		SetLastError(NTE_BAD_FLAGS);
		return FALSE;
	}
	if (!p)
	{
		/* no key of this process has a record (CryptGenKey/CryptGetUserKey keys, handles from elsewhere): not
		 * measured on 98 SE yet, the answer KernelEx gave before */
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	/* a copy of the record: the replay calls the functions above, which lock again */
	EnterCriticalSection(&p->cs);
	l = kfind(p, hKey);
	if (l && !phKey)
	{
		/* a key with a record (derived, imported, a CryptGenKey session key, a CryptGetUserKey pair): 98's TRUE,
		 * last error untouched - except the key exchange pair from CryptGetUserKey, for which 98 SE sets NTE_FAIL
		 * and still answers TRUE (parity run s98r3, [userkey] exchange pair; a signature pair is not measured) */
		BOOL keyx = l->kind == KEY_USER && l->alg == AT_KEYEXCHANGE;
		LeaveCriticalSection(&p->cs);
		if (keyx)
			SetLastError(NTE_FAIL);
		return TRUE;
	}
	if (!phKey)
	{
		LeaveCriticalSection(&p->cs);
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	if (l && !l->broken)
	{
		copy = *l;
		ops = copy.len ? (BYTE*) HeapAlloc(GetProcessHeap(), 0, copy.len) : NULL;
		hops = copy.hash.len ? (BYTE*) HeapAlloc(GetProcessHeap(), 0, copy.hash.len) : NULL;
		blob = copy.bloblen ? (BYTE*) HeapAlloc(GetProcessHeap(), 0, copy.bloblen) : NULL;
		have = (!copy.len || ops) && (!copy.hash.len || hops) && (!copy.bloblen || blob);
		if (have)
		{
			if (ops)
				memcpy(ops, l->ops, copy.len);
			if (hops)
				memcpy(hops, l->hash.ops, copy.hash.len);
			if (blob)
				memcpy(blob, l->blob, copy.bloblen);
		}
		copy.blob = blob;     /* the record's own may go while the lock is not held */
	}
	LeaveCriticalSection(&p->cs);
	ok = have && provider_has(copy.prov, "CPDuplicateKey");
	if (ok && copy.kind == KEY_GENERATED)
		ok = dup_generated(p, &copy, hKey, &nk);
	else if (ok && copy.kind == KEY_USER)
	{
		/* the same pair of the container once more (98 SE: "public key of the copy = original"); if the container
		 * has a new pair of that kind since (CryptGenKey/CryptImportKey of AT_KEYEXCHANGE or AT_SIGNATURE), the pair
		 * asked for now is not the original's: no copy then */
		ok = k95_CryptGetUserKey(copy.prov, copy.alg, &nk);
		if (ok && !same_public_key(hKey, nk))
		{
			k95_CryptDestroyKey(nk);
			ok = FALSE;
		}
	}
	else if (ok && copy.kind == KEY_DERIVED)
	{
		HCRYPTHASH h;
		ok = replay_hash(copy.prov, copy.hash.alg, copy.hash.key, hops, copy.hash.len, &h);
		if (ok)
		{
			ok = k95_CryptDeriveKey(copy.prov, copy.alg, h, copy.flags, &nk);
			k95_CryptDestroyHash(h);
		}
	}
	else if (ok)
		ok = k95_CryptImportKey(copy.prov, blob, copy.bloblen, copy.pub, copy.flags, &nk);
	if (ok)
	{
		for (i = 0 ; ok && i < copy.len ; )
		{
			BYTE op = ops[i];
			DWORD a = rd(ops + i + 1), b = rd(ops + i + 5), c = rd(ops + i + 9), n = rd(ops + i + 13);
			BYTE* d = ops + i + 17;
			switch (op)
			{
			case KOP_PARAM:
				ok = k95_CryptSetKeyParam(nk, a, d, b);
				break;
			case KOP_ENCRYPT:
			case KOP_DECRYPT:
			{
				/* the same data once more, in a buffer of its own (the result is not needed) */
				DWORD cb = op == KOP_ENCRYPT && c > n ? c : n, dn = n;
				BYTE* buf = (BYTE*) HeapAlloc(GetProcessHeap(), 0, cb ? cb : 1);
				if (!buf)
				{
					SetLastError(ERROR_NOT_ENOUGH_MEMORY);
					ok = FALSE;
					break;
				}
				memcpy(buf, d, n);
				ok = op == KOP_ENCRYPT ? k95_CryptEncrypt(nk, 0, a, b, buf, &dn, cb) : k95_CryptDecrypt(nk, 0, a, b, buf, &dn);
				HeapFree(GetProcessHeap(), 0, buf);
				break;
			}
			}
			i += 17 + n;
		}
		if (!ok)
		{
			DWORD e = GetLastError();
			k95_CryptDestroyKey(nk);
			SetLastError(e);
		}
	}
	if (ops)
	{
		memset(ops, 0, copy.len);
		HeapFree(GetProcessHeap(), 0, ops);
	}
	if (hops)
	{
		memset(hops, 0, copy.hash.len);
		HeapFree(GetProcessHeap(), 0, hops);
	}
	if (blob)
	{
		memset(blob, 0, copy.bloblen);
		HeapFree(GetProcessHeap(), 0, blob);
	}
	if (!have || !ok)
	{
		/* not known, not rebuildable, or the provider cannot: the answer KernelEx gave before */
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	*phKey = nk;
	SetLastError(e0);
	return TRUE;
}
