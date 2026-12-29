/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SSE for the programs KernelEx runs. Windows 98 SE lets every program use SSE, Windows 95 none: an SSE instruction is
 *  an invalid opcode there, and programs whose start code looks only at the processor (GCC's -ffast-math: VLC, MPlayer,
 *  Pale Moon 3) end with it. SSE95.VXD switches SSE on with the threads that ask for it. kexbases.dll is in every program
 *  KernelEx runs before the program's own code, and in no other, so it asks for each of their threads; programs without
 *  KernelEx keep what Windows 95 gives them (verify/k95ssen.c).
 */
#include "k95.h"

static LONG k95_sse_state;	/* 0 not asked yet, 1 the driver is there, -1 it is not or the processor has no SSE */

static BOOL k95_sse_thread(void)
{
	DWORD err = GetLastError(), got = 0, n;
	HANDLE h = CreateFileA("\\\\.\\SSE95", 0, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (h != INVALID_HANDLE_VALUE)
	{
		if (!DeviceIoControl(h, 4, NULL, 0, &got, sizeof(got), &n, NULL))
			got = 0;	/* a driver of version 2 or older: SSE for all programs or none */
		CloseHandle(h);
	}
	SetLastError(err);
	return got == 1;
}

/* a program starts: TRUE if its later threads must ask too (k95_sse_thread_start) */
extern "C" BOOL k95_sse_attach(void)
{
	BOOL on;
	if (k95_sse_state < 0)
		return FALSE;
	on = k95_sse_thread();
	if (!k95_sse_state)
		k95_sse_state = on ? 1 : -1;
	return on;
}

extern "C" void k95_sse_thread_start(void)
{
	if (k95_sse_state > 0)
		k95_sse_thread();
}
