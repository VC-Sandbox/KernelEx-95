/*
 *  k98fver - what GetFileVersionInfo tells about KERNEL32.DLL (GPL v2). Setups (IExpress packages: Windows Media Player 9)
 *  read the version stored in the file instead of asking GetVersionEx. Logs, for A and W: the fixed version numbers and
 *  the version strings of KERNEL32.DLL under several names, of two other files, of a copy of KERNEL32.DLL elsewhere and
 *  with a buffer that is too small, and GetVersionEx beside them. Run it in every compatibility mode: with a mode set
 *  KERNEL32.DLL has that mode's version, without one everything is as Windows says.
 *    k98fver [log file]          (default k98fver.log in the current folder)
 *  Build: i686-w64-mingw32-gcc -Os -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -Wl,--major-os-version,4
 *         -Wl,--disable-dynamicbase -o K98FVER.EXE k98fver.c -lversion
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE *g;

static void strings(const char *what, void *d, DWORD size)
{
	static const char *names[] = { "FileVersion", "ProductVersion", "OriginalFilename" };
	WORD *t; UINT l; char q[80]; char *s; int i;
	if (!VerQueryValueA(d, "\\VarFileInfo\\Translation", (void**) &t, &l) || l < 4) { fprintf(g, "%s no translation\n", what); return; }
	for (i = 0; i < 3; i++)
	{
		sprintf(q, "\\StringFileInfo\\%04x%04x\\%s", t[0], t[1], names[i]);
		if (VerQueryValueA(d, q, (void**) &s, &l))
			fprintf(g, "%s %s=\"%s\" len %u in block %d\n", what, names[i], s, l, (char*) s >= (char*) d && (char*) s < (char*) d + size);
		else
			fprintf(g, "%s %s missing\n", what, names[i]);
	}
}

static void fixed(const char *what, VS_FIXEDFILEINFO *f)
{
	fprintf(g, "%s file %u.%u.%u.%u product %u.%u.%u.%u os %lx\n", what, HIWORD(f->dwFileVersionMS), LOWORD(f->dwFileVersionMS),
		HIWORD(f->dwFileVersionLS), LOWORD(f->dwFileVersionLS), HIWORD(f->dwProductVersionMS), LOWORD(f->dwProductVersionMS),
		HIWORD(f->dwProductVersionLS), LOWORD(f->dwProductVersionLS), f->dwFileOS);
}

static void one(const char *label, const char *name)
{
	static BYTE d[32768]; WCHAR w[MAX_PATH], *ws; char t[80]; DWORD h = 0, n, e; UINT l; VS_FIXEDFILEINFO *f; BOOL r; WORD *tr;
	SetLastError(0xBEEF); n = GetFileVersionInfoSizeA(name, &h); e = GetLastError();
	fprintf(g, "%s A size %lu err %lx\n", label, n, n ? 0 : e);
	if (n && n <= sizeof(d))
	{
		memset(d, 0xCC, sizeof(d)); SetLastError(0xBEEF); r = GetFileVersionInfoA(name, 0, n, d); e = GetLastError();
		sprintf(t, "%s A", label);
		fprintf(g, "%s ret %d err %lx past end %02x\n", t, r, e, d[n]);
		if (r && VerQueryValueA(d, "\\", (void**) &f, &l)) fixed(t, f);
		if (r) strings(t, d, n);
		memset(d, 0xCC, sizeof(d)); SetLastError(0xBEEF); r = GetFileVersionInfoA(name, 0, 60, d); e = GetLastError();
		fprintf(g, "%s 60 bytes ret %d err %lx after %02x\n", t, r, r ? 0 : e, d[60]);
	}
	MultiByteToWideChar(CP_ACP, 0, name, -1, w, MAX_PATH);
	n = GetFileVersionInfoSizeW(w, &h);
	if (n && n <= sizeof(d) && GetFileVersionInfoW(w, 0, n, d))
	{
		sprintf(t, "%s W", label);
		if (VerQueryValueW(d, L"\\", (void**) &f, &l)) fixed(t, f);
		if (VerQueryValueW(d, L"\\VarFileInfo\\Translation", (void**) &tr, &l))
		{
			WCHAR q[80]; char a[80];
			sprintf(a, "\\StringFileInfo\\%04x%04x\\FileVersion", tr[0], tr[1]); MultiByteToWideChar(CP_ACP, 0, a, -1, q, 80);
			if (VerQueryValueW(d, q, (void**) &ws, &l)) { WideCharToMultiByte(CP_ACP, 0, ws, -1, a, 80, NULL, NULL); fprintf(g, "%s FileVersion=\"%s\"\n", t, a); }
		}
	}
	else fprintf(g, "%s W size %lu\n", label, n);
}

int main(int argc, char **argv)
{
	char sys[MAX_PATH], p[MAX_PATH], q[MAX_PATH]; OSVERSIONINFOA v; HMODULE m; DWORD t0; int i; void *a;
	g = fopen(argc > 1 ? argv[1] : "k98fver.log", "w"); if (!g) return 1;
	v.dwOSVersionInfoSize = sizeof(v); GetVersionExA(&v);
	fprintf(g, "GetVersionEx %lu.%lu build %lu platform %lu\n", v.dwMajorVersion, v.dwMinorVersion, LOWORD(v.dwBuildNumber), v.dwPlatformId);
	GetSystemDirectoryA(sys, MAX_PATH);
	sprintf(p, "%s\\KERNEL32.DLL", sys); one("full", p);
	sprintf(p, "%s\\kernel32.dll", sys); one("lower", p);
	sprintf(p, "%s\\.\\Kernel32.dll", sys); one("dots", p);
	sprintf(p, "\\\\?\\%s\\KERNEL32.DLL", sys); one("prefix", p);
	one("bare", "kernel32.dll"); one("no extension", "kernel32");
	sprintf(p, "%s\\USER32.DLL", sys); one("user32", p);
	sprintf(p, "%s\\GDI32.DLL", sys); one("gdi32", p);
	sprintf(p, "%s\\KERNEL32.DLL", sys); GetTempPathA(MAX_PATH, q); strcat(q, "KERNEL32.DLL");
	if (CopyFileA(p, q, FALSE)) { one("copy", q); DeleteFileA(q); }
	one("missing", "C:\\NOSUCH\\KERNEL32.DLL");
	m = LoadLibraryA("VERSION.DLL"); a = (void*) GetProcAddress(m, "GetFileVersionInfoA");
	fprintf(g, "GetProcAddress gives the import: %d\n", a == (void*) GetFileVersionInfoA);
	t0 = GetTickCount(); for (i = 0; i < 100; i++) { DWORD h; GetFileVersionInfoSizeA(p, &h); GetFileVersionInfoA(p, 0, sizeof(q), q); }
	fprintf(g, "TIME %lu ms for 100\n", GetTickCount() - t0);
	fprintf(g, "end\n"); fclose(g); return 0;
}
