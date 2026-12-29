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
static HANDLE g_mutex; static BOOL g_owned;

static void lock(void)
{
    /* two first calls at the same time: one initializes, the other waits for it */
    if (g_cs_init != 2) {
        if (!InterlockedCompareExchange((LONG*)&g_cs_init, 1, 0)) { InitializeCriticalSection(&g_cs); InterlockedExchange((LONG*)&g_cs_init, 2); }
        else while (g_cs_init != 2) Sleep(1);
    }
    EnterCriticalSection(&g_cs);
    /* and one program at a time, or a key another one has just written would be lost */
    if (!g_mutex) g_mutex = CreateMutexA(NULL, FALSE, "KernelEx Unicode INI");
    if (g_mutex) { DWORD r = WaitForSingleObject(g_mutex, 5000); g_owned = r == WAIT_OBJECT_0 || r == WAIT_ABANDONED; }
}
static void unlock(void)
{
    if (g_owned) { g_owned = FALSE; ReleaseMutex(g_mutex); }
    LeaveCriticalSection(&g_cs);
}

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
 * setup on "loading installation components" for minutes. Writes through these functions drop the copy. FAT keeps the
 * write time in steps of two seconds, so a file written just now is read again each time. */
static struct { char path[MAX_PATH]; FILETIME wt; DWORD size, chars; WCHAR *text; } g_cache;
static void cache_drop(void) { if (g_cache.text) HeapFree(GetProcessHeap(), 0, g_cache.text); g_cache.text = NULL; g_cache.path[0] = 0; }
static WCHAR *cached(const char *path, DWORD *chars)      /* call under lock(); do not free the result */
{
    WIN32_FILE_ATTRIBUTE_DATA fa; WCHAR *t; SYSTEMTIME st; FILETIME now; ULARGE_INTEGER a, b;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fa)) { cache_drop(); return NULL; }
    if (g_cache.text && !lstrcmpiA(g_cache.path, path) && g_cache.size == fa.nFileSizeLow &&
        !CompareFileTime(&g_cache.wt, &fa.ftLastWriteTime)) { *chars = g_cache.chars; return g_cache.text; }
    cache_drop();
    if (!(t = load(path, chars))) return NULL;
    GetSystemTime(&st); SystemTimeToFileTime(&st, &now);
    a.LowPart = now.dwLowDateTime; a.HighPart = now.dwHighDateTime; b.LowPart = fa.ftLastWriteTime.dwLowDateTime; b.HighPart = fa.ftLastWriteTime.dwHighDateTime;
    if (a.QuadPart > b.QuadPart + 40000000) lstrcpynA(g_cache.path, path, MAX_PATH);      /* no name: not used again */
    g_cache.wt = fa.ftLastWriteTime; g_cache.size = fa.nFileSizeLow;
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

/* a list of names (each with its zero, one more at the end), cut with NT's rule: size - 2 and two zeros */
typedef struct { LPWSTR buf; DWORD size, pos; BOOL cut; } LIST;
static void list_add(LIST *o, const WCHAR *s, int n)
{
    int k;
    for (k = 0; k <= n && !o->cut; k++) {
        if (o->pos + 2 >= o->size) o->cut = TRUE;
        else o->buf[o->pos++] = k < n ? s[k] : 0;
    }
}
static DWORD list_end(LIST *o)
{
    if (o->size < 2) { if (o->size) o->buf[0] = 0; return 0; }
    o->buf[o->pos] = 0;
    if (!o->pos || o->cut) o->buf[o->pos + 1] = 0;
    return o->pos;
}

static DWORD uini_get(const WCHAR *txt, DWORD n, LPCWSTR app, LPCWSTR key, LPCWSTR def, LPWSTR buf, DWORD size)
{
    const WCHAR *p = txt, *end = txt + n; LINE l; BOOL in = FALSE; DWORD r, i; LIST o;
    o.buf = buf; o.size = size; o.pos = 0; o.cut = size < 2;
    while (p < end) {
        p = next_line(p, end, &l);
        if (l.kind == 1) { if (in) break;                               /* only the first section of that name */
                           in = app && same(l.name, l.nn, app);
                           if (!app) list_add(&o, l.name, l.nn); continue; }
        if (!app || !in || l.kind != 2) continue;
        if (!key) { list_add(&o, l.name, l.nn); continue; }
        if (same(l.name, l.nn, key)) {
            r = (DWORD)l.nv < size - 1 ? (DWORD)l.nv : size - 1;
            for (i = 0; i < r; i++) buf[i] = l.val[i];
            buf[r] = 0;
            return r;
        }
    }
    if (!app || !key) return list_end(&o);
    r = 0;
    if (def && !IsBadStringPtrW(def, 32767)) { r = (DWORD)wlen(def); while (r && def[r - 1] == L' ') r--; }
    if (r > size - 1) r = size - 1;
    for (i = 0; i < r; i++) buf[i] = def[i];
    buf[r] = 0;
    return r;
}

