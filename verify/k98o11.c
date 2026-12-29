/*
 *  k98o11 - functions Office 2003 needs beyond Windows 98 (GPL v2): what KernelEx answers. Run with KernelEx; the log must
 *  be the same on Windows 95 and 98.
 *
 *    k98o11            (log k98o11.log beside the EXE; files k98o11.tm? in the temporary folder)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98o11.exe k98o11.c -lole32 -lgdi32 -luser32 -luuid
 */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <stdio.h>
#include <string.h>

static FILE* f;
static char dir[MAX_PATH];
#define GP(dll, name) GetProcAddress(LoadLibraryA(dll), name)
static WCHAR* W(const char* s) { static WCHAR b[4][300]; static int n; n = (n + 1) & 3; MultiByteToWideChar(CP_ACP, 0, s, -1, b[n], 300); return b[n]; }
static const char* A(const WCHAR* s) { static char b[4][300]; static int n; n = (n + 1) & 3; b[n][0] = 0; WideCharToMultiByte(CP_ACP, 0, s, -1, b[n], 300, NULL, NULL); return b[n]; }
static char* tmp(const char* n) { static char b[MAX_PATH]; sprintf(b, "%s%s", dir, n); return b; }

static void storage(void)
{
	typedef HRESULT (WINAPI *EX)(const WCHAR*, DWORD, DWORD, DWORD, void*, void*, REFIID, void**);
	EX create = (EX) GP("OLE32.DLL", "StgCreateStorageEx"), open = (EX) GP("OLE32.DLL", "StgOpenStorageEx");
	struct { USHORT v, r; ULONG sector; WCHAR* t; } o = {1, 0, 4096, NULL};
	IStorage* s = NULL; IStream* st; IPropertySetStorage* ps = NULL; HRESULT h; ULONG n; char b[8] = "";
	DWORD rw = STGM_READWRITE | STGM_SHARE_EXCLUSIVE;
	h = create(W(tmp("k98o11.tm1")), STGM_CREATE | rw, 5, 0, NULL, NULL, &IID_IStorage, (void**) &s); fprintf(f, "create docfile %08lx %d\n", h, s != NULL);
	if (s) { IStorage_CreateStream(s, W("one"), STGM_CREATE | rw, 0, 0, &st); IStream_Write(st, "hello", 5, &n); IStream_Release(st); IStorage_Release(s); } s = NULL;
	h = create(W(tmp("k98o11.tm2")), STGM_CREATE | rw, 5, 0, &o, NULL, &IID_IStorage, (void**) &s); fprintf(f, "create 4096 %08lx %d\n", h, s != NULL); if (s) IStorage_Release(s); s = NULL;
	h = create(W(tmp("k98o11.tm3")), STGM_CREATE | rw | 0x08000000, 5, 0, NULL, NULL, &IID_IStorage, (void**) &s); fprintf(f, "create simple %08lx %d\n", h, s != NULL); s = NULL;
	h = create(W(tmp("k98o11.tm3")), STGM_CREATE | rw, 3, 0, NULL, NULL, &IID_IStorage, (void**) &s); fprintf(f, "create file format %08lx %d\n", h, s != NULL); s = NULL;
	h = open(W(tmp("k98o11.tm1")), STGM_READ | STGM_SHARE_EXCLUSIVE, 4, 0, NULL, NULL, &IID_IStorage, (void**) &s); fprintf(f, "open any %08lx %d\n", h, s != NULL);
	if (s) { h = IStorage_OpenStream(s, W("one"), NULL, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &st); if (!h) { IStream_Read(st, b, 5, &n); IStream_Release(st); } fprintf(f, "  stream %08lx %s\n", h, b); IStorage_Release(s); } s = NULL;
	h = open(W(tmp("k98o11.tm1")), rw, 5, 0, NULL, NULL, &IID_IPropertySetStorage, (void**) &ps); fprintf(f, "open property sets %08lx %d\n", h, ps != NULL); if (ps) IPropertySetStorage_Release(ps);
	h = open(W(tmp("k98o11.none")), STGM_READ | STGM_SHARE_EXCLUSIVE, 5, 0, NULL, NULL, &IID_IStorage, (void**) &s); fprintf(f, "open missing %08lx %d\n", h, s != NULL);
}

