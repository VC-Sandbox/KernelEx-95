/*
 *  KernelEx
 *  Copyright (C) 2026, the KernelEx-95 authors
 *
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 *
 *  KernelEx is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

/*
 * Unicode INI files for the profile functions
 *
 * NT reads and writes an INI file that starts with a UTF-16LE byte order mark in UTF-16. Windows 95 and 98 (reached
 * through unicows.dll) see no sections in it and append ANSI text to it. Outlook 2003 brings its MAPISVC.INF in
 * UTF-16: it found no service for personal folders, made no data file and did not start.
 *
 * Such a file is handled here with NT's rules: sections and keys compared without case, blanks around values and one
 * pair of quotes removed, no section -> list of sections, no key -> list of keys; no value on writing -> key deleted, no
 * key -> section deleted. Every other file goes to unicows.dll (W) or the system (A) as before.
 * NT's A functions read such a file too, and Outlook uses both. Taken over from KernelEx-NG, the A functions are new.
 */

#include <windows.h>
#include <string.h>
#include "common.h"
#include "unifwd.h"
#include "_kernel32_apilist.h"

static CRITICAL_SECTION g_cs;
static volatile LONG g_cs_init;

static void lock(void)
{
    /* two first calls at the same time: one initializes, the other waits for it */
    if (g_cs_init != 2) {
        if (!InterlockedCompareExchange((LONG*)&g_cs_init, 1, 0)) { InitializeCriticalSection(&g_cs); InterlockedExchange((LONG*)&g_cs_init, 2); }
        else while (g_cs_init != 2) Sleep(1);
    }
    EnterCriticalSection(&g_cs);
}
static void unlock(void) { LeaveCriticalSection(&g_cs); }

/* profile file name -> full ANSI path (a name without a path lives in the Windows folder, as the profile API does) */
static BOOL ini_path(LPCWSTR file, char *out)
{
    char a[MAX_PATH]; const WCHAR *p; BOOL has_dir = FALSE;
    if (!file || IsBadStringPtrW(file, MAX_PATH)) return FALSE;
    for (p = file; *p; p++) if (*p == L'\\' || *p == L'/' || *p == L':') has_dir = TRUE;
    if (!WideCharToMultiByte(CP_ACP, 0, file, -1, a, MAX_PATH, NULL, NULL)) return FALSE;
    if (has_dir) { lstrcpynA(out, a, MAX_PATH); return TRUE; }
    if (!GetWindowsDirectoryA(out, MAX_PATH - 16) || lstrlenA(out) + lstrlenA(a) + 2 > MAX_PATH) return FALSE;
    if (out[lstrlenA(out) - 1] != '\\') lstrcatA(out, "\\");
    lstrcatA(out, a);
    return TRUE;
}
/* whole file as UTF-16 without the mark; NULL if it is not a UTF-16LE file with FF FE */
static WCHAR *load(const char *path, DWORD *chars)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0; BYTE *b; WCHAR *w = NULL;
    if (f == INVALID_HANDLE_VALUE) return NULL;
    size = GetFileSize(f, NULL);
    if (size < 2 || size == 0xFFFFFFFF || size > 16 * 1024 * 1024) { CloseHandle(f); return NULL; }
    b = (BYTE *)HeapAlloc(GetProcessHeap(), 0, size + 4);
    if (b && ReadFile(f, b, size, &got, NULL) && got == size && b[0] == 0xFF && b[1] == 0xFE) {
        w = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, size + 2);
        if (w) { memcpy(w, b + 2, size - 2); *chars = (size - 2) / 2; w[*chars] = 0; }
    }
    if (b) HeapFree(GetProcessHeap(), 0, b);
    CloseHandle(f);
    return w;
}
/* One parsed file kept (under lock) while its size and last write time stay the same. The .NET 3.5 setup
 * reads its 76 KB setup.sdb with thousands of GetPrivateProfileStringW calls; loading it again for every call kept the
 * setup on "loading installation components" for minutes. Writes through these functions drop the copy. */
