/*
 *  k98regv - registry values without data as Windows 98 SE answers (GPL v2).
 *  Opera 12's installer writes "Opera.Extension" under ...\Software\Classes\.oex\OpenWithProgIDs and fails on
 *  Windows 95 with error 39. Prints the result of RegSetValueExA/W for REG_NONE, REG_SZ and REG_BINARY values with no
 *  data (NULL or a valid pointer, length 0 or 1/2), of RegQueryValueExA/W reading them back (type and length), and of
 *  RegEnumValueA, under HKEY_CURRENT_USER and HKEY_LOCAL_MACHINE, in a test key that is removed at the end.
 *    k98regv                    (log k98regv.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98regv.exe k98regv.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;

static void readback(HKEY k, const char* name)
{
	DWORD type = 0xffff, len = 77;
	BYTE buf[16];
	WCHAR wn[64];
	LONG r = RegQueryValueExA(k, name, NULL, &type, buf, &len);
	fprintf(g, "    QueryA -> %ld type %lu len %lu", r, type, len);
	type = 0xffff; len = 77;
	r = RegQueryValueExA(k, name, NULL, &type, NULL, &len);
	fprintf(g, " | QueryA(no buf) -> %ld type %lu len %lu", r, type, len);
	MultiByteToWideChar(CP_ACP, 0, name, -1, wn, 64);
	type = 0xffff; len = 77;
	r = RegQueryValueExW(k, wn, NULL, &type, buf, &len);
	fprintf(g, " | QueryW -> %ld type %lu len %lu\n", r, type, len);
}

static void test(HKEY root, const char* rootname)
{
	HKEY k;
	DWORD disp, i, nl, type, dl;
	char name[64];
	BYTE d[4] = { 0 };
	LONG r;
	static const WCHAR wnone[] = { 'w', 'n', 'o', 'n', 'e', 0 }, wsz[] = { 'w', 's', 'z', 0 };
	r = RegCreateKeyExA(root, "Software\\K98RegV\\.oex\\OpenWithProgIDs", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &disp);
	fprintf(g, "%s: RegCreateKeyExA -> %ld disp %lu\n", rootname, r, disp);
	if (r)
		return;
#define T(label, call, nm) do { SetLastError(0); r = call; fprintf(g, "  %-34s -> %ld (lasterr %lu)\n", label, r, GetLastError()); readback(k, nm); } while (0)
	T("SetA REG_NONE NULL,0", RegSetValueExA(k, "none_null", 0, REG_NONE, NULL, 0), "none_null");
	T("SetA REG_NONE ptr,0", RegSetValueExA(k, "none_ptr", 0, REG_NONE, d, 0), "none_ptr");
	T("SetA REG_NONE ptr,1", RegSetValueExA(k, "none_1", 0, REG_NONE, d, 1), "none_1");
	T("SetA REG_SZ NULL,0", RegSetValueExA(k, "sz_null", 0, REG_SZ, NULL, 0), "sz_null");
	T("SetA REG_SZ \"\",1", RegSetValueExA(k, "sz_empty", 0, REG_SZ, (const BYTE*) "", 1), "sz_empty");
	T("SetA REG_BINARY NULL,0", RegSetValueExA(k, "bin_null", 0, REG_BINARY, NULL, 0), "bin_null");
	T("SetW REG_NONE NULL,0", RegSetValueExW(k, wnone, 0, REG_NONE, NULL, 0), "wnone");
	T("SetW REG_SZ L\"\",2", RegSetValueExW(k, wsz, 0, REG_SZ, (const BYTE*) L"", 2), "wsz");
	for (i = 0 ; ; i++)
	{
		nl = sizeof(name); dl = 0; type = 0xffff;
		r = RegEnumValueA(k, i, name, &nl, NULL, &type, NULL, &dl);
		if (r)
			break;
		fprintf(g, "  enum %lu: %s type %lu len %lu\n", i, name, type, dl);
	}
	fprintf(g, "  enum end -> %ld\n", r);
	RegCloseKey(k);
	RegDeleteKeyA(root, "Software\\K98RegV\\.oex\\OpenWithProgIDs");
	RegDeleteKeyA(root, "Software\\K98RegV\\.oex");
	RegDeleteKeyA(root, "Software\\K98RegV");
}

int main(void)
{
	char log[MAX_PATH], *s;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98regv.log");
	g = fopen(log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98regv version %08lx\n", GetVersion());
	test(HKEY_CURRENT_USER, "HKCU");
	test(HKEY_LOCAL_MACHINE, "HKLM");
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
