/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  TWAIN_32.DLL for Windows 95: the 32-bit TWAIN source manager (DSM). Windows 98 SE installs one (1.6.0.1) in
 *  WINDOWS with its imaging parts; Windows 95 retail has only the 16-bit TWAIN.DLL, so 32-bit scanning programs
 *  that import TWAIN_32 did not load and 32-bit sources could not be used (inventory item TWAIN32). Windows 95 OSR2
 *  installs its own TWAIN_32.DLL 1.6.0.1 (August 1996), which then wins (it faults on MSG_OPENDSM with NULL data -
 *  measured, verify/k98twn.c; Microsoft's code, not changed). KernelEx-95
 *  serves this DLL to the programs it runs while neither SYSTEM nor WINDOWS has a TWAIN_32.DLL (a scanner driver
 *  that installs one wins), also for a program that loads it by the full WINDOWS path (core/resolver.cpp).
 *
 *  The protocol is the public TWAIN 1.x specification (DSM_Entry, DG_CONTROL / DAT_PARENT, DAT_IDENTITY, DAT_STATUS;
 *  sources are WINDOWS\TWAIN_32\*.ds and *.ds one folder below, each a DLL exporting DS_Entry). The answers where the
 *  specification leaves room were measured by calling Windows 98 SE's TWAIN_32.DLL as a black box (under wine,
 *  reporting Windows 98) with verify/k98twn.c and its test source verify/k98twds.c; no Microsoft code was looked at:
 *    - before MSG_OPENDSM every call fails (TWRC_FAILURE), DAT_STATUS too; MSG_OPENDSM accepts NULL data, gives the
 *      application an Id and a second one fails with TWCC_SEQERROR; MSG_CLOSEDSM closes the sources still open
 *      (each gets MSG_CLOSEDS) and succeeds; after it every call fails again;
 *    - a call from another application identity (unknown Id) or with a NULL origin fails, condition unchanged;
 *    - MSG_GETFIRST/MSG_GETNEXT list the sources (each source is asked with MSG_GET and a NULL origin, and gets an
 *      Id), then TWRC_ENDOFLIST - also on every MSG_GETNEXT after the end - with no condition;
 *    - MSG_OPENDS by ProductName (an empty name: the default source) gives the source MSG_OPENDS with the
 *      application as origin and its full identity, and returns the source's answer; a source already open is
 *      opened again the same way; an unknown name fails with TWCC_BADVALUE;
 *    - triplets for an open source (pDest) go to its DS_Entry unchanged, its return code comes back; an Id no source
 *      has fails with TWCC_BADDEST; a source that is listed but not open fails with no condition;
 *    - other triplets to the manager fail with TWCC_BADPROTOCOL; DAT_STATUS gives the condition and clears it;
 *    - MSG_USERSELECT shows "Select Source"; Cancel gives TWRC_CANCEL.
 *  Where 98 SE's DSM faults (MSG_GETFIRST with NULL data, MSG_CLOSEDS of a source that is not open) this one
 *  fails instead: TWCC_BADVALUE, and no condition. Reasoned, not measured: the default source is WIN.INI [twain]
 *  "default source" (a .ds path, written when the user selects one in the dialog), else the first source listed;
 *  names are compared exactly. Not done: 16-bit sources (98's DSM reaches them through TWUNK_16.EXE).
 */
#include "../aux95.h"
#include <string.h>

#pragma pack(push, 2)
typedef struct { WORD MajorNum, MinorNum, Language, Country; char Info[34]; } TW_VERSION;
typedef struct { DWORD Id; TW_VERSION Version; WORD ProtocolMajor, ProtocolMinor; DWORD SupportedGroups;
	char Manufacturer[34], ProductFamily[34], ProductName[34]; } TW_IDENTITY;
typedef struct { WORD ConditionCode, Reserved; } TW_STATUS;
#pragma pack(pop)

typedef WORD (WINAPI* DSENTRY)(TW_IDENTITY*, DWORD, WORD, WORD, void*);

#define DG_CONTROL       1
#define DAT_IDENTITY     3
#define DAT_PARENT       4
#define DAT_STATUS       8
#define MSG_GET          1
#define MSG_GETDEFAULT   3
#define MSG_GETFIRST     4
#define MSG_GETNEXT      5
#define MSG_OPENDSM      0x301
#define MSG_CLOSEDSM     0x302
#define MSG_OPENDS       0x401
#define MSG_CLOSEDS      0x402
#define MSG_USERSELECT   0x403
#define TWRC_SUCCESS     0
#define TWRC_FAILURE     1
#define TWRC_CANCEL      3
#define TWRC_ENDOFLIST   7
#define TWCC_SUCCESS     0
#define TWCC_LOWMEMORY   2
#define TWCC_NODS        3
#define TWCC_BADPROTOCOL 9
#define TWCC_BADVALUE    10
#define TWCC_SEQERROR    11
#define TWCC_BADDEST     12

#define MAX_SOURCES 64

typedef struct
{
	char path[MAX_PATH];
	TW_IDENTITY id;
	HMODULE mod;          /* while open */
	DSENTRY entry;
} source;

/* per process (this DLL's data is private to each process) */
static BOOL dsm_open;
static DWORD app_id, next_id = 1;
static HWND parent;
static WORD condition;
static source src[MAX_SOURCES];
static int nsrc, cursor;
static BOOL listed;

static void add_sources(const char* dir, int depth)
{
	char pat[MAX_PATH], path[MAX_PATH];
	WIN32_FIND_DATAA fd;
	HANDLE f;
	if (lstrlenA(dir) + 16 >= MAX_PATH)
		return;
	lstrcpyA(pat, dir);
	lstrcatA(pat, "\\*.*");
	f = FindFirstFileA(pat, &fd);
	if (f == INVALID_HANDLE_VALUE)
		return;
	do
	{
		int n = lstrlenA(fd.cFileName);
		if (lstrlenA(dir) + n + 2 >= MAX_PATH)
			continue;
		lstrcpyA(path, dir);
		lstrcatA(path, "\\");
		lstrcatA(path, fd.cFileName);
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			if (depth == 0 && lstrcmpA(fd.cFileName, ".") && lstrcmpA(fd.cFileName, ".."))
				add_sources(path, 1);
		}
		else if (n > 3 && !lstrcmpiA(fd.cFileName + n - 3, ".ds") && nsrc < MAX_SOURCES)
		{
			/* ask the source who it is (98: MSG_GET with a NULL origin) */
			HMODULE m = LoadLibraryA(path);
			DSENTRY e = m ? (DSENTRY) GetProcAddress(m, "DS_Entry") : NULL;
			source* s = src + nsrc;
			memset(s, 0, sizeof(*s));
			if (e && e(NULL, DG_CONTROL, DAT_IDENTITY, MSG_GET, &s->id) == TWRC_SUCCESS)
			{
				lstrcpyA(s->path, path);
				s->id.Id = next_id++;
				nsrc++;
			}
			if (m)
				FreeLibrary(m);
		}
	} while (FindNextFileA(f, &fd));
	FindClose(f);
}

