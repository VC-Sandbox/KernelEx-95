/*
 *  k98dev - CFGMGR32 and SETUPAPI test (GPL v2): the device tree (CM_*), device information sets (SetupDi*) and
 *  INF parsing (SetupOpenInfFile & co. on an INF the test writes). Windows 98 SE's own DLLs, or on Windows 95
 *  KernelEx's aux95 ones. The INF part must give the same lines on both; devices differ with the hardware.
 *  Then (each line one result, error codes included, for a line-by-line diff of a 98 and a 95 log): machine names
 *  in the *Ex functions (NULL, "", unknown, own name, too long, Reserved, argument checks before the machine), the
 *  argument count of SetupDiGetClassDevsExA/W (6 on Windows 98 SE: called through its own typedef here, as later
 *  setupapi.h files declare 7), adding to existing sets (SetupDiOpenDeviceInfo,
 *  SetupDiCreateDeviceInfo + properties + registering - the test removes the
 *  ROOT\K98DEVTEST device it creates), install/class install parameters, hardware profiles, class keys, more INF
 *  functions (%dirid%s, target paths for directory IDs, source disks, appending, [Version] information, INF styles
 *  and lists), compressed files (SZDD, a cabinet), a file queue with every notification, installing an INF section
 *  (files, AddReg/DelReg/UpdateInis under HKCU\Software\K98DEV, removed again), disk space and source lists,
 *  argument checks (NULL handles and contexts), file logs, SetupCopyOEMInf (the oem<n>.inf files it makes in the INF
 *  folder are removed again), the internal helpers (pSetupGuidFromString, ...), INF styles and syntax errors, the
 *  source lookups of copy lines, NULL buffers (size requests) and the error code each function leaves.
 *  Unattended: each part runs in its own thread under a watchdog (STEP_SECONDS; "TIMEOUT in <step>" in the log,
 *  the part's windows listed and cancelled, then the part is ended), exceptions are logged, a call that crashes
 *  Windows 98 SE runs in a child process, the queue callbacks answer everything themselves, and no device that Plug
 *  and Play would enumerate is left behind (on 98 SE the earlier version hung in the default queue callback and
 *  its device tests made Plug and Play reinstall SWENUM and offer K98DEVTEST to the Add New Hardware wizard).
 *  Files go to the TEMP folder. Output k98dev.log in the current directory. Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98dev.exe k98dev.c
 *      -lcfgmgr32 -lsetupapi -ladvapi32 -luser32 -lkernel32   (cfgmgr32 first: mingw's libsetupapi also has CM_*)
 */
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

/* The log is written with WriteFile, not through a FILE: the watchdog below may end a blocked test thread, and a
   thread ended inside fprintf would leave the C runtime's lock of the file held. Lines end in CR LF, as before. The
   last error is kept: lines print it after other calls. */
static HANDLE g = INVALID_HANDLE_VALUE;
static void P(const char* f, ...)
{
	static char o[8200];
	char b[4096];
	va_list a;
	int n, i, k = 0;
	DWORD e = GetLastError(), w;
	va_start(a, f);
	n = vsnprintf(b, sizeof(b), f, a);
	va_end(a);
	if (n < 0 || n >= (int) sizeof(b))
		n = sizeof(b) - 1;
	b[n] = 0;
	for (i = 0 ; i < n ; i++)
	{
		if (b[i] == '\n')
			o[k++] = '\r';
		o[k++] = b[i];
	}
	o[k++] = '\r';
	o[k++] = '\n';
	WriteFile(g, o, k, &w, NULL);
	SetLastError(e);
}

/* Unattended runs: every test part runs in its own thread; the main thread waits STEP_SECONDS for it. When a part
   blocks (a prompt, an invisible dialog, a wait inside the DLL), the log gets "TIMEOUT in <where>" (the last
   WHERE() label), the part's windows are listed and sent IDCANCEL and WM_CLOSE, and after 10 more seconds the
   thread is ended; the next part runs. The probe asks for no input anywhere (own queue callbacks, no UI flags). */
#define STEP_SECONDS 30
static const char* volatile g_where = "";
#define WHERE(s) (g_where = (s))
static DWORD g_step_thread;

static BOOL CALLBACK close_step_window(HWND w, LPARAM l)
{
	char cls[64] = "", title[128] = "";
	if (GetWindowThreadProcessId(w, NULL) != g_step_thread)
		return TRUE;
	GetClassNameA(w, cls, sizeof(cls));
	/* not GetWindowText: it would wait for the blocked thread to answer WM_GETTEXT */
	SendMessageTimeoutA(w, WM_GETTEXT, sizeof(title), (LPARAM) title, SMTO_ABORTIFHUNG, 1000, NULL);
	P("  window class \"%s\" title \"%s\" visible %d", cls, title, IsWindowVisible(w) != 0);
	PostMessageA(w, WM_COMMAND, IDCANCEL, 0);
	PostMessageA(w, WM_CLOSE, 0, 0);
	(*(int*) l)++;
	return TRUE;
}

/* an exception in a test thread (a DLL calling a NULL callback, ...) ends that thread only */
static LONG WINAPI step_fault(EXCEPTION_POINTERS* x)
{
	P("EXCEPTION %08lx at %p in %s", x->ExceptionRecord->ExceptionCode, x->ExceptionRecord->ExceptionAddress, g_where);
	if (GetCurrentThreadId() == g_step_thread)
		ExitThread(2);
	return EXCEPTION_EXECUTE_HANDLER;
}

/* a call that may crash runs in a child process (k98dev /child <name>): it writes one line into k98child.txt,
   which the parent copies into the log; a crash gives "crashed <code>" */
static int child_main(const char* name);
static void child(const char* name)
{
	char cmd[MAX_PATH + 64], line[512] = "";
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	DWORD code = 99, n = 0;
	HANDLE f;
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	DeleteFileA("k98child.txt");
	GetModuleFileNameA(NULL, cmd, MAX_PATH);
	sprintf(cmd + strlen(cmd), " /child %s", name);
	if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
	{
		P("%s: child not started, error %lu", name, GetLastError());
		return;
	}
	if (WaitForSingleObject(pi.hProcess, STEP_SECONDS * 1000) == WAIT_TIMEOUT)
	{
		P("%s: TIMEOUT (child ended)", name);
		TerminateProcess(pi.hProcess, 98);
		WaitForSingleObject(pi.hProcess, 5000);
	}
	GetExitCodeProcess(pi.hProcess, &code);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	f = CreateFileA("k98child.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f != INVALID_HANDLE_VALUE)
	{
		ReadFile(f, line, sizeof(line) - 1, &n, NULL);
		line[n] = 0;
		CloseHandle(f);
	}
	if (n)
		P("%s", line);
	else
		P("%s: crashed %08lx", name, code);
}

static DWORD WINAPI step_thread(LPVOID p)
{
	((void (*)(void)) p)();
	return 0;
}

static void run_step(const char* name, void (*fn)(void))
{
	HANDLE h;
	DWORD t;
	g_where = name;
	h = CreateThread(NULL, 0x100000, step_thread, (LPVOID) fn, 0, &g_step_thread);
	if (!h)
	{
		fn();
		return;
	}
	for (t = 0 ; WaitForSingleObject(h, 1000) == WAIT_TIMEOUT ; t++)
	{
		if (t == STEP_SECONDS)
		{
			int n = 0;
			P("TIMEOUT in %s", g_where);
			EnumWindows(close_step_window, (LPARAM) &n);
			P("  %d window(s)", n);
		}
		else if (t == STEP_SECONDS + 10)
		{
			P("  still blocked: thread ended");
			TerminateThread(h, 1);
			break;
		}
	}
	CloseHandle(h);
}

static const char inf_text[] =
	"; a test INF\r\n"
	"[Version]\r\n"
	"Signature=\"$CHICAGO$\"\r\n"
	"Class=TestClass ; comment after\r\n"
	"\r\n"
	"[Main]\r\n"
	"Key1 = value1, value2 ,  value3\r\n"
	"Key2=\"quoted, with comma\",\"say \"\"hi\"\"\"\r\n"
	"KeyNum = 0x1F, -12, 077, abc\r\n"
	"NoKeyLine, second, third\r\n"
	"Key3 = %Str1%, %STR2%, %%literal%%, %Missing%\r\n"
	"Key4 = long, line \\\r\n"
	"   continued, here\r\n"
	"Empty =\r\n"
	"Key1 = again\r\n"
	"Bin = 0a, ff, 7\r\n"
	"  ; only a comment\r\n"
	"\"Quoted Key\" = q\r\n"
	"[Main]\r\n"
	"Merged = yes\r\n"
	"[Strings]\r\n"
	"Str1 = \"First String\"\r\n"
	"str2 = second\r\n";

static void dump_line(INFCONTEXT* c)
{
	char s[512];
	DWORD n = GetLastError(), req = 0, k;
	DWORD cnt = SetupGetFieldCount(c);
	char line[2048] = "";
	for (k = 0 ; k <= cnt ; k++)
	{
		BOOL r = SetupGetStringFieldA(c, k, s, sizeof(s), &req);
		sprintf(line + strlen(line), " [%lu:%s%s]", k, r ? s : "FAIL", r ? "" : "");
	}
	SetupGetLineTextA(c, NULL, NULL, NULL, s, sizeof(s), &req);
	P("  fields %lu:%s | text \"%s\" (%lu)", cnt, line, s, req);
	(void) n;
}

static void t_inf(void)
{
	char path[MAX_PATH], s[256];
	HANDLE f;
	DWORD w, req;
	HINF inf;
	INFCONTEXT c, c2;
	INT iv;
	BYTE bin[16];
	UINT err = 0;
	BOOL r;
	int i;

	P("[INF]");
	GetTempPathA(sizeof(path), path);
	lstrcatA(path, "K98DEV.INF");
	f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	WriteFile(f, inf_text, sizeof(inf_text) - 1, &w, NULL);
	CloseHandle(f);
	inf = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, &err);
	P("SetupOpenInfFileA = %s err %lu line %u", inf != INVALID_HANDLE_VALUE ? "ok" : "FAIL", inf != INVALID_HANDLE_VALUE ? 0 : GetLastError(), err);
	if (inf == INVALID_HANDLE_VALUE)
		return;
	P("SetupOpenInfFileA(class OtherClass) = %s", SetupOpenInfFileA(path, "OtherClass", INF_STYLE_WIN4, &err) != INVALID_HANDLE_VALUE ? "ok" : "refused");
	P("line counts: Main %ld Version %ld Strings %ld Nope %ld", SetupGetLineCountA(inf, "Main"), SetupGetLineCountA(inf, "version"),
			SetupGetLineCountA(inf, "Strings"), SetupGetLineCountA(inf, "Nope"));
	for (i = 0 ; i < 20 ; i++)
	{
		if (!SetupGetLineByIndexA(inf, "Main", i, &c))
		{
			P("line %d: end, err %lu", i, GetLastError());
			break;
		}
		P("line %d:", i);
		dump_line(&c);
	}
	r = SetupFindFirstLineA(inf, "Main", "key1", &c);
	P("SetupFindFirstLineA(Main, key1) = %d line %lu", r, r ? c.Line : 0);
	r = r && SetupFindNextMatchLineA(&c, "Key1", &c2);
	P("SetupFindNextMatchLineA(Key1) = %d line %lu", r, r ? c2.Line : 0);
	r = SetupFindFirstLineA(inf, "Main", "Nokey", &c);
	P("SetupFindFirstLineA(Main, Nokey) = %d err %lu", r, r ? 0 : GetLastError());
	r = SetupFindFirstLineA(inf, "Nope", NULL, &c);
	P("SetupFindFirstLineA(Nope) = %d err %lu", r, r ? 0 : GetLastError());
	if (SetupFindFirstLineA(inf, "Main", "KeyNum", &c))
		for (i = 1 ; i <= 4 ; i++)
		{
			iv = 12345;
			r = SetupGetIntField(&c, i, &iv);
			P("SetupGetIntField(KeyNum, %d) = %d %d err %lu", i, r, iv, r ? 0 : GetLastError());
		}
	if (SetupFindFirstLineA(inf, "Main", "Key1", &c))
	{
		char ms[256];
		r = SetupGetMultiSzFieldA(&c, 2, ms, sizeof(ms), &req);
		P("SetupGetMultiSzFieldA(Key1, 2) = %d size %lu \"%s\" \"%s\"", r, req, ms, ms + strlen(ms) + 1);
		r = SetupGetStringFieldA(&c, 9, s, sizeof(s), &req);
		P("SetupGetStringFieldA(Key1, 9) = %d err %lu", r, r ? 0 : GetLastError());
		r = SetupGetStringFieldA(&c, 1, s, 3, &req);
		P("SetupGetStringFieldA(Key1, 1, small) = %d err %lu need %lu", r, r ? 0 : GetLastError(), req);
	}
	if (SetupFindFirstLineA(inf, "Main", "Bin", &c))
	{
		r = SetupGetBinaryField(&c, 1, bin, sizeof(bin), &req);
		P("SetupGetBinaryField(Bin) = %d size %lu %02x %02x %02x", r, req, bin[0], bin[1], bin[2]);
	}
	r = SetupGetLineTextA(NULL, inf, "Main", "Key3", s, sizeof(s), &req);
	P("SetupGetLineTextA(Main, Key3) = %d \"%s\"", r, s);
	SetupCloseInfFile(inf);
	DeleteFileA(path);
}

static void t_cm(void)
{
	DEVINST root, dn, child;
	char id[MAX_DEVICE_ID_LEN], buf[1024];
	ULONG st, pr, len, type, n = 0, depth;
	CONFIGRET r;

	P("[CFGMGR32]");
	r = CM_Locate_DevNodeA(&root, NULL, 0);
	CM_Get_Device_IDA(root, id, sizeof(id), 0);
	P("CM_Locate_DevNodeA(root) = %lx \"%s\"", r, id);
	r = CM_Get_Child(&child, root, 0);
	P("CM_Get_Child(root) = %lx", r);
	for (dn = child ; r == CR_SUCCESS && n < 200 ; n++)
	{
		DEVINST next;
		if (CM_Get_Sibling(&next, dn, 0) != CR_SUCCESS)
		{
			n++;
			break;
		}
		dn = next;
	}
	P("children of the root: %lu", n);
	if (CM_Get_Child(&child, root, 0) == CR_SUCCESS)
	{
		DEVINST parent = 0;
		CM_Get_Device_IDA(child, id, sizeof(id), 0);
		CM_Get_DevNode_Status(&st, &pr, child, 0);
		CM_Get_Parent(&parent, child, 0);
		CM_Get_Depth(&depth, child, 0);
		P("first child \"%s\" status has DN_STARTED %d problem %lu parent is root %d depth %lu", id, (st & DN_STARTED) != 0, pr,
				parent == root, depth);
		r = CM_Locate_DevNodeA(&dn, id, 0);
		P("CM_Locate_DevNodeA(that id) = %lx same %d", r, dn == child);
		len = sizeof(buf);
		r = CM_Get_DevNode_Registry_PropertyA(child, CM_DRP_DEVICEDESC, &type, buf, &len, 0);
		P("DEVICEDESC = %lx type %lu len>0 %d", r, type, len > 0);
		len = sizeof(buf);
		r = CM_Get_DevNode_Registry_PropertyA(child, CM_DRP_HARDWAREID, &type, buf, &len, 0);
		P("HARDWAREID = %lx type %lu", r, type);
		len = 0;
		r = CM_Get_DevNode_Registry_PropertyA(child, CM_DRP_DEVICEDESC, &type, NULL, &len, 0);
		P("DEVICEDESC size query = %lx len>0 %d", r, len > 0);
		len = sizeof(buf);
		r = CM_Get_DevNode_Registry_PropertyA(child, CM_DRP_FRIENDLYNAME + 40, &type, buf, &len, 0);
		P("bad property = %lx", r);
	}
	r = CM_Locate_DevNodeA(&dn, "NO\\SUCH\\DEVICE", 0);
	P("CM_Locate_DevNodeA(missing) = %lx", r);
	r = CM_Get_Device_ID_List_SizeA(&len, NULL, 0);
	P("CM_Get_Device_ID_List_SizeA = %lx size>100 %d", r, len > 100);
	P("CM_Get_Version = %x", CM_Get_Version());
}