/* the new text over the old one. The file is made longer first: with a full disk it stays as it was. */
static BOOL overwrite(const char *path, const WCHAR *o, DWORD bytes)
{
    HANDLE f = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD old, w, e; BOOL ok = TRUE;
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    old = GetFileSize(f, NULL);
    if (bytes > old) {
        ok = SetFilePointer(f, bytes, NULL, FILE_BEGIN) == bytes && SetEndOfFile(f) && GetFileSize(f, NULL) == bytes;
        if (!ok) { e = GetLastError(); SetFilePointer(f, old, NULL, FILE_BEGIN); SetEndOfFile(f); CloseHandle(f); SetLastError(e ? e : ERROR_DISK_FULL); return FALSE; }
    }
    ok = SetFilePointer(f, 0, NULL, FILE_BEGIN) == 0 && WriteFile(f, o, bytes, &w, NULL) && w == bytes;
    if (ok && bytes < old) ok = SetEndOfFile(f);
    e = GetLastError(); CloseHandle(f); SetLastError(e);
    return ok;
}

/* rewrite the file with one key set / deleted, one section deleted (no key), or all lines of a section replaced (list:
 * strings, each with its zero, one more at the end). As on NT only the first section and the first key of a name change. */
static BOOL uini_put(const char *path, const WCHAR *txt, DWORD n, LPCWSTR app, LPCWSTR key, LPCWSTR val, LPCWSTR list)
{
    const WCHAR *p = txt, *end = txt + n, *s; LINE l; BOOL in = FALSE, seen_sec = FALSE, done = FALSE;
    DWORD cap = n + (key ? wlen(key) : 0) + (val ? wlen(val) : 0) + wlen(app) + 64, pos = 0, e;
    WCHAR *o; BOOL ok;
    if (list) for (s = list; *s; s += wlen(s) + 1) cap += wlen(s) + 2;
    o = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (cap + 2) * sizeof(WCHAR));
#define PUT(s, k) do { int _i; for (_i = 0; _i < (int)(k); _i++) o[pos++] = (s)[_i]; } while (0)
#define PUTZ(s) PUT(s, wlen(s))
#define PUTLIST() do { for (s = list; *s; s += wlen(s) + 1) { PUTZ(s); PUT(L"\r\n", 2); } done = TRUE; } while (0)
    if (!o) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return FALSE; }
    o[pos++] = 0xFEFF;
    while (p < end) {
        const WCHAR *ls = p; BOOL head = FALSE;
        p = next_line(p, end, &l);
        if (l.kind == 1) {
            if (in && !done && key && val) { PUTZ(key); o[pos++] = L'='; PUTZ(val); PUT(L"\r\n", 2); done = TRUE; }  /* add at section end */
            in = !seen_sec && same(l.name, l.nn, app); if (in) seen_sec = head = TRUE;
        }
        if (in && !key && !(list && head)) continue;                    /* deleting the whole section, or its old lines */
        if (in && !done && l.kind == 2 && same(l.name, l.nn, key)) {
            if (val) { PUTZ(key); o[pos++] = L'='; PUTZ(val); PUT(L"\r\n", 2); }
            done = TRUE; continue;
        }
        PUT(ls, p - ls);
        if (p >= end && (p == ls || (p[-1] != L'\n'))) PUT(L"\r\n", 2);   /* last line without a line end */
        if (list && head) PUTLIST();
    }
    if ((key ? val != NULL : list != NULL) && !done) {
        if (!seen_sec) { o[pos++] = L'['; PUTZ(app); o[pos++] = L']'; PUT(L"\r\n", 2); }
        if (list) PUTLIST();
        else { PUTZ(key); o[pos++] = L'='; PUTZ(val); PUT(L"\r\n", 2); }
    }
#undef PUT
#undef PUTZ
#undef PUTLIST
    ok = overwrite(path, o, pos * sizeof(WCHAR));
    e = GetLastError(); HeapFree(GetProcessHeap(), 0, o); SetLastError(e);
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

