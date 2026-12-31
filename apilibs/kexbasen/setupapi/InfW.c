/*
 *  KernelEx
 *  Copyright (C) 2026, the KernelEx 95 authors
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
 * Unicode INF functions
 *
 * SETUPAPI.DLL of Windows 98 exports them, but they only fail with ERROR_CALL_NOT_IMPLEMENTED; Outlook 2003 reads its
 * OUTLBAR.INF with them and could not set up the Navigation Pane. Here they go through the A functions. Windows 98's
 * SETUPAPI gets an INF in UTF-16 as an ANSI copy, deleted at once (it reads the whole file when it opens it): beside the
 * INF, because the INF's folder is where its files are looked for, or in the temporary folder when that one cannot be
 * written. KernelEx's own SETUPAPI for Windows 95 converts while reading. Sizes and errors as on NT: no buffer -> only the size; too small -> ERROR_INSUFFICIENT_BUFFER and the size.
 * Taken over from KernelEx-NG.
 */

#include <windows.h>
#ifndef K95_SETUPAPI
#include "_setupapi_apilist.h"
#endif

#ifndef K95_SETUPAPI
typedef HINF_K (WINAPI *T_OIA)(PCSTR, PCSTR, DWORD, PUINT);
#endif
typedef BOOL (WINAPI *T_FFLA)(HINF_K, PCSTR, PCSTR, KINFCTX *);
typedef BOOL (WINAPI *T_GLTA)(KINFCTX *, HINF_K, PCSTR, PCSTR, PSTR, DWORD, PDWORD);
typedef BOOL (WINAPI *T_GSFA)(KINFCTX *, DWORD, PSTR, DWORD, PDWORD);

#ifdef K95_SETUPAPI	/* aux95/setupapi/spinfw.c: this source is part of KernelEx's own SETUPAPI.DLL for Windows 95 */
#define sa(name) K95_SETUPAPI(name)
#else
static FARPROC sa(const char *name)
{
    HMODULE h = GetModuleHandleA("SETUPAPI.DLL");
    return h ? kexGetProcAddress(h, name) : NULL;
}
#endif

/* W string -> new ANSI string (NULL stays NULL); free with HeapFree */
static char *a_dup(LPCWSTR w)
{
    int n; char *a;
    if (!w) return NULL;
    n = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0 || !(a = (char *)HeapAlloc(GetProcessHeap(), 0, n))) return NULL;
    WideCharToMultiByte(CP_ACP, 0, w, -1, a, n, NULL, NULL);
    return a;
}
static void a_free(char *a) { if (a) HeapFree(GetProcessHeap(), 0, a); }

/* ANSI result (with its terminating zero, na bytes) -> caller's W buffer under NT's size rules */
static BOOL put_w(const char *a, PWSTR buf, DWORD size, PDWORD req)
{
    int n = MultiByteToWideChar(CP_ACP, 0, a, -1, NULL, 0);
    if (n <= 0) n = 1;
    if (req) *req = (DWORD)n;
    if (!buf) { if (size) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; } SetLastError(ERROR_SUCCESS); return TRUE; }
    if (size < (DWORD)n) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    MultiByteToWideChar(CP_ACP, 0, a, -1, buf, (int)size);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

