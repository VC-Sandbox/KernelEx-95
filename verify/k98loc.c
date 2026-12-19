/*
 *  k98loc - the locale data (GPL v2): which locales the system knows and everything GetLocaleInfo and the format
 *  functions answer for them. Windows 98 SE's LOCALE.NLS (174,996 bytes) has locales Windows 95's (134,022 bytes)
 *  lacks - Hindi 0439 is measured (IsValidLocale(0439, LCID_INSTALLED) 0 on 95, 1 on 98) - and more strings.
 *  This is the data collection for KernelEx's own locale overrides on Windows 95 (inventory item LOCALES): run on
 *  stock 98 SE and on 95 (with and without KernelEx) and diff k98loc.log.
 *  1. IsValidLocale(LCID_SUPPORTED / LCID_INSTALLED) for every LCID with language 01h-7Fh and sublanguage 00h-1Fh
 *     (only LCIDs where either is TRUE are printed), and EnumSystemLocalesA's two lists.
 *     Each locale below is dumped by a child process of its own ("k98loc child LCID"); LOCALE_FONTSIGNATURE
 *     is printed in hex.
 *  2. For every such LCID and for LCID 0439, 0441 (Swahili), 043E (Malay), 042F (Macedonian), 0456 (Galician)...
 *     (the probable 98-only ones): GetLocaleInfoA and GetLocaleInfoW with LOCALE_NOUSEROVERRIDE for every
 *     LCTYPE 1-1100h that answers (value in quotes / hex for W), then GetDateFormatA (short, long), GetTimeFormatA,
 *     GetNumberFormatA and GetCurrencyFormatA of fixed values.
 *    k98loc          (log k98loc.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98loc.exe k98loc.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static FILE* g;

static BOOL CALLBACK enum_loc(LPSTR s)
{
	fprintf(g, " %s", s);
	return TRUE;
}

static void dump(LCID lc)
{
	char a[512];
	WCHAR w[512];
	SYSTEMTIME st;
	LCTYPE t;
	int r, i;
	memset(&st, 0, sizeof(st));
	st.wYear = 2000;
	st.wMonth = 2;
	st.wDay = 29;
	st.wDayOfWeek = 2;
	st.wHour = 13;
	st.wMinute = 5;
	st.wSecond = 9;
	fprintf(g, "locale %04lx valid sup %d inst %d\n", lc, IsValidLocale(lc, LCID_SUPPORTED),
		IsValidLocale(lc, LCID_INSTALLED));
	for (t = 1; t <= 0x1100; t++) {
		a[0] = 0;
		r = GetLocaleInfoA(lc, t | LOCALE_NOUSEROVERRIDE, a, sizeof(a));
		if (r > 0 && t == LOCALE_FONTSIGNATURE) {
			/* binary: every byte in hex (a string would stop at the first zero byte) */
			fprintf(g, " %04lx %03lx A %d hex", lc, t, r);
			for (i = 0; i < r && i < (int) sizeof(a); i++)
				fprintf(g, " %02x", (unsigned char) a[i]);
			fprintf(g, "\n");
		} else if (r > 0)
			fprintf(g, " %04lx %03lx A %d '%s'\n", lc, t, r, a);
		w[0] = 0;
		r = GetLocaleInfoW(lc, t | LOCALE_NOUSEROVERRIDE, w, 512);
		if (r > 0) {
			fprintf(g, " %04lx %03lx W %d", lc, t, r);
			for (i = 0; i < r - 1 && i < 80; i++)
				fprintf(g, " %04x", w[i]);
			fprintf(g, "\n");
		}
	}
	r = GetDateFormatA(lc, LOCALE_NOUSEROVERRIDE | DATE_SHORTDATE, &st, NULL, a, sizeof(a));
	fprintf(g, " %04lx date short %d '%s'\n", lc, r, r ? a : "");
	r = GetDateFormatA(lc, LOCALE_NOUSEROVERRIDE | DATE_LONGDATE, &st, NULL, a, sizeof(a));
	fprintf(g, " %04lx date long %d '%s'\n", lc, r, r ? a : "");
	r = GetTimeFormatA(lc, LOCALE_NOUSEROVERRIDE, &st, NULL, a, sizeof(a));
	fprintf(g, " %04lx time %d '%s'\n", lc, r, r ? a : "");
	r = GetNumberFormatA(lc, LOCALE_NOUSEROVERRIDE, "-1234567.891", NULL, a, sizeof(a));
	fprintf(g, " %04lx number %d '%s'\n", lc, r, r ? a : "");
	r = GetCurrencyFormatA(lc, LOCALE_NOUSEROVERRIDE, "-1234567.891", NULL, a, sizeof(a));
	fprintf(g, " %04lx currency %d '%s'\n", lc, r, r ? a : "");
	fflush(g);
}

