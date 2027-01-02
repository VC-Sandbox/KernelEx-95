/*
 *  K95UPD - gets Microsoft's updates for Windows 95 from the Internet Archive and installs them in order
 *  Copyright (C) 2026, KernelEx 95 contributors
 *
 *  This file is part of KernelEx source code. Licence: GNU GPL 2, see License.txt.
 *
 *  Needs only what a plain Windows 95 OSR 2 has (no C run-time library, no Internet Explorer). It contains no
 *  Microsoft files: updates.h (made by mkupdates.py) has the address, size and SHA-1 of each of Microsoft's files, and
 *  a file is used only when its SHA-1 is right. Everything is downloaded before anything is installed. The state is
 *  kept in the registry, so that the program goes on by itself after each restart.
 */
#include <winsock.h>
#include <windows.h>
#include <tlhelp32.h>

typedef struct { const char *name, *url; DWORD size; const char *sha1; } FILEREC;
/* kind: v = version of the file at least hi.lo, e = the file exists, s = the file has at least hi bytes, x = DirectX */
typedef struct { char kind; const char *path; DWORD hi, lo; } CHECK;
typedef struct {
	const char *id, *name;
	int restart;                    /* restart Windows afterwards */
	int autook;                     /* its setup ends with a box that has only an OK button: press it */
	const char *cmd[4];             /* %D = folder with its files, %X = its folder for unpacking, %S = SYSTEM, %F = fonts */
	const CHECK *chk; int nchk;
	const FILEREC *files; int nfiles;
	const char *ini;                /* a text file that has to lie beside the files: name|text */
	int optional;                   /* not ticked at the start */
	int notwith;                    /* cannot be installed once this item is there, -1 = none */
} ITEM;
#define V(a, b, c, d) (((DWORD)(a) << 16) | (b)), (((DWORD)(c) << 16) | (d))
#include "updates.h"

#define NITEMS ((int)(sizeof(items) / sizeof(items[0])))
#define REGKEY "Software\\KernelEx-95 Updates"
#define RUNKEY "Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUNVAL "K95Updates"
#define AGENT  "KernelEx-95-Updates/1.0"
#define WM_WORK (WM_USER + 1)
#define ID_START 10
#define ID_ACCEPT 11
#define ID_ITEM 100
#define ROWH 16

static HINSTANCE g_inst;
static HWND g_wnd, g_chk[64], g_stat[64], g_line, g_start, g_accept, g_bar;
static char g_dir[MAX_PATH], g_exedir[MAX_PATH], g_sys[MAX_PATH], g_win[MAX_PATH];
static char g_todo[64];                 /* per item: 0 = not wanted, 1 = to do, 2 = installed, 3 = failed */
static volatile LONG g_stop;
static int g_busy, g_count, g_resume, g_pct = -1;
static DWORD g_total, g_have;
static char g_err[400];

