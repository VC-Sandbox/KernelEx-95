/*
 *  k98auxp - the DLLs Windows 95 lacks, second part (GPL v2): the functions KernelEx 95's aux95 DLLs added in the
 *  parity round, for a line-by-line comparison of Windows 98 SE's own DLLs with KernelEx's on Windows 95:
 *    CFGMGR32 CM_Reset_Children_Marks(_Ex), CM_Remove_Unmarked_Children(_Ex) (argument bytes measured with zero
 *      arguments, then bad flags, a bad devnode and a devnode without children - nothing is removed), the _Ex
 *      list functions against the plain ones, CM_Get_Version_Ex
 *    POWRPROF the exports KernelEx lacks (present or not), every power scheme function's answer, the PowerCfg
 *      registry keys (the data a later round needs to build 98's scheme store)
 *    USP10 UspAllocCache/UspAllocTemp/UspFreeMem (guarded: an access violation prints "fault")
 *    HID HidD_* on a file handle and on INVALID_HANDLE_VALUE, HidP_* on preparsed data that is not, the length
 *      functions, HidP_UsageListDifference
 *    STI StiCreateInstanceA/W (versions 0, 2, 0x01000002), the IStillImage methods without devices, launch
 *      application registration (the registry value is listed, then removed again), DllGetClassObject
 *    IPHLPAPI GetAdapterIndex (each adapter name, an unknown one, NULL), GetRTTAndHopCount (loopback, the
 *      gateway, an unreachable address)
 *  "k98auxp args" also measures the argument bytes of POWRPROF DllInitialize/GetAlarmRunPrograms/
 *  SetAlarmRunPrograms and USP10 UspDllControl by calling them with 16 zero arguments (on 98 SE SetAlarmRunPrograms
 *  may change that setting; on 95 it checks KernelEx's stubs: 12, 16, 8 and 12, the counts tools/k95dll.py uses).
 *  Log k98auxp.log beside the EXE.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98auxp.exe k98auxp.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)

/******************************** guarded calls ********************************/

static jmp_buf jb;
static volatile int guarded;
static LONG WINAPI filter(EXCEPTION_POINTERS* e)
{
	if (guarded)
	{
		guarded = 0;
		longjmp(jb, 1);
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

/* calls f with up to 8 arguments; FALSE when it faults */
static BOOL gcall(FARPROC f, int n, const DWORD* a, DWORD* ret)
{
	DWORD r = 0;
	*ret = 0;
	if (setjmp(jb))
		return FALSE;
	guarded = 1;
	switch (n)
	{
	case 0: r = ((DWORD (WINAPI*)(void)) f)(); break;
	case 1: r = ((DWORD (WINAPI*)(DWORD)) f)(a[0]); break;
	case 2: r = ((DWORD (WINAPI*)(DWORD, DWORD)) f)(a[0], a[1]); break;
	case 3: r = ((DWORD (WINAPI*)(DWORD, DWORD, DWORD)) f)(a[0], a[1], a[2]); break;
	case 4: r = ((DWORD (WINAPI*)(DWORD, DWORD, DWORD, DWORD)) f)(a[0], a[1], a[2], a[3]); break;
	case 5: r = ((DWORD (WINAPI*)(DWORD, DWORD, DWORD, DWORD, DWORD)) f)(a[0], a[1], a[2], a[3], a[4]); break;
	case 6: r = ((DWORD (WINAPI*)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD)) f)(a[0], a[1], a[2], a[3], a[4], a[5]); break;
	case 7: r = ((DWORD (WINAPI*)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD)) f)(a[0], a[1], a[2], a[3], a[4], a[5], a[6]); break;
	default: r = ((DWORD (WINAPI*)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD)) f)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]); break;
	}
	guarded = 0;
	*ret = r;
	return TRUE;
}

/* a guarded call as text: "fault", or the return value (masked) and the last error after it */
static const char* gc(FARPROC f, int n, const DWORD* a, DWORD mask)
{
	static char b[4][48];
	static int k;
	DWORD r;
	k = (k + 1) & 3;
	SetLastError(0x5555);
	if (!gcall(f, n, a, &r))
		return "fault";
	sprintf(b[k], "%08lx err %lu", r & mask, GetLastError());
	return b[k];
}

/* the bytes a stdcall function takes off the stack, called with 16 zero arguments (-1 when it faults) */
static DWORD stk_before, stk_after;
static int stack_bytes(FARPROC f)
{
	if (setjmp(jb))
		return -1;
	guarded = 1;
	__asm__ volatile(
		"pushl %%ebp\n\t"
		"movl %%esp, %%ebp\n\t"
		"movl %%esp, %0\n\t"
		"pushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\t"
		"pushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\t"
		"call *%2\n\t"
		"movl %%esp, %1\n\t"
		"movl %%ebp, %%esp\n\t"
		"popl %%ebp\n\t"
		: "=m"(stk_before), "=m"(stk_after) : "b"(f) : "eax", "ecx", "edx", "memory", "cc");
	guarded = 0;
	return (int) (stk_after - (stk_before - 64));
}

static FARPROC fn(HMODULE m, const char* name)
{
	return m ? GetProcAddress(m, name) : NULL;
}

/* which copy of a DLL answers: the system folder's (98 SE's own, or on 95 one Microsoft's updates installed - then
   the lines measure Microsoft's DLL, not KernelEx 95's) or another (on 95 KernelEx 95's), and its file version
   (VERSION.DLL loaded at run time, so the build line stays) */
static void origin(HMODULE m)
{
	char path[MAX_PATH], sys[MAX_PATH], *s;
	HMODULE v = LoadLibraryA("VERSION.DLL");
	DWORD (WINAPI* size)(LPCSTR, DWORD*) = (void*) fn(v, "GetFileVersionInfoSizeA");
	BOOL (WINAPI* info)(LPCSTR, DWORD, DWORD, void*) = (void*) fn(v, "GetFileVersionInfoA");
	BOOL (WINAPI* query)(const void*, LPCSTR, void**, UINT*) = (void*) fn(v, "VerQueryValueA");
	static BYTE buf[16384];
	VS_FIXEDFILEINFO* fi;
	UINT len;
	DWORD h, zero;
	if (!m || !GetModuleFileNameA(m, path, MAX_PATH))
		return;
	GetSystemDirectoryA(sys, MAX_PATH);
	s = strrchr(path, '\\');
	if (s)
		*s = 0;
	P(" from the system folder: %s", !lstrcmpiA(path, sys) ? "yes" : "no");
	if (s)
		*s = '\\';
	if (size && info && query && (h = size(path, &zero)) && h <= sizeof(buf) && info(path, 0, h, buf)
			&& query(buf, "\\", (void**) &fi, &len) && fi)
		P(" file version %lu.%lu.%lu.%lu", fi->dwFileVersionMS >> 16, fi->dwFileVersionMS & 0xffff,
				fi->dwFileVersionLS >> 16, fi->dwFileVersionLS & 0xffff);
	else
		P(" file version: none");
}

