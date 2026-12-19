/*
 *  k98tlsc - the TlsAlloc index sequence and count (GPL v2). TLSCOUNT: Windows 98 has 80 native TLS slots, Windows
 *  95 64; KernelEx adds an extended table. Run on 98 SE and on 95 with KernelEx (default mode) and with KernelEx
 *  disabled for the EXE, and diff the logs.
 *  Prints: the indexes TlsAlloc returns until it fails, as ranges, the count and the last error; for a few indexes
 *  whether TlsSetValue/TlsGetValue keep a value and whether the value is visible in the TIB slot (fs:[18h]+88h+4*i,
 *  read only for i < 80); what TlsFree answers for the first index after the native ones and which index the next
 *  TlsAlloc returns; TlsGetValue/TlsSetValue/TlsFree on an index that was never returned and past the end.
 *    k98tlsc          (log k98tlsc.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98tlsc.exe k98tlsc.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define MAXIDX 4096
static DWORD idx[MAXIDX];
static FILE* g;

static DWORD tib(void)
{
	DWORD t;
	__asm__ __volatile__("movl %%fs:0x18, %0" : "=r" (t));
	return t;
}

static void check(DWORD i, const char* what)
{
	LPVOID v = (LPVOID) (0x5A000000 | i);
	BOOL s;
	LPVOID r;
	DWORD e;
	SetLastError(0x12345678);
	s = TlsSetValue(i, v);
	e = GetLastError();
	fprintf(g, "%s %lu: TlsSetValue -> %d (error %lu)", what, i, s, s ? 0 : e);
	SetLastError(0x12345678);
	r = TlsGetValue(i);
	e = GetLastError();
	fprintf(g, " TlsGetValue -> %s error %lu", r == v ? "same" : (r ? "other" : "NULL"), e);
	if (i < 80)
		fprintf(g, " TIB slot %s", *(LPVOID*) (tib() + 0x88 + 4 * i) == v ? "holds it" : "does not");
	fputc('\n', g);
}

int main(void)
{
	char path[MAX_PATH], *p;
	int n = 0, k, first_ext = -1;
	DWORD e, start, prev, nx;
	BOOL f;

	GetModuleFileNameA(NULL, path, MAX_PATH);
	p = strrchr(path, '\\');
	strcpy(p ? p + 1 : path, "k98tlsc.log");
	g = fopen(path, "w");
	if (!g)
		return 1;
	fprintf(g, "GetVersion %08lx\n", GetVersion());

	SetLastError(0x12345678);
	while (n < MAXIDX && (idx[n] = TlsAlloc()) != TLS_OUT_OF_INDEXES)
		n++;
	e = GetLastError();
	fprintf(g, "TlsAlloc: %d indexes, then TLS_OUT_OF_INDEXES with last error %lu\n", n, e);
	/* ranges */
	fprintf(g, "indexes:");
	for (k = 0 ; k < n ; )
	{
		start = prev = idx[k++];
		while (k < n && idx[k] == prev + 1)
			prev = idx[k++];
		if (start == prev)
			fprintf(g, " %lu", start);
		else
			fprintf(g, " %lu-%lu", start, prev);
	}
	fputc('\n', g);

	/* the first index the process already had (the C runtime's) is not ours: list the gaps below the first one */
	for (k = 1 ; k < n ; k++)
		if (idx[k] != idx[k - 1] + 1 && first_ext < 0)
			first_ext = k;
	if (n)
	{
		check(idx[0], "first");
		for (k = 0 ; k < n ; k++)
			if (idx[k] == 62 || idx[k] == 63 || idx[k] == 64 || idx[k] == 78 || idx[k] == 79 || idx[k] == 80)
				check(idx[k], "index");
		if (first_ext > 0)
		{
			check(idx[first_ext - 1], "last before gap");
			check(idx[first_ext], "first after gap");
		}
		check(idx[n - 1], "last");
	}

	/* TlsFree of indexes, then what TlsAlloc returns */
	{
		static const DWORD probe[] = { 70, 78, 79, 96, 111, 112, 500 };
		for (k = 0 ; k < (int) (sizeof(probe) / sizeof(probe[0])) ; k++)
		{
			int j, have = 0;
			for (j = 0 ; j < n ; j++)
				if (idx[j] == probe[k])
					have = 1;
			SetLastError(0x12345678);
			f = TlsFree(probe[k]);
			e = GetLastError();
			fprintf(g, "TlsFree(%lu) [%s] -> %d error %lu", probe[k], have ? "allocated" : "never returned", f,
				f ? 0 : e);
			SetLastError(0x12345678);
			nx = TlsAlloc();
			fprintf(g, "; next TlsAlloc -> %ld\n", (long) nx);
		}
	}

	/* past the end */
	{
		static const DWORD far_[] = { 1102, 1103, 1104, 2000, 0x7fffffff };
		for (k = 0 ; k < (int) (sizeof(far_) / sizeof(far_[0])) ; k++)
		{
			LPVOID r;
			SetLastError(0x12345678);
			f = TlsSetValue(far_[k], (LPVOID) 1);
			e = GetLastError();
			fprintf(g, "far %lu: TlsSetValue -> %d error %lu", far_[k], f, f ? 0 : e);
			SetLastError(0x12345678);
			r = TlsGetValue(far_[k]);
			fprintf(g, " TlsGetValue -> %s error %lu", r ? "nonzero" : "NULL", GetLastError());
			SetLastError(0x12345678);
			f = TlsFree(far_[k]);
			fprintf(g, " TlsFree -> %d error %lu\n", f, f ? 0 : GetLastError());
		}
	}
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
