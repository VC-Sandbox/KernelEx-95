/*
 *  k98rkey - registry key names with extra backslashes and other odd spellings, as Windows 98 SE takes them (GPL v2).
 *  Office 2003's speech module opens "...\CTF\Sapilayr\" (backslash at the end).
 *
 *    k98rkey           (log k98rkey.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98rkey.exe k98rkey.c -ladvapi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define BASE "Software\\K98RKEY"
static FILE* f;

/* which key is it: the value "id" the program stored there */
static const char* which(HKEY k)
{
	static char v[40];
	DWORD n = sizeof(v), t;
	strcpy(v, "no id");
	RegQueryValueExA(k, "id", NULL, &t, (BYTE*) v, &n);
	return v;
}

static void show(const char* s)
{
	fputc('"', f);
	for ( ; *s ; s++)
		fputc(*s, f);
	fputs("\" ", f);
}

static void subkeys(HKEY k, const char* what)
{
	char n[260];
	DWORD i;
	fprintf(f, "  subkeys of %s:", what);
	for (i = 0 ; RegEnumKeyA(k, i, n, sizeof(n)) == ERROR_SUCCESS ; i++)
		fprintf(f, " [%s]", n);
	fputc('\n', f);
}

static void setid(const char* key, const char* id)
{
	HKEY k;
	DWORD d;
	if (RegCreateKeyExA(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &d) == ERROR_SUCCESS)
	{
		RegSetValueExA(k, "id", 0, REG_SZ, (const BYTE*) id, lstrlenA(id) + 1);
		RegCloseKey(k);
	}
}

static void clean(void)
{
	static const char* const all[] = { "\\L", "\\A\\L", "\\A\\B\\C", "\\A\\B", "\\A\\N1", "\\A\\N2", "\\A\\N3", "\\A\\N4", "\\A\\D1", "\\A\\D2", "\\A\\D3", "\\A", "" };
	char s[200];
	int i;
	for (i = 0 ; i < (int) (sizeof(all) / sizeof(all[0])) ; i++)
	{
		wsprintfA(s, "%s%s", BASE, all[i]);
		RegDeleteKeyA(HKEY_CURRENT_USER, s);
	}
}

int main(void)
{
	static const char* const names[] = { "A", "A\\", "A\\\\", "A\\\\\\", "\\A", "\\\\A", "\\", "\\\\", "", "A\\B", "A\\B\\", "A\\\\B", "\\A\\B\\", "A\\B\\\\",
			"A\\/B", "A/B", "A ", " A", "A\\ B", "X", "X\\", "A\\X\\", "L", "L\\", "A\\L", "A\\L\\", "L\\\\", "\\L\\" };
	static const char* const roots[] = { "SOFTWARE", "SOFTWARE\\", "\\SOFTWARE", "SOFTWARE\\\\K98RKEY\\", "" , "\\" };
	char path[MAX_PATH], *p, s[200], v[100];
	HKEY base, k;
	DWORD d;
	LONG r, n;
	int i;
	GetModuleFileNameA(NULL, path, MAX_PATH);
	p = strrchr(path, '\\');
	strcpy(p ? p + 1 : path, "k98rkey.log");
	if (!(f = fopen(path, "w")))
		return 1;
	clean();
	setid(BASE, "base"); setid(BASE "\\A", "A"); setid(BASE "\\A\\B", "A-B"); setid(BASE "\\A\\B\\C", "A-B-C");
	setid(BASE "\\L", "leaf"); setid(BASE "\\A\\L", "A-leaf");        /* no subkeys: Windows 95 finds these only without the backslash */
	wsprintfA(s, "%s", BASE);
	RegOpenKeyExA(HKEY_CURRENT_USER, s, 0, KEY_ALL_ACCESS, &base);
	for (i = 0 ; i < (int) (sizeof(names) / sizeof(names[0])) ; i++)
	{
		k = (HKEY) 0x1234;
		r = RegOpenKeyExA(base, names[i], 0, KEY_READ, &k);
		fprintf(f, "RegOpenKeyExA ");
		show(names[i]);
		fprintf(f, "= %ld %s%s", r, r ? "" : which(k), r ? k == (HKEY) 0x1234 ? "handle untouched" : k ? "handle set" : "handle NULL" : "");
		if (!r)
			RegCloseKey(k);
		r = RegOpenKeyA(base, names[i], &k);
		fprintf(f, "; RegOpenKeyA %ld %s", r, r ? "" : which(k));
		if (!r)
			RegCloseKey(k);
		n = sizeof(v);
		r = RegQueryValueA(base, names[i], v, &n);
		fprintf(f, "; RegQueryValueA %ld\n", r);
	}
	for (i = 0 ; i < (int) (sizeof(roots) / sizeof(roots[0])) ; i++)
	{
		r = RegOpenKeyExA(HKEY_CURRENT_USER, roots[i], 0, KEY_READ, &k);
		fprintf(f, "HKCU ");
		show(roots[i]);
		fprintf(f, "= %ld %s\n", r, r ? "" : which(k));
		if (!r)
			RegCloseKey(k);
	}
	{
		static const char* const mk[] = { "A\\N1\\", "A\\\\N2", "\\A\\N3", "A\\N4\\\\", "A\\", "L\\", "A\\L\\", "\\", "" };
		for (i = 0 ; i < (int) (sizeof(mk) / sizeof(mk[0])) ; i++)
		{
			d = 0;
			r = RegCreateKeyExA(base, mk[i], 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &d);
			fprintf(f, "RegCreateKeyExA ");
			show(mk[i]);
			fprintf(f, "= %ld disposition %lu\n", r, r ? 0 : d);
			if (!r)
				RegCloseKey(k);
		}
		if (!RegOpenKeyExA(base, "A", 0, KEY_READ, &k))
		{
			subkeys(k, "A");
			RegCloseKey(k);
		}
		subkeys(base, "base");
	}
	setid(BASE "\\A\\D1", "D1"); setid(BASE "\\A\\D2", "D2"); setid(BASE "\\A\\D3", "D3");
	{
		static const char* const del[] = { "A\\D1\\", "A\\\\D2", "\\A\\D3" };
		for (i = 0 ; i < 3 ; i++)
		{
			fprintf(f, "RegDeleteKeyA ");
			show(del[i]);
			fprintf(f, "= %ld\n", RegDeleteKeyA(base, del[i]));
		}
	}
	/* the old functions with a subkey name */
	r = RegSetValueA(base, "L\\", REG_SZ, "new", 3);
	n = sizeof(v);
	strcpy(v, "?");
	fprintf(f, "RegSetValueA \"L\\\" = %ld", r);
	r = RegQueryValueA(base, "L", v, &n);
	fprintf(f, ", RegQueryValueA \"L\" = %ld \"%s\"", r, v);
	n = sizeof(v);
	strcpy(v, "?");
	r = RegQueryValueA(base, "L\\", v, &n);
	fprintf(f, ", \"L\\\" = %ld \"%s\"\n", r, v);
	r = RegCreateKeyA(base, "L\\", &k);
	fprintf(f, "RegCreateKeyA \"L\\\" = %ld %s\n", r, r ? "" : which(k));
	if (!r)
		RegCloseKey(k);
	if (!RegOpenKeyExA(base, "L", 0, KEY_READ, &k))
	{
		subkeys(k, "L");
		RegCloseKey(k);
	}
	RegCloseKey(base);
	clean();
	fclose(f);
	return 0;
}