static void hexline(const char* what, const BYTE* b, int n)
{
	char line[2200];
	int i, k = 0;
	while (n > 0 && b[n - 1] == 0x55)
		n--;
	for (i = 0 ; i < n && k < (int) sizeof(line) - 3 ; i++)
		k += sprintf(line + k, "%02x", b[i]);
	line[k] = 0;
	P("%s (%d bytes before the 55 fill): %s", what, n, line);
}

/******************************** CFGMGR32 ********************************/

static void t_cfgmgr(void)
{
	HMODULE m = LoadLibraryA("CFGMGR32.DLL");
	static const char* names[] = { "CM_Reset_Children_Marks", "CM_Reset_Children_Marks_Ex", "CM_Remove_Unmarked_Children",
		"CM_Remove_Unmarked_Children_Ex", NULL };
	DWORD (WINAPI* locate)(DWORD*, char*, ULONG) = (void*) fn(m, "CM_Locate_DevNodeA");
	DWORD (WINAPI* child)(DWORD*, DWORD, ULONG) = (void*) fn(m, "CM_Get_Child");
	DWORD root = 0, leaf = 0, c;
	int i;
	P("CFGMGR32 %s", m ? "loaded" : "NOT loaded");
	origin(m);
	if (!m)
		return;
	if (locate && !locate(&root, NULL, 0))
	{
		leaf = root;
		while (child && !child(&c, leaf, 0))
			leaf = c;
	}
	P(" root found %d, a devnode without children found %d", root != 0, leaf != 0 && leaf != root);
	for (i = 0 ; names[i] ; i++)
	{
		FARPROC f = fn(m, names[i]);
		DWORD a[3], r;
		if (!f)
		{
			P(" %s missing", names[i]);
			continue;
		}
		P(" %s: argument bytes %d", names[i], stack_bytes(f));
		a[0] = 0; a[1] = 0; a[2] = 0;
		P("  (0, 0) = %s", gc(f, i & 1 ? 3 : 2, a, 0xffffffff));
		a[0] = 0x7ffe1234;
		P("  (bad devnode, 0) = %s", gc(f, i & 1 ? 3 : 2, a, 0xffffffff));
		if (leaf && leaf != root)
		{
			a[0] = leaf; a[1] = 0x80;
			P("  (leaf, 0x80) = %s", gc(f, i & 1 ? 3 : 2, a, 0xffffffff));
			a[1] = 0;
			P("  (leaf, 0) = %s", gc(f, i & 1 ? 3 : 2, a, 0xffffffff));
			a[2] = 0x1234;
			if (i & 1)
				P("  (leaf, 0, machine 0x1234) = %s", gc(f, 3, a, 0xffffffff));
		}
	}
	{
		DWORD (WINAPI* sz)(ULONG*, char*, ULONG) = (void*) fn(m, "CM_Get_Device_ID_List_SizeA");
		DWORD (WINAPI* szx)(ULONG*, char*, ULONG, DWORD) = (void*) fn(m, "CM_Get_Device_ID_List_Size_ExA");
		WORD (WINAPI* ver)(void) = (void*) fn(m, "CM_Get_Version");
		WORD (WINAPI* verx)(DWORD) = (void*) fn(m, "CM_Get_Version_Ex");
		ULONG a = 0, b = 0;
		DWORD ra = 1, rb = 1;
		if (sz)
			ra = sz(&a, NULL, 0);
		if (szx)
			rb = szx(&b, NULL, 0, 0);
		P(" CM_Get_Device_ID_List_Size_ExA %s: %08lx, same size as the plain one %d", szx ? "present" : "missing", rb,
				ra == rb && a == b);
		P(" CM_Get_Version_Ex %s: %04x (CM_Get_Version %04x)", verx ? "present" : "missing", verx ? verx(0) : 0,
				ver ? ver() : 0);
	}
	{
		/* added round 11 (review): the machine handle in other _Ex forms and a W form (98 SE's file: _Ex = "machine ?
		   CR_CALL_NOT_IMPLEMENTED : plain", W forms only CR_CALL_NOT_IMPLEMENTED; CFGMGR32 4.10.1422: 2Ch) */
		static const char* ex[] = { "CM_Get_Child_Ex", "CM_Get_Device_ID_List_Size_ExA", "CM_Delete_Class_Key_Ex",
			"CM_Get_Device_ID_List_SizeW", "CM_Connect_MachineA", NULL };
		DWORD a[4], guid[4] = { 0, 0, 0, 0 };
		ULONG len = 0;
		for (i = 0 ; ex[i] ; i++)
		{
			FARPROC f = fn(m, ex[i]);
			if (!f)
			{
				P(" r11: %s missing", ex[i]);
				continue;
			}
			c = 0;
			a[0] = i == 1 || i == 3 ? (DWORD) &len : i == 4 ? 0 : (DWORD) &c;
			a[1] = i == 0 ? root : 0;
			a[2] = 0;
			a[3] = 0x1234;
			if (i == 2)
			{
				/* (GUID*, flags, machine): never called without a machine (it would delete a class key) */
				a[0] = (DWORD) guid; a[1] = 0; a[2] = 0x1234;
				P(" r11: %s(machine 0x1234) = %s", ex[i], gc(f, 3, a, 0xffffffff));
				continue;
			}
			if (i == 3 || i == 4)
			{
				a[0] = i == 3 ? (DWORD) &len : 0; a[1] = i == 4 ? (DWORD) &c : 0;
				P(" r11: %s = %s", ex[i], gc(f, i == 3 ? 3 : 2, a, 0xffffffff));
				continue;
			}
			P(" r11: %s(machine 0x1234) = %s", ex[i], gc(f, 4, a, 0xffffffff));
			a[3] = 0;
			P(" r11: %s(no machine) = %s", ex[i], gc(f, 4, a, 0xffffffff));
		}
	}
	{
		/* added round 12: the last error of the plain CM_Get_Child and of failing calls (98 SE left 0 after
		   CM_Get_Child_Ex(root, no machine); 95's CFGMGR32 4.10.1422 leaves it untouched) */
		FARPROC f = fn(m, "CM_Get_Child"), fx = fn(m, "CM_Get_Child_Ex");
		DWORD a[4];
		c = 0;
		a[0] = (DWORD) &c; a[1] = root; a[2] = 0; a[3] = 0;
		if (f)
		{
			P(" r12: CM_Get_Child(root) = %s", gc(f, 3, a, 0xffffffff));
			a[1] = leaf;
			P(" r12: CM_Get_Child(leaf) = %s", gc(f, 3, a, 0xffffffff));
			a[1] = 0x7fff1234;
			P(" r12: CM_Get_Child(bad devnode) = %s", gc(f, 3, a, 0xffffffff));
			a[1] = root; a[2] = 0x80;
			P(" r12: CM_Get_Child(root, flags 0x80) = %s", gc(f, 3, a, 0xffffffff));
		}
		if (fx)
		{
			a[1] = leaf; a[2] = 0; a[3] = 0;
			P(" r12: CM_Get_Child_Ex(leaf, no machine) = %s", gc(fx, 4, a, 0xffffffff));
			a[1] = 0x7fff1234;
			P(" r12: CM_Get_Child_Ex(bad devnode, no machine) = %s", gc(fx, 4, a, 0xffffffff));
		}
	}
}

