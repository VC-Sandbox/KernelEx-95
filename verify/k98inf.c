/*
 *  k98inf - INF lines and directory IDs (GPL v2): which lines have a key, lines of one value, %dirid% before and after
 *  SetupSetDirectoryId, last errors. Run "k98inf <full path of k98inf.inf>"; log C:\\K98INF.LOG, for a diff of a 98
 *  and a 95 log (SETUPAPI 5.00.1671.1 of Windows 98 SE: the same with KernelEx on and off). SetupSetDirectoryId(h, 0,
 *  NULL) is left out: Windows 98 SE's SETUPAPI stops there with an assertion box.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98inf.exe k98inf.c -lsetupapi
 */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
static FILE* f; static HINF h;
static void dump(const char* s)
{
	INFCONTEXT x; BOOL r; char b[600]; int k; DWORD n;
	SetLastError(0xdead); n = SetupGetLineCountA(h, s); fprintf(f, "[%s] %ld err %lx\n", s, n, GetLastError());
	SetLastError(0xdead); r = SetupFindFirstLineA(h, s, NULL, &x); fprintf(f, " first %d err %lx\n", r, GetLastError());
	while (r)
	{
		fprintf(f, "  n=%lu", SetupGetFieldCount(&x));
		for (k = 0; k <= 7; k++) { b[0] = 0; if (SetupGetStringFieldA(&x, k, b, sizeof(b), &n)) fprintf(f, " %d<%s>", k, b); }
		fprintf(f, "\n"); SetLastError(0xdead); r = SetupFindNextLine(&x, &x); if (!r || GetLastError()) fprintf(f, "  next %d err %lx\n", r, GetLastError());
	}
}
static void find(const char* s, const char* k)
{
	INFCONTEXT x; char b[100] = ""; BOOL r; SetLastError(0xdead); r = SetupFindFirstLineA(h, s, k, &x); fprintf(f, "find [%s] <%s> %d err %lx", s, k, r, GetLastError());
	if (r) { SetupGetStringFieldA(&x, 1, b, 100, NULL); fprintf(f, " 1<%s>", b); SetLastError(0xdead); r = SetupFindNextMatchLineA(&x, k, &x); fprintf(f, " nextmatch %d err %lx", r, GetLastError()); }
	fprintf(f, "\n");
}
static void setid(DWORD id, const char* p) { BOOL r; SetLastError(0xdead); r = SetupSetDirectoryIdA(h, id, p); fprintf(f, "setid %lu %s: %d err %lx\n", id, p ? p : "NULL", r, GetLastError()); }
int main(int c, char** v)
{
	UINT e; f = fopen("C:\\K98INF.LOG", "w"); setvbuf(f, NULL, _IONBF, 0); h = SetupOpenInfFileA(v[1], NULL, INF_STYLE_WIN4, &e); fprintf(f, "open %d %lx\n", h != INVALID_HANDLE_VALUE, h != INVALID_HANDLE_VALUE ? 0 : GetLastError());
	dump("K"); find("K", "a"); find("K", "b"); find("K", "a,b"); find("K", "q=r"); find("K", "none"); find("None", "a"); find("K", "");
	dump("D"); dump("E");
	find("F1", "f.txt"); find("F1", "F.TXT"); find("F3", "x y"); dump("F1"); dump("F3");
	{ INFCONTEXT x, y; char b[100]; DWORD n; BOOL r; static const char* k[] = { NULL, "", "a", "f.txt" }; int i;
	  SetLastError(0xdead); r = SetupGetLineByIndexA(h, "K", 1, &x); fprintf(f, "byindex %d err %lx\n", r, GetLastError());
	  for (i = 0; i < 4; i++) { SetupGetLineByIndexA(h, "K", 0, &x); SetLastError(0xdead); r = SetupFindNextMatchLineA(&x, k[i], &y); fprintf(f, "next <%s> %d err %lx line %d\n", k[i] ? k[i] : "NULL", r, GetLastError(), r ? (int) y.Line : -1); }
	  SetLastError(0xdead); r = SetupGetLineTextA(NULL, h, "F1", "f.txt", b, 100, &n); fprintf(f, "text %d err %lx <%s>\n", r, GetLastError(), r ? b : "");
	  SetLastError(0xdead); r = SetupGetLineTextA(NULL, h, "K", "", b, 100, &n); fprintf(f, "text %d err %lx <%s>\n", r, GetLastError(), r ? b : ""); }
	setid(50001, "C:\\"); dump("D"); dump("E"); setid(50001, "C:\\TD\\"); dump("D"); setid(50001, "C:\\TWO"); setid(50002, "\\rel"); dump("D"); dump("E"); setid(50001, NULL); dump("D"); setid(50003, NULL); setid(24, "C:\\Q"); setid(0x10000, "C:\\Q"); dump("D");
	SetLastError(0xdead); SetupGetLineCountA(NULL, "K"); fprintf(f, "count NULL err %lx\n", GetLastError());
	fclose(f); return 0;
}
