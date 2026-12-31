/*
 *  k98stub - functions Windows 95 has only as "not implemented" stubs (or lacks) and Windows 98 SE has working
 *  (GPL v2). Logs every answer (return value, last error, out parameters) so a Windows 98 SE log and a Windows 95 +
 *  KernelEx log can be compared line by line. All functions are looked up with GetProcAddress (a name that is
 *  missing prints "missing"). KernelEx 95's side: apilibs/kexbases/k95/k95_stubs98.c, k95_shell32.c, k95_menubar.c, k95_alignrects.c.
 *    KERNEL32 VirtualUnlock (and VirtualLock), DefineDosDeviceA (a SUBST drive on the last free letter, removed
 *      again), SetMessageWaitingIndicator
 *    GDI32 SetMagicColors, ColorCorrectPalette; USER32 DrawMenuBarTemp (heights and a checksum of the pixels),
 *      AlignRects (three layouts; verify/k98alr.c measures it in full)
 *    SHELL32 the *_RunDLLA/W exports (present or not; PrintersGetCommand_RunDLLA with a line without commas, which
 *      does nothing), DuplicateIcon, ExtractAssociatedIconA/W/ExA, ExtractIconResInfoA/W, ExtractVersionResource16W,
 *      FreeIconList, InternalExtractIconListA/W, RealShellExecute(Ex)A/W (NOTEPAD.EXE started minimized, then ended;
 *      a missing file), ShellHookProc, SHInvokePrinterCommandA with an unknown action
 *    COMCTL32 ImageList_SetFlags; COMDLG32 LoadAlterBitmap
 *    k98stub install   - also DllInstall of SHELL32 and COMCTL32 (98 re-registers them from its REGINST data)
 *    k98stub internal  - also COMDLG32's WantArrows/dwLBSubclass/dwOKSubclass on a plain edit control (internal
 *                        subclass procedures of COMDLG32's own dialogs; they may fault outside them)
 *  Log k98stub.log beside the EXE.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98stub.exe k98stub.c
 *         -lgdi32 -luser32 -lcomctl32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>

static FILE* g;
static int redefine_c;	/* "drivec": also define and remove C: (unknown on 98; the 95 code refuses it) */

static FARPROC fn(const char* dll, const char* name)
{
	FARPROC f;
#ifdef K98STUB_IMPL       /* tools/k95stubtest.c: KernelEx 95's functions on the build machine (wine) */
	f = K98STUB_IMPL(dll, name);
#else
	HMODULE h = GetModuleHandleA(dll);
	if (!h)
		h = LoadLibraryA(dll);
	f = h ? GetProcAddress(h, name) : NULL;
#endif
	if (!f)
		fprintf(g, "%s.%s: missing\n", dll, name);
	return f;
}

#define LE() GetLastError()
#define PRE() SetLastError(0xdead)

/******************************** KERNEL32 ********************************/

typedef BOOL (WINAPI* VLOCK)(LPVOID, SIZE_T);
typedef BOOL (WINAPI* DDDA)(DWORD, LPCSTR, LPCSTR);
typedef BOOL (WINAPI* SMWI)(HANDLE, ULONG);

static void t_virtual(void)
{
	VLOCK un = (VLOCK) fn("KERNEL32.DLL", "VirtualUnlock"), lk = (VLOCK) fn("KERNEL32.DLL", "VirtualLock");
	BYTE* p = (BYTE*) VirtualAlloc(NULL, 0x10000, MEM_COMMIT, PAGE_READWRITE);
	BYTE* r = (BYTE*) VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
	DWORD i, sum = 0;
	BOOL b;
	struct { const char* label; LPVOID a; SIZE_T n; } c[] = {
		{ "committed, 4096", p, 4096 }, { "committed, 64K", p, 0x10000 }, { "committed, 0", p, 0 },
		{ "reserved only, 4096", r, 4096 }, { "NULL, 0", NULL, 0 }, { "NULL, 4096", NULL, 4096 },
		{ "0x3ff000, 0x1000", (LPVOID) 0x3ff000, 0x1000 }, { "0x400000, 0", (LPVOID) 0x400000, 0 },
		{ "0x7ffff000, 0x1000", (LPVOID) 0x7ffff000, 0x1000 }, { "0x7ffff000, 0x1001", (LPVOID) 0x7ffff000, 0x1001 },
		{ "0x80001000, 0x1000", (LPVOID) 0x80001000, 0x1000 }, { "committed, 0xfffff000", p, 0xfffff000 },
	};
	if (!un || !lk || !p)
		return;
	for (i = 0 ; i < 0x10000 ; i++)
		p[i] = (BYTE) (i * 7);
	for (i = 0 ; i < sizeof(c) / sizeof(c[0]) ; i++)
	{
		PRE(); b = lk(c[i].a, c[i].n);
		fprintf(g, "VirtualLock(%s) -> %d (%lu)", c[i].label, b, LE());
		PRE(); b = un(c[i].a, c[i].n);
		fprintf(g, " | VirtualUnlock -> %d (%lu)\n", b, LE());
	}
	for (i = 0 ; i < 0x10000 ; i++)
		sum += p[i] == (BYTE) (i * 7);
	fprintf(g, "VirtualUnlock: contents kept %lu of 65536 bytes\n", sum);
	VirtualFree(p, 0, MEM_RELEASE);
	VirtualFree(r, 0, MEM_RELEASE);
}

static int drive_letter;

static void d_log(const char* label, BOOL b, DWORD err)
{
	fprintf(g, "DefineDosDeviceA(%s) -> %ld (%lu) drive %s\n", label, (long) b, err,
			(GetLogicalDrives() & (1u << drive_letter)) ? "present" : "absent");
}