void *memset(void *d, int c, size_t n) { char *p = d; while (n--) *p++ = (char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { char *p = d; const char *q = s; while (n--) *p++ = *q++; return d; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int starts(const char *s, const char *p) { while (*p) if (lower(*s++) != lower(*p++)) return 0; return 1; }
static char *find(char *s, const char *p) { for (; *s; s++) if (starts(s, p)) return s; return NULL; }
static DWORD num(const char *s) { DWORD v = 0; while (*s == ' ') s++; while (*s >= '0' && *s <= '9') v = v * 10 + *s++ - '0'; return v; }

static void logline(const char *s)
{
	char p[MAX_PATH], t[64]; HANDLE h; DWORD w; SYSTEMTIME st;
	lstrcpyA(p, g_win); lstrcatA(p, "\\K95UPD.TXT");
	h = CreateFileA(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) return;
	SetFilePointer(h, 0, NULL, FILE_END); GetLocalTime(&st);
	wsprintfA(t, "%04d-%02d-%02d %02d:%02d:%02d ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
	WriteFile(h, t, lstrlenA(t), &w, NULL); WriteFile(h, s, lstrlenA(s), &w, NULL); WriteFile(h, "\r\n", 2, &w, NULL);
	CloseHandle(h);
}
static void line(const char *s) { SetWindowTextA(g_line, s); }
static void stat(int i, const char *s) { SetWindowTextA(g_stat[i], s); }
static void bar(int pct) { if (pct != g_pct) { g_pct = pct; InvalidateRect(g_bar, NULL, FALSE); } }

/* ---- SHA-1 ---- */
typedef struct { DWORD h[5], len; BYTE b[64]; DWORD n; } SHA;
static DWORD rol(DWORD x, int n) { return (x << n) | (x >> (32 - n)); }
static void sha_block(SHA *s)
{
	DWORD w[80], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f, k, t; int i;
	for (i = 0; i < 16; i++) w[i] = (DWORD)s->b[i*4] << 24 | (DWORD)s->b[i*4+1] << 16 | (DWORD)s->b[i*4+2] << 8 | s->b[i*4+3];
	for (; i < 80; i++) w[i] = rol(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
	for (i = 0; i < 80; i++) {
		if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; } else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
		else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; } else { f = b ^ c ^ d; k = 0xCA62C1D6; }
		t = rol(a, 5) + f + e + k + w[i]; e = d; d = c; c = rol(b, 30); b = a; a = t;
	}
	s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
static void sha_init(SHA *s) { s->h[0] = 0x67452301; s->h[1] = 0xEFCDAB89; s->h[2] = 0x98BADCFE; s->h[3] = 0x10325476; s->h[4] = 0xC3D2E1F0; s->len = s->n = 0; }
static void sha_add(SHA *s, const BYTE *p, DWORD n) { s->len += n; while (n--) { s->b[s->n++] = *p++; if (s->n == 64) { sha_block(s); s->n = 0; } } }
static int sha_is(SHA *s, const char *hex)
{
	DWORD len = s->len; BYTE x = 0x80, z = 0, l[8]; char t[48];
	sha_add(s, &x, 1); while (s->n != 56) sha_add(s, &z, 1);
	l[0] = l[1] = l[2] = 0; l[3] = (BYTE)(len >> 29); l[4] = (BYTE)(len >> 21); l[5] = (BYTE)(len >> 13); l[6] = (BYTE)(len >> 5); l[7] = (BYTE)(len << 3);
	sha_add(s, l, 8);
	wsprintfA(t, "%08lx%08lx%08lx%08lx%08lx", s->h[0], s->h[1], s->h[2], s->h[3], s->h[4]);
	return !lstrcmpA(t, hex);
}
static int file_ok(const char *path, const FILEREC *f)
{
	static BYTE b[16384]; SHA s; DWORD n; HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) return 0;
	if (GetFileSize(h, NULL) != f->size) { CloseHandle(h); return 0; }
	sha_init(&s); while (ReadFile(h, b, sizeof(b), &n, NULL) && n) sha_add(&s, b, n);
	CloseHandle(h); return sha_is(&s, f->sha1);
}

/* ---- what is installed ---- */
static void expand(char *d, const char *s, int item)
{
	for (; *s; s++) {
		if (*s != '%') { *d++ = *s; continue; }
		switch (*++s) {
		case 'S': lstrcpyA(d, g_sys); break;
		case 'W': lstrcpyA(d, g_win); break;
		case 'F': lstrcpyA(d, g_win); lstrcatA(d, "\\FONTS"); break;
		case 'D': wsprintfA(d, "%s\\%s", g_dir, items[item].id); break;
		case 'X': wsprintfA(d, "%s\\%s.X", g_dir, items[item].id); break;
		case 'C': { HKEY k; DWORD n = MAX_PATH; lstrcpyA(d, "C:\\Program Files\\Common Files");
			if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion", 0, KEY_QUERY_VALUE, &k)) {
				char t[MAX_PATH]; if (!RegQueryValueExA(k, "CommonFilesDir", NULL, NULL, (BYTE *)t, &n) && n > 1) lstrcpyA(d, t);
				RegCloseKey(k); } break; }
		default: *d = 0; }
		while (*d) d++;
	}
	*d = 0;
}
static int version(const char *path, DWORD *hi, DWORD *lo)
{
	DWORD z, n = GetFileVersionInfoSizeA((char *)path, &z); void *b; VS_FIXEDFILEINFO *v; UINT l; int ok = 0;
	if (!n || !(b = GlobalAlloc(GPTR, n + 64))) return 0;
	if (GetFileVersionInfoA((char *)path, 0, n, b) && VerQueryValueA(b, "\\", (void **)&v, &l) && l) { *hi = v->dwFileVersionMS; *lo = v->dwFileVersionLS; ok = 1; }
	GlobalFree(b); return ok;
}
static int installed(int i)
{
	int j; char p[MAX_PATH]; DWORD hi, lo;
	for (j = 0; j < items[i].nchk; j++) {
		const CHECK *c = &items[i].chk[j];
		if (c->kind == 'x') {
			HKEY k; char t[64]; DWORD n = sizeof(t) - 1; LONG e;
			if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\DirectX", 0, KEY_QUERY_VALUE, &k)) return 0;
			memset(t, 0, sizeof(t)); e = RegQueryValueExA(k, "Version", NULL, NULL, (BYTE *)t, &n); RegCloseKey(k);
			if (e || lstrcmpA(t, c->path) < 0) return 0;     /* "4.08.00.0400": the same width in every version */
			continue;
		}
		expand(p, c->path, i);
		if (c->kind == 'v') { if (!version(p, &hi, &lo) || hi < c->hi || (hi == c->hi && lo < c->lo)) return 0; }
		else {
			WIN32_FIND_DATAA f; HANDLE h = FindFirstFileA(p, &f);
			if (h == INVALID_HANDLE_VALUE) return 0;
			FindClose(h); if (c->kind == 's' && f.nFileSizeLow < c->hi) return 0;
		}
	}
	return 1;
}

/* ---- state ---- */
static void save(void)
{
	HKEY k; DWORD d;
	if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, REGKEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &d)) return;
	RegSetValueExA(k, "Items", 0, REG_SZ, (BYTE *)g_todo, NITEMS + 1); RegCloseKey(k); RegFlushKey(HKEY_LOCAL_MACHINE);
}
static int load(void)
{
	HKEY k; char t[64]; DWORD n = sizeof(t); int i, r = 0;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, REGKEY, 0, KEY_QUERY_VALUE, &k)) return 0;
	if (!RegQueryValueExA(k, "Items", NULL, NULL, (BYTE *)t, &n) && n == NITEMS + 1) { r = 1; for (i = 0; i < NITEMS; i++) g_todo[i] = t[i]; }
	RegCloseKey(k); return r;
}
static void autostart(int on)
{
	HKEY k; char p[MAX_PATH + 16];
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, RUNKEY, 0, KEY_ALL_ACCESS, &k)) return;
	if (on) { wsprintfA(p, "%s\\K95UPD.EXE /resume", g_dir); RegSetValueExA(k, RUNVAL, 0, REG_SZ, (BYTE *)p, lstrlenA(p) + 1); }
	else { RegDeleteValueA(k, RUNVAL); RegDeleteKeyA(HKEY_LOCAL_MACHINE, REGKEY); }
	RegCloseKey(k); RegFlushKey(HKEY_LOCAL_MACHINE);
}
static void wipe(const char *dir)
{
	char p[MAX_PATH]; WIN32_FIND_DATAA f; HANDLE h;
	wsprintfA(p, "%s\\*.*", dir); h = FindFirstFileA(p, &f);
	if (h != INVALID_HANDLE_VALUE) {
		do {
			if (f.cFileName[0] == '.' && (!f.cFileName[1] || (f.cFileName[1] == '.' && !f.cFileName[2]))) continue;
			wsprintfA(p, "%s\\%s", dir, f.cFileName);
			if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) wipe(p);
			else { SetFileAttributesA(p, FILE_ATTRIBUTE_NORMAL); DeleteFileA(p); }
		} while (FindNextFileA(h, &f));
		FindClose(h);
	}
	RemoveDirectoryA(dir);
}