static BOOL uini_change(const char *path, LPCWSTR app, LPCWSTR key, LPCWSTR val, LPCWSTR list)
{
    WCHAR *t; DWORD n, e; BOOL ok = FALSE;
    lock();
    cache_drop();
    SetLastError(ERROR_SUCCESS);
    if ((t = load(path, &n)) != NULL) { ok = uini_put(path, t, n, app, key, val, list); e = GetLastError(); HeapFree(GetProcessHeap(), 0, t); }
    else e = GetLastError();
    unlock();
    SetLastError(ok ? ERROR_SUCCESS : e ? e : ERROR_ACCESS_DENIED);
    return ok;
}

/* MAKE_EXPORT WritePrivateProfileStringW_new=WritePrivateProfileStringW */
BOOL WINAPI WritePrivateProfileStringW_new(LPCWSTR app, LPCWSTR key, LPCWSTR val, LPCWSTR file)
{
    char path[MAX_PATH];
    if (!app || !is_uini(file, path))
        return ((BOOL (WINAPI*)(LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR)) WritePrivateProfileStringW_fwd)(app, key, val, file);
    return uini_change(path, app, key, val, NULL);
}

/* MAKE_EXPORT WritePrivateProfileSectionW_new=WritePrivateProfileSectionW */
BOOL WINAPI WritePrivateProfileSectionW_new(LPCWSTR app, LPCWSTR list, LPCWSTR file)
{
    char path[MAX_PATH];
    if (!app || !is_uini(file, path))
        return ((BOOL (WINAPI*)(LPCWSTR, LPCWSTR, LPCWSTR)) WritePrivateProfileSectionW_fwd)(app, list, file);
    return uini_change(path, app, NULL, NULL, list);
}

/* a structure is stored as hexadecimal digits, two for each byte and two for the sum of all */
/* MAKE_EXPORT WritePrivateProfileStructW_new=WritePrivateProfileStructW */
BOOL WINAPI WritePrivateProfileStructW_new(LPCWSTR app, LPCWSTR key, LPVOID data, UINT size, LPCWSTR file)
{
    static const char hex[] = "0123456789ABCDEF";
    char path[MAX_PATH]; const BYTE *d = (const BYTE *)data; WCHAR *t, *o; BYTE sum = 0, c; UINT i; BOOL ok; DWORD e;
    if (!app || !is_uini(file, path))
        return ((BOOL (WINAPI*)(LPCWSTR, LPCWSTR, LPVOID, UINT, LPCWSTR)) WritePrivateProfileStructW_fwd)(app, key, data, size, file);
    if (!key || !data) return uini_change(path, app, key, NULL, NULL);
    if (size > 0x400000) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (!(t = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (size * 2 + 3) * sizeof(WCHAR)))) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return FALSE; }
    for (o = t, i = 0; i <= size; i++) { c = i < size ? d[i] : sum; sum = (BYTE)(sum + c); *o++ = hex[c >> 4]; *o++ = hex[c & 15]; }
    *o = 0;
    ok = uini_change(path, app, key, t, NULL);
    e = GetLastError(); HeapFree(GetProcessHeap(), 0, t); SetLastError(e);
    return ok;
}

static int digit(WCHAR c) { return c >= L'0' && c <= L'9' ? c - L'0' : up(c) >= L'A' && up(c) <= L'F' ? up(c) - L'A' + 10 : -1; }

/* MAKE_EXPORT GetPrivateProfileStructW_new=GetPrivateProfileStructW */
BOOL WINAPI GetPrivateProfileStructW_new(LPCWSTR app, LPCWSTR key, LPVOID data, UINT size, LPCWSTR file)
{
    static const WCHAR none[1] = { 0 };
    char path[MAX_PATH]; BYTE *d = (BYTE *)data, sum = 0; WCHAR *t; DWORD n, e = ERROR_SUCCESS; UINT i; int a, b;
    if (!app || !key || !data || !is_uini(file, path))
        return ((BOOL (WINAPI*)(LPCWSTR, LPCWSTR, LPVOID, UINT, LPCWSTR)) GetPrivateProfileStructW_fwd)(app, key, data, size, file);
    if (size > 0x400000) { SetLastError(ERROR_BAD_LENGTH); return FALSE; }
    if (!(t = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (size * 2 + 4) * sizeof(WCHAR)))) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return FALSE; }
    n = uini_string(app, key, none, t, size * 2 + 4, file);
    if (n != size * 2 + 2) e = ERROR_BAD_LENGTH;
    for (i = 0; i <= size && !e; i++) {
        a = digit(t[2 * i]); b = digit(t[2 * i + 1]);
        if (a < 0 || b < 0 || (i == size && (BYTE)(a * 16 + b) != sum)) e = ERROR_INVALID_DATA;
        sum = (BYTE)(sum + a * 16 + b);
    }
    for (i = 0; i < size && !e; i++) d[i] = (BYTE)(digit(t[2 * i]) * 16 + digit(t[2 * i + 1]));
    HeapFree(GetProcessHeap(), 0, t);
    SetLastError(e);
    return !e;
}

