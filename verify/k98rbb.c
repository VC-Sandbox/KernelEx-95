/*
 *  k98rbb - rebar bands of Internet Explorer 4's size (GPL v2). Windows 98 SE has COMCTL32 5.80, Windows 95 OSR2
 *  4.70, which knows REBARBANDINFO only up to wID (38h) and lacks RB_GETBANDINFOA/W; KernelEx 95 converts for the
 *  programs it runs (apilibs/kexbases/k95/k95_rebar.c, inventory item REBAR: MFC 7.1 / FileZilla 2.2.22).
 *  Inserts, sets, reads and deletes bands with cbSize 30h, 38h, 3Ch, 50h and 64h, A and W, and logs every answer
 *  and field, so a 98 SE log and a 95 + KernelEx log can be compared line by line. Fields the call must not touch
 *  are pre-filled with 77777777h. Lines starting with "layout" depend on the band layout (4.70 and 5.80 lay bands
 *  out differently; expected to differ). The calls with a NULL structure come last, on a rebar of their own.
 *  Log k98rbb.log beside the EXE.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98rbb.exe k98rbb.c
 *         -luser32 -lgdi32 -lcomctl32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>

#define RB_GETBANDINFO_OLD (WM_USER + 5)
#define FILL 0x77777777

/* REBARBANDINFO up to the Windows Vista fields (64h) */
typedef struct
{
	UINT cbSize, fMask, fStyle;
	COLORREF clrFore, clrBack;
	void* lpText;
	int cch, iImage;
	HWND hwndChild;
	UINT cxMinChild, cyMinChild, cx;
	HBITMAP hbmBack;
	UINT wID;
	UINT cyChild, cyMaxChild, cyIntegral, cxIdeal;
	LPARAM lParam;
	UINT cxHeader;
	RECT rcChevronLocation;
	UINT uChevronState;
} RBBI;

typedef struct { DWORD cbSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformID; } DVI;

static FILE* g;
static HWND rb, child[4];

static const char* who(HWND h)
{
	static char s[16];
	int i;
	if (!h)
		return "NULL";
	for (i = 0 ; i < 4 ; i++)
		if (h == child[i])
		{
			sprintf(s, "button%d", i);
			return s;
		}
	return (DWORD) h == FILL ? "untouched" : "other";
}

static void fill(RBBI* b, UINT size, UINT mask)
{
	memset(b, 0x77, sizeof(*b));
	b->cbSize = size;
	b->fMask = mask;
}

static LRESULT insert(int idx, UINT size, BOOL wide, UINT mask, UINT style, int btn, const char* text, UINT id,
	UINT cyChild, LPARAM lp)
{
	RBBI b;
	WCHAR w[64];
	LRESULT r;
	memset(&b, 0, sizeof(b));
	b.cbSize = size;
	b.fMask = mask;
	b.fStyle = style;
	if (wide)
	{
		MultiByteToWideChar(CP_ACP, 0, text, -1, w, 64);
		b.lpText = w;
	}
	else
		b.lpText = (void*) text;
	b.hwndChild = child[btn];
	b.cxMinChild = 40;
	b.cyMinChild = 20;
	b.cx = 150;
	b.wID = id;
	b.cyChild = cyChild;
	b.cyMaxChild = 60;
	b.cyIntegral = 2;
	b.cxIdeal = 120 + btn;
	b.lParam = lp;
	b.cxHeader = 7;
	r = SendMessageA(rb, wide ? RB_INSERTBANDW : RB_INSERTBANDA, idx, (LPARAM) &b);
	fprintf(g, "INSERTBAND%c(%d, cbSize %02x, mask %03x, style %03x, %s, id %u) -> %ld, count %ld\n", wide ? 'W' : 'A',
		idx, size, mask, style, text, id, (long) r, (long) SendMessageA(rb, RB_GETBANDCOUNT, 0, 0));
	return r;
}

