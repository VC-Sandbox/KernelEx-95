/*
 *  cduptest.c: build-machine check of apilibs/kexbases/k95/k95_cryptdup.c (CryptDuplicateHash for Windows 95 by
 *  recording and replaying each hash), run under Wine: verify/k98cdup.c is compiled against the k95 hash functions
 *  (CryptDuplicateHash found by GetProcAddress is the k95 one). Its hash lines must equal the plain k98cdup.exe's
 *  log under Wine (Wine's own CryptDuplicateHash); the CryptDuplicateKey lines stay Wine's (not replaced here).
 *    i686-w64-mingw32-g++ -O1 -fpermissive -w -o cduptest.exe tools/cduptest.c -ladvapi32
 *    i686-w64-mingw32-gcc -O1 -o k98cdup.exe verify/k98cdup.c -ladvapi32
 *    (each EXE in its own folder) wine k98cdup.exe; wine cduptest.exe; diff the two k98cdup.log
 */
#include <windows.h>

#define __K95_H
#define K95API(dll, ret, name, N, params) extern "C" ret WINAPI k95_##name params
typedef struct { CRITICAL_SECTION cs; void* hashlog; } k95_proc;
static k95_proc proc;
static k95_proc* k95_get_proc(void)
{
	static int init;
	if (!init) { InitializeCriticalSection(&proc.cs); init = 1; }
	return &proc;
}
static k95_proc* k95_peek_proc(void) { return k95_get_proc(); }

#include "../apilibs/kexbases/k95/k95_cryptdup.c"

static FARPROC WINAPI t_GetProcAddress(HMODULE m, LPCSTR name)
{
	if (!lstrcmpA(name, "CryptDuplicateHash"))
		return (FARPROC) k95_CryptDuplicateHash;
	return GetProcAddress(m, name);
}
#define GetProcAddress t_GetProcAddress
#define CryptCreateHash k95_CryptCreateHash
#define CryptHashData k95_CryptHashData
#define CryptHashSessionKey k95_CryptHashSessionKey
#define CryptSetHashParam k95_CryptSetHashParam
#define CryptGetHashParam k95_CryptGetHashParam
#define CryptDestroyHash k95_CryptDestroyHash
#include "../verify/k98cdup.c"