static struct { char path[MAX_PATH]; FILETIME wt; DWORD size, chars; WCHAR *text; } g_cache;
static void cache_drop(void) { if (g_cache.text) HeapFree(GetProcessHeap(), 0, g_cache.text); g_cache.text = NULL; g_cache.path[0] = 0; }
static WCHAR *cached(const char *path, DWORD *chars)      /* call under lock(); do not free the result */
{
    WIN32_FILE_ATTRIBUTE_DATA fa; WCHAR *t;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fa)) { cache_drop(); return NULL; }
    if (g_cache.text && !lstrcmpiA(g_cache.path, path) && g_cache.size == fa.nFileSizeLow &&
        !CompareFileTime(&g_cache.wt, &fa.ftLastWriteTime)) { *chars = g_cache.chars; return g_cache.text; }
    cache_drop();
    if (!(t = load(path, chars))) return NULL;
    lstrcpynA(g_cache.path, path, MAX_PATH); g_cache.wt = fa.ftLastWriteTime; g_cache.size = fa.nFileSizeLow;
    g_cache.chars = *chars; g_cache.text = t;
    return t;
}
static BOOL is_uini(LPCWSTR file, char *path)
{
    BYTE m[2]; DWORD got = 0; HANDLE f;
    if (!ini_path(file, path)) return FALSE;
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    ReadFile(f, m, 2, &got, NULL); CloseHandle(f);
    return got == 2 && m[0] == 0xFF && m[1] == 0xFE;
}

static WCHAR up(WCHAR c) { return (c >= L'a' && c <= L'z') ? (WCHAR)(c - 32) : c; }
static BOOL same(const WCHAR *a, int na, const WCHAR *b)          /* a[0..na) vs b, no case */
{
    int i;
    for (i = 0; i < na; i++) if (!b[i] || up(a[i]) != up(b[i])) return FALSE;
    return b[na] == 0;
}
static BOOL blank(WCHAR c) { return c == L' ' || c == L'\t'; }

static int wlen(const WCHAR* s) { int n = 0; while (s[n]) n++; return n; }

/* one parsed line */
typedef struct { const WCHAR *s; int n;                    /* the whole line (no CR/LF) */
                 int kind;                                 /* 0 other, 1 section, 2 key */
                 const WCHAR *name; int nn; const WCHAR *val; int nv; } LINE;
static const WCHAR *next_line(const WCHAR *p, const WCHAR *end, LINE *l)
{
    const WCHAR *e = p, *a, *b;
    while (e < end && *e != L'\r' && *e != L'\n') e++;
    l->s = p; l->n = (int)(e - p); l->kind = 0; l->name = l->val = NULL; l->nn = l->nv = 0;
    a = p; while (a < e && blank(*a)) a++;
    if (a < e && *a == L'[') {
        b = a + 1; while (b < e && *b != L']') b++;
        if (b < e) { l->kind = 1; l->name = a + 1; l->nn = (int)(b - a - 1); }
    } else if (a < e && *a != L';') {
        const WCHAR *eq = a; while (eq < e && *eq != L'=') eq++;
        if (eq < e) {
            const WCHAR *ke = eq; while (ke > a && blank(ke[-1])) ke--;
            l->kind = 2; l->name = a; l->nn = (int)(ke - a);
            a = eq + 1; while (a < e && blank(*a)) a++;
            b = e; while (b > a && blank(b[-1])) b--;
            if (b - a >= 2 && ((*a == L'"' && b[-1] == L'"') || (*a == L'\'' && b[-1] == L'\''))) { a++; b--; }
            l->val = a; l->nv = (int)(b - a);
        }
    }
    if (e < end && *e == L'\r') e++;
    if (e < end && *e == L'\n') e++;
    return e;
}

/* copy a list of names (double-zero terminated) with NT's truncation rule */
static DWORD put_list(LPWSTR buf, DWORD size, const WCHAR *const *names, const int *lens, int count)
{
    DWORD pos = 0; int i, k;
    if (size < 2) { if (size) buf[0] = 0; return 0; }
    for (i = 0; i < count; i++) {
        for (k = 0; k < lens[i]; k++) {
            if (pos >= size - 2) { buf[size - 2] = 0; buf[size - 1] = 0; return size - 2; }
            buf[pos++] = names[i][k];
        }
        if (pos >= size - 2) { buf[size - 2] = 0; buf[size - 1] = 0; return size - 2; }
        buf[pos++] = 0;
    }
    buf[pos] = 0;
    if (!count) { buf[0] = buf[1] = 0; return 0; }
    return pos;
}

