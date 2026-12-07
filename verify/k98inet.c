/*
 *  k98inet - WININET's InternetGetConnectedState and InternetCheckConnectionA as Windows 98 SE answers (GPL v2).
 *  Windows 95's WININET (Internet Explorer 3) lacks both; Inno Setup 4 and 5 import them, so their setups cannot
 *  start on 95. Prints the return value, last error and flags for: the connected state (with a NULL pointer too),
 *  and a connection check of reachable, closed and unresolvable hosts, with and without FLAG_ICC_FORCE_CONNECTION,
 *  for a NULL URL and malformed URLs.
 *    k98inet [host:port of a reachable web server] [noforce]      (log k98inet.log beside the EXE)
 *  On Windows 98 SE with KernelEx 4.5.2, FLAG_ICC_FORCE_CONNECTION faults inside KERNEL32: "noforce" skips it.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98inet.exe k98inet.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define FLAG_ICC_FORCE_CONNECTION 1

typedef BOOL (WINAPI* GETCONNECTED)(LPDWORD, DWORD);
typedef BOOL (WINAPI* CHECKCONN)(LPCSTR, DWORD, DWORD);

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s, url[200];
	FILE* g;
	HMODULE h;
	GETCONNECTED gcs;
	CHECKCONN icc;
	DWORD fl;
	BOOL r;
	int i;
	const char* host = argc > 1 ? argv[1] : "10.0.2.2:8098";
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98inet.log");
	g = fopen(log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98inet version %08lx\n", GetVersion());
	h = LoadLibraryA("WININET.DLL");
	gcs = h ? (GETCONNECTED) GetProcAddress(h, "InternetGetConnectedState") : NULL;
	icc = h ? (CHECKCONN) GetProcAddress(h, "InternetCheckConnectionA") : NULL;
	fprintf(g, "wininet %s, InternetGetConnectedState %s, InternetCheckConnectionA %s\n", h ? "loaded" : "missing",
		gcs ? "found" : "missing", icc ? "found" : "missing");
	if (gcs)
	{
		fl = 0xdeadbeef; SetLastError(0xdead);
		r = gcs(&fl, 0);
		fprintf(g, "GetConnectedState -> %d flags %08lx err %lx\n", r, fl, GetLastError());
		fl = 0xdeadbeef; SetLastError(0xdead);
		r = gcs(&fl, 1);
		fprintf(g, "GetConnectedState reserved=1 -> %d flags %08lx err %lx\n", r, fl, GetLastError());
		SetLastError(0xdead);
		r = gcs(NULL, 0);
		fprintf(g, "GetConnectedState NULL -> %d err %lx\n", r, GetLastError());
	}
	if (icc)
	{
		static const char* const urls[] = { "http://%s/", "http://%s/nothere.htm", "http://127.0.0.1:9/",
			"http://10.0.2.2:1/", "http://no-such-host.invalid/", "%s", "ftp://%s/", "not a url", "",
			"http://", "https://%s/" };
		static const DWORD flags[] = { 0, FLAG_ICC_FORCE_CONNECTION };
		int f, nf = argc > 2 && !strcmp(argv[2], "noforce") ? 1 : 2;
		for (i = 0; i < (int) (sizeof urls / sizeof urls[0]); i++)
			for (f = 0; f < nf; f++)
			{
				DWORD t = GetTickCount();
				sprintf(url, urls[i], host);
				SetLastError(0xdead);
				r = icc(url, flags[f], 0);
				fprintf(g, "CheckConnection \"%s\" flags %lx -> %d err %lu (%lu ms)\n", url, flags[f], r, GetLastError(),
					(GetTickCount() - t) / 1000 * 1000);
			}
		SetLastError(0xdead);
		r = icc(NULL, 0, 0);
		fprintf(g, "CheckConnection NULL flags 0 -> %d err %lu\n", r, GetLastError());
		if (nf > 1)
		{
			SetLastError(0xdead);
			r = icc(NULL, FLAG_ICC_FORCE_CONNECTION, 0);
			fprintf(g, "CheckConnection NULL force -> %d err %lu\n", r, GetLastError());
		}
		SetLastError(0xdead);
		sprintf(url, "http://%s/", host);
		r = icc(url, 2, 0);
		fprintf(g, "CheckConnection flags 2 -> %d err %lu\n", r, GetLastError());
		SetLastError(0xdead);
		r = icc(url, 0, 5);
		fprintf(g, "CheckConnection reserved 5 -> %d err %lu\n", r, GetLastError());
	}
	fclose(g);
	return 0;
}