static void dump(const char* what, int i, RBBI* b, LRESULT r, BOOL wide)
{
	char t[64];
	fprintf(g, "%s(%d, cbSize %02x, mask %03x) -> %ld", what, i, b->cbSize, b->fMask, (long) r);
	if (!r)
	{
		fprintf(g, "\n");
		return;
	}
	fprintf(g, ": style %08x", b->fStyle);
	if (b->fMask & RBBIM_TEXT)
	{
		if ((DWORD) b->lpText == FILL)
			strcpy(t, "?");
		else if (wide)
			WideCharToMultiByte(CP_ACP, 0, (LPCWSTR) b->lpText, -1, t, 64, NULL, NULL);
		else
			lstrcpynA(t, (const char*) b->lpText, 64);
		fprintf(g, " text \"%s\" cch %d", t, b->cch);
	}
	fprintf(g, " child %s minchild %u,%u id %u", who(b->hwndChild), b->cxMinChild, b->cyMinChild, b->wID);
	if (b->cbSize >= 0x50)
		fprintf(g, " cyChild %u cyMaxChild %u cyIntegral %u cxIdeal %u lParam %08lx cxHeader %u", b->cyChild,
			b->cyMaxChild, b->cyIntegral, b->cxIdeal, (DWORD) b->lParam, b->cxHeader);
	else
		fprintf(g, " after V3 %08x", b->cyChild);
	if (b->cbSize >= 0x64)
		fprintf(g, " chevron %08x", b->uChevronState);
	fprintf(g, " colors %s image %d bitmap %s\n", b->clrFore == FILL ? "untouched" : "set", b->iImage,
		(DWORD) b->hbmBack == FILL ? "untouched" : b->hbmBack ? "set" : "NULL");
	if (b->fMask & RBBIM_SIZE)
		fprintf(g, "layout %s(%d): cx %u\n", what, i, b->cx);
}

static void get(int i, UINT msg, UINT size, UINT mask)
{
	RBBI b;
	char a[64];
	WCHAR w[64];
	const char* what = msg == RB_GETBANDINFOA ? "GETBANDINFOA" : msg == RB_GETBANDINFOW ? "GETBANDINFOW" : "GETBANDINFO(old +5)";
	LRESULT r;
	fill(&b, size, mask);
	memset(a, 0, sizeof(a));
	memset(w, 0, sizeof(w));
	b.lpText = msg == RB_GETBANDINFOW ? (void*) w : (void*) a;
	b.cch = 64;
	r = SendMessageA(rb, msg, i, (LPARAM) &b);
	dump(what, i, &b, r, msg == RB_GETBANDINFOW);
}

static void set(int i, UINT size, BOOL wide, UINT mask, UINT style, const char* text, LPARAM lp, UINT ideal, UINT header)
{
	RBBI b;
	WCHAR w[64];
	LRESULT r;
	memset(&b, 0, sizeof(b));
	b.cbSize = size;
	b.fMask = mask;
	b.fStyle = style;
	if (wide)
	{
		MultiByteToWideChar(CP_ACP, 0, text, -1, w, 64);
		b.lpText = w;
	}
	else
		b.lpText = (void*) text;
	b.lParam = lp;
	b.cxIdeal = ideal;
	b.cxHeader = header;
	b.cxMinChild = 30;
	b.cyMinChild = 18;
	b.cyChild = 25;
	b.cyMaxChild = 50;
	b.cyIntegral = 3;
	b.wID = 900 + i;
	r = SendMessageA(rb, wide ? RB_SETBANDINFOW : RB_SETBANDINFOA, i, (LPARAM) &b);
	fprintf(g, "SETBANDINFO%c(%d, cbSize %02x, mask %03x, style %03x) -> %ld\n", wide ? 'W' : 'A', i, size, mask, style, (long) r);
}

static void all(const char* when)
{
	int i, n = (int) SendMessageA(rb, RB_GETBANDCOUNT, 0, 0);
	fprintf(g, "[%s] count %d\n", when, n);
	for (i = 0 ; i < n ; i++)
	{
		get(i, RB_GETBANDINFOA, 0x50, 0xfff);
		get(i, RB_GETBANDINFOW, 0x50, RBBIM_TEXT | RBBIM_ID | RBBIM_LPARAM | RBBIM_STYLE);
	}
}

