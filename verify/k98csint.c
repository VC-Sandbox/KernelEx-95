/*
 *  k98csint - CSIDL_INTERNET (the Internet Explorer namespace) as Windows 98 SE answers it (GPL v2).
 *  verify/k98fold.c showed that 98 SE gives S_OK and a PIDL without a path; Windows 95's SHELL32 4.00 gives
 *  E_INVALIDARG. KernelEx-95 builds the PIDL itself (apilibs/kexbasen/shell32/SHGetSpecialFolder.c). This probe prints
 *  the bytes of the PIDLs (CSIDL_INTERNET, and CSIDL_DRIVES/CSIDL_NETWORK/CSIDL_BITBUCKET for the format of the other
 *  desktop items), what the desktop folder says about the item (display names, attributes, BindToObject), the PIDL
 *  ParseDisplayName makes of "::{871C5380-42A0-1069-A2EA-08002B30309D}", SHGetSpecialFolderPathA, and the registry
 *  keys that belong to the namespace (CLSID_Internet, Desktop\NameSpace, the NoInternetIcon policy) - so 98 with and
 *  without Internet Explorer's registration can be compared with 95.
 *    k98csint                   (log k98csint.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98csint.exe k98csint.c
 *         -lshell32 -lole32 -luuid
 */
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>

#ifndef CSIDL_INTERNET
#define CSIDL_INTERNET 1
#endif

static FILE* g;

static void dump(const char* what, LPCITEMIDLIST pidl)
{
	const BYTE* p = (const BYTE*) pidl;
	int n = 0, i;
	fprintf(g, "  %s bytes:", what);
	if (!p) {
		fprintf(g, " (NULL)\n");
		return;
	}
	for (;;) {
		WORD cb = *(const WORD*) (p + n);
		if (!cb || n > 1024) break;
		n += cb;
	}
	for (i = 0; i < n + 2; i++)
		fprintf(g, " %02x", p[i]);
	fprintf(g, "\n");
}

static void strret(IShellFolder* f, LPCITEMIDLIST child, STRRET* sr, char* out)
{
	out[0] = 0;
	switch (sr->uType) {
	case STRRET_CSTR: lstrcpynA(out, sr->cStr, MAX_PATH); break;
	case STRRET_OFFSET: lstrcpynA(out, (const char*) child + sr->uOffset, MAX_PATH); break;
	case STRRET_WSTR:
		WideCharToMultiByte(CP_ACP, 0, sr->pOleStr, -1, out, MAX_PATH, NULL, NULL);
		CoTaskMemFree(sr->pOleStr);
		break;
	}
}

static void about(IShellFolder* desk, LPITEMIDLIST pidl)
{
	static const DWORD shgdn[] = { SHGDN_NORMAL, SHGDN_INFOLDER, SHGDN_FORPARSING, SHGDN_INFOLDER | SHGDN_FORPARSING };
	char s[MAX_PATH];
	STRRET sr;
	HRESULT hr;
	ULONG attr;
	IShellFolder* sub = NULL;
	int i;
	if (!pidl || !desk)
		return;
	s[0] = 0;
	fprintf(g, "  SHGetPathFromIDListA %d", SHGetPathFromIDListA(pidl, s));
	fprintf(g, " \"%s\"\n", s);
	for (i = 0; i < 4; i++) {
		memset(&sr, 0, sizeof(sr));
		hr = desk->lpVtbl->GetDisplayNameOf(desk, pidl, shgdn[i], &sr);
		strret(desk, pidl, &sr, s);
		fprintf(g, "  GetDisplayNameOf(%04lx) %08lx \"%s\"\n", shgdn[i], hr, SUCCEEDED(hr) ? s : "");
	}
	attr = 0xffffffff;
	hr = desk->lpVtbl->GetAttributesOf(desk, 1, (LPCITEMIDLIST*) &pidl, &attr);
	fprintf(g, "  GetAttributesOf %08lx attr %08lx\n", hr, attr);
	hr = desk->lpVtbl->BindToObject(desk, pidl, NULL, &IID_IShellFolder, (void**) &sub);
	fprintf(g, "  BindToObject(IShellFolder) %08lx\n", hr);
	if (SUCCEEDED(hr) && sub)
		sub->lpVtbl->Release(sub);
}

