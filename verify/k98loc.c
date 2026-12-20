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
 *  Parity round 4: 98 SE answered nothing for any locale of a primary language from 11h up, although each ran in a
 *  child process of its own (and 95 likewise for all of them but Russian 0419), while 0807, 1407, ... (languages
 *  below 11h) answered in children started after those - so the order of the children is not it. Range mode looks
 *  for the cause:
 *    k98loc range LO HI   (hex primary languages, e.g. "range 11 1f"; log k98loc.log beside the EXE, new)
 *  one fresh process for the range: the registry under HKLM\System\CurrentControlSet\Control\Nls (values and
 *  subkeys, two levels), the *.NLS files of the system folder with their sizes, then for the range's first valid
 *  locale and for 0409 as control "why" lines (GetLocaleInfoA of a few LCTYPEs with and without
 *  LOCALE_NOUSEROVERRIDE, each with its last error, IsValidLocale), the same after Sleep(3000), the same in a child
 *  started with CREATE_NEW_PROCESS_GROUP and in one with CREATE_NEW_CONSOLE ("k98loc why LCID TAG"), then every
 *  valid locale of the range dumped in this one process as above (each preceded by a "why" line), and finally the
 *  first locale's "why" once more (whether the dumps changed anything). run.sh has a row per range.
 *  Parity round 11: whether LCID_INSTALLED follows the names under HKLM\System\CurrentControlSet\Control\Nls\Locale
 *  (98 SE's has a name for every locale it calls installed but Finnish 040B and Icelandic 040F; 95's leaves Polish,
 *  Czech, Russian, ... empty, and EnumSystemLocalesA's installed list follows the names on both systems):
 *    k98loc instreg   (log k98loc.log beside the EXE, new)
 *  prints IsValidLocale(LCID_INSTALLED) and the value of 0405, 0415, 040F, 040B, 0409, then empties the values of
 *  Czech 0405 and Polish 0415 and gives Icelandic 040F's value the name "Test", asks again (this process and a child
 *  process, "k98loc instq"), and puts every value back as it was (also asked once more afterwards).
 *  Parity round 12: Windows 95 and 98 SE keep their locale nodes, code page nodes and per-locale sort tables in one
 *  system-wide NLS heap that never shrinks (95: 16 KB, 98 SE: 32 KB). IsValidLocale(LCID_INSTALLED) builds the
 *  sort table (1 KB for a locale with sort exceptions: Danish, Finnish, Icelandic, Norwegian, Spanish, Swedish, ...)
 *  and GetLocaleInfoA needs the node; when the heap is full the first fails (0) and the second answers nothing, and
 *  IsValidLocale falls back to the Nls\Locale registry names. The main mode above asks every LCID and so fills it.
 *  Heap mode asks a few locales before and after that, and must be the FIRST program run after a fresh boot:
 *    k98loc heap      (log k98loc.log beside the EXE, new)
 *    k98loc heap cp   (the same after loading the 20 code pages of k98cpt; on a second fresh boot)
 *  prints for 040B 040F 0414 041D 0406 040A 0415 0405 0419 0411 0412 0413 042F 0C1A 041F 0401: IsValidLocale
 *  (LCID_INSTALLED, LCID_SUPPORTED) and GetLocaleInfoA(LOCALE_SENGLANGUAGE) with its last error - first in this
 *  process, then in a child process, then after this process asked every LCID as the main mode does, then in a
 *  child again ("k98loc heapq TAG"); the two "after-all" passes also print 0810 0C0C 0416 0418 041B 0421 042D 0436,
 *  which nothing asked before the scan, so they show where the scan filled the heap.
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

/* ---- parity round 4: range mode ---- */

static void why(LCID lc, const char* tag)
{
	static const LCTYPE types[] = { LOCALE_SLANGUAGE, LOCALE_SENGLANGUAGE, LOCALE_SABBREVLANGNAME,
		LOCALE_IDEFAULTANSICODEPAGE, LOCALE_IDEFAULTCODEPAGE, LOCALE_SDECIMAL, LOCALE_SSHORTDATE };
	char a[256];
	unsigned i, o;
	fprintf(g, "why %04lx %s: valid sup %d inst %d", lc, tag, IsValidLocale(lc, LCID_SUPPORTED),
		IsValidLocale(lc, LCID_INSTALLED));
	for (o = 0; o < 2; o++)
		for (i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
			int r;
			a[0] = 0;
			SetLastError(0x12345678);
			r = GetLocaleInfoA(lc, types[i] | (o ? 0 : LOCALE_NOUSEROVERRIDE), a, sizeof(a));
			fprintf(g, " | %s%lx %d e%lx '%s'", o ? "" : "N", types[i], r, r ? 0 : GetLastError(), r ? a : "");
		}
	/* the size query (no buffer) */
	SetLastError(0x12345678);
	i = GetLocaleInfoA(lc, LOCALE_SLANGUAGE | LOCALE_NOUSEROVERRIDE, NULL, 0);
	fprintf(g, " | size %u e%lx\n", i, i ? 0 : GetLastError());
	fflush(g);
}

