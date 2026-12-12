/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Wide-character functions of SHLWAPI 4.70 (Windows 95 OSR2) that do not work on Windows 95, for programs on
 *  Windows 95 (see k95.h). SHLWAPI 4.70 walks wide strings with USER32's CharNextW, CharPrevW, CharUpperW and
 *  CharLowerW and asks KERNEL32's wide file functions, which Windows 95 only has as "not implemented" stubs (its
 *  import table binds them to those stubs). So PathAppendW, PathFindFileNameW, PathGetArgsW and 26 other W path
 *  functions crash, PathFileExistsW/PathIsDirectoryW say no, SHGetValueW/SHQueryValueExW/SHSetValueW cut strings to
 *  one character, StrFormatByteSizeW gives NULL, StrRStrIW crashes and StrFromTimeIntervalW counts the terminator.
 *  On Windows 98 SE (SHLWAPI 5.0, a USER32 with these functions) they all work; measured case by case with
 *  verify/k98shw.c. Changing USER32 for everyone would change native 9x programs, so only programs KernelEx runs get
 *  these: each goes through the ANSI code page and SHLWAPI's own ANSI function, which work on 95, as the other
 *  k95 SHLWAPI W functions do. A newer SHLWAPI (Internet Explorer 4/5 on 95) has working W functions: then its own
 *  are called. The registry three are in k95_shlwapi_reg.c.
 */

#include "k95.h"
#include "k95shlw.h"
#include <shlwapi.h>

#define K95_WBUF (MAX_PATH * 2)

typedef struct { DWORD cbSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformID; } k95_dllversion;

/* SHLWAPI's own W function when the loaded SHLWAPI is newer than 4.70 (whose W functions are broken on 95);
 * NULL means use the ANSI route here. The answer is the same for every process until restart. */
extern "C" FARPROC k95_shlw_native_w(const char* name)
{
	static LONG state;               /* 0 unknown, 1 broken (4.70), 2 working */
	HMODULE h = GetModuleHandleA("SHLWAPI.DLL");
	if (!h)
		h = LoadLibraryA("SHLWAPI.DLL");
	if (!h)
		return NULL;
	if (!state)
	{
		HRESULT (WINAPI *ver)(k95_dllversion*) = (HRESULT (WINAPI*)(k95_dllversion*)) GetProcAddress(h, "DllGetVersion");
		k95_dllversion v;
		ZeroMemory(&v, sizeof(v));
		v.cbSize = sizeof(v);
		state = (ver && SUCCEEDED(ver(&v)) && (v.dwMajorVersion > 4 || (v.dwMajorVersion == 4 && v.dwMinorVersion > 70)))
				? 2 : 1;
	}
	return state == 2 ? GetProcAddress(h, name) : NULL;
}

/* SHLWAPI's ANSI function */
static FARPROC ansi(const char* name)
{
	return k95_shfn("SHLWAPI.DLL", name);
}