int main(void)
{
	char log[MAX_PATH], *s;
	HWND parent;
	HMODULE cc;
	INITCOMMONCONTROLSEX icc;
	BOOL (WINAPI* iccex)(INITCOMMONCONTROLSEX*);
	HRESULT (WINAPI* dgv)(DVI*);
	DVI dv;
	int i;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98rbb.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98rbb version %08lx\n", GetVersion());
	InitCommonControls();
	cc = GetModuleHandleA("COMCTL32.DLL");
	iccex = (BOOL (WINAPI*)(INITCOMMONCONTROLSEX*)) GetProcAddress(cc, "InitCommonControlsEx");
	dgv = (HRESULT (WINAPI*)(DVI*)) GetProcAddress(cc, "DllGetVersion");
	memset(&dv, 0, sizeof(dv));
	dv.cbSize = sizeof(dv);
	if (dgv && dgv(&dv) == S_OK)
		fprintf(g, "info: COMCTL32 %lu.%lu.%lu (4.70 on plain 95, 5.80 on 98 SE)\n", dv.dwMajorVersion, dv.dwMinorVersion, dv.dwBuildNumber);
	else
		fprintf(g, "info: COMCTL32 without DllGetVersion\n");
	if (iccex)
	{
		icc.dwSize = sizeof(icc);
		icc.dwICC = ICC_COOL_CLASSES | ICC_BAR_CLASSES;
		fprintf(g, "InitCommonControlsEx(ICC_COOL_CLASSES) -> %d\n", iccex(&icc));
	}
	parent = CreateWindowExA(0, "STATIC", "k98rbb", WS_POPUP, 0, 0, 640, 200, NULL, NULL, NULL, NULL);
	rb = CreateWindowExA(0, "ReBarWindow32", NULL, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | RBS_VARHEIGHT
		| CCS_NODIVIDER, 0, 0, 640, 60, parent, (HMENU) 1, NULL, NULL);
	fprintf(g, "CreateWindowExA(ReBarWindow32) -> %s\n", rb ? "window" : "NULL");
	if (!rb)
	{
		fclose(g);
		return 2;
	}
	for (i = 0 ; i < 4 ; i++)
		child[i] = CreateWindowExA(0, "BUTTON", "b", WS_CHILD | WS_VISIBLE, 0, 0, 40, 20, rb, (HMENU) (100 + i), NULL, NULL);

	fprintf(g, "[insert]\n");
	insert(-1, 0x38, FALSE, RBBIM_STYLE | RBBIM_TEXT | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE | RBBIM_ID, RBBS_CHILDEDGE,
		0, "v3", 10, 0, 0);
	insert(-1, 0x50, FALSE, 0xfff, RBBS_BREAK | RBBS_VARIABLEHEIGHT | RBBS_GRIPPERALWAYS | RBBS_CHILDEDGE, 1, "ie4", 11, 22,
		0x11111111);
	insert(0, 0x64, FALSE, 0xfff, RBBS_NOGRIPPER | RBBS_USECHEVRON, 2, "vista", 12, 24, 0x22222222);
	insert(-1, 0x30, FALSE, RBBIM_TEXT | RBBIM_ID, 0, 3, "small", 13, 0, 0);
	insert(-1, 0x3c, FALSE, RBBIM_TEXT | RBBIM_ID | RBBIM_LPARAM, 0, 3, "3c", 14, 0, 0x33333333);
	insert(1, 0x50, TRUE, RBBIM_TEXT | RBBIM_ID | RBBIM_LPARAM | RBBIM_CHILD | RBBIM_STYLE, RBBS_HIDETITLE, 3, "wide", 15, 0,
		0x44444444);
	insert(99, 0x50, FALSE, RBBIM_TEXT | RBBIM_ID | RBBIM_LPARAM, 0, 0, "far", 16, 0, 0x55555555);
	insert(-1, 0x50, FALSE, 0x1000 | RBBIM_ID, 0, 0, "unknownmask", 17, 0, 0);
	all("after insert");

	fprintf(g, "[get variants, band 0 and 1]\n");
	for (i = 0 ; i < 2 ; i++)
	{
		get(i, RB_GETBANDINFOA, 0x38, 0xfff);
		get(i, RB_GETBANDINFOA, 0x30, 0xfff);
		get(i, RB_GETBANDINFOA, 0x3c, 0xfff);
		get(i, RB_GETBANDINFOA, 0x64, 0xfff);
		get(i, RB_GETBANDINFOA, 0x50, RBBIM_LPARAM);
		get(i, RB_GETBANDINFOA, 0x50, RBBIM_CHILDSIZE);
		get(i, RB_GETBANDINFOA, 0x50, 0);
		get(i, RB_GETBANDINFO_OLD, 0x38, RBBIM_TEXT | RBBIM_ID | RBBIM_CHILD);
		get(i, RB_GETBANDINFO_OLD, 0x50, 0xfff);
		get(i, RB_GETBANDINFOW, 0x38, RBBIM_TEXT | RBBIM_ID);
	}
	get(50, RB_GETBANDINFOA, 0x50, 0xfff);
	get(-1, RB_GETBANDINFOA, 0x50, 0xfff);

	fprintf(g, "[set]\n");
	set(0, 0x50, FALSE, RBBIM_LPARAM | RBBIM_IDEALSIZE | RBBIM_HEADERSIZE, 0, "", 0x66666666, 200, 9);
	set(1, 0x50, FALSE, RBBIM_CHILDSIZE | RBBIM_ID | RBBIM_STYLE, RBBS_VARIABLEHEIGHT | RBBS_TOPALIGN, "", 0, 0, 0);
	set(2, 0x50, TRUE, RBBIM_TEXT | RBBIM_LPARAM, 0, "wset", 0x77770000, 0, 0);
	set(3, 0x38, FALSE, RBBIM_TEXT | RBBIM_ID, 0, "aset", 0, 0, 0);
	set(3, 0x30, FALSE, RBBIM_TEXT, 0, "small", 0, 0, 0);
	set(3, 0x64, FALSE, RBBIM_TEXT | RBBIM_LPARAM, 0, "vset", 0x12121212, 0, 0);
	set(40, 0x50, FALSE, RBBIM_LPARAM, 0, "", 1, 0, 0);
	all("after set");

	fprintf(g, "[delete]\n");
	fprintf(g, "DELETEBAND(0) -> %ld\n", (long) SendMessageA(rb, RB_DELETEBAND, 0, 0));
	fprintf(g, "DELETEBAND(2) -> %ld\n", (long) SendMessageA(rb, RB_DELETEBAND, 2, 0));
	fprintf(g, "DELETEBAND(77) -> %ld\n", (long) SendMessageA(rb, RB_DELETEBAND, 77, 0));
	all("after delete");

	fprintf(g, "[create with CreateWindowExW]\n");
	DestroyWindow(rb);
	for (i = 0 ; i < 4 ; i++)
		child[i] = CreateWindowExA(0, "BUTTON", "b", WS_CHILD | WS_VISIBLE, 0, 0, 40, 20, parent, (HMENU) (100 + i), NULL, NULL);
	rb = CreateWindowExW(0, L"ReBarWindow32", NULL, WS_CHILD | WS_VISIBLE | RBS_VARHEIGHT, 0, 0, 640, 60, parent, (HMENU) 2,
		NULL, NULL);
	fprintf(g, "CreateWindowExW(ReBarWindow32) -> %s\n", rb ? "window" : "NULL");
	if (rb)
	{
		for (i = 0 ; i < 4 ; i++)
			SetParent(child[i], rb);
		insert(-1, 0x50, TRUE, RBBIM_TEXT | RBBIM_ID | RBBIM_LPARAM | RBBIM_CHILD, 0, 0, "w1", 21, 0, 0x0a0a0a0a);
		insert(-1, 0x50, FALSE, RBBIM_TEXT | RBBIM_ID | RBBIM_LPARAM | RBBIM_CHILD, 0, 1, "a2", 22, 0, 0x0b0b0b0b);
		all("CreateWindowExW rebar");
	}

	/* last, on a rebar of its own: COMCTL32 5.81 (Internet Explorer 5.5 on 95) faults on RB_GETBANDINFOA with a NULL
	 * structure, where 98 SE's 5.80 answers 0 */
	fprintf(g, "[NULL band pointers]\n");
	if (rb)
		DestroyWindow(rb);
	rb = CreateWindowExA(0, "ReBarWindow32", NULL, WS_CHILD | WS_VISIBLE | RBS_VARHEIGHT, 0, 0, 640, 60, parent, (HMENU) 3,
		NULL, NULL);
	if (rb)
	{
		child[0] = CreateWindowExA(0, "BUTTON", "b", WS_CHILD | WS_VISIBLE, 0, 0, 40, 20, rb, (HMENU) 100, NULL, NULL);
		insert(-1, 0x50, FALSE, RBBIM_TEXT | RBBIM_ID | RBBIM_LPARAM | RBBIM_CHILD, 0, 0, "n1", 31, 0, 0x31313131);
		fprintf(g, "SETBANDINFOA(0, NULL) -> %ld\n", (long) SendMessageA(rb, RB_SETBANDINFOA, 0, 0));
		get(0, RB_GETBANDINFOA, 0x50, RBBIM_TEXT | RBBIM_ID | RBBIM_LPARAM);
		fprintf(g, "GETBANDINFOA(0, NULL) -> %ld\n", (long) SendMessageA(rb, RB_GETBANDINFOA, 0, 0));
	}
	DestroyWindow(parent);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