static void gdi(void)
{
	HDC d = GetDC(NULL), e, m; HENHMETAFILE x; HRGN r = CreateRectRgn(0, 0, 0, 0), c; RECT b; HWND w; int n; DEVMODEW dm; BOOL ok; BYTE guard[2000]; int i;
	e = CreateEnhMetaFileW(d, NULL, NULL, NULL); fprintf(f, "EMF without description %d", e != NULL); if (e) { Rectangle(e, 0, 0, 9, 9); x = CloseEnhMetaFile(e); fprintf(f, ", description %u", GetEnhMetaFileDescriptionA(x, 0, NULL)); DeleteEnhMetaFile(x); } fprintf(f, "\n");
	e = CreateEnhMetaFileW(d, W(tmp("k98o11.tm4")), NULL, NULL); fprintf(f, "EMF file %d", e != NULL); if (e) { DeleteEnhMetaFile(CloseEnhMetaFile(e)); fprintf(f, ", there %d", GetFileAttributesA(tmp("k98o11.tm4")) != 0xFFFFFFFF); } fprintf(f, "\n");
	e = CreateEnhMetaFileW(d, NULL, NULL, L"App\0Title\0"); if (e) { x = CloseEnhMetaFile(e); fprintf(f, "EMF description %u\n", GetEnhMetaFileDescriptionA(x, 0, NULL)); DeleteEnhMetaFile(x); }
	w = CreateWindowExA(WS_EX_TOOLWINDOW, "STATIC", "", WS_POPUP | WS_VISIBLE, 120, 90, 60, 50, NULL, NULL, NULL, NULL); m = GetDC(w); c = CreateRectRgn(5, 6, 25, 36); SelectClipRgn(m, c);
	n = GetRandomRgn(m, r, 1); GetRgnBox(r, &b); fprintf(f, "clip region %d: %ld,%ld,%ld,%ld\n", n, b.left, b.top, b.right, b.bottom); SelectClipRgn(m, NULL);
	n = GetRandomRgn(m, r, 1); fprintf(f, "no clip region %d\n", n); n = GetRandomRgn(m, r, 4); GetRgnBox(r, &b); fprintf(f, "system region %d: starts at %ld,%ld\n", n, b.left, b.top); ReleaseDC(w, m); DestroyWindow(w); DeleteObject(r); DeleteObject(c); ReleaseDC(NULL, d);
	memset(guard, 0x5A, sizeof(guard)); memset(&dm, 0x5A, sizeof(dm)); dm.dmSize = sizeof(dm); dm.dmDriverExtra = 1700; memcpy(guard, &dm, sizeof(dm));
	ok = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, (DEVMODEW*) guard); memcpy(&dm, guard, sizeof(dm)); for (i = sizeof(dm); i < 2000 && guard[i] == 0x5A; i++) ;
	{ BYTE g2[400]; memset(g2, 0x5A, sizeof(g2)); ((DEVMODEW*) g2)->dmSize = 0; ((DEVMODEW*) g2)->dmDriverExtra = 0; EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, (DEVMODEW*) g2); for (i = 399; i > 0 && g2[i] == 0x5A; i--) ; fprintf(f, "size not set: %d bytes written\n", i + 1); i = 2000; }
	for (i = sizeof(dm); i < 2000 && guard[i] == 0x5A; i++) ;
	fprintf(f, "display %d: %lux%lu size %u extra %u, behind it %s\n", ok, dm.dmPelsWidth, dm.dmPelsHeight, dm.dmSize, dm.dmDriverExtra, i == 2000 ? "untouched" : "OVERWRITTEN");
	memset(guard, 0x5A, sizeof(guard)); ((DEVMODEW*) guard)->dmSize = 0xBC; ((DEVMODEW*) guard)->dmDriverExtra = 0; ok = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, (DEVMODEW*) guard); fprintf(f, "short structure %d: size %x, behind it %s\n", ok, ((DEVMODEW*) guard)->dmSize, guard[0xBC] == 0x5A ? "untouched" : "OVERWRITTEN");
	{ static const DWORD k[] = {0, 1, 1000, 32767, 32768, 40000, 65535, 65536, 100000, 0xFFFFFFFE, 0xFFFFFFFF}; DEVMODEA da;
	for (i = 0; i < 11; i++) { memset(&da, 0, sizeof(da)); da.dmSize = sizeof(da); ok = EnumDisplaySettingsA(NULL, k[i], &da); fprintf(f, "mode %lu: A %d", k[i], ok); if (ok) fprintf(f, " size %u fields %08lx", da.dmSize, da.dmFields); memset(&dm, 0, sizeof(dm)); dm.dmSize = sizeof(dm); ok = EnumDisplaySettingsW(NULL, k[i], &dm); fprintf(f, ", W %d", ok); if (ok) fprintf(f, " size %u", dm.dmSize); fprintf(f, "\n"); } }
}

