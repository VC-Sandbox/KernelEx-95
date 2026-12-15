/*
 *  k98alr - USER32 AlignRects(LPRECT rects, DWORD count, DWORD primary, DWORD flags) on many layouts (GPL v2).
 *  Windows 98 SE has it (a thunk into 16-bit USER.EXE: the display control panel arranges its monitor rectangles
 *  with it); Windows 95 gets it from KernelEx-95 (apilibs/kexbases/k95/k95_alignrects.c). Run it on both and diff
 *  the logs: every line is self-contained (input, primary, flags -> result, last error, output rectangles), so the
 *  logs of two machines only differ where the behaviour differs.
 *
 *  Sections
 *    [measured]  the three layouts of verify/k98stub.c, flags 0..7
 *    [snap]      one rectangle beside the primary one, offset by -12..12 on both axes (grid rounding: flags 2
 *                snaps only, flags 0 also arranges), also with the primary rectangle off the origin and with
 *                negative coordinates
 *    [sides]     a second rectangle overlapping / touching / apart on every side, diagonal, at a corner, inside,
 *                identical; primary 0 and 1; flags 0..7
 *    [chains]    three and four rectangles: chains, overlaps with several, a far one, rows, columns, L shapes
 *    [degenerate] empty and inverted rectangles, all at one place, coordinates beyond 16 bits, count 1
 *    [generated] pseudo-random layouts (fixed seed, the same on every machine) of 2..4 rectangles of usual and odd
 *                monitor sizes, every primary index, flags 0..7
 *    [arguments] NULL, count 0, primary outside the array, all flags, a short buffer - each in a child process,
 *                so a fault is logged ("FAULT c0000005") instead of ending the test
 *
 *  Usage: k98alr [log file]     (default k98alr.log beside the EXE)
 *  Build (no SSE, Windows 4.0):
 *    i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98alr.exe k98alr.c
 *  Build-machine test of KernelEx-95's code under wine: add -DK98ALR_LOCAL -x c++ -Iapilibs/kexbases/k95
 *  (compile as C++ with clang++, see tools/k95stubtest.c) - the probe then calls k95_AlignRects instead.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifdef K98ALR_LOCAL
#include "../apilibs/kexbases/k95/k95_alignrects.c"
#endif

typedef BOOL (WINAPI* ALR)(LPRECT, DWORD, DWORD, DWORD);

static FILE* g;
static ALR al;
static char self[MAX_PATH], tmpname[MAX_PATH];
static unsigned long ncase;

#define MAXR 8

static void put_rects(FILE* f, const RECT* r, DWORD n)
{
	DWORD i;
	for (i = 0 ; i < n ; i++)
		fprintf(f, " %ld,%ld,%ld,%ld", r[i].left, r[i].top, r[i].right, r[i].bottom);
}

/* one call: "Cnnnn n=.. p=.. f=..: input -> result (error): output" */
static void one(const RECT* in, DWORD n, DWORD primary, DWORD flags)
{
	RECT r[MAXR + 1];
	BOOL b;
	DWORD e;
	memset(r, 0xcc, sizeof(r));
	memcpy(r, in, n * sizeof(RECT));
	SetLastError(0xdead);
	b = al(r, n, primary, flags);
	e = GetLastError();
	fprintf(g, "C%04lu n=%lu p=%lu f=%lu:", ++ncase, n, primary, flags);
	put_rects(g, in, n);
	fprintf(g, " -> %d (%lu):", b, e);
	put_rects(g, r, n);
	if (memcmp(&r[n], "\xcc\xcc\xcc\xcc", 4))
		fprintf(g, " [wrote past count]");
	fprintf(g, "\n");
}

static void all_flags(const RECT* in, DWORD n, DWORD primary)
{
	DWORD f;
	for (f = 0 ; f < 8 ; f++)
		one(in, n, primary, f);
}

static void all_primaries(const RECT* in, DWORD n)
{
	DWORD p;
	for (p = 0 ; p < n ; p++)
		all_flags(in, n, p);
}

static void section(const char* s)
{
	fprintf(g, "[%s]\n", s);
	fflush(g);
}

static void set(RECT* r, LONG l, LONG t, LONG w, LONG h)
{
	r->left = l;
	r->top = t;
	r->right = l + w;
	r->bottom = t + h;
}