static DWORD uini_get(const WCHAR *txt, DWORD n, LPCWSTR app, LPCWSTR key, LPCWSTR def, LPWSTR buf, DWORD size)
{
    const WCHAR *p = txt, *end = txt + n; LINE l; BOOL in = FALSE; DWORD r, i;
    static const WCHAR *names[1024]; static int lens[1024]; int cnt = 0;   /* used under lock */
    while (p < end) {
        p = next_line(p, end, &l);
        if (l.kind == 1) { in = app && same(l.name, l.nn, app);
                           if (!app && cnt < 1024) { names[cnt] = l.name; lens[cnt] = l.nn; cnt++; } continue; }
        if (!app || !in || l.kind != 2) continue;
        if (!key) { if (cnt < 1024) { names[cnt] = l.name; lens[cnt] = l.nn; cnt++; } continue; }
        if (same(l.name, l.nn, key)) {
            r = (DWORD)l.nv < size - 1 ? (DWORD)l.nv : size - 1;
            for (i = 0; i < r; i++) buf[i] = l.val[i];
            buf[r] = 0;
            return r;
        }
    }
    if (!app || !key) return put_list(buf, size, names, lens, cnt);
    r = 0;
    if (def && !IsBadStringPtrW(def, 32767)) { r = (DWORD)wlen(def); while (r && def[r - 1] == L' ') r--; }
    if (r > size - 1) r = size - 1;
    for (i = 0; i < r; i++) buf[i] = def[i];
    buf[r] = 0;
    return r;
}

/* rewrite the file with one key set / deleted, or one section deleted */
static BOOL uini_put(const char *path, const WCHAR *txt, DWORD n, LPCWSTR app, LPCWSTR key, LPCWSTR val)
{
    const WCHAR *p = txt, *end = txt + n; LINE l; BOOL in = FALSE, seen_sec = FALSE, done = FALSE;
    DWORD cap = n + (key ? wlen(key) : 0) + (val ? wlen(val) : 0) + wlen(app) + 64, pos = 0, w;
    WCHAR *o = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (cap + 2) * sizeof(WCHAR)); HANDLE f; BOOL ok;
#define PUT(s, k) do { int _i; for (_i = 0; _i < (int)(k); _i++) o[pos++] = (s)[_i]; } while (0)
#define PUTZ(s) PUT(s, wlen(s))
    if (!o) return FALSE;
    o[pos++] = 0xFEFF;
    while (p < end) {
        const WCHAR *ls = p;
        p = next_line(p, end, &l);
        if (l.kind == 1) {
            if (in && !done && key && val) { PUTZ(key); o[pos++] = L'='; PUTZ(val); PUT(L"\r\n", 2); done = TRUE; }  /* add at section end */
            in = same(l.name, l.nn, app); if (in) seen_sec = TRUE;
        }
        if (in && !key) continue;                                       /* deleting the whole section */
        if (in && l.kind == 2 && same(l.name, l.nn, key)) {
            if (!done && val) { PUTZ(key); o[pos++] = L'='; PUTZ(val); PUT(L"\r\n", 2); }
            done = TRUE; continue;
        }
        PUT(ls, p - ls);
        if (p >= end && (p == ls || (p[-1] != L'\n'))) PUT(L"\r\n", 2);   /* last line without a line end */
    }
    if (key && val && !done) {
        if (!seen_sec) { o[pos++] = L'['; PUTZ(app); o[pos++] = L']'; PUT(L"\r\n", 2); }
        PUTZ(key); o[pos++] = L'='; PUTZ(val); PUT(L"\r\n", 2);
    }