/* the sources installed now; open ones stay as they are */
static void list_sources(void)
{
	char dir[MAX_PATH];
	int i, keep = 0;
	for (i = 0 ; i < nsrc ; i++)
		if (src[i].mod)
			src[keep++] = src[i];
	nsrc = keep;
	if (GetWindowsDirectoryA(dir, MAX_PATH - 16))
	{
		source open_ones[MAX_SOURCES];
		int nopen = nsrc, j;
		memcpy(open_ones, src, nopen * sizeof(source));
		nsrc = 0;
		lstrcatA(dir, "\\TWAIN_32");
		add_sources(dir, 0);
		/* a source that is open keeps its entry (and Id) */
		for (j = 0 ; j < nopen ; j++)
		{
			for (i = 0 ; i < nsrc ; i++)
				if (!lstrcmpiA(src[i].path, open_ones[j].path))
				{
					src[i] = open_ones[j];
					break;
				}
			if (i == nsrc && nsrc < MAX_SOURCES)
				src[nsrc++] = open_ones[j];
		}
	}
	listed = TRUE;
}

static source* by_id(DWORD id)
{
	int i;
	for (i = 0 ; i < nsrc ; i++)
		if (src[i].id.Id == id)
			return src + i;
	return NULL;
}

static source* default_source(void)
{
	char path[MAX_PATH];
	int i;
	if (!listed)
		list_sources();
	if (GetProfileStringA("twain", "default source", "", path, MAX_PATH))
		for (i = 0 ; i < nsrc ; i++)
			if (!lstrcmpiA(src[i].path, path))
				return src + i;
	return nsrc ? src : NULL;
}

