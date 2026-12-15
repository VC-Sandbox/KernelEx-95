/*
 *  k98ww - write watching test (GPL v2): VirtualAlloc(MEM_WRITE_WATCH), GetWriteWatch, ResetWriteWatch.
 *  Windows 98 SE has them natively; Windows 95 gets them from KernelEx (apilibs/kexbases/k95/k95_kernel32.c).
 *  Run it on both and diff the logs: every value is printed relative to the region base (page numbers), so the
 *  logs of two machines only differ where the behaviour differs. "VAL" lines are values to compare, "PROBE" lines
 *  record facts about the system that decide how write watching can be built on 95 (see WIN95.md).
 *
 *  Sections: regions of several sizes (also MEM_TOP_DOWN, reserve-then-commit, PAGE_READONLY), a write pattern
 *  (reads must not count), GetWriteWatch with and without WRITE_WATCH_FLAG_RESET, ResetWriteWatch, arrays smaller
 *  than the number of written pages, sub-ranges, unaligned base, size 0, NULL arguments and bad flags (run in a
 *  child process, so a fault there is logged instead of ending the test), memory not allocated with
 *  MEM_WRITE_WATCH, freed and decommitted pages, writes by WriteProcessMemory (from this and from another process),
 *  by ReadFile (buffered and FILE_FLAG_NO_BUFFERING) and by other KERNEL32 functions, and - with the argument
 *  "page" - pages written, then pushed out to the swap file by touching more memory than the machine has, then read.
 *  On Windows 95 with KernelEx, PROBE lines also show the state of VKRNLEX.VXD's write watching (vxd/ww95.cpp: exact
 *  or not, pages locked) at the start, after child processes that exit with watched memory still allocated (normally
 *  and through TerminateProcess) and at the end; on 98 they read "not available". After the TerminateProcess child
 *  the [sizes] sections run a second time ("again after the TerminateProcess child: ..."): their VAL lines must
 *  equal the first pass's on both systems.
 *
 *  Usage: k98ww [log file] [page]     (default log: k98ww.log in the current directory; exit code 0)
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98ww.exe k98ww.c
 */
#define _WIN32_WINNT 0x0501
#define WINVER 0x0400
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MEM_WRITE_WATCH
#define MEM_WRITE_WATCH 0x00200000
#endif
#ifndef WRITE_WATCH_FLAG_RESET
#define WRITE_WATCH_FLAG_RESET 1
#endif

/* VKRNLEX.VXD's write-watch request (vxd/ww95_ioctl.h), Windows 95 with KernelEx only */
#define IOCTL_WW95 2
struct ww_req { DWORD op, page, count; };
struct ww_info { DWORD exact, cap, used, taken; };     /* taken: only from a VxD that knows it (16 bytes back) */

static FILE* g_log;
static char g_self[MAX_PATH];
static long g_taken = -1;                                            /* the VxD's "taken over" count at the last probe */

#define VAL(...) do { fprintf(g_log, "  VAL  "); fprintf(g_log, __VA_ARGS__); fprintf(g_log, "\n"); fflush(g_log); } while (0)
#define PROBE(...) do { fprintf(g_log, "  PROBE "); fprintf(g_log, __VA_ARGS__); fprintf(g_log, "\n"); fflush(g_log); } while (0)

static void section(const char* name)
{
	fprintf(g_log, "[%s]\n", name);
	fflush(g_log);
}

#define SENTINEL ((PVOID) 0xCCCCCCCC)
#define MAXADDR 600

/* GetWriteWatch with a log line: result, error, count, granularity, the reported pages relative to base and
 * whether the call wrote past the count it returned. cap = array size passed in *lpdwCount. */
static UINT gww(const char* what, DWORD flags, BYTE* base, BYTE* addr, SIZE_T size, ULONG_PTR cap)
{
	static PVOID a[MAXADDR + 4];
	ULONG_PTR cnt = cap, i;
	ULONG gran = 0x5a5a;
	UINT r;
	char line[4096];
	int len = 0;
	for (i = 0 ; i < MAXADDR + 4 ; i++)
		a[i] = SENTINEL;
	SetLastError(0xdead);
	r = GetWriteWatch(flags, addr, size, a, &cnt, &gran);
	len += sprintf(line + len, "%s: GetWriteWatch(%lu, base%+ld, %lx, cap %lu) = %d err %lx count %lu gran %lx",
			what, flags, (long) (addr - base), (unsigned long) size, (unsigned long) cap, (int) r,
			GetLastError(), (unsigned long) cnt, gran);
	if (r == 0 && cnt <= cap && cnt <= MAXADDR)
	{
		len += sprintf(line + len, " pages [");
		for (i = 0 ; i < cnt && len < (int) sizeof(line) - 64 ; i++)
		{
			long off = (long) ((BYTE*) a[i] - base);
			if (off & 0xfff)
				len += sprintf(line + len, "%s%+ld(unaligned)", i ? " " : "", off);
			else
				len += sprintf(line + len, "%s%ld", i ? " " : "", off / 0x1000);
		}
		len += sprintf(line + len, "]");
	}
	for (i = cnt < MAXADDR ? cnt : MAXADDR ; i < cap && i < MAXADDR ; i++)
		if (a[i] != SENTINEL)
		{
			len += sprintf(line + len, " (entry %lu past count written)", (unsigned long) i);
			break;
		}
	VAL("%s", line);
	return r;
}