#undef PUT
#undef PUTZ
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { HeapFree(GetProcessHeap(), 0, o); return FALSE; }
    ok = WriteFile(f, o, pos * sizeof(WCHAR), &w, NULL) && w == pos * sizeof(WCHAR);
    CloseHandle(f);
    HeapFree(GetProcessHeap(), 0, o);
    return ok;
}


/* ---------------------------------------------------------------- the API */
#define NOT_OURS ((DWORD)-2)

static DWORD uini_string(LPCWSTR app, LPCWSTR key, LPCWSTR def, LPWSTR buf, DWORD size, LPCWSTR file)
{
    char path[MAX_PATH]; WCHAR *t; DWORD n, r;
    if (!buf || !size || !file || !is_uini(file, path)) return NOT_OURS;
    lock();
    t = cached(path, &n);
    r = t ? uini_get(t, n, app, key, def, buf, size) : NOT_OURS;
    unlock();
    if (r != NOT_OURS) SetLastError(ERROR_SUCCESS);
    return r;
}

/* MAKE_EXPORT GetPrivateProfileStringW_new=GetPrivateProfileStringW */
DWORD WINAPI GetPrivateProfileStringW_new(LPCWSTR app, LPCWSTR key, LPCWSTR def, LPWSTR buf, DWORD size, LPCWSTR file)
{
    DWORD r = uini_string(app, key, def, buf, size, file);
    if (r != NOT_OURS) return r;
    return ((DWORD (WINAPI*)(LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, DWORD, LPCWSTR)) GetPrivateProfileStringW_fwd)(app, key, def, buf, size, file);
}

/* MAKE_EXPORT GetPrivateProfileSectionNamesW_new=GetPrivateProfileSectionNamesW */
DWORD WINAPI GetPrivateProfileSectionNamesW_new(LPWSTR buf, DWORD size, LPCWSTR file)
{
    DWORD r = uini_string(NULL, NULL, NULL, buf, size, file);
    if (r != NOT_OURS) return r;
    return ((DWORD (WINAPI*)(LPWSTR, DWORD, LPCWSTR)) GetPrivateProfileSectionNamesW_fwd)(buf, size, file);
}

/* every line of the section as stored, one per string: blanks around the line and around the '=' removed, quotes
 * kept, comments and empty lines left out; a buffer that is too small is cut and size - 2 returned */
/* MAKE_EXPORT GetPrivateProfileSectionW_new=GetPrivateProfileSectionW */
DWORD WINAPI GetPrivateProfileSectionW_new(LPCWSTR app, LPWSTR buf, DWORD size, LPCWSTR file)
{
    char path[MAX_PATH]; WCHAR *t; DWORD n, pos = 0;
    if (app && buf && size > 1 && file && is_uini(file, path)) {
        lock();
        t = cached(path, &n);
        if (t) {
            const WCHAR *p = t, *end = t + n; LINE l; BOOL in = FALSE, cut = FALSE;
            while (p < end && !cut) {
                const WCHAR *a, *b, *eq; int k;
                p = next_line(p, end, &l);
                if (l.kind == 1) { if (in) break; in = same(l.name, l.nn, app); continue; }
                if (!in) continue;
                a = l.s; b = l.s + l.n; while (a < b && blank(*a)) a++; while (b > a && blank(b[-1])) b--;
                if (a == b || *a == L';') continue;
#define OUTC(c) do { if (pos >= size - 2) { cut = TRUE; break; } buf[pos++] = (c); } while (0)
                if (l.kind == 2) {
                    for (k = 0; k < l.nn && !cut; k++) OUTC(l.name[k]);
                    if (!cut) OUTC(L'=');
                    eq = l.name + l.nn; while (eq < b && *eq != L'=') eq++;
                    if (eq < b) eq++;
                    while (eq < b && blank(*eq)) eq++;
                    for (; eq < b && !cut; eq++) OUTC(*eq);
                } else for (; a < b && !cut; a++) OUTC(*a);
                if (!cut) OUTC(0);
#undef OUTC
            }
            if (cut) { if (size >= 2) { buf[size - 2] = 0; buf[size - 1] = 0; } pos = size >= 2 ? size - 2 : 0; }
            else { buf[pos] = 0; if (pos == 0 && size > 1) buf[1] = 0; }
            unlock();
            SetLastError(ERROR_SUCCESS);
            return pos;
        }
        unlock();
    }
    return ((DWORD (WINAPI*)(LPCWSTR, LPWSTR, DWORD, LPCWSTR)) GetPrivateProfileSectionW_fwd)(app, buf, size, file);
}

