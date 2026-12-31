/*
 *  KernelEx 95 (GPL v2)
 *
 *  The version of KERNEL32.DLL in the compatibility modes. A mode changes what GetVersion and GetVersionEx answer, but
 *  some setups (IExpress packages, Windows Media Player 9 for one) read the version stored in KERNEL32.DLL instead. With
 *  a mode set such a program now finds that mode's version there, too. Only the answer changes, never the file. Without
 *  a mode (CORE.INI: DCFG1) VERSION.DLL's own function is used, and every other file keeps its version.
 *
 *  The numbers are those of the systems the modes stand for (Kernel32/version.c). The version texts change as well when
 *  the new text fits in place of the old one ("4.00.1111" -> "4.10.2222"; both systems give pointers into the block).
 *  Test: verify/k98fver.c.
 */

#include "common.h"
#include "_version_apilist.h"

typedef struct { WORD major, minor, build, rev; const char* text; } filever;

static BOOL is_kernel32(LPCSTR name)
{
	char sys[MAX_PATH], full[MAX_PATH], shrt[MAX_PATH], *base;
	const char *p, *last = name;
	DWORD n;

	if (!name)
		return FALSE;
	for (p = name ; *p ; p = CharNextA(p))
		if (*p == '\\' || *p == '/' || *p == ':')
			last = p + 1;
	if (lstrcmpiA(last, "KERNEL32.DLL") && lstrcmpiA(last, "KERNEL32"))
		return FALSE;
	if (last == name)
		return TRUE;            /* no folder: Windows finds its own */
	n = GetFullPathNameA(name, sizeof(full), full, &base);
	if (!n || n >= sizeof(full) || !base || base - full < 2)
		return FALSE;
	base[-1] = 0;
	n = GetSystemDirectoryA(sys, sizeof(sys));
	if (!n || n >= sizeof(sys))
		return FALSE;
	if (!lstrcmpiA(full, sys))
		return TRUE;
	/* the same folder written with short names */
	n = GetShortPathNameA(sys, shrt, sizeof(shrt));
	return n && n < sizeof(shrt) && !lstrcmpiA(full, shrt);
}

/* SETUPAPI compares versions to decide whether a file it installs replaces the one in place: it gets the real one */
static BOOL from_setupapi(const void* caller)
{
	MEMORY_BASIC_INFORMATION mbi;
	HMODULE sa = GetModuleHandleA("SETUPAPI.DLL");
	return sa && VirtualQuery(caller, &mbi, sizeof(mbi)) && mbi.AllocationBase == (PVOID) sa;
}

static void patch(BYTE* data, DWORD len, const filever* v)
{
	static const char* const names[] = { "FileVersion", "ProductVersion" };
	VS_FIXEDFILEINFO* f;
	WORD* tr;
	char q[64];
	char* s;
	UINT l;
	int i;

	/* a caller may take less than the whole block; the queries could then read behind its end */
	if (len < sizeof(WORD) || len < *(WORD*) data)
		return;
	if (!VerQueryValueA(data, "\\", (LPVOID*) &f, &l) || l < sizeof(*f) || (BYTE*) f < data
			|| (BYTE*) f + sizeof(*f) > data + len || f->dwSignature != VS_FFI_SIGNATURE)
		return;
	/* already a file of that system, perhaps a later one: a hotfix (98 SE's 4.10.2225), Windows 95 in the Windows 95 mode */
	if (!v->build && f->dwFileVersionMS == (DWORD) MAKELONG(v->minor, v->major)
			&& f->dwFileVersionLS >= (DWORD) MAKELONG(v->rev, v->build))
		return;
	f->dwFileVersionMS = f->dwProductVersionMS = MAKELONG(v->minor, v->major);
	f->dwFileVersionLS = f->dwProductVersionLS = MAKELONG(v->rev, v->build);

	if (!VerQueryValueA(data, "\\VarFileInfo\\Translation", (LPVOID*) &tr, &l) || l < 4)
		return;
	for (i = 0 ; i < 2 ; i++)
	{
		wsprintfA(q, "\\StringFileInfo\\%04x%04x\\%s", tr[0], tr[1], names[i]);
		if (VerQueryValueA(data, q, (LPVOID*) &s, &l) && (BYTE*) s >= data && (BYTE*) s + l <= data + len
				&& l > (UINT) lstrlenA(v->text))
		{
			memset(s, 0, l);
			lstrcpyA(s, v->text);
		}
	}
}

