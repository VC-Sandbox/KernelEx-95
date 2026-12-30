/*
 *  k98reg64 - how much one registry key holds (GPL v2): Windows 98 SE against Windows 95. Every test works in its own
 *  key below HKLM\Software\K98REG64, reads everything back and compares it, and removes the key again. Prints the
 *  error and the total at the first refused write. Output k98reg64.log in the current directory.
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98reg64.exe k98reg64.c -ladvapi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)
#define ROOT "Software\\K98REG64"
static BYTE a[0x40000], b[0x40000];

static void fill(DWORD seed, DWORD n)
{
	DWORD i;
	for (i = 0 ; i < n ; i++)
		a[i] = (BYTE) (seed * 7 + i * 13 + (i >> 8));
}

/* count values of size bytes in one key, until refused or max */
static void many(HKEY root, const char* tag, DWORD size, DWORD max)
{
	HKEY k;
	char n[32];
	DWORD i, r = 0, bad = 0, t, sz, nv = 0, mx = 0;
	if (RegCreateKeyA(root, tag, &k))
		return;
	for (i = 0 ; i < max ; i++)
	{
		wsprintfA(n, "v%05lu", i);
		fill(i, size);
		if ((r = RegSetValueExA(k, n, 0, REG_BINARY, a, size)) != 0)
			break;
	}
	P("[many] %s: %lu values of %lu bytes written = %lu bytes; stopped by error %lu", tag, i, size, i * size, r);
	RegCloseKey(k);
	if (RegOpenKeyA(root, tag, &k))
		return;
	max = i;
	for (i = 0 ; i < max ; i++)
	{
		wsprintfA(n, "v%05lu", i);
		fill(i, size);
		sz = sizeof(b);
		if (RegQueryValueExA(k, n, NULL, &t, b, &sz) || sz != size || memcmp(a, b, size))
			bad++;
	}
	r = RegQueryInfoKeyA(k, NULL, NULL, NULL, NULL, NULL, NULL, &nv, NULL, &mx, NULL, NULL);
	P("       read back: %lu wrong; info %lu: %lu values, longest %lu", bad, r, nv, mx);
	RegCloseKey(k);
	RegDeleteKeyA(root, tag);
}

/* one value of growing size */
static void single(HKEY root, DWORD type)
{
	static const DWORD s[] = { 1024, 8192, 16000, 16300, 16383, 16384, 32000, 32767, 32768, 48000, 60000, 64000, 65000,
		65400, 65500, 65535, 65536, 70000, 100000, 131072, 200000 };
	HKEY k;
	DWORD i, r, q, t, sz;
	if (RegCreateKeyA(root, "one", &k))
		return;
	for (i = 0 ; i < sizeof(s) / sizeof(s[0]) ; i++)
	{
		if (type == REG_SZ)
		{
			memset(a, 'x', s[i]);
			a[s[i] - 1] = 0;
		}
		else
			fill(i, s[i]);
		r = RegSetValueExA(k, "one", 0, type, a, s[i]);
		sz = sizeof(b);
		q = RegQueryValueExA(k, "one", NULL, &t, b, &sz);
		P("[one] type %lu size %lu: set %lu, query %lu size %lu %s", type, s[i], r, q, q ? 0 : sz,
				!q && sz == s[i] && !memcmp(a, b, sz) ? "same" : "other");
	}
	RegCloseKey(k);
	RegDeleteKeyA(root, "one");
}

/* many subkeys, for the same limit on key names */
static void subkeys(HKEY root, DWORD max)
{
	HKEY k, s;
	char n[64];
	DWORD i, r = 0, c = 0;
	if (RegCreateKeyA(root, "sub", &k))
		return;
	for (i = 0 ; i < max ; i++)
	{
		wsprintfA(n, "a subkey with a name of 40 char %08lu", i);
		if ((r = RegCreateKeyA(k, n, &s)) != 0)
			break;
		RegCloseKey(s);
	}
	RegQueryInfoKeyA(k, NULL, NULL, NULL, &c, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
	P("[sub] %lu subkeys made (info %lu), error %lu", i, c, r);
	while (i--)
	{
		wsprintfA(n, "a subkey with a name of 40 char %08lu", i);
		RegDeleteKeyA(k, n);
	}
	RegCloseKey(k);
	RegDeleteKeyA(root, "sub");
}

/* sizes above 64 KB: a short string in a large buffer, each string type, the default value, DWORD */
static void big(HKEY root)
{
	static const DWORD s[] = { 16384, 16385, 65536, 65540, 70000, 131080, 200000 };
	static const DWORD ty[] = { REG_SZ, REG_EXPAND_SZ, REG_MULTI_SZ, REG_BINARY, REG_DWORD, 0 };
	HKEY k;
	DWORD i, j, m, r, q, t, sz;
	if (RegCreateKeyA(root, "big", &k))
		return;
	for (m = 0 ; m < 3 ; m++)
		for (j = 0 ; j < 6 ; j++)
			for (i = 0 ; i < 7 ; i++)
			{
				const char* nm = m == 2 ? "" : "n";
				memset(a, m == 1 ? 0 : 'x', sizeof(a));
				if (m == 1)
					memcpy(a, "short", 6);
				else
					a[s[i] - 1] = 0;
				RegDeleteValueA(k, nm);
				r = RegSetValueExA(k, nm, 0, ty[j], a, s[i]);
				sz = sizeof(b);
				t = 99;
				q = RegQueryValueExA(k, nm, NULL, &t, b, &sz);
				P("[big] %s type %lu size %lu: set %lu, query %lu type %lu size %lu", m == 1 ? "short text" : m ? "default" : "full",
						ty[j], s[i], r, q, q ? 99 : t, q ? 0 : sz);
			}
	for (i = 0 ; i < 7 ; i++)       /* RegSetValueA: the text's own length counts, not cbData */
		for (m = 0 ; m < 2 ; m++)
		{
			memset(a, 'y', s[i]);
			a[s[i] - 1] = 0;
			RegSetValueA(k, NULL, REG_SZ, "", 0);
			r = RegSetValueA(k, NULL, REG_SZ, (char*) a, m ? s[i] - 1 : 0);
			sz = sizeof(b);
			q = RegQueryValueExA(k, "", NULL, &t, b, &sz);
			P("[big] RegSetValueA length %lu cbData %s: set %lu, query %lu size %lu", s[i], m ? "right" : "0", r, q, q ? 0 : sz);
		}
	RegCloseKey(k);
	RegDeleteKeyA(root, "big");
}

int main(void)
{
	HKEY root;
	g = fopen("k98reg64.log", "w");
	if (!g || RegCreateKeyA(HKEY_LOCAL_MACHINE, ROOT, &root))
		return 99;
	many(root, "b16", 16, 6000);
	many(root, "b100", 100, 3000);
	many(root, "b1000", 1000, 300);
	many(root, "b4000", 4000, 80);
	many(root, "b16000", 16000, 20);
	single(root, REG_BINARY);
	single(root, REG_SZ);
	subkeys(root, 3000);
	big(root);
	RegCloseKey(root);
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, ROOT);
	P("END");
	fclose(g);
	return 0;
}
