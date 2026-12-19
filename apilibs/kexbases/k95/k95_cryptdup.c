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
 *  CryptDuplicateKey still fails with ERROR_CALL_NOT_IMPLEMENTED (k95_advapi32.c): a key's state cannot be rebuilt
 *  through CryptoAPI 1.0 (a random session key exports only wrapped in another key).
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
	BOOL broken;            /* more than K95_HLOG_MAX bytes */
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
				HeapFree(GetProcessHeap(), 0, l->ops);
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

/* the provider's DLL exports CPDuplicateHash (98 asks the provider) */
static BOOL provider_duplicates(HCRYPTPROV prov)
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
	has = GetProcAddress(m, "CPDuplicateHash") != NULL;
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

K95API("ADVAPI32", BOOL, CryptDuplicateHash, 16, (HCRYPTHASH hHash, DWORD* pdwReserved, DWORD dwFlags, HCRYPTHASH* phHash))
{
	k95_proc* p;
	k95_hlog* l;
	k95_hlog copy;
	BYTE* ops = NULL;
	HCRYPTHASH nh;
	DWORD i;
	BOOL ok = TRUE;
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
	if (!provider_duplicates(copy.prov))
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
	if (!k95_CryptCreateHash(copy.prov, copy.alg, copy.key, 0, &nh))
	{
		if (ops)
			HeapFree(GetProcessHeap(), 0, ops);
		return FALSE;
	}
	for (i = 0 ; ok && i < copy.len ; )
	{
		BYTE op = ops[i];
		DWORD a = rd(ops + i + 1), b = rd(ops + i + 5), n = rd(ops + i + 9);
		BYTE* d = ops + i + 13;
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
	if (ops)
		HeapFree(GetProcessHeap(), 0, ops);
	if (!ok)
	{
		DWORD e = GetLastError();
		k95_CryptDestroyHash(nh);
		SetLastError(e);
		return FALSE;
	}
	*phHash = nh;
	return TRUE;
}