static void regdump(HKEY root, const char* path, int depth)
{
	HKEY k;
	char name[256], sub[512];
	BYTE data[512];
	DWORD i, nn, nd, type;
	LONG r = RegOpenKeyExA(root, path, 0, KEY_READ, &k);
	if (r != ERROR_SUCCESS) {
		fprintf(g, "reg %s: open %ld\n", path, r);
		return;
	}
	for (i = 0 ; ; i++) {
		nn = sizeof(name);
		nd = sizeof(data);
		r = RegEnumValueA(k, i, name, &nn, NULL, &type, data, &nd);
		if (r == ERROR_MORE_DATA) {                 /* a long value: name it, go on with the next */
			fprintf(g, "reg %s value %lu: more than %u bytes\n", path, i, (unsigned) sizeof(data));
			continue;
		}
		if (r != ERROR_SUCCESS)
			break;
		fprintf(g, "reg %s [%s] type %lu", path, name, type);
		if (type == REG_SZ || type == REG_EXPAND_SZ)
			fprintf(g, " '%.*s'", (int) (nd ? nd - 1 : 0), (char*) data);
		else {
			DWORD j;
			for (j = 0 ; j < nd && j < 32 ; j++)
				fprintf(g, " %02x", data[j]);
		}
		fprintf(g, "\n");
	}
	for (i = 0 ; depth > 0 ; i++) {
		if (RegEnumKeyA(k, i, name, sizeof(name)) != ERROR_SUCCESS)
			break;
		sprintf(sub, "%s\\%s", path, name);
		regdump(root, sub, depth - 1);
	}
	RegCloseKey(k);
}

static void nlsfiles(void)
{
	char dir[MAX_PATH], pat[MAX_PATH + 8];
	WIN32_FIND_DATAA fd;
	HANDLE h;
	GetSystemDirectoryA(dir, MAX_PATH);
	sprintf(pat, "%s\\*.NLS", dir);
	h = FindFirstFileA(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) {
		fprintf(g, "nls files: none (%lu)\n", GetLastError());
		return;
	}
	do
		fprintf(g, "nls file %s %lu\n", fd.cFileName, fd.nFileSizeLow);
	while (FindNextFileA(h, &fd));
	FindClose(h);
}

static void why_in_child(const char* exe, const char* log, LCID lc, DWORD flags, const char* tag)
{
	char cmd[MAX_PATH + 40];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	BOOL ok;
	DWORD e;
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	sprintf(cmd, "\"%s\" why %04lx %s", exe, lc, tag);
	fclose(g);                                  /* the child appends to the same log */
	ok = CreateProcessA(exe, cmd, NULL, NULL, FALSE, flags, NULL, NULL, &si, &pi);
	e = GetLastError();
	if (ok) {
		WaitForSingleObject(pi.hProcess, 120000);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	}
	g = fopen(log, "a");
	if (g && !ok)
		fprintf(g, "why %04lx %s: child not started, error %lu\n", lc, tag, e);
}