static WORD fail(WORD cc)
{
	condition = cc;
	return TWRC_FAILURE;
}

static WORD open_source(TW_IDENTITY* origin, TW_IDENTITY* id)
{
	source* s = NULL;
	WORD rc;
	int i;
	if (!id)
		return fail(TWCC_BADVALUE);
	if (!listed)
		list_sources();
	if (!id->ProductName[0])
		s = default_source();
	else
		for (i = 0 ; i < nsrc ; i++)
			if (!strcmp(src[i].id.ProductName, id->ProductName))
			{
				s = src + i;
				break;
			}
	if (!s)
		return fail(nsrc ? TWCC_BADVALUE : TWCC_NODS);
	if (!s->mod)
	{
		s->mod = LoadLibraryA(s->path);
		s->entry = s->mod ? (DSENTRY) GetProcAddress(s->mod, "DS_Entry") : NULL;
		if (!s->entry)
		{
			if (s->mod)
				FreeLibrary(s->mod);
			s->mod = NULL;
			return fail(TWCC_NODS);
		}
	}
	*id = s->id;
	rc = s->entry(origin, DG_CONTROL, DAT_IDENTITY, MSG_OPENDS, id);
	if (rc == TWRC_SUCCESS)
		s->id = *id;
	else if (rc != TWRC_SUCCESS)
	{
		/* the source refused: it is not open (98: the source's answer, no condition of the manager's own) */
		FreeLibrary(s->mod);
		s->mod = NULL;
		s->entry = NULL;
	}
	return rc;
}

static WORD close_source(TW_IDENTITY* origin, source* s, TW_IDENTITY* data)
{
	WORD rc;
	if (!s || !s->mod)
		return TWRC_FAILURE;   /* 98 SE's DSM faults on a source that is not open; no condition here */
	rc = s->entry(origin, DG_CONTROL, DAT_IDENTITY, MSG_CLOSEDS, data ? data : &s->id);
	FreeLibrary(s->mod);
	s->mod = NULL;
	s->entry = NULL;
	return rc;
}

/******************************** the selection dialog ********************************/

#define ID_LIST 100

