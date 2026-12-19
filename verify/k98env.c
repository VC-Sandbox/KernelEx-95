/*
 *  k98env - ExpandEnvironmentStringsA/W as Windows 98 SE answers (GPL v2): size queries (NULL buffer, size 0),
 *  buffers too small by 0/1/2/several, exact, larger; unknown variables, lone and doubled '%', empty input, NULL
 *  source; the return value, last error and buffer contents (Firefox 8 asks for the size with a NULL buffer).
 *    k98env           (log k98env.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98env.exe k98env.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;

static void hexa(const char* b, int n)
{
	int i;
	for (i = 0; i < n; i++) fprintf(g, "%02x", (unsigned char) b[i]);
}

static void testA(const char* src, int nul, DWORD size)
{
	char buf[300];
	DWORD r, e;
	memset(buf, 'Z', sizeof buf);
	SetLastError(0xdead);
	r = ExpandEnvironmentStringsA(src, nul ? NULL : buf, size);
	e = GetLastError();
	fprintf(g, "A \"%s\" %s size %lu -> %lu err %lx buf ", src ? src : "(null)", nul ? "NULL" : "buf", size, r, e);
	if (!nul) hexa(buf, size + 2 < 40 ? size + 2 : 40);
	fprintf(g, "\n");
}

static void testW(const char* srcA, int nul, DWORD size)
{
	WCHAR src[100], buf[300];
	DWORD r, e;
	MultiByteToWideChar(CP_ACP, 0, srcA, -1, src, 100);
	memset(buf, 'Z', sizeof buf);
	SetLastError(0xdead);
	r = ExpandEnvironmentStringsW(src, nul ? NULL : buf, size);
	e = GetLastError();
	fprintf(g, "W \"%s\" %s size %lu -> %lu err %lx buf ", srcA, nul ? "NULL" : "buf", size, r, e);
	if (!nul) hexa((char*) buf, (size + 2 < 20 ? size + 2 : 20) * 2);
	fprintf(g, "\n");
}

int main(void)
{
	char log[MAX_PATH], *s;
	static const char* srcs[] = { "abc", "%KEXA%", "x%KEXA%y", "%KEXNONE%", "a%b", "%%", "%", "", "%KEXA%%KEXB%",
		"%KEXEMPTY%z" };
	int i, k;
	DWORD n;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98env.log");
	g = fopen(log, "w");
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98env version %08lx\n", GetVersion());
	SetEnvironmentVariableA("KEXA", "0123456789");
	SetEnvironmentVariableA("KEXB", "ab");
	SetEnvironmentVariableA("KEXEMPTY", "");
	for (i = 0; i < (int) (sizeof srcs / sizeof srcs[0]); i++) {
		testA(srcs[i], 1, 0);
		testA(srcs[i], 1, 100);
		n = ExpandEnvironmentStringsA(srcs[i], NULL, 0);
		if (!n) n = ExpandEnvironmentStringsA(srcs[i], (char[300]){0}, 300);
		for (k = 0; k <= (int) n + 2; k++) testA(srcs[i], 0, k);
		testW(srcs[i], 1, 0);
		testW(srcs[i], 1, 100);
		for (k = 0; k <= (int) n + 2; k++) testW(srcs[i], 0, k);
	}
	testA(NULL, 1, 0);
	/* NULL source with a buffer: 98 expands the bytes at address 0 (machine-dependent content, so only the result
	 * and the last error are printed; NULLSRC) */
	{
		static char nb[400];
		DWORD r, e;
		SetLastError(0);
		r = ExpandEnvironmentStringsA(NULL, nb, 300);
		e = GetLastError();
		fprintf(g, "A (null) buf size 300 -> %lu err %lx\n", r, e);
		SetLastError(0);
		r = ExpandEnvironmentStringsA(NULL, nb, 0);
		e = GetLastError();
		fprintf(g, "A (null) buf size 0 -> %lu err %lx\n", r, e);
	}
	fprintf(g, "end\n");
	fclose(g);
	return 0;
}