static void ini(int wide)
{
	static const char* text = "\r\n; note\r\n[One]\r\nKey= value \r\nQuoted=\" q \"\r\nNumber=-42\r\n[Two Words]\r\nMSUPST MS=Folders (.pst)\r\n"; WCHAR w[300]; char b[200], p[MAX_PATH]; WCHAR bw[200]; HANDLE h; DWORD n; int i, k;
	strcpy(p, tmp("k98o11.ini")); h = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (wide) { w[0] = 0xFEFF; k = MultiByteToWideChar(CP_ACP, 0, text, -1, w + 1, 299); WriteFile(h, w, k * 2, &n, NULL); } else WriteFile(h, text, strlen(text), &n, NULL); CloseHandle(h);
#define SHOW(what, r) for (i = 0; i < (int)(r); i++) if (!b[i]) b[i] = '|'; fprintf(f, "%s ini %s %lu [%s]\n", wide ? "utf-16" : "ansi", what, (DWORD)(r), b)
	n = GetPrivateProfileStringA("one", "KEY", "def", b, 200, p); SHOW("A string", n); n = GetPrivateProfileStringA("One", "Quoted", "", b, 200, p); SHOW("A quoted", n); n = GetPrivateProfileStringA("One", "none", "def", b, 200, p); SHOW("A default", n); n = GetPrivateProfileStringA("One", NULL, "", b, 200, p); SHOW("A keys", n);
	n = GetPrivateProfileStringA("Two Words", "MSUPST MS", "", b, 8, p); SHOW("A cut", n); n = GetPrivateProfileSectionNamesA(b, 200, p); SHOW("A sections", n); fprintf(f, "%s ini A number %d\n", wide ? "utf-16" : "ansi", (int) GetPrivateProfileIntA("One", "Number", 7, p));
	n = GetPrivateProfileStringW(L"Two Words", L"MSUPST MS", L"", bw, 200, W(p)); strcpy(b, A(bw)); SHOW("W string", n); fprintf(f, "%s ini W number %d\n", wide ? "utf-16" : "ansi", (int) GetPrivateProfileIntW(L"One", L"Number", 7, W(p)));
	fprintf(f, "write %d %d %d\n", WritePrivateProfileStringW(L"One", L"Key", L"new", W(p)), WritePrivateProfileStringA("Three", "k", "v", p), WritePrivateProfileStringA("One", "Number", NULL, p)); WritePrivateProfileStringA(NULL, NULL, NULL, p);
	n = GetPrivateProfileStringA("One", "Key", "def", b, 200, p); SHOW("changed", n); n = GetPrivateProfileStringA("One", NULL, "", b, 200, p); SHOW("keys now", n); n = GetPrivateProfileStringA("Three", "k", "def", b, 200, p); SHOW("added", n);
	h = CreateFileA(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); ReadFile(h, b, 2, &n, NULL); CloseHandle(h); fprintf(f, "still %s\n", (BYTE) b[0] == 0xFF && (BYTE) b[1] == 0xFE ? "utf-16" : "ansi"); DeleteFileA(p);
}

