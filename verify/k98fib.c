/*
 *  k98fib - fibers as Windows 98 SE answers (GPL v2). Records ConvertThreadToFiber / CreateFiber / SwitchToFiber /
 *  DeleteFiber: return kinds, last errors, GetCurrentFiber (TIB+10h) and GetFiberData before and after USER/GDI calls
 *  (Windows 95 keeps its thunk selector list at TIB+10h), what a switch keeps (registers, SEH head, stack bounds, FPU
 *  control word, last error), the stack CreateFiber makes (VirtualQuery), deep stack use, structured exceptions in a
 *  fiber, many fibers with window and GDI work, a fiber moved to another thread (with a deep stack there), a fiber procedure that returns and
 *  DeleteFiber of the running fiber (both end the thread). Run on 98 SE and on 95 with KernelEx, diff the logs.
 *    k98fib           (log k98fib.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98fib.exe k98fib.c -luser32 -lgdi32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef LPVOID (WINAPI *ctf_t)(LPVOID);
typedef LPVOID (WINAPI *cf_t)(DWORD, LPFIBER_START_ROUTINE, LPVOID);
typedef void (WINAPI *stf_t)(LPVOID);
typedef void (WINAPI *df_t)(LPVOID);
static ctf_t ctf; static cf_t cf; static stf_t stf; static df_t df;
static FILE* g; static char logname[MAX_PATH];
static void out(const char* f, ...)
{
	/* closed after every line: a crash (or a hung machine) keeps what was written */
	va_list a; DWORD e = GetLastError(); g = fopen(logname, "a"); va_start(a, f); vfprintf(g, f, a); fputc('\n', g); va_end(a); fclose(g); SetLastError(e);
}
static DWORD fsd(DWORD o) { DWORD v; __asm__ volatile ("movl %%fs:(%1), %0" : "=r"(v) : "r"(o)); return v; }
static WORD fcw(void) { WORD w; __asm__ volatile ("fnstcw %0" : "=m"(w)); return w; }
static void setcw(WORD w) { __asm__ volatile ("fldcw %0" : : "m"(w)); }
#define CUR() ((LPVOID) fsd(0x10))
#define DATA() (*(LPVOID*) fsd(0x10))
static void uiwork(void)
{
	HDC dc = GetDC(NULL); HWND w = CreateWindowA("STATIC", "x", WS_POPUP, 0, 0, 9, 9, 0, 0, 0, 0);
	HBITMAP b = CreateCompatibleBitmap(dc, 8, 8); RECT r;
	SetWindowTextA(w, "y"); GetWindowRect(w, &r); DeleteObject(b); DestroyWindow(w); ReleaseDC(NULL, dc);
}
static LPVOID mainf, f1, f2; static int hits; static volatile LONG order[64]; static int no;
static DWORD sb, sl;
static int recurse(int n) { volatile char b[1000]; b[0] = (char) n; b[999] = 1; return n ? recurse(n - 1) + b[999] : 0; }
static VOID CALLBACK fp1(LPVOID p)
{
	MEMORY_BASIC_INFORMATION m; char l; DWORD base, com = 0, a;
	out("fiber 1: param %d, current==f1 %d, data==param %d", (int) p, CUR() == f1, DATA() == p);
	out("  stack base/limit differ from thread's %d/%d, esp inside %d", fsd(4) != sb, fsd(8) != sl,
		(DWORD) &l < fsd(4) && (DWORD) &l >= fsd(8));
	out("  seh head -1 at start of chain: %d, fcw %04x, last error %lu", fsd(0) != 0, fcw(), GetLastError());
	VirtualQuery(&l, &m, sizeof(m)); base = (DWORD) m.AllocationBase;
	for (a = base; VirtualQuery((void*) a, &m, sizeof(m)) && (DWORD) m.AllocationBase == base; a += m.RegionSize)
		{ out("  region %s size %lxh protect %lx", m.State == MEM_COMMIT ? "commit" : "reserve", m.RegionSize, m.Protect);
		  if (m.State == MEM_COMMIT) com += m.RegionSize; }
	out("  allocation %lxh, committed %lxh, TIB base == top %d, TIB limit - base %lxh", a - base, com, fsd(4) == a, fsd(8) - base);
	uiwork();
	out("  after USER/GDI: current==f1 %d, data==param %d", CUR() == f1, DATA() == p);
	setcw(0x27f); SetLastError(111); order[no++] = 1; stf(mainf);
	out("fiber 1 again: fcw %04x, last error %lu, current==f1 %d", fcw(), GetLastError(), CUR() == f1);
	out("  recursion 200 KB: %d", recurse(200)); order[no++] = 3;
	stf(f2);
	order[no++] = 6; stf(mainf);
	for (;;) { hits++; stf(mainf); }
}
static EXCEPTION_DISPOSITION __cdecl eh(EXCEPTION_RECORD* r, void* fr, CONTEXT* c, void* d)
{
	hits += 100; c->Eip += 2; return ExceptionContinueExecution;
}
static VOID CALLBACK fp2(LPVOID p)
{
	order[no++] = 4;
	out("fiber 2: param %d", (int) p);
	{ DWORD rec[2]; rec[0] = fsd(0); rec[1] = (DWORD) eh; hits = 0;
	  __asm__ volatile ("movl %0, %%fs:0" : : "r"(rec));
	  __asm__ volatile ("xorl %%eax,%%eax\n .byte 0x8b,0x00" : : : "eax", "memory", "cc");
	  __asm__ volatile ("movl %0, %%fs:0" : : "r"(rec[0]));
	  out("  exception handled in the fiber: %d", hits); }
	order[no++] = 5; stf(f1);
	for (;;) stf(mainf);
}
#define N 60
static LPVOID many[N]; static int cnt[N]; static int bad;
static VOID CALLBACK fpm(LPVOID p)
{
	int i = (int) p, k; double x = i;
	for (k = 0; ; k++) { uiwork(); x = x + 1.5; cnt[i]++; if (x != i + 1.5 * (k + 1)) bad++;
		if (i + 1 < N) stf(many[i + 1]); else stf(mainf); }
}
static volatile int after; static LPVOID tmain;
static VOID CALLBACK fpret(LPVOID p) { hits = 7; }
static VOID CALLBACK fpdel(LPVOID p) { hits = 8; SetLastError(0); df((LPVOID) many[0]); after = 1; stf(tmain); }
static DWORD WINAPI t_ret(LPVOID p) { LPVOID f; tmain = ctf(0); f = cf(0, fpret, 0); stf(f); after = 1; return 5; }
static DWORD WINAPI t_del(LPVOID p) { tmain = ctf(0); many[0] = cf(0, fpdel, 0); stf(many[0]); after = 2; return 6; }
static int deepui(int n) { volatile char b[1000]; b[0] = 1; if (!(n % 20)) uiwork(); return n ? deepui(n - 1) + b[0] : 0; }
static LPVOID mover; static DWORD movtid[2]; static LPVOID back;
static VOID CALLBACK fpmov(LPVOID p) { movtid[0] = GetCurrentThreadId(); stf(back); movtid[1] = GetCurrentThreadId(); uiwork(); hits = deepui(300); stf(back); }
static DWORD WINAPI t_mov(LPVOID p) { back = ctf(0); stf(mover); return movtid[1] == GetCurrentThreadId(); }
static DWORD WINAPI t_ui(LPVOID p) { ctf((LPVOID) 9); uiwork(); return 1; }
static void thr(const char* n, LPTHREAD_START_ROUTINE s)
{
	DWORD id, c = 0, w; HANDLE h; hits = after = 0; h = CreateThread(0, 0, s, 0, 0, &id);
	w = WaitForSingleObject(h, 5000); GetExitCodeThread(h, &c);
	out("%s: wait %lx, exit code %lu, hits %d, code after ran %d", n, w, c, hits, after); CloseHandle(h);
}
static void layout(const char* n, DWORD sz)
{
	MEMORY_BASIC_INFORMATION m; char l; DWORD base, a, com = 0;
	VirtualQuery(&l, &m, sizeof(m)); base = (DWORD) m.AllocationBase;
	for (a = base; VirtualQuery((void*) a, &m, sizeof(m)) && (DWORD) m.AllocationBase == base; a += m.RegionSize)
		if (m.State == MEM_COMMIT) com += m.RegionSize;
	out("%s stack asked %lxh: allocation %lxh, committed %lxh, TIB limit at %lxh, TIB base at %lxh", n, sz, a - base, com, fsd(8) - base, fsd(4) - base);
}
static VOID CALLBACK fplay(LPVOID p) { layout("fiber", (DWORD) p); recurse(((DWORD) p >> 11) + 2); layout("  after use,", (DWORD) p); for (;;) stf(tmain); }
static DWORD WINAPI t_lay(LPVOID p) { layout("thread", (DWORD) p); return 0; }
int main(void)
{
	HMODULE k = GetModuleHandleA("KERNEL32"); int i, r, s; DWORD ebx1 = 0x1234; LPVOID p; HANDLE h; DWORD id;
	GetModuleFileNameA(NULL, logname, MAX_PATH); strcpy(strrchr(logname, '.'), ".log"); fclose(fopen(logname, "w"));
	ctf = (ctf_t) GetProcAddress(k, "ConvertThreadToFiber"); cf = (cf_t) GetProcAddress(k, "CreateFiber");
	stf = (stf_t) GetProcAddress(k, "SwitchToFiber"); df = (df_t) GetProcAddress(k, "DeleteFiber");
	out("k98fib: exports %d%d%d%d Ex %d%d", !!ctf, !!cf, !!stf, !!df, !!GetProcAddress(k, "ConvertThreadToFiberEx"), !!GetProcAddress(k, "ConvertFiberToThread"));
	sb = fsd(4); sl = fsd(8);
	SetLastError(77); f1 = cf(0, fp1, (LPVOID) 41); out("CreateFiber before convert: %d, error %lu", f1 != 0, GetLastError());
	SetLastError(77); mainf = ctf((LPVOID) 40); out("ConvertThreadToFiber: %d, error %lu", mainf != 0, GetLastError());
	if (!mainf || !f1) { out("no fibers"); return 1; }
	out("current==main %d, data %d", CUR() == mainf, (int) DATA());
	uiwork(); out("after USER/GDI: current==main %d, data %d", CUR() == mainf, (int) DATA());
	p = CUR();
	f2 = cf(0x30000, fp2, (LPVOID) 42); out("f2 %d", f2 != 0);
	setcw(0x37f); SetLastError(99);
	stf(f1);
	out("back in main: fcw %04x, last error %lu, stack bounds same %d%d, local %lx, current==main %d", fcw(), GetLastError(), fsd(4) == sb, fsd(8) == sl, ebx1, CUR() == mainf);
	order[no++] = 2; stf(f1);
	out("order %ld %ld %ld %ld %ld %ld (%d)", order[0], order[1], order[2], order[3], order[4], order[5], no);
	hits = 0; stf(f1); out("third switch: hits %d", hits);
	f1 = f1; { LPVOID q = cf(0, fp2, 0); SetLastError(55); df(q); out("DeleteFiber: error %lu", GetLastError()); }
	mainf = p; stf(f1); out("switch back through GetCurrentFiber's value: ok"); 
	SetLastError(44); stf(p); out("switch to itself: error %lu", GetLastError());
	for (i = 0; i < N; i++) many[i] = cf(0x10000, fpm, (LPVOID) i);
	for (i = 0, r = 0; i < N; i++) r += many[i] != 0;
	for (i = 0; i < 20; i++) stf(many[0]);
	for (i = 0, s = 0; i < N; i++) s += cnt[i];
	out("many: made %d, rounds %d, bad %d", r, s, bad);
	for (i = 0; i < N; i++) df(many[i]);
	uiwork();
	for (r = 0, i = 0; i < 1500; i++) { p = cf(0, fp2, 0); if (p) { r++; df(p); } }
	out("create/delete 1500: %d", r);
	df(f1); df(f2); uiwork();
	thr("procedure returns", t_ret); thr("deletes itself", t_del); thr("converted thread ends", t_ui);
	mover = cf(0, fpmov, 0); back = CUR(); stf(mover); thr("fiber moved to another thread", t_mov);
	SetLastError(66); p = ctf((LPVOID) 50); out("convert twice: %d, error %lu", p != 0, GetLastError());
	{ static const DWORD z[] = { 0, 0x800, 0x1000, 0x2001, 0x10000, 0x10001, 0x30000, 0x300000 };
	  tmain = CUR();
	  for (i = 0; i < 8; i++) { p = cf(z[i], fplay, (LPVOID) z[i]); stf(p); df(p);
		h = CreateThread(0, z[i], t_lay, (LPVOID) z[i], 0, &id); WaitForSingleObject(h, 5000); CloseHandle(h); } }
	uiwork(); out("done"); return 0;
}
