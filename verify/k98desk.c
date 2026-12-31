/*
 *  k98desk - the exports Windows 98 SE added to DESK.CPL (GPL v2; inventory item DESKCPL, KernelEx 95's side in
 *  apilibs/kexbases/k95/k95_desk.c). Looks up all 15 of 98 SE's names in DESK.CPL (as RUNDLL32 and programs do,
 *  through GetProcAddress) and calls the ones that need no user: the return value and the last error.
 *  "k98desk install" also calls InstallScreenSaverA with the first *.SCR in SYSTEM (else WINDOWS), as
 *  "rundll32 desk.cpl,InstallScreenSaver x.scr" does: it logs SYSTEM.INI [boot] SCRNSAVE.EXE afterwards and the
 *  title of the window that opened (closed after two seconds), then puts SCRNSAVE.EXE back as it was.
 *  Log k98desk.log beside the EXE.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98desk.exe k98desk.c -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static HMODULE desk;

#define LE() GetLastError()
#define PRE() SetLastError(0xdead)

typedef DWORD (WINAPI* F1)(DWORD);
typedef DWORD (WINAPI* F3)(DWORD, DWORD, DWORD);
typedef DWORD (WINAPI* F4)(DWORD, DWORD, DWORD, DWORD);

static FARPROC fn(const char* name)
{
	return GetProcAddress(desk, name);
}

static DWORD WINAPI close_window(LPVOID p)
{
	DWORD pid = GetCurrentProcessId(), wp;
	HWND h;
	int i;
	for (i = 0 ; i < 50 ; i++)
	{
		Sleep(200);
		for (h = GetTopWindow(NULL) ; h ; h = GetWindow(h, GW_HWNDNEXT))
		{
			GetWindowThreadProcessId(h, &wp);
			char cls[32];
			/* not the console window (class "tty" on 9x, ConsoleWindowClass on NT): closing it asks the user */
			if (wp == pid && IsWindowVisible(h) && GetClassNameA(h, cls, sizeof(cls)) && lstrcmpiA(cls, "tty")
				&& lstrcmpiA(cls, "ConsoleWindowClass"))
			{
				char title[64];
				GetWindowTextA(h, title, sizeof(title));
				fprintf(g, "window shown: \"%s\"\n", title);
				Sleep(2000);
				PostMessageA(h, WM_COMMAND, IDCANCEL, 0);
				PostMessageA(h, WM_CLOSE, 0, 0);
				return 0;
			}
		}
	}
	fprintf(g, "no window shown\n");
	return 0;
}