static void t_ddd(void)
{
	DDDA d = (DDDA) fn("KERNEL32.DLL", "DefineDosDeviceA");
	char drv[3] = "?:", lower[3] = "?:", root[4] = "?:\\", win[MAX_PATH], cur[MAX_PATH], path[MAX_PATH];
	DWORD m = GetLogicalDrives();
	int i;
	BOOL b;
	if (!d)
		return;
	for (i = 25 ; i >= 3 && (m & (1u << i)) ; i--)
		;
	drive_letter = i;
	drv[0] = root[0] = (char) ('A' + i);
	lower[0] = (char) ('a' + i);
	GetWindowsDirectoryA(win, MAX_PATH);
	GetCurrentDirectoryA(MAX_PATH, cur);
	fprintf(g, "DefineDosDeviceA: X: is the last free drive letter\n");
#define D(label, call) do { PRE(); b = call; d_log(label, b, LE()); } while (0)
	D("0, NULL, NULL", d(0, NULL, NULL));
	D("0, X:, NULL", d(0, drv, NULL));
	D("0, \"XX\", windir", d(0, "XX", win));
	D("0, \"1:\", windir", d(0, "1:", win));
	D("0, \"Z:\\\", windir", d(0, "Z:\\", win));
	D("REMOVE, X: (absent)", d(DDD_REMOVE_DEFINITION, drv, NULL));
	D("REMOVE, X: (absent), target", d(DDD_REMOVE_DEFINITION, drv, win));
	D("0, x:, windir", d(0, lower, win));
	lstrcpyA(path, root); lstrcatA(path, "WIN.INI");
	fprintf(g, "  GetDriveType(X:\\) %u, WIN.INI there: %s\n", GetDriveTypeA(root),
			GetFileAttributesA(path) != 0xffffffff ? "yes" : "no");
	D("0, X:, windir again (redefine)", d(0, drv, win));
	SetCurrentDirectoryA(win);
	D("0, X:, \"SYSTEM\" (relative)", d(0, drv, "SYSTEM"));
	SetCurrentDirectoryA(cur);
	lstrcpyA(path, root); lstrcatA(path, "USER.EXE");
	fprintf(g, "  USER.EXE there: %s\n", GetFileAttributesA(path) != 0xffffffff ? "yes" : "no");
	D("RAW_TARGET_PATH, X:, windir", d(DDD_RAW_TARGET_PATH, drv, win));
	D("REMOVE, X:", d(DDD_REMOVE_DEFINITION, drv, NULL));
	D("REMOVE, X: again", d(DDD_REMOVE_DEFINITION, drv, NULL));
	D("0, X:, C:\\NO\\SUCH\\DIR", d(0, drv, "C:\\NO\\SUCH\\DIR"));
	D("REMOVE|EXACT_MATCH, X:", d(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, drv, win));
	if (redefine_c) {	/* only with the argument "drivec": redefines the boot drive (run it on a throwaway system) */
		D("0, C:, windir", d(0, "C:", win));
		D("REMOVE, C:", d(DDD_REMOVE_DEFINITION, "C:", NULL));
	}
	if (GetLogicalDrives() & (1u << i))
		d(DDD_REMOVE_DEFINITION, drv, NULL);
}

