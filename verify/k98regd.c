/*
 *  k98regd - typed default (unnamed) registry values as Windows 98 SE answers (GPL v2).
 *  Windows 95 keeps only a string as a key's default value and refuses RegSetValueEx with an empty name and another
 *  type (error 87; Real Alternative 2.0.1's setup stops there); 98 stores it. KernelEx-95 emulates it
 *  (apilibs/kexbases/k95/k95_regdef.c). For the default value written with REG_DWORD, REG_BINARY, REG_EXPAND_SZ,
 *  REG_MULTI_SZ, REG_NONE (with and without data), REG_DWORD_BIG_ENDIAN and an unknown type 1234h, through
 *  RegSetValueExA ("" and NULL) and RegSetValueExW, prints: the result, RegQueryValueExA/W reading it back (type,
 *  length, data; also with a short buffer and without one), RegEnumValueA/W (names, types, lengths, order among named
 *  values), RegQueryInfoKeyA (value count, longest name and data), the old RegQueryValueA, RegQueryMultipleValuesA;
 *  then what RegSetValueExA(REG_SZ), RegSetValueA and RegDeleteValueA do to a typed default; under HKEY_CURRENT_USER
 *  and HKEY_LOCAL_MACHINE, in a test key that is removed at the end.
 *    k98regd                    (log k98regd.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98regd.exe k98regd.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
static const char test_key[] = "Software\\K98RegD";

static void hex(const BYTE* p, DWORD n)
{
	DWORD i;
	for (i = 0; i < n && i < 16; i++)
		fprintf(g, " %02x", p[i]);
	if (n > 16)
		fprintf(g, " ...");
}

static void query(HKEY k)
{
	DWORD type, len, i, nl, dl;
	BYTE buf[64];
	WCHAR wbuf[32];
	char name[64], sv[64];
	LONG r, sl;
	DWORD values = 77, maxname = 77, maxdata = 77;
	static const WCHAR wempty[] = { 0 };
	VALENTA ve;
	type = 0xffff; len = sizeof(buf); memset(buf, 0xcc, sizeof(buf));
	r = RegQueryValueExA(k, "", NULL, &type, buf, &len);
	fprintf(g, "    QueryA(\"\") -> %ld type %lu len %lu data", r, type, len);
	if (!r) hex(buf, len);
	fprintf(g, "\n");
	type = 0xffff; len = sizeof(buf);
	r = RegQueryValueExA(k, NULL, NULL, &type, buf, &len);
	fprintf(g, "    QueryA(NULL) -> %ld type %lu len %lu\n", r, type, len);
	type = 0xffff; len = 77;
	r = RegQueryValueExA(k, "", NULL, &type, NULL, &len);
	fprintf(g, "    QueryA(no buffer) -> %ld type %lu len %lu\n", r, type, len);
	type = 0xffff; len = 1; memset(buf, 0xcc, sizeof(buf));
	r = RegQueryValueExA(k, "", NULL, &type, buf, &len);
	fprintf(g, "    QueryA(1 byte) -> %ld type %lu len %lu first byte %02x\n", r, type, len, buf[0]);
	type = 0xffff; len = sizeof(wbuf); memset(wbuf, 0xcc, sizeof(wbuf));
	r = RegQueryValueExW(k, wempty, NULL, &type, (BYTE*) wbuf, &len);
	fprintf(g, "    QueryW(L\"\") -> %ld type %lu len %lu data", r, type, len);
	if (!r) hex((BYTE*) wbuf, len);
	fprintf(g, "\n");
	sl = sizeof(sv); memset(sv, 0, sizeof(sv));
	r = RegQueryValueA(k, NULL, sv, &sl);
	fprintf(g, "    RegQueryValueA(NULL) -> %ld len %ld \"%s\"\n", r, sl, sv);
	memset(&ve, 0, sizeof(ve));
	ve.ve_valuename = "";
	len = sizeof(buf);
	r = RegQueryMultipleValuesA(k, &ve, 1, (LPSTR) buf, &len);
	fprintf(g, "    RegQueryMultipleValuesA(\"\") -> %ld type %lu len %lu total %lu\n", r, ve.ve_type, ve.ve_valuelen, len);
	r = RegQueryInfoKeyA(k, NULL, NULL, NULL, NULL, NULL, NULL, &values, &maxname, &maxdata, NULL, NULL);
	fprintf(g, "    RegQueryInfoKeyA -> %ld values %lu longest name %lu longest data %lu\n", r, values, maxname, maxdata);
	for (i = 0; ; i++) {
		nl = sizeof(name); dl = sizeof(buf); type = 0xffff;
		memset(name, 'x', sizeof(name));
		r = RegEnumValueA(k, i, name, &nl, NULL, &type, buf, &dl);
		if (r)
			break;
		fprintf(g, "    enumA %lu: \"%s\" namelen %lu type %lu len %lu\n", i, name, nl, type, dl);
	}
	fprintf(g, "    enumA end -> %ld\n", r);
	for (i = 0; ; i++) {
		WCHAR wn[64];
		nl = 64; dl = sizeof(buf); type = 0xffff;
		r = RegEnumValueW(k, i, wn, &nl, NULL, &type, buf, &dl);
		if (r)
			break;
		WideCharToMultiByte(CP_ACP, 0, wn, -1, name, sizeof(name), NULL, NULL);
		fprintf(g, "    enumW %lu: \"%s\" namelen %lu type %lu len %lu\n", i, name, nl, type, dl);
	}
	fprintf(g, "    enumW end -> %ld\n", r);
	/* the enumeration with a name buffer of 1 character: the default fits, others do not */
	nl = 1; dl = sizeof(buf);
	r = RegEnumValueA(k, 0, name, &nl, NULL, &type, buf, &dl);
	fprintf(g, "    enumA 0 with a 1-byte name buffer -> %ld namelen %lu\n", r, nl);
}