#define NATIVE(name, proto, args) \
	{ FARPROC f_ = k95_shlw_native_w(#name); if (f_) return ((proto) f_) args; }

/* W -> A into a buffer of K95_WBUF; FALSE when it does not fit */
static BOOL to_a(LPCWSTR w, char* a)
{
	if (!w)
		return FALSE;
	return WideCharToMultiByte(CP_ACP, 0, w, -1, a, K95_WBUF, NULL, NULL) > 0;
}

/* A -> W into a buffer of cch characters */
static void to_w(const char* a, LPWSTR w, int cch)
{
	if (cch > 0 && !MultiByteToWideChar(CP_ACP, 0, a, -1, w, cch))
		w[cch - 1] = 0;
}

/* the W position of a pointer into the converted string */
static LPWSTR w_at(LPCWSTR w, const char* a, const char* p)
{
	if (!p)
		return NULL;
	return (LPWSTR) w + (p > a ? MultiByteToWideChar(CP_ACP, 0, a, p - a, NULL, 0) : 0);
}

/******************************** in place ********************************/

K95API("SHLWAPI", LPWSTR, PathAddBackslashW, 4, (LPWSTR pszPath))
{
	char a[K95_WBUF];
	LPSTR (WINAPI *f)(LPSTR) = (LPSTR (WINAPI*)(LPSTR)) ansi("PathAddBackslashA");
	NATIVE(PathAddBackslashW, LPWSTR (WINAPI*)(LPWSTR), (pszPath))
	if (!f || !to_a(pszPath, a) || !f(a))
		return NULL;
	to_w(a, pszPath, MAX_PATH);
	return pszPath + k95_wlen(pszPath);
}

K95API("SHLWAPI", BOOL, PathAddExtensionW, 8, (LPWSTR pszPath, LPCWSTR pszExt))
{
	char a[K95_WBUF], e[K95_WBUF];
	BOOL (WINAPI *f)(LPSTR, LPCSTR) = (BOOL (WINAPI*)(LPSTR, LPCSTR)) ansi("PathAddExtensionA");
	BOOL r;
	NATIVE(PathAddExtensionW, BOOL (WINAPI*)(LPWSTR, LPCWSTR), (pszPath, pszExt))
	if (!f || !to_a(pszPath, a))
		return FALSE;
	r = f(a, pszExt && to_a(pszExt, e) ? e : NULL);
	if (r)
		to_w(a, pszPath, MAX_PATH);
	return r;
}

K95API("SHLWAPI", BOOL, PathAppendW, 8, (LPWSTR pszPath, LPCWSTR pszMore))
{
	char a[K95_WBUF], m[K95_WBUF];
	BOOL (WINAPI *f)(LPSTR, LPCSTR) = (BOOL (WINAPI*)(LPSTR, LPCSTR)) ansi("PathAppendA");
	BOOL r;
	NATIVE(PathAppendW, BOOL (WINAPI*)(LPWSTR, LPCWSTR), (pszPath, pszMore))
	if (!f || !to_a(pszPath, a) || !to_a(pszMore, m))
		return FALSE;
	r = f(a, m);
	if (r)
		to_w(a, pszPath, MAX_PATH);
	return r ? TRUE : FALSE;   /* 4.70's PathAppendA answers a pointer; 98's PathAppendW 1 */
}

K95API("SHLWAPI", BOOL, PathCompactPathW, 12, (HDC hDC, LPWSTR pszPath, UINT dx))
{
	char a[K95_WBUF];
	BOOL (WINAPI *f)(HDC, LPSTR, UINT) = (BOOL (WINAPI*)(HDC, LPSTR, UINT)) ansi("PathCompactPathA");
	BOOL r;
	NATIVE(PathCompactPathW, BOOL (WINAPI*)(HDC, LPWSTR, UINT), (hDC, pszPath, dx))
	if (!f || !to_a(pszPath, a))
		return FALSE;
	r = f(hDC, a, dx);
	to_w(a, pszPath, MAX_PATH);
	return r;
}

K95API("SHLWAPI", BOOL, PathFindOnPathW, 8, (LPWSTR pszFile, LPCWSTR* ppszOtherDirs))
{
	char a[K95_WBUF];
	char* dirs[33];
	LPCSTR* pdirs = NULL;
	int n = 0, i;
	BOOL r = FALSE;
	BOOL (WINAPI *f)(LPSTR, LPCSTR*) = (BOOL (WINAPI*)(LPSTR, LPCSTR*)) ansi("PathFindOnPathA");
	NATIVE(PathFindOnPathW, BOOL (WINAPI*)(LPWSTR, LPCWSTR*), (pszFile, ppszOtherDirs))
	if (!f || !to_a(pszFile, a))
		return FALSE;
	if (ppszOtherDirs)
	{
		for (n = 0 ; n < 32 && ppszOtherDirs[n] ; n++)
			dirs[n] = k95_w2a(ppszOtherDirs[n]);
		dirs[n] = NULL;
		pdirs = (LPCSTR*) dirs;
	}
	r = f(a, pdirs);
	if (r)
		to_w(a, pszFile, MAX_PATH);
	for (i = 0 ; i < n ; i++)
		k95_free(dirs[i]);
	return r;
}

/* as measured on Windows 98 SE (verify/k98shw.c and more inputs): TRUE when the path has no lowercase letter,
 * FALSE otherwise; 98's PathMakePrettyW never changes the string (its ANSI sibling lowercases) */
K95API("SHLWAPI", BOOL, PathMakePrettyW, 4, (LPWSTR pszPath))
{
	LPCWSTR p;
	NATIVE(PathMakePrettyW, BOOL (WINAPI*)(LPWSTR), (pszPath))
	if (!pszPath)
		return FALSE;
	for (p = pszPath ; *p ; p++)
	{
		char c[4];
		int n = WideCharToMultiByte(CP_ACP, 0, p, 1, c, sizeof(c), NULL, NULL);
		if (n == 1 && IsCharLowerA(c[0]))
			return FALSE;
	}
	return TRUE;
}

K95API("SHLWAPI", int, PathParseIconLocationW, 4, (LPWSTR pszIconFile))
{
	char a[K95_WBUF];
	int (WINAPI *f)(LPSTR) = (int (WINAPI*)(LPSTR)) ansi("PathParseIconLocationA");
	int r;
	NATIVE(PathParseIconLocationW, int (WINAPI*)(LPWSTR), (pszIconFile))
	if (!f || !to_a(pszIconFile, a))
		return 0;
	r = f(a);
	to_w(a, pszIconFile, MAX_PATH);
	return r;
}

/* bodies of the void and BOOL in-place functions of one path argument (the K95API lines stay written out:
 * tools/k95gen.py finds them in the source text) */
#define INPLACE_VOID(name) \
{ \
	char a[K95_WBUF]; \
	void (WINAPI *f)(LPSTR) = (void (WINAPI*)(LPSTR)) ansi(#name "A"); \
	FARPROC n_ = k95_shlw_native_w(#name "W"); \
	if (n_) { ((void (WINAPI*)(LPWSTR)) n_)(pszPath); return; } \
	if (!f || !to_a(pszPath, a)) return; \
	f(a); \
	to_w(a, pszPath, MAX_PATH); \
}

#define INPLACE_BOOL(name) \
{ \
	char a[K95_WBUF]; \
	BOOL (WINAPI *f)(LPSTR) = (BOOL (WINAPI*)(LPSTR)) ansi(#name "A"); \
	BOOL r; \
	NATIVE(name##W, BOOL (WINAPI*)(LPWSTR), (pszPath)) \
	if (!f || !to_a(pszPath, a)) return FALSE; \
	r = f(a); \
	to_w(a, pszPath, MAX_PATH); \
	return r; \
}

K95API("SHLWAPI", void, PathRemoveArgsW, 4, (LPWSTR pszPath)) INPLACE_VOID(PathRemoveArgs)
K95API("SHLWAPI", void, PathRemoveBlanksW, 4, (LPWSTR pszPath)) INPLACE_VOID(PathRemoveBlanks)
K95API("SHLWAPI", void, PathRemoveExtensionW, 4, (LPWSTR pszPath)) INPLACE_VOID(PathRemoveExtension)
K95API("SHLWAPI", void, PathStripPathW, 4, (LPWSTR pszPath)) INPLACE_VOID(PathStripPath)
K95API("SHLWAPI", BOOL, PathRemoveFileSpecW, 4, (LPWSTR pszPath)) INPLACE_BOOL(PathRemoveFileSpec)
K95API("SHLWAPI", BOOL, PathStripToRootW, 4, (LPWSTR pszPath)) INPLACE_BOOL(PathStripToRoot)

K95API("SHLWAPI", BOOL, PathRenameExtensionW, 8, (LPWSTR pszPath, LPCWSTR pszExt))
{
	char a[K95_WBUF], e[K95_WBUF];
	BOOL (WINAPI *f)(LPSTR, LPCSTR) = (BOOL (WINAPI*)(LPSTR, LPCSTR)) ansi("PathRenameExtensionA");
	BOOL r;
	NATIVE(PathRenameExtensionW, BOOL (WINAPI*)(LPWSTR, LPCWSTR), (pszPath, pszExt))
	if (!f || !to_a(pszPath, a) || !to_a(pszExt, e))
		return FALSE;
	r = f(a, e);
	if (r)
		to_w(a, pszPath, MAX_PATH);
	return r;
}

/******************************** results in an output buffer ********************************/

K95API("SHLWAPI", LPWSTR, PathCombineW, 12, (LPWSTR pszDest, LPCWSTR pszDir, LPCWSTR pszFile))
{
	char a[K95_WBUF], d[K95_WBUF], fl[K95_WBUF];
	LPSTR (WINAPI *f)(LPSTR, LPCSTR, LPCSTR) = (LPSTR (WINAPI*)(LPSTR, LPCSTR, LPCSTR)) ansi("PathCombineA");
	NATIVE(PathCombineW, LPWSTR (WINAPI*)(LPWSTR, LPCWSTR, LPCWSTR), (pszDest, pszDir, pszFile))
	if (!f || !pszDest)
		return NULL;
	if (!f(a, pszDir && to_a(pszDir, d) ? d : NULL, pszFile && to_a(pszFile, fl) ? fl : NULL))
	{
		pszDest[0] = 0;
		return NULL;
	}
	to_w(a, pszDest, MAX_PATH);
	return pszDest;
}

K95API("SHLWAPI", int, PathCommonPrefixW, 12, (LPCWSTR pszFile1, LPCWSTR pszFile2, LPWSTR achPath))
{
	char a1[K95_WBUF], a2[K95_WBUF], out[K95_WBUF];
	int (WINAPI *f)(LPCSTR, LPCSTR, LPSTR) = (int (WINAPI*)(LPCSTR, LPCSTR, LPSTR)) ansi("PathCommonPrefixA");
	int r;
	NATIVE(PathCommonPrefixW, int (WINAPI*)(LPCWSTR, LPCWSTR, LPWSTR), (pszFile1, pszFile2, achPath))
	if (!f || !to_a(pszFile1, a1) || !to_a(pszFile2, a2))
		return 0;
	out[0] = 0;
	r = f(a1, a2, out);
	if (achPath)
		to_w(out, achPath, MAX_PATH);
	/* the length in characters of the common part of the first path */
	return r > 0 ? MultiByteToWideChar(CP_ACP, 0, a1, r, NULL, 0) : r;
}

K95API("SHLWAPI", BOOL, PathCompactPathExW, 16, (LPWSTR pszOut, LPCWSTR pszSrc, UINT cchMax, DWORD dwFlags))
{
	char a[K95_WBUF], out[K95_WBUF];
	BOOL (WINAPI *f)(LPSTR, LPCSTR, UINT, DWORD) = (BOOL (WINAPI*)(LPSTR, LPCSTR, UINT, DWORD)) ansi("PathCompactPathExA");
	BOOL r;
	NATIVE(PathCompactPathExW, BOOL (WINAPI*)(LPWSTR, LPCWSTR, UINT, DWORD), (pszOut, pszSrc, cchMax, dwFlags))
	if (!f || !pszOut || !to_a(pszSrc, a) || cchMax > K95_WBUF)
		return FALSE;
	r = f(out, a, cchMax, dwFlags);
	if (r)
		to_w(out, pszOut, cchMax);
	return r;
}

K95API("SHLWAPI", BOOL, PathRelativePathToW, 20, (LPWSTR pszPath, LPCWSTR pszFrom, DWORD dwAttrFrom, LPCWSTR pszTo,
		DWORD dwAttrTo))
{
	char out[K95_WBUF], fr[K95_WBUF], to[K95_WBUF];
	BOOL (WINAPI *f)(LPSTR, LPCSTR, DWORD, LPCSTR, DWORD) =
			(BOOL (WINAPI*)(LPSTR, LPCSTR, DWORD, LPCSTR, DWORD)) ansi("PathRelativePathToA");
	BOOL r;
	NATIVE(PathRelativePathToW, BOOL (WINAPI*)(LPWSTR, LPCWSTR, DWORD, LPCWSTR, DWORD),
			(pszPath, pszFrom, dwAttrFrom, pszTo, dwAttrTo))
	if (!f || !pszPath || !to_a(pszFrom, fr) || !to_a(pszTo, to))
		return FALSE;
	out[0] = 0;
	r = f(out, fr, dwAttrFrom, to, dwAttrTo);
	to_w(out, pszPath, MAX_PATH);
	return r;
}

K95API("SHLWAPI", BOOL, PathSearchAndQualifyW, 12, (LPCWSTR pszPath, LPWSTR pszBuf, UINT cchBuf))
{
	char a[K95_WBUF], out[K95_WBUF];
	BOOL (WINAPI *f)(LPCSTR, LPSTR, UINT) = (BOOL (WINAPI*)(LPCSTR, LPSTR, UINT)) ansi("PathSearchAndQualifyA");
	BOOL r;
	NATIVE(PathSearchAndQualifyW, BOOL (WINAPI*)(LPCWSTR, LPWSTR, UINT), (pszPath, pszBuf, cchBuf))
	if (!f || !pszBuf || !to_a(pszPath, a))
		return FALSE;
	out[0] = 0;
	r = f(a, out, cchBuf < K95_WBUF ? cchBuf : K95_WBUF);
	to_w(out, pszBuf, cchBuf);
	return r;
}

/******************************** pointers into the argument ********************************/

#define POINTER_INTO(name) \
{ \
	char a[K95_WBUF]; \
	LPSTR (WINAPI *f)(LPCSTR) = (LPSTR (WINAPI*)(LPCSTR)) ansi(#name "A"); \
	NATIVE(name##W, LPWSTR (WINAPI*)(LPCWSTR), (pszPath)) \
	if (!f || !to_a(pszPath, a)) return (LPWSTR) pszPath; \
	return w_at(pszPath, a, f(a)); \
}

K95API("SHLWAPI", LPWSTR, PathFindExtensionW, 4, (LPCWSTR pszPath)) POINTER_INTO(PathFindExtension)
K95API("SHLWAPI", LPWSTR, PathFindFileNameW, 4, (LPCWSTR pszPath)) POINTER_INTO(PathFindFileName)
K95API("SHLWAPI", LPWSTR, PathGetArgsW, 4, (LPCWSTR pszPath)) POINTER_INTO(PathGetArgs)

/******************************** questions ********************************/

#define QUESTION1(name) \
{ \
	char a[K95_WBUF]; \
	BOOL (WINAPI *f)(LPCSTR) = (BOOL (WINAPI*)(LPCSTR)) ansi(#name "A"); \
	NATIVE(name##W, BOOL (WINAPI*)(LPCWSTR), (pszPath)) \
	if (!f || !to_a(pszPath, a)) return FALSE; \
	return f(a); \
}

#define QUESTION2(name) \
{ \
	char a1[K95_WBUF], a2[K95_WBUF]; \
	BOOL (WINAPI *f)(LPCSTR, LPCSTR) = (BOOL (WINAPI*)(LPCSTR, LPCSTR)) ansi(#name "A"); \
	NATIVE(name##W, BOOL (WINAPI*)(LPCWSTR, LPCWSTR), (psz1, psz2)) \
	if (!f || !to_a(psz1, a1) || !to_a(psz2, a2)) return FALSE; \
	return f(a1, a2); \
}

K95API("SHLWAPI", BOOL, PathFileExistsW, 4, (LPCWSTR pszPath)) QUESTION1(PathFileExists)
K95API("SHLWAPI", BOOL, PathIsDirectoryW, 4, (LPCWSTR pszPath)) QUESTION1(PathIsDirectory)
K95API("SHLWAPI", BOOL, PathIsFileSpecW, 4, (LPCWSTR pszPath)) QUESTION1(PathIsFileSpec)
K95API("SHLWAPI", BOOL, PathIsRootW, 4, (LPCWSTR pszPath)) QUESTION1(PathIsRoot)
K95API("SHLWAPI", BOOL, PathIsPrefixW, 8, (LPCWSTR psz1, LPCWSTR psz2)) QUESTION2(PathIsPrefix)
K95API("SHLWAPI", BOOL, PathIsSameRootW, 8, (LPCWSTR psz1, LPCWSTR psz2)) QUESTION2(PathIsSameRoot)
K95API("SHLWAPI", BOOL, PathMatchSpecW, 8, (LPCWSTR psz1, LPCWSTR psz2)) QUESTION2(PathMatchSpec)

/******************************** strings ********************************/

/* Windows 95's CompareStringW is a stub: characters are compared as k95_shlwapi.c's ChrCmpIW does (0 = equal) */
extern "C" BOOL WINAPI k95_ChrCmpIW(WCHAR, WCHAR) __asm__("_k95_ChrCmpIW@8");
extern "C" LPSTR WINAPI k95_StrFormatByteSize64A(LONGLONG, LPSTR, UINT) __asm__("_k95_StrFormatByteSize64A@16");

K95API("SHLWAPI", LPWSTR, StrFormatByteSizeW, 16, (LONGLONG qdw, LPWSTR pszBuf, UINT cchBuf))
{
	char a[64];
	NATIVE(StrFormatByteSizeW, LPWSTR (WINAPI*)(LONGLONG, LPWSTR, UINT), (qdw, pszBuf, cchBuf))
	if (!pszBuf || !cchBuf || !k95_StrFormatByteSize64A(qdw, a, sizeof(a)))
		return NULL;
	to_w(a, pszBuf, cchBuf);
	return pszBuf;
}

/* the number of characters written, without the terminator (95's 4.70 counts it, 98's 5.0 does not) */
K95API("SHLWAPI", int, StrFromTimeIntervalW, 16, (LPWSTR pszOut, UINT cchMax, DWORD dwTimeMS, int digits))
{
	char a[128];
	int (WINAPI *f)(LPSTR, UINT, DWORD, int) = (int (WINAPI*)(LPSTR, UINT, DWORD, int)) ansi("StrFromTimeIntervalA");
	NATIVE(StrFromTimeIntervalW, int (WINAPI*)(LPWSTR, UINT, DWORD, int), (pszOut, cchMax, dwTimeMS, digits))
	if (!f || !pszOut || !cchMax)
		return 0;
	a[0] = 0;
	f(a, sizeof(a), dwTimeMS, digits);
	to_w(a, pszOut, cchMax);
	return k95_wlen(pszOut);
}

/* the last occurrence of pszSearch, ignoring case, that starts before pszLast (the end when NULL) */
K95API("SHLWAPI", LPWSTR, StrRStrIW, 12, (LPCWSTR pszSource, LPCWSTR pszLast, LPCWSTR pszSearch))
{
	int n, len;
	LPCWSTR p;
	NATIVE(StrRStrIW, LPWSTR (WINAPI*)(LPCWSTR, LPCWSTR, LPCWSTR), (pszSource, pszLast, pszSearch))
	if (!pszSource || !pszSearch || !*pszSearch)
		return NULL;
	len = k95_wlen(pszSource);
	n = k95_wlen(pszSearch);
	if (!pszLast)
		pszLast = pszSource + len;
	for (p = pszLast - 1 ; p >= pszSource ; p--)
	{
		if (p + n > pszSource + len)
			continue;
		int i;
		for (i = 0 ; i < n && !k95_ChrCmpIW(p[i], pszSearch[i]) ; i++)
			;
		if (i == n)
			return (LPWSTR) p;
	}
	return NULL;
}