/******************************** POWRPROF ********************************/

static void dump_key(HKEY root, const char* path, int depth)
{
	HKEY k;
	DWORD i;
	char name[256];
	BYTE data[1024];
	if (RegOpenKeyExA(root, path, 0, KEY_READ, &k))
	{
		P("  key %s: none", path);
		return;
	}
	P("  key %s", path);
	for (i = 0 ; ; i++)
	{
		DWORD nl = sizeof(name), dl = sizeof(data), type;
		char what[300];
		if (RegEnumValueA(k, i, name, &nl, NULL, &type, data, &dl))
			break;
		if (type == REG_SZ)
			P("   '%s' sz '%.200s'", name, (char*) data);
		else
		{
			memset(data + dl, 0x55, sizeof(data) - dl > 0 ? 0 : 0);
			sprintf(what, "   '%s' type %lu len %lu", name, type, dl);
			{
				char line[2100];
				DWORD j, o = 0;
				for (j = 0 ; j < dl && o < sizeof(line) - 3 ; j++)
					o += sprintf(line + o, "%02x", data[j]);
				line[o] = 0;
				P("%s: %s", what, line);
			}
		}
	}
	for (i = 0 ; depth < 3 ; i++)
	{
		char sub[600];
		if (RegEnumKeyA(k, i, name, sizeof(name)))
			break;
		sprintf(sub, "%s\\%s", path, name);
		dump_key(root, sub, depth + 1);
	}
	RegCloseKey(k);
}

static BOOLEAN WINAPI scheme_cb(UINT idx, DWORD nlen, LPSTR name, DWORD dlen, LPSTR desc, void* pol, LPARAM lp)
{
	P("  scheme %u name '%s' (%lu) desc '%s' (%lu)", idx, name ? name : "(null)", nlen, desc ? desc : "(null)", dlen);
	return TRUE;
}

