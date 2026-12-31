/*
 *  k98crt - MSVCRT's wide file functions and where MSVCRT's KERNEL32 imports point (GPL v2). Windows 98 SE's
 *  MSVCRT 6.0 is not bound, so its KERNEL32 imports (CreateFileW, FindFirstFileW ...) are resolved by KernelEx and
 *  _wopen, _wfopen and _wfindfirst work; Windows 95's MSVCRT 5.0 is bound to 95's KERNEL32 and the loader keeps the
 *  stored addresses unless KernelEx 95 resolves them (core/resolver.cpp, rebind95).
 *  Measured on 98 SE: the imports point into KEXBASES.DLL; all three calls succeed (errno 0).
 *  Build: i686-w64-mingw32-gcc -O2 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98crt.exe k98crt.c
 */
#include <windows.h>
#include <stdio.h>
#include <io.h>
#include <fcntl.h>
#include <errno.h>
#include <wchar.h>
static void owner(const char* what, void* p)
{
	MEMORY_BASIC_INFORMATION m; char n[MAX_PATH] = "?";
	if (VirtualQuery(p, &m, sizeof(m))) GetModuleFileNameA((HMODULE) m.AllocationBase, n, MAX_PATH);
	printf("%-26s %p %s\n", what, p, n);
}
static void iat(HMODULE crt, const char* fn)
{
	BYTE* b = (BYTE*) crt; IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*) (b + ((IMAGE_DOS_HEADER*) b)->e_lfanew);
	IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*) (b + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
	for ( ; d->Name ; d++) {
		IMAGE_THUNK_DATA* o = (IMAGE_THUNK_DATA*) (b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
		IMAGE_THUNK_DATA* f = (IMAGE_THUNK_DATA*) (b + d->FirstThunk);
		if (lstrcmpiA((char*) b + d->Name, "KERNEL32.dll")) continue;
		for ( ; o->u1.AddressOfData ; o++, f++)
			if (!(o->u1.Ordinal & 0x80000000) && !strcmp((char*) ((IMAGE_IMPORT_BY_NAME*) (b + o->u1.AddressOfData))->Name, fn)) {
				char w[64]; sprintf(w, "MSVCRT->%s", fn); owner(w, (void*) f->u1.Function); return; }
	}
	printf("MSVCRT->%s not imported (or bound)\n", fn);
}
int main(int argc, char** argv)
{
	HMODULE crt = GetModuleHandleA("MSVCRT.DLL"); int fd; FILE* f; struct _wfinddata_t fd2; intptr_t h;
	wchar_t path[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, argv[0], -1, path, MAX_PATH);
	owner("MSVCRT", crt);
	iat(crt, "CreateFileW"); iat(crt, "FindFirstFileW"); iat(crt, "GetFileAttributesW");
	owner("GetProcAddress CreateFileW", GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "CreateFileW"));
	SetLastError(0); errno = 0; fd = _wopen(path, _O_RDONLY | _O_BINARY);
	printf("_wopen(self) %d errno %d err %lu\n", fd, errno, GetLastError()); if (fd >= 0) _close(fd);
	SetLastError(0); errno = 0; f = _wfopen(path, L"rb");
	printf("_wfopen(self) %s errno %d err %lu\n", f ? "ok" : "NULL", errno, GetLastError()); if (f) fclose(f);
	SetLastError(0); errno = 0; h = _wfindfirst(L"C:\\*.*", &fd2);
	printf("_wfindfirst(C:\\*.*) %s errno %d err %lu\n", h != -1 ? "ok" : "-1", errno, GetLastError()); if (h != -1) _findclose(h);
	return 0;
}
