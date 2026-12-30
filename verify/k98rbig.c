/*
 *  k98rbig - keys with more than 64 KB of values (GPL v2): what Windows 98 SE answers when values are added, listed,
 *  replaced, deleted, saved and loaded, through the A and the W functions; on Windows 95 KernelEx's k95_regbig.c has to
 *  give the same. All work is done below HKLM\Software\K98RBIG and HKLM\K98RBIGL (a loaded file), which are removed.
 *  Output k98rbig.log in the current directory. "k98rbig keep" leaves the key for a look from outside.
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98rbig.exe k98rbig.c -ladvapi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)
#define ROOT "Software\\K98RBIG"
static BYTE a[32768], b[65536];
static WCHAR wb[32768];

static void fill(DWORD seed, DWORD n)
{
	DWORD i;
	for (i = 0 ; i < n ; i++)
		a[i] = (BYTE) (seed * 7 + i * 13 + (i >> 8) + n);
}
static LONG set(HKEY k, DWORD i, DWORD n)
{
	char m[32];
	wsprintfA(m, "v%04lu", i);
	fill(i, n);
	return RegSetValueExA(k, m, 0, REG_BINARY, a, n);
}
static int right(HKEY k, DWORD i, DWORD n)
{
	char m[32];
	DWORD t = 99, sz = sizeof(b);
	wsprintfA(m, "v%04lu", i);
	fill(i, n);
	return !RegQueryValueExA(k, m, NULL, &t, b, &sz) && t == REG_BINARY && sz == n && !memcmp(a, b, n);
}
static LONG del(HKEY k, DWORD i)
{
	char m[32];
	wsprintfA(m, "v%04lu", i);
	return RegDeleteValueA(k, m);
}
static LONG info(HKEY k, const char* w)
{
	DWORD s = 77, ms = 77, v = 77, mn = 77, md = 77;
	LONG r = RegQueryInfoKeyA(k, NULL, NULL, NULL, &s, &ms, NULL, &v, &mn, &md, NULL, NULL);
	P("  info %s = %ld: subkeys %lu longest %lu, values %lu longest name %lu data %lu", w, r, s, ms, v, mn, md);
	return r;
}
/* the values in RegEnumValue's order, runs of consecutive numbers put together; sorted: also as a set */
static void list(HKEY k, const char* w)
{
	static BYTE seen[10000];
	char m[300], line[4000] = "";
	DWORD i, l, t, sz, n, first = 0, last = 0, run = 0, other = 0, cnt = 0, twice = 0;
	LONG r;
	memset(seen, 0, sizeof(seen));
	for (i = 0 ; ; i++)
	{
		l = sizeof(m);
		sz = sizeof(b);
		r = RegEnumValueA(k, i, m, &l, NULL, &t, b, &sz);
		if (r)
			break;
		cnt++;
		if (l != strlen(m))
			other += 1000;
		if (m[0] == 'v' && l == 5)
		{
			n = atoi(m + 1);
			if (seen[n]++)
				twice++;
			if (run && n == last + 1)
				last = n;
			else
			{
				if (run && strlen(line) < 3900)
					sprintf(line + strlen(line), " %lu-%lu", first, last);
				first = last = n;
				run = 1;
			}
		}
		else
		{
			if (run && strlen(line) < 3900)
				sprintf(line + strlen(line), " %lu-%lu", first, last);
			run = 0;
			if (strlen(line) < 3900)
				sprintf(line + strlen(line), " \"%.30s\"(%lu,%lu)", m, t, sz);
			other++;
		}
	}
	if (run)
		sprintf(line + strlen(line), " %lu-%lu", first, last);
	P("  list %s: %lu values, %lu others, %lu twice, end %ld:%s", w, cnt, other, twice, r, line);
}
static void subs(HKEY k, const char* w)
{
	char m[300], line[2000] = "";
	DWORD i, l;
	FILETIME f;
	LONG r;
	for (i = 0 ; !(r = RegEnumKeyA(k, i, m, sizeof(m))) && i < 40 ; i++)
		sprintf(line + strlen(line), " %s", m);
	P("  subkeys %s: %lu end %ld:%s", w, i, r, line);
	line[0] = 0;
	for (i = 0 ; l = sizeof(m), !(r = RegEnumKeyExA(k, i, m, &l, NULL, NULL, NULL, &f)) && i < 40 ; i++)
		sprintf(line + strlen(line), " %s/%lu", m, l);
	P("  subkeysEx %s: %lu end %ld:%s", w, i, r, line);
}
static int all(HKEY k, DWORD from, DWORD to, DWORD n)
{
	DWORD i, bad = 0;
	for (i = from ; i < to ; i++)
		bad += !right(k, i, n);
	return bad;
}

