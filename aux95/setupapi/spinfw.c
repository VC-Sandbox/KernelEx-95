/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SETUPAPI.DLL for Windows 95: the Unicode INF functions. Windows 98's only fail; KernelEx gives programs working ones
 *  on 98 through its API table (apilibs/kexbasen/setupapi/InfW.c). Programs on Windows 95 get this DLL's functions
 *  directly, so the same source is built in here, on this DLL's own A functions.
 */
#include "spint.h"
#include <string.h>

typedef HINF HINF_K;
typedef INFCONTEXT KINFCTX;
extern BOOL WINAPI x95_SetupFindFirstLineA(HINF, PCSTR, PCSTR, PINFCONTEXT);
extern BOOL WINAPI x95_SetupGetLineTextA(PINFCONTEXT, HINF, PCSTR, PCSTR, PSTR, DWORD, PDWORD);
extern BOOL WINAPI x95_SetupGetStringFieldA(PINFCONTEXT, DWORD, PSTR, DWORD, PDWORD);

static FARPROC own(const char* name)
{
	if (!strcmp(name, "SetupFindFirstLineA")) return (FARPROC) x95_SetupFindFirstLineA;
	if (!strcmp(name, "SetupGetLineTextA")) return (FARPROC) x95_SetupGetLineTextA;
	if (!strcmp(name, "SetupGetStringFieldA")) return (FARPROC) x95_SetupGetStringFieldA;
	return NULL;
}

#define K95_SETUPAPI own
#include "../../apilibs/kexbasen/setupapi/InfW.c"

X95 HINF WINAPI x95_SetupOpenInfFileW(PCWSTR name, PCWSTR cls, DWORD style, PUINT line)
{
	/* 98's own function fails here; NT reads an INF in UTF-16 */
	char *an = a_dup(name), *ac = a_dup(cls);
	HINF h;
	DWORD e;
	if (!an)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	h = inf_open(an, ac, style, line, TRUE);
	e = GetLastError();
	a_free(an);
	a_free(ac);
	SetLastError(e);
	return h;
}

X95 BOOL WINAPI x95_SetupFindFirstLineW(HINF inf, PCWSTR sec, PCWSTR key, PINFCONTEXT ctx)
{
	return SetupFindFirstLineW_new(inf, sec, key, ctx);
}

X95 BOOL WINAPI x95_SetupGetLineTextW(PINFCONTEXT ctx, HINF inf, PCWSTR sec, PCWSTR key, PWSTR buf, DWORD size, PDWORD req)
{
	return SetupGetLineTextW_new(ctx, inf, sec, key, buf, size, req);
}

X95 BOOL WINAPI x95_SetupGetStringFieldW(PINFCONTEXT ctx, DWORD field, PWSTR buf, DWORD size, PDWORD req)
{
	return SetupGetStringFieldW_new(ctx, field, buf, size, req);
}