static void t_measured(void)
{
	static const RECT sets[][3] = {
		{ { 0, 0, 640, 480 }, { 600, 0, 1240, 480 }, { 0, 0, 0, 0 } },
		{ { 0, 0, 640, 480 }, { 700, 100, 1340, 580 }, { 0, 0, 0, 0 } },
		{ { 0, 0, 800, 600 }, { 0, 600, 800, 1200 }, { 900, 0, 1700, 600 } },
	};
	section("measured");
	all_flags(sets[0], 2, 0);
	all_flags(sets[1], 2, 0);
	all_flags(sets[2], 3, 0);
}

static void t_snap(void)
{
	RECT r[2];
	LONG k;
	DWORD f;
	section("snap");
	for (f = 0 ; f < 4 ; f++)
	{
		for (k = -12 ; k <= 12 ; k++)      /* right of the primary rectangle, y offset k */
		{
			set(&r[0], 0, 0, 640, 480);
			set(&r[1], 640 + k, k, 640, 480);
			one(r, 2, 0, f);
		}
		for (k = -12 ; k <= 12 ; k++)      /* left of it: negative coordinates */
		{
			set(&r[0], 0, 0, 640, 480);
			set(&r[1], -640 + k, -100 + k, 640, 480);
			one(r, 2, 0, f);
		}
		for (k = -12 ; k <= 12 ; k++)      /* primary rectangle off the origin (5,3) */
		{
			set(&r[0], 5, 3, 640, 480);
			set(&r[1], 645 + k, 3 + k, 640, 480);
			one(r, 2, 0, f);
		}
		for (k = -12 ; k <= 12 ; k++)      /* primary is the second one, off the origin (-13,22) */
		{
			set(&r[0], 627 + k, 22 + k, 640, 480);
			set(&r[1], -13, 22, 640, 480);
			one(r, 2, 1, f);
		}
	}
	/* far away and odd sizes */
	set(&r[0], 0, 0, 1024, 768); set(&r[1], 3001, 2005, 641, 479); all_flags(r, 2, 0);
	set(&r[0], 0, 0, 1024, 768); set(&r[1], -3001, -2005, 641, 479); all_flags(r, 2, 0);
	set(&r[0], 3, 5, 1027, 771); set(&r[1], 1030, 5, 641, 479); all_flags(r, 2, 0);
}

static void t_sides(void)
{
	/* second rectangle (640x480) relative to a primary 0,0,800,600: dx, dy of its top-left corner */
	static const LONG pos[][2] = {
		{ 760, 0 }, { 800, 0 }, { 860, 0 }, { 760, 100 }, { 860, 100 }, { 860, -100 }, { 760, 500 },   /* right */
		{ -600, 0 }, { -640, 0 }, { -700, 0 }, { -600, 120 }, { -700, 50 },                             /* left */
		{ 0, 560 }, { 0, 600 }, { 0, 650 }, { 100, 560 }, { 100, 650 }, { 300, 700 },                   /* below */
		{ 0, -440 }, { 0, -480 }, { 0, -530 }, { 80, -440 }, { 80, -530 },                              /* above */
		{ 800, 600 }, { -640, -480 }, { 800, -480 }, { -640, 600 },                                     /* corners */
		{ 850, 650 }, { -700, -540 }, { 900, -600 }, { -720, 640 },                                     /* diagonal */
		{ 780, 590 }, { -620, -470 }, { 790, 400 }, { 400, 590 },                                       /* corner overlaps */
		{ 80, 60 }, { 0, 0 }, { 160, 120 }, { 400, 300 }, { 300, 10 }, { 10, 300 },                     /* inside / over */
		{ 2000, 0 }, { 0, 2000 }, { 5000, 5000 }, { -5000, 30 },                                        /* far */
	};
	RECT r[2];
	DWORD i;
	section("sides");
	for (i = 0 ; i < sizeof(pos) / sizeof(pos[0]) ; i++)
	{
		set(&r[0], 0, 0, 800, 600);
		set(&r[1], pos[i][0], pos[i][1], 640, 480);
		all_primaries(r, 2);
	}
	/* same size, identical */
	set(&r[0], 0, 0, 640, 480); set(&r[1], 0, 0, 640, 480); all_primaries(r, 2);
	/* bigger second one around the primary */
	set(&r[0], 100, 100, 640, 480); set(&r[1], 0, 0, 1024, 768); all_primaries(r, 2);
}