static void t_powrprof(void)
{
	HMODULE m = LoadLibraryA("POWRPROF.DLL");
	static const char* missing[] = { "DllInitialize", "GetAlarmRunPrograms", "SetAlarmRunPrograms", NULL };
	BYTE b[1024], b2[1024];
	UINT id = 0x5555;
	DWORD r;
	int i;
	P("POWRPROF %s", m ? "loaded" : "NOT loaded");
	origin(m);
	if (!m)
		return;
	for (i = 0 ; missing[i] ; i++)
		P(" export %s %s", missing[i], fn(m, missing[i]) ? "present" : "missing");
	{
		BOOLEAN (WINAPI* f)(UINT*) = (void*) fn(m, "GetActivePwrScheme");
		if (f)
		{
			SetLastError(0);
			r = f(&id);
			P(" GetActivePwrScheme = %lu id %u err %lu", r, id, GetLastError());
		}
	}
	{
		BOOLEAN (WINAPI* f)(void*, LPARAM) = (void*) fn(m, "EnumPwrSchemes");
		if (f)
		{
			SetLastError(0);
			r = f(scheme_cb, 0);
			P(" EnumPwrSchemes = %lu err %lu", r, GetLastError());
		}
	}
	{
		BOOLEAN (WINAPI* f)(void*) = (void*) fn(m, "ReadGlobalPwrPolicy");
		if (f)
		{
			memset(b, 0x55, sizeof(b));
			SetLastError(0);
			r = f(b);
			P(" ReadGlobalPwrPolicy = %lu err %lu", r, GetLastError());
			hexline("  GLOBAL_POWER_POLICY", b, sizeof(b));
		}
	}
	{
		BOOLEAN (WINAPI* f)(UINT, void*) = (void*) fn(m, "ReadPwrScheme");
		if (f)
		{
			memset(b, 0x55, sizeof(b));
			SetLastError(0);
			r = f(id == 0x5555 ? 0 : id, b);
			P(" ReadPwrScheme(active) = %lu err %lu", r, GetLastError());
			hexline("  POWER_POLICY", b, sizeof(b));
			SetLastError(0);
			r = f(99, b);
			P(" ReadPwrScheme(99) = %lu err %lu", r, GetLastError());
		}
	}
	{
		BOOLEAN (WINAPI* f)(void*, void*) = (void*) fn(m, "GetCurrentPowerPolicies");
		if (f)
		{
			memset(b, 0x55, sizeof(b));
			memset(b2, 0x55, sizeof(b2));
			SetLastError(0);
			r = f(b, b2);
			P(" GetCurrentPowerPolicies = %lu err %lu", r, GetLastError());
			hexline("  global", b, sizeof(b));
			hexline("  scheme", b2, sizeof(b2));
		}
	}
	{
		BOOLEAN (WINAPI* f)(PUINT, PUINT) = (void*) fn(m, "GetPwrDiskSpindownRange");
		UINT mx = 0x5555, mn = 0x5555;
		if (f)
		{
			SetLastError(0);
			r = f(&mx, &mn);
			P(" GetPwrDiskSpindownRange = %lu max %u min %u err %lu", r, mx, mn, GetLastError());
		}
	}
	{
		BOOLEAN (WINAPI* f)(void*) = (void*) fn(m, "IsAdminOverrideActive");
		if (f)
		{
			memset(b, 0x55, sizeof(b));
			SetLastError(0);
			r = f(b);
			P(" IsAdminOverrideActive = %lu err %lu", r, GetLastError());
			hexline("  ADMINISTRATOR_POWER_POLICY", b, sizeof(b));
		}
	}
	{
		BOOLEAN (WINAPI* f)(void*) = (void*) fn(m, "GetPwrCapabilities");
		if (f)
		{
			memset(b, 0x55, sizeof(b));
			r = f(b);
			P(" GetPwrCapabilities = %lu", r);
			hexline("  SYSTEM_POWER_CAPABILITIES", b, sizeof(b));
		}
	}
	{
		LONG (WINAPI* f)(int, void*, ULONG, void*, ULONG) = (void*) fn(m, "CallNtPowerInformation");
		static const int levels[] = { 0, 1, 4, 5, 6, 10, 11, 12, -1 };
		if (f)
			for (i = 0 ; levels[i] >= 0 ; i++)
			{
				memset(b, 0x55, sizeof(b));
				r = (DWORD) f(levels[i], NULL, 0, b, 256);
				P(" CallNtPowerInformation(%d) = %08lx", levels[i], r);
				hexline("  out", b, 256);
			}
	}
	dump_key(HKEY_CURRENT_USER, "Control Panel\\PowerCfg", 0);
	dump_key(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg", 0);
	{
		/* added round 11 (machine state, not an answer to compare): what APM tells the system, for
		   GetPwrCapabilities' ApmPresent/SystemS1 and CallNtPowerInformation(5) (SYSTEM_BATTERY_STATE) */
		SYSTEM_POWER_STATUS ps;
		BOOL ok;
		memset(&ps, 0x55, sizeof(ps));
		ok = GetSystemPowerStatus(&ps);
		P(" info: GetSystemPowerStatus = %d AC %u flag %u percent %u life %ld full %ld", ok, ps.ACLineStatus,
		  ps.BatteryFlag, ps.BatteryLifePercent, (long) ps.BatteryLifeTime, (long) ps.BatteryFullLifeTime);
	}
	{
		/* added round 12 (machine state): GetSystemPowerStatus is the same on the 98 SE and the 95 machine, yet 98's
		   GetPwrCapabilities says no APM / no S1 / no S5 and 95's KernelEx POWRPROF APM, S1, S5 - which power
		   drivers each machine has: the APM and ACPI devices in the registry and VPOWERD's VxD key */
		static const char* keys[] = { "Enum\\Root\\*PNP0C05", "Enum\\ACPI", "Enum\\Root\\*PNP0C08",
			"System\\CurrentControlSet\\Services\\VxD\\VPOWERD", "System\\CurrentControlSet\\Services\\VxD\\NTKERN", NULL };
		HKEY k;
		char sub[64], line[512];
		DWORD n, j;
		for (i = 0 ; keys[i] ; i++)
		{
			if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, keys[i], 0, KEY_READ, &k))
			{
				P(" info r12: key %s: none", keys[i]);
				continue;
			}
			line[0] = 0;
			for (j = 0 ; j < 16 ; j++)
			{
				n = sizeof(sub);
				if (RegEnumKeyExA(k, j, sub, &n, NULL, NULL, NULL, NULL))
					break;
				if (strlen(line) + strlen(sub) + 2 < sizeof(line))
				{
					strcat(line, " ");
					strcat(line, sub);
				}
			}
			RegCloseKey(k);
			P(" info r12: key %s: subkeys%s", keys[i], line);
		}
	}
}

/******************************** USP10 ********************************/

static void t_usp(void)
{
	HMODULE m = LoadLibraryA("USP10.DLL");
	static const char* names[] = { "UspAllocCache", "UspAllocTemp", NULL };
	FARPROC fr = fn(m, "UspFreeMem");
	int i;
	P("USP10 %s", m ? "loaded" : "NOT loaded");
	origin(m);
	for (i = 0 ; m && names[i] ; i++)
	{
		FARPROC f = fn(m, names[i]);
		DWORD a[2], r, r2;
		void* p = (void*) 0x55555555;
		if (!f)
		{
			P(" %s missing", names[i]);
			continue;
		}
		a[0] = 16;
		a[1] = (DWORD) &p;
		if (!gcall(f, 2, a, &r))
		{
			P(" %s(16, &p): fault", names[i]);
			continue;
		}
		P(" %s(16, &p) = %08lx p %s", names[i], r, p == (void*) 0x55555555 ? "unchanged" : p ? "set" : "NULL");
		if (p && p != (void*) 0x55555555 && !IsBadWritePtr(p, 16))
			P("  p writable for 16 bytes, first DWORD zero %d", *(DWORD*) p == 0);   /* its value is heap content */
		if (fr && p != (void*) 0x55555555)
		{
			a[0] = (DWORD) p;
			P("  UspFreeMem(p) = %s", gc(fr, 1, a, 0xffffffff));
		}
		a[0] = 0;
		a[1] = (DWORD) &p;
		p = (void*) 0x55555555;
		{
			const char* res = gc(f, 2, a, 0xffffffff);
			P(" %s(0, &p) = %s p %s", names[i], res, p == (void*) 0x55555555 ? "unchanged" : p ? "set" : "NULL");
		}
	}
	if (fr)
	{
		DWORD a[1] = { 0 }, r;
		P(" UspFreeMem(NULL) = %s", gc(fr, 1, a, 0xffffffff));
	}
}

/******************************** HID ********************************/

