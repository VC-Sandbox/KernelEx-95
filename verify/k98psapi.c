/*
 *  k98psapi - KernelEx's PSAPI.DLL (GPL v2): EnumProcesses, then for each process OpenProcess, EnumProcessModules,
 *  GetModuleBaseNameA and GetModuleFileNameExA, as the Inno Setup helper PSVINCE.DLL does in KernelEx's NT modes
 *  (with the Windows 9x version it uses Toolhelp32 instead). Checks that the module list of this process names
 *  this program and that GetProcessId (PSAPI's own export) gives this process's ID. Writes C:\K98PSAPI.LOG
 *  (or argv[1]); process IDs and the other processes' names are each machine's own.
 *  Build: i686-w64-mingw32-gcc -O2 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98psapi.exe k98psapi.c
 */
#include <windows.h>
#include <stdio.h>

typedef BOOL (WINAPI* EP)(DWORD*, DWORD, DWORD*);
typedef BOOL (WINAPI* EPM)(HANDLE, HMODULE*, DWORD, DWORD*);
typedef DWORD (WINAPI* GMBN)(HANDLE, HMODULE, LPSTR, DWORD);
typedef DWORD (WINAPI* GPI)(HANDLE);

int main(int argc, char** argv)
{
	FILE* f = fopen(argc > 1 ? argv[1] : "C:\\K98PSAPI.LOG", "w");
	HMODULE ps = LoadLibraryA("PSAPI.DLL");
	EP enum_procs;
	EPM enum_mods;
	GMBN base_name, file_name;
	GPI get_pid;
	DWORD pids[256], got = 0, i, self = GetCurrentProcessId();
	int self_ok = 0, procs_ok = 0;
	if (!f)
		return 1;
	if (!ps)
	{
		fprintf(f, "PSAPI.DLL: LoadLibrary failed %lu\n", GetLastError());
		return 0;
	}
	{
		char path[MAX_PATH];
		GetModuleFileNameA(ps, path, sizeof(path));
		fprintf(f, "PSAPI.DLL: %s\n", path);
	}
	enum_procs = (EP) GetProcAddress(ps, "EnumProcesses");
	enum_mods = (EPM) GetProcAddress(ps, "EnumProcessModules");
	base_name = (GMBN) GetProcAddress(ps, "GetModuleBaseNameA");
	file_name = (GMBN) GetProcAddress(ps, "GetModuleFileNameExA");
	get_pid = (GPI) GetProcAddress(ps, "GetProcessId");
	fprintf(f, "exports: EnumProcesses %s, EnumProcessModules %s, GetModuleBaseNameA %s, GetModuleFileNameExA %s, "
		"GetProcessId %s\n", enum_procs ? "yes" : "no", enum_mods ? "yes" : "no", base_name ? "yes" : "no",
		file_name ? "yes" : "no", get_pid ? "yes" : "no");
	fflush(f);
	if (get_pid)
	{
		HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, self);
		DWORD p = get_pid(h);
		fprintf(f, "GetProcessId(OpenProcess(self)) %s\n", p == self ? "= own ID" : "WRONG");
		CloseHandle(h);
		fflush(f);
	}
	if (!enum_procs || !enum_procs(pids, sizeof(pids), &got))
	{
		fprintf(f, "EnumProcesses failed %lu\n", GetLastError());
		return 0;
	}
	fprintf(f, "EnumProcesses: %lu processes\n", got / sizeof(DWORD));
	for (i = 0 ; i < got / sizeof(DWORD) ; i++)
	{
		HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pids[i]);
		HMODULE mods[64];
		DWORD need = 0;
		char name[MAX_PATH] = "", full[MAX_PATH] = "";
		if (!h)
		{
			fprintf(f, "  OpenProcess failed %lu\n", GetLastError());
			continue;
		}
		fflush(f);
		if (enum_mods && enum_mods(h, mods, sizeof(mods), &need) && need >= sizeof(HMODULE))
		{
			base_name(h, mods[0], name, sizeof(name));
			file_name(h, mods[0], full, sizeof(full));
			procs_ok++;
			if (pids[i] == self)
			{
				char me[MAX_PATH];
				GetModuleFileNameA(NULL, me, sizeof(me));
				self_ok = !lstrcmpiA(me, full);
				fprintf(f, "  this process: %lu modules, first %s (%s)\n", need / sizeof(HMODULE), name,
					self_ok ? "this program" : "NOT this program");
			}
		}
		else
			fprintf(f, "  EnumProcessModules failed %lu\n", GetLastError());
		CloseHandle(h);
	}
	fprintf(f, "processes with modules: %d; this process found: %s\n", procs_ok, self_ok ? "yes" : "NO");
	fclose(f);
	return 0;
}
