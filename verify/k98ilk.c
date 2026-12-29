/*
 *  k98ilk - what InterlockedIncrement/Decrement/Exchange return, as Windows 98 SE answers (GPL v2). Windows 95's
 *  InterlockedIncrement and InterlockedDecrement give only the sign of the new value (k95_interlocked.c).
 *
 *    k98ilk            (log k98ilk.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98ilk.exe k98ilk.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef LONG (WINAPI *one_t)(LONG volatile*);
typedef LONG (WINAPI *two_t)(LONG volatile*, LONG);
__declspec(dllimport) LONG WINAPI imp_inc(LONG volatile*) __asm__("InterlockedIncrement@4");
__declspec(dllimport) LONG WINAPI imp_dec(LONG volatile*) __asm__("InterlockedDecrement@4");

static FILE* f;
static one_t inc, dec;
static LONG shared, wrong, seen[4000];

static void line(const char* name, one_t fn, LONG v)
{
	LONG x = v, r;
	SetLastError(0xdead);
	r = fn(&x);
	fprintf(f, "%s(%ld) = %ld, value %ld, err %lu\n", name, v, r, x, GetLastError());
}

static DWORD WINAPI worker(LPVOID arg)
{
	int i;
	(void) arg;
	for (i = 0 ; i < 1000 ; i++)
	{
		LONG n = inc(&shared);          /* every value 1..4000 must be handed out exactly once */
		if (n < 1 || n > 4000 || seen[n - 1]++)
			wrong++;
		if (i % 50 == 0)
			Sleep(0);
	}
	return 0;
}

int main(void)
{
	static const LONG v[] = { 0, 1, 2, 3, 9, 100, -1, -2, -3, -100, 0x7ffffffe, 0x7fffffff, (LONG) 0x80000000, 0x12345678 };
	char path[MAX_PATH], *p;
	HANDLE t[4];
	DWORD tid;
	HMODULE k = GetModuleHandleA("KERNEL32");
	two_t xchg = (two_t) GetProcAddress(k, "InterlockedExchange");
	LONG x, r;
	int i;
	GetModuleFileNameA(NULL, path, MAX_PATH);
	p = strrchr(path, '\\');
	strcpy(p ? p + 1 : path, "k98ilk.log");
	if (!(f = fopen(path, "w")))
		return 1;
	inc = (one_t) GetProcAddress(k, "InterlockedIncrement");
	dec = (one_t) GetProcAddress(k, "InterlockedDecrement");
	for (i = 0 ; i < (int) (sizeof(v) / sizeof(v[0])) ; i++)
	{
		line("InterlockedIncrement", inc, v[i]);
		line("InterlockedDecrement", dec, v[i]);
	}
	line("imported InterlockedIncrement", imp_inc, 5);
	line("imported InterlockedDecrement", imp_dec, 5);
	x = 7;
	r = xchg(&x, 42);
	fprintf(f, "InterlockedExchange(7, 42) = %ld, value %ld\n", r, x);
	for (i = 0 ; i < 4 ; i++)
		t[i] = CreateThread(NULL, 0, worker, NULL, 0, &tid);
	WaitForMultipleObjects(4, t, TRUE, 60000);
	fprintf(f, "4 threads x 1000: end value %ld, results given twice or out of range %s\n", shared, wrong ? "yes" : "none");
	fclose(f);
	return 0;
}