static void t_smwi(void)
{
	SMWI f = (SMWI) fn("KERNEL32.DLL", "SetMessageWaitingIndicator");
	HANDLE ms = CreateMailslotA("\\\\.\\mailslot\\k98stub", 0, 0, NULL);
	HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
	char tmp[MAX_PATH];
	HANDLE fh;
	BOOL b;
	GetTempPathA(MAX_PATH, tmp);
	lstrcatA(tmp, "k98stub.tmp");
	fh = CreateFileA(tmp, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	if (f)
	{
#define M(label, call) do { PRE(); b = call; fprintf(g, "SetMessageWaitingIndicator(%s) -> %ld (%lu)\n", label, (long) b, LE()); } while (0)
		M("NULL, 1", f(NULL, 1));
		M("INVALID_HANDLE_VALUE, 1", f(INVALID_HANDLE_VALUE, 1));
		M("0x1234, 1", f((HANDLE) 0x1234, 1));
		M("event, 1", f(ev, 1));
		M("file, 1", f(fh, 1));
		M("mailslot, 0", f(ms, 0));
		M("mailslot, 1", f(ms, 1));
		M("mailslot, 5", f(ms, 5));
		M("mailslot, -1", f(ms, (ULONG) -1));
		M("mailslot, 0x80000000", f(ms, 0x80000000));
	}
	CloseHandle(ms); CloseHandle(ev); CloseHandle(fh);
}

/****************************** GDI32, USER32 ******************************/

typedef BOOL (WINAPI* SMC)(HDC, DWORD, ULONG);
typedef BOOL (WINAPI* CCP)(HDC, HPALETTE, DWORD, DWORD);
typedef DWORD (WINAPI* DMBT)(HWND, HDC, LPRECT, HMENU, HFONT);
typedef LONG (WINAPI* ALR)(LPRECT, DWORD, DWORD, DWORD);

static DWORD pal_sum(HPALETTE hp)
{
	PALETTEENTRY pe[16];
	DWORD s = 0, i, n = GetPaletteEntries(hp, 0, 16, pe);
	for (i = 0 ; i < n ; i++)
		s = s * 31 + (pe[i].peRed | (pe[i].peGreen << 8) | (pe[i].peBlue << 16) | ((DWORD) pe[i].peFlags << 24));
	return s;
}

static void t_gdi(void)
{
	SMC smc = (SMC) fn("GDI32.DLL", "SetMagicColors");
	CCP ccp = (CCP) fn("GDI32.DLL", "ColorCorrectPalette");
	HDC dc = GetDC(NULL), mem = CreateCompatibleDC(dc);
	struct { LOGPALETTE lp; PALETTEENTRY more[15]; } lp;
	HPALETTE hp;
	int i;
	BOOL b;
	lp.lp.palVersion = 0x300;
	lp.lp.palNumEntries = 16;
	for (i = 0 ; i < 16 ; i++)
	{
		PALETTEENTRY* e = (PALETTEENTRY*) ((BYTE*) &lp + offsetof(LOGPALETTE, palPalEntry)) + i;   /* palPalEntry[1]: no UB */
		e->peRed = (BYTE) (i * 16); e->peGreen = (BYTE) (255 - i * 16); e->peBlue = (BYTE) (i * 5); e->peFlags = 0;
	}
	hp = CreatePalette(&lp.lp);
	fprintf(g, "screen bits per pixel %d, RC_PALETTE %d\n", GetDeviceCaps(dc, BITSPIXEL),
			(GetDeviceCaps(dc, RASTERCAPS) & RC_PALETTE) != 0);
#define G(label, call) do { PRE(); b = call; fprintf(g, "%s -> %ld (%lu)\n", label, (long) b, LE()); } while (0)
	if (smc)
	{
		G("SetMagicColors(NULL, 0x00ff00ff, 0)", smc(NULL, 0x00ff00ff, 0));
		G("SetMagicColors(memDC, 0x00ff00ff, 0)", smc(mem, 0x00ff00ff, 0));
		G("SetMagicColors(memDC, 0x00ff00ff, 300)", smc(mem, 0x00ff00ff, 300));
	}
	if (ccp)
	{
		fprintf(g, "palette sum before %08lx\n", pal_sum(hp));
		G("ColorCorrectPalette(screen, pal, 0, 16)", ccp(dc, hp, 0, 16));
		fprintf(g, "  palette sum %08lx\n", pal_sum(hp));
		G("ColorCorrectPalette(screen, pal, 8, 8)", ccp(dc, hp, 8, 8));
		G("ColorCorrectPalette(screen, pal, 8, 9)", ccp(dc, hp, 8, 9));
		G("ColorCorrectPalette(screen, pal, 16, 1)", ccp(dc, hp, 16, 1));
		G("ColorCorrectPalette(screen, pal, 0, 0)", ccp(dc, hp, 0, 0));
		G("ColorCorrectPalette(NULL, pal, 0, 16)", ccp(NULL, hp, 0, 16));
		G("ColorCorrectPalette(screen, NULL, 0, 16)", ccp(dc, NULL, 0, 16));
		G("ColorCorrectPalette(screen, brush, 0, 16)", ccp(dc, (HPALETTE) GetStockObject(WHITE_BRUSH), 0, 16));
		G("ColorCorrectPalette(memDC, pal, 0, 16)", ccp(mem, hp, 0, 16));
		fprintf(g, "  palette sum %08lx\n", pal_sum(hp));
	}
	DeleteObject(hp);
	DeleteDC(mem);
	ReleaseDC(NULL, dc);
}

static void t_user(void)
{
	DMBT dm = (DMBT) fn("USER32.DLL", "DrawMenuBarTemp");
	ALR al = (ALR) fn("USER32.DLL", "AlignRects");
	if (dm)
	{
		HMENU m = CreateMenu();
		HWND w = CreateWindowA("STATIC", "k98stub", WS_OVERLAPPEDWINDOW, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
		HDC dc = GetDC(NULL), mem = CreateCompatibleDC(dc);
		HBITMAP bm = CreateCompatibleBitmap(dc, 200, 80), old;
		RECT rc;
		DWORD r, sum, x, y;
		AppendMenuA(m, MF_STRING, 1, "&File");
		AppendMenuA(m, MF_STRING, 2, "&Edit");
		AppendMenuA(m, MF_STRING | MF_GRAYED, 3, "&View");
		AppendMenuA(m, MF_STRING, 4, "&Tools && more");
		AppendMenuA(m, MF_STRING | MF_HELP, 5, "&Help");
		old = (HBITMAP) SelectObject(mem, bm);
		PRE(); r = dm(w, NULL, NULL, m, NULL);
		fprintf(g, "DrawMenuBarTemp(no DC, no rect) -> %lu (%lu), SM_CYMENU %d\n", r, LE(), GetSystemMetrics(SM_CYMENU));
		SetRect(&rc, 0, 0, 400, 40);
		PRE(); r = dm(w, mem, &rc, m, NULL);
		fprintf(g, "DrawMenuBarTemp(400 wide) -> %lu (%lu), rect %ld,%ld,%ld,%ld\n", r, LE(), rc.left, rc.top, rc.right, rc.bottom);
		PatBlt(mem, 0, 0, 200, 80, WHITENESS);
		SetRect(&rc, 0, 0, 150, 10);
		PRE(); r = dm(w, mem, &rc, m, NULL);
		fprintf(g, "DrawMenuBarTemp(150 wide: wraps) -> %lu (%lu), rect %ld,%ld,%ld,%ld\n", r, LE(), rc.left, rc.top, rc.right, rc.bottom);
		for (sum = 0, y = 0 ; y < 80 ; y++)
			for (x = 0 ; x < 200 ; x++)
				sum = sum * 31 + GetPixel(mem, x, y);
		fprintf(g, "  pixel checksum %08lx\n", sum);
		SetRect(&rc, 0, 0, 400, 40);
		PRE(); r = dm(w, mem, &rc, NULL, NULL);
		fprintf(g, "DrawMenuBarTemp(window without menu, menu NULL) -> %lu (%lu)\n", r, LE());
		SelectObject(mem, old);
		DeleteObject(bm);
		DeleteDC(mem);
		ReleaseDC(NULL, dc);
		DestroyWindow(w);
		DestroyMenu(m);
	}
	if (al)
	{
		static const RECT sets[][3] = {
			{ { 0, 0, 640, 480 }, { 600, 0, 1240, 480 }, { 0, 0, 0, 0 } },          /* overlapping */
			{ { 0, 0, 640, 480 }, { 700, 100, 1340, 580 }, { 0, 0, 0, 0 } },        /* gap */
			{ { 0, 0, 800, 600 }, { 0, 600, 800, 1200 }, { 900, 0, 1700, 600 } },
		};
		static const DWORD counts[] = { 2, 2, 3 };
		DWORD s, flags, i;
		for (s = 0 ; s < 3 ; s++)
			for (flags = 0 ; flags < 4 ; flags++)
			{
				RECT r[3];
				LONG ret;
				memcpy(r, sets[s], sizeof(r));
				PRE(); ret = al(r, counts[s], 0, flags);
				fprintf(g, "AlignRects(set %lu, flags %lu) -> %ld (%lu):", s, flags, ret, LE());
				for (i = 0 ; i < counts[s] ; i++)
					fprintf(g, " %ld,%ld,%ld,%ld", r[i].left, r[i].top, r[i].right, r[i].bottom);
				fprintf(g, "\n");
			}
	}
}

/********************************* SHELL32 *********************************/

typedef void (WINAPI* RUNDLLA)(HWND, HINSTANCE, LPSTR, int);
typedef HICON (WINAPI* DUPICON)(HINSTANCE, HICON);
typedef HICON (WINAPI* EAIA)(HINSTANCE, LPSTR, LPWORD);
typedef HICON (WINAPI* EAIW)(HINSTANCE, LPWSTR, LPWORD);
typedef HICON (WINAPI* EAIEXA)(HINSTANCE, LPSTR, LPWORD, LPWORD);
typedef WORD (WINAPI* EIRIA)(HANDLE, LPCSTR, WORD, LPWORD, LPHANDLE);
typedef WORD (WINAPI* EIRIW)(HANDLE, LPCWSTR, WORD, LPWORD, LPHANDLE);
typedef BOOL (WINAPI* EVR16W)(LPCWSTR, LPHANDLE);
typedef void (WINAPI* FIL)(HANDLE, int);
typedef HANDLE (WINAPI* IEILA)(HANDLE, LPSTR, LPINT);
typedef HINSTANCE (WINAPI* RSEA)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, LPCSTR, LPVOID, WORD, HANDLE*);
typedef HINSTANCE (WINAPI* RSEEXA)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, LPSTR, LPCSTR, LPVOID, WORD, HANDLE*, DWORD);
typedef HINSTANCE (WINAPI* RSEW)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, LPCWSTR, LPVOID, WORD, HANDLE*);
typedef HINSTANCE (WINAPI* RSEEXW)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, LPCWSTR, LPVOID, WORD, HANDLE*, DWORD);
typedef LRESULT (WINAPI* HOOKP)(int, WPARAM, LPARAM);
typedef BOOL (WINAPI* SIPCA)(HWND, UINT, LPCSTR, LPCSTR, BOOL);
typedef HRESULT (WINAPI* DLLINST)(BOOL, LPCWSTR);

