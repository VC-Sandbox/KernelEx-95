/*
 *  k98verr - the Windows version values of HKLM\Software\Microsoft\Windows\CurrentVersion as a program reads them
 *  (GPL v2). VERREG: on Windows 98 SE every program reads 98's values; KernelEx 95 gives programs in a Windows 98 (or
 *  later) mode 98 SE's values for VersionNumber, Version, SubVersionNumber and ProductName, and leaves the default
 *  and Windows 95 modes (and programs KernelEx does not run) 95's.
 *  Run it once per KernelEx mode (default, Windows 98 SE, Windows 2000) on 98 SE and on 95 and diff the logs:
 *    98 SE, any mode, and 95 in the 98 SE/2000 modes: the same lines except GetVersion's mode line;
 *    95 in default/95 mode: 95's own values (4.00.1111 ...).
 *  Prints GetVersion; for each value: RegQueryValueExA (buffer, no buffer, a buffer one byte short, NULL length),
 *  RegQueryValueExW, RegQueryMultipleValuesA; RegEnumValueA/W over the key for these names (name, type, length, data,
 *  and a one-byte-short data buffer); a second handle opened as "SOFTWARE\MICROSOFT\WINDOWS\CURRENTVERSION";
 *  a control key HKCU\Software\K98VerR with values of the same names, which must read back unchanged.
 *    k98verr                    (log k98verr.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98verr.exe k98verr.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static const char* names[] = { "VersionNumber", "Version", "SubVersionNumber", "ProductName" };
#define NNAMES 4

static void show(const BYTE* d, DWORD n)
{
	DWORD i;
	fputc('"', g);
	for (i = 0 ; i < n && i < 64 ; i++)
		if (d[i] >= 32 && d[i] < 127)
			fputc(d[i], g);
		else
			fprintf(g, "\\x%02x", d[i]);
	fputc('"', g);
}

static void showw(const WCHAR* d, DWORD bytes)
{
	DWORD i;
	fputc('"', g);
	for (i = 0 ; i < bytes / 2 && i < 64 ; i++)
		if (d[i] >= 32 && d[i] < 127)
			fputc((char) d[i], g);
		else
			fprintf(g, "\\u%04x", d[i]);
	fputc('"', g);
}

static void query(HKEY k, const char* tag, const char* name)
{
	BYTE buf[256];
	WCHAR wbuf[128], wn[64];
	DWORD type, len, need;
	LONG r;

	memset(buf, 0xcc, sizeof(buf));
	type = 0xffff; len = sizeof(buf);
	r = RegQueryValueExA(k, name, NULL, &type, buf, &len);
	fprintf(g, "%s %s: QueryA -> %ld type %lu len %lu data ", tag, name, r, type, len);
	if (r == ERROR_SUCCESS)
		show(buf, len);
	fputc('\n', g);
	need = len;

	type = 0xffff; len = 77;
	r = RegQueryValueExA(k, name, NULL, &type, NULL, &len);
	fprintf(g, "%s %s: QueryA(no buf) -> %ld type %lu len %lu\n", tag, name, r, type, len);

	if (need > 1 && need < sizeof(buf))
	{
		memset(buf, 0xcc, sizeof(buf));
		type = 0xffff; len = need - 1;
		r = RegQueryValueExA(k, name, NULL, &type, buf, &len);
		fprintf(g, "%s %s: QueryA(len-1) -> %ld type %lu len %lu first byte %02x\n", tag, name, r, type, len, buf[0]);
	}

	type = 0xffff;
	r = RegQueryValueExA(k, name, NULL, &type, NULL, NULL);
	fprintf(g, "%s %s: QueryA(no len) -> %ld type %lu\n", tag, name, r, type);

	MultiByteToWideChar(CP_ACP, 0, name, -1, wn, 64);
	memset(wbuf, 0xcc, sizeof(wbuf));
	type = 0xffff; len = sizeof(wbuf);
	r = RegQueryValueExW(k, wn, NULL, &type, (BYTE*) wbuf, &len);
	fprintf(g, "%s %s: QueryW -> %ld type %lu len %lu data ", tag, name, r, type, len);
	if (r == ERROR_SUCCESS)
		showw(wbuf, len);
	fputc('\n', g);
}

static void multi(HKEY k, const char* tag)
{
	VALENTA v[NNAMES];
	char buf[512];
	DWORD i, total = sizeof(buf);
	LONG r;
	for (i = 0 ; i < NNAMES ; i++)
		v[i].ve_valuename = (LPSTR) names[i];
	r = RegQueryMultipleValuesA(k, v, NNAMES, buf, &total);
	fprintf(g, "%s QueryMultipleA -> %ld total %lu\n", tag, r, total);
	if (r == ERROR_SUCCESS)
		for (i = 0 ; i < NNAMES ; i++)
		{
			fprintf(g, "%s   %s type %lu len %lu data ", tag, names[i], v[i].ve_type, v[i].ve_valuelen);
			show((BYTE*) v[i].ve_valueptr, v[i].ve_valuelen);
			fputc('\n', g);
		}
	total = 4;
	r = RegQueryMultipleValuesA(k, v, NNAMES, buf, &total);
	fprintf(g, "%s QueryMultipleA(small) -> %ld total %lu\n", tag, r, total);
}

static int ours(const char* n)
{
	int i;
	for (i = 0 ; i < NNAMES ; i++)
		if (!lstrcmpiA(n, names[i]))
			return 1;
	return 0;
}

static void enumerate(HKEY k, const char* tag)
{
	char name[256];
	BYTE buf[256];
	WCHAR wname[256], wbuf[128];
	DWORD i, n, type, len;
	LONG r;
	for (i = 0 ; ; i++)
	{
		n = sizeof(name); len = sizeof(buf); type = 0xffff;
		memset(buf, 0xcc, sizeof(buf));
		r = RegEnumValueA(k, i, name, &n, NULL, &type, buf, &len);
		if (r == ERROR_NO_MORE_ITEMS)
			break;
		if (r != ERROR_SUCCESS && r != ERROR_MORE_DATA)
		{
			fprintf(g, "%s EnumA %lu -> %ld\n", tag, i, r);
			break;
		}
		if (!ours(name))
			continue;
		fprintf(g, "%s EnumA %s -> %ld type %lu len %lu namelen %lu data ", tag, name, r, type, len, n);
		show(buf, len);
		fputc('\n', g);
		if (len > 1)
		{
			DWORD want = len;
			n = sizeof(name); len = want - 1; type = 0xffff;
			r = RegEnumValueA(k, i, name, &n, NULL, &type, buf, &len);
			fprintf(g, "%s EnumA(len-1) %s -> %ld type %lu len %lu\n", tag, name, r, type, len);
		}
		n = sizeof(name); len = 77; type = 0xffff;
		r = RegEnumValueA(k, i, name, &n, NULL, &type, NULL, &len);
		fprintf(g, "%s EnumA(no buf) %s -> %ld type %lu len %lu\n", tag, name, r, type, len);
		n = 256; len = sizeof(wbuf); type = 0xffff;
		r = RegEnumValueW(k, i, wname, &n, NULL, &type, (BYTE*) wbuf, &len);
		fprintf(g, "%s EnumW %s -> %ld type %lu len %lu data ", tag, name, r, type, len);
		if (r == ERROR_SUCCESS)
			showw(wbuf, len);
		fputc('\n', g);
	}
}

static void whole(HKEY k, const char* tag)
{
	int i;
	for (i = 0 ; i < NNAMES ; i++)
		query(k, tag, names[i]);
	multi(k, tag);
	enumerate(k, tag);
}

int main(int argc, char** argv)
{
	char path[MAX_PATH], *p;
	HKEY k;
	DWORD v, disp;
	OSVERSIONINFOA vi;
	LONG r;

	GetModuleFileNameA(NULL, path, MAX_PATH);
	p = strrchr(path, '\\');
	strcpy(p ? p + 1 : path, "k98verr.log");
	g = fopen(path, "w");
	if (!g)
		return 1;

	v = GetVersion();
	vi.dwOSVersionInfoSize = sizeof(vi);
	GetVersionExA(&vi);
	fprintf(g, "mode: GetVersion %08lx GetVersionEx %lu.%lu.%lu \"%s\"\n", v, vi.dwMajorVersion, vi.dwMinorVersion,
		vi.dwBuildNumber & 0xffff, vi.szCSDVersion);

	r = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion", 0, KEY_READ, &k);
	fprintf(g, "open CurrentVersion -> %ld\n", r);
	if (r == ERROR_SUCCESS)
	{
		whole(k, "[cv]");
		RegCloseKey(k);
	}
	r = RegOpenKeyA(HKEY_LOCAL_MACHINE, "SOFTWARE\\MICROSOFT\\WINDOWS\\CURRENTVERSION", &k);
	fprintf(g, "open CURRENTVERSION (RegOpenKeyA) -> %ld\n", r);
	if (r == ERROR_SUCCESS)
	{
		query(k, "[cv2]", "VersionNumber");
		RegCloseKey(k);
	}
	/* through a parent handle: open Windows, then CurrentVersion relative to it */
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows", 0, KEY_READ, &k) == ERROR_SUCCESS)
	{
		HKEY c;
		r = RegOpenKeyExA(k, "CurrentVersion", 0, KEY_READ, &c);
		fprintf(g, "open Windows\\CurrentVersion -> %ld\n", r);
		if (r == ERROR_SUCCESS)
		{
			query(c, "[cv3]", "Version");
			RegCloseKey(c);
		}
		RegCloseKey(k);
	}

	/* control: the same names elsewhere are read as stored */
	r = RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\K98VerR", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &disp);
	fprintf(g, "create control -> %ld\n", r);
	if (r == ERROR_SUCCESS)
	{
		int i;
		for (i = 0 ; i < NNAMES ; i++)
			RegSetValueExA(k, names[i], 0, REG_SZ, (const BYTE*) "control", 8);
		whole(k, "[ctl]");
		RegCloseKey(k);
		RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\K98VerR");
	}
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
