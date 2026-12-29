/*
 *  k95ssen - does this program have SSE (GPL v2)? For SSE95.VXD's per-program mode on Windows 95: run with KernelEx every
 *  thread must have it, run with KernelEx disabled none. Several threads, started and ended while ksse runs, look again
 *  and again; the registers of those that have SSE are checked too.
 *
 *    k95ssen [seconds]      (log k95ssen.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k95ssen.exe k95ssen.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <setjmp.h>

static FILE* f;
static volatile LONG yes, no, wrong;
static __thread jmp_buf jb;
static __thread int trying;

static LONG WINAPI filter(EXCEPTION_POINTERS* e)
{
	if (trying && e->ExceptionRecord->ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION)
		longjmp(jb, 1);
	return EXCEPTION_CONTINUE_SEARCH;
}

/* 1: SSE works and xmm0 kept its value over a Sleep; 0: illegal instruction; -1: a wrong value */
static int look(DWORD v)
{
	DWORD in[4], out[4];
	int i;
	for (i = 0; i < 4; i++) in[i] = v + i;
	trying = 1;
	if (setjmp(jb)) { trying = 0; return 0; }
	__asm__ __volatile__(".byte 0x0f,0x10,0x00" : : "a" (in), "m" (in));	/* movups xmm0, [eax] */
	Sleep(0);
	__asm__ __volatile__(".byte 0x0f,0x11,0x00" : : "a" (out) : "memory");	/* movups [eax], xmm0 */
	trying = 0;
	return memcmp(in, out, 16) ? -1 : 1;
}

static DWORD WINAPI worker(LPVOID p)
{
	DWORD end = GetTickCount() + 300, n = (DWORD) p << 16;
	do
	{
		int r = look(++n);
		InterlockedIncrement(r > 0 ? &yes : r ? &wrong : &no);
	} while ((LONG) (end - GetTickCount()) > 0);
	return 0;
}

int main(int argc, char** argv)
{
	char path[MAX_PATH], *p;
	DWORD end = GetTickCount() + (argc > 1 ? atoi(argv[1]) : 5) * 1000, t, n = 0;
	GetModuleFileNameA(NULL, path, sizeof(path));
	p = strrchr(path, '\\'); strcpy(p ? p + 1 : path, "k95ssen.log");
	if (!(f = fopen(path, "w"))) return 1;
	SetUnhandledExceptionFilter(filter);
	fprintf(f, "main thread: SSE %d\n", look(0x1234));
	do
	{
		HANDLE h[4];
		int i;
		for (i = 0; i < 4; i++) h[i] = CreateThread(NULL, 0, worker, (LPVOID) ++n, 0, &t);
		for (i = 0; i < 4; i++) { WaitForSingleObject(h[i], INFINITE); CloseHandle(h[i]); }
	} while ((LONG) (end - GetTickCount()) > 0);
	fprintf(f, "%lu threads: with SSE %s, without %s, wrong values %ld\n", n, yes ? "yes" : "none", no ? "yes" : "none", wrong);
	fprintf(f, "%s\n", wrong ? "RESULT WRONG" : yes && no ? "RESULT MIXED" : yes ? "RESULT SSE" : "RESULT NO SSE");
	fclose(f);
	return 0;
}