static void t_hid(void)
{
	HMODULE m = LoadLibraryA("HID.DLL");
	static const struct { const char* name; int n; int handle_args; } hd[] = {
		{ "HidD_FlushQueue", 1, 0 }, { "HidD_GetAttributes", 2, 1 }, { "HidD_GetConfiguration", 3, 2 },
		{ "HidD_GetFeature", 3, 2 }, { "HidD_GetIndexedString", 4, 3 }, { "HidD_GetManufacturerString", 3, 2 },
		{ "HidD_GetNumInputBuffers", 2, 1 }, { "HidD_GetPhysicalDescriptor", 3, 2 }, { "HidD_GetPreparsedData", 2, 1 },
		{ "HidD_GetProductString", 3, 2 }, { "HidD_GetSerialNumberString", 3, 2 }, { "HidD_SetConfiguration", 3, 2 },
		{ "HidD_SetFeature", 3, 2 }, { "HidD_SetNumInputBuffers", 2, 0 }, { NULL, 0, 0 } };
	/* HidP_ functions and where their preparsed data argument is */
	static const struct { const char* name; int n, ppd; } hp[] = {
		{ "HidP_GetCaps", 2, 0 }, { "HidP_GetButtonCaps", 4, 3 }, { "HidP_GetSpecificButtonCaps", 7, 6 },
		{ "HidP_GetValueCaps", 4, 3 }, { "HidP_GetSpecificValueCaps", 7, 6 }, { "HidP_GetLinkCollectionNodes", 3, 2 },
		{ "HidP_GetExtendedAttributes", 5, 2 }, { "HidP_GetData", 6, 3 }, { "HidP_SetData", 6, 3 },
		{ "HidP_GetUsages", 8, 5 }, { "HidP_SetUsages", 8, 5 }, { "HidP_UnsetUsages", 8, 5 },
		{ "HidP_GetUsagesEx", 7, 4 }, { "HidP_GetUsageValue", 8, 5 }, { "HidP_SetUsageValue", 8, 5 },
		{ "HidP_GetScaledUsageValue", 8, 5 }, { "HidP_SetScaledUsageValue", 8, 5 },
		{ "HidP_InitializeReportForID", 5, 2 }, { "HidP_MaxUsageListLength", 3, 2 }, { "HidP_MaxDataListLength", 2, 1 },
		{ NULL, 0, 0 } };
	static BYTE junk[4096], out[256];
	char self[MAX_PATH];
	HANDLE fh;
	int i, k;
	P("HID %s", m ? "loaded" : "NOT loaded");
	origin(m);
	if (!m)
		return;
	GetModuleFileNameA(NULL, self, sizeof(self));
	fh = CreateFileA(self, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	for (i = 0 ; hd[i].name ; i++)
	{
		FARPROC f = fn(m, hd[i].name);
		DWORD a[4], r;
		if (!f)
		{
			P(" %s missing", hd[i].name);
			continue;
		}
		for (k = 0 ; k < 2 ; k++)
		{
			memset(out, 0x55, sizeof(out));
			a[0] = k ? (DWORD) INVALID_HANDLE_VALUE : (DWORD) fh;
			a[1] = (DWORD) out;
			a[2] = 64;
			a[3] = 64;
			if (!strcmp(hd[i].name, "HidD_GetIndexedString"))
			{
				a[1] = 1;
				a[2] = (DWORD) out;
			}
			if (!strcmp(hd[i].name, "HidD_SetNumInputBuffers"))
				a[1] = 8;
			{
				const char* res = gc(f, hd[i].n, a, 0xff);
				P(" %s(%s) = %s, out %s", hd[i].name, k ? "INVALID_HANDLE_VALUE" : "file", res,
						out[0] == 0x55 && out[1] == 0x55 ? "unchanged" : "written");
				if (!strcmp(hd[i].name, "HidD_GetConfiguration") && !(out[0] == 0x55 && out[1] == 0x55))
				{
					/* the HIDD_CONFIGURATION cookie: where it points, and which bytes were written */
					MEMORY_BASIC_INFORMATION mi;
					DWORD c = *(DWORD*) out;
					int j, n = 0;
					for (j = 0 ; j < 16 ; j++)
						n += out[j] != 0x55;
					memset(&mi, 0, sizeof(mi));
					VirtualQuery((void*) c, &mi, sizeof(mi));
					P("  cookie in HID.DLL %d, in the caller's buffer %d, NULL %d; bytes written of the first 16: %d",
							mi.AllocationBase == (void*) m, c >= (DWORD) out && c < (DWORD) out + sizeof(out), c == 0, n);
				}
			}
		}
	}
	{
		FARPROC f = fn(m, "HidD_FreePreparsedData");
		DWORD a[1], r;
		if (f)
		{
			a[0] = (DWORD) LocalAlloc(LPTR, 64);
			P(" HidD_FreePreparsedData(LocalAlloc block) = %s", gc(f, 1, a, 0xff));
		}
	}
	for (i = 0 ; hp[i].name ; i++)
	{
		FARPROC f = fn(m, hp[i].name);
		DWORD a[8], r;
		if (!f)
		{
			P(" %s missing", hp[i].name);
			continue;
		}
		/* report type HidP_Input (0), every other argument a writable buffer, then the preparsed data */
		for (k = 0 ; k < 8 ; k++)
			a[k] = (DWORD) out;
		a[0] = hp[i].ppd == 0 ? (DWORD) junk : 0;
		a[hp[i].ppd] = (DWORD) junk;
		P(" %s(junk preparsed data) = %s", hp[i].name, gc(f, hp[i].n, a, 0xffffffff));
		a[hp[i].ppd] = 0;
		P(" %s(NULL preparsed data) = %s", hp[i].name, gc(f, hp[i].n, a, 0xffffffff));
	}
	{
		NTSTATUS (WINAPI* f)(USHORT*, USHORT*, USHORT*, USHORT*, ULONG) = (void*) fn(m, "HidP_UsageListDifference");
		USHORT prev[6] = { 4, 5, 6, 0, 9, 9 }, cur[6] = { 5, 7, 8, 4, 0, 3 }, brk[6], make[6];
		if (f)
		{
			LONG r;
			memset(brk, 0x55, sizeof(brk));
			memset(make, 0x55, sizeof(make));
			r = f(prev, cur, brk, make, 6);
			P(" HidP_UsageListDifference = %08lx break %x %x %x %x %x %x make %x %x %x %x %x %x", r, brk[0], brk[1], brk[2],
					brk[3], brk[4], brk[5], make[0], make[1], make[2], make[3], make[4], make[5]);
			memset(brk, 0x55, sizeof(brk));
			memset(make, 0x55, sizeof(make));
			r = f(prev, cur, brk, make, 2);
			P(" HidP_UsageListDifference(len 2) = %08lx break %x %x %x make %x %x %x", r, brk[0], brk[1], brk[2], make[0],
					make[1], make[2]);
		}
	}
	CloseHandle(fh);
}

/******************************** STI ********************************/

typedef struct { const struct sti_vt* v; } sti_obj;
struct sti_vt
{
	HRESULT (WINAPI* QueryInterface)(sti_obj*, REFIID, void**);
	ULONG (WINAPI* AddRef)(sti_obj*);
	ULONG (WINAPI* Release)(sti_obj*);
	HRESULT (WINAPI* Initialize)(sti_obj*, HINSTANCE, DWORD);
	HRESULT (WINAPI* GetDeviceList)(sti_obj*, DWORD, DWORD, DWORD*, void**);
	HRESULT (WINAPI* GetDeviceInfo)(sti_obj*, void*, void**);
	HRESULT (WINAPI* CreateDevice)(sti_obj*, void*, DWORD, void**, void*);
	HRESULT (WINAPI* GetDeviceValue)(sti_obj*, void*, void*, DWORD*, BYTE*, DWORD*);
	HRESULT (WINAPI* SetDeviceValue)(sti_obj*, void*, void*, DWORD, BYTE*, DWORD);
	HRESULT (WINAPI* GetSTILaunchInformation)(sti_obj*, void*, DWORD*, void*);
	HRESULT (WINAPI* RegisterLaunchApplication)(sti_obj*, void*, void*);
	HRESULT (WINAPI* UnregisterLaunchApplication)(sti_obj*, void*);
	HRESULT (WINAPI* EnableHwNotifications)(sti_obj*, const void*, BOOL);
	HRESULT (WINAPI* GetHwNotificationState)(sti_obj*, const void*, BOOL*);
	HRESULT (WINAPI* RefreshDeviceBus)(sti_obj*, const void*);
	HRESULT (WINAPI* LaunchApplicationForDevice)(sti_obj*, void*, void*, void*);
	HRESULT (WINAPI* SetupDeviceParameters)(sti_obj*, void*);
	HRESULT (WINAPI* WriteToErrorLog)(sti_obj*, DWORD, const void*);
};

#define STI_CLASS "System\\CurrentControlSet\\Services\\Class\\K98STI"

/* device values of a device key made for the test (Services\Class\K98STI, removed again; added round 10) */
static void sti_value_get(sti_obj* s, BOOL w, const char* what, const void* dev, const void* val, BOOL nodata,
                          BOOL nocb, DWORD cb0)
{
	BYTE data[16];
	DWORD type = 0x5555, cb = cb0;
	HRESULT hr;
	memset(data, 0xcc, sizeof(data));
	/* guarded (round 11): 98 SE's ANSI object faults on "ICMProfile, size 3" (s98l k98auxp.fault.txt), which ended
	   the probe there; now that case prints "fault" and the rest is measured. Lines without a fault are unchanged. */
	if (setjmp(jb))
	{
		P("  values GetDeviceValue(%s) = fault", what);
		return;
	}
	guarded = 1;
	hr = s->v->GetDeviceValue(s, (void*) dev, (void*) val, &type, nodata ? NULL : data, nocb ? NULL : &cb);
	guarded = 0;
	P("  values GetDeviceValue(%s) = %08lx type %lu cb %lu data %02x%02x%02x%02x%02x%02x%02x%02x", what, hr, type, cb,
	  data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7]);
}