static int range_mode(const char* exe, const char* log, unsigned lo, unsigned hi)
{
	unsigned lang, sub;
	LCID first = 0;
	g = fopen(log, "w");
	if (!g)
		return 1;
	fprintf(g, "k98loc range %02x-%02x version %08lx system LCID %04lx user LCID %04lx ACP %u\n", lo, hi, GetVersion(),
		GetSystemDefaultLCID(), GetUserDefaultLCID(), GetACP());
	regdump(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\Nls", 2);
	nlsfiles();
	for (lang = lo; lang <= hi && !first; lang++)
		for (sub = 1; sub < 0x20 && !first; sub++) {               /* a specific locale, not the neutral one */
			LCID lc = MAKELCID(MAKELANGID(lang, sub), SORT_DEFAULT);
			if (IsValidLocale(lc, LCID_SUPPORTED) || IsValidLocale(lc, LCID_INSTALLED))
				first = lc;
		}
	if (!first) {
		fprintf(g, "no valid locale in the range\ndone\n");
		fclose(g);
		return 0;
	}
	/* the first calls of a fresh process */
	why(first, "fresh");
	why(0x0409, "control");
	Sleep(3000);
	why(first, "after Sleep(3000)");
	why_in_child(exe, log, first, CREATE_NEW_PROCESS_GROUP, "group");
	if (!g)
		return 1;
	why_in_child(exe, log, first, CREATE_NEW_CONSOLE, "console");
	if (!g)
		return 1;
	for (lang = lo; lang <= hi; lang++)
		for (sub = 0; sub < 0x20; sub++) {
			LCID lc = MAKELCID(MAKELANGID(lang, sub), SORT_DEFAULT);
			if (IsValidLocale(lc, LCID_SUPPORTED) || IsValidLocale(lc, LCID_INSTALLED)) {
				why(lc, "range");
				dump(lc);
			}
		}
	why(first, "after the dumps");
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}

/* round 11: LCID_INSTALLED against the Nls\Locale names */
static const LCID ir_lcids[] = { 0x0405, 0x0415, 0x040f, 0x040b, 0x0409 };
#define IR_N (sizeof(ir_lcids) / sizeof(ir_lcids[0]))
static int ir_in_list;
static LCID ir_want;

static BOOL CALLBACK ir_enum(LPSTR s)
{
	if (strtoul(s, NULL, 16) == ir_want)
		ir_in_list = 1;
	return TRUE;
}

static void ir_query(const char* tag)
{
	unsigned i;
	HKEY k;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\Nls\\Locale", 0, KEY_READ, &k))
		k = NULL;
	for (i = 0; i < IR_N; i++) {
		char name[16], data[128];
		DWORD type = 0, cb = sizeof(data);
		LONG r = -1;
		sprintf(name, "%08lX", ir_lcids[i]);
		data[0] = 0;
		if (k)
			r = RegQueryValueExA(k, name, NULL, &type, (BYTE*) data, &cb);
		ir_in_list = 0;
		ir_want = ir_lcids[i];
		EnumSystemLocalesA(ir_enum, LCID_INSTALLED);
		fprintf(g, "instreg %s %04lx: inst %d sup %d listed %d value %ld type %lu '%s'\n", tag, ir_lcids[i],
			IsValidLocale(ir_lcids[i], LCID_INSTALLED), IsValidLocale(ir_lcids[i], LCID_SUPPORTED), ir_in_list, r,
			type, r ? "" : data);
	}
	if (k)
		RegCloseKey(k);
}

static void ir_child(const char* exe, const char* log, const char* tag)
{
	char cmd[MAX_PATH + 40];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	sprintf(cmd, "\"%s\" instq %s", exe, tag);
	fclose(g);
	if (CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
		WaitForSingleObject(pi.hProcess, 120000);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	}
	g = fopen(log, "a");
	if (!g)
		g = stderr;
}

static int instreg_mode(const char* exe, const char* log)
{
	static const struct { LCID lc; const char* set; } ch[] = { { 0x0405, "" }, { 0x0415, "" }, { 0x040f, "Test" } };
	char old[3][128];
	DWORD oldcb[3], oldtype[3];
	LONG oldr[3];
	HKEY k;
	unsigned i;
	g = fopen(log, "w");
	if (!g)
		return 1;
	fprintf(g, "k98loc instreg version %08lx\n", GetVersion());
	ir_query("before");
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\Nls\\Locale", 0,
			KEY_READ | KEY_SET_VALUE, &k)) {
		fprintf(g, "instreg: the key does not open for writing\ndone\n");
		fclose(g);
		return 0;
	}
	for (i = 0; i < 3; i++) {
		char name[16];
		sprintf(name, "%08lX", ch[i].lc);
		oldcb[i] = sizeof(old[i]);
		oldr[i] = RegQueryValueExA(k, name, NULL, &oldtype[i], (BYTE*) old[i], &oldcb[i]);
		/* only a value read back whole (or absent) is changed, so the restore below cannot lose it */
		if (oldr[i] && oldr[i] != ERROR_FILE_NOT_FOUND) {
			fprintf(g, "instreg set %04lx: not changed, query -> %ld\n", ch[i].lc, oldr[i]);
			continue;
		}
		fprintf(g, "instreg set %04lx '%s' -> %ld\n", ch[i].lc, ch[i].set,
			RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) ch[i].set, (DWORD) strlen(ch[i].set) + 1));
	}
	ir_query("changed");
	ir_child(exe, log, "changed-child");
	for (i = 0; i < 3; i++) {
		char name[16];
		sprintf(name, "%08lX", ch[i].lc);
		if (oldr[i] && oldr[i] != ERROR_FILE_NOT_FOUND)
			continue;
		if (!oldr[i])
			fprintf(g, "instreg restore %04lx -> %ld\n", ch[i].lc,
				RegSetValueExA(k, name, 0, oldtype[i], (const BYTE*) old[i], oldcb[i]));
		else
			fprintf(g, "instreg restore %04lx: delete -> %ld\n", ch[i].lc, RegDeleteValueA(k, name));
	}
	RegCloseKey(k);
	ir_query("restored");
	ir_child(exe, log, "restored-child");
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}

