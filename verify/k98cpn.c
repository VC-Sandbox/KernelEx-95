/*
 *  k98cpn - the code page names of GetCPInfoExA (GPL v2). Windows 98 SE names each code page from its own resources
 *  ("1252  (ANSI - Latin I)"); KernelEx 95 has a table of these names (common/k95imp.c, k95_cp_names). Prints the code
 *  pages EnumSystemCodePagesA lists (installed and supported), then for every code page 0-65535 that GetCPInfoExA
 *  accepts: the result, the name in quotes, its length, the bytes of the name in hex and how many bytes after the
 *  terminator were written (the buffer is filled with CCh first). Then the rejected calls of a few cases, and the
 *  values of HKLM\System\CurrentControlSet\Control\Nls\CodePage in their registry order (where the system finds
 *  the code pages EnumSystemCodePagesA lists).
 *    k98cpn                     (log k98cpn.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98cpn.exe k98cpn.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef BOOL (WINAPI* GETCPINFOEXA)(UINT, DWORD, LPCPINFOEXA);

static FILE* g;

static BOOL CALLBACK enum_cp(LPSTR s)
{
	fprintf(g, " %s", s);
	return TRUE;
}

int main(void)
{
	char log[MAX_PATH], *s;
	GETCPINFOEXA gx;
	CPINFOEXA cx;
	unsigned cp, i, n, after;
	DWORD e;
	BOOL ok;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98cpn.log");
	g = fopen(log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98cpn version %08lx ACP %u OEMCP %u\n", GetVersion(), GetACP(), GetOEMCP());
	fprintf(g, "installed:");
	EnumSystemCodePagesA(enum_cp, CP_INSTALLED);
	fprintf(g, "\nsupported:");
	EnumSystemCodePagesA(enum_cp, CP_SUPPORTED);
	fprintf(g, "\n");
	gx = (GETCPINFOEXA) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "GetCPInfoExA");
	if (!gx) {
		fprintf(g, "GetCPInfoExA not exported\n");
		fclose(g);
		return 0;
	}
	for (cp = 0; cp < 0x10000; cp++) {
		memset(&cx, 0xcc, sizeof(cx));
		SetLastError(0xdead);
		ok = gx(cp, 0, &cx);
		e = GetLastError();
		if (!ok && e == ERROR_INVALID_PARAMETER)
			continue;
		cx.CodePageName[MAX_PATH - 1] = 0;
		n = (unsigned char) cx.CodePageName[0] == 0xcc ? 0 : strlen(cx.CodePageName);
		after = 0;
		for (i = n + 1; i < MAX_PATH - 1; i++)
			if ((unsigned char) cx.CodePageName[i] != 0xcc)
				after++;
		fprintf(g, "%5u = %d err %lu cp %u max %u '%s' len %u after %u hex", cp, ok, e == 0xdead ? 0 : e, cx.CodePage,
			cx.MaxCharSize, (unsigned char) cx.CodePageName[0] == 0xcc ? "(untouched)" : cx.CodePageName, n, after);
		for (i = 0; i < n; i++)
			fprintf(g, " %02x", (unsigned char) cx.CodePageName[i]);
		fprintf(g, "\n");
	}
	/* the name is written for CP_ACP/CP_OEMCP/CP_MACCP/CP_THREAD_ACP too (they map to a real code page) */
	for (cp = 0; cp < 4; cp++) {
		memset(&cx, 0xcc, sizeof(cx));
		SetLastError(0xdead);
		ok = gx(cp, 0, &cx);
		e = GetLastError();
		cx.CodePageName[MAX_PATH - 1] = 0;
		fprintf(g, "special %u = %d err %lu cp %u '%s'\n", cp, ok, e == 0xdead ? 0 : e, cx.CodePage,
			(unsigned char) cx.CodePageName[0] == 0xcc ? "(untouched)" : cx.CodePageName);
	}
	{
		HKEY k;
		char name[64], data[MAX_PATH];
		DWORD nl, dl, type;
		if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\Nls\\CodePage", 0, KEY_READ, &k)) {
			fprintf(g, "registry Nls\\CodePage: cannot open\n");
		} else {
			fprintf(g, "registry Nls\\CodePage:");
			for (i = 0; ; i++) {
				nl = sizeof(name); dl = sizeof(data); data[0] = 0;
				if (RegEnumValueA(k, i, name, &nl, NULL, &type, (BYTE*) data, &dl))
					break;
				data[sizeof(data) - 1] = 0;
				fprintf(g, " %s=%s", name, type == REG_SZ ? data : "?");
			}
			fprintf(g, "\n");
			RegCloseKey(k);
		}
	}
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