/* MAKE_EXPORT GetPrivateProfileIntW_new=GetPrivateProfileIntW */
UINT WINAPI GetPrivateProfileIntW_new(LPCWSTR app, LPCWSTR key, INT def, LPCWSTR file)
{
    WCHAR v[64]; const WCHAR *p = v; BOOL neg = FALSE; UINT x = 0;
    static const WCHAR none[1] = { 0 };
    DWORD r = app && key ? uini_string(app, key, none, v, 64, file) : NOT_OURS;
    if (r == NOT_OURS)
        return ((UINT (WINAPI*)(LPCWSTR, LPCWSTR, INT, LPCWSTR)) GetPrivateProfileIntW_fwd)(app, key, def, file);
    if (!v[0]) return (UINT)def;
    if (*p == L'-') { neg = TRUE; p++; } else if (*p == L'+') p++;
    while (*p >= L'0' && *p <= L'9') x = x * 10 + (UINT)(*p++ - L'0');
    return neg ? (UINT)(-(INT)x) : x;
}

/* MAKE_EXPORT WritePrivateProfileStringW_new=WritePrivateProfileStringW */
BOOL WINAPI WritePrivateProfileStringW_new(LPCWSTR app, LPCWSTR key, LPCWSTR val, LPCWSTR file)
{
    char path[MAX_PATH]; WCHAR *t; DWORD n; BOOL ok = FALSE;
    if (!app || !is_uini(file, path))
        return ((BOOL (WINAPI*)(LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR)) WritePrivateProfileStringW_fwd)(app, key, val, file);
    lock();
    cache_drop();
    if ((t = load(path, &n)) != NULL) { ok = uini_put(path, t, n, app, key, val); HeapFree(GetProcessHeap(), 0, t); }
    unlock();
    if (!ok) SetLastError(ERROR_ACCESS_DENIED);
    return ok;
}

/* ---------------------------------------------------------------- the A functions */

/* most calls are for ordinary files, many in a row: such a file is not looked at again for half a second */
static BOOL is_uini_a(LPCSTR file, WCHAR *w)
{
    static char plain[MAX_PATH]; static DWORD when;
    char path[MAX_PATH]; BOOL yes;
    if (!file || IsBadStringPtrA(file, MAX_PATH) || lstrlenA(file) >= MAX_PATH) return FALSE;
    lock();
    yes = GetTickCount() - when >= 500 || lstrcmpiA(plain, file) != 0;
    unlock();
    if (!yes) return FALSE;
    if (!MultiByteToWideChar(CP_ACP, 0, file, -1, w, MAX_PATH)) return FALSE;
    yes = is_uini(w, path);
    if (!yes) {
        lock();
        lstrcpynA(plain, file, MAX_PATH);
        when = GetTickCount();
        unlock();
    }
    return yes;
}

static WCHAR *dup_w(LPCSTR a)          /* NULL stays NULL; HeapFree the result */
{
    WCHAR *w; int n;
    if (!a) return NULL;
    n = lstrlenA(a) + 1;
    w = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, n * sizeof(WCHAR));
    if (w) MultiByteToWideChar(CP_ACP, 0, a, -1, w, n);
    return w;
}
static void free_w(WCHAR *w) { if (w) HeapFree(GetProcessHeap(), 0, w); }

/* n characters without the final zero (list: strings with their zeros, one more ends the list) */
static DWORD put_a(const WCHAR *w, DWORD n, LPSTR buf, DWORD size, BOOL list)
{
    DWORD end = list ? 2 : 1, need = n ? WideCharToMultiByte(CP_ACP, 0, w, n, NULL, 0, NULL, NULL) : 0, r;
    char *t;
    if (size < end) { if (size) buf[0] = 0; return 0; }
    t = need ? (char *)HeapAlloc(GetProcessHeap(), 0, need) : NULL;
    if (t) WideCharToMultiByte(CP_ACP, 0, w, n, t, need, NULL, NULL);
    else need = 0;
    r = need > size - end ? size - end : need;
    if (t) { memcpy(buf, t, r); HeapFree(GetProcessHeap(), 0, t); }
    buf[r] = 0;
    if (list) buf[r + 1] = 0;
    return r;
}