#ifndef K95_SETUPAPI
/* a plain name that is not in the current folder is looked for in the INF folder, as SETUPAPI does */
static const char *find_inf(const char *name, char *path)
{
    const char *p;
    UINT n;
    for (p = name; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') return name;
    if (GetFileAttributesA(name) != 0xFFFFFFFF) return name;
    n = GetWindowsDirectoryA(path, MAX_PATH);
    if (!n || n + 6 + lstrlenA(name) >= MAX_PATH) return name;
    lstrcatA(path, path[n - 1] == '\\' ? "INF\\" : "\\INF\\"); lstrcatA(path, name);
    return path;
}

static BOOL temp_name(const char *src, char *dst)
{
    char dir[MAX_PATH], *file;
    DWORD n = GetFullPathNameA(src, MAX_PATH, dir, &file);
    if (n && n < MAX_PATH && file) { *file = 0; if (GetTempFileNameA(dir, "KXI", 0, dst)) return TRUE; }
    return GetTempPathA(MAX_PATH, dir) && GetTempFileNameA(dir, "KXI", 0, dst);
}

static BOOL utf16_copy(const char *src, char *dst)
{
    HANDLE f = CreateFileA(src, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0, put = 0; BYTE *b = NULL; char *a = NULL; int n; BOOL ok = FALSE;
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    size = GetFileSize(f, NULL);
    if (size >= 2 && size != 0xFFFFFFFF && size < 64 * 1024 * 1024 && (b = (BYTE *)HeapAlloc(GetProcessHeap(), 0, size)) &&
        ReadFile(f, b, size, &got, NULL) && got == size && b[0] == 0xFF && b[1] == 0xFE) {
        n = WideCharToMultiByte(CP_ACP, 0, (WCHAR *)(b + 2), (int)((size - 2) / 2), NULL, 0, NULL, NULL);
        if (n >= 0 && (a = (char *)HeapAlloc(GetProcessHeap(), 0, n + 1))) {
            WideCharToMultiByte(CP_ACP, 0, (WCHAR *)(b + 2), (int)((size - 2) / 2), a, n, NULL, NULL);
            if (temp_name(src, dst)) {
                HANDLE o = CreateFileA(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                if (o != INVALID_HANDLE_VALUE) { ok = WriteFile(o, a, (DWORD)n, &put, NULL) && put == (DWORD)n; CloseHandle(o); }
                if (!ok) DeleteFileA(dst);
            }
        }
    }
    CloseHandle(f);
    if (b) HeapFree(GetProcessHeap(), 0, b);
    if (a) HeapFree(GetProcessHeap(), 0, a);
    return ok;
}

/* MAKE_EXPORT SetupOpenInfFileW_new=SetupOpenInfFileW */
HINF_K WINAPI SetupOpenInfFileW_new(PCWSTR name, PCWSTR cls, DWORD style, PUINT errline)
{
    T_OIA p; char *an = a_dup(name), *ac = a_dup(cls), copy[MAX_PATH], full[MAX_PATH]; HINF_K r; BOOL is_copy; DWORD e;
    p = (T_OIA)(void *)sa("SetupOpenInfFileA");
    if (!p || !an) { a_free(an); a_free(ac); SetLastError(p ? ERROR_INVALID_PARAMETER : ERROR_CALL_NOT_IMPLEMENTED); return (HINF_K)INVALID_HANDLE_VALUE; }
    is_copy = utf16_copy(find_inf(an, full), copy);
    r = p(is_copy ? copy : an, ac, style, errline);
    e = GetLastError();
    if (is_copy) DeleteFileA(copy);
    a_free(an); a_free(ac);
    SetLastError(e);
    return r;
}

#endif

/* MAKE_EXPORT SetupFindFirstLineW_new=SetupFindFirstLineW */
BOOL WINAPI SetupFindFirstLineW_new(HINF_K inf, PCWSTR sec, PCWSTR key, KINFCTX *ctx)
{
    T_FFLA p; char *as = a_dup(sec), *ak = a_dup(key); BOOL r; DWORD e;
    p = (T_FFLA)(void *)sa("SetupFindFirstLineA");
    if (!p) { a_free(as); a_free(ak); SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return FALSE; }
    r = p(inf, as, ak, ctx); e = GetLastError();
    a_free(as); a_free(ak);
    SetLastError(e);
    return r;
}

/* MAKE_EXPORT SetupGetLineTextW_new=SetupGetLineTextW */
BOOL WINAPI SetupGetLineTextW_new(KINFCTX *ctx, HINF_K inf, PCWSTR sec, PCWSTR key, PWSTR buf, DWORD size, PDWORD req)
{
    T_GLTA p; char *as = a_dup(sec), *ak = a_dup(key), *a; DWORD n = 0; BOOL r;
    p = (T_GLTA)(void *)sa("SetupGetLineTextA");
    if (!p) { a_free(as); a_free(ak); SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return FALSE; }
    r = p(ctx, inf, as, ak, NULL, 0, &n);
    if (r && n && (a = (char *)HeapAlloc(GetProcessHeap(), 0, n + 1))) {
        r = p(ctx, inf, as, ak, a, n + 1, &n);
        if (r) r = put_w(a, buf, size, req);
        HeapFree(GetProcessHeap(), 0, a);
    } else if (r) r = put_w("", buf, size, req);
    a_free(as); a_free(ak);
    return r;
}

/* MAKE_EXPORT SetupGetStringFieldW_new=SetupGetStringFieldW */
BOOL WINAPI SetupGetStringFieldW_new(KINFCTX *ctx, DWORD field, PWSTR buf, DWORD size, PDWORD req)
{
    T_GSFA p; char *a; DWORD n = 0; BOOL r;
    p = (T_GSFA)(void *)sa("SetupGetStringFieldA");
    if (!p) { SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return FALSE; }
    r = p(ctx, field, NULL, 0, &n);
    if (!r) return FALSE;
    if (!n) return put_w("", buf, size, req);
    if (!(a = (char *)HeapAlloc(GetProcessHeap(), 0, n + 1))) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return FALSE; }
    r = p(ctx, field, a, n + 1, &n);
    if (r) r = put_w(a, buf, size, req);
    HeapFree(GetProcessHeap(), 0, a);
    return r;
}
