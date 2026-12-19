/*
 *  k98k32i - internal KERNEL32/NTDLL exports Windows 98 added and Windows 95 lacks (GPL v2): K32NOARGS and
 *  NTDLLWDM. Each function is found with GetProcAddress (so the probe loads on 95 without KernelEx too) and called
 *  with harmless/bogus arguments in a child process of its own (a fault ends only that case); the log shows whether
 *  it exists, its return value, the last error (set to 12345678h before the call) and output arguments.
 *    k98k32i          (log k98k32i.log beside the EXE)
 *  98 SE gives the reference; KernelEx-95's answers are reasoned (apilibs/kexbases/k95/k95_k32int.c, k95_ntdll.c).
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98k32i.exe k98k32i.c
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char logpath[MAX_PATH];

static void out(const char* fmt, ...)
{
	FILE* g = fopen(logpath, "a");
	va_list a;
	if (!g)
		return;
	va_start(a, fmt);
	vfprintf(g, fmt, a);
	va_end(a);
	fclose(g);
}

typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } USTR;
typedef struct { ULONG Length; HANDLE RootDirectory; USTR* ObjectName; ULONG Attributes; PVOID sd, sqos; } OBJATTR;
typedef struct { LONG Status; ULONG_PTR Information; } IOSB;

typedef LONG (WINAPI *ntcreate_t)(PHANDLE, ULONG, OBJATTR*, IOSB*, PLARGE_INTEGER, ULONG, ULONG, ULONG, ULONG, PVOID,
	ULONG);
typedef DWORD (WINAPI *f0_t)(void);
typedef DWORD (WINAPI *f1_t)(DWORD);
typedef DWORD (WINAPI *f2_t)(DWORD, DWORD);
typedef DWORD (WINAPI *f4_t)(DWORD, DWORD, DWORD, DWORD);
typedef DWORD (WINAPI *f5_t)(DWORD, DWORD, DWORD, DWORD, DWORD);

#define NCASES 11

static void run_case(int n)
{
	HMODULE k32 = GetModuleHandleA("KERNEL32.DLL"), nt = LoadLibraryA("NTDLL.DLL");
	FARPROC p;
	DWORD r;
	static WCHAR path[] = L"\\??\\C:\\K98K32I.NOT";
	static WCHAR bogus[] = L"\\??\\K98K32I#Bogus#{00000000-0000-0000-0000-000000000000}";
	switch (n)
	{
	case 0: case 1: case 2:
	{
		/* K32_NtCreateFile (0) and NTDLL's NtCreateFile (1, 2): a path that does not exist, FILE_OPEN */
		HANDLE h = (HANDLE) 0x11111111;
		USTR us;
		OBJATTR oa;
		IOSB io;
		const char* name = n == 0 ? "K32_NtCreateFile" : "NtCreateFile";
		p = n == 0 ? GetProcAddress(k32, name) : (nt ? GetProcAddress(nt, name) : NULL);
		out("%s: %s\n", name, p ? "exported" : "missing");
		if (!p)
			return;
		us.Buffer = path;
		us.Length = (USHORT) (wcslen(path) * 2);
		us.MaximumLength = us.Length + 2;
		memset(&oa, 0, sizeof(oa));
		oa.Length = sizeof(oa);
		oa.ObjectName = n == 2 ? NULL : &us;
		oa.Attributes = 0x40;   /* OBJ_CASE_INSENSITIVE */
		io.Status = 0x22222222;
		io.Information = 0x33333333;
		SetLastError(0x12345678);
		r = ((ntcreate_t) p)(&h, GENERIC_READ | SYNCHRONIZE, &oa, &io, NULL, 0, FILE_SHARE_READ, 1 /* FILE_OPEN */,
			0x20 /* FILE_SYNCHRONOUS_IO_NONALERT */, NULL, 0);
		out("%s(%s) -> %08lx last error %lu handle %s iosb %08lx %08lx\n", name, n == 2 ? "no name" : "C:\\K98K32I.NOT",
			r, GetLastError(), h == (HANDLE) 0x11111111 ? "unchanged" : (h ? "set" : "NULL"), io.Status,
			(DWORD) io.Information);
		if (h != (HANDLE) 0x11111111 && h && h != INVALID_HANDLE_VALUE)
			CloseHandle(h);
		return;
	}
	case 3: case 4:
		p = GetProcAddress(k32, "RegisterSysMsgHandler");
		out("RegisterSysMsgHandler: %s\n", p ? "exported" : "missing");
		if (!p)
			return;
		SetLastError(0x12345678);
		/* case 3: all zero; case 4: a flag bit above the low two */
		r = ((f5_t) p)(0, 0, 0, 0, n == 3 ? 0 : 4);
		out("RegisterSysMsgHandler(0,0,0,0,%d) -> %lu last error %lu\n", n == 3 ? 0 : 4, r, GetLastError());
		return;
	case 5: case 6:
		p = GetProcAddress(k32, "SignalSysMsgHandlers");
		out("SignalSysMsgHandlers: %s\n", p ? "exported" : "missing");
		if (!p)
			return;
		SetLastError(0x12345678);
		/* case 5: an unused message number, no flags; case 6: a flag bit above the low three */
		r = ((f4_t) p)(0x7fff, 0, 0, n == 5 ? 0 : 8);
		out("SignalSysMsgHandlers(7fff,0,0,%d) -> %lu last error %lu\n", n == 5 ? 0 : 8, r, GetLastError());
		return;
	case 7:
		p = GetProcAddress(k32, "ResetNLSUserInfoCache");
		out("ResetNLSUserInfoCache: %s\n", p ? "exported" : "missing");
		if (!p)
			return;
		SetLastError(0x12345678);
		r = ((f0_t) p)();
		out("ResetNLSUserInfoCache() -> %lu last error %lu\n", r, GetLastError());
		{
			char buf[64];
			int k = GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_SDECIMAL, buf, sizeof(buf));
			out("GetLocaleInfoA(SDECIMAL) after it -> %d \"%s\"\n", k, k ? buf : "");
		}
		return;
	case 8:
	{
		USTR us;
		p = nt ? GetProcAddress(nt, "IoUnregisterDeviceInterface") : NULL;
		out("IoUnregisterDeviceInterface: %s\n", p ? "exported" : "missing");
		if (!p)
			return;
		us.Buffer = bogus;
		us.Length = (USHORT) (wcslen(bogus) * 2);
		us.MaximumLength = us.Length + 2;
		SetLastError(0x12345678);
		r = ((f1_t) p)((DWORD) &us);
		out("IoUnregisterDeviceInterface(bogus link) -> %08lx last error %lu\n", r, GetLastError());
		return;
	}
	case 9: case 10:
	{
		DWORD dn = 0x44444444;
		HANDLE f = INVALID_HANDLE_VALUE;
		char me[MAX_PATH];
		p = nt ? GetProcAddress(nt, "NtGetDevnodeFromFileHandle") : NULL;
		out("NtGetDevnodeFromFileHandle: %s\n", p ? "exported" : "missing");
		if (!p)
			return;
		if (n == 10)
		{
			GetModuleFileNameA(NULL, me, MAX_PATH);
			f = CreateFileA(me, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
		}
		SetLastError(0x12345678);
		r = ((f2_t) p)((DWORD) f, (DWORD) &dn);
		out("NtGetDevnodeFromFileHandle(%s) -> %08lx last error %lu devnode %s\n",
			n == 9 ? "INVALID_HANDLE_VALUE" : "this EXE's file", r, GetLastError(),
			dn == 0x44444444 ? "unchanged" : "set");
		if (f != INVALID_HANDLE_VALUE)
			CloseHandle(f);
		return;
	}
	}
}

