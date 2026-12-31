/*
 *  cduptest.c: build-machine check of apilibs/kexbases/k95/k95_cryptdup.c (CryptDuplicateHash for Windows 95 by
 *  recording and replaying each hash), run under Wine: verify/k98cdup.c is compiled against the k95 hash functions
 *  (CryptDuplicateHash found by GetProcAddress is the k95 one). Its hash lines must equal the plain k98cdup.exe's
 *  log under Wine (Wine's own CryptDuplicateHash). The key functions are the k95 ones too: CryptDuplicateKey's
 *  lines show KernelEx 95's answers (Wine's own duplicates every key, so those lines differ by design: compare the
 *  argument-error lines with 98 SE's log instead).
 *    i686-w64-mingw32-g++ -O1 -fpermissive -w -static -o cduptest.exe tools/cduptest.c -ladvapi32
 *    i686-w64-mingw32-gcc -O1 -o k98cdup.exe verify/k98cdup.c -ladvapi32
 *    (each EXE in its own folder) wine k98cdup.exe; wine cduptest.exe; diff the two k98cdup.log
 *  Wine's own provider is not the one a Windows system has (its base provider takes DES and 56-bit keys, as
 *  Windows 2000's). To compare with a real system's log, run both EXEs with that system's own provider DLLs, taken
 *  from the user's own installation (never committed): in a scratch WINEPREFIX copy its RSABASE.DLL (and RSAENH.DLL)
 *  to system32 under those names - their DllMain opens "rsabase.dll" by name, so another name or folder fails with
 *  NTE_PROVIDER_DLL_FAIL -, set the base provider's "Image Path" to C:\windows\system32\rsabase.dll and run with
 *  WINEDLLOVERRIDES="rsabase,rsaenh=n". Key containers of those DLLs do not work under Wine (NEWKEYSET 80090020), so
 *  the [userkey] and [genprop container] lines are not comparable; every other key line is. Round 8b: with 98 SE's
 *  RSABASE.DLL 5.0.1877.3 cduptest.exe gives every base [genprop]/[genkey] line of 98 SE's log s98r7, with the 95
 *  system's 5.0.1877.7/RSAENH 5.0.1877.8 every [genprop]/[genkey] line of 95's log u95i, and k98cdup.exe (the
 *  providers alone, no KernelEx) the same key lines - only the duplicates differ (Wine's ADVAPI32 has
 *  CryptDuplicateKey, 95's has not).
 *  Round 9: the containers fail under Wine because those DLLs keep keys through Protected Storage (PSTOREC.DLL's
 *  PStoreCreateInstance; Wine's is a stub). Set HKCU\Software\Wine "Version" to win95 so that the providers take
 *  their Windows 95 code paths (with NT reported they use HKU\<SID>; the [import] and [genprop] lines are the same
 *  either way). A CryptDeriveKey that 95's providers refuse faults inside them under Wine (a read at the ALG_ID +
 *  0x10: 3DES in the base provider; after CryptSetHashParam(HP_HASHVAL) RSAENH answers error 6); Wine's own
 *  RSAENH overflows its stack at [import] "RC4 exported as SIMPLEBLOB with an RC4 key".
 */
#include <windows.h>

#define __K95_H
#define K95API(dll, ret, name, N, params) extern "C" ret WINAPI k95_##name params
typedef struct { CRITICAL_SECTION cs; void* hashlog; void* keylog; } k95_proc;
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
	if (!lstrcmpA(name, "CryptDuplicateKey"))
		return (FARPROC) k95_CryptDuplicateKey;
	return GetProcAddress(m, name);
}
#define GetProcAddress t_GetProcAddress
#define CryptCreateHash k95_CryptCreateHash
#define CryptHashData k95_CryptHashData
#define CryptHashSessionKey k95_CryptHashSessionKey
#define CryptSetHashParam k95_CryptSetHashParam
#define CryptGetHashParam k95_CryptGetHashParam
#define CryptDestroyHash k95_CryptDestroyHash
#define CryptDeriveKey k95_CryptDeriveKey
#define CryptImportKey k95_CryptImportKey
#define CryptSetKeyParam k95_CryptSetKeyParam
#define CryptEncrypt k95_CryptEncrypt
#define CryptDecrypt k95_CryptDecrypt
#define CryptGenKey k95_CryptGenKey
#define CryptGetUserKey k95_CryptGetUserKey
#define CryptDestroyKey k95_CryptDestroyKey
#include "../verify/k98cdup.c"