/* each locale is dumped by a child process of its own: on 95 and 98 SE alike GetLocaleInfoA stopped answering for
 * every locale not dumped yet after some 40 of them in one process (parity run 1), which made later locales look
 * empty */
static void dump_in_child(const char* exe, const char* log, LCID lc)
{
	char cmd[MAX_PATH + 40];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	sprintf(cmd, "\"%s\" child %04lx", exe, lc);
	if (CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
		WaitForSingleObject(pi.hProcess, 600000);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	} else {
		g = fopen(log, "a");
		if (g) {
			fprintf(g, "locale %04lx: child not started, error %lu\n", lc, GetLastError());
			fclose(g);
		}
	}
}

int main(int argc, char** argv)
{
	static const LCID extra[] = { 0x0439, 0x0441, 0x043e, 0x083e, 0x042f, 0x0456, 0x0457, 0x0443, 0x0843, 0x0444,
		0x042b, 0x0437, 0x0447, 0x0449, 0x044a, 0x044b, 0x044e, 0x0446, 0x0440, 0x0450, 0x045a, 0x0465 };
	static BYTE seen[0x8000];
	char log[MAX_PATH], *s;
	unsigned lang, sub, i;
	char exe[MAX_PATH];
	GetModuleFileNameA(0, exe, MAX_PATH);
	strcpy(log, exe);
	s = strrchr(log, '\\');
	strcpy(s + 1, "k98loc.log");
	if (argc == 3 && !strcmp(argv[1], "child")) {
		g = fopen(log, "a");
		if (!g)
			return 1;
		dump(strtoul(argv[2], NULL, 16));
		fclose(g);
		return 0;
	}
	g = fopen(log, "w");
	if (!g)
		return 1;
	fprintf(g, "k98loc version %08lx system LCID %04lx user LCID %04lx ACP %u\n", GetVersion(),
		GetSystemDefaultLCID(), GetUserDefaultLCID(), GetACP());
	fprintf(g, "EnumSystemLocalesA installed:");
	EnumSystemLocalesA(enum_loc, LCID_INSTALLED);
	fprintf(g, "\nEnumSystemLocalesA supported:");
	EnumSystemLocalesA(enum_loc, LCID_SUPPORTED);
	fprintf(g, "\n");
	for (lang = 1; lang < 0x80; lang++)
		for (sub = 0; sub < 0x20; sub++) {
			LCID lc = MAKELCID(MAKELANGID(lang, sub), SORT_DEFAULT);
			BOOL sup = IsValidLocale(lc, LCID_SUPPORTED), inst = IsValidLocale(lc, LCID_INSTALLED);
			if (sup || inst) {
				fprintf(g, "valid %04lx sup %d inst %d\n", lc, sup, inst);
				seen[lc] = 1;
			}
		}
	for (i = 0; i < sizeof(extra) / sizeof(extra[0]); i++)
		seen[extra[i]] = 1;
	fclose(g);
	for (i = 0; i < 0x8000; i++)
		if (seen[i])
			dump_in_child(exe, log, i);
	g = fopen(log, "a");
	if (!g)
		return 1;
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