/* round 12: the shared NLS heap */
static const LCID hp_lcids[] = { 0x040b, 0x040f, 0x0414, 0x041d, 0x0406, 0x040a, 0x0415, 0x0405, 0x0419, 0x0411,
	0x0412, 0x0413, 0x042f, 0x0c1a, 0x041f, 0x0401 };

/* asked only after the whole scan (the scan reaches them late, so they show where the heap ran out) */
static const LCID hp_late[] = { 0x0810, 0x0c0c, 0x0416, 0x0418, 0x041b, 0x0421, 0x042d, 0x0436 };

static void hp_list(const char* tag, const LCID* l, unsigned n)
{
	unsigned i;
	for (i = 0; i < n; i++) {
		LCID lc = l[i];
		BOOL inst = IsValidLocale(lc, LCID_INSTALLED), sup = IsValidLocale(lc, LCID_SUPPORTED);
		char a[128];
		int r;
		DWORD e;
		a[0] = 0;
		SetLastError(0xdead);
		r = GetLocaleInfoA(lc, LOCALE_SENGLANGUAGE | LOCALE_NOUSEROVERRIDE, a, sizeof(a));
		e = GetLastError();
		fprintf(g, "heap %s %04lx: inst %d sup %d info %d e%lu '%s'\n", tag, lc, inst, sup, r, r ? 0 : e, r ? a : "");
	}
	fflush(g);
}

static void hp_query(const char* tag)
{
	hp_list(tag, hp_lcids, sizeof(hp_lcids) / sizeof(hp_lcids[0]));
	if (!strncmp(tag, "after-all", 9))
		hp_list(tag, hp_late, sizeof(hp_late) / sizeof(hp_late[0]));
}

static void hp_child(const char* exe, const char* log, const char* tag)
{
	char cmd[MAX_PATH + 40];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	sprintf(cmd, "\"%s\" heapq %s", exe, tag);
	fclose(g);
	if (CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
		WaitForSingleObject(pi.hProcess, 120000);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	}
	g = fopen(log, "a");
	if (!g)
		g = stderr;
}

static int heap_mode(const char* exe, const char* log, BOOL cps)
{
	static const UINT cpl[] = { 437, 737, 775, 850, 852, 855, 857, 866, 869, 1250, 1251, 1252, 1253, 1254, 1257,
		20866, 28591, 28592, 28595, 28597 };
	unsigned lang, sub, i;
	g = fopen(log, "w");
	if (!g)
		return 1;
	fprintf(g, "k98loc heap%s version %08lx system LCID %04lx ACP %u OEMCP %u\n", cps ? " cp" : "", GetVersion(),
		GetSystemDefaultLCID(), GetACP(), GetOEMCP());
	if (cps)
		for (i = 0; i < sizeof(cpl) / sizeof(cpl[0]); i++) {
			WCHAR w[4];
			fprintf(g, "heap cp %u: valid %d mb %d\n", cpl[i], IsValidCodePage(cpl[i]),
				MultiByteToWideChar(cpl[i], 0, "A", 1, w, 4));
		}
	hp_query("first");
	hp_child(exe, log, "first-child");
	for (lang = 1; lang < 0x80; lang++)
		for (sub = 0; sub < 0x20; sub++) {
			LCID lc = MAKELCID(MAKELANGID(lang, sub), SORT_DEFAULT);
			IsValidLocale(lc, LCID_SUPPORTED);
			IsValidLocale(lc, LCID_INSTALLED);
		}
	hp_query("after-all");
	hp_child(exe, log, "after-all-child");
	fprintf(g, "done\n");
	fclose(g);
	return 0;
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
	if (argc == 4 && !strcmp(argv[1], "range"))
		return range_mode(exe, log, strtoul(argv[2], NULL, 16), strtoul(argv[3], NULL, 16));
	if (argc == 4 && !strcmp(argv[1], "why")) {
		g = fopen(log, "a");
		if (!g)
			return 1;
		why(strtoul(argv[2], NULL, 16), argv[3]);
		fclose(g);
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "instreg"))
		return instreg_mode(exe, log);
	if (argc == 3 && !strcmp(argv[1], "instq")) {
		g = fopen(log, "a");
		if (!g)
			return 1;
		ir_query(argv[2]);
		fclose(g);
		return 0;
	}
	if ((argc == 2 || argc == 3) && !strcmp(argv[1], "heap"))
		return heap_mode(exe, log, argc == 3 && !strcmp(argv[2], "cp"));
	if (argc == 3 && !strcmp(argv[1], "heapq")) {
		g = fopen(log, "a");
		if (!g)
			return 1;
		hp_query(argv[2]);
		fclose(g);
		return 0;
	}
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