static INT_PTR CALLBACK select_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	int i, sel;
	switch (msg)
	{
	case WM_INITDIALOG:
	{
		source* d = default_source();
		HWND l = GetDlgItem(h, ID_LIST);
		SetWindowLongA(h, DWL_USER, lp);
		for (i = 0 ; i < nsrc ; i++)
		{
			int at = (int) SendMessageA(l, LB_ADDSTRING, 0, (LPARAM) src[i].id.ProductName);
			SendMessageA(l, LB_SETITEMDATA, at, i);
			if (src + i == d)
				SendMessageA(l, LB_SETCURSEL, at, 0);
		}
		if (SendMessageA(l, LB_GETCURSEL, 0, 0) < 0)
			SendMessageA(l, LB_SETCURSEL, 0, 0);
		EnableWindow(GetDlgItem(h, IDOK), nsrc > 0);
		return TRUE;
	}
	case WM_COMMAND:
		if (LOWORD(wp) == IDOK || (LOWORD(wp) == ID_LIST && HIWORD(wp) == LBN_DBLCLK))
		{
			HWND l = GetDlgItem(h, ID_LIST);
			sel = (int) SendMessageA(l, LB_GETCURSEL, 0, 0);
			if (sel < 0)
				return TRUE;
			EndDialog(h, 1 + SendMessageA(l, LB_GETITEMDATA, sel, 0));
			return TRUE;
		}
		if (LOWORD(wp) == IDCANCEL)
		{
			EndDialog(h, 0);
			return TRUE;
		}
		break;
	}
	return FALSE;
}

static WORD* dlg_align(WORD* p)
{
	return (WORD*) (((ULONG_PTR) p + 3) & ~3);
}

static WORD* dlg_text(WORD* p, const char* s)
{
	return p + MultiByteToWideChar(CP_ACP, 0, s, -1, (LPWSTR) p, 64);
}

static WORD* dlg_item(WORD* p, DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls, const char* text)
{
	DLGITEMTEMPLATE* t = (DLGITEMTEMPLATE*) dlg_align(p);
	t->style = style | WS_CHILD | WS_VISIBLE;
	t->dwExtendedStyle = 0;
	t->x = x; t->y = y; t->cx = cx; t->cy = cy; t->id = id;
	p = (WORD*) (t + 1);
	*p++ = 0xffff;
	*p++ = cls;
	p = dlg_text(p, text);
	*p++ = 0;
	return p;
}

static int select_dialog(HWND owner)
{
	DWORD buf[256];
	DLGTEMPLATE* t = (DLGTEMPLATE*) buf;
	WORD* p;
	memset(buf, 0, sizeof(buf));
	t->style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT | DS_CENTER;
	t->cdit = 4;
	t->cx = 186; t->cy = 102;
	p = (WORD*) (t + 1);
	*p++ = 0;                       /* no menu */
	*p++ = 0;                       /* the dialog class */
	p = dlg_text(p, "Select Source");
	*p++ = 8;
	p = dlg_text(p, "MS Sans Serif");
	p = dlg_item(p, SS_LEFT, 7, 6, 120, 9, 0xffff, 0x82, "Sources:");
	p = dlg_item(p, LBS_NOTIFY | LBS_SORT | WS_BORDER | WS_VSCROLL | WS_TABSTOP, 7, 17, 120, 78, ID_LIST, 0x83, "");
	p = dlg_item(p, BS_DEFPUSHBUTTON | WS_TABSTOP, 134, 17, 45, 14, IDOK, 0x80, "Select");
	p = dlg_item(p, BS_PUSHBUTTON | WS_TABSTOP, 134, 35, 45, 14, IDCANCEL, 0x80, "Cancel");
	return (int) DialogBoxIndirectParamA(GetModuleHandleA("TWAIN_32.DLL"), t, owner, select_proc, 0);
}

/******************************** DSM_Entry ********************************/