static void wide(HKEY k)
{
	WCHAR m[300];
	DWORD i, l, t, sz, cnt = 0, s = 77, v = 77, mn = 77, md = 77;
	LONG r;
	for (i = 0 ; ; i++, cnt++)
	{
		l = 300;
		sz = sizeof(b);
		if ((r = RegEnumValueW(k, i, m, &l, NULL, &t, b, &sz)) != 0)
			break;
	}
	P("  W: RegEnumValueW %lu values, end %ld", cnt, r);
	r = RegQueryInfoKeyW(k, NULL, NULL, NULL, &s, NULL, NULL, &v, &mn, &md, NULL, NULL);
	P("  W: RegQueryInfoKeyW %ld: subkeys %lu values %lu longest name %lu data %lu", r, s, v, mn, md);
	for (i = 0, cnt = 0 ; !(r = RegEnumKeyW(k, i, m, 300)) ; i++)
		cnt++;
	P("  W: RegEnumKeyW %lu, end %ld", cnt, r);
	for (i = 0, cnt = 0 ; l = 300, !(r = RegEnumKeyExW(k, i, m, &l, NULL, NULL, NULL, NULL)) ; i++)
		cnt++;
	P("  W: RegEnumKeyExW %lu, end %ld", cnt, r);
	sz = sizeof(b);
	r = RegQueryValueExW(k, L"v0190", NULL, &t, b, &sz);
	P("  W: RegQueryValueExW v0190 %ld type %lu size %lu", r, t, sz);
	r = RegSetValueExW(k, L"wide", 0, REG_SZ, (BYTE*) L"some text", 20);
	sz = sizeof(wb);
	i = RegQueryValueExW(k, L"wide", NULL, &t, (BYTE*) wb, &sz);
	P("  W: RegSetValueExW %ld, read %ld type %lu size %lu", r, i, t, sz);
	r = RegDeleteValueW(k, L"wide");
	i = RegDeleteValueW(k, L"v0190");
	t = RegDeleteValueW(k, L"v0190");
	P("  W: RegDeleteValueW %ld %ld, again %lu", r, i, t);
	set(k, 190, 1000);
}