static BOOL filever_A(LPCSTR name, DWORD handle, DWORD len, LPVOID data, const filever* v, const void* caller)
{
	BOOL ret = GetFileVersionInfoA((LPSTR) name, handle, len, data);
	if (ret)
	{
		DWORD err = GetLastError();
		if (is_kernel32(name) && !from_setupapi(caller))
			patch((BYTE*) data, len, v);
		SetLastError(err);
	}
	return ret;
}

static BOOL filever_W(LPWSTR name, DWORD handle, DWORD len, LPVOID data, const filever* v, const void* caller)
{
	BOOL ret = GetFileVersionInfoW_new(name, handle, len, data);
	if (ret)
	{
		DWORD err = GetLastError();
		char nameA[MAX_PATH];
		if (WideCharToMultiByte(AreFileApisANSI() ? CP_ACP : CP_OEMCP, 0, name, -1, nameA, sizeof(nameA), NULL, NULL)
				&& is_kernel32(file_fixWprefix(nameA)) && !from_setupapi(caller))
			patch((BYTE*) data, len, v);    /* the A block; VerQueryValueW makes the W texts from it when asked */
		SetLastError(err);
	}
	return ret;
}

static const filever v_WIN95 = { 4, 0, 0, 950, "4.00.950" };

/* MAKE_EXPORT GetFileVersionInfoA_WIN95=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_WIN95(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_WIN95, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_WIN95=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_WIN95(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_WIN95, __builtin_return_address(0));
}

static const filever v_WIN98 = { 4, 10, 0, 2222, "4.10.2222" };

/* MAKE_EXPORT GetFileVersionInfoA_WIN98=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_WIN98(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_WIN98, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_WIN98=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_WIN98(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_WIN98, __builtin_return_address(0));
}

static const filever v_WINME = { 4, 90, 0, 3000, "4.90.3000" };

/* MAKE_EXPORT GetFileVersionInfoA_WINME=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_WINME(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_WINME, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_WINME=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_WINME(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_WINME, __builtin_return_address(0));
}

static const filever v_NT40 = { 4, 0, 1381, 7224, "4.00" };

/* MAKE_EXPORT GetFileVersionInfoA_NT40=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_NT40(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_NT40, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_NT40=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_NT40(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_NT40, __builtin_return_address(0));
}

static const filever v_NT2K = { 5, 0, 2195, 6688, "5.0.2195" };

/* MAKE_EXPORT GetFileVersionInfoA_NT2K=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_NT2K(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_NT2K, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_NT2K=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_NT2K(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_NT2K, __builtin_return_address(0));
}

static const filever v_WINXP = { 5, 1, 2600, 2180, "5.1.2600" };

/* MAKE_EXPORT GetFileVersionInfoA_WINXP=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_WINXP(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_WINXP, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_WINXP=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_WINXP(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_WINXP, __builtin_return_address(0));
}

static const filever v_WIN2K3 = { 5, 2, 3790, 1830, "5.2.3790" };

/* MAKE_EXPORT GetFileVersionInfoA_WIN2K3=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_WIN2K3(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_WIN2K3, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_WIN2K3=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_WIN2K3(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_WIN2K3, __builtin_return_address(0));
}

static const filever v_VISTA = { 6, 0, 6000, 16386, "6.0.6000" };

/* MAKE_EXPORT GetFileVersionInfoA_VISTA=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_VISTA(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_VISTA, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_VISTA=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_VISTA(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_VISTA, __builtin_return_address(0));
}

static const filever v_WIN2K8 = { 6, 0, 6001, 18000, "6.0.6001" };

/* MAKE_EXPORT GetFileVersionInfoA_WIN2K8=GetFileVersionInfoA */
BOOL WINAPI GetFileVersionInfoA_WIN2K8(LPCSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_A(name, handle, len, data, &v_WIN2K8, __builtin_return_address(0));
}

/* MAKE_EXPORT GetFileVersionInfoW_WIN2K8=GetFileVersionInfoW */
BOOL WINAPI GetFileVersionInfoW_WIN2K8(LPWSTR name, DWORD handle, DWORD len, LPVOID data)
{
	return filever_W(name, handle, len, data, &v_WIN2K8, __builtin_return_address(0));
}