/* MAKE_EXPORT GetPrivateProfileStringA_new=GetPrivateProfileStringA */
DWORD WINAPI GetPrivateProfileStringA_new(LPCSTR app, LPCSTR key, LPCSTR def, LPSTR buf, DWORD size, LPCSTR file)
{
    WCHAR f[MAX_PATH], *a, *k, *d, *o; DWORD r = NOT_OURS;
    if (!buf || !size || !is_uini_a(file, f))
        return GetPrivateProfileStringA(app, key, def, buf, size, file);
    a = dup_w(app); k = dup_w(key); d = dup_w(def);
    o = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (size + 2) * sizeof(WCHAR));
    if (o && (a || !app) && (k || !key)) r = uini_string(a, k, d, o, size, f);
    if (r != NOT_OURS) r = put_a(o, r, buf, size, !app || !key);
    free_w(a); free_w(k); free_w(d); free_w(o);
    if (r == NOT_OURS) return GetPrivateProfileStringA(app, key, def, buf, size, file);
    SetLastError(ERROR_SUCCESS);
    return r;
}

/* MAKE_EXPORT GetPrivateProfileSectionNamesA_new=GetPrivateProfileSectionNamesA */
DWORD WINAPI GetPrivateProfileSectionNamesA_new(LPSTR buf, DWORD size, LPCSTR file)
{
    WCHAR f[MAX_PATH];
    if (buf && size && is_uini_a(file, f))
        return GetPrivateProfileStringA_new(NULL, NULL, NULL, buf, size, file);
    return GetPrivateProfileSectionNamesA(buf, size, file);
}

/* MAKE_EXPORT GetPrivateProfileSectionA_new=GetPrivateProfileSectionA */
DWORD WINAPI GetPrivateProfileSectionA_new(LPCSTR app, LPSTR buf, DWORD size, LPCSTR file)
{
    WCHAR f[MAX_PATH], *a, *o; DWORD r = 0;
    if (!app || !buf || size < 2 || !is_uini_a(file, f))
        return GetPrivateProfileSectionA(app, buf, size, file);
    a = dup_w(app);
    o = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (size + 2) * sizeof(WCHAR));
    if (a && o) r = GetPrivateProfileSectionW_new(a, o, size, f);
    r = put_a(o, a && o ? r : 0, buf, size, TRUE);
    free_w(a); free_w(o);
    return r;
}

/* MAKE_EXPORT GetPrivateProfileIntA_new=GetPrivateProfileIntA */
UINT WINAPI GetPrivateProfileIntA_new(LPCSTR app, LPCSTR key, INT def, LPCSTR file)
{
    WCHAR f[MAX_PATH], *a, *k; UINT r = (UINT)def;
    if (!app || !key || !is_uini_a(file, f))
        return GetPrivateProfileIntA(app, key, def, file);
    a = dup_w(app); k = dup_w(key);
    if (a && k) r = GetPrivateProfileIntW_new(a, k, def, f);
    free_w(a); free_w(k);
    return r;
}

/* MAKE_EXPORT WritePrivateProfileStringA_new=WritePrivateProfileStringA */
BOOL WINAPI WritePrivateProfileStringA_new(LPCSTR app, LPCSTR key, LPCSTR val, LPCSTR file)
{
    WCHAR f[MAX_PATH], *a, *k, *v; BOOL r = FALSE;
    if (!app || !is_uini_a(file, f))
        return WritePrivateProfileStringA(app, key, val, file);
    a = dup_w(app); k = dup_w(key); v = dup_w(val);
    if (a && (k || !key) && (v || !val)) r = WritePrivateProfileStringW_new(a, k, v, f);
    else SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    free_w(a); free_w(k); free_w(v);
    return r;
}