int main(int argc, char** argv)
{
	static const char* names[] = { "CPlApplet", "DeskSetCurrentScheme", "DeskSetCurrentSchemeA", "DeskSetCurrentSchemeW",
		"DisplayClassInstaller", "DllCanUnloadNow", "DllGetClassObject", "DllInitialize", "DllRegisterServer",
		"DllUnregisterServer", "DoAdvancedProperties", "InstallGraphicsDriver", "InstallScreenSaver",
		"InstallScreenSaverA", "InstallScreenSaverW" };
	char log[MAX_PATH], *s;
	FARPROC f;
	DWORD r;
	int i;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98desk.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98desk version %08lx\n", GetVersion());
	desk = LoadLibraryA("DESK.CPL");
	fprintf(g, "LoadLibrary(DESK.CPL) -> %s\n", desk ? "loaded" : "NULL");
	if (!desk)
		return 2;
	for (i = 0 ; i < 15 ; i++)
		fprintf(g, "DESK.CPL.%s: %s\n", names[i], fn(names[i]) ? "present" : "missing");
	if ((f = fn("InstallScreenSaverW")))
	{
		PRE(); ((F4) f)(0, (DWORD) desk, (DWORD) L"NONE.SCR", SW_SHOW);
		fprintf(g, "InstallScreenSaverW(NONE.SCR) (%lu)\n", LE());
	}
	if ((f = fn("DeskSetCurrentScheme")))
	{
		PRE(); r = ((F1) f)(0);
		fprintf(g, "DeskSetCurrentScheme(NULL) -> %lu (%lu)\n", r, LE());
	}
	if ((f = fn("DeskSetCurrentSchemeA")))
	{
		PRE(); r = ((F1) f)(0);
		fprintf(g, "DeskSetCurrentSchemeA(NULL) -> %lu (%lu)\n", r, LE());
		PRE(); r = ((F1) f)((DWORD) "K98Desk No Such Scheme");
		fprintf(g, "DeskSetCurrentSchemeA(unknown scheme) -> %lu (%lu)\n", r, LE());
	}
	if ((f = fn("DeskSetCurrentSchemeW")))
	{
		PRE(); r = ((F1) f)(0);
		fprintf(g, "DeskSetCurrentSchemeW(NULL) -> %lu (%lu)\n", r, LE());
		PRE(); r = ((F1) f)((DWORD) L"K98Desk No Such Scheme");
		fprintf(g, "DeskSetCurrentSchemeW(unknown scheme) -> %lu (%lu)\n", r, LE());
	}
	if ((f = fn("DisplayClassInstaller")))
	{
		PRE(); r = ((F3) f)(0, 0, 0);
		fprintf(g, "DisplayClassInstaller(0, NULL, NULL) -> %08lx (%lu)\n", r, LE());
	}
	if ((f = fn("DllInitialize")))
	{
		PRE(); r = ((F3) f)(0, 0, 0);
		fprintf(g, "DllInitialize(0, 0, 0) -> %lu (%lu)\n", r, LE());
	}
	if ((f = fn("DllCanUnloadNow")))
	{
		PRE(); r = ((DWORD (WINAPI*)(void)) f)();
		fprintf(g, "DllCanUnloadNow() -> %08lx (%lu)\n", r, LE());
	}
	if (argc > 1 && !lstrcmpiA(argv[1], "install") && (f = fn("InstallScreenSaverA")))
	{
		char sys[MAX_PATH], scr[MAX_PATH], before[MAX_PATH], after[MAX_PATH];
		WIN32_FIND_DATAA fd;
		HANDLE fh, t;
		DWORD tid;
		GetSystemDirectoryA(sys, MAX_PATH);
		sprintf(scr, "%s\\*.SCR", sys);
		fh = FindFirstFileA(scr, &fd);
		if (fh == INVALID_HANDLE_VALUE)
		{
			/* 98 SE without the screen savers component has only WINDOWS\Channel Screen Saver.SCR */
			GetWindowsDirectoryA(sys, MAX_PATH);
			sprintf(scr, "%s\\*.SCR", sys);
			fh = FindFirstFileA(scr, &fd);
		}
		if (fh != INVALID_HANDLE_VALUE)
		{
			FindClose(fh);
			sprintf(scr, "%s\\%s", sys, fd.cFileName);
			GetPrivateProfileStringA("boot", "SCRNSAVE.EXE", "", before, MAX_PATH, "SYSTEM.INI");
			t = CreateThread(NULL, 0, close_window, NULL, 0, &tid);
			PRE(); ((F4) f)(0, (DWORD) desk, (DWORD) scr, SW_SHOW);
			fprintf(g, "InstallScreenSaverA(first .SCR) returned (%lu)\n", LE());
			WaitForSingleObject(t, 20000);
			CloseHandle(t);
			GetPrivateProfileStringA("boot", "SCRNSAVE.EXE", "", after, MAX_PATH, "SYSTEM.INI");
			{
				char s1[MAX_PATH], s2[MAX_PATH];
				BOOL same = !lstrcmpiA(after, scr);
				if (!same && GetShortPathNameA(after, s1, MAX_PATH) && GetShortPathNameA(scr, s2, MAX_PATH))
					same = !lstrcmpiA(s1, s2);
				fprintf(g, "SCRNSAVE.EXE is the installed saver: %s\n", same ? (!lstrcmpiA(after, scr) ? "yes" :
					"yes (short path)") : !lstrcmpiA(after, before) ? "no, unchanged" : "no, changed to another value");
			}
			WritePrivateProfileStringA("boot", "SCRNSAVE.EXE", before[0] ? before : NULL, "SYSTEM.INI");
		}
		else
			fprintf(g, "no .SCR in SYSTEM or WINDOWS\n");
	}
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
