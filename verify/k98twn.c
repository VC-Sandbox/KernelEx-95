/*
 *  k98twn - the 32-bit TWAIN source manager TWAIN_32.DLL (GPL v2). Windows 98 SE installs it (1.6.0.1) in WINDOWS;
 *  Windows 95 has only the 16-bit TWAIN.DLL, and KernelEx-95 serves its own TWAIN_32.DLL to the programs it runs
 *  (aux95/twain_32, inventory item TWAIN32). Calls DSM_Entry through the whole protocol (open, list the sources,
 *  default, open a source, pass triplets to it, close; out of order and with bad arguments) and logs every return
 *  code and condition code. When K98TEST.DS (verify/k98twds.c) is beside the EXE it is first copied into
 *  WINDOWS\TWAIN_32\K98TEST\ (removed at the end) and the calls it got are logged too. Sources the machine has
 *  besides it are counted, not named (lines "info"). "k98twn select" also opens the selection dialog
 *  (MSG_USERSELECT) and closes it with Cancel after a second. MSG_OPENDSM with NULL data comes last: the
 *  source manager 1.6.0.1 of August 1996 that Windows 95 OSR2 installs in WINDOWS faults on it (measured).
 *  Log k98twn.log beside the EXE.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98twn.exe k98twn.c -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#pragma pack(push, 2)
typedef struct { WORD MajorNum, MinorNum, Language, Country; char Info[34]; } TW_VERSION;
typedef struct { DWORD Id; TW_VERSION Version; WORD ProtocolMajor, ProtocolMinor; DWORD SupportedGroups;
	char Manufacturer[34], ProductFamily[34], ProductName[34]; } TW_IDENTITY;
typedef struct { WORD ConditionCode, Reserved; } TW_STATUS;
#pragma pack(pop)

typedef WORD (WINAPI* DSMENTRY)(TW_IDENTITY*, TW_IDENTITY*, DWORD, WORD, WORD, void*);

#define DG_CONTROL 1
#define DAT_CAPABILITY 1
#define DAT_IDENTITY 3
#define DAT_PARENT 4
#define DAT_STATUS 8
#define MSG_GET 1
#define MSG_GETDEFAULT 3
#define MSG_GETFIRST 4
#define MSG_GETNEXT 5
#define MSG_OPENDSM 0x301
#define MSG_CLOSEDSM 0x302
#define MSG_OPENDS 0x401
#define MSG_CLOSEDS 0x402
#define MSG_USERSELECT 0x403

static FILE* g;
static DSMENTRY dsm;
static TW_IDENTITY app;
static char ds_dir[MAX_PATH], ds_log[MAX_PATH];

static WORD status(TW_IDENTITY* dest)
{
	TW_STATUS st;
	WORD rc;
	st.ConditionCode = 0x7777;
	st.Reserved = 0x7777;
	rc = dsm(&app, dest, DG_CONTROL, DAT_STATUS, MSG_GET, &st);
	return rc ? (WORD) (0xf000 | rc) : st.ConditionCode;
}

static WORD call(const char* what, TW_IDENTITY* origin, TW_IDENTITY* dest, DWORD dg, WORD dat, WORD msg, void* data)
{
	WORD rc;
	SetLastError(0xdead);
	rc = dsm(origin, dest, dg, dat, msg, data);
	fprintf(g, "%s -> rc %u, condition %04x\n", what, rc, origin ? status(NULL) : 0xffff);
	return rc;
}

static void ds_calls(void)
{
	char line[256];
	FILE* f = fopen(ds_log, "r");
	if (!f)
		return;
	while (fgets(line, sizeof(line), f))
		fputs(line, g);
	fclose(f);
	DeleteFileA(ds_log);
}

static int is_test(const TW_IDENTITY* id)
{
	return !strcmp(id->ProductName, "K98 Test Source");
}

static void show(const char* what, WORD rc, const TW_IDENTITY* id)
{
	if (rc)
		fprintf(g, "%s -> rc %u, condition %04x\n", what, rc, status(NULL));
	else if (is_test(id))
		fprintf(g, "%s -> rc 0: \"%s\" / \"%s\" / \"%s\" version %u.%u \"%s\" protocol %u.%u groups %lx Id %s\n", what,
			id->ProductName, id->Manufacturer, id->ProductFamily, id->Version.MajorNum, id->Version.MinorNum,
			id->Version.Info, id->ProtocolMajor, id->ProtocolMinor, id->SupportedGroups, id->Id ? "set" : "0");
	else
		fprintf(g, "info: %s -> rc 0: another source\n", what);
}

static DWORD WINAPI cancel_dialog(LPVOID p)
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
			if (wp == pid && IsWindowVisible(h))
			{
				char title[64];
				GetWindowTextA(h, title, sizeof(title));
				fprintf(g, "selection dialog shown: \"%s\"\n", title);
				Sleep(1000);
				PostMessageA(h, WM_COMMAND, IDCANCEL, 0);
				return 0;
			}
		}
	}
	return 0;
}

static void install_test_source(void)
{
	char src[MAX_PATH], *s;
	GetModuleFileNameA(NULL, src, MAX_PATH);
	s = strrchr(src, '\\');
	strcpy(s + 1, "K98TEST.DS");
	GetWindowsDirectoryA(ds_dir, MAX_PATH);
	strcat(ds_dir, "\\TWAIN_32");
	CreateDirectoryA(ds_dir, NULL);
	strcat(ds_dir, "\\K98TEST");
	CreateDirectoryA(ds_dir, NULL);
	strcpy(ds_log, ds_dir);
	strcat(ds_log, "\\K98TWDS.LOG");
	DeleteFileA(ds_log);
	strcat(ds_dir, "\\K98TEST.DS");
	fprintf(g, "test source %s\n", CopyFileA(src, ds_dir, FALSE) ? "installed" : "missing (K98TEST.DS not beside the EXE)");
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	HMODULE h;
	HWND parent;
	TW_IDENTITY id, ds, bad;
	WORD rc;
	DWORD cap[4];
	int n, others, select = argc > 1 && !lstrcmpiA(argv[1], "select");
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98twn.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98twn version %08lx\n", GetVersion());
	install_test_source();
	h = LoadLibraryA("TWAIN_32.DLL");
	fprintf(g, "LoadLibrary(TWAIN_32.DLL) -> %s\n", h ? "loaded" : "NULL");
	if (!h)
		goto out;
	GetModuleFileNameA(h, log, MAX_PATH);
	fprintf(g, "info: %s\n", log);
	{
		/* which source manager answers: the system's (version resource) or KernelEx-95's (none); VERSION.DLL is
		 * loaded at run time so the build line stays as it was */
		typedef DWORD (WINAPI* GFVIS)(LPCSTR, LPDWORD);
		typedef BOOL (WINAPI* GFVI)(LPCSTR, DWORD, DWORD, LPVOID);
		typedef BOOL (WINAPI* VQV)(LPCVOID, LPCSTR, LPVOID*, PUINT);
		HMODULE ver = LoadLibraryA("VERSION.DLL");
		GFVIS gs = ver ? (GFVIS) GetProcAddress(ver, "GetFileVersionInfoSizeA") : NULL;
		GFVI gi = ver ? (GFVI) GetProcAddress(ver, "GetFileVersionInfoA") : NULL;
		VQV vq = ver ? (VQV) GetProcAddress(ver, "VerQueryValueA") : NULL;
		DWORD z, n = gs && gi && vq ? gs(log, &z) : 0;
		char* v = n ? (char*) malloc(n) : NULL;
		VS_FIXEDFILEINFO* ffi;
		UINT len;
		if (v && gi(log, 0, n, v) && vq(v, "\\", (void**) &ffi, &len) && len)
			fprintf(g, "info: version %u.%u.%u.%u\n", HIWORD(ffi->dwFileVersionMS), LOWORD(ffi->dwFileVersionMS),
				HIWORD(ffi->dwFileVersionLS), LOWORD(ffi->dwFileVersionLS));
		else
			fprintf(g, "info: no version resource\n");
		free(v);
		if (ver)
			FreeLibrary(ver);
	}
	dsm = (DSMENTRY) GetProcAddress(h, "DSM_Entry");
	fprintf(g, "exports: DSM_Entry %s, #1 %s\n", dsm ? "yes" : "no", GetProcAddress(h, (LPCSTR) 1) ? "yes" : "no");
	if (!dsm)
		goto out;
	parent = CreateWindowExA(0, "STATIC", "k98twn", WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);

	memset(&app, 0, sizeof(app));
	app.Version.MajorNum = 1;
	app.Version.Language = 2;
	app.Version.Country = 1;
	strcpy(app.Version.Info, "k98twn");
	app.ProtocolMajor = 1;
	app.ProtocolMinor = 9;
	app.SupportedGroups = 1 | 2;
	strcpy(app.Manufacturer, "KernelEx-95 probe");
	strcpy(app.ProductFamily, "k98twn");
	strcpy(app.ProductName, "k98twn application");

	fprintf(g, "[before MSG_OPENDSM]\n");
	call("DAT_STATUS MSG_GET", &app, NULL, DG_CONTROL, DAT_STATUS, MSG_GET, NULL);
	call("DAT_IDENTITY MSG_GETFIRST", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETFIRST, &id);
	call("DAT_PARENT MSG_CLOSEDSM", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_CLOSEDSM, &parent);
	call("DAT_IDENTITY MSG_OPENDS", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, &id);

	fprintf(g, "[open]\n");
	app.Id = 0;
	rc = call("DAT_PARENT MSG_OPENDSM", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_OPENDSM, &parent);
	fprintf(g, "application Id %s\n", app.Id ? "set" : "0");
	call("DAT_PARENT MSG_OPENDSM again", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_OPENDSM, &parent);
	if (rc)
		goto out;

	fprintf(g, "[sources]\n");
	memset(&id, 0, sizeof(id));
	rc = dsm(&app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETFIRST, &id);
	others = 0;
	for (n = 0 ; n < 64 ; n++)
	{
		if (rc || !is_test(&id))
		{
			if (rc)
			{
				fprintf(g, "end of list -> rc %u, condition %04x, after %d entries (%d other sources)\n", rc, status(NULL), n, others);
				break;
			}
			others++;
		}
		else
			show("listed", rc, &id);
		memset(&id, 0, sizeof(id));
		rc = dsm(&app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETNEXT, &id);
	}
	memset(&id, 0, sizeof(id));
	rc = dsm(&app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETNEXT, &id);
	fprintf(g, "MSG_GETNEXT after the end -> rc %u, condition %04x\n", rc, status(NULL));
	memset(&id, 0, sizeof(id));
	rc = dsm(&app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETDEFAULT, &id);
	if (rc || is_test(&id) || !others)
		show("MSG_GETDEFAULT", rc, &id);
	else
		fprintf(g, "info: MSG_GETDEFAULT -> another source\n");
	ds_calls();

	fprintf(g, "[open the test source]\n");
	memset(&ds, 0, sizeof(ds));
	strcpy(ds.ProductName, "K98 Test Source");
	rc = call("DAT_IDENTITY MSG_OPENDS", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, &ds);
	show("  identity after MSG_OPENDS", rc, &ds);
	ds_calls();
	if (!rc)
	{
		TW_IDENTITY again = ds;
		cap[0] = cap[1] = 0x77777777;
		rc = dsm(&app, &ds, DG_CONTROL, DAT_CAPABILITY, MSG_GET, cap);
		fprintf(g, "DAT_CAPABILITY MSG_GET to the source -> rc %u, data %08lx\n", rc, cap[0]);
		fprintf(g, "DAT_STATUS of the source -> %04x\n", status(&ds));
		rc = dsm(&app, &ds, 2, 0x101, 0x0001, cap);
		fprintf(g, "DG_IMAGE/DAT_IMAGEINFO MSG_GET to the source -> rc %u\n", rc);
		ds_calls();
		bad = ds;
		bad.Id = 0x7777;
		call("DAT_CAPABILITY to an unknown Id", &app, &bad, DG_CONTROL, DAT_CAPABILITY, MSG_GET, cap);
		call("DAT_IDENTITY MSG_OPENDS of the open source", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, &again);
		ds_calls();
		call("DAT_PARENT MSG_CLOSEDSM with the source open", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_CLOSEDSM, &parent);
		ds_calls();
		call("DAT_IDENTITY MSG_CLOSEDS after MSG_CLOSEDSM", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_CLOSEDS, &ds);
		call("DAT_PARENT MSG_OPENDSM (again)", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_OPENDSM, &parent);
		memset(&ds, 0, sizeof(ds));
		strcpy(ds.ProductName, "K98 Test Source");
		rc = call("DAT_IDENTITY MSG_OPENDS (again)", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, &ds);
		call("DAT_IDENTITY MSG_CLOSEDS", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_CLOSEDS, &ds);
		call("DAT_CAPABILITY to the closed source", &app, &ds, DG_CONTROL, DAT_CAPABILITY, MSG_GET, cap);
		memset(&ds, 0, sizeof(ds));
		rc = call("DAT_IDENTITY MSG_OPENDS with an empty name (the default source)", &app, NULL, DG_CONTROL, DAT_IDENTITY,
			MSG_OPENDS, &ds);
		if (!rc)
		{
			fprintf(g, "  opened: %s\n", is_test(&ds) ? "the test source" : "info: another source");
			call("DAT_IDENTITY MSG_CLOSEDS", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_CLOSEDS, &ds);
		}
		ds_calls();
	}
	memset(&id, 0, sizeof(id));
	strcpy(id.ProductName, "No Such Source");
	call("DAT_IDENTITY MSG_OPENDS of an unknown name", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, &id);
	call("DG_CONTROL DAT_CAPABILITY to the manager", &app, NULL, DG_CONTROL, DAT_CAPABILITY, MSG_GET, cap);
	call("DG_CONTROL DAT_IDENTITY MSG 0x777", &app, NULL, DG_CONTROL, DAT_IDENTITY, 0x777, &id);
	call("DG_IMAGE to the manager", &app, NULL, 2, 0x101, MSG_GET, cap);
	{
		TW_IDENTITY other = app;
		other.Id = 0x6666;
		call("an unknown application", &other, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETFIRST, &id);
	}
	if (select)
	{
		DWORD tid;
		HANDLE t = CreateThread(NULL, 0, cancel_dialog, NULL, 0, &tid);
		memset(&id, 0, sizeof(id));
		call("DAT_IDENTITY MSG_USERSELECT (cancelled)", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_USERSELECT, &id);
		WaitForSingleObject(t, 15000);
		CloseHandle(t);
	}
	fprintf(g, "[bad arguments; the source manager may fault here, so they come last]\n");
	ds_calls();
	call("NULL origin", NULL, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETFIRST, &id);
	call("DAT_IDENTITY MSG_GETFIRST NULL", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETFIRST, NULL);
	call("DAT_IDENTITY MSG_OPENDS NULL", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, NULL);
	memset(&ds, 0, sizeof(ds));
	strcpy(ds.ProductName, "K98 Test Source");
	if (!dsm(&app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, &ds))
	{
		TW_IDENTITY closed = ds;
		dsm(&app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_CLOSEDS, &ds);
		call("DAT_IDENTITY MSG_CLOSEDS of a closed source", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_CLOSEDS, &closed);
	}
	ds_calls();
	fprintf(g, "[close]\n");
	call("DAT_PARENT MSG_CLOSEDSM", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_CLOSEDSM, &parent);
	call("DAT_PARENT MSG_CLOSEDSM again", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_CLOSEDSM, &parent);
	call("DAT_IDENTITY MSG_GETFIRST after close", &app, NULL, DG_CONTROL, DAT_IDENTITY, MSG_GETFIRST, &id);
	/* last: the TWAIN 1.6.0.1 source manager of August 1996 (Windows 95 OSR2 installs it) faults here */
	fprintf(g, "[MSG_OPENDSM with NULL data]\n");
	app.Id = 0;                 /* as before the first open, where this call used to be */
	rc = call("DAT_PARENT MSG_OPENDSM (NULL data)", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_OPENDSM, NULL);
	if (!rc)
		call("DAT_PARENT MSG_CLOSEDSM", &app, NULL, DG_CONTROL, DAT_PARENT, MSG_CLOSEDSM, NULL);
	DestroyWindow(parent);
out:
	if (h)
		FreeLibrary(h);
	ds_calls();
	if (ds_dir[0])
	{
		DeleteFileA(ds_dir);
		*strrchr(ds_dir, '\\') = 0;
		RemoveDirectoryA(ds_dir);
	}
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