static void sti_values(sti_obj* s, BOOL w)
{
	const void* dev = w ? (const void*) L"K98STI" : (const void*) "K98STI";
	const void* icm = w ? (const void*) L"ICMProfile" : (const void*) "ICMProfile";
	const void* other = w ? (const void*) L"K98Other" : (const void*) "K98Other";
	HKEY k;
	HRESULT hr;
	if (RegCreateKeyA(HKEY_LOCAL_MACHINE, STI_CLASS, &k))
	{
		P("  values: no test key");
		return;
	}
	RegCloseKey(k);
	sti_value_get(s, w, "device key, no value", dev, icm, FALSE, FALSE, 16);
	P("  values DeviceData after a get: %s", RegOpenKeyA(HKEY_LOCAL_MACHINE, STI_CLASS "\\DeviceData", &k) ? "none" :
	  (RegCloseKey(k), "made"));
	hr = s->v->SetDeviceValue(s, (void*) dev, (void*) icm, REG_BINARY, (BYTE*) "k98.icm\0", 9);
	P("  values SetDeviceValue(ICMProfile, binary) = %08lx", hr);
	if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, STI_CLASS "\\DeviceData", &k))
	{
		BYTE d[32];
		DWORD l = sizeof(d), t = 0;
		LONG e = RegQueryValueExA(k, "ICMProfile", NULL, &t, d, &l);
		P("  values registry ICMProfile: %s type %lu size %lu", e ? "none" : "set", t, e ? 0 : l);
		RegCloseKey(k);
	}
	if (SUCCEEDED(hr))
	{
		sti_value_get(s, w, "ICMProfile", dev, icm, FALSE, FALSE, 16);
		sti_value_get(s, w, "ICMProfile, size 3", dev, icm, FALSE, FALSE, 3);
		sti_value_get(s, w, "ICMProfile, NULL data", dev, icm, TRUE, FALSE, 0);
		sti_value_get(s, w, "ICMProfile, NULL size", dev, icm, FALSE, TRUE, 16);
	}
	else
	{
		/* the ANSI object cannot set values: put one there for the get cases */
		if (!RegCreateKeyA(HKEY_LOCAL_MACHINE, STI_CLASS "\\DeviceData", &k))
		{
			RegSetValueExA(k, "ICMProfile", 0, REG_BINARY, (const BYTE*) "k98.icm\0", 9);
			RegCloseKey(k);
		}
		sti_value_get(s, w, "ICMProfile (set by the probe)", dev, icm, FALSE, FALSE, 16);
		sti_value_get(s, w, "ICMProfile, size 3", dev, icm, FALSE, FALSE, 3);
	}
	sti_value_get(s, w, "missing value", dev, other, FALSE, FALSE, 16);
	hr = s->v->SetDeviceValue(s, (void*) dev, (void*) other, REG_DWORD, (BYTE*) "\1\2\3\4", 4);
	P("  values SetDeviceValue(dword) = %08lx", hr);
	hr = s->v->SetDeviceValue(s, (void*) dev, (void*) other, REG_BINARY, (BYTE*) "", 0);
	P("  values SetDeviceValue(size 0) = %08lx", hr);
	sti_value_get(s, w, "size 0 value", dev, other, FALSE, FALSE, 16);
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, STI_CLASS "\\DeviceData");
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, STI_CLASS);
}