int main(int argc, char** argv)
{
	char me[MAX_PATH], cmd[MAX_PATH + 16], *s;
	int i;
	GetModuleFileNameA(NULL, me, MAX_PATH);
	strcpy(logpath, me);
	s = strrchr(logpath, '\\');
	strcpy(s ? s + 1 : logpath, "k98k32i.log");
	if (argc > 1)
	{
		run_case(atoi(argv[1]));
		return 0;
	}
	DeleteFileA(logpath);
	{
		DWORD v = GetVersion();
		out("GetVersion %08lx\n", v);
	}
	for (i = 0 ; i < NCASES ; i++)
	{
		STARTUPINFOA si;
		PROCESS_INFORMATION pi;
		DWORD code = 0;
		memset(&si, 0, sizeof(si));
		si.cb = sizeof(si);
		sprintf(cmd, "\"%s\" %d", me, i);
		if (!CreateProcessA(me, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
		{
			out("case %d: CreateProcess failed %lu\n", i, GetLastError());
			continue;
		}
		if (WaitForSingleObject(pi.hProcess, 20000) == WAIT_TIMEOUT)
		{
			TerminateProcess(pi.hProcess, 1);
			out("case %d: TIMEOUT\n", i);
		}
		GetExitCodeProcess(pi.hProcess, &code);
		if (code)
			out("case %d: exit code %08lx\n", i, code);
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);
	}
	out("done\n");
	return 0;
}