static void t_chains(void)
{
	static const LONG lay[][4][4] = {      /* left, top, width, height; width 0 ends a layout of fewer than 4 */
		{ { 0, 0, 640, 480 }, { 640, 0, 640, 480 }, { 1280, 0, 640, 480 }, { 0 } },           /* row, touching */
		{ { 0, 0, 640, 480 }, { 700, 0, 640, 480 }, { 1400, 0, 640, 480 }, { 0 } },           /* row, gaps */
		{ { 0, 0, 640, 480 }, { 600, 0, 640, 480 }, { 1200, 0, 640, 480 }, { 0 } },           /* row, overlaps */
		{ { 640, 0, 640, 480 }, { 0, 0, 640, 480 }, { 1280, 0, 640, 480 }, { 0 } },           /* primary in the middle */
		{ { 0, 0, 640, 480 }, { 0, 500, 640, 480 }, { 0, 1000, 640, 480 }, { 0 } },           /* column, gaps */
		{ { 0, 0, 640, 480 }, { 0, 400, 640, 480 }, { 0, 800, 640, 480 }, { 0 } },            /* column, overlaps */
		{ { 0, 0, 800, 600 }, { 800, 0, 800, 600 }, { 0, 600, 800, 600 }, { 800, 600, 800, 600 } }, /* 2x2 */
		{ { 0, 0, 800, 600 }, { 850, 0, 800, 600 }, { 0, 650, 800, 600 }, { 850, 650, 800, 600 } }, /* 2x2 gaps */
		{ { 0, 0, 800, 600 }, { 750, 0, 800, 600 }, { 0, 550, 800, 600 }, { 750, 550, 800, 600 } }, /* 2x2 over */
		{ { 0, 0, 800, 600 }, { 2000, 0, 800, 600 }, { 4000, 0, 800, 600 }, { 0 } },          /* far row */
		{ { 0, 0, 800, 600 }, { 700, 500, 640, 480 }, { 100, 100, 640, 480 }, { 0 } },        /* both overlap */
		{ { 0, 0, 640, 480 }, { 320, 240, 640, 480 }, { 640, 480, 640, 480 }, { 960, 720, 640, 480 } }, /* stairs */
		{ { 0, 0, 640, 480 }, { 640, 0, 640, 480 }, { 640, 480, 640, 480 }, { 0 } },          /* L */
		{ { 0, 0, 640, 480 }, { 700, 300, 640, 480 }, { -700, -300, 640, 480 }, { 0 } },      /* both sides */
		{ { 0, 0, 640, 480 }, { 3000, 3000, 640, 480 }, { 700, 0, 640, 480 }, { 0 } },        /* far one first */
		{ { 0, 0, 640, 480 }, { 0, 0, 640, 480 }, { 0, 0, 640, 480 }, { 0, 0, 640, 480 } },   /* all identical */
		{ { 0, 0, 1024, 768 }, { 1024, 0, 800, 600 }, { 1824, 0, 640, 480 }, { -640, 288, 640, 480 } },
		{ { 0, 0, 1024, 768 }, { 1030, 168, 800, 600 }, { 1835, 290, 640, 480 }, { -650, 300, 640, 480 } },
	};
	RECT r[4];
	DWORD i, n;
	section("chains");
	for (i = 0 ; i < sizeof(lay) / sizeof(lay[0]) ; i++)
	{
		for (n = 0 ; n < 4 && lay[i][n][2] ; n++)
			set(&r[n], lay[i][n][0], lay[i][n][1], lay[i][n][2], lay[i][n][3]);
		all_primaries(r, n);
	}
}

static void t_degenerate(void)
{
	static const RECT d[][3] = {
		{ { 0, 0, 640, 480 }, { 700, 0, 700, 480 }, { 0 } },               /* zero width */
		{ { 0, 0, 640, 480 }, { 700, 100, 1340, 100 }, { 0 } },            /* zero height */
		{ { 0, 0, 640, 480 }, { 0, 0, 0, 0 }, { 0 } },                     /* all zero */
		{ { 0, 0, 640, 480 }, { 1340, 0, 700, 480 }, { 0 } },              /* inverted x */
		{ { 0, 0, 640, 480 }, { 700, 580, 1340, 100 }, { 0 } },            /* inverted y */
		{ { 0, 0, 0, 0 }, { 700, 0, 1340, 480 }, { 0 } },                  /* empty primary */
		{ { 640, 480, 0, 0 }, { 700, 0, 1340, 480 }, { 0 } },              /* inverted primary */
		{ { 0, 0, 640, 480 }, { 40000, 0, 40640, 480 }, { 0 } },           /* beyond 16 bits */
		{ { 0, 0, 640, 480 }, { -40000, 0, -39360, 480 }, { 0 } },
		{ { 0, 0, 640, 480 }, { 32000, 32000, 32640, 32480 }, { 0 } },     /* across 32767 */
		{ { 70000, 70000, 70640, 70480 }, { 70700, 70000, 71340, 70480 }, { 0 } },
		{ { 0, 0, 640, 480 }, { 700, 0, 1340, 480 }, { 600, 0, 600, 0 } }, /* empty third */
		{ { 0, 0, 1, 1 }, { 3, 3, 4, 4 }, { 0 } },                         /* 1x1 */
		{ { 0, 0, 7, 7 }, { 9, 0, 16, 7 }, { 0 } },                        /* smaller than the grid */
	};
	RECT r[2];
	DWORD i;
	section("degenerate");
	for (i = 0 ; i < sizeof(d) / sizeof(d[0]) ; i++)
		all_primaries(d[i], d[i][2].right || d[i][2].left ? 3 : 2);
	/* count 1 */
	set(&r[0], 3, 5, 640, 480); all_flags(r, 1, 0);
	set(&r[0], -100, 9, 640, 480); all_flags(r, 1, 0);
}