static void run(BOOL w)
{
	static char big[16000];
	HKEY k, s, o;
	DWORD i, n, sz, t;
	LONG r;
	VALENTA ve[3];
	char m[32];

	if (RegCreateKeyA(HKEY_LOCAL_MACHINE, ROOT, &k))
		return;
	P("[grow] 200 values of 1000 bytes, two subkeys");
	RegCreateKeyA(k, "alpha", &s); RegCloseKey(s);
	for (i = 0, r = 0 ; i < 200 && !r ; i++)
		r = set(k, i, 1000);
	RegCreateKeyA(k, "beta", &s); RegCloseKey(s);
	P("  written %lu last %ld wrong %d", i, r, all(k, 0, 200, 1000));
	info(k, "full"); list(k, "full"); subs(k, "full");
	if (w)
	{
		wide(k);
		list(k, "after W");
	}
	P("[handle] a second handle sees and changes the same");
	RegOpenKeyExA(HKEY_LOCAL_MACHINE, ROOT, 0, KEY_READ, &o);
	P("  wrong %d", all(o, 0, 200, 1000));
	RegCloseKey(o);
	P("[replace] same size, smaller, larger");
	for (i = 5 ; i < 200 ; i += 65)
		{ r = set(k, i, 1000); P("  v%04lu same %ld ok %d", i, r, right(k, i, 1000)); }
	for (i = 6 ; i < 200 ; i += 65)
		{ r = set(k, i, 10); P("  v%04lu smaller %ld ok %d", i, r, right(k, i, 10)); }
	info(k, "smaller"); list(k, "smaller");
	for (i = 7 ; i < 200 ; i += 65)
		{ r = set(k, i, 9000); P("  v%04lu larger %ld ok %d", i, r, right(k, i, 9000)); }
	info(k, "larger"); list(k, "larger");
	for (i = 5, n = 0 ; i < 200 ; i++)
		n += (i - 6) % 65 && (i - 7) % 65 && !right(k, i, 1000);
	P("  the others wrong %lu", n);
	P("[type] a value far behind changes its type");
	r = RegSetValueExA(k, "v0150", 0, REG_DWORD, (BYTE*) "abcd", 4);
	sz = sizeof(b);
	t = 99;
	i = RegQueryValueExA(k, "V0150", NULL, &t, b, &sz);
	P("  set %ld, read with other case %lu type %lu size %lu", r, i, t, sz);
	set(k, 150, 1000);
	P("[query] sizes, short buffers, missing names");
	sz = 5;
	r = RegQueryValueExA(k, "v0180", NULL, &t, b, &sz);
	P("  5 bytes: %ld size %lu", r, sz);
	sz = 0;
	r = RegQueryValueExA(k, "v0180", NULL, &t, NULL, &sz);
	P("  no buffer: %ld size %lu", r, sz);
	sz = sizeof(b);
	r = RegQueryValueExA(k, "nothing", NULL, &t, b, &sz);
	i = RegDeleteValueA(k, "nothing");
	P("  missing: %ld size %lu; delete missing %lu", r, sz, i);
	n = 3;
	sz = 5;
	r = RegEnumValueA(k, 190, m, &n, NULL, &t, b, &sz);
	P("  enum 190 short name: %ld", r);
	n = sizeof(m);
	sz = 5;
	r = RegEnumValueA(k, 190, m, &n, NULL, &t, b, &sz);
	P("  enum 190 short data: %ld size %lu", r, sz);
	n = sizeof(m);
	r = RegEnumValueA(k, 200, m, &n, NULL, NULL, NULL, NULL);
	i = RegEnumValueA(k, 0xffffffff, m, &n, NULL, NULL, NULL, NULL);
	P("  enum 200: %ld, enum -1: %ld", r, i);
	memset(ve, 0, sizeof(ve));
	ve[0].ve_valuename = "v0001"; ve[1].ve_valuename = "v0100"; ve[2].ve_valuename = "v0199";
	sz = sizeof(b);
	r = RegQueryMultipleValuesA(k, ve, 3, (char*) b, &sz);
	P("  multiple: %ld total %lu: %lu %lu %lu", r, sz, ve[0].ve_valuelen, ve[1].ve_valuelen, ve[2].ve_valuelen);
	P("[default] of a full key");
	memset(big, 'd', sizeof(big));
	big[2000] = 0;
	r = RegSetValueExA(k, "", 0, REG_SZ, (BYTE*) big, 2001);
	sz = sizeof(b);
	i = RegQueryValueExA(k, NULL, NULL, &t, b, &sz);
	P("  text %ld, read %lu type %lu size %lu", r, i, t, sz);
	big[2000] = 'd'; big[5000] = 0;
	r = RegSetValueA(k, NULL, REG_SZ, big, 5000);
	{ LONG q = sizeof(b); i = RegQueryValueA(k, NULL, (char*) b, &q); sz = q; }
	P("  RegSetValueA %ld, read %lu size %lu", r, i, sz);
	info(k, "default"); list(k, "default");
	r = RegSetValueExA(k, "", 0, REG_BINARY, (BYTE*) big, 3000);
	sz = sizeof(b);
	i = RegQueryValueExA(k, "", NULL, &t, b, &sz);
	P("  binary %ld, read %lu type %lu size %lu", r, i, t, sz);
	info(k, "binary default");
	P("  deleted %ld", RegDeleteValueA(k, ""));
	P("[delete] every third, then new ones");
	for (i = 0, n = 0 ; i < 200 ; i += 3)
		n += del(k, i) != 0;
	P("  errors %lu", n);
	info(k, "thinned"); list(k, "thinned");
	for (i = 300, n = 0 ; i < 340 ; i++)
		n += set(k, i, 1000) != 0;
	P("  errors %lu wrong %d", n, all(k, 300, 340, 1000));
	info(k, "refilled"); list(k, "refilled");
	P("[file] save, load");
	DeleteFileA(w ? "C:\\K98RBIG2.DAT" : "C:\\K98RBIG.DAT");
	RegCloseKey(k);
	RegOpenKeyA(HKEY_LOCAL_MACHINE, ROOT, &k);
	r = RegSaveKeyA(k, w ? "C:\\K98RBIG2.DAT" : "C:\\K98RBIG.DAT", NULL);
	i = RegLoadKeyA(HKEY_LOCAL_MACHINE, "K98RBIGL", w ? "C:\\K98RBIG2.DAT" : "C:\\K98RBIG.DAT");
	P("  save %ld load %lu", r, i);
	if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, "K98RBIGL", &o))
	{
		info(o, "loaded"); subs(o, "loaded");
		P("  wrong %d", all(o, 300, 340, 1000));
		RegCloseKey(o);
	}
	P("  unload %ld", RegUnLoadKeyA(HKEY_LOCAL_MACHINE, "K98RBIGL"));
	DeleteFileA(w ? "C:\\K98RBIG2.DAT" : "C:\\K98RBIG.DAT");
	P("[empty] list the first value and delete it until none is left");
	for (i = 0 ; i < 1000 ; i++)
	{
		n = sizeof(m);
		if ((r = RegEnumValueA(k, 0, m, &n, NULL, NULL, NULL, NULL)) != 0 || (r = RegDeleteValueA(k, m)) != 0)
			break;
	}
	P("  %lu deleted, end %ld", i, r);
	info(k, "empty"); subs(k, "empty");
	P("[again] small key");
	r = set(k, 1, 20);
	P("  set %ld wrong %d", r, all(k, 1, 2, 20));
	info(k, "small"); list(k, "small");
	for (i = 0 ; i < 100 ; i++)
		set(k, i, 1000);
	RegCloseKey(k);
	RegOpenKeyA(HKEY_LOCAL_MACHINE, "Software", &k);
	r = RegDeleteKeyA(k, "K98RBIG");
	i = RegOpenKeyA(k, "K98RBIG", &o);
	P("[gone] delete %ld, open %lu", r, i);
	RegCreateKeyA(k, "K98RBIG", &o);
	info(o, "new"); list(o, "new"); subs(o, "new");
	RegCloseKey(o);
	RegDeleteKeyA(k, "K98RBIG");
	RegCloseKey(k);
}