static HKEY fresh(HKEY root)
{
	HKEY k = NULL;
	RegDeleteKeyA(root, test_key);
	RegCreateKeyExA(root, test_key, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL);
	return k;
}

static void test(HKEY root, const char* rootname)
{
	HKEY k, sub;
	LONG r;
	static DWORD dw = 0x12345678;
	static const BYTE bin[3] = { 1, 0, 2 };
	static const char ex[] = "%windir%\\x";
	static const char multi[] = "a\0bc\0";
	static const WCHAR wempty[] = { 0 };
	static const struct { const char* what; DWORD type; const void* data; DWORD len; int nullname; } cases[] = {
		{ "REG_DWORD", REG_DWORD, &dw, 4, 0 },
		{ "REG_DWORD, NULL name", REG_DWORD, &dw, 4, 1 },
		{ "REG_BINARY 3 bytes with a 0", REG_BINARY, bin, 3, 0 },
		{ "REG_EXPAND_SZ", REG_EXPAND_SZ, ex, sizeof(ex), 0 },
		{ "REG_MULTI_SZ", REG_MULTI_SZ, multi, sizeof(multi), 0 },
		{ "REG_NONE no data", REG_NONE, NULL, 0, 0 },
		{ "REG_NONE 3 bytes", REG_NONE, bin, 3, 0 },
		{ "REG_DWORD_BIG_ENDIAN", REG_DWORD_BIG_ENDIAN, &dw, 4, 0 },
		{ "type 1234h", 0x1234, &dw, 4, 0 },
		{ "REG_SZ (string, for comparison)", REG_SZ, "str", 4, 0 },
	};
	int i;
	fprintf(g, "%s:\n", rootname);
	k = fresh(root);
	if (!k) {
		fprintf(g, "  cannot create the test key\n");
		return;
	}
	fprintf(g, "  fresh key:\n");
	query(k);
	for (i = 0; i < (int) (sizeof(cases) / sizeof(cases[0])); i++) {
		RegCloseKey(k);
		k = fresh(root);
		r = RegSetValueExA(k, cases[i].nullname ? NULL : "", 0, cases[i].type, (const BYTE*) cases[i].data, cases[i].len);
		fprintf(g, "  SetA %s -> %ld\n", cases[i].what, r);
		query(k);
	}
	/* RegSetValueExW */
	RegCloseKey(k);
	k = fresh(root);
	r = RegSetValueExW(k, wempty, 0, REG_DWORD, (const BYTE*) &dw, 4);
	fprintf(g, "  SetW REG_DWORD -> %ld\n", r);
	query(k);
	/* a string default, then a typed one: one default? where in the order? */
	RegCloseKey(k);
	k = fresh(root);
	RegSetValueExA(k, "first", 0, REG_SZ, (const BYTE*) "1", 2);
	RegSetValueExA(k, "", 0, REG_SZ, (const BYTE*) "def", 4);
	RegSetValueExA(k, "second", 0, REG_SZ, (const BYTE*) "2", 2);
	r = RegSetValueExA(k, "", 0, REG_DWORD, (const BYTE*) &dw, 4);
	fprintf(g, "  named first, string default, named second, then SetA REG_DWORD default -> %ld\n", r);
	query(k);
	r = RegSetValueExA(k, "third", 0, REG_SZ, (const BYTE*) "3", 2);
	fprintf(g, "  then named third -> %ld\n", r);
	query(k);
	r = RegSetValueExA(k, "", 0, REG_SZ, (const BYTE*) "again", 6);
	fprintf(g, "  then SetA REG_SZ default -> %ld\n", r);
	query(k);
	r = RegSetValueExA(k, "", 0, REG_BINARY, bin, 3);
	fprintf(g, "  then SetA REG_BINARY default -> %ld\n", r);
	query(k);
	r = RegSetValueA(k, NULL, REG_SZ, "old", 3);
	fprintf(g, "  then RegSetValueA(NULL, \"old\") -> %ld\n", r);
	query(k);
	r = RegSetValueExA(k, "", 0, REG_DWORD, (const BYTE*) &dw, 4);
	fprintf(g, "  then SetA REG_DWORD default -> %ld\n", r);
	r = RegDeleteValueA(k, "");
	fprintf(g, "  then RegDeleteValueA(\"\") -> %ld\n", r);
	query(k);
	r = RegDeleteValueA(k, "");
	fprintf(g, "  RegDeleteValueA(\"\") again -> %ld\n", r);
	/* a subkey with a typed default, read with the old RegQueryValueA from the parent */
	if (!RegCreateKeyExA(k, "sub", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &sub, NULL)) {
		char sv[64];
		LONG sl = sizeof(sv);
		r = RegSetValueExA(sub, "", 0, REG_DWORD, (const BYTE*) &dw, 4);
		memset(sv, 0, sizeof(sv));
		fprintf(g, "  subkey SetA REG_DWORD default -> %ld, RegQueryValueA(parent, \"sub\") -> %ld", r,
			RegQueryValueA(k, "sub", sv, &sl));
		fprintf(g, " len %ld \"%s\"\n", sl, sv);
		r = RegSetValueA(k, "sub", REG_SZ, "viaold", 6);
		fprintf(g, "  RegSetValueA(parent, \"sub\", \"viaold\") -> %ld; the subkey:\n", r);
		query(sub);
		RegCloseKey(sub);
		RegDeleteKeyA(k, "sub");
	}
	RegCloseKey(k);
	RegDeleteKeyA(root, test_key);
}

int main(void)
{
	char log[MAX_PATH], *s;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98regd.log");
	g = fopen(log, "w");
	if (!g) return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98regd version %08lx\n", GetVersion());
	test(HKEY_CURRENT_USER, "HKCU");
	test(HKEY_LOCAL_MACHINE, "HKLM");
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