static unsigned long seed = 12345;
static LONG rnd(LONG n)
{
	seed = seed * 1103515245UL + 12345UL;
	return (LONG) ((seed >> 16) % (unsigned long) n);
}

static void t_generated(void)
{
	static const LONG sizes[][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 1024 }, { 320, 200 },
		{ 641, 479 }, { 1000, 750 }, { 512, 384 } };
	static const LONG grain[] = { 1, 4, 8, 50, 100 };
	RECT r[4];
	DWORD n, k, i;
	section("generated");
	for (n = 2 ; n <= 4 ; n++)
		for (k = 0 ; k < 40 ; k++)
		{
			LONG gr = grain[rnd(5)];
			for (i = 0 ; i < n ; i++)
			{
				LONG s = rnd(8), x = (rnd(3201) - 1600) / gr * gr, y = (rnd(2401) - 1200) / gr * gr;
				if (i == 0 && rnd(2))
					x = y = 0;
				set(&r[i], x, y, sizes[s][0], sizes[s][1]);
			}
			all_primaries(r, n);
		}
}

/* ---- argument cases in child processes ---- */

static const char* arg_names[] = {
	"control: 2 rects, p 0, f 0",
	"NULL rects, count 0", "NULL rects, count 1", "NULL rects, count 2",
	"count 0, p 0", "count 0, p 1",
	"count 2, p 2", "count 2, p 3", "count 2, p ffffffff", "count 1, p 1",
	"count 2, f ffffffff", "count 2, f 8", "count 2, f 10", "count 2, f 100", "count 2, f 80000000",
	"count 8 (8 rects in a row with gaps)", "count 8, p 7",
	"rects 00000010, count 2", "rects in KERNEL32 code (read-only), count 2",
	"count 3 on a 2-rect buffer ending at a page boundary", "count 1000 on a 2-rect buffer at a page end",
	"count 80000000, p 0", "count ffffffff, p 0",
};
#define NARGS (sizeof(arg_names) / sizeof(arg_names[0]))

static LONG WINAPI child_filter(EXCEPTION_POINTERS* e)
{
	ExitProcess(0xE0000000 | (e->ExceptionRecord->ExceptionCode & 0xffff));
	return EXCEPTION_EXECUTE_HANDLER;
}