static void t_setupdi(void)
{
	HDEVINFO s;
	SP_DEVINFO_DATA d;
	DWORD i, n = 0, req, type;
	char id[MAX_DEVICE_ID_LEN], buf[512], name[64];
	GUID gl[64];
	static const GUID system_class = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
	BOOL r;

	P("[SETUPAPI devices]");
	s = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
	P("SetupDiGetClassDevsA(all, present) = %s", s != INVALID_HANDLE_VALUE ? "ok" : "FAIL");
	if (s != INVALID_HANDLE_VALUE)
	{
		d.cbSize = sizeof(d);
		for (i = 0 ; SetupDiEnumDeviceInfo(s, i, &d) ; i++)
		{
			if (i < 3)
			{
				SetupDiGetDeviceInstanceIdA(s, &d, id, sizeof(id), &req);
				r = SetupDiGetDeviceRegistryPropertyA(s, &d, SPDRP_CLASS, &type, (BYTE*) buf, sizeof(buf), &req);
				P("  \"%s\" class %s", id, r ? buf : "-");
			}
			n++;
		}
		P("devices %lu (>5 %d), end err %lu", n, n > 5, GetLastError());
		SetupDiDestroyDeviceInfoList(s);
	}
	s = SetupDiGetClassDevsA(&system_class, NULL, NULL, DIGCF_PRESENT);
	n = 0;
	d.cbSize = sizeof(d);
	for (i = 0 ; s != INVALID_HANDLE_VALUE && SetupDiEnumDeviceInfo(s, i, &d) ; i++)
		n++;
	P("System class devices %lu (>2 %d)", n, n > 2);
	if (n)
	{
		SetupDiEnumDeviceInfo(s, 0, &d);
		r = SetupDiGetDeviceRegistryPropertyA(s, &d, SPDRP_CLASSGUID, &type, (BYTE*) buf, sizeof(buf), &req);
		P("  CLASSGUID = %d \"%s\"", r, r ? buf : "");
		r = SetupDiGetDeviceRegistryPropertyA(s, &d, SPDRP_DEVICEDESC, &type, (BYTE*) buf, sizeof(buf), &req);
		P("  DEVICEDESC = %d type %lu", r, type);
		{
			HKEY k = SetupDiOpenDevRegKey(s, &d, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
			P("  SetupDiOpenDevRegKey(DEV) = %s", k != INVALID_HANDLE_VALUE ? "ok" : "FAIL");
			if (k != INVALID_HANDLE_VALUE)
				RegCloseKey(k);
		}
	}
	if (s != INVALID_HANDLE_VALUE)
		SetupDiDestroyDeviceInfoList(s);
	r = SetupDiClassNameFromGuidA(&system_class, name, sizeof(name), &req);
	P("SetupDiClassNameFromGuidA(System) = %d \"%s\"", r, r ? name : "");
	{
		/* how this machine's registry spells the class key (the name above follows it, or not) */
		HKEY k;
		char kn[64] = "<none>", e[64];
		DWORD i;
		if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Services\\Class", 0, KEY_READ, &k))
		{
			for (i = 0 ; !RegEnumKeyA(k, i, e, sizeof(e)) ; i++)
				if (!lstrcmpiA(e, "System"))
					lstrcpyA(kn, e);
			RegCloseKey(k);
		}
		P("  Services\\Class key \"%s\"", kn);
	}
	r = SetupDiClassGuidsFromNameA("Display", gl, 64, &req);
	P("SetupDiClassGuidsFromNameA(Display) = %d %lu %08lx", r, req, req ? gl[0].Data1 : 0);
	r = SetupDiGetClassDescriptionA(&system_class, buf, sizeof(buf), &req);
	P("SetupDiGetClassDescriptionA(System) = %d \"%s\"", r, r ? buf : "");
	r = SetupDiBuildClassInfoList(0, gl, 64, &req);
	P("SetupDiBuildClassInfoList = %d classes>5 %d", r, req > 5);
	s = SetupDiCreateDeviceInfoList(&system_class, NULL);
	d.cbSize = sizeof(d);
	P("SetupDiCreateDeviceInfoList = %s, enum 0 = %d err %lu", s != INVALID_HANDLE_VALUE ? "ok" : "FAIL",
			SetupDiEnumDeviceInfo(s, 0, &d), GetLastError());
	SetupDiDestroyDeviceInfoList(s);
}

/******************************** machine names (the *Ex functions) ********************************/

static const GUID system_guid = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
static const GUID display_guid = { 0x4d36e968, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

/* a result as ok / FAIL <error> */
#define R(ok) ((ok) ? "ok" : "FAIL"), ((ok) ? 0UL : (unsigned long) GetLastError())

/* SetupDiGetClassDevsExA/W as Windows 98 SE exports them: 6 arguments (Windows 2000 added DeviceInfoSet) */
typedef HDEVINFO (WINAPI *GetClassDevsEx98A)(const GUID*, PCSTR, HWND, DWORD, PCSTR, PVOID);
typedef HDEVINFO (WINAPI *GetClassDevsEx98W)(const GUID*, PCWSTR, HWND, DWORD, PCWSTR, PVOID);
static GetClassDevsEx98A gcdexa;
static GetClassDevsEx98W gcdexw;

/* how many of 16 pushed zero arguments a stdcall function removes from the stack (its argument count) */
static int popped_args(FARPROC f)
{
	DWORD before, after;
	if (!f)
		return -1;
	__asm__ volatile(
		"movl %%esp, %0\n\t"
		"pushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\t"
		"pushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\t"
		"call *%2\n\t"
		"movl %%esp, %1\n\t"
		"movl %0, %%esp"
		: "=&r"(before), "=&r"(after) : "r"(f) : "eax", "ecx", "edx", "memory");
	return 16 - (int) (before - after) / 4;
}

static void t_machine(void)
{
	char own[MAX_COMPUTERNAME_LENGTH + 4], ownname[MAX_COMPUTERNAME_LENGTH + 1], longname[400], buf[512];
	const char* names[6];
	const char* labels[6] = { "NULL", "\"\"", "\\\\NOSUCHPC", "NOSUCHPC", "\\\\<own name>", "<300 chars>" };
	DWORD n = sizeof(ownname), req, i;
	int k;
	P("[SETUPAPI machine names]");
	{
		HMODULE h = GetModuleHandleA("setupapi.dll");
		gcdexa = (GetClassDevsEx98A) GetProcAddress(h, "SetupDiGetClassDevsExA");
		gcdexw = (GetClassDevsEx98W) GetProcAddress(h, "SetupDiGetClassDevsExW");
		/* with no class and no DIGCF_ALLCLASSES both fail at once (ERROR_INVALID_PARAMETER) */
		P("SetupDiGetClassDevsExA takes %d arguments, SetupDiGetClassDevsExW %d", popped_args((FARPROC) gcdexa),
				popped_args((FARPROC) gcdexw));
	}
	GetComputerNameA(ownname, &n);
	sprintf(own, "\\\\%s", ownname);
	memset(longname, 'A', 300);
	longname[0] = longname[1] = '\\';
	longname[300] = 0;
	names[0] = NULL;
	names[1] = "";
	names[2] = "\\\\NOSUCHPC";
	names[3] = "NOSUCHPC";
	names[4] = own;
	names[5] = longname;
	for (k = 0 ; k < 6 ; k++)
	{
		const char* m = names[k];
		HDEVINFO s;
		HKEY key;
		GUID gl[64];
		DWORD prof[16], cur = 99;
		HMACHINE hm = (HMACHINE) 0x12345678;
		CONFIGRET cr;
		BOOL r;
		P("machine %s:", labels[k]);
		cr = CM_Connect_MachineA(m, &hm);
		P("  CM_Connect_MachineA = %lx handle %s", cr, hm == (HMACHINE) 0x12345678 ? "untouched" : hm ? "set" : "NULL");
		if (cr == CR_SUCCESS && hm)
			CM_Disconnect_Machine(hm);
		SetLastError(0xdead);
		s = SetupDiCreateDeviceInfoListExA(&system_guid, NULL, m, NULL);
		P("  SetupDiCreateDeviceInfoListExA = %s %lu", R(s != INVALID_HANDLE_VALUE));
		if (s != INVALID_HANDLE_VALUE)
		{
			SP_DEVINFO_LIST_DETAIL_DATA_A dd;
			dd.cbSize = 42;         /* Windows 98 SE's size: RemoteMachineName[MAX_COMPUTERNAME_LENGTH + 3] */
			r = SetupDiGetDeviceInfoListDetailA(s, &dd);
			P("  SetupDiGetDeviceInfoListDetailA = %s %lu class %08lx handle %s name \"%s\"", R(r), r ? dd.ClassGuid.Data1 : 0,
					r ? (dd.RemoteMachineHandle ? "set" : "NULL") : "-", r ? (k == 4 && dd.RemoteMachineName[0] ? "<own name>" :
					dd.RemoteMachineName) : "-");
			SetupDiDestroyDeviceInfoList(s);
		}
		SetLastError(0xdead);
		s = gcdexa(&system_guid, NULL, NULL, DIGCF_PRESENT, m, NULL);
		n = 0;
		if (s != INVALID_HANDLE_VALUE)
		{
			SP_DEVINFO_DATA d;
			d.cbSize = sizeof(d);
			while (SetupDiEnumDeviceInfo(s, n, &d))
				n++;
		}
		P("  SetupDiGetClassDevsExA(System) = %s %lu devices>2 %d", R(s != INVALID_HANDLE_VALUE), n > 2);
		if (s != INVALID_HANDLE_VALUE)
			SetupDiDestroyDeviceInfoList(s);
		SetLastError(0xdead);
		key = SetupDiOpenClassRegKeyExA(&system_guid, KEY_READ, DIOCR_INSTALLER, m, NULL);
		P("  SetupDiOpenClassRegKeyExA = %s %lu", R(key != INVALID_HANDLE_VALUE));
		if (key != INVALID_HANDLE_VALUE)
			RegCloseKey(key);
		SetLastError(0xdead);
		r = SetupDiClassNameFromGuidExA(&system_guid, buf, sizeof(buf), &req, m, NULL);
		P("  SetupDiClassNameFromGuidExA = %s %lu \"%s\"", R(r), r ? buf : "");
		SetLastError(0xdead);
		r = SetupDiClassGuidsFromNameExA("Display", gl, 64, &req, m, NULL);
		P("  SetupDiClassGuidsFromNameExA = %s %lu %lu", R(r), r ? req : 0);
		SetLastError(0xdead);
		r = SetupDiGetClassDescriptionExA(&system_guid, buf, sizeof(buf), &req, m, NULL);
		P("  SetupDiGetClassDescriptionExA = %s %lu \"%s\"", R(r), r ? buf : "");
		SetLastError(0xdead);
		r = SetupDiBuildClassInfoListExA(0, gl, 64, &req, m, NULL);
		P("  SetupDiBuildClassInfoListExA = %s %lu >5 %d", R(r), r && req > 5);
		SetLastError(0xdead);
		r = SetupDiGetHwProfileListExA(prof, 16, &req, &cur, m, NULL);
		P("  SetupDiGetHwProfileListExA = %s %lu count %lu", R(r), r ? req : 0);
		SetLastError(0xdead);
		r = SetupDiGetHwProfileFriendlyNameExA(0, buf, sizeof(buf), &req, m, NULL);
		P("  SetupDiGetHwProfileFriendlyNameExA = %s %lu", R(r));
	}
	{
		HDEVINFO s;
		SetLastError(0xdead);
		s = SetupDiCreateDeviceInfoListExW(&system_guid, NULL, L"\\\\NOSUCHPC", NULL);
		/* Windows 98 SE's W functions are stubs: NULL (not INVALID_HANDLE_VALUE), ERROR_CALL_NOT_IMPLEMENTED */
		P("SetupDiCreateDeviceInfoListExW(\\\\NOSUCHPC) = %s %lu%s", R(s != INVALID_HANDLE_VALUE && s), s ? "" : " NULL");
		if (s != INVALID_HANDLE_VALUE && s)
			SetupDiDestroyDeviceInfoList(s);
		SetLastError(0xdead);
		s = gcdexw(&system_guid, NULL, NULL, DIGCF_PRESENT, L"\\\\NOSUCHPC", NULL);
		P("SetupDiGetClassDevsExW(\\\\NOSUCHPC) = %s %lu%s", R(s != INVALID_HANDLE_VALUE && s), s ? "" : " NULL");
		if (s != INVALID_HANDLE_VALUE && s)
			SetupDiDestroyDeviceInfoList(s);
		SetLastError(0xdead);
		s = SetupDiCreateDeviceInfoListExA(&system_guid, NULL, NULL, (PVOID) 1);
		P("SetupDiCreateDeviceInfoListExA(Reserved 1) = %s %lu", R(s != INVALID_HANDLE_VALUE));
		if (s != INVALID_HANDLE_VALUE)
			SetupDiDestroyDeviceInfoList(s);
	}
	{
		/* what is checked before the machine name: Reserved, then some arguments */
		HDEVINFO s;
		HKEY key;
		BOOL r;
		GUID gl[4];
		DWORD prof[4], cur;
		const char* x = "\\\\NOSUCHPC";
		SetLastError(0xdead);
		s = SetupDiCreateDeviceInfoListExA(&system_guid, NULL, x, (PVOID) 1);
		P("SetupDiCreateDeviceInfoListExA(\\\\NOSUCHPC, Reserved 1) = %s %lu", R(s != INVALID_HANDLE_VALUE));
		SetLastError(0xdead);
		s = SetupDiCreateDeviceInfoListExA(NULL, NULL, x, NULL);
		P("SetupDiCreateDeviceInfoListExA(no class, \\\\NOSUCHPC) = %s %lu", R(s != INVALID_HANDLE_VALUE));
		SetLastError(0xdead);
		s = gcdexa(&system_guid, NULL, NULL, DIGCF_PRESENT, x, (PVOID) 1);
		P("SetupDiGetClassDevsExA(\\\\NOSUCHPC, Reserved 1) = %s %lu", R(s != INVALID_HANDLE_VALUE));
		SetLastError(0xdead);
		s = gcdexa(NULL, NULL, NULL, 0, x, NULL);
		P("SetupDiGetClassDevsExA(no class, no DIGCF_ALLCLASSES, \\\\NOSUCHPC) = %s %lu", R(s != INVALID_HANDLE_VALUE));
		SetLastError(0xdead);
		s = gcdexa(NULL, NULL, NULL, 0, NULL, NULL);
		P("SetupDiGetClassDevsExA(no class, no DIGCF_ALLCLASSES) = %s %lu", R(s != INVALID_HANDLE_VALUE));
		SetLastError(0xdead);
		s = gcdexa(&system_guid, NULL, NULL, DIGCF_DEVICEINTERFACE, x, NULL);
		P("SetupDiGetClassDevsExA(DIGCF_DEVICEINTERFACE, \\\\NOSUCHPC) = %s %lu", R(s != INVALID_HANDLE_VALUE));
		SetLastError(0xdead);
		key = SetupDiOpenClassRegKeyExA(&system_guid, KEY_READ, 7, x, NULL);
		P("SetupDiOpenClassRegKeyExA(flags 7, \\\\NOSUCHPC) = %s %lu", R(key != INVALID_HANDLE_VALUE));
		SetLastError(0xdead);
		key = SetupDiOpenClassRegKeyExA(&system_guid, KEY_READ, DIOCR_INSTALLER, x, (PVOID) 1);
		P("SetupDiOpenClassRegKeyExA(\\\\NOSUCHPC, Reserved 1) = %s %lu", R(key != INVALID_HANDLE_VALUE));
		SetLastError(0xdead);
		r = SetupDiClassNameFromGuidExA(&system_guid, (PSTR) gl, sizeof(gl), NULL, NULL, (PVOID) 1);
		P("SetupDiClassNameFromGuidExA(Reserved 1) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiClassNameFromGuidExA(NULL, (PSTR) gl, sizeof(gl), NULL, x, NULL);
		P("SetupDiClassNameFromGuidExA(no class, \\\\NOSUCHPC) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiClassNameFromGuidExA(NULL, (PSTR) gl, sizeof(gl), NULL, NULL, NULL);
		P("SetupDiClassNameFromGuidExA(no class) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiClassGuidsFromNameExA("System", gl, 4, NULL, x, (PVOID) 1);
		P("SetupDiClassGuidsFromNameExA(\\\\NOSUCHPC, Reserved 1) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiClassGuidsFromNameExA(NULL, gl, 4, NULL, x, NULL);
		P("SetupDiClassGuidsFromNameExA(no name, \\\\NOSUCHPC) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiClassGuidsFromNameA(NULL, gl, 4, NULL);
		P("SetupDiClassGuidsFromNameA(no name) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiGetClassDescriptionExA(&system_guid, (PSTR) gl, sizeof(gl), NULL, NULL, (PVOID) 1);
		P("SetupDiGetClassDescriptionExA(Reserved 1) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiGetClassDescriptionExA(NULL, (PSTR) gl, sizeof(gl), NULL, x, NULL);
		P("SetupDiGetClassDescriptionExA(no class, \\\\NOSUCHPC) = %s %lu", R(r));
		SetLastError(0xdead);
		memset(gl, 0, sizeof(gl));
		r = SetupDiGetClassDescriptionExA(NULL, (PSTR) gl, sizeof(gl), NULL, NULL, NULL);
		P("SetupDiGetClassDescriptionExA(no class) = %s %lu \"%.40s\"", R(r), r ? (char*) gl : "");
		SetLastError(0xdead);
		memset(gl, 0, sizeof(gl));
		r = SetupDiGetClassDescriptionA(NULL, (PSTR) gl, sizeof(gl), NULL);
		P("SetupDiGetClassDescriptionA(no class) = %s %lu \"%.40s\"", R(r), r ? (char*) gl : "");
		SetLastError(0xdead);
		r = SetupDiBuildClassInfoListExA(0, gl, 4, NULL, NULL, (PVOID) 1);
		P("SetupDiBuildClassInfoListExA(Reserved 1) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiGetHwProfileListExA(prof, 4, NULL, &cur, NULL, (PVOID) 1);
		P("SetupDiGetHwProfileListExA(Reserved 1) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiGetHwProfileFriendlyNameExA(0, (PSTR) gl, sizeof(gl), NULL, NULL, (PVOID) 1);
		P("SetupDiGetHwProfileFriendlyNameExA(Reserved 1) = %s %lu", R(r));
	}
	{
		/* CFGMGR32's machine functions themselves */
		HMACHINE hm = (HMACHINE) 0x12345678;
		CONFIGRET cr = CM_Connect_MachineW(NULL, &hm);
		P("CM_Connect_MachineW(NULL) = %lx handle %s", cr, hm == (HMACHINE) 0x12345678 ? "untouched" : hm ? "set" : "NULL");
		cr = CM_Connect_MachineA(NULL, NULL);
		P("CM_Connect_MachineA(NULL, NULL) = %lx", cr);
		P("CM_Disconnect_Machine(NULL) = %lx", CM_Disconnect_Machine(NULL));
	}
	{
		/* W functions with valid arguments (Windows 98 SE's SETUPAPI is an ANSI DLL: its W exports are stubs
		   failing with ERROR_CALL_NOT_IMPLEMENTED; KernelEx's Windows 95 SETUPAPI implements them) */
		WCHAR wb[64];
		GUID gl[64];
		HDEVINFO s;
		BOOL r;
		SetLastError(0xdead);
		s = SetupDiGetClassDevsW(&system_guid, NULL, NULL, DIGCF_PRESENT);
		P("W: SetupDiGetClassDevsW(System) = %s %lu%s", R(s != INVALID_HANDLE_VALUE && s), s ? "" : " NULL");
		if (s != INVALID_HANDLE_VALUE && s)
			SetupDiDestroyDeviceInfoList(s);
		SetLastError(0xdead);
		s = SetupDiCreateDeviceInfoListExW(&system_guid, NULL, NULL, NULL);
		P("W: SetupDiCreateDeviceInfoListExW(NULL) = %s %lu%s", R(s != INVALID_HANDLE_VALUE && s), s ? "" : " NULL");
		if (s != INVALID_HANDLE_VALUE && s)
			SetupDiDestroyDeviceInfoList(s);
		SetLastError(0xdead);
		r = SetupDiClassNameFromGuidW(&system_guid, wb, 64, NULL);
		P("W: SetupDiClassNameFromGuidW(System) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiBuildClassInfoListExW(0, gl, 64, &n, NULL, NULL);
		P("W: SetupDiBuildClassInfoListExW = %s %lu", R(r));
	}
	(void) i;
}

/******************************** adding to sets ********************************/

static DWORD count_set(HDEVINFO s, DWORD* system)
{
	SP_DEVINFO_DATA d;
	DWORD n = 0, e = GetLastError();
	d.cbSize = sizeof(d);
	if (system)
		*system = 0;
	while (SetupDiEnumDeviceInfo(s, n, &d))
	{
		if (system && !memcmp(&d.ClassGuid, &system_guid, sizeof(GUID)))
			(*system)++;
		n++;
	}
	SetLastError(e);
	return n;
}

static BOOL reg_exists(const char* path)
{
	HKEY k;
	DWORD e = GetLastError();
	BOOL r = !RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k);
	if (r)
		RegCloseKey(k);
	SetLastError(e);
	return r;
}

static void print_prop(HDEVINFO s, SP_DEVINFO_DATA* d, DWORD prop, const char* name)
{
	BYTE buf[512];
	DWORD type = 0, req = 0, i;
	BOOL r;
	memset(buf, 0, sizeof(buf));
	SetLastError(0xdead);
	r = SetupDiGetDeviceRegistryPropertyA(s, d, prop, &type, buf, sizeof(buf) - 2, &req);
	if (r && (type == REG_MULTI_SZ))
		for (i = 0 ; i + 1 < req ; i++)
			if (!buf[i])
				buf[i] = '|';
	P("    %s = %s %lu type %lu size %lu \"%s\"", name, R(r), r ? type : 0, r ? req : 0, r ? (char*) buf : "");
}

static void t_sets(void)
{
	HDEVINFO s, all;
	SP_DEVINFO_DATA d, d2;
	SP_DEVINFO_LIST_DETAIL_DATA_A dd;
	char sysid[MAX_DEVICE_ID_LEN] = "", otherid[MAX_DEVICE_ID_LEN] = "", id[MAX_DEVICE_ID_LEN], low[MAX_DEVICE_ID_LEN];
	DWORD n, nsys, req, i;
	BOOL r;

	P("[SETUPAPI adding to sets]");
	/* the IDs of a System device and of another class's */
	all = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
	d.cbSize = sizeof(d);
	for (i = 0 ; all != INVALID_HANDLE_VALUE && SetupDiEnumDeviceInfo(all, i, &d) ; i++)
	{
		BOOL sys = !memcmp(&d.ClassGuid, &system_guid, sizeof(GUID));
		if (sys && !sysid[0])
			SetupDiGetDeviceInstanceIdA(all, &d, sysid, sizeof(sysid), NULL);
		if (!sys && !otherid[0])
			SetupDiGetDeviceInstanceIdA(all, &d, otherid, sizeof(otherid), NULL);
	}
	P("found a System device %d and another %d", sysid[0] != 0, otherid[0] != 0);

	/* SP_DEVINFO_LIST_DETAIL_DATA */
	s = SetupDiCreateDeviceInfoList(NULL, NULL);
	/* the sizes this DLL accepts: Windows 98 SE's struct ends in RemoteMachineName[MAX_COMPUTERNAME_LENGTH + 3]
	   (42 bytes), later ones in [MAX_PATH + 3] (287) */
	for (i = 0 ; i < 300 ; i++)
	{
		BYTE* b = (BYTE*) &dd;
		DWORD k;
		memset(&dd, 0xcc, sizeof(dd));
		dd.cbSize = i;
		if (!SetupDiGetDeviceInfoListDetailA(s, &dd))
			continue;
		for (k = sizeof(dd) ; k > 4 && b[k - 1] == 0xcc ; k--)
			;
		P("GetDeviceInfoListDetailA(no class) accepts cbSize %lu: class %08lx handle %p name \"%s\", %lu bytes written", i,
				dd.ClassGuid.Data1, dd.RemoteMachineHandle, dd.RemoteMachineName, k);
	}
	dd.cbSize = sizeof(dd);
	SetLastError(0xdead);
	r = SetupDiGetDeviceInfoListDetailA(s, &dd);
	P("GetDeviceInfoListDetailA(size %lu) = %s %lu", (unsigned long) sizeof(dd), R(r));
	SetupDiDestroyDeviceInfoList(s);

	/* SetupDiOpenDeviceInfo */
	s = SetupDiCreateDeviceInfoList(&system_guid, NULL);
	d.cbSize = sizeof(d);
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, sysid, NULL, 0, &d);
	P("OpenDeviceInfo(System device) = %s %lu count %lu class ok %d", R(r), count_set(s, NULL),
			r && !memcmp(&d.ClassGuid, &system_guid, sizeof(GUID)));
	d2.cbSize = sizeof(d2);
	r = SetupDiOpenDeviceInfoA(s, sysid, NULL, 0, &d2);
	P("again = %s %lu count %lu same DevInst %d", R(r), count_set(s, NULL), r && d2.DevInst == d.DevInst);
	lstrcpyA(low, sysid);
	CharLowerA(low);
	r = SetupDiOpenDeviceInfoA(s, low, NULL, 0, &d2);
	P("lower case ID = %s %lu count %lu", R(r), count_set(s, NULL));
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, otherid, NULL, 0, &d2);
	P("another class's device = %s %lu count %lu", R(r), count_set(s, NULL));
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, "NO\\SUCH\\0000", NULL, 0, &d2);
	P("missing device = %s %lu", R(r));
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, "", NULL, 0, &d2);
	P("\"\" = %s %lu count %lu", R(r), count_set(s, NULL));
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, NULL, NULL, 0, &d2);
	P("NULL = %s %lu", R(r));
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, sysid, NULL, 0x80, &d2);
	P("flags 0x80 = %s %lu", R(r));
	d2.cbSize = 4;
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, sysid, NULL, 0, &d2);
	P("cbSize 4 = %s %lu", R(r));
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, sysid, NULL, 0, NULL);
	P("no data = %s %lu count %lu", R(r), count_set(s, NULL));
	SetupDiDestroyDeviceInfoList(s);
	s = SetupDiCreateDeviceInfoList(NULL, NULL);
	d2.cbSize = sizeof(d2);
	r = SetupDiOpenDeviceInfoA(s, otherid, NULL, 0, &d2);
	P("another class's device into a set without class = %s %lu count %lu", R(r), count_set(s, NULL));
	SetLastError(0xdead);
	id[0] = 0;
	r = SetupDiOpenDeviceInfoA(s, NULL, NULL, 0, &d2);
	if (r)
		SetupDiGetDeviceInstanceIdA(s, &d2, id, sizeof(id), NULL);
	P("NULL into a set without class = %s %lu count %lu \"%s\"", R(r), count_set(s, NULL), id);
	SetupDiDestroyDeviceInfoList(s);

	/* install parameters, class install parameters, the selected device */
	s = SetupDiGetClassDevsA(&system_guid, NULL, (HWND) 0, DIGCF_PRESENT);
	{
		SP_DEVINSTALL_PARAMS_A ip;
		SP_PROPCHANGE_PARAMS pc;
		ip.cbSize = sizeof(ip);
		r = SetupDiGetDeviceInstallParamsA(s, NULL, &ip);
		P("GetDeviceInstallParamsA(set) = %s %lu Flags %lx FlagsEx %lx queue %p path \"%s\"", R(r), ip.Flags, ip.FlagsEx,
				ip.FileQueue, ip.DriverPath);
		d.cbSize = sizeof(d);
		SetupDiEnumDeviceInfo(s, 0, &d);
		r = SetupDiGetDeviceInstallParamsA(s, &d, &ip);
		P("GetDeviceInstallParamsA(device) = %s %lu Flags %lx FlagsEx %lx", R(r), ip.Flags, ip.FlagsEx);
		ip.cbSize = sizeof(ip) - 4;
		SetLastError(0xdead);
		r = SetupDiGetDeviceInstallParamsA(s, &d, &ip);
		P("cbSize %lu = %s %lu", (unsigned long) sizeof(ip) - 4, R(r));
		ip.cbSize = sizeof(ip);
		SetupDiGetDeviceInstallParamsA(s, &d, &ip);
		ip.Flags |= DI_NOVCP;
		SetLastError(0xdead);
		r = SetupDiSetDeviceInstallParamsA(s, &d, &ip);
		ip.Flags = 0;
		SetupDiGetDeviceInstallParamsA(s, &d, &ip);
		P("SetDeviceInstallParamsA(DI_NOVCP) = %s %lu now %lx", R(r), ip.Flags);
		SetupDiGetDeviceInstallParamsA(s, NULL, &ip);
		P("the set's flags %lx", ip.Flags);

		pc.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
		SetLastError(0xdead);
		r = SetupDiGetClassInstallParamsA(s, &d, &pc.ClassInstallHeader, sizeof(pc), &req);
		P("GetClassInstallParamsA before = %s %lu", R(r));
		pc.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
		pc.StateChange = DICS_PROPCHANGE;
		pc.Scope = DICS_FLAG_GLOBAL;
		pc.HwProfile = 0;
		r = SetupDiSetClassInstallParamsA(s, &d, &pc.ClassInstallHeader, sizeof(pc));
		ip.cbSize = sizeof(ip);
		SetupDiGetDeviceInstallParamsA(s, &d, &ip);
		P("SetClassInstallParamsA = %s %lu DI_CLASSINSTALLPARAMS %d", R(r), (ip.Flags & DI_CLASSINSTALLPARAMS) != 0);
		memset(&pc, 0, sizeof(pc));
		pc.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
		req = 0;
		SetLastError(0xdead);
		r = SetupDiGetClassInstallParamsA(s, &d, &pc.ClassInstallHeader, sizeof(SP_CLASSINSTALL_HEADER), &req);
		P("GetClassInstallParamsA(small) = %s %lu need %lu", R(r), req);
		r = SetupDiGetClassInstallParamsA(s, &d, &pc.ClassInstallHeader, sizeof(pc), &req);
		P("GetClassInstallParamsA = %s %lu function %lu state %lu", R(r), pc.ClassInstallHeader.InstallFunction, pc.StateChange);
		r = SetupDiSetClassInstallParamsA(s, &d, NULL, 0);
		SetupDiGetDeviceInstallParamsA(s, &d, &ip);
		SetLastError(0xdead);
		{
			BOOL r2 = SetupDiGetClassInstallParamsA(s, &d, &pc.ClassInstallHeader, sizeof(pc), &req);
			DWORD e2 = GetLastError();
			P("cleared = %d, flag %d, get again %d err %lu", r, (ip.Flags & DI_CLASSINSTALLPARAMS) != 0, r2, e2);
		}
		SetLastError(0xdead);
		r = SetupDiGetSelectedDevice(s, &d2);
		P("GetSelectedDevice before = %s %lu", R(r));
		r = SetupDiSetSelectedDevice(s, &d);
		P("SetSelectedDevice = %s %lu", R(r));
		d2.cbSize = sizeof(d2);
		r = SetupDiGetSelectedDevice(s, &d2);
		P("GetSelectedDevice = %d same %d", r, d2.DevInst == d.DevInst);
		n = count_set(s, NULL);
		SetLastError(0xdead);
		r = SetupDiDeleteDeviceInfo(s, &d);
		P("DeleteDeviceInfo = %s %lu count %lu -> %lu", R(r), n, count_set(s, NULL));
		SetLastError(0xdead);
		r = SetupDiGetSelectedDevice(s, &d2);
		P("selected after deleting it = %s %lu", R(r));
	}
	{
		static const GUID hub = { 0xf18a0e88, 0xc30c, 0x11d0, { 0x88, 0x15, 0x00, 0xa0, 0xc9, 0x06, 0xbe, 0xd8 } };
		SP_DEVICE_INTERFACE_DATA di;
		di.cbSize = sizeof(di);
		SetLastError(0xdead);
		r = SetupDiEnumDeviceInterfaces(s, NULL, &hub, 0, &di);
		P("EnumDeviceInterfaces(USB hub, no device) = %s %lu", R(r));
	}
	SetupDiDestroyDeviceInfoList(s);

	/* SetupDiCreateDeviceInfo, properties, registering */
	s = SetupDiCreateDeviceInfoList(&system_guid, NULL);
	d.cbSize = sizeof(d);
	SetLastError(0xdead);
	r = SetupDiCreateDeviceInfoA(s, "K98DEVTEST", &system_guid, "K98 test device", NULL, DICD_GENERATE_ID, &d);
	P("CreateDeviceInfoA(K98DEVTEST, generate) = %s %lu DevInst %s count %lu", R(r), d.DevInst ? "set" : "0", count_set(s, NULL));
	if (r)
	{
		static const char ids[] = "K98TEST\\ONE\0K98TEST\\TWO\0";
		HKEY k;
		r = SetupDiGetDeviceInstanceIdA(s, &d, id, sizeof(id), &req);
		P("  ID = %s %lu \"%s\"", R(r), r ? id : "");
		P("  device key exists %d", reg_exists("Enum\\ROOT\\K98DEVTEST\\0000"));
		print_prop(s, &d, SPDRP_DEVICEDESC, "DEVICEDESC");
		print_prop(s, &d, SPDRP_CLASS, "CLASS");
		print_prop(s, &d, SPDRP_CLASSGUID, "CLASSGUID");
		print_prop(s, &d, SPDRP_HARDWAREID, "HARDWAREID");
		SetLastError(0xdead);
		r = SetupDiSetDeviceRegistryPropertyA(s, &d, SPDRP_HARDWAREID, (const BYTE*) ids, sizeof(ids));
		P("  SetDeviceRegistryProperty(HARDWAREID) = %s %lu", R(r));
		print_prop(s, &d, SPDRP_HARDWAREID, "HARDWAREID");
		SetLastError(0xdead);
		r = SetupDiSetDeviceRegistryPropertyA(s, &d, SPDRP_FRIENDLYNAME, (const BYTE*) "Friendly", 9);
		P("  SetDeviceRegistryProperty(FRIENDLYNAME) = %s %lu", R(r));
		print_prop(s, &d, SPDRP_FRIENDLYNAME, "FRIENDLYNAME");
		SetLastError(0xdead);
		r = SetupDiSetDeviceRegistryPropertyA(s, &d, SPDRP_CLASS, (const BYTE*) "System", 7);
		P("  SetDeviceRegistryProperty(CLASS) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupDiSetDeviceRegistryPropertyA(s, &d, SPDRP_FRIENDLYNAME, NULL, 0);
		P("  SetDeviceRegistryProperty(FRIENDLYNAME, none) = %s %lu", R(r));
		print_prop(s, &d, SPDRP_FRIENDLYNAME, "FRIENDLYNAME");
		SetLastError(0xdead);
		k = SetupDiCreateDevRegKeyA(s, &d, DICS_FLAG_GLOBAL, 0, DIREG_DRV, NULL, NULL);
		P("  CreateDevRegKeyA(DRV) = %s %lu", R(k != INVALID_HANDLE_VALUE));
		if (k != INVALID_HANDLE_VALUE)
			RegCloseKey(k);
		print_prop(s, &d, SPDRP_DRIVER, "DRIVER");
		SetLastError(0xdead);
		k = SetupDiOpenDevRegKey(s, &d, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
		P("  OpenDevRegKey(DEV) = %s %lu", R(k != INVALID_HANDLE_VALUE));
		if (k != INVALID_HANDLE_VALUE)
			RegCloseKey(k);
		d2.cbSize = sizeof(d2);
		r = SetupDiCreateDeviceInfoA(s, "K98DEVTEST", &system_guid, NULL, NULL, DICD_GENERATE_ID, &d2);
		id[0] = 0;
		SetupDiGetDeviceInstanceIdA(s, &d2, id, sizeof(id), &req);
		P("  a second one = %s %lu \"%s\" count %lu", R(r), id, count_set(s, NULL));
	}
	/* An existing device's ID: not a real device's any more. Windows 98 SE accepted the ID of a started System
	   device (ROOT\SWENUM\0000) here, and destroying the set then made 98's Plug and Play install that device
	   again (Version Conflict prompts for ks.sys and swenum.sys). The device used now is the probe's own: a
	   registry entry under an enumerator that does not exist (K98ENUM), so no enumerator ever reports it. */
	{
		HKEY k;
		if (!RegCreateKeyA(HKEY_LOCAL_MACHINE, "Enum\\K98ENUM\\K98DEV\\0000", &k))
		{
			RegSetValueExA(k, "Class", 0, REG_SZ, (const BYTE*) "System", 7);
			RegSetValueExA(k, "ClassGUID", 0, REG_SZ, (const BYTE*) "{4d36e97d-e325-11ce-bfc1-08002be10318}", 39);
			RegSetValueExA(k, "DeviceDesc", 0, REG_SZ, (const BYTE*) "K98 registry-only device", 25);
			RegCloseKey(k);
		}
	}
	SetLastError(0xdead);
	r = SetupDiCreateDeviceInfoA(s, "K98ENUM\\K98DEV\\0000", &system_guid, NULL, NULL, 0, &d2);
	P("CreateDeviceInfoA(a registry-only device's ID) = %s %lu", R(r));
	SetLastError(0xdead);
	r = SetupDiCreateDeviceInfoA(s, "BADNAME", &system_guid, NULL, NULL, 0, &d2);
	P("CreateDeviceInfoA(BADNAME) = %s %lu", R(r));
	SetLastError(0xdead);
	r = SetupDiCreateDeviceInfoA(s, "ROOT\\K98DEVTEST\\0099", &display_guid, NULL, NULL, 0, &d2);
	P("CreateDeviceInfoA(Display into a System set) = %s %lu", R(r));
	SetLastError(0xdead);
	r = SetupDiCreateDeviceInfoA(s, "K98DEVTEST", &system_guid, NULL, NULL, 8, &d2);
	P("CreateDeviceInfoA(flags 8) = %s %lu", R(r));
	SetLastError(0xdead);
	r = SetupDiCreateDeviceInfoA(s, "BAD\\NAME", &system_guid, NULL, NULL, DICD_GENERATE_ID, &d2);
	P("CreateDeviceInfoA(BAD\\NAME, generate) = %s %lu", R(r));
	SetupDiDestroyDeviceInfoList(s);
	P("after destroying the set: K98DEVTEST\\0000 key %d, 0001 %d, K98DEVTEST key %d", reg_exists("Enum\\ROOT\\K98DEVTEST\\0000"),
			reg_exists("Enum\\ROOT\\K98DEVTEST\\0001"), reg_exists("Enum\\ROOT\\K98DEVTEST"));
	P("  registry-only device key %d", reg_exists("Enum\\K98ENUM\\K98DEV\\0000"));
	/* removed at once: Windows 98 SE leaves an empty Enum\ROOT\K98DEVTEST behind (above), which its Plug and
	   Play turned into an Add New Hardware wizard at the next enumeration of the root */
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, "Enum\\ROOT\\K98DEVTEST");
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, "Enum\\K98ENUM");

	/* registered: the device stays (removed by this test afterwards) */
	s = SetupDiCreateDeviceInfoList(&system_guid, NULL);
	d.cbSize = sizeof(d);
	r = SetupDiCreateDeviceInfoA(s, "K98DEVTEST", &system_guid, "K98 test device", NULL, DICD_GENERATE_ID, &d);
	SetLastError(0xdead);
	r = r && SetupDiRegisterDeviceInfo(s, &d, 0, NULL, NULL, NULL);
	P("RegisterDeviceInfo = %s %lu", R(r));
	SetupDiDestroyDeviceInfoList(s);
	P("after destroying: key %d", reg_exists("Enum\\ROOT\\K98DEVTEST\\0000"));
	s = SetupDiCreateDeviceInfoList(NULL, NULL);
	SetLastError(0xdead);
	r = SetupDiOpenDeviceInfoA(s, "ROOT\\K98DEVTEST\\0000", NULL, 0, &d);
	P("OpenDeviceInfo(the registered one, not started) = %s %lu", R(r));
	SetupDiDestroyDeviceInfoList(s);
	RegDeleteKeyA(HKEY_LOCAL_MACHINE, "Enum\\ROOT\\K98DEVTEST");
	P("cleaned up: key %d", reg_exists("Enum\\ROOT\\K98DEVTEST"));

	/* hardware profiles, class keys */
	{
		DWORD prof[16], cur = 99;
		char buf[256];
		HKEY k;
		r = SetupDiGetHwProfileList(prof, 16, &req, &cur);
		P("GetHwProfileList = %s %lu count %lu current index %lu first %lu", R(r), req, cur, r && req ? prof[0] : 0);
		SetLastError(0xdead);
		r = SetupDiGetHwProfileList(prof, 0, &req, &cur);
		P("GetHwProfileList(size 0) = %s %lu need %lu", R(r), req);
		r = SetupDiGetHwProfileFriendlyNameA(0, buf, sizeof(buf), &req);
		P("GetHwProfileFriendlyNameA(0) = %s %lu len>0 %d", R(r), r && buf[0]);
		SetLastError(0xdead);
		r = SetupDiGetHwProfileFriendlyNameA(77, buf, sizeof(buf), &req);
		P("GetHwProfileFriendlyNameA(77) = %s %lu", R(r));
		SetLastError(0xdead);
		k = SetupDiOpenClassRegKey(NULL, KEY_READ);
		P("OpenClassRegKey(NULL) = %s %lu", R(k != INVALID_HANDLE_VALUE));
		if (k != INVALID_HANDLE_VALUE)
			RegCloseKey(k);
		SetLastError(0xdead);
		k = SetupDiOpenClassRegKeyExA(&system_guid, KEY_READ, DIOCR_INTERFACE, NULL, NULL);
		P("OpenClassRegKeyExA(System, INTERFACE) = %s %lu", R(k != INVALID_HANDLE_VALUE));
		if (k != INVALID_HANDLE_VALUE)
			RegCloseKey(k);
		SetLastError(0xdead);
		k = SetupDiOpenClassRegKeyExA(&system_guid, KEY_READ, 3, NULL, NULL);
		P("OpenClassRegKeyExA(flags 3) = %s %lu", R(k != INVALID_HANDLE_VALUE));
		if (k != INVALID_HANDLE_VALUE)
			RegCloseKey(k);
	}
	if (all != INVALID_HANDLE_VALUE)
		SetupDiDestroyDeviceInfoList(all);
}

/******************************** more INF ********************************/

static char tmpdir[MAX_PATH];

static void write_file(const char* name, const void* data, DWORD n)
{
	char path[MAX_PATH];
	HANDLE f;
	DWORD w;
	sprintf(path, "%s%s", tmpdir, name);
	f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	WriteFile(f, data, n, &w, NULL);
	CloseHandle(f);
}

static const char inf2_text[] =
	"[Version]\r\n"
	"Signature=\"$CHICAGO$\"\r\n"
	"Class=System\r\n"
	"ClassGUID={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
	"Provider=%Prov%\r\n"
	"LayoutFile=K98LAY.INF\r\n"
	"[Main]\r\n"
	"Dirs = %10%, %11%, %17%, %24%, %30%, %1%, %01%\r\n"
	"Wide = one, two, three\r\n"
	"[Inst]\r\n"
	"CopyFiles = Files.Copy\r\n"
	"[Inst.NT]\r\n"
	"x = y\r\n"
	"[Inst.NTx86]\r\n"
	"x = y\r\n"
	"[Files.Copy]\r\n"
	"A2.TXT, A.TXT\r\n"
	"B.TXT\r\n"
	"[DestinationDirs]\r\n"
	"DefaultDestDir = 11\r\n"
	"Files.Copy = 10, K98SUB\r\n"
	"D10 = 10\r\nD11 = 11\r\nD12 = 12\r\nD13 = 13\r\nD17 = 17\r\nD18 = 18\r\nD20 = 20\r\nD21 = 21\r\nD22 = 22\r\n"
	"D23 = 23\r\nD24 = 24\r\nD25 = 25\r\nD30 = 30\r\nD50 = 50\r\nD51 = 51\r\nD52 = 52\r\nD53 = 53\r\nD54 = 54\r\n"
	"D16422 = 16422\r\nD16386 = 16386\r\nDM1 = -1, C:\\ABS\r\nD0 = 0\r\nD1 = 1\r\nD99 = 99\r\nDU = 32769, SUB\r\n"
	"D16 = 16\r\nD19 = 19\r\nD26 = 26\r\nD28 = 28\r\nD55 = 55\r\nD16384 = 16384\r\n"
	"[SourceDisksNames]\r\n"
	"1 = \"Disk One\", TAG1.TAG, , \\DISK1\r\n"
	"2 = \"Disk Two\", TAG2.TAG\r\n"
	"[SourceDisksFiles]\r\n"
	"A.TXT = 1, SUBA, 1000\r\n"
	"B.TXT = 2, , 5000\r\n"
	"[Strings]\r\n"
	"Prov = \"Test Provider\"\r\n";

static const char lay_text[] =
	"[Version]\r\n"
	"Signature=\"$CHICAGO$\"\r\n"
	"[Main]\r\n"
	"FromLayout = yes\r\n"
	"[Layout]\r\n"
	"L1 = 1\r\n";

static const char old_text[] =
	"[Identification]\r\n"
	"OptionType = NetAdapter\r\n"
	"[Main]\r\n"
	"Old = 1\r\n";

static void t_inf2(void)
{
	char path[MAX_PATH], buf[1024], *ext;
	HINF inf;
	INFCONTEXT c;
	DWORD req, size, i;
	WCHAR wbuf[256];
	BOOL r;
	static const char* dsec[] = { "D10", "D11", "D12", "D13", "D17", "D18", "D20", "D21", "D22", "D23", "D24", "D25", "D30",
			"D50", "D51", "D52", "D53", "D54", "D16422", "D16386", "DM1", "D0", "D1", "D99", "DU", "Files.Copy", "Nope",
			"D16", "D19", "D26", "D28", "D55", "D16384", NULL };

	P("[INF more]");
	sprintf(path, "%sK98INF2.INF", tmpdir);
	write_file("K98INF2.INF", inf2_text, sizeof(inf2_text) - 1);
	write_file("K98LAY.INF", lay_text, sizeof(lay_text) - 1);
	write_file("K98OLD.INF", old_text, sizeof(old_text) - 1);
	inf = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
	P("open = %s", inf != INVALID_HANDLE_VALUE ? "ok" : "FAIL");
	if (inf == INVALID_HANDLE_VALUE)
		return;
	if (SetupFindFirstLineA(inf, "Main", "Dirs", &c))
	{
		char win[MAX_PATH], sys[MAX_PATH];
		GetWindowsDirectoryA(win, sizeof(win));
		GetSystemDirectoryA(sys, sizeof(sys));
		P("windows \"%s\" system \"%s\"", win, sys);
		for (i = 1 ; i <= SetupGetFieldCount(&c) ; i++)
		{
			r = SetupGetStringFieldA(&c, i, buf, sizeof(buf), &req);
			P("  %%dirid%% field %lu = \"%s\"", i, r ? buf : "FAIL");
		}
	}
	SetLastError(0xdead);
	r = SetupSetDirectoryIdA(inf, 32769, "C:\\USERDIR\\");
	P("SetupSetDirectoryIdA(32769) = %s %lu", R(r));
	SetLastError(0xdead);
	r = SetupSetDirectoryIdA(inf, 100, "C:\\X");
	P("SetupSetDirectoryIdA(100) = %s %lu", R(r));
	for (i = 0 ; dsec[i] ; i++)
	{
		SetLastError(0xdead);
		r = SetupGetTargetPathA(inf, NULL, dsec[i], buf, sizeof(buf), &req);
		P("SetupGetTargetPathA(%s) = %s %lu \"%s\"", dsec[i], R(r), r ? buf : "");
	}
	r = SetupGetTargetPathA(inf, NULL, NULL, buf, sizeof(buf), &req);
	P("SetupGetTargetPathA(NULL) = %s %lu \"%s\"", R(r), r ? buf : "");
	if (SetupFindFirstLineA(inf, "Files.Copy", NULL, &c))
	{
		UINT id = 0;
		r = SetupGetTargetPathA(NULL, &c, NULL, buf, sizeof(buf), &req);
		P("SetupGetTargetPathA(context) = %s %lu \"%s\"", R(r), r ? buf : "");
		r = SetupGetSourceFileLocationA(inf, &c, NULL, &id, buf, sizeof(buf), &req);
		P("SetupGetSourceFileLocationA(context) = %s %lu id %u \"%s\"", R(r), id, r ? buf : "");
	}
	{
		UINT id = 0;
		DWORD sz = 0;
		r = SetupGetSourceFileLocationA(inf, NULL, "B.TXT", &id, buf, sizeof(buf), &req);
		P("SetupGetSourceFileLocationA(B.TXT) = %s %lu id %u \"%s\" size %lu", R(r), id, r ? buf : "", req);
		SetLastError(0xdead);
		r = SetupGetSourceFileLocationA(inf, NULL, "NONE.TXT", &id, buf, sizeof(buf), &req);
		P("SetupGetSourceFileLocationA(NONE.TXT) = %s %lu", R(r));
		for (i = 1 ; i <= 4 ; i++)
		{
			SetLastError(0xdead);
			r = SetupGetSourceInfoA(inf, 1, i, buf, sizeof(buf), &req);
			P("SetupGetSourceInfoA(1, %lu) = %s %lu \"%s\"", i, R(r), r ? buf : "");
		}
		r = SetupGetSourceInfoA(inf, 2, SRCINFO_PATH, buf, sizeof(buf), &req);
		P("SetupGetSourceInfoA(2, PATH) = %s %lu \"%s\"", R(r), r ? buf : "");
		SetLastError(0xdead);
		r = SetupGetSourceInfoA(inf, 3, SRCINFO_PATH, buf, sizeof(buf), &req);
		P("SetupGetSourceInfoA(3, PATH) = %s %lu", R(r));
		r = SetupGetSourceFileSizeA(inf, NULL, "A.TXT", NULL, &sz, 0);
		P("SetupGetSourceFileSizeA(A.TXT) = %s %lu %lu", R(r), sz);
		r = SetupGetSourceFileSizeA(inf, NULL, NULL, "Files.Copy", &sz, 512);
		P("SetupGetSourceFileSizeA(Files.Copy, 512) = %s %lu %lu", R(r), sz);
	}
	if (SetupFindFirstLineA(inf, "Main", "Wide", &c))
	{
		memset(wbuf, 0, sizeof(wbuf));
		r = SetupGetMultiSzFieldW(&c, 1, wbuf, 256, &req);
		for (i = 0 ; i + 1 < req ; i++)
			if (!wbuf[i])
				wbuf[i] = '|';
		WideCharToMultiByte(CP_ACP, 0, wbuf, -1, buf, sizeof(buf), NULL, NULL);
		P("SetupGetMultiSzFieldW = %s %lu size %lu \"%s\"", R(r), req, buf);
	}
	r = SetupDiGetActualSectionToInstallA(inf, "Inst", buf, sizeof(buf), &req, &ext);
	P("SetupDiGetActualSectionToInstallA(Inst) = %s %lu \"%s\" size %lu extension %s", R(r), r ? buf : "", req,
			r ? (ext ? ext : "NULL") : "-");
	r = SetupDiGetActualSectionToInstallA(inf, "Nope", buf, sizeof(buf), &req, &ext);
	P("SetupDiGetActualSectionToInstallA(Nope) = %s %lu \"%s\" extension %s", R(r), r ? buf : "", r ? (ext ? ext : "NULL") : "-");
	{
		GUID cg;
		memset(&cg, 0, sizeof(cg));
		r = SetupDiGetINFClassA(path, &cg, buf, sizeof(buf), &req);
		P("SetupDiGetINFClassA(K98INF2) = %s %lu %08lx \"%s\"", R(r), cg.Data1, r ? buf : "");
		sprintf(buf, "%sK98DEV.INF", tmpdir);
		write_file("K98DEV.INF", inf_text, sizeof(inf_text) - 1);
		memset(&cg, 0, sizeof(cg));
		r = SetupDiGetINFClassA(buf, &cg, buf, sizeof(buf), &req);
		P("SetupDiGetINFClassA(TestClass INF) = %s %lu %08lx \"%s\"", R(r), cg.Data1, r ? buf : "");
		sprintf(buf, "%sK98OLD.INF", tmpdir);
		SetLastError(0xdead);
		r = SetupDiGetINFClassA(buf, &cg, buf, sizeof(buf), &req);
		P("SetupDiGetINFClassA(old INF) = %s %lu", R(r));
	}
	/* appending */
	P("line counts before append: Main %ld Layout %ld", SetupGetLineCountA(inf, "Main"), SetupGetLineCountA(inf, "Layout"));
	SetLastError(0xdead);
	r = SetupOpenAppendInfFileA(NULL, inf, NULL);
	P("SetupOpenAppendInfFileA(NULL = LayoutFile) = %s %lu", R(r));
	P("line counts after: Main %ld Layout %ld", SetupGetLineCountA(inf, "Main"), SetupGetLineCountA(inf, "Layout"));
	r = SetupFindFirstLineA(inf, "Main", "FromLayout", &c);
	P("FindFirstLine(Main, FromLayout) = %s %lu line %u same Inf %d", R(r), r ? c.Line : 0, r && c.Inf == c.CurrentInf);
	sprintf(buf, "%sK98OLD.INF", tmpdir);
	r = SetupOpenAppendInfFileA(buf, inf, NULL);
	P("SetupOpenAppendInfFileA(K98OLD) = %s %lu", R(r));
	P("  Main %ld", SetupGetLineCountA(inf, "Main"));
	SetLastError(0xdead);
	r = SetupOpenAppendInfFileA("K98NONE.INF", inf, NULL);
	P("SetupOpenAppendInfFileA(missing) = %s %lu", R(r));
	/* [Version] information */
	{
		BYTE info[4096];
		PSP_INF_INFORMATION ii = (PSP_INF_INFORMATION) info;
		size = 0;
		SetLastError(0xdead);
		r = SetupGetInfInformationA(inf, INFINFO_INF_SPEC_IS_HINF, NULL, 0, &size);
		P("SetupGetInfInformationA(HINF, no buffer) = %s %lu need>0 %d", R(r), size > 0);
		r = SetupGetInfInformationA(inf, INFINFO_INF_SPEC_IS_HINF, ii, sizeof(info), &size);
		P("SetupGetInfInformationA(HINF) = %s %lu style %lu count %lu", R(r), r ? ii->InfStyle : 0, r ? ii->InfCount : 0);
		for (i = 0 ; r && i < ii->InfCount ; i++)
		{
			char* p;
			BOOL r2 = SetupQueryInfFileInformationA(ii, i, buf, sizeof(buf), &req);
			p = strrchr(buf, '\\');
			P("  file %lu = %s %lu \"%s\"", i, r2 ? "ok" : "FAIL", r2 ? 0 : GetLastError(), r2 ? (p ? p + 1 : buf) : "");
			r2 = SetupQueryInfVersionInformationA(ii, i, "Signature", buf, sizeof(buf), &req);
			P("  Signature = %s %lu \"%s\"", r2 ? "ok" : "FAIL", r2 ? 0 : GetLastError(), r2 ? buf : "");
			SetLastError(0xdead);
			r2 = SetupQueryInfVersionInformationA(ii, i, "Nope", buf, sizeof(buf), &req);
			P("  Nope = %s %lu", r2 ? "ok" : "FAIL", r2 ? 0 : GetLastError());
			memset(buf, 0, sizeof(buf));
			r2 = SetupQueryInfVersionInformationA(ii, i, NULL, buf, sizeof(buf), &req);
			{
				DWORD k;
				for (k = 0 ; k + 1 < req && k < sizeof(buf) - 1 ; k++)
					if (!buf[k])
						buf[k] = '|';
			}
			P("  all = %s %lu size %lu \"%s\"", r2 ? "ok" : "FAIL", r2 ? 0 : GetLastError(), req, r2 ? buf : "");
		}
		SetLastError(0xdead);
		r = SetupQueryInfFileInformationA(ii, 9, buf, sizeof(buf), &req);
		P("SetupQueryInfFileInformationA(index 9) = %s %lu", R(r));
		sprintf(buf, "%sK98OLD.INF", tmpdir);
		r = SetupGetInfInformationA(buf, INFINFO_INF_NAME_IS_ABSOLUTE, ii, sizeof(info), &size);
		P("SetupGetInfInformationA(old INF) = %s %lu style %lu", R(r), r ? ii->InfStyle : 0);
		SetLastError(0xdead);
		r = SetupGetInfInformationA("K98NONE.INF", INFINFO_DEFAULT_SEARCH, ii, sizeof(info), &size);
		P("SetupGetInfInformationA(missing) = %s %lu", R(r));
		r = SetupGetInfInformationA("MACHINE.INF", INFINFO_DEFAULT_SEARCH, ii, sizeof(info), &size);
		P("SetupGetInfInformationA(MACHINE.INF) = %s %lu style %lu", R(r), r ? ii->InfStyle : 0);
	}
	SetupCloseInfFile(inf);
	/* INF styles */
	sprintf(path, "%sK98OLD.INF", tmpdir);
	SetLastError(0xdead);
	inf = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
	P("open old-style INF as WIN4 = %s %lu", R(inf != INVALID_HANDLE_VALUE));
	if (inf != INVALID_HANDLE_VALUE)
		SetupCloseInfFile(inf);
	SetLastError(0xdead);
	inf = SetupOpenInfFileA(path, NULL, INF_STYLE_OLDNT, NULL);
	P("open old-style INF as OLDNT = %s %lu", R(inf != INVALID_HANDLE_VALUE));
	if (inf != INVALID_HANDLE_VALUE)
		SetupCloseInfFile(inf);
	sprintf(path, "%sK98INF2.INF", tmpdir);
	SetLastError(0xdead);
	inf = SetupOpenInfFileA(path, NULL, INF_STYLE_OLDNT, NULL);
	P("open WIN4 INF as OLDNT = %s %lu", R(inf != INVALID_HANDLE_VALUE));
	if (inf != INVALID_HANDLE_VALUE)
		SetupCloseInfFile(inf);
	/* INF lists of the temporary folder (sorted here: the order is the file system's) */
	{
		DWORD styles[3] = { INF_STYLE_WIN4, INF_STYLE_OLDNT, INF_STYLE_WIN4 | INF_STYLE_OLDNT };
		for (i = 0 ; i < 3 ; i++)
		{
			char* p;
			int nwin4 = 0, nold = 0, nk = 0;
			memset(buf, 0, sizeof(buf));
			SetLastError(0xdead);
			r = SetupGetInfFileListA(tmpdir, styles[i], buf, sizeof(buf), &req);
			for (p = buf ; r && *p ; p += strlen(p) + 1)
				if (!_strnicmp(p, "K98", 3))
				{
					nk++;
					nwin4 += !lstrcmpiA(p, "K98INF2.INF") || !lstrcmpiA(p, "K98LAY.INF") || !lstrcmpiA(p, "K98DEV.INF");
					nold += !lstrcmpiA(p, "K98OLD.INF");
				}
			P("SetupGetInfFileListA(style %lu) = %s %lu: K98 files %d (WIN4 ones %d, old %d)", styles[i], R(r), nk, nwin4, nold);
		}
		SetLastError(0xdead);
		r = SetupGetInfFileListA(tmpdir, INF_STYLE_WIN4, NULL, 0, &req);
		P("SetupGetInfFileListA(no buffer) = %s %lu need>1 %d", R(r), req > 1);
	}
}

/******************************** INF styles, syntax, sources, NULL buffers ********************************/

static const char* const x_files[] = { "K98XNOV.INF", "K98XBSG.INF", "K98XNSG.INF", "K98XIDN.INF", "K98XWNT.INF",
		"K98XW95.INF", "K98XEMP.INF", "K98XCMT.INF", "K98XBLK.INF", "K98XGRB.INF", "K98XGR2.INF", "K98XSEC.INF",
		"K98XCTZ.INF", "K98XBS1.INF", "K98XBS2.INF", "K98XBDQ.INF", "K98XS.INF", "K98XL.INF", NULL };
static const char* const x_texts[] = {
	"[Main]\r\na=1\r\n",
	"[Version]\r\nSignature=\"$Foo$\"\r\n[Main]\r\na=1\r\n",
	"[Version]\r\nClass=X\r\n[Main]\r\na=1\r\n",
	"[Identification]\r\nOptionType=X\r\n[Main]\r\na=1\r\n",
	"[Version]\r\nSignature=\"$Windows NT$\"\r\n",
	"[Version]\r\nSignature=\"$Windows 95$\"\r\n",
	"",
	"; only a comment\r\n",
	"\r\n\r\n   \r\n",
	"garbage line\r\n",
	"garbage line\r\n[Main]\r\na=1\r\n",
	"[Main]\r\n",
	"\x1a",
	"[Main\r\na=1\r\n",
	"[Version]\r\nSignature=$CHICAGO$\r\n[Main\r\na=1\r\n",
	"[Version]\r\nSignature=$CHICAGO$\r\n[Main]\r\na=\"unterminated\r\nb=2\r\n",
	"[Version]\r\nSignature=$CHICAGO$\r\nLayoutFile=K98XL.INF\r\n[SourceDisksNames]\r\n1=\"D1\",T1,,\\SUB1\r\n4=\"D4\"\r\n"
		"[SourceDisksFiles]\r\nA.TXT=1,SA,100\r\nA2.TXT=4,,200\r\n[Copy]\r\nA2.TXT,A.TXT\r\nB.TXT,A2.TXT\r\nA.TXT\r\n"
		"[Main]\r\nm=1\r\nbin=01,02,ff\r\nk=hello,world\r\n",
	"[Version]\r\nSignature=$CHICAGO$\r\n[Main]\r\nfromlay=1\r\nfromlay2=2\r\n[SourceDisksNames]\r\n9=\"D9\"\r\n"
		"[SourceDisksFiles]\r\nL.TXT=9\r\n",
	NULL };

static void x_path(char* out, const char* name)
{
	sprintf(out, "%s%s", tmpdir, name);
}

#define XQ(call) do { DWORD req_ = 4321; BOOL r_; SetLastError(0xdead); r_ = call; \
		P("  %s = %d err %lx req %lu", #call, r_, GetLastError(), req_); } while (0)

/* each result with its error code (also after success: 98 SE leaves it as it was in some functions) */
static void t_inf3(void)
{
	char p[MAX_PATH], buf[512], b4[4];
	BYTE info[4096];
	PSP_INF_INFORMATION ii = (PSP_INF_INFORMATION) info;
	static const DWORD styles[] = { INF_STYLE_WIN4, INF_STYLE_OLDNT, INF_STYLE_WIN4 | INF_STYLE_OLDNT, 0, 4 };
	HINF h, h2;
	INFCONTEXT c;
	DWORD req, i, k, size;
	UINT id, el;
	BOOL r;
	GUID cg;
	P("[INF styles, syntax, sources, NULL buffers]");
	for (i = 0 ; x_files[i] ; i++)
		write_file(x_files[i], x_texts[i], lstrlenA(x_texts[i]));
	/* styles: [Version] Signature $Chicago$/$Windows NT$/$Windows 95$ is WIN4, anything else OLDNT; *ErrorLine only
	   written on failure; syntax errors with their line */
	for (i = 0 ; i < 16 ; i++)
	{
		x_path(p, x_files[i]);
		for (k = 0 ; k < 5 ; k++)
		{
			el = 77;
			SetLastError(0xdead);
			h = SetupOpenInfFileA(p, NULL, styles[k], &el);
			P("open %s style %lu = %s err %lx line %u lines(Main) %ld", x_files[i], styles[k],
					h != INVALID_HANDLE_VALUE ? "ok" : "FAIL", h != INVALID_HANDLE_VALUE ? 0 : GetLastError(), el,
					h != INVALID_HANDLE_VALUE ? SetupGetLineCountA(h, "Main") : -2);
			if (h != INVALID_HANDLE_VALUE)
				SetupCloseInfFile(h);
		}
		size = 0;
		SetLastError(0xdead);
		r = SetupGetInfInformationA(p, INFINFO_INF_NAME_IS_ABSOLUTE, ii, sizeof(info), &size);
		P("  SetupGetInfInformationA = %d err %lx style %lu", r, GetLastError(), r ? ii->InfStyle : 0);
		SetLastError(0xdead);
		r = SetupDiGetINFClassA(p, &cg, buf, sizeof(buf), NULL);
		P("  SetupDiGetINFClassA = %d err %lx", r, GetLastError());
	}
	/* sources: a copy line's first field is the file looked up */
	x_path(p, "K98XS.INF");
	h = SetupOpenInfFileA(p, NULL, INF_STYLE_WIN4, NULL);
	P("open K98XS = %s", h != INVALID_HANDLE_VALUE ? "ok" : "FAIL");
	if (h == INVALID_HANDLE_VALUE)
		return;
	for (i = 0 ; i < 3 ; i++)
	{
		SetupGetLineByIndexA(h, "Copy", i, &c);
		id = 99;
		buf[0] = 0;
		req = 0;
		SetLastError(0xdead);
		r = SetupGetSourceFileLocationA(h, &c, NULL, &id, buf, sizeof(buf), &req);
		P("SetupGetSourceFileLocationA(Copy line %lu) = %d err %lx id %u \"%s\" req %lu", i, r, r ? 0 : GetLastError(), id,
				buf, req);
		req = 0;
		SetLastError(0xdead);
		r = SetupGetSourceFileSizeA(h, &c, NULL, NULL, &req, 0);
		P("SetupGetSourceFileSizeA(Copy line %lu) = %d err %lx size %lu", i, r, r ? 0 : GetLastError(), req);
	}
	req = 0;
	SetLastError(0xdead);
	r = SetupGetSourceFileSizeA(h, NULL, NULL, "Copy", &req, 0);
	P("SetupGetSourceFileSizeA(section Copy) = %d err %lx size %lu", r, r ? 0 : GetLastError(), req);
	for (i = 1 ; i <= 9 ; i += 2)
		for (k = 1 ; k <= 4 ; k++)
		{
			strcpy(buf, "unchanged");
			req = 1234;
			SetLastError(0xdead);
			r = SetupGetSourceInfoA(h, i, k, buf, sizeof(buf), &req);
			P("SetupGetSourceInfoA(%lu, %lu) = %d err %lx \"%s\" req %lu", i, k, r, r ? 0 : GetLastError(), buf, req);
		}
	/* a NULL buffer asks for the size */
	P("NULL buffers:");
	SetupFindFirstLineA(h, "Main", "k", &c);
	XQ(SetupGetStringFieldA(&c, 1, NULL, 0, &req_));
	XQ(SetupGetStringFieldA(&c, 1, NULL, 5, &req_));
	XQ(SetupGetStringFieldA(&c, 1, b4, 4, &req_));
	XQ(SetupGetStringFieldA(&c, 1, buf, sizeof(buf), &req_));
	XQ(SetupGetLineTextA(&c, NULL, NULL, NULL, NULL, 0, &req_));
	XQ(SetupGetLineTextA(&c, NULL, NULL, NULL, b4, 4, &req_));
	XQ(SetupGetLineTextA(&c, NULL, NULL, NULL, buf, sizeof(buf), &req_));
	XQ(SetupGetLineTextA(NULL, h, "Main", "k", NULL, 5, &req_));
	XQ(SetupGetMultiSzFieldA(&c, 1, NULL, 0, &req_));
	XQ(SetupGetMultiSzFieldA(&c, 1, buf, sizeof(buf), &req_));
	SetupFindFirstLineA(h, "Main", "bin", &c);
	XQ(SetupGetBinaryField(&c, 1, NULL, 0, &req_));
	XQ(SetupGetBinaryField(&c, 1, (PBYTE) b4, 1, &req_));
	XQ(SetupGetSourceFileLocationA(h, NULL, "A.TXT", &id, NULL, 0, &req_));
	XQ(SetupGetSourceFileLocationA(h, NULL, "A.TXT", &id, b4, 2, &req_));
	XQ(SetupGetSourceInfoA(h, 1, 1, NULL, 0, &req_));
	XQ(SetupGetSourceInfoA(h, 1, 1, b4, 2, &req_));
	XQ(SetupGetSourceInfoA(h, 3, 1, NULL, 0, &req_));
	XQ(SetupGetSourceInfoA(h, 3, 1, buf, sizeof(buf), &req_));
	XQ(SetupGetSourceInfoA(h, 1, 1, buf, sizeof(buf), &req_));
	XQ(SetupGetTargetPathA(h, NULL, "Main", NULL, 0, &req_));
	XQ(SetupGetTargetPathA(h, NULL, "Main", b4, 2, &req_));
	XQ(SetupGetTargetPathA(h, NULL, "Main", buf, sizeof(buf), &req_));
	XQ(SetupDiGetActualSectionToInstallA(h, "Main", NULL, 0, &req_, NULL));
	XQ(SetupDiGetActualSectionToInstallA(h, "Main", b4, 2, &req_, NULL));
	XQ(SetupDiGetINFClassA(p, &cg, NULL, 0, &req_));
	XQ(SetupGetInfFileListA(tmpdir, INF_STYLE_WIN4, NULL, 0, &req_) && req_ > 1);
	XQ(SetupGetInfFileListA(tmpdir, INF_STYLE_WIN4, b4, 3, &req_) || req_ < 2);
	XQ(SetupGetInfInformationA(h, INFINFO_INF_SPEC_IS_HINF, NULL, 0, NULL));
	XQ(SetupGetInfInformationA(h, INFINFO_INF_SPEC_IS_HINF, NULL, 0, &req_) && req_ > 20);
	XQ(SetupGetInfInformationA(h, INFINFO_INF_SPEC_IS_HINF, ii, 8, &req_) || req_ < 20);
	XQ(SetupGetInfInformationA(h, INFINFO_INF_SPEC_IS_HINF, ii, sizeof(info), &req_) && req_ > 20);
	XQ(SetupQueryInfFileInformationA(ii, 0, NULL, 0, &req_) && req_ > 5);
	XQ(SetupQueryInfFileInformationA(ii, 0, b4, 2, &req_) || req_ < 5);
	XQ(SetupQueryInfVersionInformationA(ii, 0, NULL, NULL, 0, &req_));
	XQ(SetupQueryInfVersionInformationA(ii, 0, NULL, b4, 4, &req_));
	XQ(SetupQueryInfVersionInformationA(ii, 0, "Signature", NULL, 0, &req_));
	XQ(SetupQueryInfVersionInformationA(ii, 0, "Nope", NULL, 0, &req_));
	memset(buf, 'x', sizeof(buf));
	req = 0;
	r = SetupQueryInfVersionInformationA(ii, 0, NULL, buf, sizeof(buf), &req);
	for (i = 0 ; i + 1 < req && i < sizeof(buf) ; i++)
		if (!buf[i])
			buf[i] = '|';
	P("SetupQueryInfVersionInformationA(no key) = %d req %lu \"%.*s\" last %d", r, req, (int) (req ? req - 1 : 0), buf,
			req && req <= sizeof(buf) ? buf[req - 1] : -1);
	/* appending: the lines of an appended file have contexts of their own (CurrentInf, Line in that file) */
	r = SetupOpenAppendInfFileA(NULL, h, NULL);
	P("SetupOpenAppendInfFileA(LayoutFile) = %d", r);
	for (i = 0 ; i < 4 ; i++)
	{
		BOOL r2;
		SetLastError(0xdead);
		r = SetupGetLineByIndexA(h, "Main", i, &c);
		buf[0] = 0;
		if (r)
			SetupGetLineTextA(&c, NULL, NULL, NULL, buf, sizeof(buf), NULL);
		P("Main[%lu] = %d err %lx line %u same Inf %d \"%s\"", i, r, r ? 0 : GetLastError(), r ? c.Line : 0,
				r && c.Inf == c.CurrentInf, buf);
		if (r)
		{
			INFCONTEXT d;
			r2 = SetupFindNextLine(&c, &d);
			P("  next %d line %u same Inf %d", r2, r2 ? d.Line : 0, r2 && d.Inf == d.CurrentInf);
		}
	}
	id = 0;
	r = SetupGetSourceFileLocationA(h, NULL, "L.TXT", &id, buf, sizeof(buf), &req);
	P("SetupGetSourceFileLocationA(L.TXT, appended) = %d id %u", r, id);
	strcpy(buf, "x");
	r = SetupGetSourceInfoA(h, 9, SRCINFO_DESCRIPTION, buf, sizeof(buf), &req);
	P("SetupGetSourceInfoA(9, appended) = %d \"%s\"", r, buf);
	SetupCloseInfFile(h);
	/* which files can be appended to which */
	x_path(p, "K98XS.INF");
	h2 = SetupOpenInfFileA(p, NULL, INF_STYLE_WIN4, NULL);
	x_path(buf, "K98XIDN.INF");
	SetLastError(0xdead);
	r = SetupOpenAppendInfFileA(buf, h2, NULL);
	P("append OLDNT to WIN4 = %d err %lx", r, GetLastError());
	x_path(buf, "K98XBS2.INF");
	el = 77;
	SetLastError(0xdead);
	r = SetupOpenAppendInfFileA(buf, h2, &el);
	P("append a WIN4 file with a syntax error = %d err %lx line %u", r, GetLastError(), el);
	SetupCloseInfFile(h2);
	x_path(buf, "K98XIDN.INF");
	h2 = SetupOpenInfFileA(buf, NULL, INF_STYLE_OLDNT, NULL);
	SetLastError(0xdead);
	r = SetupOpenAppendInfFileA(p, h2, NULL);
	P("append WIN4 to OLDNT = %d err %lx", r, GetLastError());
	x_path(buf, "K98XNOV.INF");
	SetLastError(0xdead);
	r = SetupOpenAppendInfFileA(buf, h2, NULL);
	P("append OLDNT to OLDNT = %d err %lx", r, GetLastError());
	if (h2 != INVALID_HANDLE_VALUE)
		SetupCloseInfFile(h2);
	for (i = 0 ; x_files[i] ; i++)
	{
		x_path(p, x_files[i]);
		DeleteFileA(p);
	}
}

/******************************** files ********************************/

/* "ABCABCABC" in SZDD: three literals, then a match of 6 at the window start (4080) */
static const BYTE szdd_file[] = { 'S', 'Z', 'D', 'D', 0x88, 0xF0, 0x27, 0x33, 'A', 'T', 9, 0, 0, 0,
		0x07, 'A', 'B', 'C', 0xF0, 0xF3 };

/* an uncompressed cabinet with C.TXT = "hello cab" */
static DWORD make_cab(BYTE* b)
{
	static const char data[] = "hello cab";
	DWORD n = sizeof(data) - 1, total = 66 + 8 + n;
	memset(b, 0, total);
	memcpy(b, "MSCF", 4);
	*(DWORD*) (b + 8) = total;
	*(DWORD*) (b + 16) = 44;                /* coffFiles */
	b[24] = 3;
	b[25] = 1;
	*(WORD*) (b + 26) = 1;                  /* folders */
	*(WORD*) (b + 28) = 1;                  /* files */
	*(WORD*) (b + 32) = 0x1234;             /* set ID */
	*(DWORD*) (b + 36) = 66;                /* CFFOLDER: first data block */
	*(WORD*) (b + 40) = 1;
	*(WORD*) (b + 42) = 0;                  /* no compression */
	*(DWORD*) (b + 44) = n;                 /* CFFILE */
	*(WORD*) (b + 54) = 0x2821;             /* 1 Jan 2000 */
	*(WORD*) (b + 56) = 0x6000;             /* 12:00 */
	*(WORD*) (b + 58) = FILE_ATTRIBUTE_ARCHIVE;
	memcpy(b + 60, "C.TXT", 6);
	*(WORD*) (b + 70) = (WORD) n;           /* CFDATA */
	*(WORD*) (b + 72) = (WORD) n;
	memcpy(b + 74, data, n);
	return total;
}

static char file_text[64];

static const char* read_text(const char* path)
{
	DWORD e = GetLastError();
	HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	DWORD n = 0;
	file_text[0] = 0;
	if (f == INVALID_HANDLE_VALUE)
	{
		SetLastError(e);
		return "<none>";
	}
	ReadFile(f, file_text, sizeof(file_text) - 1, &n, NULL);
	file_text[n] = 0;
	CloseHandle(f);
	SetLastError(e);
	return file_text;
}

static const char* base(const char* p)
{
	const char* s = p ? strrchr(p, '\\') : NULL;
	return p ? (s ? s + 1 : p) : "(null)";
}

static UINT CALLBACK queue_cb(PVOID ctx, UINT n, UINT_PTR p1, UINT_PTR p2)
{
	switch (n)
	{
	case SPFILENOTIFY_STARTQUEUE: P("  STARTQUEUE"); return TRUE;
	case SPFILENOTIFY_ENDQUEUE: P("  ENDQUEUE %lu", (unsigned long) p1); return 0;
	case SPFILENOTIFY_STARTSUBQUEUE: P("  STARTSUBQUEUE op %lu count %lu", (unsigned long) p1, (unsigned long) p2); return TRUE;
	case SPFILENOTIFY_ENDSUBQUEUE: P("  ENDSUBQUEUE op %lu", (unsigned long) p1); return 0;
	case SPFILENOTIFY_STARTDELETE: case SPFILENOTIFY_STARTRENAME: case SPFILENOTIFY_STARTCOPY:
	case SPFILENOTIFY_ENDDELETE: case SPFILENOTIFY_ENDRENAME: case SPFILENOTIFY_ENDCOPY:
	case SPFILENOTIFY_DELETEERROR: case SPFILENOTIFY_RENAMEERROR: case SPFILENOTIFY_COPYERROR:
	case SPFILENOTIFY_TARGETEXISTS:
	{
		FILEPATHS_A* f = (FILEPATHS_A*) p1;
		/* FILEPATHS.Flags is only meaningful for copies: for deletes, renames and TARGETEXISTS Windows 98 SE
		   leaves whatever its stack held there (0x17 on a real 98 SE, stack addresses under wine), so it is not
		   printed */
		BOOL copy = n == SPFILENOTIFY_STARTCOPY || n == SPFILENOTIFY_ENDCOPY || n == SPFILENOTIFY_COPYERROR;
		char fl[16] = "-";
		if (copy)
			sprintf(fl, "%lx", (unsigned long) f->Flags);
		P("  notify %lu target %s source %s error %u flags %s p2 %lu", (unsigned long) n, base(f->Target), base(f->Source),
				f->Win32Error, fl, n == SPFILENOTIFY_COPYERROR ? 0 : (unsigned long) p2);
		return n == SPFILENOTIFY_STARTDELETE || n == SPFILENOTIFY_STARTRENAME || n == SPFILENOTIFY_STARTCOPY ? FILEOP_DOIT :
				(n == SPFILENOTIFY_DELETEERROR || n == SPFILENOTIFY_RENAMEERROR || n == SPFILENOTIFY_COPYERROR) ? FILEOP_SKIP : 0;
	}
	case SPFILENOTIFY_NEEDMEDIA:
	{
		/* answered without a prompt: the media is there (FILEOP_DOIT) when the file or its compressed form
		   (name with _ as last character) is in the source path, else the file is skipped */
		SOURCE_MEDIA_A* m = (SOURCE_MEDIA_A*) p1;
		char f[MAX_PATH * 2];
		BOOL there = FALSE;
		if (m->SourcePath && m->SourceFile)
		{
			int l;
			sprintf(f, "%s\\%s", m->SourcePath, m->SourceFile);
			there = GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES;
			l = strlen(f);
			if (!there && l > 0)
			{
				f[l - 1] = '_';
				there = GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES;
			}
		}
		P("  NEEDMEDIA file %s tag %s desc %s -> %s", m->SourceFile, m->Tagfile, m->Description, there ? "DOIT" : "SKIP");
		return there ? FILEOP_DOIT : FILEOP_SKIP;
	}
	case SPFILENOTIFY_QUEUESCAN:
		P("  QUEUESCAN %s", base((const char*) p1));
		return 0;
	}
	P("  notify %lu", (unsigned long) n);
	return 0;
}

static UINT CALLBACK cab_cb(PVOID ctx, UINT n, UINT_PTR p1, UINT_PTR p2)
{
	switch (n)
	{
	case SPFILENOTIFY_CABINETINFO:
	{
		CABINET_INFO_A* c = (CABINET_INFO_A*) p1;
		P("  CABINETINFO path %s file \"%s\" disk \"%s\" set %x number %u", c->CabinetPath[0] ? "set" : "empty", c->CabinetFile,
				c->DiskName, c->SetId, c->CabinetNumber);
		return NO_ERROR;
	}
	case SPFILENOTIFY_FILEINCABINET:
	{
		FILE_IN_CABINET_INFO_A* f = (FILE_IN_CABINET_INFO_A*) p1;
		P("  FILEINCABINET %s size %lu date %x time %x attribs %x cabinet %s", f->NameInCabinet, f->FileSize, f->DosDate,
				f->DosTime, f->DosAttribs, base((const char*) p2));
		sprintf(f->FullTargetName, "%sK98OUT\\C2.TXT", tmpdir);
		return FILEOP_DOIT;
	}
	case SPFILENOTIFY_FILEEXTRACTED:
	{
		FILEPATHS_A* f = (FILEPATHS_A*) p1;
		P("  FILEEXTRACTED %s from %s error %u", base(f->Target), base(f->Source), f->Win32Error);
		return NO_ERROR;
	}
	}
	P("  notify %lu", (unsigned long) n);
	return NO_ERROR;
}

static const char inst_text[] =
	"[Version]\r\n"
	"Signature=\"$CHICAGO$\"\r\n"
	"[Inst]\r\n"
	"CopyFiles = Files.Copy\r\n"
	"AddReg = Reg.Add\r\n"
	"DelReg = Reg.Del\r\n"
	"UpdateInis = Ini.Upd\r\n"
	"[Files.Copy]\r\n"
	"I1.TXT, A.TXT\r\n"
	"[DestinationDirs]\r\n"
	"Files.Copy = -1, %%TMP%%K98OUT\r\n"
	"[Reg.Add]\r\n"
	"HKCU, Software\\K98DEV, Sz, 0, \"text\"\r\n"
	"HKCU, Software\\K98DEV, Bin, 1, 01, 02, 0a\r\n"
	"HKCU, Software\\K98DEV, Dw, 0x10001, 0x1234\r\n"
	"HKCU, Software\\K98DEV, Multi, 0x10000, one, two\r\n"
	"HKCU, Software\\K98DEV, Exp, 0x20000, \"%%%%windir%%%%\\x\"\r\n"
	"HKCU, Software\\K98DEV, NoClobber, 2, \"new\"\r\n"
	"HKCU, Software\\K98DEV, , 0, \"default\"\r\n"
	"HKCU, Software\\K98DEV\\KeyOnly\r\n"
	"HKCU, Software\\K98DEV, Gone, 0, \"x\"\r\n"
	"HKR, , RelVal, 0, \"rel\"\r\n"
	"[Reg.Del]\r\n"
	"HKCU, Software\\K98DEV, Gone\r\n"
	"[Ini.Upd]\r\n"
	"%%TMP%%K98.INI, Sec, , \"Key=Value\"\r\n"
	"[Strings]\r\n"
	"TMP = \"%s\"\r\n";

static void print_reg(HKEY root, const char* key, const char* name)
{
	HKEY k;
	BYTE b[256];
	DWORD t = 0, n = sizeof(b) - 2, i;
	LONG e;
	if (RegOpenKeyExA(root, key, 0, KEY_READ, &k))
	{
		P("  %s\\%s: no key", key, name);
		return;
	}
	memset(b, 0, sizeof(b));
	e = RegQueryValueExA(k, name, NULL, &t, b, &n);
	RegCloseKey(k);
	if (e)
	{
		P("  %s: error %ld", name[0] ? name : "(default)", e);
		return;
	}
	if (t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ)
	{
		for (i = 0 ; i + 1 < n ; i++)
			if (!b[i])
				b[i] = '|';
		P("  %s: type %lu size %lu \"%s\"", name[0] ? name : "(default)", t, n, b);
	}
	else
	{
		char hex[128] = "";
		for (i = 0 ; i < n && i < 32 ; i++)
			sprintf(hex + strlen(hex), "%02x ", b[i]);
		P("  %s: type %lu size %lu %s", name[0] ? name : "(default)", t, n, hex);
	}
}

static char src[MAX_PATH], out[MAX_PATH];
#define FILES_LOCALS \
	char path[MAX_PATH], *actual = NULL; \
	DWORD ss = 0, ds = 0, e = 0, res = 0, i = 0, req = 0; \
	UINT type = 99; \
	HSPFILEQ q; \
	HKEY hkr; \
	BYTE cab[256]; \
	BOOL r = 0; \
	(void) actual; (void) ss; (void) ds; (void) e; (void) res; (void) i; (void) req; (void) type; (void) q; \
	(void) hkr; (void) cab; (void) r

static int child_main(const char* name)
{
	char text[4096], path[MAX_PATH], line[512];
	HANDLE f;
	DWORD n;
	BOOL r;
	if (strcmp(name, "nocb"))
		return 1;
	sprintf(text, inst_text, tmpdir);
	write_file("K98INST.INF", text, strlen(text));
	sprintf(path, "%sK98INST.INF", tmpdir);
	{
		HINF inf = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
		SetLastError(0xdead);
		r = SetupInstallFromInfSectionA(NULL, inf, "Inst", SPINST_FILES, NULL, NULL, 0, NULL, NULL, NULL, NULL);
		sprintf(line, "SetupInstallFromInfSectionA(files, no callback) = %s %lu", R(r));
		SetupCloseInfFile(inf);
	}
	f = CreateFileA("k98child.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	WriteFile(f, line, strlen(line), &n, NULL);
	CloseHandle(f);
	return 0;
}

/* the default callback for SetupInstallFromInfSection, without its STARTQUEUE and ENDQUEUE: Windows 98 SE's
   default callback fails STARTQUEUE when it cannot make its progress window (owner INVALID_HANDLE_VALUE; the queue
   is then not committed) and waits forever in ENDQUEUE (see t_defcb); answered here with TRUE and 0. The
   notifications and answers are listed. */
static char g_notes[512];
static UINT CALLBACK def_cb(PVOID ctx, UINT n, UINT_PTR p1, UINT_PTR p2)
{
	UINT r = n == SPFILENOTIFY_ENDQUEUE ? 0 : n == SPFILENOTIFY_STARTQUEUE ? TRUE : SetupDefaultQueueCallbackA(ctx, n, p1, p2);
	/* the answers to END notifications are not used, and Windows 98 SE's are not defined (under wine: stack
	   values): only the notification is listed */
	BOOL end = n == SPFILENOTIFY_ENDQUEUE || n == SPFILENOTIFY_ENDSUBQUEUE || n == SPFILENOTIFY_ENDCOPY ||
			n == SPFILENOTIFY_ENDDELETE || n == SPFILENOTIFY_ENDRENAME;
	if (strlen(g_notes) < sizeof(g_notes) - 32)
		sprintf(g_notes + strlen(g_notes), end ? " %x" : " %x=%u", n, r);
	return r;
}

static void t_files(void)
{
	FILES_LOCALS;

	P("[SETUPAPI files]");
	sprintf(src, "%sK98SRC\\", tmpdir);
	sprintf(out, "%sK98OUT\\", tmpdir);
	{
		/* a clean output folder: a run must not see the files of an earlier one */
		static const char* old[] = { "A0.TXT", "A2.TXT", "B.TXT", "B2.TXT", "B3.TXT", "C.TXT", "C2.TXT", "MISSING.TXT",
				"EXIST.TXT", "OLD.TXT", "R1.TXT", "R2.TXT", "I1.TXT", "I2.TXT", NULL };
		for (i = 0 ; old[i] ; i++)
		{
			sprintf(path, "%s%s", out, old[i]);
			DeleteFileA(path);
		}
	}
	CreateDirectoryA(src, NULL);
	CreateDirectoryA(out, NULL);
	write_file("K98SRC\\A.TXT", "plain A", 7);
	write_file("K98SRC\\B.TX_", szdd_file, sizeof(szdd_file));
	write_file("K98SRC\\C.CAB", cab, make_cab(cab));
	write_file("K98OUT\\OLD.TXT", "old", 3);
	write_file("K98OUT\\R1.TXT", "rename me", 9);
	write_file("K98OUT\\EXIST.TXT", "exists", 6);

	sprintf(path, "%sA.TXT", src);
	e = SetupGetFileCompressionInfoA(path, &actual, &ss, &ds, &type);
	P("SetupGetFileCompressionInfoA(A.TXT) = %lu actual %s sizes %lu %lu type %u", e, e ? "-" : base(actual), ss, ds, type);
	if (!e)
		LocalFree(actual);
	sprintf(path, "%sB.TXT", src);
	type = 99;
	e = SetupGetFileCompressionInfoA(path, &actual, &ss, &ds, &type);
	P("SetupGetFileCompressionInfoA(B.TXT) = %lu actual %s sizes %lu %lu type %u", e, e ? "-" : base(actual), ss, ds, type);
	if (!e)
		LocalFree(actual);
	sprintf(path, "%sC.CAB", src);
	type = 99;
	e = SetupGetFileCompressionInfoA(path, &actual, &ss, &ds, &type);
	P("SetupGetFileCompressionInfoA(C.CAB) = %lu actual %s sizes %lu %lu type %u", e, e ? "-" : base(actual), ss, ds, type);
	if (!e)
		LocalFree(actual);
	sprintf(path, "%sNONE.TXT", src);
	e = SetupGetFileCompressionInfoA(path, &actual, &ss, &ds, &type);
	P("SetupGetFileCompressionInfoA(NONE.TXT) = %lu", e);

	sprintf(path, "%sB.TX_", src);
	{
		char dst[MAX_PATH];
		sprintf(dst, "%sB.TXT", out);
		e = SetupDecompressOrCopyFileA(path, dst, NULL);
		P("SetupDecompressOrCopyFileA(B.TX_) = %lu \"%s\"", e, read_text(dst));
		sprintf(path, "%sB.TXT", src);
		sprintf(dst, "%sB2.TXT", out);
		e = SetupDecompressOrCopyFileA(path, dst, NULL);
		P("SetupDecompressOrCopyFileA(B.TXT, finds B.TX_) = %lu \"%s\"", e, read_text(dst));
		sprintf(path, "%sC.CAB", src);
		sprintf(dst, "%sC.TXT", out);
		e = SetupDecompressOrCopyFileA(path, dst, NULL);
		P("SetupDecompressOrCopyFileA(C.CAB) = %lu \"%s\"", e, read_text(dst));
		sprintf(path, "%sA.TXT", src);
		sprintf(dst, "%sA0.TXT", out);
		type = FILE_COMPRESSION_NONE;
		e = SetupDecompressOrCopyFileA(path, dst, &type);
		P("SetupDecompressOrCopyFileA(A.TXT, NONE) = %lu \"%s\"", e, read_text(dst));
	}
	sprintf(path, "%sC.CAB", src);
	SetLastError(0xdead);
	r = SetupIterateCabinetA(path, 0, cab_cb, NULL);
	sprintf(path, "%sC2.TXT", out);
	P("SetupIterateCabinetA = %s %lu \"%s\"", R(r), read_text(path));

}

static void t_queue(void)
{
	FILES_LOCALS;
	/* a queue: copy (plain, compressed, missing, kept by NOOVERWRITE), delete, rename */
	WHERE("queue");
	q = SetupOpenFileQueue();
	P("SetupOpenFileQueue = %s", q != INVALID_HANDLE_VALUE ? "ok" : "FAIL");
	sprintf(path, "%sK98SRC", tmpdir);
	P("SetupQueueCopyA(A.TXT -> A2.TXT) = %d", SetupQueueCopyA(q, path, NULL, "A.TXT", "Test disk", NULL, out, "A2.TXT", 0));
	P("SetupQueueCopyA(B.TXT) = %d", SetupQueueCopyA(q, path, NULL, "B.TXT", NULL, NULL, out, "B3.TXT", 0));
	P("SetupQueueCopyA(MISSING.TXT) = %d", SetupQueueCopyA(q, path, NULL, "MISSING.TXT", "Test disk", "TAG.TAG", out, NULL, 0));
	P("SetupQueueCopyA(A.TXT -> EXIST.TXT, NOOVERWRITE) = %d", SetupQueueCopyA(q, path, NULL, "A.TXT", NULL, NULL, out,
			"EXIST.TXT", SP_COPY_NOOVERWRITE));
	P("SetupQueueDeleteA(OLD.TXT) = %d", SetupQueueDeleteA(q, out, "OLD.TXT"));
	P("SetupQueueRenameA(R1 -> R2) = %d", SetupQueueRenameA(q, out, "R1.TXT", NULL, "R2.TXT"));
	res = 99;
	r = SetupScanFileQueueA(q, SPQ_SCAN_FILE_PRESENCE, NULL, NULL, NULL, &res);
	P("SetupScanFileQueueA(presence) = %s %lu result %lu", R(r), res);
	r = SetupScanFileQueueA(q, SPQ_SCAN_USE_CALLBACK, NULL, queue_cb, NULL, &res);
	P("SetupScanFileQueueA(callback) = %s %lu result %lu", R(r), res);
	SetLastError(0xdead);
	r = SetupScanFileQueueA(q, SPQ_SCAN_USE_CALLBACK | SPQ_SCAN_FILE_PRESENCE, NULL, queue_cb, NULL, &res);
	P("SetupScanFileQueueA(both) = %s %lu", R(r));
	P("SetupCommitFileQueueA:");
	WHERE("SetupCommitFileQueueA");
	r = SetupCommitFileQueueA(NULL, q, queue_cb, NULL);
	P("= %s %lu", R(r));
	r = SetupScanFileQueueA(q, SPQ_SCAN_FILE_PRESENCE, NULL, NULL, NULL, &res);
	P("SetupScanFileQueueA(presence) after = %s %lu result %lu", R(r), res);
	P("SetupPromptReboot(scan only) = %d", SetupPromptReboot(q, NULL, TRUE));
	P("SetupCloseFileQueue = %d", SetupCloseFileQueue(q));
	{
		static const char* names[] = { "A2.TXT", "B3.TXT", "MISSING.TXT", "EXIST.TXT", "OLD.TXT", "R1.TXT", "R2.TXT", NULL };
		for (i = 0 ; names[i] ; i++)
		{
			sprintf(path, "%s%s", out, names[i]);
			P("  %s: \"%s\"", names[i], read_text(path));
		}
	}

}

static void t_defcb(void)
{
	FILES_LOCALS;
	/* the default callback, quiet */
	{
		/* called in this order (the earlier version passed the five calls as arguments of one P(), which gcc
		   evaluates last to first: ENDQUEUE came first, and Windows 98 SE's ENDQUEUE without a STARTQUEUE waits
		   for messages forever - the probe's hang on 98 SE) */
		PVOID ctx;
		FILEPATHS_A fp;
		UINT a1, a2, a3, a4, a5;
		fp.Target = "X";
		fp.Source = "Y";
		fp.Win32Error = 0;
		fp.Flags = 0;
		WHERE("SetupInitDefaultQueueCallbackEx");
		ctx = SetupInitDefaultQueueCallbackEx((HWND) INVALID_HANDLE_VALUE, NULL, 0, 0, NULL);
		WHERE("default callback STARTQUEUE");
		a1 = SetupDefaultQueueCallbackA(ctx, SPFILENOTIFY_STARTQUEUE, 0, 0);
		WHERE("default callback STARTSUBQUEUE");
		a2 = SetupDefaultQueueCallbackA(ctx, SPFILENOTIFY_STARTSUBQUEUE, FILEOP_COPY, 1);
		WHERE("default callback STARTCOPY");
		a3 = SetupDefaultQueueCallbackA(ctx, SPFILENOTIFY_STARTCOPY, (UINT_PTR) &fp, FILEOP_COPY);
		WHERE("default callback ENDCOPY");
		a4 = SetupDefaultQueueCallbackA(ctx, SPFILENOTIFY_ENDCOPY, (UINT_PTR) &fp, 0);
		/* no ENDQUEUE: Windows 98 SE's default callback answers it by waiting for its progress window to go, and
		   with no window (owner INVALID_HANDLE_VALUE: none made) it waits for messages forever (under wine:
		   IsWindow(NULL), then WaitMessage) */
		(void) a5;
		/* ENDCOPY: Windows 98 SE returns no defined value there (under wine: a stack value), so it is not printed */
		(void) a4;
		P("default callback: STARTQUEUE %u STARTSUBQUEUE %u STARTCOPY %u ENDCOPY -", a1, a2, a3);
		WHERE("SetupTermDefaultQueueCallback");
		SetupTermDefaultQueueCallback(ctx);
	}

}

static void t_install(void)
{
	FILES_LOCALS;
	/* installing a section */
	{
		char text[4096], ini[MAX_PATH];
		HINF inf;
		PVOID ctx;
		sprintf(text, inst_text, tmpdir);
		write_file("K98INST.INF", text, strlen(text));
		sprintf(path, "%sK98INST.INF", tmpdir);
		inf = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
		RegCreateKeyA(HKEY_CURRENT_USER, "Software\\K98DEV", &hkr);
		RegSetValueExA(hkr, "NoClobber", 0, REG_SZ, (const BYTE*) "old", 4);
		RegCloseKey(hkr);
		RegCreateKeyA(HKEY_CURRENT_USER, "Software\\K98DEVR", &hkr);
		ctx = SetupInitDefaultQueueCallbackEx((HWND) INVALID_HANDLE_VALUE, NULL, 0, 0, NULL);
		sprintf(path, "%sK98SRC", tmpdir);
		SetLastError(0xdead);
		WHERE("SetupInstallFromInfSectionA(Inst, default callback)");
		g_notes[0] = 0;
		/* 0x1f: SPINST_ALL of Windows 98 SE's time (LOGCONFIG, INIFILES, REGISTRY, INI2REG, FILES); later headers
		   have 0x3ff, which 98 SE refuses (below) */
		r = SetupInstallFromInfSectionA(NULL, inf, "Inst", 0x1f, hkr, path, 0, def_cb, ctx, NULL, NULL);
		P("SetupInstallFromInfSectionA = %s %lu", R(r));
		P("  notifications:%s", g_notes);
		SetupTermDefaultQueueCallback(ctx);
		RegCloseKey(hkr);
		sprintf(path, "%sI1.TXT", out);
		P("  I1.TXT \"%s\"", read_text(path));
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEV", "Sz");
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEV", "Bin");
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEV", "Dw");
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEV", "Multi");
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEV", "Exp");
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEV", "NoClobber");
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEV", "");
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEV", "Gone");
		print_reg(HKEY_CURRENT_USER, "Software\\K98DEVR", "RelVal");
		P("  KeyOnly key %d", !RegOpenKeyA(HKEY_CURRENT_USER, "Software\\K98DEV\\KeyOnly", &hkr) && (RegCloseKey(hkr), 1));
		sprintf(ini, "%sK98.INI", tmpdir);
		GetPrivateProfileStringA("Sec", "Key", "<none>", text, sizeof(text), ini);
		P("  K98.INI [Sec] Key = \"%s\"", text);
		RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\K98DEV");
		RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\K98DEVR");
		DeleteFileA(ini);
		SetLastError(0xdead);
		r = SetupInstallFromInfSectionA(NULL, inf, "Nope", SPINST_REGISTRY, NULL, NULL, 0, NULL, NULL, NULL, NULL);
		P("SetupInstallFromInfSectionA(missing section) = %s %lu", R(r));
		{
			DWORD bad = 0, b;
			for (b = 0 ; b < 32 ; b++)
			{
				SetLastError(0xdead);
				if (!SetupInstallFromInfSectionA(NULL, inf, "Nope", 1UL << b, NULL, NULL, 0, NULL, NULL, NULL, NULL) &&
						GetLastError() == ERROR_INVALID_FLAGS)
					bad |= 1UL << b;
			}
			P("  flags refused with ERROR_INVALID_FLAGS: %08lx", bad);
			SetLastError(0xdead);
			r = SetupInstallFromInfSectionA(NULL, inf, "Nope", 0x3ff, NULL, NULL, 0, NULL, NULL, NULL, NULL);
			P("SetupInstallFromInfSectionA(missing section, 0x3ff) = %s %lu", R(r));
		}
		SetLastError(0xdead);
		SetupCloseInfFile(inf);
		/* in a child process: Windows 98 SE calls the NULL callback (a crash under wine) */
		WHERE("SetupInstallFromInfSectionA(files, no callback)");
		child("nocb");
	}
	/* one file */
	{
		char dst[MAX_PATH];
		sprintf(dst, "%sI2.TXT", out);
		SetLastError(0xdead);
		WHERE("SetupInstallFileA");
		r = SetupInstallFileA(NULL, NULL, "B.TXT", src, dst, 0, NULL, NULL);
		P("SetupInstallFileA(B.TXT) = %s %lu \"%s\"", R(r), read_text(dst));
		SetLastError(0xdead);
		r = SetupInstallFileA(NULL, NULL, "A.TXT", src, dst, SP_COPY_NOOVERWRITE, NULL, NULL);
		P("SetupInstallFileA(NOOVERWRITE, exists) = %s %lu \"%s\"", R(r), read_text(dst));
	}
}

static void t_files_more(void)
{
	FILES_LOCALS;
	/* disk space */
	{
		HDSKSPC ds = SetupCreateDiskSpaceListA(NULL, 0, 0);
		LONGLONG need = -1;
		char drives[64];
		char win[MAX_PATH], file[MAX_PATH];
		GetWindowsDirectoryA(win, sizeof(win));
		sprintf(file, "%c:\\K98DSK.TMP", win[0]);
		P("SetupCreateDiskSpaceListA = %s", ds ? "ok" : "FAIL");
		r = SetupAddToDiskSpaceListA(ds, file, 10000, FILEOP_COPY, NULL, 0);
		P("SetupAddToDiskSpaceListA = %s %lu", R(r));
		drives[0] = 'x';
		file[2] = 0;
		r = SetupQuerySpaceRequiredOnDriveA(ds, file, &need, NULL, 0);
		P("SetupQuerySpaceRequiredOnDriveA = %s %lu >=10000 %d", R(r), need >= 10000);
		SetLastError(0xdead);
		r = SetupQuerySpaceRequiredOnDriveA(ds, "Q:", &need, NULL, 0);
		P("SetupQuerySpaceRequiredOnDriveA(Q:) = %s %lu", R(r));
		memset(drives, 0, sizeof(drives));
		r = SetupQueryDrivesInDiskSpaceListA(ds, drives, sizeof(drives), &req);
		P("SetupQueryDrivesInDiskSpaceListA = %s %lu size %lu \"%s\" second \"%s\"", R(r), req, drives, drives + strlen(drives) + 1);
		P("SetupDestroyDiskSpaceList = %d", SetupDestroyDiskSpaceList(ds));
	}
	/* source lists */
	{
		PCSTR* list = NULL;
		UINT count = 99;
		PCSTR mine[2];
		mine[0] = "X:\\ONE";
		mine[1] = "Y:\\TWO";
		r = SetupQuerySourceListA(0, &list, &count);
		P("SetupQuerySourceListA = %s %lu count>=0 %d", R(r), r);
		if (r)
			SetupFreeSourceListA(&list, count);
		r = SetupSetSourceListA(SRCLIST_TEMPORARY, mine, 2);
		P("SetupSetSourceListA(temporary) = %s %lu", R(r));
		r = SetupQuerySourceListA(0, &list, &count);
		P("SetupQuerySourceListA = %s %lu count %u \"%s\" \"%s\"", R(r), count, r && count > 0 ? list[0] : "",
				r && count > 1 ? list[1] : "");
		if (r)
			SetupFreeSourceListA(&list, count);
		P("SetupCancelTemporarySourceList = %d", SetupCancelTemporarySourceList());
		P("again = %d", SetupCancelTemporarySourceList());
	}
	{
		BOOL (WINAPI *ia)(void) = (BOOL (WINAPI *)(void)) GetProcAddress(GetModuleHandleA("SETUPAPI.DLL"), "IsUserAdmin");
		P("IsUserAdmin = %d", ia ? ia() : -1);
	}
	/* services (none on Windows 9x), the master INF, classes, device interfaces */
	{
		static const char cls_text[] =
			"[Version]\r\n"
			"Signature=\"$CHICAGO$\"\r\n"
			"Class=K98TestClass\r\n"
			"ClassGUID={6b8a1c00-1234-4e56-8a9b-0c0d0e0f1011}\r\n"
			"[ClassInstall]\r\n"
			"AddReg = Cls.Reg\r\n"
			"[ClassInstall32]\r\n"
			"AddReg = Cls.Reg32\r\n"
			"[Cls.Reg]\r\n"
			"HKR, , , 0, \"K98 test class\"\r\n"
			"HKR, , Which, 0, \"ClassInstall\"\r\n"
			"[Cls.Reg32]\r\n"
			"HKR, , , 0, \"K98 test class\"\r\n"
			"HKR, , Which, 0, \"ClassInstall32\"\r\n"
			"[NoSvc]\r\n"
			"x = y\r\n"
			"[Svc]\r\n"
			"AddService = k98svc, 2, Svc.Inst\r\n";
		HINF inf;
		HKEY k;
		char cpath[MAX_PATH], v[64];
		DWORD vn = sizeof(v);
		HDEVINFO s;
		SP_DEVICE_INTERFACE_DATA di;
		write_file("K98CLS.INF", cls_text, sizeof(cls_text) - 1);
		sprintf(cpath, "%sK98CLS.INF", tmpdir);
		inf = SetupOpenInfFileA(cpath, NULL, INF_STYLE_WIN4, NULL);
		SetLastError(0xdead);
		r = SetupInstallServicesFromInfSectionA(inf, "NoSvc", 0);
		P("SetupInstallServicesFromInfSectionA(no services) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupInstallServicesFromInfSectionA(inf, "Svc", 0);
		P("SetupInstallServicesFromInfSectionA(AddService) = %s %lu", R(r));
		SetLastError(0xdead);
		r = SetupInstallServicesFromInfSectionA(inf, "Nope", 0);
		P("SetupInstallServicesFromInfSectionA(missing) = %s %lu", R(r));
		SetupCloseInfFile(inf);
		SetLastError(0xdead);
		inf = SetupOpenMasterInf();
		P("SetupOpenMasterInf = %s %lu", R(inf != INVALID_HANDLE_VALUE));
		if (inf != INVALID_HANDLE_VALUE)
			SetupCloseInfFile(inf);
		SetLastError(0xdead);
		WHERE("SetupDiInstallClassA");
		r = SetupDiInstallClassA(NULL, cpath, 0, NULL);
		P("SetupDiInstallClassA = %s %lu", R(r));
		v[0] = 0;
		r = !RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Services\\Class\\K98TestClass", 0, KEY_READ, &k);
		if (r)
		{
			RegQueryValueExA(k, "Which", NULL, NULL, (BYTE*) v, &vn);
			RegCloseKey(k);
		}
		P("  Class\\K98TestClass key %d Which \"%s\", Class\\{guid} key %d", r, v,
				reg_exists("System\\CurrentControlSet\\Services\\Class\\{6b8a1c00-1234-4e56-8a9b-0c0d0e0f1011}"));
		RegDeleteKeyA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Services\\Class\\K98TestClass");
		RegDeleteKeyA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Services\\Class\\{6b8a1c00-1234-4e56-8a9b-0c0d0e0f1011}");
		s = SetupDiCreateDeviceInfoList(NULL, NULL);
		di.cbSize = sizeof(di);
		SetLastError(0xdead);
		r = SetupDiOpenDeviceInterfaceA(s, "\\\\?\\root#k98#0000#{f18a0e88-c30c-11d0-8815-00a0c906bed8}", 0, &di);
		P("SetupDiOpenDeviceInterfaceA = %s %lu", R(r));
		memset(&di, 0, sizeof(di));
		di.cbSize = sizeof(di);
		SetLastError(0xdead);
		r = SetupDiGetDeviceInterfaceDetailA(s, &di, NULL, 0, &vn, NULL);
		P("SetupDiGetDeviceInterfaceDetailA(made-up data) = %s %lu", R(r));
		SetupDiDestroyDeviceInfoList(s);
	}
}

/******************************** argument checks, file logs, OEM INFs, helpers ********************************/

#define E(expr) do { DWORD r_; SetLastError(0xdead); r_ = (DWORD) (expr); P("%s = %lx err %lx", #expr, r_, GetLastError()); } while (0)

static void dump_text(const char* path)
{
	char b[1024];
	DWORD n = 0, i, s = 0;
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
	{
		P("  file: none");
		return;
	}
	ReadFile(h, b, sizeof(b) - 1, &n, NULL);
	CloseHandle(h);
	b[n] = 0;
	P("  file, %lu bytes:", n);
	for (i = 0 ; i <= n ; i++)
		if (b[i] == '\r' || b[i] == '\n' || !b[i])
		{
			char c = b[i];
			b[i] = 0;
			if (i > s)
				P("  | %s", b + s);
			b[i] = c;
			s = i + 1;
		}
}

static void t_args(void)
{
	char path[MAX_PATH], buf[512];
	DWORD req;
	INFCONTEXT c;
	HINF h;
	HSPFILEQ q;
	UINT ui;
	FILE* x;
	char *ext;
	P("[SETUPAPI argument checks]");
	sprintf(path, "%sK98ARGS.INF", tmpdir);
	x = fopen(path, "wb");
	fputs("[Version]\r\nSignature=\"$CHICAGO$\"\r\n[S]\r\na=1\r\n[S.NT]\r\na=2\r\n[DestinationDirs]\r\nDefaultDestDir=11\r\n"
			"[SourceDisksNames]\r\n1=\"Disk\",,0\r\n[SourceDisksFiles]\r\nf.txt=1\r\n", x);
	fclose(x);
	E(SetupGetLineCountA(NULL, "S"));
	E(SetupGetLineCountA(INVALID_HANDLE_VALUE, "S"));
	E(SetupFindFirstLineA(NULL, "S", NULL, &c));
	E(SetupGetLineTextA(NULL, NULL, "S", "a", buf, 512, &req));
	E(SetupGetFieldCount(NULL));
	E(SetupGetStringFieldA(NULL, 1, buf, 512, &req));
	E(SetupGetIntField(NULL, 1, (PINT) &req));
	E(SetupGetTargetPathA(NULL, NULL, "S", buf, 512, &req));
	E(SetupGetSourceFileLocationA(NULL, NULL, "f.txt", &ui, buf, 512, &req));
	E(SetupGetSourceInfoA(NULL, 1, SRCINFO_DESCRIPTION, buf, 512, &req));
	E(SetupOpenAppendInfFileA(path, NULL, NULL));
	h = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
	P("SetupOpenInfFileA = %d", h != INVALID_HANDLE_VALUE);
	E(SetupGetLineCountA(h, NULL));
	E(SetupGetLineCountA(h, "nope"));
	E(SetupFindFirstLineA(h, NULL, NULL, &c));
	E(SetupFindFirstLineA(h, "S", NULL, NULL));
	E(SetupGetLineByIndexA(h, "S", 5, &c));
	E(SetupGetTargetPathA(h, NULL, NULL, buf, 512, &req));
	E(SetupGetTargetPathA(h, NULL, "nope", buf, 512, &req));
	E(SetupGetSourceFileLocationA(h, NULL, "nope.txt", &ui, buf, 512, &req));
	E(SetupGetSourceFileLocationA(h, NULL, NULL, &ui, buf, 512, &req));
	E(SetupGetSourceInfoA(h, 7, SRCINFO_DESCRIPTION, buf, 512, &req));
	E(SetupGetSourceInfoA(h, 1, 99, buf, 512, &req));
	E(SetupInstallFromInfSectionA(NULL, h, "S", 0, NULL, NULL, 0, NULL, NULL, NULL, NULL));
	E(SetupInstallFromInfSectionA(NULL, NULL, "S", SPINST_REGISTRY, NULL, NULL, 0, NULL, NULL, NULL, NULL));
	E(SetupInstallFromInfSectionA(NULL, h, "nope", SPINST_REGISTRY, NULL, NULL, 0, NULL, NULL, NULL, NULL));
	E(SetupInstallServicesFromInfSectionA(h, "S", 0));
	E(SetupInstallServicesFromInfSectionA(NULL, "S", 0));
	E(SetupInstallServicesFromInfSectionA(h, "nope", 0));
	/* (Windows 98 SE crashes in SetupQueueDelete/Rename/DeleteSection, SetupCommitFileQueue and SetupCloseFileQueue
	   with a NULL queue: not called) */
	E(SetupQueueCopyA(NULL, "a", NULL, "f.txt", NULL, NULL, "c:\\", NULL, 0));
	E(SetupQueueCopySectionA(NULL, "a", h, NULL, "S", 0));
	E(SetupQueueCopySectionA(NULL, "a", h, NULL, "nope", 0));
	E(SetupScanFileQueueA(NULL, 0, NULL, NULL, NULL, &req));
	q = SetupOpenFileQueue();
	E(SetupQueueCopySectionA(q, "a", h, NULL, "nope", 0));
	E(SetupQueueCopySectionA(q, "a", NULL, NULL, "S", 0));
	E(SetupQueueDeleteA(q, "c:\\", NULL));
	E(SetupScanFileQueueA(q, 0, NULL, NULL, NULL, &req));
	E(SetupScanFileQueueA(q, SPQ_SCAN_USE_CALLBACK, NULL, NULL, NULL, NULL));
	E(SetupCloseFileQueue(q));
	E(SetupSetSourceListA(0, NULL, 0));
	E(SetupSetSourceListA(SRCLIST_TEMPORARY, NULL, 0));
	SetupCancelTemporarySourceList();
	E(SetupLogErrorA("x", LogSevInformation));         /* no log open: fails without an error code */
	E(SetupCreateDiskSpaceListA(NULL, 0, 0) != NULL);
	E(SetupCreateDiskSpaceListA(NULL, 0, 7) != NULL);
	E(SetupCreateDiskSpaceListA((PVOID) 1, 0, 0) != NULL);
	/* the section to install: Windows 9x knows no .NT decorations */
	{
		const char* secs[3] = { "S", "nope", NULL };
		int i;
		for (i = 0 ; i < 3 ; i++)
		{
			memset(buf, 'X', 20);
			buf[20] = 0;
			req = 77;
			ext = (char*) 1;
			SetLastError(0xdead);
			req = SetupDiGetActualSectionToInstallA(h, secs[i], buf, 512, &req, &ext) ? req : 1000 + req;
			/* a NULL name: Windows 98 SE copies 3 characters of no meaning (not printed) */
			P("SetupDiGetActualSectionToInstallA(%s) = %lu err %lx \"%s\" extension %s", secs[i] ? secs[i] : "NULL", req,
					GetLastError(), secs[i] ? buf : "(not printed)", ext == (char*) 1 ? "untouched" : ext ? ext : "NULL");
		}
		ext = (char*) 1;
		SetLastError(0xdead);
		P("  NULL INF = %d err %lx", SetupDiGetActualSectionToInstallA(NULL, "S", buf, 512, &req, &ext), GetLastError());
		SetLastError(0xdead);
		P("  buffer 1 = %d err %lx req %lu", SetupDiGetActualSectionToInstallA(h, "S", buf, 1, &req, &ext), GetLastError(), req);
		SetLastError(0xdead);
		P("  no buffer = %d err %lx req %lu", SetupDiGetActualSectionToInstallA(h, "S", NULL, 0, &req, &ext), GetLastError(), req);
	}
	SetupCloseInfFile(h);
	DeleteFileA(path);
}

static void t_filelog(void)
{
	char log[MAX_PATH], buf[256];
	HSPFILELOG fl;
	DWORD req;
	int i;
	BOOL r;
	P("[SETUPAPI file logs]");
	sprintf(log, "%sK98FLOG.LOG", tmpdir);
	DeleteFileA(log);
	E(SetupInitializeFileLogA(NULL, 0) != INVALID_HANDLE_VALUE);
	E(SetupInitializeFileLogA(log, SPFILELOG_SYSTEMLOG) != INVALID_HANDLE_VALUE);
	SetLastError(0xdead);
	fl = SetupInitializeFileLogA(log, SPFILELOG_QUERYONLY);
	P("SetupInitializeFileLogA(missing, QUERYONLY) = %d err %lx, file made %d", fl != INVALID_HANDLE_VALUE, GetLastError(),
			GetFileAttributesA(log) != (DWORD) -1);
	if (fl != INVALID_HANDLE_VALUE)
	{
		E(SetupQueryFileLogA(fl, "S", "x", SetupFileLogSourceFilename, buf, 256, &req));
		E(SetupLogFileA(fl, "S", "y", "c:\\y", 0, NULL, NULL, NULL, 0));
		E(SetupRemoveFileLogEntryA(fl, "S", "c:\\y"));
		SetupTerminateFileLog(fl);
	}
	SetLastError(0xdead);
	fl = SetupInitializeFileLogA(log, 0);
	P("SetupInitializeFileLogA(existing, 0) = %d err %lx", fl != INVALID_HANDLE_VALUE, GetLastError());
	if (fl == INVALID_HANDLE_VALUE)
		return;
	E(SetupLogFileA(fl, "S", "c:\\src\\a.txt", "c:\\windows\\system\\a.txt", 0x1234, "tag", "Disk 1", "x.cab", 0));
	E(SetupLogFileA(fl, "S", "b.txt", "c:\\windows\\b.txt", 7, "t2", NULL, "o", SPFILELOG_OEMFILE));
	E(SetupLogFileA(fl, "S", "c.txt", "C:\\WINDOWS\\B.TXT", 8, NULL, "d,c", NULL, 0x80));
	E(SetupLogFileA(fl, "S", "", "c:\\e.txt", 0, "", "", "", 0));
	E(SetupLogFileA(fl, "S", "a b", "c:\\f x", 9, "t g", "d \"q\"", NULL, 0));
	E(SetupLogFileA(fl, "T", "f.txt", "c:\\f.txt", 0xffffffff, NULL, NULL, NULL, 0));
	E(SetupLogFileA(fl, NULL, "g", "c:\\g", 0, NULL, NULL, NULL, 0));
	E(SetupLogFileA(NULL, "S", "h", "c:\\h", 0, NULL, NULL, NULL, 0));
	/* (the file is not shown here: on Windows 98 SE it reads back as 66 bytes of uninitialised disk data at this
	   point, so neither its size nor its text is printed) */
	for (i = 0 ; i <= 5 ; i++)
	{
		memset(buf, 0, sizeof(buf));
		req = 0;
		SetLastError(0xdead);
		r = SetupQueryFileLogA(fl, "S", "c:\\windows\\system\\a.txt", (SetupFileLogInfo) i, buf, sizeof(buf), &req);
		P("SetupQueryFileLogA(a.txt, %d) = %d err %lx \"%s\" req %lu", i, r, GetLastError(), buf, req);
	}
	for (i = 0 ; i <= 4 ; i++)
	{
		memset(buf, 0, sizeof(buf));
		req = 0;
		SetLastError(0xdead);
		r = SetupQueryFileLogA(fl, "S", "c:\\f x", (SetupFileLogInfo) i, buf, sizeof(buf), &req);
		P("SetupQueryFileLogA(f x, %d) = %d err %lx \"%s\" req %lu", i, r, GetLastError(), buf, req);
	}
	E(SetupQueryFileLogA(fl, "s", "C:\\WINDOWS\\SYSTEM\\A.TXT", SetupFileLogSourceFilename, buf, sizeof(buf), &req));
	E(SetupQueryFileLogA(fl, "S", "c:\\nope", SetupFileLogSourceFilename, buf, sizeof(buf), &req));
	E(SetupQueryFileLogA(fl, "S", "c:\\windows\\system\\a.txt", SetupFileLogSourceFilename, buf, 3, &req));
	P("  req %lu", req);
	E(SetupQueryFileLogA(fl, "S", "c:\\windows\\system\\a.txt", SetupFileLogSourceFilename, NULL, 0, &req));
	P("  req %lu", req);
	E(SetupQueryFileLogA(fl, NULL, "c:\\f.txt", SetupFileLogChecksum, buf, sizeof(buf), &req));
	E(SetupQueryFileLogA(fl, "S", NULL, SetupFileLogChecksum, buf, sizeof(buf), &req));
	E(SetupQueryFileLogA(NULL, "S", "c:\\f.txt", SetupFileLogChecksum, buf, sizeof(buf), &req));
	E(SetupRemoveFileLogEntryA(fl, "S", "c:\\windows\\system\\a.txt") != FALSE);
	E(SetupRemoveFileLogEntryA(fl, "S", "c:\\nope") != FALSE);
	E(SetupRemoveFileLogEntryA(fl, NULL, "c:\\nope"));
	E(SetupRemoveFileLogEntryA(NULL, "S", "c:\\nope"));
	E(SetupRemoveFileLogEntryA(fl, "T", NULL) != FALSE);
	E(SetupLogFileA(fl, "S", "h", NULL, 0, NULL, NULL, NULL, 0));     /* a NULL target removes the section */
	dump_text(log);
	E(SetupTerminateFileLog(fl));
	E(SetupTerminateFileLog(NULL));
	SetLastError(0xdead);
	fl = SetupInitializeFileLogA(log, SPFILELOG_FORCENEW);
	P("SetupInitializeFileLogA(FORCENEW) = %d err %lx", fl != INVALID_HANDLE_VALUE, GetLastError());
	if (fl != INVALID_HANDLE_VALUE)
		SetupTerminateFileLog(fl);
	dump_text(log);
	DeleteFileA(log);
	SetLastError(0xdead);
	fl = SetupInitializeFileLogA("C:\\K98NODIR\\X\\Y.LOG", 0);
	P("SetupInitializeFileLogA(missing folder) = %d err %lx", fl != INVALID_HANDLE_VALUE, GetLastError());
}

/* the oem*.inf files of the INF folder, as a list of names */
static int list_oem(char names[][16], int max)
{
	char pat[MAX_PATH];
	WIN32_FIND_DATAA fd;
	HANDLE h;
	int n = 0;
	GetWindowsDirectoryA(pat, MAX_PATH);
	lstrcatA(pat, "\\INF\\OEM*.INF");
	h = FindFirstFileA(pat, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	do
		if (n < max && lstrlenA(fd.cFileName) < 16)
			lstrcpyA(names[n++], fd.cFileName);
	while (FindNextFileA(h, &fd));
	FindClose(h);
	return n;
}

static void t_oeminf(void)
{
	static char before[512][16], after[512][16];
	char a[MAX_PATH], b[MAX_PATH], d[MAX_PATH], d2[MAX_PATH], win[MAX_PATH], *comp;
	int nb, na, i, k;
	DWORD n;
	BOOL r;
	FILE* x;
	P("[SETUPAPI SetupCopyOEMInf]");
	GetWindowsDirectoryA(win, MAX_PATH);
	nb = list_oem(before, 512);
	sprintf(a, "%sK98OEMA.INF", tmpdir);
	sprintf(b, "%sK98OEMB.INF", tmpdir);
	x = fopen(a, "wb");
	fputs("[Version]\r\nSignature=\"$CHICAGO$\"\r\nClass=K98Test\r\n; k98dev test INF A, removed again\r\n[A]\r\n", x);
	fclose(x);
	x = fopen(b, "wb");
	fputs("[Version]\r\nSignature=\"$CHICAGO$\"\r\n; k98dev test INF B, removed again\r\n[B]\r\n", x);
	fclose(x);
	/* the names depend on the oem*.inf files already there: printed relative to the INF folder, numbers compared */
#define OEMNAME(s) (lstrlenA(s) > lstrlenA(win) && !strncmp(s, win, lstrlenA(win)) ? s + lstrlenA(win) : s)
	comp = (char*) 1;
	SetLastError(0xdead);
	r = SetupCopyOEMInfA(a, NULL, SPOST_NONE, 0, d, MAX_PATH, &n, &comp);
	P("SetupCopyOEMInfA(A) = %d err %lx: <Windows>%.5s... (oem<n>.inf %d) req ok %d component %s", r, GetLastError(),
			r ? OEMNAME(d) : "", r && strstr(d, "\\oem") && strstr(d, ".inf"), r && n == (DWORD) lstrlenA(d) + 1,
			comp == (char*) 1 ? "untouched" : "set");
	if (!r)
		d[0] = 0;
	if (d[0])
		dump_text(d);
	SetLastError(0xdead);
	r = SetupCopyOEMInfA(b, NULL, SPOST_NONE, 0, d2, MAX_PATH, &n, NULL);
	P("SetupCopyOEMInfA(B) = %d err %lx, another name %d", r, GetLastError(), r && lstrcmpiA(d, d2));
	SetLastError(0xdead);
	r = SetupCopyOEMInfA(a, NULL, SPOST_NONE, 0, b, MAX_PATH, &n, NULL);
	P("SetupCopyOEMInfA(A again) = %d err %lx, the same name %d", r, GetLastError(), r && !lstrcmpiA(d, b));
	SetLastError(0xdead);
	r = SetupCopyOEMInfA(a, NULL, SPOST_NONE, SP_COPY_NOOVERWRITE, b, MAX_PATH, &n, NULL);
	P("SetupCopyOEMInfA(A, NOOVERWRITE) = %d err %lx, the same name %d", r, GetLastError(), !lstrcmpiA(d, b));
	E(SetupCopyOEMInfA(a, "c:\\media", SPOST_PATH, 0, b, MAX_PATH, &n, NULL));
	E(SetupCopyOEMInfA(a, NULL, 7, 0, b, MAX_PATH, &n, NULL));
	E(SetupCopyOEMInfA(a, NULL, SPOST_NONE, 0, NULL, 0, &n, NULL));
	P("  req ok %d", n == (DWORD) lstrlenA(d) + 1);
	E(SetupCopyOEMInfA(a, NULL, SPOST_NONE, 0, b, 3, &n, NULL));
	E(SetupCopyOEMInfA(NULL, NULL, SPOST_NONE, 0, b, MAX_PATH, &n, NULL));
	E(SetupCopyOEMInfA("C:\\K98NOPE.INF", NULL, SPOST_NONE, 0, b, MAX_PATH, &n, NULL));
	/* remove what this test made: the new oem*.inf files and their precompiled .PNF */
	na = list_oem(after, 512);
	for (i = 0, k = 0 ; i < na ; i++)
	{
		int j, old = 0;
		for (j = 0 ; j < nb ; j++)
			if (!lstrcmpiA(after[i], before[j]))
				old = 1;
		if (!old)
		{
			char p[MAX_PATH];
			sprintf(p, "%s\\INF\\%s", win, after[i]);
			DeleteFileA(p);
			lstrcpyA(p + lstrlenA(p) - 3, "PNF");
			DeleteFileA(p);
			k++;
		}
	}
	P("new oem*.inf files: %d (removed)", k);
	sprintf(a, "%sK98OEMA.INF", tmpdir);
	DeleteFileA(a);
	sprintf(b, "%sK98OEMB.INF", tmpdir);
	DeleteFileA(b);
}

typedef DWORD (WINAPI *fn1)(DWORD);
typedef DWORD (WINAPI *fn2)(DWORD, DWORD);
typedef DWORD (WINAPI *fn3)(DWORD, DWORD, DWORD);
typedef DWORD (WINAPI *fn4)(DWORD, DWORD, DWORD, DWORD);

static void t_helpers(void)
{
	HMODULE m = GetModuleHandleA("setupapi.dll");
	fn2 gfs = (fn2) GetProcAddress(m, "pSetupGuidFromString");
	fn3 sfg = (fn3) GetProcAddress(m, "pSetupStringFromGuid");
	fn1 msp = (fn1) GetProcAddress(m, "pSetupMakeSurePathExists");
	fn2 u2m = (fn2) GetProcAddress(m, "UnicodeToMultiByte");
	fn2 m2u = (fn2) GetProcAddress(m, "MultiByteToUnicode");
	fn2 gf = (fn2) GetProcAddress(m, "pSetupGetField");
	fn4 gis = (fn4) GetProcAddress(m, "SetupGetInfSections");
	fn1 myfree = (fn1) GetProcAddress(m, "MyFree");
	char buf[512], p[MAX_PATH];
	GUID gd;
	DWORD r, req;
	HINF h;
	FILE* x;
	P("[SETUPAPI helpers]");
	P("exported: %d %d %d %d %d %d %d", gfs != NULL, sfg != NULL, msp != NULL, u2m != NULL, m2u != NULL, gf != NULL, gis != NULL);
	if (!gfs || !sfg || !msp || !u2m || !m2u || !gf || !gis || !myfree)
		return;
	memset(&gd, 0x55, sizeof(g));
	E(gfs((DWORD) "{4d36e97d-e325-11ce-bfc1-08002be10318}", (DWORD) &gd));
	P("  %08lx-%04x-%04x-%02x%02x", gd.Data1, gd.Data2, gd.Data3, gd.Data4[0], gd.Data4[7]);
	E(gfs((DWORD) "4d36e97d-e325-11ce-bfc1-08002be10318", (DWORD) &gd));
	E(gfs((DWORD) "{4D36E97D-E325-11CE-BFC1-08002BE10318}", (DWORD) &gd));
	E(gfs((DWORD) "{4d36e97d-e325-11ce-bfc1-08002be1031}", (DWORD) &gd));
	E(gfs((DWORD) "{zz}", (DWORD) &gd));
	memset(buf, 0, sizeof(buf));
	E(sfg((DWORD) &gd, (DWORD) buf, 64));
	P("  \"%s\"", buf);
	E(sfg((DWORD) &gd, (DWORD) buf, 38));
	E(sfg((DWORD) &gd, (DWORD) buf, 39));
	sprintf(p, "%sK98MSP1\\K98MSP2\\FILE.TXT", tmpdir);
	E(msp((DWORD) p));
	sprintf(p, "%sK98MSP1\\K98MSP2", tmpdir);
	P("  folder made %d", (GetFileAttributesA(p) & FILE_ATTRIBUTE_DIRECTORY) != 0 && GetFileAttributesA(p) != (DWORD) -1);
	lstrcatA(p, "\\FILE.TXT");
	P("  file name made %d", GetFileAttributesA(p) != (DWORD) -1);
	E(msp((DWORD) p));
	sprintf(p, "%sK98MSP1\\K98MSP2", tmpdir);
	RemoveDirectoryA(p);
	sprintf(p, "%sK98MSP1", tmpdir);
	RemoveDirectoryA(p);
	E(msp(0));
	E(msp((DWORD) "nofolder"));
	r = u2m((DWORD) L"abc", CP_ACP);
	P("UnicodeToMultiByte(abc) = \"%s\"", r ? (char*) r : "NULL");
	if (r)
		myfree(r);
	E(u2m(0, CP_ACP));
	r = m2u((DWORD) "abc", CP_ACP);
	P("MultiByteToUnicode(abc) = %s", r ? (lstrcmpW((WCHAR*) r, L"abc") ? "other" : "\"abc\"") : "NULL");
	if (r)
		myfree(r);
	sprintf(p, "%sK98SECT.INF", tmpdir);
	x = fopen(p, "wb");
	fputs("[Version]\r\nSignature=\"$CHICAGO$\"\r\n[Alpha]\r\nk = v1, v2\r\n[beta]\r\n[Strings]\r\n", x);
	fclose(x);
	h = SetupOpenInfFileA(p, NULL, INF_STYLE_WIN4, NULL);
	{
		INFCONTEXT c;
		char* s;
		SetupFindFirstLineA(h, "Alpha", NULL, &c);
		r = gf((DWORD) &c, 0);
		P("pSetupGetField(0) = \"%s\"", r ? (char*) r : "NULL");
		r = gf((DWORD) &c, 2);
		P("pSetupGetField(2) = \"%s\"", r ? (char*) r : "NULL");
		E(gf((DWORD) &c, 3));
		/* a NULL context: Windows 98 SE returns a pointer to no INF text: only whether it is NULL is printed */
		SetLastError(0xdead);
		r = gf(0, 1);
		P("gf(0, 1) = %s err %lx", r ? "nonzero" : "0", GetLastError());
		memset(buf, 0, sizeof(buf));
		req = 77;
		E(gis((DWORD) h, (DWORD) buf, sizeof(buf), (DWORD) &req));
		/* Windows 98 SE lists the sections in an order of its own: sorted here */
		{
			char* names[16];
			int n = 0, i, j;
			char line[256] = "";
			for (s = buf ; *s && n < 16 ; s += lstrlenA(s) + 1)
				names[n++] = s;
			for (i = 0 ; i < n ; i++)
				for (j = i + 1 ; j < n ; j++)
					if (lstrcmpA(names[j], names[i]) < 0)
					{
						char* t = names[i];
						names[i] = names[j];
						names[j] = t;
					}
			for (i = 0 ; i < n ; i++)
				sprintf(line + lstrlenA(line), " [%s]", names[i]);
			P("  req %lu:%s", req, line);
		}
		E(gis((DWORD) h, 0, 0, (DWORD) &req));
		E(gis((DWORD) h, (DWORD) buf, 3, (DWORD) &req));
		E(gis(0, (DWORD) buf, sizeof(buf), (DWORD) &req));
	}
	SetupCloseInfFile(h);
	DeleteFileA(p);
	E(SetupSetPlatformPathOverrideA(NULL));
	E(SetupSetPlatformPathOverrideA("alpha"));
}

int main(int argc, char** argv)
{
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX | SEM_NOGPFAULTERRORBOX);
	GetTempPathA(sizeof(tmpdir), tmpdir);
	if (argc > 2 && !strcmp(argv[1], "/child"))
		return child_main(argv[2]);
	g = CreateFileA("k98dev.log", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	if (g == INVALID_HANDLE_VALUE)
		return 99;
	SetUnhandledExceptionFilter(step_fault);
	run_step("t_inf", t_inf);
	run_step("t_cm", t_cm);
	run_step("t_setupdi", t_setupdi);
	run_step("t_machine", t_machine);
	run_step("t_sets", t_sets);
	run_step("t_inf2", t_inf2);
	run_step("t_inf3", t_inf3);
#ifndef K98DEV_NO_FILES          /* -DK98DEV_NO_FILES: without the file part */
	run_step("t_files", t_files);
	run_step("t_queue", t_queue);
	run_step("t_defcb", t_defcb);
	run_step("t_install", t_install);
	run_step("t_files_more", t_files_more);
#endif
	run_step("t_args", t_args);
	run_step("t_filelog", t_filelog);
	run_step("t_oeminf", t_oeminf);
	run_step("t_helpers", t_helpers);
	P("END");
	CloseHandle(g);
	return 0;
}