/* ---- download (HTTP/1.0) ---- */
static int wait_sock(SOCKET s, int wr)
{
	int i; fd_set f; struct timeval t;
	for (i = 0; i < 120 && !g_stop; i++) { FD_ZERO(&f); FD_SET(s, &f); t.tv_sec = 0; t.tv_usec = 500000; if (select(0, wr ? NULL : &f, wr ? &f : NULL, NULL, &t) > 0) return 1; }
	return 0;
}
/* 0 = done, 1 = failed (g_err), 2 = the server asks to wait (*pause seconds) */
static int get(const char *url0, const char *path, const FILEREC *f, DWORD *pause)
{
	static char url[2048], req[2400], hd[8200]; static BYTE b[8192];
	char host[128], t[160]; const char *p; char *q; int hop, n, i, code; SOCKET s; struct sockaddr_in a; struct hostent *e; u_long nb = 1;
	WORD port; DWORD got, w, hn, len; HANDLE h; SHA sha;
	lstrcpynA(url, url0, sizeof(url));
	for (hop = 0; hop < 6; hop++) {
		p = starts(url, "http://") ? url + 7 : starts(url, "https://") ? url + 8 : NULL;
		if (!p) { lstrcpyA(g_err, "unusable address"); return 1; }
		for (i = 0; *p && *p != '/' && *p != ':' && i < 127; i++) host[i] = *p++;
		host[i] = 0; port = 80; if (*p == ':') { port = (WORD)num(p + 1); while (*p && *p != '/') p++; }
		if (!(e = gethostbyname(host))) { wsprintfA(g_err, "%s not found: is this computer connected to the internet?", host); return 1; }
		memset(&a, 0, sizeof(a)); a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = *(u_long *)e->h_addr;
		if ((s = socket(AF_INET, SOCK_STREAM, 0)) == INVALID_SOCKET) { lstrcpyA(g_err, "no socket"); return 1; }
		ioctlsocket(s, FIONBIO, &nb); connect(s, (struct sockaddr *)&a, sizeof(a));
		if (!wait_sock(s, 1)) { closesocket(s); wsprintfA(g_err, "no connection to %s", host); return 1; }
		lstrcpyA(req, "GET "); lstrcatA(req, *p ? p : "/"); lstrcatA(req, " HTTP/1.0\r\nHost: "); lstrcatA(req, host);
		lstrcatA(req, "\r\nUser-Agent: " AGENT "\r\nAccept: */*\r\nConnection: close\r\n\r\n");
		for (i = 0, n = lstrlenA(req); i < n; ) { int r = send(s, req + i, n - i, 0); if (r > 0) i += r; else if (WSAGetLastError() != WSAEWOULDBLOCK || !wait_sock(s, 1)) break; }
		for (hn = 0, q = NULL; hn < 8190 && !q; ) {     /* the header, byte by byte from the buffer of the socket */
			if (!wait_sock(s, 0) || (n = recv(s, hd + hn, 1, 0)) <= 0) break;
			hd[++hn] = 0; if (hn > 3 && !lstrcmpA(hd + hn - 4, "\r\n\r\n")) q = hd + hn;
		}
		if (!q || !starts(hd, "HTTP/")) { closesocket(s); lstrcpyA(g_err, "no answer from the server"); return 1; }
		code = num(hd + 9);
		if (code >= 300 && code < 400 && (q = find(hd, "\r\nlocation:"))) {
			closesocket(s); q += 11; while (*q == ' ') q++;
			for (i = 0; q[i] && q[i] != '\r'; ) i++;
			q[i] = 0;
			if (*q == '/') { char o[160]; wsprintfA(o, "http://%s", host); lstrcpynA(url, o, 160); lstrcpynA(url + lstrlenA(url), q, 1800); }
			else lstrcpynA(url, q, sizeof(url));
			continue;
		}
		if (code == 429 || code == 503) { closesocket(s); q = find(hd, "\r\nretry-after:"); *pause = q ? num(q + 14) : 60; if (*pause < 30) *pause = 30; if (*pause > 300) *pause = 300; wsprintfA(g_err, "the archive is busy (answer %d)", code); return 2; }
		if (code != 200) { closesocket(s); wsprintfA(g_err, "the server answered %d", code); return 1; }
		q = find(hd, "\r\ncontent-length:"); len = q ? num(q + 17) : f->size;
		if (len != f->size) { closesocket(s); wsprintfA(g_err, "wrong size: %lu instead of %lu bytes", len, f->size); return 1; }
		h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
		if (h == INVALID_HANDLE_VALUE) { closesocket(s); wsprintfA(g_err, "cannot write %s", path); return 1; }
		sha_init(&sha); got = 0; i = 1;
		while (got < f->size) {
			if (!wait_sock(s, 0) || (n = recv(s, (char *)b, sizeof(b), 0)) <= 0) break;
			if (got + n > f->size) n = f->size - got;
			if (!WriteFile(h, b, n, &w, NULL) || w != (DWORD)n) { i = 0; break; }
			sha_add(&sha, b, n); got += n;
			wsprintfA(t, "Downloading %s: %lu of %lu KB", f->name, got >> 10, f->size >> 10);
			if (!((got >> 13) & 3)) line(t);
			if (g_total) bar(MulDiv(g_have + got, 100, g_total));
		}
		CloseHandle(h); closesocket(s);
		if (got == f->size && sha_is(&sha, f->sha1)) return 0;
		DeleteFileA(path);
		if (i && got < f->size) wsprintfA(g_err, "the connection ended after %lu of %lu bytes", got, f->size);
		else lstrcpyA(g_err, !i ? "the disk is full" : "the file is not Microsoft's original (wrong SHA-1)");
		return 1;
	}
	lstrcpyA(g_err, "too many redirections"); return 1;
}
static void nap(DWORD sec) { DWORD i; for (i = 0; i < sec * 4 && !g_stop; i++) Sleep(250); }
/* a file without an address (no complete copy in the archive) can only come from the folder of this program */
static int local(const FILEREC *f, char *q)
{
	int i;
	/* UPDATES\\IE55 for Internet Explorer's files: its DCOM95.EXE is another file than the DCOM95 update's */
	static const char *const at[] = { "%s\\UPDATES\\%s", "%s\\UPDATES\\IE55\\%s", "%s\\%s" };
	for (i = 0; i < 3; i++) { wsprintfA(q, at[i], g_exedir, f->name); if (file_ok(q, f)) return 1; }
	return 0;
}
static int offered(int i) { char q[MAX_PATH]; if (items[i].notwith >= 0 && installed(items[i].notwith)) return 0; return items[i].files[0].url[0] || local(&items[i].files[0], q); }
static int fetch(int item, const FILEREC *f)
{
	char p[MAX_PATH], q[MAX_PATH], t[500]; int i, r; DWORD pause;
	wsprintfA(p, "%s\\%s\\%s", g_dir, items[item].id, f->name);
	if (file_ok(p, f)) return 1;
	wsprintfA(t, "Connecting: %s", f->name); line(t);
	if (local(f, q) && CopyFileA(q, p, FALSE)) { SetFileAttributesA(p, FILE_ATTRIBUTE_NORMAL); return 1; }
	if (!f->url[0]) return 0;
	for (i = 0; i < 4 && !g_stop; i++) {
		pause = 5; r = get(f->url, p, f, &pause);
		if (!r) { nap(1); return 1; }
		wsprintfA(t, "%s: %s", f->name, g_err); logline(t);
		if (i < 3 && !g_stop) { wsprintfA(t, "%s: %s. Trying again in %lu seconds...", f->name, g_err, pause); line(t); nap(pause); }
	}
	return 0;
}