/* what is in a file in UTF-16, on one line */
static void show_file(const char* what, const char* p)
{
	WCHAR w[600]; char b[700]; DWORD n; int i; HANDLE h = CreateFileA(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
	memset(w, 0, sizeof(w)); ReadFile(h, w, sizeof(w) - 2, &n, NULL); CloseHandle(h); b[0] = 0; WideCharToMultiByte(CP_ACP, 0, w + 1, -1, b, sizeof(b), NULL, NULL);
	for (i = 0; b[i]; i++) if (b[i] == '\r') b[i] = ' '; else if (b[i] == '\n') b[i] = '/'; fprintf(f, "%s, %lu bytes: %s\n", what, n, b);
}

/* files in UTF-16: names that come twice, whole sections, structures, long lists, a change right after another one */
static void ini2(void)
{
	static const char text[] = "[S]\r\ndev=a\r\ndev=b\r\nx=1\r\n[T]\r\nt=1\r\n[S]\r\ndev=c\r\nlast=2"; WCHAR w[300]; char p[MAX_PATH], b[300], *big; HANDLE h; DWORD n; int i, k; BYTE d[5] = {1, 0xAB, 0xFF, 0, 0x7E}, e[5]; BOOL r;
	strcpy(p, tmp("k98o11.ini")); w[0] = 0xFEFF; k = MultiByteToWideChar(CP_ACP, 0, text, -1, w + 1, 299); h = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); WriteFile(h, w, k * 2, &n, NULL); CloseHandle(h);
	n = GetPrivateProfileStringA("S", "last", "none", b, 300, p); fprintf(f, "key of the second section [%s]\n", b);
	WritePrivateProfileStringA("S", "dev", "new", p); show_file("one of two keys", p); WritePrivateProfileStringA("S", "dev", NULL, p); show_file("deleted", p);
	WritePrivateProfileSectionA("T", "a=1\0b=2\0", p); show_file("section written", p); WritePrivateProfileSectionW(L"New", L"n=9\0", W(p)); show_file("section added", p); WritePrivateProfileSectionA("T", NULL, p); show_file("section removed", p); WritePrivateProfileStringA("S", NULL, NULL, p); show_file("first section removed", p);
	r = WritePrivateProfileStructA("New", "st", d, 5, p); memset(e, 0, 5); fprintf(f, "structure %d", r); r = GetPrivateProfileStructW(L"New", L"st", e, 5, W(p)); fprintf(f, ", read %d %d", r, !memcmp(d, e, 5)); SetLastError(0); r = GetPrivateProfileStructA("New", "st", e, 4, p); fprintf(f, ", wrong size %d %lu", r, GetLastError()); WritePrivateProfileStringA("New", "st", "01ABFF007E00", p); SetLastError(0); r = GetPrivateProfileStructA("New", "st", e, 5, p); fprintf(f, ", wrong sum %d %lu\n", r, GetLastError()); show_file("then", p);
	for (i = 0; i < 6; i++) { WCHAR c; h = CreateFileA(p, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL); SetFilePointer(h, 2 * 1 + 2 * 0, NULL, FILE_BEGIN); ReadFile(h, w, 400, &n, NULL); for (k = 0; k < 190 && !(w[k] == 'n' && w[k + 1] == '='); k++) ; c = '0' + i; SetFilePointer(h, 2 + (k + 2) * 2, NULL, FILE_BEGIN); WriteFile(h, &c, 2, &n, NULL); CloseHandle(h); GetPrivateProfileStringA("New", "n", "", b, 300, p); fprintf(f, "%s", b); } fprintf(f, " changed behind its back\n");
	big = HeapAlloc(GetProcessHeap(), 0, 100000); for (n = 0, i = 0; i < 1500; i++) n += sprintf(big + n, "k%d=%d", i, i) + 1; big[n] = 0; r = WritePrivateProfileSectionA("Big", big, p); n = GetPrivateProfileStringA("Big", NULL, "", big, 100000, p); fprintf(f, "1500 keys %d: list %lu, last %s\n", r, n, big + n - 6);
	n = GetPrivateProfileStringA("Big", "k7", "", big, 0x7FFFFFFF, p); fprintf(f, "huge size %lu %s\n", n, big); n = GetPrivateProfileStringA("Big", NULL, "", b, 12, p); fprintf(f, "short list %lu %d %d\n", n, b[10], b[11]); HeapFree(GetProcessHeap(), 0, big); DeleteFileA(p);
}

