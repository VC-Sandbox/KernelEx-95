/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Keys with more than 64 KB of values (k95_regbig.c). A file that includes this header after k95.h calls these functions
 *  wherever it names ADVAPI32's; on other systems than Windows 95 they are ADVAPI32's own.
 */
#ifndef __K95REGBIG_H
#define __K95REGBIG_H

extern "C" LONG k95_big_set(HKEY, LPCSTR, DWORD, DWORD, CONST BYTE*, DWORD);
extern "C" LONG k95_big_query(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
extern "C" LONG k95_big_enum(HKEY, DWORD, LPSTR, LPDWORD, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
extern "C" LONG k95_big_delete(HKEY, LPCSTR);
extern "C" LONG k95_big_info(HKEY, LPSTR, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD,
	PFILETIME);
/* the key has records besides its own */
extern "C" BOOL k95_big_has(HKEY);
extern "C" LONG WINAPI k95_RegEnumKeyA(HKEY, DWORD, LPSTR, DWORD) __asm__("_k95_RegEnumKeyA@16");
extern "C" LONG WINAPI k95_RegEnumKeyExA(HKEY, DWORD, LPSTR, LPDWORD, LPDWORD, LPSTR, LPDWORD, PFILETIME)
	__asm__("_k95_RegEnumKeyExA@32");

#ifndef K95_REGBIG_C
#define RegSetValueExA k95_big_set
#define RegQueryValueExA k95_big_query
#define RegEnumValueA k95_big_enum
#define RegDeleteValueA k95_big_delete
#define RegQueryInfoKeyA k95_big_info
#define RegEnumKeyA k95_RegEnumKeyA
#define RegEnumKeyExA k95_RegEnumKeyExA
#endif

#endif
