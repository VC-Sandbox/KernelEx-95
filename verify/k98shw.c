/*
 *  k98shw - SHLWAPI 4.70's wide-character functions as Windows 98 SE answers them (GPL v2).
 *  Windows 95's SHLWAPI 4.70 calls USER32's CharNextW/CharPrevW/CharUpperW/CharLowerW, which 95 only has as stubs,
 *  so many of its W functions crash there. Runs one case per process (a crash ends only that run) and prints one
 *  line: the function and its results, for all 73 W exports of SHLWAPI 4.70 (registry cases use HKCU\Software\K98SHW).
 *    k98shw N >> k98shw.log      (N = 0 .. 72, one run each; 9x COMMAND.COM has no counting loop)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98shw.exe k98shw.c
 *         -lshlwapi -luser32 -ladvapi32
 */
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#define P(...) printf(__VA_ARGS__)
#define S(x) ((x) ? (x) : L"(null)")
typedef BOOL (WINAPI *IntlStrEqWorkerW_t)(BOOL,LPCWSTR,LPCWSTR,int);
int main(int c, char** v)
{
	static WCHAR w[MAX_PATH], o[MAX_PATH]; LPWSTR r; int n = atoi(v[1]), i; HKEY k; DWORD t, cb; LONG e; LONGLONG ll;
	setvbuf(stdout, 0, _IONBF, 0);
	switch (n) {
	case 0: { HMODULE h = GetModuleHandleA("SHLWAPI.DLL"); IntlStrEqWorkerW_t f = (IntlStrEqWorkerW_t) GetProcAddress(h, "IntlStrEqWorkerW"); P("IntlStrEqWorkerW %d %d\n", f(TRUE, L"abc", L"ABC", 3), f(FALSE, L"abc", L"ABC", 3)); } break;
	case 1: lstrcpyW(w, L"C:\\a"); r = PathAddBackslashW(w); P("PathAddBackslashW '%ls' %d\n", w, r ? (int)(r - w) : -1); break;
	case 2: lstrcpyW(w, L"C:\\a"); P("PathAddExtensionW %d '%ls'\n", PathAddExtensionW(w, L".txt"), w); break;
	case 3: lstrcpyW(w, L"C:\\a"); P("PathAppendW %d '%ls'\n", PathAppendW(w, L"b\\c.txt"), w); break;
	case 4: P("PathBuildRootW '%ls'\n", S(PathBuildRootW(w, 3))); break;
	case 5: P("PathCanonicalizeW %d '%ls'\n", PathCanonicalizeW(w, L"C:\\a\\.\\b\\..\\c"), w); break;
	case 6: P("PathCombineW '%ls'\n", S(PathCombineW(w, L"C:\\a", L"..\\b.txt"))); break;
	case 7: i = PathCommonPrefixW(L"C:\\a\\b\\c", L"C:\\a\\b\\d", w); P("PathCommonPrefixW %d '%ls'\n", i, w); break;
	case 8: i = PathCompactPathExW(w, L"C:\\Program Files\\Some Long Folder\\file.txt", 20, 0); P("PathCompactPathExW %d '%ls'\n", i, w); break;
	case 9: { HDC dc = GetDC(0); lstrcpyW(w, L"C:\\Program Files\\Some Long Folder\\file.txt"); i = PathCompactPathW(dc, w, 100); ReleaseDC(0, dc); P("PathCompactPathW %d '%ls'\n", i, w); } break;
	case 10: P("PathFileExistsW %d %d\n", PathFileExistsW(L"C:\\WINDOWS"), PathFileExistsW(L"C:\\nonexist.zz")); break;
	case 11: P("PathFindExtensionW '%ls'\n", PathFindExtensionW(L"C:\\a.b\\c.txt")); break;
	case 12: P("PathFindFileNameW '%ls'\n", PathFindFileNameW(L"C:\\a\\b.txt")); break;
	case 13: P("PathFindNextComponentW '%ls'\n", S(PathFindNextComponentW(L"C:\\a\\b"))); break;
	case 14: lstrcpyW(w, L"notepad.exe"); P("PathFindOnPathW %d '%ls'\n", PathFindOnPathW(w, NULL), w); break;
	case 15: P("PathGetArgsW '%ls' '%ls'\n", PathGetArgsW(L"\"C:\\a b\\x.exe\" -p 1"), PathGetArgsW(L"C:\\x.exe")); break;
	case 16: P("PathGetDriveNumberW %d %d\n", PathGetDriveNumberW(L"D:\\x"), PathGetDriveNumberW(L"\\\\s\\x")); break;
	case 17: P("PathIsDirectoryW %d %d\n", PathIsDirectoryW(L"C:\\WINDOWS") != 0, PathIsDirectoryW(L"C:\\nonexist.zz") != 0); break;
	case 18: P("PathIsFileSpecW %d %d\n", PathIsFileSpecW(L"a.txt"), PathIsFileSpecW(L"C:\\a.txt")); break;
	case 19: P("PathIsPrefixW %d %d\n", PathIsPrefixW(L"C:\\a", L"C:\\a\\b"), PathIsPrefixW(L"C:\\b", L"C:\\a\\b")); break;
	case 20: P("PathIsRelativeW %d %d\n", PathIsRelativeW(L"a\\b"), PathIsRelativeW(L"C:\\a")); break;
	case 21: P("PathIsRootW %d %d %d\n", PathIsRootW(L"C:\\"), PathIsRootW(L"C:\\a"), PathIsRootW(L"\\\\s\\sh")); break;
	case 22: P("PathIsSameRootW %d %d\n", PathIsSameRootW(L"C:\\a", L"C:\\b"), PathIsSameRootW(L"C:\\a", L"D:\\a")); break;
	case 23: P("PathIsUNCW %d %d\n", PathIsUNCW(L"\\\\s\\x"), PathIsUNCW(L"C:\\x")); break;
	case 24: P("PathIsURLW %d %d\n", PathIsURLW(L"http://a/b"), PathIsURLW(L"C:\\x")); break;
	case 25: lstrcpyW(w, L"C:\\WINDOWS\\SYSTEM"); P("PathMakePrettyW %d '%ls'\n", PathMakePrettyW(w), w); break;
	case 26: P("PathMatchSpecW %d %d\n", PathMatchSpecW(L"a.txt", L"*.txt"), PathMatchSpecW(L"a.doc", L"*.txt;*.log")); break;
	case 27: lstrcpyW(w, L"C:\\a.dll,5"); i = PathParseIconLocationW(w); P("PathParseIconLocationW %d '%ls'\n", i, w); break;
	case 28: lstrcpyW(w, L"C:\\a b"); PathQuoteSpacesW(w); P("PathQuoteSpacesW '%ls'\n", w); break;
	case 29: P("PathRelativePathToW %d '%ls'\n", PathRelativePathToW(w, L"C:\\a\\b", FILE_ATTRIBUTE_DIRECTORY, L"C:\\a\\c\\d.txt", 0), w); break;
	case 30: lstrcpyW(w, L"C:\\x.exe -p 1"); PathRemoveArgsW(w); P("PathRemoveArgsW '%ls'\n", w); break;
	case 31: lstrcpyW(w, L"C:\\a\\"); r = PathRemoveBackslashW(w); P("PathRemoveBackslashW '%ls' %d\n", w, r ? (int)(r - w) : -1); break;
	case 32: lstrcpyW(w, L"  a b  "); PathRemoveBlanksW(w); P("PathRemoveBlanksW '%ls'\n", w); break;
	case 33: lstrcpyW(w, L"C:\\a\\b.txt"); PathRemoveExtensionW(w); P("PathRemoveExtensionW '%ls'\n", w); break;
	case 34: lstrcpyW(w, L"C:\\a\\b.txt"); P("PathRemoveFileSpecW %d '%ls'\n", PathRemoveFileSpecW(w), w); break;
	case 35: lstrcpyW(w, L"C:\\a\\b.txt"); P("PathRenameExtensionW %d '%ls'\n", PathRenameExtensionW(w, L".doc"), w); break;
	case 36: P("PathSearchAndQualifyW %d '%ls'\n", PathSearchAndQualifyW(L"C:\\WINDOWS\\..\\x.txt", w, MAX_PATH), w); break;
	case 37: { HWND d = CreateWindowA("STATIC", "", 0, 0, 0, 50, 20, 0, 0, 0, 0); HWND s = CreateWindowA("STATIC", "", WS_CHILD, 0, 0, 50, 20, d, (HMENU) 5, 0, 0); char a[MAX_PATH] = ""; PathSetDlgItemPathW(d, 5, L"C:\\Program Files\\Long Folder Name\\file.txt"); GetWindowTextA(s, a, sizeof(a)); P("PathSetDlgItemPathW '%s'\n", a); } break;
	case 38: P("PathSkipRootW '%ls'\n", S(PathSkipRootW(L"C:\\a\\b"))); break;
	case 39: lstrcpyW(w, L"C:\\a\\b.txt"); PathStripPathW(w); P("PathStripPathW '%ls'\n", w); break;
	case 40: lstrcpyW(w, L"C:\\a\\b.txt"); P("PathStripToRootW %d '%ls'\n", PathStripToRootW(w), w); break;
	case 41: lstrcpyW(w, L"\"C:\\a b\""); PathUnquoteSpacesW(w); P("PathUnquoteSpacesW '%ls'\n", w); break;
	case 42: RegCreateKeyA(HKEY_CURRENT_USER, "Software\\K98SHW\\sub", &k); RegCloseKey(k); { LONG a = SHDeleteEmptyKeyW(HKEY_CURRENT_USER, L"Software\\K98SHW\\sub"); LONG b = SHDeleteEmptyKeyW(HKEY_CURRENT_USER, L"Software\\K98SHW"); P("SHDeleteEmptyKeyW %ld %ld\n", a, b); } break;
	case 43: RegCreateKeyA(HKEY_CURRENT_USER, "Software\\K98SHW\\a\\b", &k); RegCloseKey(k); P("SHDeleteKeyW %ld\n", SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\K98SHW")); break;
	case 44: RegCreateKeyA(HKEY_CURRENT_USER, "Software\\K98SHW", &k); RegCloseKey(k); { DWORD (WINAPI *f)(HKEY, LPCWSTR) = (DWORD (WINAPI *)(HKEY, LPCWSTR)) GetProcAddress(GetModuleHandleA("SHLWAPI.DLL"), "SHDeleteOrphanKeyW"); P("SHDeleteOrphanKeyW %ld\n", f(HKEY_CURRENT_USER, L"Software\\K98SHW")); } break;
	case 45: SHSetValueW(HKEY_CURRENT_USER, L"Software\\K98SHW", L"v", REG_SZ, L"x", 4); { LONG a = SHDeleteValueW(HKEY_CURRENT_USER, L"Software\\K98SHW", L"v"); LONG b = SHDeleteValueW(HKEY_CURRENT_USER, L"Software\\K98SHW", L"v"); P("SHDeleteValueW %ld %ld\n", a, b); } break;
	case 46: SHSetValueW(HKEY_CURRENT_USER, L"Software\\K98SHW", L"v", REG_SZ, L"hello", 12); cb = sizeof(w); e = SHGetValueW(HKEY_CURRENT_USER, L"Software\\K98SHW", L"v", &t, w, &cb); P("SHGetValueW %ld %lu %lu '%ls'\n", e, t, cb, w); break;
	case 47: RegCreateKeyA(HKEY_CURRENT_USER, "Software\\K98SHW", &k); RegSetValueExA(k, "v", 0, REG_SZ, (BYTE*) "hi", 3); cb = sizeof(w); e = SHQueryValueExW(k, L"v", 0, &t, w, &cb); RegCloseKey(k); P("SHQueryValueExW %ld %lu %lu '%ls'\n", e, t, cb, w); break;
	case 48: e = SHSetValueW(HKEY_CURRENT_USER, L"Software\\K98SHW", L"s", REG_SZ, L"wide", 10); cb = sizeof(o); RegOpenKeyA(HKEY_CURRENT_USER, "Software\\K98SHW", &k); RegQueryValueExA(k, "s", 0, &t, (BYTE*) o, &cb); RegCloseKey(k); P("SHSetValueW %ld %lu %lu '%s'\n", e, t, cb, (char*) o); break;
	case 49: P("StrCSpnIW %d\n", StrCSpnIW(L"abcDEF", L"d")); break;
	case 50: P("StrCSpnW %d\n", StrCSpnW(L"abcdef", L"dx")); break;
	case 51: lstrcpyW(w, L"ab"); P("StrCatW '%ls'\n", StrCatW(w, L"cd")); break;
	case 52: P("StrChrIW '%ls'\n", S(StrChrIW(L"abcDEF", L'd'))); break;
	case 53: P("StrChrW '%ls'\n", S(StrChrW(L"abcdef", L'd'))); break;
	case 54: P("StrCmpIW %d %d\n", StrCmpIW(L"abc", L"ABC"), StrCmpIW(L"abc", L"abd") < 0); break;
	case 55: P("StrCmpNIW %d\n", StrCmpNIW(L"abcX", L"ABCy", 3)); break;
	case 56: P("StrCmpNW %d %d\n", StrCmpNW(L"abcX", L"abcy", 3), StrCmpNW(L"abc", L"abd", 3) < 0); break;
	case 57: P("StrCmpW %d %d\n", StrCmpW(L"abc", L"abc"), StrCmpW(L"abc", L"abd") < 0); break;
	case 58: P("StrCpyNW '%ls'\n", StrCpyNW(w, L"abcdef", 4)); break;
	case 59: P("StrCpyW '%ls'\n", StrCpyW(w, L"abc")); break;
	case 60: r = StrDupW(L"dup"); P("StrDupW '%ls'\n", S(r)); LocalFree(r); break;
	case 61: P("StrFormatByteSizeW '%ls'\n", S(StrFormatByteSizeW(123456789, w, MAX_PATH))); break;
	case 62: i = StrFromTimeIntervalW(w, MAX_PATH, 3723000, 6); P("StrFromTimeIntervalW %d '%ls'\n", i, w); break;
	case 63: P("StrIsIntlEqualW %d %d\n", StrIsIntlEqualW(TRUE, L"abc", L"ABC", 3), StrIsIntlEqualW(FALSE, L"abc", L"ABC", 3)); break;
	case 64: P("StrPBrkW '%ls'\n", S(StrPBrkW(L"abcdef", L"xd"))); break;
	case 65: P("StrRChrIW '%ls'\n", S(StrRChrIW(L"abAB", NULL, L'a'))); break;
	case 66: P("StrRChrW '%ls'\n", S(StrRChrW(L"abab", NULL, L'a'))); break;
	case 67: P("StrRStrIW '%ls'\n", S(StrRStrIW(L"abcABC", NULL, L"bc"))); break;
	case 68: P("StrSpnW %d\n", StrSpnW(L"aabbc", L"ab")); break;
	case 69: P("StrStrIW '%ls'\n", S(StrStrIW(L"abcDEF", L"cd"))); break;
	case 70: P("StrStrW '%ls'\n", S(StrStrW(L"abcdef", L"cd"))); break;
	case 71: i = StrToIntExW(L"0x1F", STIF_SUPPORT_HEX, (int*) &ll); P("StrToIntExW %d %d\n", i, (int) ll); break;
	case 72: P("StrToIntW %d %d\n", StrToIntW(L"-123"), StrToIntW(L"12ab")); break;
	}
	return 0;
}