static DWORD WINAPI other_thread(LPVOID p) { HANDLE t; SetLastError(0); *(int*) p = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &t) ? 1 : -(int) GetLastError(); return 0; }
static void tokens(void)
{
	HANDLE t, h; DWORD id; int o = 5; BOOL r; SetLastError(0);
	r = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &t); fprintf(f, "thread token %d error %lu\n", r, GetLastError()); r = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t); fprintf(f, "process token %d\n", r);
	r = ImpersonateSelf(SecurityImpersonation); fprintf(f, "impersonate %d, token %d", r, OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &t)); h = CreateThread(NULL, 0, other_thread, &o, 0, &id); WaitForSingleObject(h, INFINITE); fprintf(f, ", another thread %d", o);
	r = RevertToSelf(); fprintf(f, ", revert %d, token %d\n", r, OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &t));
}

static LRESULT CALLBACK wnd(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcA(h, m, w, l); }
static void windows(void)
{
	WNDCLASSA c; HWND w; HMODULE d; HANDLE i; ICONINFO ii; HRESULT (WINAPI *al)(void*, void*) = (void*) GP("OLE32.DLL", "CoAllowSetForegroundWindow"); DWORD (WINAPI *cp)(void*, void*, void*, void*) = (void*) GP("NETAPI32.DLL", "NetUserChangePassword"); ULONG (WINAPI *rt)(void*, void*, const GUID*, ULONG, void*, void*, void*, ULONGLONG*) = (void*) GP("ADVAPI32.DLL", "RegisterTraceGuidsW"); ULONGLONG th = 0; char n[MAX_PATH];
	memset(&c, 0, sizeof(c)); c.lpfnWndProc = wnd; c.lpszClassName = "k98o11dll"; c.hInstance = GetModuleHandleA("OLE32.DLL"); fprintf(f, "class of a DLL %d", RegisterClassA(&c) != 0);
	w = CreateWindowExW(0, L"k98o11dll", L"x", WS_POPUP, 0, 0, 9, 9, NULL, NULL, NULL, NULL); fprintf(f, ", window without instance %d", w != NULL); if (w) DestroyWindow(w); SetLastError(0); w = CreateWindowExW(0, L"k98o11no", L"x", WS_POPUP, 0, 0, 9, 9, NULL, NULL, NULL, NULL); fprintf(f, ", no such class %d error %lu\n", w != NULL, GetLastError());
	GetSystemDirectoryA(n, sizeof(n)); strcat(n, "\\SHELL32.DLL"); d = LoadLibraryExA(n, NULL, LOAD_LIBRARY_AS_DATAFILE); fprintf(f, "data file %d", d && ((DWORD) d & 3)); i = LoadImageW(d, MAKEINTRESOURCEW(2), IMAGE_ICON, 32, 32, 0); fprintf(f, ", icon %d", i != NULL); if (i && GetIconInfo(i, &ii)) { BITMAP b; GetObjectA(ii.hbmMask, sizeof(b), &b); fprintf(f, " %ldx%ld", b.bmWidth, b.bmHeight); }
	fprintf(f, ", LoadIcon same %d, missing %d\n", LoadIconW((HINSTANCE) d, MAKEINTRESOURCEW(2)) == LoadIconW((HINSTANCE) d, MAKEINTRESOURCEW(2)), LoadImageW(d, MAKEINTRESOURCEW(31999), IMAGE_ICON, 32, 32, 0) != NULL);
	if (rt) { GUID g; memset(&g, 0, sizeof(g)); rt(NULL, NULL, &g, 0, NULL, NULL, NULL, &th); }
	fprintf(f, "CoAllowSetForegroundWindow %08lx, NetUserChangePassword %lu, RegisterTraceGuids %lu %d\n", al ? al(NULL, NULL) : 1, cp ? cp(NULL, NULL, NULL, NULL) : 1, rt ? rt(NULL, NULL, NULL, 0, NULL, NULL, NULL, &th) : 1, th != 0);
}

