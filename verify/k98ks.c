/*
 *  k98ks - KSUSER.DLL (GPL v2), the user-mode kernel streaming functions. Windows 98 SE has KSUSER.DLL; Windows 95
 *  has none, and KernelEx 95 serves its own to the programs it runs (aux95/ksuser, inventory item KSUSER). The probe
 *  imports KSUSER statically, as VFWWDM32, ENHXOVR and KSPROXY.AX do (on a system without it, it does not start),
 *  and calls each function with valid structures on NULL, INVALID_HANDLE_VALUE, a file handle and an event handle,
 *  logging the return value, whether the output handle was written and the last error. Neither 98 SE in the test
 *  VM nor 95 has a kernel streaming device, so every call is expected to fail; the codes must be the same.
 *  Log k98ks.log beside the EXE.
 *  Build: i686-w64-mingw32-dlltool -k -d k98ks.def -l libksuser_k98.a, then
 *         i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98ks.exe k98ks.c
 *         libksuser_k98.a
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* ks.h, the parts used here */
typedef struct { GUID Set; ULONG Id; ULONG Flags; } KSIDENTIFIER;
typedef struct { ULONG FormatSize, Flags, SampleSize, Reserved; GUID MajorFormat, SubFormat, Specifier; } KSDATAFORMAT;
typedef struct { KSIDENTIFIER Interface, Medium; ULONG PinId; HANDLE PinToHandle; KSIDENTIFIER Priority; } KSPIN_CONNECT;
typedef struct { ULONG OptionsFlags, PoolType, Frames, FrameSize, FileAlignment, Reserved; } KSALLOCATOR_FRAMING;
typedef struct { ULONG CreateFlags; } KSCLOCK_CREATE;
typedef struct { ULONG CreateFlags, Node; } KSNODE_CREATE;

DWORD WINAPI KsCreatePin(HANDLE, KSPIN_CONNECT*, ACCESS_MASK, HANDLE*);
DWORD WINAPI KsCreateAllocator(HANDLE, KSALLOCATOR_FRAMING*, HANDLE*);
DWORD WINAPI KsCreateClock(HANDLE, KSCLOCK_CREATE*, HANDLE*);
DWORD WINAPI KsCreateTopologyNode(HANDLE, KSNODE_CREATE*, ACCESS_MASK, HANDLE*);

static FILE* g;

/* which KSUSER.DLL answers: the system folder's (98 SE's own, or one DirectX installed on 95) or another one (on 95
   KernelEx 95's from its own folder), and its file version (VERSION.DLL loaded at run time: the build line stays) */
static void which_dll(void)
{
	char path[MAX_PATH], sys[MAX_PATH], *s;
	HMODULE k = GetModuleHandleA("KSUSER.DLL"), v = LoadLibraryA("VERSION.DLL");
	DWORD (WINAPI* size)(LPCSTR, DWORD*) = v ? (void*) GetProcAddress(v, "GetFileVersionInfoSizeA") : NULL;
	BOOL (WINAPI* info)(LPCSTR, DWORD, DWORD, void*) = v ? (void*) GetProcAddress(v, "GetFileVersionInfoA") : NULL;
	BOOL (WINAPI* query)(const void*, LPCSTR, void**, UINT*) = v ? (void*) GetProcAddress(v, "VerQueryValueA") : NULL;
	static BYTE buf[8192];
	VS_FIXEDFILEINFO* fi;
	UINT len;
	DWORD h, zero;
	if (!k || !GetModuleFileNameA(k, path, MAX_PATH))
		return;
	GetSystemDirectoryA(sys, MAX_PATH);
	s = strrchr(path, '\\');
	if (s)
		*s = 0;
	fprintf(g, "KSUSER.DLL from the system folder: %s\n", !lstrcmpiA(path, sys) ? "yes" : "no");
	if (s)
		*s = '\\';
	if (size && info && query && (h = size(path, &zero)) && h <= sizeof(buf) && info(path, 0, h, buf)
			&& query(buf, "\\", (void**) &fi, &len) && fi)
		fprintf(g, "KSUSER.DLL file version %lu.%lu.%lu.%lu\n", fi->dwFileVersionMS >> 16, fi->dwFileVersionMS & 0xffff,
				fi->dwFileVersionLS >> 16, fi->dwFileVersionLS & 0xffff);
	else
		fprintf(g, "KSUSER.DLL file version: none\n");
}

static void line(const char* fn, const char* parent, DWORD r, HANDLE out)
{
	DWORD e = GetLastError();
	fprintf(g, "%s(%s) -> %lu, handle %s (%lu)\n", fn, parent, r,
		out == (HANDLE) 0x77777777 ? "untouched" : !out ? "NULL" : out == INVALID_HANDLE_VALUE ? "INVALID_HANDLE_VALUE" : "set", e);
	if (out != (HANDLE) 0x77777777 && out && out != INVALID_HANDLE_VALUE)
		CloseHandle(out);
}

int main(void)
{
	char log[MAX_PATH], tmp[MAX_PATH], *s;
	struct { KSPIN_CONNECT c; KSDATAFORMAT f; } pin;
	KSALLOCATOR_FRAMING fr;
	KSCLOCK_CREATE ck;
	KSNODE_CREATE nd;
	HANDLE parents[4], out;
	const char* names[4] = { "NULL", "INVALID_HANDLE_VALUE", "file", "event" };
	int i;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98ks.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98ks version %08lx\n", GetVersion());
	fprintf(g, "KSUSER.DLL loaded: %s\n", GetModuleHandleA("KSUSER.DLL") ? "yes" : "no");
	which_dll();
	GetTempPathA(MAX_PATH, tmp);
	strcat(tmp, "k98ks.tmp");
	parents[0] = NULL;
	parents[1] = INVALID_HANDLE_VALUE;
	parents[2] = CreateFileA(tmp, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	parents[3] = CreateEventA(NULL, TRUE, FALSE, NULL);
	memset(&pin, 0, sizeof(pin));
	pin.c.PinId = 0;
	pin.c.Priority.Id = 1;   /* KSPRIORITY_NORMAL class */
	pin.f.FormatSize = sizeof(pin.f);
	memset(&fr, 0, sizeof(fr));
	fr.Frames = 1;
	fr.FrameSize = 4096;
	ck.CreateFlags = 0;
	nd.CreateFlags = 0;
	nd.Node = 0;
	for (i = 0 ; i < 4 ; i++)
	{
		DWORD r;
		out = (HANDLE) 0x77777777; SetLastError(0xdead);
		r = KsCreatePin(parents[i], &pin.c, GENERIC_READ | GENERIC_WRITE, &out);
		line("KsCreatePin", names[i], r, out);
		out = (HANDLE) 0x77777777; SetLastError(0xdead);
		r = KsCreateAllocator(parents[i], &fr, &out);
		line("KsCreateAllocator", names[i], r, out);
		out = (HANDLE) 0x77777777; SetLastError(0xdead);
		r = KsCreateClock(parents[i], &ck, &out);
		line("KsCreateClock", names[i], r, out);
		out = (HANDLE) 0x77777777; SetLastError(0xdead);
		r = KsCreateTopologyNode(parents[i], &nd, GENERIC_READ, &out);
		line("KsCreateTopologyNode", names[i], r, out);
	}
	CloseHandle(parents[2]);
	CloseHandle(parents[3]);
	fprintf(g, "done\n");
	fclose(g);
	return 0;
}