static void sti_methods(sti_obj* s, BOOL w)
{
	const void* dev = w ? (const void*) L"K98NOSUCHDEVICE" : (const void*) "K98NOSUCHDEVICE";
	const void* app = w ? (const void*) L"K98AUXP Test" : (const void*) "K98AUXP Test";
	const void* cmd = w ? (const void*) L"C:\\K98AUXP.EXE /sti" : (const void*) "C:\\K98AUXP.EXE /sti";
	DWORD n = 0x5555, type = 0, cb = 4, code = 0x5555;
	void* buf = (void*) 0x55555555;
	BYTE data[16];
	WCHAR ev[128];
	BOOL st = 0x55;
	HRESULT hr;
	HKEY k;
	hr = s->v->GetDeviceList(s, 0, 0, &n, &buf);
	P("  GetDeviceList(0, 0) = %08lx count %lu buffer %s", hr, n, buf == (void*) 0x55555555 ? "unchanged" : buf ? "set" : "NULL");
	if (SUCCEEDED(hr) && buf && buf != (void*) 0x55555555)
		LocalFree(buf);
	n = 0x5555;
	buf = (void*) 0x55555555;
	hr = s->v->GetDeviceList(s, 0x00010000, 0, &n, &buf);   /* StiDeviceTypeScanner, as GET_STIDEVICE_TYPE */
	P("  GetDeviceList(scanner) = %08lx count %lu", hr, n);
	if (SUCCEEDED(hr) && buf && buf != (void*) 0x55555555)
		LocalFree(buf);
	buf = (void*) 0x55555555;
	hr = s->v->GetDeviceInfo(s, (void*) dev, &buf);
	P("  GetDeviceInfo(unknown) = %08lx buffer %s", hr, buf == (void*) 0x55555555 ? "unchanged" : buf ? "set" : "NULL");
	buf = (void*) 0x55555555;
	hr = s->v->CreateDevice(s, (void*) dev, 1, &buf, NULL);
	P("  CreateDevice(unknown) = %08lx device %s", hr, buf == (void*) 0x55555555 ? "unchanged" : buf ? "set" : "NULL");
	hr = s->v->GetDeviceValue(s, (void*) dev, (void*) dev, &type, data, &cb);
	P("  GetDeviceValue(unknown) = %08lx", hr);
	hr = s->v->SetDeviceValue(s, (void*) dev, (void*) dev, REG_DWORD, data, 4);
	P("  SetDeviceValue(unknown) = %08lx", hr);
	ev[0] = 0;
	hr = s->v->GetSTILaunchInformation(s, ev, &code, ev + 64);
	P("  GetSTILaunchInformation = %08lx code %lu", hr, code);
	hr = s->v->EnableHwNotifications(s, dev, TRUE);
	P("  EnableHwNotifications(unknown) = %08lx", hr);
	hr = s->v->GetHwNotificationState(s, dev, &st);
	P("  GetHwNotificationState(unknown) = %08lx state %d", hr, st);
	hr = s->v->RefreshDeviceBus(s, NULL);
	P("  RefreshDeviceBus(NULL) = %08lx", hr);
	hr = s->v->RefreshDeviceBus(s, dev);
	P("  RefreshDeviceBus(unknown) = %08lx", hr);
	hr = s->v->LaunchApplicationForDevice(s, (void*) dev, (void*) app, NULL);
	P("  LaunchApplicationForDevice(unknown) = %08lx", hr);
	hr = s->v->WriteToErrorLog(s, 1, w ? (const void*) L"k98auxp" : (const void*) "k98auxp");
	P("  WriteToErrorLog = %08lx", hr);
	hr = s->v->RegisterLaunchApplication(s, (void*) app, (void*) cmd);
	P("  RegisterLaunchApplication = %08lx", hr);
	if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\StillImage\\Registered Applications",
			0, KEY_READ, &k))
	{
		char v[512];
		DWORD l = sizeof(v), t;
		LONG e = RegQueryValueExA(k, "K98AUXP Test", NULL, &t, (BYTE*) v, &l);
		P("   Registered Applications value: %s", e ? "none" : v);
		RegCloseKey(k);
	}
	else
		P("   Registered Applications key: none");
	hr = s->v->UnregisterLaunchApplication(s, (void*) app);
	P("  UnregisterLaunchApplication = %08lx", hr);
	hr = s->v->UnregisterLaunchApplication(s, (void*) app);
	P("  UnregisterLaunchApplication again = %08lx", hr);
	sti_values(s, w);
}