/* ---------------------------------------------------------------- the A functions */

static BOOL is_uini_a(LPCSTR file, WCHAR *w)
{
    char path[MAX_PATH];
    return file && !IsBadStringPtrA(file, MAX_PATH) && lstrlenA(file) < MAX_PATH
        && MultiByteToWideChar(CP_ACP, 0, file, -1, w, MAX_PATH) && is_uini(w, path);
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

/* no answer is longer than this (a file has at most 16 MB): keeps the sizes below from overflowing */
#define MOST(size) ((size) > 0x800000 ? 0x800000 : (size))

/* MAKE_EXPORT GetPrivateProfileStringA_new=GetPrivateProfileStringA */
DWORD WINAPI GetPrivateProfileStringA_new(LPCSTR app, LPCSTR key, LPCSTR def, LPSTR buf, DWORD size, LPCSTR file)
{
    WCHAR f[MAX_PATH], *a, *k, *d, *o; DWORD r = NOT_OURS;
    if (!buf || !size || !is_uini_a(file, f))
        return GetPrivateProfileStringA(app, key, def, buf, size, file);
    a = dup_w(app); k = dup_w(key); d = dup_w(def);
    o = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (MOST(size) + 2) * sizeof(WCHAR));
    if (o && (a || !app) && (k || !key)) r = uini_string(a, k, d, o, MOST(size), f);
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
    o = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (MOST(size) + 2) * sizeof(WCHAR));
    if (a && o) r = GetPrivateProfileSectionW_new(a, o, MOST(size), f);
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

/* MAKE_EXPORT WritePrivateProfileSectionA_new=WritePrivateProfileSectionA */
BOOL WINAPI WritePrivateProfileSectionA_new(LPCSTR app, LPCSTR list, LPCSTR file)
{
    WCHAR f[MAX_PATH], *a, *l = NULL; const char *p; int n; BOOL r = FALSE;
    if (!app || !is_uini_a(file, f))
        return WritePrivateProfileSectionA(app, list, file);
    a = dup_w(app);
    if (list) {
        for (p = list; *p; p += lstrlenA(p) + 1) ;
        n = (int)(p - list) + 1;
        l = (WCHAR *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (n + 1) * sizeof(WCHAR));
        if (l) MultiByteToWideChar(CP_ACP, 0, list, n, l, n);
    }
    if (a && (l || !list)) r = WritePrivateProfileSectionW_new(a, l, f);
    else SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    free_w(a); free_w(l);
    return r;
}

/* MAKE_EXPORT WritePrivateProfileStructA_new=WritePrivateProfileStructA */
BOOL WINAPI WritePrivateProfileStructA_new(LPCSTR app, LPCSTR key, LPVOID data, UINT size, LPCSTR file)
{
    WCHAR f[MAX_PATH], *a, *k; BOOL r = FALSE;
    if (!app || !is_uini_a(file, f))
        return WritePrivateProfileStructA(app, key, data, size, file);
    a = dup_w(app); k = dup_w(key);
    if (a && (k || !key)) r = WritePrivateProfileStructW_new(a, k, data, size, f);
    else SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    free_w(a); free_w(k);
    return r;
}

/* MAKE_EXPORT GetPrivateProfileStructA_new=GetPrivateProfileStructA */
BOOL WINAPI GetPrivateProfileStructA_new(LPCSTR app, LPCSTR key, LPVOID data, UINT size, LPCSTR file)
{
    WCHAR f[MAX_PATH], *a, *k; BOOL r = FALSE;
    if (!app || !key || !is_uini_a(file, f))
        return GetPrivateProfileStructA(app, key, data, size, file);
    a = dup_w(app); k = dup_w(key);
    if (a && k) r = GetPrivateProfileStructW_new(a, k, data, size, f);
    else SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    free_w(a); free_w(k);
    return r;
}
