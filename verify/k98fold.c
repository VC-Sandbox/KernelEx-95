/*
 *  k98fold - special folders through SHELL32 (GPL v2): for every CSIDL 0-3Fh, SHGetSpecialFolderLocation (result,
 *  the path of the PIDL, wide path), SHGetSpecialFolderPathA/W without creating. Windows 98 SE is the reference
 *  (Firefox 8 finds its profile folder with SHGetSpecialFolderLocation(CSIDL_APPDATA)).
 *    k98fold          (log k98fold.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98fold.exe k98fold.c
 *         -lshell32 -lole32
 */
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>

typedef BOOL (WINAPI *SGSFPA)(HWND, LPSTR, int, BOOL);
typedef BOOL (WINAPI *SGSFPW)(HWND, LPWSTR, int, BOOL);

int main(void)
{
	char log[MAX_PATH], *s, path[MAX_PATH], wa[MAX_PATH], win[MAX_PATH];
	WCHAR wpath[MAX_PATH];
	FILE* g;
	int c, n;
	HMODULE sh = GetModuleHandleA("SHELL32.DLL");
	SGSFPA pa = (SGSFPA) GetProcAddress(sh, "SHGetSpecialFolderPathA");
	SGSFPW pw = (SGSFPW) GetProcAddress(sh, "SHGetSpecialFolderPathW");
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98fold.log");
	g = fopen(log, "w");
	setvbuf(g, 0, _IONBF, 0);
	GetWindowsDirectoryA(win, MAX_PATH); n = strlen(win);
	fprintf(g, "k98fold version %08lx (paths: %%W = Windows directory, %%D = its drive)\n", GetVersion());
	for (c = 0; c < 0x40; c++) {
		LPITEMIDLIST pidl = 0;
		HRESULT hr;
		BOOL ok;
		char out[MAX_PATH * 2];
#define REL(p) (strncasecmp(p, win, n) == 0 ? (snprintf(out, sizeof out, "%%W%s", p + n), out) : \
		(strncasecmp(p, win, 2) == 0 ? (snprintf(out, sizeof out, "%%D%s", p + 2), out) : p))
		SetLastError(0xdead);
		hr = SHGetSpecialFolderLocation(0, c, &pidl);
		fprintf(g, "%02x loc %08lx pidl %s", c, hr, pidl ? "set" : "NULL");
		if (SUCCEEDED(hr) && pidl) {
			path[0] = 0;
			ok = SHGetPathFromIDListA(pidl, path);
			fprintf(g, " path %d \"%s\"", ok, REL(path));
			wpath[0] = 0;
			ok = SHGetPathFromIDListW(pidl, wpath);
			WideCharToMultiByte(CP_ACP, 0, wpath, -1, wa, MAX_PATH, 0, 0);
			fprintf(g, " pathW %d %s", ok, strcmp(wa, path) ? "differs" : "same");
			CoTaskMemFree(pidl);
		}
		if (pa) {
			path[0] = 0;
			ok = pa(0, path, c, FALSE);
			fprintf(g, " | pathA %d \"%s\"", ok, ok ? REL(path) : "");
		}
		if (pw) {
			wpath[0] = 0;
			ok = pw(0, wpath, c, FALSE);
			WideCharToMultiByte(CP_ACP, 0, wpath, -1, wa, MAX_PATH, 0, 0);
			fprintf(g, " | pathW %d \"%s\"", ok, ok ? REL(wa) : "");
		}
		fprintf(g, "\n");
	}
	fprintf(g, "end\n");
	fclose(g);
	return 0;
}