static void inf(void)
{
	static const char text[] = "[Version]\r\nSignature=\"$CHICAGO$\"\r\n[List]\r\na=one,\"two words\",3\r\nb=x\r\n"; WCHAR w[200], b[60]; char p[MAX_PATH]; HANDLE h, x; DWORD n; struct { void *a, *b; UINT c, d; } c; BOOL r; int k;
	HANDLE (WINAPI *op)(LPCWSTR, LPCWSTR, DWORD, UINT*) = (void*) GP("SETUPAPI.DLL", "SetupOpenInfFileW"); BOOL (WINAPI *ff)(HANDLE, LPCWSTR, LPCWSTR, void*) = (void*) GP("SETUPAPI.DLL", "SetupFindFirstLineW"); BOOL (WINAPI *gs)(void*, DWORD, LPWSTR, DWORD, DWORD*) = (void*) GP("SETUPAPI.DLL", "SetupGetStringFieldW"); void (WINAPI *cl)(HANDLE) = (void*) GP("SETUPAPI.DLL", "SetupCloseInfFile");
	strcpy(p, tmp("k98o11.inf")); w[0] = 0xFEFF; k = MultiByteToWideChar(CP_ACP, 0, text, -1, w + 1, 199) - 1; h = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); WriteFile(h, w, (k + 1) * 2, &n, NULL); CloseHandle(h);
	x = op(W(p), NULL, 2, NULL); fprintf(f, "INF in utf-16 %d", x != INVALID_HANDLE_VALUE); if (x != INVALID_HANDLE_VALUE) { r = ff(x, L"List", L"a", &c); fprintf(f, ", line %d", r); r = gs(&c, 2, NULL, 0, &n); fprintf(f, ", size %d %lu", r, n); r = gs(&c, 2, b, 4, &n); fprintf(f, ", small %d %lu", r, GetLastError()); r = gs(&c, 2, b, 60, &n); fprintf(f, ", field %d %s", r, A(b)); cl(x); } fprintf(f, "\n");
	{ char q[MAX_PATH]; GetWindowsDirectoryA(q, sizeof(q)); strcat(q, "\\INF\\k98o11t.inf"); CopyFileA(p, q, FALSE); x = op(L"k98o11t.inf", NULL, 2, NULL); fprintf(f, "INF by plain name %d\n", x != INVALID_HANDLE_VALUE); if (x != INVALID_HANDLE_VALUE) cl(x); DeleteFileA(q); }
	DeleteFileA(p);
}

int main(void)
{
	char path[MAX_PATH], *p; int i; GetModuleFileNameA(NULL, path, sizeof(path)); p = strrchr(path, '\\'); strcpy(p ? p + 1 : path, "k98o11.log"); if (!(f = fopen(path, "w"))) return 1;
	GetTempPathA(sizeof(dir), dir); CoInitialize(NULL);
	storage(); fflush(f); gdi(); fflush(f); ini(0); ini(1); ini2(); fflush(f); tokens(); fflush(f); windows(); fflush(f); inf();
	for (i = 1; i < 5; i++) { char n[20]; sprintf(n, "k98o11.tm%d", i); DeleteFileA(tmp(n)); } fprintf(f, "end\n"); fclose(f); return 0;
}