static UINT rww(const char* what, BYTE* base, BYTE* addr, SIZE_T size)
{
	UINT r;
	SetLastError(0xdead);
	r = ResetWriteWatch(addr, size);
	VAL("%s: ResetWriteWatch(base%+ld, %lx) = %d err %lx", what, (long) (addr - base), (unsigned long) size, (int) r,
			GetLastError());
	return r;
}

static BYTE* walloc(const char* what, LPVOID at, SIZE_T size, DWORD type, DWORD prot)
{
	BYTE* p;
	SetLastError(0xdead);
	p = (BYTE*) VirtualAlloc(at, size, type, prot);
	VAL("%s: VirtualAlloc(%s, %lx, %lx, %lx) = %s err %lx", what, at ? "addr" : "NULL", (unsigned long) size, type,
			prot, p ? "ok" : "NULL", p ? 0 : GetLastError());
	return p;
}

static void touch(BYTE* p, const int* pages, int n)
{
	int i;
	for (i = 0 ; i < n ; i++)
		p[pages[i] * 0x1000 + (i * 37) % 0x1000] = (BYTE) (i + 1);
}

/* the VxD's write-watch state as a PROBE line; returns the number of pages it has locked (-1: not available) */
static long probe_vxd(const char* when)
{
	/* Windows 95 opens the loaded static VxD only by its path (\\.\C:\WINDOWS\KernelEx\VKRNLEX.VXD); the
	   folder is KernelEx's InstallDir */
	char path[MAX_PATH + 32] = "\\\\.\\";
	DWORD sz = MAX_PATH, type;
	HKEY k;
	HANDLE h = INVALID_HANDLE_VALUE;
	if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\KernelEx", 0, KEY_READ, &k))
	{
		if (!RegQueryValueExA(k, "InstallDir", NULL, &type, (BYTE*) path + 4, &sz) && type == REG_SZ)
		{
			lstrcatA(path, "\\VKRNLEX.VXD");
			h = CreateFileA(path, 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
		}
		RegCloseKey(k);
	}
	struct ww_req r = { 0, 0, 0 };
	struct ww_info info = { 0, 0, 0, 0 };
	DWORD got = 0;
	if (h == INVALID_HANDLE_VALUE)
	{
		PROBE("VKRNLEX write watching %s: not available (no device, err %lu)", when, GetLastError());
		return -1;
	}
	if (!DeviceIoControl(h, IOCTL_WW95, &r, sizeof(r), &info, sizeof(info), &got, NULL) || got < 12)
	{
		PROBE("VKRNLEX write watching %s: not available (err %lu)", when, GetLastError());
		CloseHandle(h);
		return -1;
	}
	CloseHandle(h);
	g_taken = got >= sizeof(info) ? (long) info.taken : -1;
	if (g_taken >= 0)
		PROBE("VKRNLEX write watching %s: exact %lu, cap %lu pages, locked now %lu, taken over from ended owners %lu",
				when, info.exact, info.cap, info.used, info.taken);
	else
		PROBE("VKRNLEX write watching %s: exact %lu, cap %lu pages, locked now %lu", when, info.exact, info.cap,
				info.used);
	return (long) info.used;
}

/* ---------------- child modes (k98ww.exe /arg n | /wpm pid addr) ---------------- */

static LONG WINAPI child_filter(EXCEPTION_POINTERS* e)
{
	ExitProcess(0xE0000000 | (e->ExceptionRecord->ExceptionCode & 0xffff));
	return EXCEPTION_EXECUTE_HANDLER;
}

/* one argument case; exit code: low 16 bits = error, bit 16 = result nonzero, bits 20.. = count; E000xxxx = fault */
static int child_arg(int n)
{
	BYTE* p = (BYTE*) VirtualAlloc(NULL, 0x4000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
	PVOID a[8];
	ULONG_PTR cnt = 8;
	ULONG gran;
	UINT r = 0;
	if (!p)
		return 0xD0000000 | (GetLastError() & 0xffff);
	p[0] = 1;
	p[0x2000] = 1;
	SetLastError(0);
	switch (n)
	{
	case 0: r = GetWriteWatch(0, p, 0x4000, a, &cnt, &gran); break;                 /* control */
	case 1: r = GetWriteWatch(0, p, 0x4000, a, NULL, &gran); break;                 /* NULL count */
	case 2: r = GetWriteWatch(0, p, 0x4000, a, &cnt, NULL); break;                  /* NULL granularity */
	case 3: r = GetWriteWatch(0, p, 0x4000, NULL, &cnt, &gran); break;              /* NULL array, count 8 */
	case 4: cnt = 0; r = GetWriteWatch(0, p, 0x4000, NULL, &cnt, &gran); break;     /* NULL array, count 0 */
	case 5: r = GetWriteWatch(2, p, 0x4000, a, &cnt, &gran); break;                 /* unknown flag */
	case 6: r = GetWriteWatch(0xffffffff, p, 0x4000, a, &cnt, &gran); break;        /* all flags */
	case 7: r = GetWriteWatch(0, NULL, 0x4000, a, &cnt, &gran); break;              /* NULL base */
	case 8: r = GetWriteWatch(0, (PVOID) 0x7fff0000, 0x4000, a, &cnt, &gran); break; /* free memory */
	case 9: r = GetWriteWatch(0, (PVOID) 0xbff70000, 0x1000, a, &cnt, &gran); break; /* KERNEL32 (shared arena) */
	case 10: r = GetWriteWatch(0, p, 0x80000000, a, &cnt, &gran); break;            /* huge size */
	case 11: r = GetWriteWatch(0, p, 0x4000, (PVOID*) 0x10, &cnt, &gran); break;   /* bad array pointer */
	case 12: r = ResetWriteWatch(NULL, 0x4000); cnt = 0; break;
	case 13: r = ResetWriteWatch(p, 0x80000000); cnt = 0; break;
	case 14: r = ResetWriteWatch((PVOID) 0x7fff0000, 0x1000); cnt = 0; break;
	case 15: r = GetWriteWatch(WRITE_WATCH_FLAG_RESET, p, 0x4000, NULL, &cnt, &gran); /* reset, NULL array */
		cnt = 8;
		r |= GetWriteWatch(0, p, 0x4000, a, &cnt, &gran) << 1;                 /* what is left */
		break;
	case 16: cnt = 0; r = GetWriteWatch(WRITE_WATCH_FLAG_RESET, p, 0x4000, a, &cnt, &gran); /* reset, count 0 */
		cnt = 8;
		r |= GetWriteWatch(0, p, 0x4000, a, &cnt, &gran) << 1;
		break;
	default: return 0xD000ffff;
	}
	return (int) (((cnt & 0xfff) << 20) | (r ? (r & 0xf) << 16 : 0) | (GetLastError() & 0xffff));
}

/* a watched region of 16 committed pages, 3 written, left allocated: mode 0 = ExitProcess, 1 = TerminateProcess
 * (no DLL_PROCESS_DETACH) */
static int child_hold(int mode)
{
	BYTE* p = (BYTE*) VirtualAlloc(NULL, 0x10000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
	if (!p)
		return 0xD0000000 | (GetLastError() & 0xffff);
	p[0] = p[0x5000] = p[0xf000] = 1;
	if (mode == 1)
		TerminateProcess(GetCurrentProcess(), 0x55);
	ExitProcess(0x44);
	return 0;
}

static const char* arg_names[] = {
	"control (two pages written)", "NULL lpdwCount", "NULL lpdwGranularity", "NULL lpAddresses, count 8",
	"NULL lpAddresses, count 0", "flags 2", "flags ffffffff", "NULL base", "free memory 7fff0000",
	"KERNEL32 at bff70000", "size 80000000", "lpAddresses 00000010", "ResetWriteWatch(NULL)",
	"ResetWriteWatch(size 80000000)", "ResetWriteWatch(free memory)",
	"reset with NULL array and count 8, then count (bit 17 = second call failed)",
	"reset with count 0, then count (bit 17 = second call failed)"
};

static DWORD run_child(const char* args)
{
	char cmd[MAX_PATH + 100];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	DWORD code = 0xffffffff;
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	sprintf(cmd, "\"%s\" %s", g_self, args);
	if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
		return 0xFFFF0000 | (GetLastError() & 0xffff);
	if (WaitForSingleObject(pi.hProcess, 60000) != WAIT_OBJECT_0)
	{
		TerminateProcess(pi.hProcess, 0xBAD);
		WaitForSingleObject(pi.hProcess, 5000);
	}
	GetExitCodeProcess(pi.hProcess, &code);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return code;
}

/* WriteProcessMemory into another process's watched region: pages 1 and 6 (one byte each) and 2 bytes across the
 * border of pages 9/10 */
static int child_wpm(DWORD pid, DWORD addr)
{
	HANDLE h = OpenProcess(PROCESS_VM_WRITE | PROCESS_VM_OPERATION, FALSE, pid);
	DWORD w = 0, ok = 0;
	BYTE b[2] = { 0x77, 0x78 };
	if (!h)
		return 0xD0000000 | (GetLastError() & 0xffff);
	ok |= WriteProcessMemory(h, (LPVOID) (addr + 0x1000 + 5), b, 1, &w) ? 1 : 0;
	ok |= WriteProcessMemory(h, (LPVOID) (addr + 0x6000 + 0x800), b, 1, &w) ? 2 : 0;
	ok |= WriteProcessMemory(h, (LPVOID) (addr + 0xa000 - 1), b, 2, &w) ? 4 : 0;
	CloseHandle(h);
	return (int) ok;
}

/* ---------------- tests ---------------- */

/* prefix: "" for the first pass, else a second pass's section prefix (its VAL lines must equal the first's) */
static void test_sizes(const char* prefix)
{
	static const struct { const char* name; SIZE_T size; DWORD type; } t[] = {
		{ "1 page", 0x1000, 0 }, { "16 pages", 0x10000, 0 }, { "17 pages", 0x11000, 0 },
		{ "unaligned size 0x2345", 0x2345, 0 }, { "1 MB", 0x100000, 0 }, { "1 MB top-down", 0x100000, MEM_TOP_DOWN },
		{ "16 pages top-down", 0x10000, MEM_TOP_DOWN }, { "4 MB", 0x400000, 0 },
	};
	int i;
	BYTE* low = NULL;
	for (i = 0 ; i < (int) (sizeof(t) / sizeof(t[0])) ; i++)
	{
		BYTE* p;
		int np = (int) ((t[i].size + 0xfff) / 0x1000), pages[6], n = 0;
		char name[100];
		sprintf(name, "%s%s", prefix, t[i].name);
		section(name);
		p = walloc("alloc", NULL, t[i].size, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH | t[i].type, PAGE_READWRITE);
		if (!p)
			continue;
		if (i == 1)
			low = p;
		if (t[i].type == MEM_TOP_DOWN && low)
			VAL("top-down region above the bottom-up 16-page region: %s", p > low ? "yes" : "no");
		gww("fresh", 0, p, p, t[i].size, MAXADDR);
		pages[n++] = 0;
		if (np > 2)
			pages[n++] = 2;
		if (np > 3)
			pages[n++] = 3;
		if (np > 16)
			pages[n++] = 16;
		if (np > 1)
			pages[n++] = np - 1;
		touch(p, pages, n);
		if (np > 1)
			VAL("read of page 1: %d", p[0x1000 + 10]);
		gww("written", 0, p, p, t[i].size, MAXADDR);
		gww("again, no reset", 0, p, p, t[i].size, MAXADDR);
		gww("with reset", WRITE_WATCH_FLAG_RESET, p, p, t[i].size, MAXADDR);
		gww("after reset", 0, p, p, t[i].size, MAXADDR);
		p[t[i].size - 1] = 9;                                        /* the last byte */
		gww("last byte written", 0, p, p, t[i].size, MAXADDR);
		rww("reset", p, p, t[i].size);
		gww("after ResetWriteWatch", 0, p, p, t[i].size, MAXADDR);
		if (np > 3)
		{
			*(DWORD*) (p + 0x2000 - 2) = 0x11223344;                     /* a DWORD across pages 1/2 */
			gww("DWORD across pages 1/2", 0, p, p, t[i].size, MAXADDR);
		}
		SetLastError(0xdead);
		VAL("VirtualFree(release) = %d", VirtualFree(p, 0, MEM_RELEASE));
	}
}

static void test_ranges(void)
{
	BYTE* p;
	static const int pages[] = { 0, 1, 2, 5, 7, 8, 12, 15 };
	section("arrays and ranges (16 pages, written: 0 1 2 5 7 8 12 15)");
	p = walloc("alloc", NULL, 0x10000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
	if (!p)
		return;
	touch(p, pages, 8);
	gww("cap 0", 0, p, p, 0x10000, 0);
	gww("cap 1", 0, p, p, 0x10000, 1);
	gww("cap 3", 0, p, p, 0x10000, 3);
	gww("cap 8", 0, p, p, 0x10000, 8);
	gww("cap 9", 0, p, p, 0x10000, 9);
	gww("pages 4..9", 0, p, p + 0x4000, 0x6000, MAXADDR);
	gww("base +0x1800 size 0x1000 (pages 1 and 2 partly)", 0, p, p + 0x1800, 0x1000, MAXADDR);
	gww("base +0x1800 size 1", 0, p, p + 0x1800, 1, MAXADDR);
	gww("size 0", 0, p, p, 0, MAXADDR);
	gww("size 0 at +0x5000", 0, p, p + 0x5000, 0, MAXADDR);
	gww("size past the region end", 0, p, p, 0x11000, MAXADDR);
	gww("pages 14..16 (past the end)", 0, p, p + 0xe000, 0x3000, MAXADDR);
	gww("base = region end", 0, p, p + 0x10000, 0x1000, MAXADDR);
	gww("reset with cap 3", WRITE_WATCH_FLAG_RESET, p, p, 0x10000, 3);
	gww("what the reset with cap 3 left", 0, p, p, 0x10000, MAXADDR);
	gww("reset pages 7..8 only", WRITE_WATCH_FLAG_RESET, p, p + 0x7000, 0x2000, MAXADDR);
	gww("what is left", 0, p, p, 0x10000, MAXADDR);
	rww("ResetWriteWatch pages 12..12", p, p + 0xc000, 0x1000);
	gww("what is left", 0, p, p, 0x10000, MAXADDR);
	rww("ResetWriteWatch +0x1800 size 1", p, p + 0x1800, 1);
	gww("what is left", 0, p, p, 0x10000, MAXADDR);
	rww("ResetWriteWatch size 0", p, p, 0);
	gww("what is left", 0, p, p, 0x10000, MAXADDR);
	rww("ResetWriteWatch past the end", p, p, 0x20000);
	gww("what is left", 0, p, p, 0x10000, MAXADDR);
	rww("ResetWriteWatch whole", p, p, 0x10000);
	gww("what is left", 0, p, p, 0x10000, MAXADDR);
	VirtualFree(p, 0, MEM_RELEASE);
}

static void test_alloc_kinds(void)
{
	BYTE *p, *q, *r;
	section("allocation kinds");
	p = walloc("commit only, no reserve", NULL, 0x4000, MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
	if (p)
		VirtualFree(p, 0, MEM_RELEASE);
	p = walloc("reserve only", NULL, 0x40000, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE);
	if (p)
	{
		gww("reserved, nothing committed", 0, p, p, 0x40000, MAXADDR);
		q = walloc("commit pages 4..7 (no MEM_WRITE_WATCH)", p + 0x4000, 0x4000, MEM_COMMIT, PAGE_READWRITE);
		r = walloc("commit pages 20..21 (with MEM_WRITE_WATCH)", p + 0x14000, 0x2000, MEM_COMMIT | MEM_WRITE_WATCH,
				PAGE_READWRITE);
		gww("committed, not written", 0, p, p, 0x40000, MAXADDR);
		if (q)
		{
			q[0x1000] = 1;
			q[0x3000] = 1;
		}
		if (r)
			r[0x1fff] = 1;
		gww("pages 5, 7, 21 written", 0, p, p, 0x40000, MAXADDR);
		{
			BOOL d;
			SetLastError(0xdead);
			d = VirtualFree(p + 0x5000, 0x1000, MEM_DECOMMIT);
			VAL("decommit page 5 = %d err %lx", d, d ? 0 : GetLastError());
		}
		gww("page 5 decommitted", 0, p, p, 0x40000, MAXADDR);
		walloc("recommit page 5", p + 0x5000, 0x1000, MEM_COMMIT, PAGE_READWRITE);
		gww("page 5 recommitted, not written", 0, p, p, 0x40000, MAXADDR);
		gww("reset", WRITE_WATCH_FLAG_RESET, p, p, 0x40000, MAXADDR);
		VAL("decommit pages 4..7 = %d", VirtualFree(p + 0x4000, 0x4000, MEM_DECOMMIT));
		walloc("recommit pages 4..7", p + 0x4000, 0x4000, MEM_COMMIT, PAGE_READWRITE);
		gww("pages 4..7 decommitted and recommitted after a reset", 0, p, p, 0x40000, MAXADDR);
		gww("part reserved, part committed: pages 0..3 only", 0, p, p, 0x4000, MAXADDR);
		VAL("release = %d", VirtualFree(p, 0, MEM_RELEASE));
		gww("released region", 0, p, p, 0x40000, MAXADDR);
		rww("released region", p, p, 0x40000);
	}
	p = walloc("read-only watched", NULL, 0x4000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READONLY);
	if (p)
	{
		DWORD old = 0;
		VAL("read %d", p[0x1000]);
		gww("read-only, read", 0, p, p, 0x4000, MAXADDR);
		BOOL vp = VirtualProtect(p + 0x2000, 0x1000, PAGE_READWRITE, &old);
		VAL("VirtualProtect(page 2, RW) = %d old %lx", vp, old);
		p[0x2000] = 1;
		gww("page 2 made writeable and written", 0, p, p, 0x4000, MAXADDR);
		vp = VirtualProtect(p + 0x1000, 0x1000, PAGE_READWRITE, &old);
		gww("page 1 made writeable, reset", WRITE_WATCH_FLAG_RESET, p, p, 0x4000, MAXADDR);
		p[0x1000] = 2;
		vp = VirtualProtect(p + 0x1000, 0x1000, PAGE_READONLY, &old);
		VAL("page 1 written, then VirtualProtect(page 1, READONLY) = %d old %lx", vp, old);
		gww("page 1 written and made read-only", 0, p, p, 0x4000, MAXADDR);
		VirtualFree(p, 0, MEM_RELEASE);
	}
	p = walloc("not watched", NULL, 0x4000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	if (p)
	{
		p[0] = 1;
		gww("not watched, page 0 written", 0, p, p, 0x4000, MAXADDR);
		gww("not watched, reset", WRITE_WATCH_FLAG_RESET, p, p, 0x4000, MAXADDR);
		rww("not watched", p, p, 0x4000);
		VirtualFree(p, 0, MEM_RELEASE);
	}
	/* two watched regions next to each other: a range over both */
	p = walloc("region A (reserve 128 KB, two allocations inside)", NULL, 0x20000, MEM_RESERVE, PAGE_NOACCESS);
	if (p)
	{
		BYTE* a;
		BYTE* b;
		VirtualFree(p, 0, MEM_RELEASE);
		a = walloc("watched A at the old address", p, 0x10000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH,
				PAGE_READWRITE);
		b = walloc("watched B right after A", p + 0x10000, 0x10000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH,
				PAGE_READWRITE);
		if (a && b)
		{
			a[0xf000] = 1;
			b[0] = 1;
			gww("range over A and B", 0, p, p, 0x20000, MAXADDR);
			gww("A only", 0, p, p, 0x10000, MAXADDR);
			gww("B only", 0, p, p + 0x10000, 0x10000, MAXADDR);
		}
		if (a)
			VirtualFree(a, 0, MEM_RELEASE);
		if (b)
			VirtualFree(b, 0, MEM_RELEASE);
	}
	/* an address that is not 64 KB aligned: the reservation starts at the 64 KB boundary below it and ends at the
	 * page holding the last byte of address + size (here pages 0..19 relative to the boundary; committed are only
	 * the pages 3..19 that hold the bytes asked for, so page 0..2 are not touched) */
	p = walloc("probe free 128 KB", NULL, 0x20000, MEM_RESERVE, PAGE_NOACCESS);
	if (p)
	{
		BYTE* u;
		VirtualFree(p, 0, MEM_RELEASE);
		u = walloc("watched at boundary+0x3800, size 0x10000", p + 0x3800, 0x10000,
				MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
		if (u)
		{
			MEMORY_BASIC_INFORMATION m;
			BYTE *first = NULL, *last = NULL, *a;
			VAL("returned address: boundary%+ld", (long) (u - p));
			/* which pages are committed depends on how the system rounds the request: write only committed ones */
			for (a = p; a < p + 0x14000; a += 0x1000)
				if (VirtualQuery(a, &m, sizeof m) && m.State == MEM_COMMIT)
				{
					if (!first) first = a;
					last = a;
				}
			VAL("committed pages: %ld..%ld", first ? (long) ((first - p) >> 12) : -1L, last ? (long) ((last - p) >> 12) : -1L);
			if (first && last)
			{
				*last = 1;
				*first = 1;
				gww("first and last committed page written, whole reservation", 0, p, p, 0x14000, MAXADDR);
				gww("last committed page only", 0, p, last, 0x1000, MAXADDR);
			}
			VAL("release at the boundary = %d", VirtualFree(p, 0, MEM_RELEASE));
		}
	}
	/* VirtualAllocEx on this process */
	SetLastError(0xdead);
	p = (BYTE*) VirtualAllocEx(GetCurrentProcess(), NULL, 0x4000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH,
			PAGE_READWRITE);
	VAL("VirtualAllocEx(self, MEM_WRITE_WATCH) = %s err %lx", p ? "ok" : "NULL", p ? 0 : GetLastError());
	if (p)
	{
		p[0x3000] = 1;
		gww("VirtualAllocEx region, page 3 written", 0, p, p, 0x4000, MAXADDR);
		VirtualFree(p, 0, MEM_RELEASE);
	}
}

static void test_args(void)
{
	int i;
	section("arguments (each in a child process; exit code: bits 20.. count, bit 16 result != 0, low word error; "
			"E000xxxx = exception)");
	for (i = 0 ; i < (int) (sizeof(arg_names) / sizeof(arg_names[0])) ; i++)
	{
		char a[32];
		DWORD c;
		sprintf(a, "/arg %d", i);
		c = run_child(a);
		VAL("%-2d %s: exit %08lx", i, arg_names[i], c);
	}
}

static void test_writers(void)
{
	BYTE* p;
	char tmp[MAX_PATH], name[MAX_PATH], arg[64];
	HANDLE f;
	DWORD n = 0, c, old = 0;
	BYTE* buf;
	int i;
	section("writers other than this program's own code (16 pages)");
	p = walloc("alloc", NULL, 0x10000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
	if (!p)
		return;
	SetLastError(0xdead);
	c = WriteProcessMemory(GetCurrentProcess(), p + 0x3000 + 1, "x", 1, &n);
	VAL("WriteProcessMemory(self, page 3) = %lu err %lx", c, c ? 0 : GetLastError());
	gww("after WriteProcessMemory from this process", WRITE_WATCH_FLAG_RESET, p, p, 0x10000, MAXADDR);
	sprintf(arg, "/wpm %lu %lu", GetCurrentProcessId(), (unsigned long) (DWORD) p);
	c = run_child(arg);
	VAL("WriteProcessMemory from another process (pages 1, 6, 9+10): exit %lx (7 = all three succeeded)", c);
	VAL("bytes: page1 %02x page6 %02x page9end %02x page10 %02x", p[0x1005], p[0x6800], p[0x9fff], p[0xa000]);
	gww("after WriteProcessMemory from another process", WRITE_WATCH_FLAG_RESET, p, p, 0x10000, MAXADDR);

	GetTempPathA(sizeof(tmp), tmp);
	GetTempFileNameA(tmp, "kww", 0, name);
	buf = (BYTE*) VirtualAlloc(NULL, 0x10000, MEM_COMMIT, PAGE_READWRITE);
	for (i = 0 ; i < 0x10000 ; i++)
		buf[i] = (BYTE) (i * 7 + 3);
	f = CreateFileA(name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	WriteFile(f, buf, 0x10000, &n, NULL);
	CloseHandle(f);
	f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	SetLastError(0xdead);
	n = 0;
	c = ReadFile(f, p + 0x2800, 0x2000, &n, NULL);
	VAL("ReadFile(8 KB at +0x2800: pages 2..4) = %lu read %lx", c, n);
	VAL("data ok: %s", !memcmp(p + 0x2800, buf, 0x2000) ? "yes" : "no");
	CloseHandle(f);
	gww("after buffered ReadFile", WRITE_WATCH_FLAG_RESET, p, p, 0x10000, MAXADDR);
	f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
	SetLastError(0xdead);
	n = 0;
	c = ReadFile(f, p + 0x8000, 0x4000, &n, NULL);
	VAL("ReadFile(NO_BUFFERING, 16 KB into pages 8..11) = %lu read %lx err %lx", c, n, c ? 0 : GetLastError());
	VAL("data ok: %s", !memcmp(p + 0x8000, buf, 0x4000) ? "yes" : "no");
	CloseHandle(f);
	gww("after unbuffered ReadFile", WRITE_WATCH_FLAG_RESET, p, p, 0x10000, MAXADDR);
	VAL("GetModuleFileNameA into page 13 = %lu", GetModuleFileNameA(NULL, (char*) p + 0xd000, 260));
	VAL("lstrcpyA into page 14: %s", lstrcpyA((char*) p + 0xe000, "abc") ? "ok" : "NULL");
	gww("after KERNEL32 writes", WRITE_WATCH_FLAG_RESET, p, p, 0x10000, MAXADDR);

	/* PROBES: how ring-0 writers treat a read-only page. A write-protect design for 95 would make watched pages
	 * read-only and catch the write faults; these show whether a ring-0 write into such a page faults, fails or
	 * goes through unseen. Plain memory, not watched. */
	section("probes: system writes into read-only pages");
	{
		BYTE* ro = (BYTE*) VirtualAlloc(NULL, 0x4000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		if (ro)
		{
			memset(ro, 0x55, 0x4000);
			VirtualProtect(ro, 0x4000, PAGE_READONLY, &old);
			f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
			SetLastError(0xdead);
			n = 0;
			c = ReadFile(f, ro + 0x1000, 0x1000, &n, NULL);
			PROBE("ReadFile into a PAGE_READONLY page = %lu read %lx err %lx, page changed: %s", c, n, GetLastError(),
					ro[0x1000] != 0x55 || ro[0x1001] != 0x55 ? "YES" : "no");
			CloseHandle(f);
			f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
			SetLastError(0xdead);
			n = 0;
			c = ReadFile(f, ro + 0x2000, 0x1000, &n, NULL);
			PROBE("unbuffered ReadFile into a PAGE_READONLY page = %lu read %lx err %lx, page changed: %s", c, n,
					GetLastError(), ro[0x2000] != 0x55 || ro[0x2001] != 0x55 ? "YES" : "no");
			CloseHandle(f);
			SetLastError(0xdead);
			c = WriteProcessMemory(GetCurrentProcess(), ro + 0x3000, "zz", 2, &n);
			PROBE("WriteProcessMemory into a PAGE_READONLY page = %lu err %lx, page changed: %s", c,
					c ? 0 : GetLastError(), ro[0x3000] != 0x55 ? "YES" : "no");
			SetLastError(0xdead);
			PROBE("IsBadWritePtr(PAGE_READONLY page) = %d", IsBadWritePtr(ro, 1));
			VirtualFree(ro, 0, MEM_RELEASE);
		}
	}
	DeleteFileA(name);
	VirtualFree(buf, 0, MEM_RELEASE);
	VirtualFree(p, 0, MEM_RELEASE);
}

/* VKRNLEX locks the committed pages of watched regions (Windows 95): they must come back when a process ends */
static void test_exits(void)
{
	long before, after;
	section("probes: watched memory left allocated by processes that end");
	before = probe_vxd("before");
	PROBE("child that calls ExitProcess: exit %lx", run_child("/hold 0"));
	after = probe_vxd("after ExitProcess");
	if (before >= 0 && after >= 0)
		PROBE("pages still locked after ExitProcess: %ld", after - before);
	PROBE("child that calls TerminateProcess on itself: exit %lx", run_child("/hold 1"));
	after = probe_vxd("after TerminateProcess");
	if (before >= 0 && after >= 0)
		PROBE("pages still locked after TerminateProcess: %ld (no DLL_PROCESS_DETACH: kept until restart)", after - before);
	/* a page made PAGE_NOACCESS (on 95 its page table entry may not be present): what is reported, and whether
	 * VKRNLEX can give its lock back when the region is released in that state */
	{
		BYTE* p = walloc("watched, page 1 to be made PAGE_NOACCESS", NULL, 0x4000,
				MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
		DWORD old = 0;
		BOOL vp;
		if (p)
		{
			before = probe_vxd("before the PAGE_NOACCESS region is released");
			p[0x1000] = 1;
			gww("page 1 written, reset", WRITE_WATCH_FLAG_RESET, p, p, 0x4000, MAXADDR);
			vp = VirtualProtect(p + 0x1000, 0x1000, PAGE_NOACCESS, &old);
			VAL("VirtualProtect(page 1, NOACCESS) = %d old %lx", vp, old);
			gww("page 1 not written since the reset, now PAGE_NOACCESS", 0, p, p, 0x4000, MAXADDR);
			vp = VirtualProtect(p + 0x1000, 0x1000, PAGE_READWRITE, &old);
			VAL("VirtualProtect(page 1, RW) = %d old %lx", vp, old);
			gww("page 1 readable again, not written", 0, p, p, 0x4000, MAXADDR);
			p[0x1000] = 2;
			vp = VirtualProtect(p + 0x1000, 0x1000, PAGE_NOACCESS, &old);
			gww("page 1 written, then PAGE_NOACCESS", 0, p, p, 0x4000, MAXADDR);
			VAL("release with page 1 PAGE_NOACCESS = %d", VirtualFree(p, 0, MEM_RELEASE));
			after = probe_vxd("after the PAGE_NOACCESS region was released");
			if (before >= 0 && after >= 0)
				PROBE("pages still locked after releasing a region with a PAGE_NOACCESS page: %ld", after - before);
		}
	}
}

/* the [sizes] sections again, after test_exits' TerminateProcess child left its locked pages behind (Windows 95: no
 * DLL_PROCESS_DETACH, no DESTROY_PROCESS); the VAL lines must equal the first pass's - on 95 they did not while
 * VKRNLEX refused the dead child's frames when they were reused for this process's watched pages */
static void test_sizes_again(void)
{
	long before, taken;
	section("probes: before the second [sizes] pass");
	before = probe_vxd("before the second [sizes] pass");
	taken = g_taken;
	test_sizes("again after the TerminateProcess child: ");
	section("probes: second [sizes] pass");
	if (before >= 0 && probe_vxd("after the second [sizes] pass") >= 0 && taken >= 0 && g_taken >= 0)
		PROBE("entries of ended owners taken over during the second pass: %ld", g_taken - taken);
}

/* pages written, then pushed to the swap file by writing more memory than the machine has, then read back:
 * write watching must still report exactly the written pages */
static void test_paging(void)
{
	MEMORYSTATUS ms;
	SIZE_T big, i;
	BYTE *p, *q = NULL;
	DWORD t;
	int k;
	static const int pages[] = { 1, 4, 9, 30, 31, 63 };
	section("paging (64 pages; written: 1 4 9 30 31 63)");
	ms.dwLength = sizeof(ms);
	GlobalMemoryStatus(&ms);
	p = walloc("alloc", NULL, 0x40000, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
	if (!p)
		return;
	for (k = 0 ; k < 64 ; k += 8)
		VAL("read of page %d: %d", k, p[k * 0x1000]);
	gww("read only", WRITE_WATCH_FLAG_RESET, p, p, 0x40000, MAXADDR);
	touch(p, pages, 6);
	big = ms.dwTotalPhys + ms.dwTotalPhys / 2;
	if (big > 0x18000000)
		big = 0x18000000;
	while (big >= 0x400000 && !(q = (BYTE*) VirtualAlloc(NULL, big, MEM_COMMIT, PAGE_READWRITE)))
		big -= 0x400000;
	VAL("pressure buffer: %s (%lu MB for %lu MB RAM)", q ? "ok" : "none", (unsigned long) (big >> 20),
			(unsigned long) (ms.dwTotalPhys >> 20));
	if (q)
	{
		t = GetTickCount();
		for (k = 0 ; k < 2 ; k++)
			for (i = 0 ; i < big ; i += 0x1000)
				q[i] = (BYTE) (i >> 12);
		VAL("pressure written twice (%lu s)", (GetTickCount() - t) / 1000);
		VirtualFree(q, 0, MEM_RELEASE);
	}
	for (k = 0 ; k < 64 ; k++)
		if (p[k * 0x1000] == 0x55)
			break;                                                       /* reads every page back in */
	gww("written, paged out, read back", 0, p, p, 0x40000, MAXADDR);
	gww("reset", WRITE_WATCH_FLAG_RESET, p, p, 0x40000, MAXADDR);
	if (q || big >= 0x400000)
	{
		q = (BYTE*) VirtualAlloc(NULL, big, MEM_COMMIT, PAGE_READWRITE);
		if (q)
		{
			for (i = 0 ; i < big ; i += 0x1000)
				q[i] = 1;
			VirtualFree(q, 0, MEM_RELEASE);
		}
	}
	gww("after a reset and more pressure, nothing written", 0, p, p, 0x40000, MAXADDR);
	VirtualFree(p, 0, MEM_RELEASE);
}

int main(int argc, char** argv)
{
	OSVERSIONINFOA v;
	int do_paging = 0, i;
	if (argc >= 3 && !strcmp(argv[1], "/arg"))
	{
		SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
		SetUnhandledExceptionFilter(child_filter);
		return child_arg(atoi(argv[2]));
	}
	if (argc >= 3 && !strcmp(argv[1], "/hold"))
		return child_hold(atoi(argv[2]));
	if (argc >= 4 && !strcmp(argv[1], "/wpm"))
		return child_wpm(strtoul(argv[2], NULL, 10), strtoul(argv[3], NULL, 10));
	for (i = 1 ; i < argc ; i++)
		if (!strcmp(argv[i], "page"))
			do_paging = 1;
	g_log = fopen(argc > 1 && strcmp(argv[1], "page") ? argv[1] : "k98ww.log", "w");
	if (!g_log)
		return 1;
	GetModuleFileNameA(NULL, g_self, sizeof(g_self));
	v.dwOSVersionInfoSize = sizeof(v);
	GetVersionExA(&v);
	fprintf(g_log, "k98ww: Windows %lu.%lu.%lu %s\n", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber & 0xffff,
			v.szCSDVersion);
	probe_vxd("at the start");
	test_sizes("");
	test_ranges();
	test_alloc_kinds();
	test_args();
	test_writers();
	test_exits();
	test_sizes_again();
	if (do_paging)
		test_paging();
	probe_vxd("at the end (every region of this process released)");
	fprintf(g_log, "done\n");
	fclose(g_log);
	return 0;
}
