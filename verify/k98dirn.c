/*
 *  k98dirn - folders listed as DIRNUL= in WININIT.INI, removed at the next start (GPL v2). Inventory item DIRNUL.
 *  Windows 98's WININIT removes them; Windows 95's leaves them. KernelEx-95 removes the ones its programs wrote at
 *  the next start (apilibs/kexbases/k95/k95_dirnul.c records them when the program ends, core/dirnul95.cpp removes
 *  them in MPREXE). This probe is such a program:
 *    k98dirn setup     makes C:\K98DIRN\... and writes the [rename] lines below into a new WININIT.INI
 *                      (refuses when WININIT.INI exists: restart first)
 *    (restart)
 *    k98dirn report    prints which folders remain - diff 98 SE against 95 with KernelEx; with KernelEx disabled
 *                      for K98DIRN.EXE, 95 keeps every folder (95's own behaviour for its own programs)
 *    k98dirn clean     removes what is left
 *  Cases (in this order in WININIT.INI): E empty; F holding a file nobody deletes; G holding a file deleted by a NUL=
 *  line before it (NSIS's order); N\SUB then N (child first); R then R\SUB (parent first); RO a read-only empty
 *  folder; "Long Folder" by its long name; "Long Folder2" by its short name; MISSING (not there); lc written as
 *  "dirnul=" in lower case.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98dirn.exe k98dirn.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define ROOT "C:\\K98DIRN"

static const char* const dirs[] = { ROOT, ROOT "\\E", ROOT "\\F", ROOT "\\G", ROOT "\\N", ROOT "\\N\\SUB", ROOT "\\R",
	ROOT "\\R\\SUB", ROOT "\\RO", ROOT "\\Long Folder", ROOT "\\Long Folder2", ROOT "\\LC" };

static void wininit(char* p)
{
	GetWindowsDirectoryA(p, MAX_PATH - 13);
	if (p[strlen(p) - 1] != '\\')
		strcat(p, "\\");
	strcat(p, "WININIT.INI");
}

static int setup(void)
{
	char path[MAX_PATH], shortname[MAX_PATH], text[2048];
	FILE* f;
	int i;
	wininit(path);
	if (GetFileAttributesA(path) != (DWORD) -1)
	{
		printf("WININIT.INI exists (%s): restart first\n", path);
		return 1;
	}
	for (i = 0; i < (int) (sizeof(dirs) / sizeof(dirs[0])); i++)
		CreateDirectoryA(dirs[i], NULL);
	f = fopen(ROOT "\\F\\f.txt", "w"); if (f) { fputs("stays\n", f); fclose(f); }
	f = fopen(ROOT "\\G\\g.txt", "w"); if (f) { fputs("deleted by NUL=\n", f); fclose(f); }
	SetFileAttributesA(ROOT "\\RO", FILE_ATTRIBUTE_READONLY);
	if (!GetShortPathNameA(ROOT "\\Long Folder2", shortname, sizeof(shortname)))
		strcpy(shortname, ROOT "\\LONGFO~2");
	sprintf(text, "[rename]\r\n"
		"DIRNUL=" ROOT "\\E\r\n"
		"DIRNUL=" ROOT "\\F\r\n"
		"NUL=" ROOT "\\G\\G.TXT\r\n"
		"DIRNUL=" ROOT "\\G\r\n"
		"DIRNUL=" ROOT "\\N\\SUB\r\n"
		"DIRNUL=" ROOT "\\N\r\n"
		"DIRNUL=" ROOT "\\R\r\n"
		"DIRNUL=" ROOT "\\R\\SUB\r\n"
		"DIRNUL=" ROOT "\\RO\r\n"
		"DIRNUL=" ROOT "\\Long Folder\r\n"
		"DIRNUL=%s\r\n"
		"DIRNUL=" ROOT "\\MISSING\r\n"
		"dirnul=c:\\k98dirn\\lc\r\n", shortname);
	f = fopen(path, "wb");
	if (!f)
	{
		printf("cannot write %s\n", path);
		return 1;
	}
	fputs(text, f);
	fclose(f);
	printf("written %s:\n%s", path, text);
	return 0;
}

static void report(void)
{
	char path[MAX_PATH];
	HKEY k;
	int i;
	printf("k98dirn version %08lx\n", GetVersion());
	for (i = 0; i < (int) (sizeof(dirs) / sizeof(dirs[0])); i++)
	{
		DWORD a = GetFileAttributesA(dirs[i]);
		printf("[dir] %-28s %s", dirs[i], a == (DWORD) -1 ? "gone" : "exists");
		if (a != (DWORD) -1)
			printf(" (attributes %02lx)", a);
		printf("\n");
	}
	printf("[file] F\\f.txt %s, G\\g.txt %s\n", GetFileAttributesA(ROOT "\\F\\f.txt") == (DWORD) -1 ? "gone" : "exists",
		GetFileAttributesA(ROOT "\\G\\g.txt") == (DWORD) -1 ? "gone" : "exists");
	wininit(path);
	printf("[wininit] WININIT.INI %s\n", GetFileAttributesA(path) == (DWORD) -1 ? "gone" : "still there");
	/* informational: KernelEx-95's records (none on 98, none once processed) */
	if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\KernelEx\\Dirnul95", 0, KEY_READ, &k))
	{
		DWORD n = 0;
		RegQueryInfoKeyA(k, NULL, NULL, NULL, NULL, NULL, NULL, &n, NULL, NULL, NULL, NULL);
		printf("[info] KernelEx Dirnul95 records left: %lu\n", n);
		RegCloseKey(k);
	}
}

static void clean(void)
{
	int i;
	SetFileAttributesA(ROOT "\\RO", FILE_ATTRIBUTE_NORMAL);
	DeleteFileA(ROOT "\\F\\f.txt");
	DeleteFileA(ROOT "\\G\\g.txt");
	for (i = (int) (sizeof(dirs) / sizeof(dirs[0])) - 1; i >= 0; i--)
		RemoveDirectoryA(dirs[i]);
	printf("clean: %s\n", GetFileAttributesA(ROOT) == (DWORD) -1 ? "done" : "C:\\K98DIRN remains");
}

int main(int argc, char** argv)
{
	if (argc > 1 && !strcmp(argv[1], "setup"))
		return setup();
	if (argc > 1 && !strcmp(argv[1], "clean"))
	{
		clean();
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "report"))
	{
		report();
		return 0;
	}
	printf("k98dirn setup | report | clean\n");
	return 1;
}