static int child(int c, const char* out)
{
	RECT buf[8], *r = buf;
	BYTE* page = (BYTE*) VirtualAlloc(NULL, 0x2000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	DWORD n = 2, p = 0, f = 0, shown, i, e;
	BOOL b;
	FILE* o;
	if (page)
		VirtualFree(page + 0x1000, 0x1000, MEM_DECOMMIT);    /* the second page is not there */
	set(&buf[0], 0, 0, 640, 480);
	set(&buf[1], 700, 100, 640, 480);
	for (i = 2 ; i < 8 ; i++)
		set(&buf[i], (LONG) i * 700, (LONG) i * 30, 640, 480);
	switch (c)
	{
	case 0: break;
	case 1: r = NULL; n = 0; break;
	case 2: r = NULL; n = 1; break;
	case 3: r = NULL; break;
	case 4: n = 0; break;
	case 5: n = 0; p = 1; break;
	case 6: p = 2; break;
	case 7: p = 3; break;
	case 8: p = 0xffffffff; break;
	case 9: n = 1; p = 1; break;
	case 10: f = 0xffffffff; break;
	case 11: f = 8; break;
	case 12: f = 0x10; break;
	case 13: f = 0x100; break;
	case 14: f = 0x80000000; break;
	case 15: n = 8; break;
	case 16: n = 8; p = 7; break;
	case 17: r = (RECT*) 0x10; break;
	case 18: r = (RECT*) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "GetVersion"); break;
	case 19: case 20:
		if (!page)
			return 0xD0000000;
		r = (RECT*) (page + 0x1000 - 2 * sizeof(RECT));
		memcpy(r, buf, 2 * sizeof(RECT));
		n = c == 19 ? 3 : 1000;
		break;
	case 21: n = 0x80000000; break;
	case 22: n = 0xffffffff; break;
	default: return 0xD000ffff;
	}
	SetLastError(0xdead);
	b = al(r, n, p, f);
	e = GetLastError();
	o = fopen(out, "w");
	if (!o)
		return 0xD0000001;
	fprintf(o, "-> %d (%lu):", b, e);
	shown = (r == buf) ? (n < 8 ? n : 8) : (c == 19 || c == 20) ? 2 : 0;
	put_rects(o, r, shown);
	fprintf(o, "\n");
	fclose(o);
	return 0;
}

static void t_arguments(void)
{
	DWORD i;
	section("arguments (each in a child process; FAULT = the call faulted)");
	for (i = 0 ; i < NARGS ; i++)
	{
		char cmd[3 * MAX_PATH], line[512];
		STARTUPINFOA si;
		PROCESS_INFORMATION pi;
		DWORD code = 0xffffffff;
		FILE* f;
		DeleteFileA(tmpname);
		memset(&si, 0, sizeof(si));
		si.cb = sizeof(si);
		sprintf(cmd, "\"%s\" /c %lu \"%s\"", self, i, tmpname);
		fprintf(g, "A%02lu %s ", i, arg_names[i]);
		if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
		{
			fprintf(g, "CreateProcess failed (%lu)\n", GetLastError());
			continue;
		}
		if (WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0)
		{
			TerminateProcess(pi.hProcess, 0xBAD);
			WaitForSingleObject(pi.hProcess, 5000);
		}
		GetExitCodeProcess(pi.hProcess, &code);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		if ((code & 0xF0000000) == 0xE0000000)
			fprintf(g, "FAULT c000%04lx\n", code & 0xffff);
		else if (code == 0xBAD)
			fprintf(g, "HUNG\n");
		else if (code != 0)
			fprintf(g, "child error %08lx\n", code);
		else if ((f = fopen(tmpname, "r")) != NULL && fgets(line, sizeof(line), f))
		{
			fputs(line, g);
			fclose(f);
		}
		else
		{
			if (f)
				fclose(f);
			fprintf(g, "no answer\n");
		}
		fflush(g);
	}
	DeleteFileA(tmpname);
}

int main(int argc, char** argv)
{
	char logname[MAX_PATH], *s;
	OSVERSIONINFOA v;
	HMODULE u = LoadLibraryA("USER32.DLL");
#ifdef K98ALR_LOCAL
	al = k95_AlignRects;
	(void) u;
#else
	al = u ? (ALR) GetProcAddress(u, "AlignRects") : NULL;
#endif
	GetModuleFileNameA(NULL, self, sizeof(self));
	if (argc >= 4 && !strcmp(argv[1], "/c"))
	{
		SetUnhandledExceptionFilter(child_filter);
		SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
		if (!al)
			return 0xD0000002;
		return child(atoi(argv[2]), argv[3]);
	}
	strcpy(logname, self);
	s = strrchr(logname, '\\');
	strcpy(s ? s + 1 : logname, "k98alr.log");
	strcpy(tmpname, logname);
	s = strrchr(tmpname, '\\');
	strcpy(s ? s + 1 : tmpname, "k98alr.tmp");
	g = fopen(argc > 1 ? argv[1] : logname, "w");
	if (!g)
		return 1;
	v.dwOSVersionInfoSize = sizeof(v);
	GetVersionExA(&v);
	fprintf(g, "k98alr: Windows %lu.%lu.%lu %s\n", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber & 0xffff,
	        v.szCSDVersion);
	if (!al)
	{
		fprintf(g, "USER32.AlignRects: missing\n");
		fclose(g);
		return 0;
	}
	t_measured();
	t_snap();
	t_sides();
	t_chains();
	t_degenerate();
	t_generated();
	t_arguments();
	fprintf(g, "done, %lu cases\n", ncase);
	fclose(g);
	return 0;
}