static void icon_info(HICON h)
{
	ICONINFO ii;
	BITMAP bm;
	if (!h || !GetIconInfo(h, &ii))
	{
		fprintf(g, " icon %s", h ? "unreadable" : "NULL");
		return;
	}
	GetObjectA(ii.hbmMask, sizeof(bm), &bm);
	fprintf(g, " icon %s mask %ldx%ld color %s", ii.fIcon ? "yes" : "cursor", bm.bmWidth, bm.bmHeight, ii.hbmColor ? "yes" : "no");
	DeleteObject(ii.hbmMask);
	if (ii.hbmColor)
		DeleteObject(ii.hbmColor);
	DestroyIcon(h);
}

static void end_process(HANDLE h)
{
	if (h)
	{
		WaitForInputIdle(h, 5000);
		TerminateProcess(h, 0);
		CloseHandle(h);
	}
}

static const char* big(HINSTANCE r)
{
	return (DWORD) r > 32 ? ">32" : "<=32";
}

static void t_shell(int install)
{
	static const char* rundll[] = { "Control_RunDLLA", "Control_RunDLLW", "Control_FillCache_RunDLLA",
		"Control_FillCache_RunDLLW", "OpenAs_RunDLLA", "OpenAs_RunDLLW", "PrintersGetCommand_RunDLLA",
		"PrintersGetCommand_RunDLLW", "SHHelpShortcuts_RunDLLA", "SHHelpShortcuts_RunDLLW", NULL };
	static const WCHAR open[] = { 'o', 'p', 'e', 'n', 0 }, empty[] = { 0 };
	char win[MAX_PATH], np[MAX_PATH], txt[MAX_PATH], a[MAX_PATH], line[64];
	WCHAR w[MAX_PATH], wnp[MAX_PATH];
	HANDLE proc, h;
	HINSTANCE r;
	HICON ic;
	WORD idx, id, sz;
	int i, n;
	BOOL b;
	FARPROC f;
	GetWindowsDirectoryA(win, MAX_PATH);
	lstrcpyA(np, win); lstrcatA(np, "\\NOTEPAD.EXE");
	MultiByteToWideChar(CP_ACP, 0, np, -1, wnp, MAX_PATH);
	GetTempPathA(MAX_PATH, txt); lstrcatA(txt, "K98STUB.TXT");
	CloseHandle(CreateFileA(txt, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
	for (i = 0 ; rundll[i] ; i++)
		if (fn("SHELL32.DLL", rundll[i]))
			fprintf(g, "SHELL32.%s: present\n", rundll[i]);
	if ((f = fn("SHELL32.DLL", "PrintersGetCommand_RunDLLA")))
	{
		lstrcpyA(line, "no commas here");
		PRE(); ((RUNDLLA) f)(NULL, NULL, line, SW_SHOWNORMAL);
		fprintf(g, "PrintersGetCommand_RunDLLA(\"no commas here\") returned (%lu)\n", LE());
	}
	if ((f = fn("SHELL32.DLL", "SHInvokePrinterCommandA")))
	{
		PRE(); b = ((SIPCA) f)(NULL, 99, "K98Stub no printer", NULL, TRUE);
		fprintf(g, "SHInvokePrinterCommandA(action 99, modal) -> %d (%lu)\n", b, LE());
	}
	if ((f = fn("SHELL32.DLL", "DuplicateIcon")))
	{
		PRE(); ic = ((DUPICON) f)(NULL, LoadIconA(NULL, (LPCSTR) IDI_APPLICATION));
		fprintf(g, "DuplicateIcon(IDI_APPLICATION) -> (%lu)", LE()); icon_info(ic); fprintf(g, "\n");
		PRE(); ic = ((DUPICON) f)(NULL, NULL);
		fprintf(g, "DuplicateIcon(NULL) -> %s (%lu)\n", ic ? "icon" : "NULL", LE());
	}
	if ((f = fn("SHELL32.DLL", "ExtractAssociatedIconA")))
	{
		lstrcpyA(a, np); idx = 0;
		PRE(); ic = ((EAIA) f)(NULL, a, &idx);
		fprintf(g, "ExtractAssociatedIconA(notepad, 0) -> (%lu) path kept: %s, index %u", LE(), lstrcmpiA(a, np) ? "no" : "yes", idx);
		icon_info(ic); fprintf(g, "\n");
		lstrcpyA(a, txt); idx = 0;
		PRE(); ic = ((EAIA) f)(NULL, a, &idx);
		fprintf(g, "ExtractAssociatedIconA(.txt, 0) -> (%lu) path is notepad: %s, index %u", LE(), lstrcmpiA(a, np) ? "no" : "yes", idx);
		icon_info(ic); fprintf(g, "\n");
		/* more cases (inventory item ASSOCICON: which outcomes leave 126 on 95 and 87 on 98) */
		{
			static const char* ext[] = { "K98STUB.BMP", "K98STUB.K98NOASSOC", "K98STUB.INI", NULL };
			char p2[MAX_PATH], before[MAX_PATH];
			int k;
			for (k = 0 ; ext[k] ; k++)
			{
				GetTempPathA(MAX_PATH, p2); lstrcatA(p2, ext[k]);
				CloseHandle(CreateFileA(p2, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
				lstrcpyA(before, p2); idx = 0;
				PRE(); ic = ((EAIA) f)(NULL, p2, &idx);
				fprintf(g, "ExtractAssociatedIconA(%s, 0) -> (%lu) path changed: %s, index %u", strrchr(ext[k], '.'), LE(),
					lstrcmpiA(before, p2) ? "yes" : "no", idx);
				icon_info(ic); fprintf(g, "\n");
				DeleteFileA(before);
			}
			GetSystemDirectoryA(p2, MAX_PATH); lstrcatA(p2, "\\SHELL32.DLL"); idx = 3;
			PRE(); ic = ((EAIA) f)(NULL, p2, &idx);
			fprintf(g, "ExtractAssociatedIconA(SHELL32.DLL, 3) -> (%lu) index %u", LE(), idx); icon_info(ic); fprintf(g, "\n");
			GetSystemDirectoryA(p2, MAX_PATH); lstrcatA(p2, "\\SHELL32.DLL"); idx = 9999;
			PRE(); ic = ((EAIA) f)(NULL, p2, &idx);
			fprintf(g, "ExtractAssociatedIconA(SHELL32.DLL, 9999) -> (%lu) index %u", LE(), idx); icon_info(ic); fprintf(g, "\n");
			lstrcpyA(p2, "C:\\K98STUB\\NONE.TXT"); idx = 0;
			PRE(); ic = ((EAIA) f)(NULL, p2, &idx);
			fprintf(g, "ExtractAssociatedIconA(missing .TXT, 0) -> (%lu) index %u", LE(), idx); icon_info(ic); fprintf(g, "\n");
			lstrcpyA(p2, "C:\\K98STUB\\NONE.EXE"); idx = 0;
			PRE(); ic = ((EAIA) f)(NULL, p2, &idx);
			fprintf(g, "ExtractAssociatedIconA(missing .EXE, 0) -> (%lu) index %u", LE(), idx); icon_info(ic); fprintf(g, "\n");
		}
	}
	if ((f = fn("SHELL32.DLL", "ExtractAssociatedIconW")))
	{
		MultiByteToWideChar(CP_ACP, 0, txt, -1, w, MAX_PATH); idx = 0;
		PRE(); ic = ((EAIW) f)(NULL, w, &idx);
		WideCharToMultiByte(CP_ACP, 0, w, -1, a, MAX_PATH, NULL, NULL);
		fprintf(g, "ExtractAssociatedIconW(.txt, 0) -> (%lu) path is notepad: %s, index %u", LE(), lstrcmpiA(a, np) ? "no" : "yes", idx);
		icon_info(ic); fprintf(g, "\n");
		lstrcpyW(w, wnp); idx = 1;
		PRE(); ic = ((EAIW) f)(NULL, w, &idx);
		fprintf(g, "ExtractAssociatedIconW(notepad, 1) -> (%lu) index %u", LE(), idx); icon_info(ic); fprintf(g, "\n");
	}
	if ((f = fn("SHELL32.DLL", "ExtractAssociatedIconExA")))
	{
		lstrcpyA(a, txt); idx = 0; id = 0x7777;
		PRE(); ic = ((EAIEXA) f)(NULL, a, &idx, &id);
		fprintf(g, "ExtractAssociatedIconExA(.txt, 0) -> (%lu) path is notepad: %s, index %u id %u", LE(),
				lstrcmpiA(a, np) ? "no" : "yes", idx, id);
		icon_info(ic); fprintf(g, "\n");
		lstrcpyA(a, np); idx = 0; id = 0x7777;
		PRE(); ic = ((EAIEXA) f)(NULL, a, &idx, &id);
		fprintf(g, "ExtractAssociatedIconExA(notepad, 0) -> (%lu) index %u id %u", LE(), idx, id); icon_info(ic); fprintf(g, "\n");
	}
	if ((f = fn("SHELL32.DLL", "ExtractIconResInfoA")))
	{
		h = NULL; sz = 0x7777;
		PRE(); idx = ((EIRIA) f)(NULL, np, 0, &sz, &h);
		fprintf(g, "ExtractIconResInfoA(NULL, notepad, 0) -> %u (%lu) size %u handle %s\n", idx, LE(), sz, h ? "set" : "NULL");
		/* valid inputs (inventory items EXTRICON, EXTRICON-CORR: does 98's 32-bit code ever succeed?) */
		{
			char p2[MAX_PATH], sys[MAX_PATH];
			static const struct { const char* file; int sysdir; WORD index; } c[] = { { "SHELL32.DLL", 1, 0 },
				{ "SHELL32.DLL", 1, 3 }, { "EXPLORER.EXE", 0, 0 }, { "USER.EXE", 1, 0 }, { "PROGMAN.EXE", 0, 0 },
				{ "K98STUB.ICO", 2, 0 }, { "K98STUB\\NONE.EXE", 3, 0 } };
			int k;
			HANDLE hinst = GetModuleHandleA(NULL);
			GetSystemDirectoryA(sys, MAX_PATH);
			/* a one-image 16x16 4-bit .ico */
			{
				static BYTE ico[6 + 16 + 40 + 64 + 128 + 64];
				DWORD wr;
				HANDLE fh;
				memset(ico, 0, sizeof(ico));
				ico[2] = 1; ico[4] = 1;                          /* type icon, 1 image */
				ico[6] = 16; ico[7] = 16; ico[8] = 16;           /* 16x16, 16 colours */
				ico[10] = 1; ico[12] = 4;                        /* planes, bpp */
				*(DWORD*) (ico + 14) = 40 + 64 + 128 + 64;       /* size */
				*(DWORD*) (ico + 18) = 22;                       /* offset */
				*(DWORD*) (ico + 22) = 40; *(LONG*) (ico + 26) = 16; *(LONG*) (ico + 30) = 32;
				*(WORD*) (ico + 34) = 1; *(WORD*) (ico + 36) = 4;
				GetTempPathA(MAX_PATH, p2); lstrcatA(p2, "K98STUB.ICO");
				fh = CreateFileA(p2, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
				WriteFile(fh, ico, sizeof(ico), &wr, NULL);
				CloseHandle(fh);
			}
			for (k = 0 ; k < 7 ; k++)
			{
				int hi;
				if (c[k].sysdir == 1)
					sprintf(p2, "%s\\%s", sys, c[k].file);
				else if (c[k].sysdir == 0)
					sprintf(p2, "%s\\%s", win, c[k].file);
				else if (c[k].sysdir == 2)
				{
					GetTempPathA(MAX_PATH, p2); lstrcatA(p2, c[k].file);
				}
				else
					sprintf(p2, "C:\\%s", c[k].file);
				for (hi = 0 ; hi < 2 ; hi++)
				{
					h = NULL; sz = 0x7777;
					PRE(); idx = ((EIRIA) f)(hi ? hinst : NULL, p2, c[k].index, &sz, &h);
					fprintf(g, "ExtractIconResInfoA(%s, %s, %u) -> %u (%lu) size %u handle %s\n", hi ? "module" : "NULL",
						c[k].file, c[k].index, idx, LE(), sz, h ? "set" : "NULL");
				}
				if (k == 0)
				{
					PRE(); idx = ((EIRIA) f)(NULL, p2, 0, NULL, &h);
					fprintf(g, "ExtractIconResInfoA(NULL, SHELL32.DLL, 0, NULL size) -> %u (%lu)\n", idx, LE());
				}
			}
			GetTempPathA(MAX_PATH, p2); lstrcatA(p2, "K98STUB.ICO");
			DeleteFileA(p2);
		}
	}
	if ((f = fn("SHELL32.DLL", "ExtractIconResInfoW")))
	{
		WCHAR w2[MAX_PATH];
		char p2[MAX_PATH];
		h = NULL; sz = 0x7777;
		PRE(); idx = ((EIRIW) f)(NULL, wnp, 0, &sz, &h);
		fprintf(g, "ExtractIconResInfoW(NULL, notepad, 0) -> %u (%lu) size %u handle %s\n", idx, LE(), sz, h ? "set" : "NULL");
		GetSystemDirectoryA(p2, MAX_PATH); lstrcatA(p2, "\\SHELL32.DLL");
		MultiByteToWideChar(CP_ACP, 0, p2, -1, w2, MAX_PATH);
		h = NULL; sz = 0x7777;
		PRE(); idx = ((EIRIW) f)(GetModuleHandleA(NULL), w2, 3, &sz, &h);
		fprintf(g, "ExtractIconResInfoW(module, SHELL32.DLL, 3) -> %u (%lu) size %u handle %s\n", idx, LE(), sz, h ? "set" : "NULL");
	}
	if ((f = fn("SHELL32.DLL", "ExtractVersionResource16W")))
	{
		GetSystemDirectoryA(a, MAX_PATH); lstrcatA(a, "\\USER.EXE");
		MultiByteToWideChar(CP_ACP, 0, a, -1, w, MAX_PATH);
		h = NULL;
		PRE(); b = ((EVR16W) f)(w, &h);
		fprintf(g, "ExtractVersionResource16W(USER.EXE) -> %d (%lu) handle %s\n", b, LE(), h ? "set" : "NULL");
	}
	if ((f = fn("SHELL32.DLL", "FreeIconList")))
	{
		HGLOBAL gm = GlobalAlloc(GMEM_MOVEABLE, 64);
		PRE(); ((FIL) f)(gm, 0);
		fprintf(g, "FreeIconList(moveable block) (%lu): block %s\n", LE(), GlobalSize(gm) ? "kept" : "freed");
		PRE(); ((FIL) f)(NULL, 0);
		fprintf(g, "FreeIconList(NULL) (%lu)\n", LE());
	}
	for (i = 0 ; i < 2 ; i++)
		if ((f = fn("SHELL32.DLL", i ? "InternalExtractIconListW" : "InternalExtractIconListA")))
		{
			n = 77;
			PRE(); h = ((IEILA) f)(NULL, np, &n);
			fprintf(g, "InternalExtractIconList%c -> %s (%lu) n %d\n", i ? 'W' : 'A', h ? "handle" : "NULL", LE(), n);
		}
	if ((f = fn("SHELL32.DLL", "RealShellExecuteA")))
	{
		proc = NULL;
		PRE(); r = ((RSEA) f)(NULL, "open", np, NULL, NULL, NULL, NULL, NULL, SW_SHOWMINNOACTIVE, &proc);
		fprintf(g, "RealShellExecuteA(open notepad) -> %s (%lu) process %s\n", big(r), LE(), proc ? "set" : "NULL");
		end_process(proc);
		PRE(); r = ((RSEA) f)(NULL, NULL, "C:\\K98STUB\\NONE.EXE", NULL, NULL, NULL, NULL, NULL, SW_SHOWNORMAL, NULL);
		fprintf(g, "RealShellExecuteA(missing file) -> %lu (%lu)\n", (DWORD) r, LE());
	}
	if ((f = fn("SHELL32.DLL", "RealShellExecuteExA")))
	{
		proc = NULL;
		PRE(); r = ((RSEEXA) f)(NULL, NULL, np, NULL, win, NULL, NULL, NULL, SW_SHOWMINNOACTIVE, &proc, 2);
		fprintf(g, "RealShellExecuteExA(notepad, flags 2) -> %s (%lu) process %s\n", big(r), LE(), proc ? "set" : "NULL");
		end_process(proc);
	}
	if ((f = fn("SHELL32.DLL", "RealShellExecuteW")))
	{
		proc = NULL;
		PRE(); r = ((RSEW) f)(NULL, open, wnp, NULL, NULL, NULL, NULL, NULL, SW_SHOWMINNOACTIVE, &proc);
		fprintf(g, "RealShellExecuteW(open notepad) -> %s (%lu) process %s\n", big(r), LE(), proc ? "set" : "NULL");
		end_process(proc);
	}
	if ((f = fn("SHELL32.DLL", "RealShellExecuteExW")))
	{
		proc = NULL;
		PRE(); r = ((RSEEXW) f)(NULL, NULL, wnp, NULL, NULL, NULL, NULL, NULL, SW_SHOWMINNOACTIVE, &proc, 0);
		fprintf(g, "RealShellExecuteExW(notepad) -> %s (%lu) process %s\n", big(r), LE(), proc ? "set" : "NULL");
		end_process(proc);
	}
	if ((f = fn("SHELL32.DLL", "ShellHookProc")))
	{
		LRESULT lr;
		PRE(); lr = ((HOOKP) f)(0, 0, 0);
		fprintf(g, "ShellHookProc(0, 0, 0) -> %ld (%lu)\n", (long) lr, LE());
	}
	if (install)
	{
		if ((f = fn("SHELL32.DLL", "DllInstall")))
			fprintf(g, "SHELL32 DllInstall(TRUE, \"\") -> %08lx\n", (DWORD) ((DLLINST) f)(TRUE, empty));
		if ((f = fn("COMCTL32.DLL", "DllInstall")))
			fprintf(g, "COMCTL32 DllInstall(TRUE, \"\") -> %08lx\n", (DWORD) ((DLLINST) f)(TRUE, empty));
	}
	DeleteFileA(txt);
}

/**************************** COMCTL32, COMDLG32 ****************************/

typedef BOOL (WINAPI* ILSF)(HIMAGELIST, UINT);
typedef HBITMAP (WINAPI* LAB)(int, DWORD, DWORD);
typedef LRESULT (WINAPI* SUBP)(HWND, UINT, WPARAM, LPARAM);

static void t_common(int internal)
{
	ILSF sf = (ILSF) fn("COMCTL32.DLL", "ImageList_SetFlags");
	LAB lab = (LAB) fn("COMDLG32.DLL", "LoadAlterBitmap");
	if (sf)
	{
		static const UINT fl[] = { ILC_COLOR8, ILC_COLOR4 | ILC_MASK, ILC_COLOR24, 0x100, 0x800, 0x2000, 0x10000, 0 };
		int i;
		for (i = 0 ; i < 8 ; i++)
		{
			HIMAGELIST il = ImageList_Create(16, 16, ILC_COLOR4, 2, 2);
			HBITMAP bm = CreateBitmap(32, 16, 1, 1, NULL);
			BOOL b;
			ImageList_Add(il, bm, NULL);
			PRE(); b = sf(il, fl[i]);
			fprintf(g, "ImageList_SetFlags(ILC_COLOR4 list, %#x) -> %d (%lu), images %d\n", fl[i], b, LE(), ImageList_GetImageCount(il));
			ImageList_Destroy(il);
			DeleteObject(bm);
		}
		fprintf(g, "ImageList_SetFlags(NULL, ILC_COLOR8) -> %d\n", sf(NULL, ILC_COLOR8));
	}
	if (lab)
	{
		static const int ids[] = { 38, 576, 800, 1, 0 };
		int i;
		for (i = 0 ; i < 5 ; i++)
		{
			HBITMAP b;
			BITMAP bm;
			PRE(); b = lab(ids[i], RGB(0, 0, 255), RGB(255, 0, 0));
			fprintf(g, "LoadAlterBitmap(%d, blue -> red) -> %s (%lu)", ids[i], b ? "bitmap" : "NULL", LE());
			if (b && GetObjectA(b, sizeof(bm), &bm))
			{
				/* the corners after the replacement: the colour layout (98's pictures and KernelEx 95's own differ,
				 * their background colours and sizes must not) */
				HDC dc = CreateCompatibleDC(NULL);
				HGDIOBJ old = SelectObject(dc, b);
				fprintf(g, " %ldx%ld %u bpp corners %06lx %06lx %06lx %06lx", bm.bmWidth, bm.bmHeight, bm.bmBitsPixel,
					(DWORD) GetPixel(dc, 0, 0), (DWORD) GetPixel(dc, bm.bmWidth - 1, 0),
					(DWORD) GetPixel(dc, 0, bm.bmHeight - 1), (DWORD) GetPixel(dc, bm.bmWidth - 1, bm.bmHeight - 1));
				SelectObject(dc, old);
				DeleteDC(dc);
			}
			fprintf(g, "\n");
			if (b)
				DeleteObject(b);
		}
	}
	if (internal)
	{
		static const char* names[] = { "WantArrows", "dwLBSubclass", "dwOKSubclass" };
		HWND e = CreateWindowA("EDIT", "abc", WS_POPUP, 0, 0, 50, 20, NULL, NULL, NULL, NULL);
		int i;
		for (i = 0 ; i < 3 ; i++)
		{
			SUBP f = (SUBP) fn("COMDLG32.DLL", names[i]);
			if (f)
			{
				static const UINT msgs[] = { WM_NULL, WM_GETDLGCODE, WM_GETTEXTLENGTH, WM_KEYDOWN, WM_CHAR };
				static const WPARAM wps[] = { 0, 0, 0, VK_UP, 'A' };
				static const char* mn[] = { "WM_NULL", "WM_GETDLGCODE", "WM_GETTEXTLENGTH", "WM_KEYDOWN VK_UP", "WM_CHAR A" };
				int m;
				for (m = 0 ; m < 5 ; m++)
				{
					LRESULT r;
					PRE(); r = f(e, msgs[m], wps[m], 0);
					fprintf(g, "%s(edit, %s) -> %ld (%lu)\n", names[i], mn[m], (long) r, LE());
				}
			}
		}
		DestroyWindow(e);
	}
}

/* added round 12: the drive letters and their types (GetDriveTypeA) at a point of the run, kept for one line at the
 * end - 95's Explorer showed "Z:\\ is not accessible" after this probe in several runs (98 SE never did); t_ddd's
 * SUBST drive "X:" is the last free letter, Z: on a machine without higher drives */
static char drives_line[4][160];
static void drives_at(int k)
{
	DWORD m = GetLogicalDrives();
	char* p = drives_line[k];
	int d;
	p[0] = 0;
	for (d = 0 ; d < 26 ; d++)
		if (m & (1u << d))
		{
			char root[4] = { (char) ('A' + d), ':', '\\', 0 };
			sprintf(p + strlen(p), " %c%u", 'A' + d, GetDriveTypeA(root));
		}
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	int install = 0, internal = 0, i;
	for (i = 1 ; i < argc ; i++)
	{
		if (!lstrcmpiA(argv[i], "install")) install = 1;
		if (!lstrcmpiA(argv[i], "internal")) internal = 1;
		if (!lstrcmpiA(argv[i], "drivec")) redefine_c = 1;
	}
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98stub.log");
	g = fopen(log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98stub version %08lx\n", GetVersion());
	InitCommonControls();
	drives_at(0);
	t_virtual();
	t_ddd();
	drives_at(1);
	t_smwi();
	t_gdi();
	t_user();
	t_shell(install);
	drives_at(2);
	t_common(internal);
	drives_at(3);
	fprintf(g, "drives (round 12): start%s | after DefineDosDevice%s | after the shell part%s | end%s\n", drives_line[0],
		drives_line[1], drives_line[2], drives_line[3]);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