static void key(HKEY root, const char* rootname, const char* path, const char* value)
{
	HKEY k;
	char buf[MAX_PATH];
	DWORD type = 0, len = sizeof(buf);
	LONG r = RegOpenKeyExA(root, path, 0, KEY_READ, &k);
	fprintf(g, "  %s\\%s: open %ld", rootname, path, r);
	if (!r) {
		buf[0] = 0;
		r = RegQueryValueExA(k, value, NULL, &type, (BYTE*) buf, &len);
		if (!r && type == REG_DWORD)
			fprintf(g, ", %s %ld type %lu %08lx", value[0] ? value : "(default)", r, type, *(DWORD*) buf);
		else
			fprintf(g, ", %s %ld type %lu \"%s\"", value[0] ? value : "(default)", r, type,
				!r && (type == REG_SZ || type == REG_EXPAND_SZ) ? buf : "");
		RegCloseKey(k);
	}
	fprintf(g, "\n");
}

int main(void)
{
	char log[MAX_PATH], *s, path[MAX_PATH];
	static const int csidl[] = { CSIDL_INTERNET, CSIDL_INTERNET | CSIDL_FLAG_CREATE, CSIDL_DRIVES, CSIDL_NETWORK,
		CSIDL_BITBUCKET };
	static WCHAR parse[] = L"::{871C5380-42A0-1069-A2EA-08002B30309D}";
	IShellFolder* desk = NULL;
	LPMALLOC m = NULL;
	HMODULE sh;
	BOOL (WINAPI* gsfp)(HWND, LPSTR, int, BOOL);
	int i;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98csint.log");
	g = fopen(log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	CoInitialize(NULL);
	fprintf(g, "k98csint version %08lx\n", GetVersion());
	SHGetMalloc(&m);
	fprintf(g, "SHGetDesktopFolder %08lx\n", SHGetDesktopFolder(&desk));
	for (i = 0; i < (int) (sizeof(csidl) / sizeof(csidl[0])); i++) {
		LPITEMIDLIST pidl = (LPITEMIDLIST) 0x12345678;
		HRESULT hr = SHGetSpecialFolderLocation(NULL, csidl[i], &pidl);
		fprintf(g, "SHGetSpecialFolderLocation(%04x) %08lx pidl %s\n", csidl[i], hr,
			pidl == (LPITEMIDLIST) 0x12345678 ? "untouched" : pidl ? "set" : "NULL");
		if (SUCCEEDED(hr) && pidl && pidl != (LPITEMIDLIST) 0x12345678) {
			dump("pidl", pidl);
			about(desk, pidl);
			if (m) m->lpVtbl->Free(m, pidl);
		}
	}
	if (desk) {
		LPITEMIDLIST pidl = NULL;
		ULONG eaten = 0, attr = 0;
		HRESULT hr = desk->lpVtbl->ParseDisplayName(desk, NULL, NULL, parse, &eaten, &pidl, &attr);
		fprintf(g, "ParseDisplayName(::{CLSID_Internet}) %08lx\n", hr);
		if (SUCCEEDED(hr) && pidl) {
			dump("pidl", pidl);
			if (m) m->lpVtbl->Free(m, pidl);
		}
	}
	sh = GetModuleHandleA("SHELL32.DLL");
	gsfp = (BOOL (WINAPI*)(HWND, LPSTR, int, BOOL)) GetProcAddress(sh, "SHGetSpecialFolderPathA");
	if (gsfp) {
		path[0] = 0;
		fprintf(g, "SHGetSpecialFolderPathA(CSIDL_INTERNET) %d", gsfp(NULL, path, CSIDL_INTERNET, FALSE));
		fprintf(g, " \"%s\"\n", path);
	} else
		fprintf(g, "SHGetSpecialFolderPathA not exported\n");
	fprintf(g, "registry:\n");
	key(HKEY_CLASSES_ROOT, "HKCR", "CLSID\\{871C5380-42A0-1069-A2EA-08002B30309D}", "");
	key(HKEY_CLASSES_ROOT, "HKCR", "CLSID\\{871C5380-42A0-1069-A2EA-08002B30309D}\\InProcServer32", "");
	key(HKEY_CLASSES_ROOT, "HKCR", "CLSID\\{871C5380-42A0-1069-A2EA-08002B30309D}\\ShellFolder", "Attributes");
	key(HKEY_CLASSES_ROOT, "HKCR", "CLSID\\{FBF23B42-E3F0-101B-8488-00AA003E56F8}", "");
	key(HKEY_LOCAL_MACHINE, "HKLM",
		"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\{871C5380-42A0-1069-A2EA-08002B30309D}", "");
	key(HKEY_LOCAL_MACHINE, "HKLM",
		"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\{FBF23B42-E3F0-101B-8488-00AA003E56F8}", "");
	key(HKEY_CURRENT_USER, "HKCU", "Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer", "NoInternetIcon");
	key(HKEY_LOCAL_MACHINE, "HKLM", "Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer", "NoInternetIcon");
	if (desk) desk->lpVtbl->Release(desk);
	if (m) m->lpVtbl->Release(m);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