static void t_sti(void)
{
	HMODULE m = LoadLibraryA("STI.DLL");
	static const char* names[] = { "StiCreateInstanceA", "StiCreateInstanceW", "StiCreateInstance", NULL };
	static const DWORD vers[] = { 0, 2, 0x01000002 };
	static const GUID iunk = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
	static const GUID icf = { 1, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
	static const GUID clsid_sti = { 0xb323f8e0, 0x2e68, 0x11d0, { 0x90, 0xea, 0x00, 0xaa, 0x00, 0x60, 0xf8, 0x6c } };
	int i, j;
	P("STI %s", m ? "loaded" : "NOT loaded");
	origin(m);
	if (!m)
		return;
	for (i = 0 ; names[i] ; i++)
	{
		HRESULT (WINAPI* f)(HINSTANCE, DWORD, sti_obj**, void*) = (void*) fn(m, names[i]);
		if (!f)
		{
			P(" %s missing", names[i]);
			continue;
		}
		for (j = 0 ; j < 3 ; j++)
		{
			sti_obj* s = (sti_obj*) 0x55555555;
			HRESULT hr = f(GetModuleHandleA(NULL), vers[j], &s, NULL);
			P(" %s(version %08lx) = %08lx object %s", names[i], vers[j], hr, s == (sti_obj*) 0x55555555 ? "unchanged" :
					s ? "set" : "NULL");
			if (SUCCEEDED(hr) && s && s != (sti_obj*) 0x55555555)
			{
				void* q = NULL;
				HRESULT qh = s->v->QueryInterface(s, &iunk, &q);
				P("  QueryInterface(IUnknown) = %08lx same %d", qh, q == (void*) s);
				if (SUCCEEDED(qh))
					s->v->Release(s);
				if (j == 2 || (i != 1 && j == 1))
					sti_methods(s, i == 1);
				P("  Release = %lu", s->v->Release(s));
			}
		}
		{
			sti_obj* s = (sti_obj*) 0x55555555;
			HRESULT hr = f(GetModuleHandleA(NULL), 2, &s, (void*) &s);
			P(" %s(outer unknown) = %08lx object %s", names[i], hr, s == (sti_obj*) 0x55555555 ? "unchanged" : s ? "set" : "NULL");
		}
	}
	{
		HRESULT (WINAPI* f)(REFCLSID, REFIID, void**) = (void*) fn(m, "DllGetClassObject");
		HRESULT (WINAPI* can)(void) = (void*) fn(m, "DllCanUnloadNow");
		if (f)
		{
			void* p = NULL;
			HRESULT hr = f(&clsid_sti, &icf, &p);
			P(" DllGetClassObject(CLSID_Sti, IClassFactory) = %08lx object %s", hr, p ? "set" : "NULL");
			if (SUCCEEDED(hr) && p)
				((ULONG (WINAPI**)(void*)) *(void**) p)[2](p);
			p = NULL;
			hr = f(&iunk, &icf, &p);
			P(" DllGetClassObject(other class) = %08lx", hr);
		}
		if (can)
			P(" DllCanUnloadNow = %08lx", can());
	}
}

/******************************** IPHLPAPI ********************************/

typedef struct { DWORD Index; WCHAR Name[128]; } k98_IAIM;

static void t_iphlpapi(void)
{
	HMODULE m = LoadLibraryA("IPHLPAPI.DLL");
	DWORD (WINAPI* gii)(void*, ULONG*) = (void*) fn(m, "GetInterfaceInfo");
	DWORD (WINAPI* gai)(WCHAR*, ULONG*) = (void*) fn(m, "GetAdapterIndex");
	BOOL (WINAPI* rtt)(DWORD, ULONG*, ULONG, ULONG*) = (void*) fn(m, "GetRTTAndHopCount");
	DWORD (WINAPI* gbr)(DWORD, DWORD, void*) = (void*) fn(m, "GetBestRoute");
	static BYTE buf[8192];
	P("IPHLPAPI %s", m ? "loaded" : "NOT loaded");
	origin(m);
	if (!m)
		return;
	if (gai)
	{
		ULONG len = sizeof(buf), idx;
		DWORD r;
		int i, n = 0;
		if (gii && !gii(buf, &len))
		{
			n = *(LONG*) buf;
			for (i = 0 ; i < n && i < 8 ; i++)
			{
				k98_IAIM* a = (k98_IAIM*) (buf + 4) + i;
				idx = 0x5555;
				r = gai(a->Name, &idx);
				P(" GetAdapterIndex(adapter %d of GetInterfaceInfo) = %lu index same %d", i, r, idx == a->Index);
			}
		}
		P(" GetInterfaceInfo adapters %d", n);
		idx = 0x5555;
		r = gai(L"K98 no such adapter", &idx);
		P(" GetAdapterIndex(unknown) = %lu index %lx", r, idx);
		r = gai(NULL, &idx);
		P(" GetAdapterIndex(NULL) = %lu", r);
	}
	else
		P(" GetAdapterIndex missing");
	if (rtt)
	{
		ULONG hops = 0x5555, t = 0x5555;
		BOOL r;
		BYTE route[64];
		SetLastError(0);
		r = rtt(0x0100007f, &hops, 4, &t);
		P(" GetRTTAndHopCount(127.0.0.1, 4) = %d hops %lu err %lu", r, hops, GetLastError());
		if (gbr && !gbr(0x08080808, 0, route))
		{
			DWORD gw = *(DWORD*) (route + 12);
			hops = 0x5555;
			SetLastError(0);
			r = rtt(gw, &hops, 4, &t);
			P(" GetRTTAndHopCount(gateway, 4) = %d hops %lu err %lu", r, hops, GetLastError());
		}
		hops = 0x5555;
		SetLastError(0);
		r = rtt(0x010000c0 | 0x00020000, &hops, 2, &t);   /* 192.0.2.1 (documentation range) */
		P(" GetRTTAndHopCount(192.0.2.1, 2) = %d hops %lx err %lu", r, hops, GetLastError());
		SetLastError(0);
		r = rtt(0x0100007f, NULL, 4, &t);
		P(" GetRTTAndHopCount(NULL hops) = %d err %lu", r, GetLastError());
		SetLastError(0);
		r = rtt(0x0100007f, &hops, 0, &t);
		P(" GetRTTAndHopCount(MaxHops 0) = %d err %lu", r, GetLastError());
	}
	else
		P(" GetRTTAndHopCount missing");
}

/******************************** argument counts (98 only) ********************************/

static void t_args(void)
{
	static const struct { const char* dll; const char* name; } t[] = {
		{ "POWRPROF.DLL", "DllInitialize" }, { "POWRPROF.DLL", "GetAlarmRunPrograms" },
		{ "POWRPROF.DLL", "SetAlarmRunPrograms" }, { "USP10.DLL", "UspDllControl" }, { NULL, NULL } };
	int i;
	P("argument bytes (16 zero arguments):");
	for (i = 0 ; t[i].dll ; i++)
	{
		FARPROC f = fn(LoadLibraryA(t[i].dll), t[i].name);
		if (!f)
			P(" %s %s missing", t[i].dll, t[i].name);
		else
			P(" %s %s %d", t[i].dll, t[i].name, stack_bytes(f));
	}
}

int main(int argc, char** argv)
{
	char log[MAX_PATH], *s;
	OSVERSIONINFOA v;
	GetModuleFileNameA(NULL, log, sizeof(log));
	s = strrchr(log, '\\');
	strcpy(s + 1, "k98auxp.log");
	g = fopen(log, "w");
	if (!g)
		return 1;
	SetUnhandledExceptionFilter(filter);
	v.dwOSVersionInfoSize = sizeof(v);
	GetVersionExA(&v);
	P("k98auxp: Windows %lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber & 0xffff);
	if (argc > 1 && !strcmp(argv[1], "args"))
	{
		t_args();
		P("k98auxp: done");
		fclose(g);
		return 0;
	}
	t_cfgmgr();
	t_powrprof();
	t_usp();
	t_hid();
	t_sti();
	t_iphlpapi();
	P("k98auxp: done");
	fclose(g);
	return 0;
}