/* many small values: more pieces, one after the other and by name */
static void small(void)
{
	HKEY k;
	DWORD i, bad = 0, t0, t1;
	LONG r = 0;
	RegCreateKeyA(HKEY_LOCAL_MACHINE, ROOT, &k);
	t0 = GetTickCount();
	for (i = 0 ; i < 9000 && !r ; i++)
		r = set(k, i, 16);
	t1 = GetTickCount();
	for (i = 0 ; i < 9000 ; i++)
		bad += !right(k, i, 16);
	P("[small] 9000 values of 16 bytes: last %ld, wrong %lu", r, bad);
	info(k, "small");
	printf("write %lu ms, read %lu ms\n", t1 - t0, GetTickCount() - t1);
	RegCloseKey(k);
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, ROOT);
}

int main(int c, char** v)
{
	HKEY k;
	DWORD i;
	g = fopen("k98rbig.log", "w");
	if (!g)
		return 99;
	RegOpenKeyA(HKEY_LOCAL_MACHINE, "Software", &k);
	RegDeleteKeyA(k, "K98RBIG");
	RegCloseKey(k);
	if (c > 1 && !strcmp(v[1], "keep"))
	{
		RegCreateKeyA(HKEY_LOCAL_MACHINE, ROOT, &k);
		for (i = 0 ; i < 200 ; i++)
			set(k, i, 1000);
		RegCloseKey(k);
		return 0;
	}
	run(FALSE);
	run(TRUE);
	small();
	P("END");
	fclose(g);
	return 0;
}