/* ---- the Active Accessibility 1.3 kit ----
 * Microsoft's msaardk.exe 1.3 is only left inside its SDK: MSAA_13_SDK.EXE holds a self-extracting ZIP, that one an
 * InstallShield 6 set, whose data2.cab has msaardk.exe in deflated pieces (16-bit length, raw deflate, 32 KB each). Taken
 * from there directly, so that the SDK's own setup need not run. The downloaded file is always the same one (SHA-1), so
 * the place in data2.cab is known; what comes out is checked by its own SHA-1. */
typedef struct { const BYTE *p, *e; DWORD b; int n; BYTE *o, *o0, *oe; int bad; } INF;
typedef struct { WORD cnt[16], sym[288]; } HUF;
static int bits(INF *s, int n)
{
	int v;
	while (s->n < n) { if (s->p >= s->e) { s->bad = 1; return 0; } s->b |= (DWORD)*s->p++ << s->n; s->n += 8; }
	v = (int)(s->b & ((1u << n) - 1)); s->b >>= n; s->n -= n; return v;
}
static int sym(INF *s, const HUF *h)
{
	int code = 0, first = 0, idx = 0, l;
	for (l = 1; l < 16 && !s->bad; l++) { int c = h->cnt[l]; code |= bits(s, 1); if (code - c < first) return h->sym[idx + code - first]; idx += c; first = (first + c) << 1; code <<= 1; }
	s->bad = 1; return 0;
}
static void huf(HUF *h, const BYTE *len, int n)
{
	int i; WORD off[16];
	for (i = 0; i < 16; i++) h->cnt[i] = 0;
	for (i = 0; i < n; i++) h->cnt[len[i]]++;
	h->cnt[0] = 0; off[1] = 0; for (i = 1; i < 15; i++) off[i + 1] = off[i] + h->cnt[i];
	for (i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (WORD)i;
}
/* bytes written, or 0 */
static DWORD inflate(const BYTE *in, DWORD n, BYTE *out, DWORD max)
{
	static const WORD lb[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
	static const BYTE lx[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 }, ord[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
	static const WORD db[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
	static HUF L, D; static BYTE len[320]; INF s; int last, i, c, t, nl, nd, nc;
	s.p = in; s.e = in + n; s.b = 0; s.n = 0; s.o = s.o0 = out; s.oe = out + max; s.bad = 0;
	do {
		last = bits(&s, 1); t = bits(&s, 2);
		if (t == 0) {
			s.b = 0; s.n = 0; if (s.p + 4 > s.e) return 0;
			i = s.p[0] | s.p[1] << 8; s.p += 4; if (s.p + i > s.e || s.o + i > s.oe) return 0;
			memcpy(s.o, s.p, i); s.o += i; s.p += i; continue;
		}
		if (t == 3) return 0;
		if (t == 1) { for (i = 0; i < 144; i++) len[i] = 8; for (; i < 256; i++) len[i] = 9; for (; i < 280; i++) len[i] = 7; for (; i < 288; i++) len[i] = 8; huf(&L, len, 288); for (i = 0; i < 30; i++) len[i] = 5; huf(&D, len, 30); }
		else {
			nl = bits(&s, 5) + 257; nd = bits(&s, 5) + 1; nc = bits(&s, 4) + 4; if (nl > 286 || nd > 30) return 0;
			for (i = 0; i < nc; i++) len[ord[i]] = (BYTE)bits(&s, 3);
			for (; i < 19; i++) len[ord[i]] = 0;
			huf(&L, len, 19);
			for (i = 0; i < nl + nd && !s.bad; ) {
				c = sym(&s, &L);
				if (c < 16) len[i++] = (BYTE)c;
				else { int r, v = 0; if (c == 16) { if (!i) return 0; v = len[i - 1]; r = 3 + bits(&s, 2); } else r = c == 17 ? 3 + bits(&s, 3) : 11 + bits(&s, 7); if (i + r > nl + nd) return 0; while (r--) len[i++] = (BYTE)v; }
			}
			huf(&D, len + nl, nd); huf(&L, len, nl);
		}
		while (!s.bad) {
			c = sym(&s, &L); if (c == 256) break;
			if (c < 256) { if (s.o >= s.oe) return 0; *s.o++ = (BYTE)c; }
			else {
				DWORD d; c -= 257; if (c > 28) return 0; i = lb[c] + bits(&s, lx[c]); c = sym(&s, &D); if (c > 29) return 0;
				d = db[c] + bits(&s, c < 4 ? 0 : (c >> 1) - 1);
				if (d > (DWORD)(s.o - s.o0) || s.o + i > s.oe) return 0;
				while (i--) { *s.o = s.o[-(int)d]; s.o++; }
			}
		}
	} while (!last && !s.bad);
	return s.bad ? 0 : (DWORD)(s.o - s.o0);
}
static DWORD le4(const BYTE *p) { return p[0] | p[1] << 8 | (DWORD)p[2] << 16 | (DWORD)p[3] << 24; }
/* DIR = the folder MSAA_13_SDK.EXE was unpacked to (one self-extracting ZIP); writes msaardk.exe to DST */
static int msaakit(const char *dir, const char *dst)
{
	enum { AT = 0x11AF87, PACKED = 1471942, SIZE = 1514640 };
	char p[MAX_PATH]; WIN32_FIND_DATAA f; HANDLE h; BYTE *z = NULL, *cab = NULL, *out = NULL; DWORD n = 0, i, w, len = 0, got = 0; int ok = 0; SHA s;
	wsprintfA(p, "%s\\MSAA*.EXE", dir); h = FindFirstFileA(p, &f); if (h == INVALID_HANDLE_VALUE) return 0;
	FindClose(h); wsprintfA(p, "%s\\%s", dir, f.cFileName);
	h = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (h == INVALID_HANDLE_VALUE) return 0;
	n = GetFileSize(h, NULL); if (n < 10000000 && (z = VirtualAlloc(NULL, n + 16, MEM_COMMIT, PAGE_READWRITE))) if (!ReadFile(h, z, n, &w, NULL) || w != n) n = 0;
	CloseHandle(h);
	/* the entry of data2.cab in the central directory; offsets count from the start of the ZIP */
	for (i = n > 100 ? n - 22 : 0; z && i; i--) if (le4(z + i) == 0x06054b50) break;
	if (z && i) {
		DWORD cd = i - le4(z + i + 12), base = cd - le4(z + i + 16), q = cd;
		while (q + 46 < i && le4(z + q) == 0x02014b50) {
			DWORD nl = z[q + 28] | z[q + 29] << 8;
			if (nl == 9 && starts((char *)z + q + 46, "data2.cab") && z[q + 10] == 8) {
				DWORD lo = base + le4(z + q + 42), cs = le4(z + q + 20); len = le4(z + q + 24);
				lo += 30 + (z[lo + 26] | z[lo + 27] << 8) + (z[lo + 28] | z[lo + 29] << 8);
				if (lo + cs <= n && len < 10000000 && (cab = VirtualAlloc(NULL, len + 16, MEM_COMMIT, PAGE_READWRITE))) if (inflate(z + lo, cs, cab, len) != len) len = 0;
				break;
			}
			q += 46 + nl + (z[q + 30] | z[q + 31] << 8) + (z[q + 32] | z[q + 33] << 8);
		}
	}
	if (cab && len >= AT + PACKED && (out = VirtualAlloc(NULL, SIZE + 16, MEM_COMMIT, PAGE_READWRITE))) {
		for (i = AT; i + 2 < AT + PACKED; ) { DWORD k = cab[i] | cab[i + 1] << 8, r = inflate(cab + i + 2, k, out + got, SIZE - got); if (!r) break; got += r; i += 2 + k; }
		sha_init(&s); sha_add(&s, out, got);
		if (got == SIZE && sha_is(&s, "2f1fe44436eecedbbe8008f4c1cc920c23413bb0")) {
			h = CreateFileA(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
			if (h != INVALID_HANDLE_VALUE) { ok = WriteFile(h, out, SIZE, &w, NULL) && w == SIZE; CloseHandle(h); }
		}
	}
	if (z) VirtualFree(z, 0, MEM_RELEASE);
	if (cab) VirtualFree(cab, 0, MEM_RELEASE);
	if (out) VirtualFree(out, 0, MEM_RELEASE);
	return ok;
}

/* ---- install ---- */
typedef struct { int buttons; HWND ok; } BOX;
static BOOL CALLBACK boxkid(HWND w, LPARAM l)
{
	char c[32]; BOX *b = (BOX *)l; GetClassNameA(w, c, sizeof(c));
	if (!lstrcmpiA(c, "Button") && IsWindowVisible(w)) { b->buttons++; b->ok = w; }
	return TRUE;
}
static BOOL CALLBACK boxes(HWND w, LPARAM l)
{
	char c[32], t[64]; BOX b; DWORD pid; (void)l;
	GetWindowThreadProcessId(w, &pid); if (pid == GetCurrentProcessId() || !IsWindowVisible(w)) return TRUE;
	GetClassNameA(w, c, sizeof(c)); if (lstrcmpA(c, "#32770")) return TRUE;
	b.buttons = 0; b.ok = NULL; EnumChildWindows(w, boxkid, (LPARAM)&b);
	if (b.buttons == 1) { GetWindowTextA(b.ok, t, sizeof(t)); if (!lstrcmpiA(t, "OK") || !lstrcmpiA(t, "&OK")) PostMessageA(w, WM_COMMAND, GetDlgCtrlID(b.ok), (LPARAM)b.ok); }
	return TRUE;
}
static int run(int item, const char *cmd)
{
	char c[700], t[760]; STARTUPINFOA si; PROCESS_INFORMATION pi; DWORD code = 0;
	expand(c, cmd, item);
	memset(&si, 0, sizeof(si)); si.cb = sizeof(si);
	if (starts(c, "copy ")) {                /* "copy FROM|TO" */
		char *b = c + 5; while (*b && *b != '|') b++;
		*b++ = 0;
		if (CopyFileA(c + 5, b, FALSE)) return 1;
		wsprintfA(t, "cannot copy %s to %s: %lu", c + 5, b, GetLastError()); logline(t); return 0;
	}
	if (starts(c, "writable ")) {            /* "writable FILE": take the write protection off */
		DWORD at = GetFileAttributesA(c + 9);
		if (at != 0xFFFFFFFF && (at & FILE_ATTRIBUTE_READONLY)) { SetFileAttributesA(c + 9, at & ~FILE_ATTRIBUTE_READONLY); wsprintfA(t, "%s was write-protected", c + 9); logline(t); }
		return 1;
	}
	if (starts(c, "msaakit ")) {             /* "msaakit DIR|TO" */
		char *b = c + 8; while (*b && *b != '|') b++;
		*b++ = 0;
		if (msaakit(c + 8, b)) return 1;
		wsprintfA(t, "cannot take %s out of %s", b, c + 8); logline(t); return 0;
	}
	if (!CreateProcessA(NULL, c, NULL, NULL, FALSE, 0, NULL, g_dir, &si, &pi)) { wsprintfA(t, "cannot start %s: %lu", c, GetLastError()); logline(t); return 0; }
	while (WaitForSingleObject(pi.hProcess, 700) == WAIT_TIMEOUT) if (items[item].autook) EnumWindows(boxes, 0);
	GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
	wsprintfA(t, "%s: exit code %08lX", c, code); logline(t);
	return 1;
}
/* other setups that go on after the restart have to be finished first */
static int others(void)
{
	static const char *const names[] = { "RUNONCE.EXE", "IE5WZD.EXE", "IESETUP.EXE", "MSIEXEC.EXE", "DASETUP.EXE", "DXSETUP.EXE", "GRPCONV.EXE", "WEXTRACT.EXE", "IE4UINIT.EXE" };
	HANDLE (WINAPI *snap)(DWORD, DWORD); BOOL (WINAPI *first)(HANDLE, PROCESSENTRY32 *), (WINAPI *next)(HANDLE, PROCESSENTRY32 *);
	HMODULE k = GetModuleHandleA("KERNEL32.DLL"); PROCESSENTRY32 e; HANDLE h; int r = 0, i; BOOL ok;
	snap = (void *)GetProcAddress(k, "CreateToolhelp32Snapshot"); first = (void *)GetProcAddress(k, "Process32First"); next = (void *)GetProcAddress(k, "Process32Next");
	if (!snap || !first || !next || (h = snap(TH32CS_SNAPPROCESS, 0)) == INVALID_HANDLE_VALUE) return 0;
	e.dwSize = sizeof(e);
	for (ok = first(h, &e); ok; ok = next(h, &e)) {
		char *b = e.szExeFile, *c; for (c = b; *c; c++) if (*c == '\\') b = c + 1;
		for (i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++) if (!lstrcmpiA(b, names[i])) r = 1;
	}
	CloseHandle(h); return r;
}
static void inifile(int i)
{
	char p[MAX_PATH], n[64]; const char *s = items[i].ini; int k = 0; HANDLE h; DWORD w;
	while (*s != '|') n[k++] = *s++;
	n[k] = 0; s++;
	wsprintfA(p, "%s\\%s\\%s", g_dir, items[i].id, n);
	h = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (h != INVALID_HANDLE_VALUE) { WriteFile(h, s, lstrlenA(s), &w, NULL); CloseHandle(h); }
}
static DWORD WINAPI work(void *arg)
{
	char p[MAX_PATH], t[600]; int i, j, bad = 0; WSADATA wd; (void)arg;
	if (g_resume) {
		line("Waiting until Windows has finished the previous update..."); nap(10);
		for (i = 0; i < 200 && !g_stop && others(); i++) nap(3);
		nap(3);
		for (i = 0; i < NITEMS; i++) if (g_todo[i] == '2' && !installed(i)) { stat(i, "not installed"); wsprintfA(t, "%s: still not there after the restart", items[i].name); logline(t); g_todo[i] = '3'; }
		save();
	} else {
		CreateDirectoryA(g_dir, NULL); GetModuleFileNameA(NULL, t, MAX_PATH); wsprintfA(p, "%s\\K95UPD.EXE", g_dir);
		if (lstrcmpiA(t, p)) CopyFileA(t, p, FALSE);
		SetFileAttributesA(p, FILE_ATTRIBUTE_NORMAL);
		g_total = g_have = 0; for (i = 0; i < NITEMS; i++) if (g_todo[i] == '1') for (j = 0; j < items[i].nfiles; j++) g_total += items[i].files[j].size;
		WSAStartup(0x0101, &wd);
		for (i = 0; i < NITEMS && !g_stop; i++) if (g_todo[i] == '1') {
			stat(i, "downloading"); wsprintfA(p, "%s\\%s", g_dir, items[i].id); CreateDirectoryA(p, NULL);
			for (j = 0; j < items[i].nfiles; j++) { if (!fetch(i, &items[i].files[j])) break; g_have += items[i].files[j].size; bar(MulDiv(g_have, 100, g_total)); }
			if (j < items[i].nfiles) {
				if (g_stop) break;
				bad++; g_todo[i] = '3'; stat(i, "download failed"); for (; j < items[i].nfiles; j++) g_have += items[i].files[j].size;
				if (!i) break;          /* everything else needs DCOM95 */
				if (bad == 3) break;    /* the connection or the archive, not the file */
				continue;
			}
			if (items[i].ini) inifile(i);
			stat(i, "downloaded");
		}
		WSACleanup();
		if (g_stop) { PostMessageA(g_wnd, WM_WORK, 3, 0); return 0; }
		if (bad) {
			if (g_todo[0] == '3' || bad == 3) { PostMessageA(g_wnd, WM_WORK, 1, 0); return 0; }
			lstrcpyA(t, "These updates could not be downloaded:\n\n");
			for (i = 0; i < NITEMS; i++) if (g_todo[i] == '3') { lstrcatA(t, "    "); lstrcatA(t, items[i].name); lstrcatA(t, "\n"); }
			lstrcatA(t, "\nInstall the others now?");
			if (MessageBoxA(g_wnd, t, "Windows 95 updates", MB_ICONQUESTION | MB_YESNO) != IDYES) { PostMessageA(g_wnd, WM_WORK, 3, 0); return 0; }
			bad = 0;
		}
		logline("everything downloaded");
	}
	bar(100);
	for (i = 0; i < NITEMS && !g_stop; i++) {
		if (g_todo[i] != '1') continue;
		if (installed(i)) { g_todo[i] = '2'; stat(i, "installed"); save(); continue; }
		wsprintfA(t, "Installing: %s. Please wait, this can take several minutes.", items[i].name); line(t); stat(i, "installing..."); logline(items[i].name);
		g_todo[i] = '2'; save(); if (items[i].restart) autostart(1);    /* some setups restart Windows themselves */
		for (j = 0; j < 4 && items[i].cmd[j]; j++) if (!run(i, items[i].cmd[j])) { g_todo[i] = '3'; break; }
		if (g_todo[i] == '3') { stat(i, "failed"); save(); if (!i) { bad = 1; break; } continue; }
		if (items[i].restart) { stat(i, "installed, restart"); PostMessageA(g_wnd, WM_WORK, 2, 0); return 0; }
		if (!installed(i)) { g_todo[i] = '3'; stat(i, "not installed"); wsprintfA(t, "%s: not there afterwards", items[i].name); logline(t); } else stat(i, "installed");
		save();
	}
	PostMessageA(g_wnd, WM_WORK, 0, 0);
	return 0;
}

/* ---- window ---- */
static LRESULT CALLBACK barproc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
	if (m == WM_PAINT) {
		PAINTSTRUCT ps; RECT r, a; HDC dc = BeginPaint(w, &ps); GetClientRect(w, &r); a = r;
		a.right = g_pct > 0 ? MulDiv(r.right, g_pct, 100) : 0; FillRect(dc, &a, (HBRUSH)(COLOR_HIGHLIGHT + 1));
		a.left = a.right; a.right = r.right; FillRect(dc, &a, (HBRUSH)(COLOR_WINDOW + 1)); EndPaint(w, &ps); return 0;
	}
	return DefWindowProcA(w, m, wp, lp);
}
static HWND kid(const char *cls, const char *text, DWORD st, DWORD ex, int x, int y, int cx, int cy, int id)
{
	HWND h = CreateWindowExA(ex, cls, text, WS_CHILD | WS_VISIBLE | st, x, y, cx, cy, g_wnd, (HMENU)id, g_inst, NULL);
	SendMessageA(h, WM_SETFONT, (WPARAM)GetStockObject(ANSI_VAR_FONT), 0); return h;
}
static void enable(int on)
{
	int i, any = 0;
	for (i = 0; i < NITEMS; i++) { EnableWindow(g_chk[i], on && !installed(i) && offered(i)); if (IsWindowEnabled(g_chk[i]) && SendMessageA(g_chk[i], BM_GETCHECK, 0, 0)) any = 1; }
	EnableWindow(g_accept, on); EnableWindow(g_start, on && any && SendMessageA(g_accept, BM_GETCHECK, 0, 0));
}
static void refresh(void)
{
	int i, miss = 0; char t[160];
	for (i = 0; i < NITEMS; i++) { int in = installed(i), of = in || offered(i); stat(i, in ? "installed" : of ? "missing" : items[i].files[0].url[0] ? "not possible now" : "missing, no download"); SendMessageA(g_chk[i], BM_SETCHECK, !in && of && !items[i].optional, 0); miss += !in && of; }
	if (miss) wsprintfA(t, "%d updates can be installed. Untick what you do not want, then click Install.", miss); else lstrcpyA(t, "There is nothing to install.");
	line(t);
}
static void begin(void)
{
	DWORD id; int i;
	if (!g_resume) for (i = 0; i < NITEMS; i++) g_todo[i] = IsWindowEnabled(g_chk[i]) && SendMessageA(g_chk[i], BM_GETCHECK, 0, 0) ? '1' : '0';
	g_stop = 0; g_busy = 1; enable(0); CloseHandle(CreateThread(NULL, 0, work, NULL, 0, &id));
}
static void finish(void)
{
	int i, bad = 0; char t[1400];
	autostart(0); logline("finished");
	for (i = 0; i < NITEMS; i++) if (g_todo[i] == '3') bad++;
	if (bad) {
		lstrcpyA(t, "These updates could not be installed:\n\n");
		for (i = 0; i < NITEMS; i++) if (g_todo[i] == '3') { lstrcatA(t, "    "); lstrcatA(t, items[i].name); lstrcatA(t, "\n"); }
		lstrcatA(t, "\nThe file K95UPD.TXT in the Windows folder has the details. You can start this program again to try once more.");
	} else lstrcpyA(t, "All chosen updates are installed.");
	wipe(g_dir); g_busy = 0; g_resume = 0; refresh(); enable(1);
	MessageBoxA(g_wnd, t, "Windows 95 updates", bad ? MB_ICONEXCLAMATION : MB_ICONINFORMATION);
}
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
	char t[700];
	switch (m) {
	case WM_COMMAND:
		if (LOWORD(wp) == ID_START && HIWORD(wp) == BN_CLICKED) begin();
		else if (LOWORD(wp) == IDCANCEL) SendMessageA(w, WM_CLOSE, 0, 0);
		else if (!g_busy && HIWORD(wp) == BN_CLICKED) enable(1);
		return 0;
	case WM_TIMER:
		if (--g_count > 0) { wsprintfA(t, "Windows restarts in %d seconds. This program then goes on by itself.", g_count); line(t); return 0; }
		KillTimer(w, 1); line("Restarting Windows..."); g_busy = 0;
		{ HANDLE tk; (void)tk; ExitWindowsEx(EWX_REBOOT, 0); }
		return 0;
	case WM_WORK:
		if (wp == 2) { g_count = 16; SetTimer(w, 1, 1000, NULL); }
		else if (wp == 0) finish();
		else {
			g_busy = 0; enable(1); bar(0);
			if (wp == 1) {
				wsprintfA(t, "A download failed:\n%s\n\nNothing was installed. Files that are already complete are kept, so you can click Install again later.", g_err);
				line("Nothing was installed."); MessageBoxA(w, t, "Windows 95 updates", MB_ICONEXCLAMATION);
			} else { line("Stopped. Nothing was installed."); }
		}
		return 0;
	case WM_CLOSE:
		if (g_busy) {
			if (g_todo[0] && !g_resume && g_pct < 100) { g_stop = 1; line("Stopping..."); }     /* still downloading */
			else MessageBoxA(w, "An update is being installed. Please wait until it is finished.", "Windows 95 updates", MB_ICONINFORMATION);
			return 0;
		}
		DestroyWindow(w); return 0;
	case WM_DESTROY: PostQuitMessage(0); return 0;
	}
	return DefWindowProcA(w, m, wp, lp);
}
void __stdcall entry(void)
{
	WNDCLASSA c; MSG m; RECT r; int i, y = 28, x, h; char *cl = GetCommandLineA(), *p; OSVERSIONINFOA v; HANDLE mx;
	g_inst = GetModuleHandleA(NULL); mx = CreateMutexA(NULL, FALSE, "K95Updates");
	if (mx && GetLastError() == ERROR_ALREADY_EXISTS) ExitProcess(0);
	v.dwOSVersionInfoSize = sizeof(v); GetVersionExA(&v);
	if (v.dwPlatformId != VER_PLATFORM_WIN32_WINDOWS || v.dwMajorVersion != 4 || v.dwMinorVersion != 0 || LOWORD(v.dwBuildNumber) < 1111) {
		MessageBoxA(NULL, "These updates are for Windows 95 OSR 2 (Windows 95 B or C) only.", "Windows 95 updates", MB_ICONSTOP); ExitProcess(1); }
	GetSystemDirectoryA(g_sys, MAX_PATH); GetWindowsDirectoryA(g_win, MAX_PATH); wsprintfA(g_dir, "%s\\K95UPD", g_win);
	GetModuleFileNameA(NULL, g_exedir, MAX_PATH); for (p = g_exedir + lstrlenA(g_exedir); p > g_exedir && *p != '\\'; p--) ; *p = 0;
	for (i = 0; i < NITEMS; i++) g_todo[i] = '0';
	g_resume = find(cl, "/resume") != NULL;
	if (g_resume && !load()) { autostart(0); ExitProcess(0); }
	memset(&c, 0, sizeof(c)); c.lpfnWndProc = proc; c.hInstance = g_inst; c.hIcon = LoadIconA(NULL, IDI_APPLICATION); c.hCursor = LoadCursorA(NULL, IDC_ARROW);
	c.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); c.lpszClassName = "K95Upd"; RegisterClassA(&c);
	c.lpfnWndProc = barproc; c.lpszClassName = "K95UpdBar"; RegisterClassA(&c);
	h = y + NITEMS * ROWH + 116; r.left = r.top = 0; r.right = 560; r.bottom = h; AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
	x = (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2; i = (GetSystemMetrics(SM_CYSCREEN) - 28 - (r.bottom - r.top)) / 2;
	g_wnd = CreateWindowExA(WS_EX_CONTROLPARENT, "K95Upd", "Windows 95 updates for KernelEx 95", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, x, i < 0 ? 0 : i, r.right - r.left, r.bottom - r.top, NULL, NULL, g_inst, NULL);
	kid("STATIC", "Microsoft's own updates, downloaded from the Internet Archive and checked before they are used:", 0, 0, 12, 8, 536, 16, -1);
	for (i = 0; i < NITEMS; i++, y += ROWH) {
		g_chk[i] = kid("BUTTON", items[i].name, BS_AUTOCHECKBOX | WS_TABSTOP, 0, 12, y, 400, ROWH - 1, ID_ITEM + i);
		g_stat[i] = kid("STATIC", "", 0, 0, 424, y + 2, 130, ROWH - 3, -1);
	}
	y += 6; g_accept = kid("BUTTON", "I &accept Microsoft's licence terms for these updates (their setups run without showing them)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 12, y, 536, 17, ID_ACCEPT);
	y += 20; g_line = kid("STATIC", "", SS_NOPREFIX, 0, 12, y, 536, 28, -1); y += 29;
	g_bar = kid("K95UpdBar", "", 0, WS_EX_CLIENTEDGE, 12, y, 536, 16, -1); y += 24;
	g_start = kid("BUTTON", "&Install", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 380, y, 80, 24, ID_START); kid("BUTTON", "Close", WS_TABSTOP, 0, 468, y, 80, 24, IDCANCEL);
	refresh();
	if (g_resume) { for (i = 0; i < NITEMS; i++) { SendMessageA(g_chk[i], BM_SETCHECK, g_todo[i] == '1', 0); if (g_todo[i] == '3') stat(i, "failed"); if (g_todo[i] == '1') stat(i, "waiting"); } SendMessageA(g_accept, BM_SETCHECK, 1, 0); logline("going on after the restart"); begin(); } else enable(1);
	ShowWindow(g_wnd, SW_SHOWNORMAL); UpdateWindow(g_wnd);
	if (IsWindowEnabled(g_accept)) SetFocus(g_accept);      /* without a focus the keyboard does nothing until Tab */
	while (GetMessageA(&m, NULL, 0, 0)) if (!IsDialogMessageA(g_wnd, &m)) { TranslateMessage(&m); DispatchMessageA(&m); }
	ExitProcess(0);
}