static WORD manager(TW_IDENTITY* origin, DWORD dg, WORD dat, WORD msg, void* data)
{
	TW_IDENTITY* id = (TW_IDENTITY*) data;
	source* s;
	int i;
	if (dg != DG_CONTROL)
		return fail(TWCC_BADPROTOCOL);
	switch (dat)
	{
	case DAT_PARENT:
		if (msg == MSG_CLOSEDSM)
		{
			for (i = 0 ; i < nsrc ; i++)
				if (src[i].mod)
					close_source(origin, src + i, NULL);
			dsm_open = FALSE;
			app_id = 0;
			condition = TWCC_SUCCESS;
			return TWRC_SUCCESS;
		}
		return fail(msg == MSG_OPENDSM ? TWCC_SEQERROR : TWCC_BADPROTOCOL);
	case DAT_STATUS:
		if (msg != MSG_GET || !data)
			return fail(msg != MSG_GET ? TWCC_BADPROTOCOL : TWCC_BADVALUE);
		((TW_STATUS*) data)->ConditionCode = condition;
		((TW_STATUS*) data)->Reserved = 0;
		condition = TWCC_SUCCESS;
		return TWRC_SUCCESS;
	case DAT_IDENTITY:
		switch (msg)
		{
		case MSG_GETFIRST:
			if (!id)
				return fail(TWCC_BADVALUE);   /* 98 SE's DSM faults */
			list_sources();
			cursor = 0;
			/* fall through */
		case MSG_GETNEXT:
			if (!id)
				return fail(TWCC_BADVALUE);
			if (!listed)
				list_sources();
			if (cursor >= nsrc)
				return TWRC_ENDOFLIST;
			*id = src[cursor++].id;
			return TWRC_SUCCESS;
		case MSG_GETDEFAULT:
			if (!id)
				return fail(TWCC_BADVALUE);
			s = default_source();
			if (!s)
				return fail(TWCC_NODS);
			*id = s->id;
			return TWRC_SUCCESS;
		case MSG_OPENDS:
			return open_source(origin, id);
		case MSG_CLOSEDS:
			return close_source(origin, id ? by_id(id->Id) : NULL, id);
		case MSG_USERSELECT:
			if (!id)
				return fail(TWCC_BADVALUE);
			list_sources();
			i = select_dialog(parent && IsWindow(parent) ? parent : GetActiveWindow());
			if (i <= 0 || i > nsrc)
				return TWRC_CANCEL;
			*id = src[i - 1].id;
			WriteProfileStringA("twain", "default source", src[i - 1].path);
			return TWRC_SUCCESS;
		}
		break;
	}
	return fail(TWCC_BADPROTOCOL);
}

X95 WORD WINAPI x95_DSM_Entry(TW_IDENTITY* origin, TW_IDENTITY* dest, DWORD dg, WORD dat, WORD msg, void* data)
{
	source* s;
	if (!origin)
		return TWRC_FAILURE;
	if (!dsm_open)
	{
		if (!dest && dg == DG_CONTROL && dat == DAT_PARENT && msg == MSG_OPENDSM)
		{
			dsm_open = TRUE;
			app_id = next_id++;
			origin->Id = app_id;
			parent = data ? *(HWND*) data : NULL;
			condition = TWCC_SUCCESS;
			return TWRC_SUCCESS;
		}
		return TWRC_FAILURE;
	}
	if (origin->Id != app_id)
		return TWRC_FAILURE;
	if (!dest)
		return manager(origin, dg, dat, msg, data);
	s = by_id(dest->Id);
	if (!s)
		return fail(TWCC_BADDEST);
	if (!s->mod)
		return TWRC_FAILURE;   /* listed but not open: no condition (98) */
	return s->entry(origin, dg, dat, msg, data);
}

/* the dialog procedures and the message hook of 98's DSM: nothing of this DSM uses them; called directly they
 * answer as 98's do with no dialog of theirs (0) */
X95 INT_PTR WINAPI x95_ChooseDlgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return 0;
}

X95 INT_PTR WINAPI x95_AboutDlgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return 0;
}

X95 INT_PTR WINAPI x95_WGDlgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return 0;
}

X95 LRESULT WINAPI x95_InfoHook(int code, WPARAM wp, LPARAM lp)
{
	return code < 0 ? CallNextHookEx(NULL, code, wp, lp) : 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	int i;
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(inst);
	else if (reason == DLL_PROCESS_DETACH && !reserved)
		for (i = 0 ; i < nsrc ; i++)
			if (src[i].mod)
				FreeLibrary(src[i].mod);
	return TRUE;
}
