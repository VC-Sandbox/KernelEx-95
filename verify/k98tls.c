/*
 *  k98tls - static TLS in a DLL loaded at run time (GPL v2). Windows 98 SE loads such a DLL (Firefox 8's xul.dll has
 *  a TLS directory) and Windows 95 refused it; this records what 98 does: the index, the slot of the loading thread,
 *  of a thread that existed before the load and of one created after it, the data (template + zero fill), callback
 *  and DllMain order, unload, and a second load. (Measured on 98 SE: the TLS directory is ignored - index variable
 *  untouched, no callbacks, DllMain for every reason.)
 *    k98tls [dll]     (default K98TLSD.DLL beside the EXE; log k98tls.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98tls.exe k98tls.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef struct { char who; DWORD reason, tid, idx; void* slot; DWORD first; } ev_t;
typedef DWORD (*fn_idx)(void);
typedef void* (*fn_slot)(void);
typedef int (*fn_ev)(ev_t**);
typedef DWORD (*fn_tmpl)(void);

static FILE* g;
static HANDLE go_b, done_b;
static fn_slot p_slot;
static fn_idx p_idx;
static DWORD tid_main, tid_b, tid_c;

static void dump_slot(const char* who, void* s)
{
	unsigned char* b = (unsigned char*) s;
	int i;
	fprintf(g, "%s slot %s", who, s ? "set" : "NULL");
	if (s && !IsBadReadPtr(s, 28)) {
		fprintf(g, " data");
		for (i = 0; i < 28; i++) fprintf(g, " %02x", b[i]);
		fprintf(g, " heap %d", HeapValidate(GetProcessHeap(), 0, s) ? 1 : 0);
		fprintf(g, " size %ld", HeapValidate(GetProcessHeap(), 0, s) ? (long) HeapSize(GetProcessHeap(), 0, s) : -1L);
	}
	else if (s) fprintf(g, " (%p)", s);
	fprintf(g, "\n");
}

static DWORD WINAPI thread_b(void* p)
{
	WaitForSingleObject(go_b, INFINITE);
	dump_slot("B (before load)", p_slot());
	SetEvent(done_b);
	WaitForSingleObject(go_b, INFINITE);
	return 0;
}

static DWORD WINAPI thread_c(void* p)
{
	dump_slot("C (after load)", p_slot());
	return 0;
}

static const char* who(DWORD t)
{
	return t == tid_main ? "main" : t == tid_b ? "B" : t == tid_c ? "C" : "other";
}

static void dump_events(HMODULE h, int from)
{
	ev_t* e; int n, i;
	fn_ev p_ev = (fn_ev) GetProcAddress(h, "tls_events");
	n = p_ev(&e);
	for (i = from; i < n && i < 64; i++)
		fprintf(g, "  ev %c reason %lu thread %s idx-same %d slot %s first %08lx\n", e[i].who, e[i].reason,
			who(e[i].tid), e[i].idx == p_idx(), e[i].slot == 0 ? "NULL" : e[i].slot == (void*) -1 ? "noindex" :
			e[i].slot == (void*) -2 ? "noarray" : "set", e[i].first);
}

int main(int argc, char** argv)
{
	char path[MAX_PATH], log[MAX_PATH], *s;
	HMODULE h; HANDLE hb, hc; DWORD idx, before, after, t;
	void* arr;
	GetModuleFileNameA(0, log, MAX_PATH);
	s = strrchr(log, '\\'); strcpy(s + 1, "k98tls.log");
	strcpy(path, log); s = strrchr(path, '\\'); strcpy(s + 1, argc > 1 ? argv[1] : "K98TLSD.DLL");
	g = fopen(log, "w");
	setvbuf(g, 0, _IONBF, 0);
	fprintf(g, "k98tls version %08lx\n", GetVersion());
	tid_main = GetCurrentThreadId();
	go_b = CreateEventA(0, FALSE, FALSE, 0); done_b = CreateEventA(0, FALSE, FALSE, 0);
	hb = CreateThread(0, 0, thread_b, 0, 0, &tid_b);
	Sleep(100);
	__asm__ __volatile__("movl %%fs:0x2c, %0" : "=r" (arr));
	fprintf(g, "fs:2c %s\n", arr ? "set" : "NULL");
	before = TlsAlloc(); TlsFree(before);
	h = LoadLibraryA(path);
	fprintf(g, "load %s err %lu\n", h ? "ok" : "FAILED", h ? 0 : GetLastError());
	if (!h) { fclose(g); return 1; }
	p_idx = (fn_idx) GetProcAddress(h, "tls_index"); p_slot = (fn_slot) GetProcAddress(h, "tls_slot");
	idx = p_idx();
	fprintf(g, "index %s (free TlsAlloc index before load %s)\n", idx == before ? "= next free" : idx < 64 ? "other" :
		"not set", idx == before ? "same" : "differs");
	after = TlsAlloc();
	fprintf(g, "TlsAlloc after load %s; TlsGetValue(index) %s slot\n", after == idx ? "SAME index" : "differs",
		TlsGetValue(idx) == p_slot() ? "=" : "!=");
	TlsFree(after);
	dump_slot("main (loader)", p_slot());
	if (p_slot() && !IsBadReadPtr(p_slot(), 16))
		fprintf(g, "data is template copy: %d\n", memcmp(p_slot(), (void*) ((fn_tmpl) GetProcAddress(h, "tls_template"))(), 16) == 0);
	SetEvent(go_b); WaitForSingleObject(done_b, INFINITE);
	hc = CreateThread(0, 0, thread_c, 0, 0, &tid_c);
	WaitForSingleObject(hc, INFINITE); CloseHandle(hc);
	fprintf(g, "events:\n");
	dump_events(h, 0);
	FreeLibrary(h);
	t = TlsAlloc();
	fprintf(g, "after FreeLibrary: TlsAlloc %s\n", t == idx ? "returns the freed index" : "returns another index");
	TlsFree(t);
	h = LoadLibraryA(path);
	if (h) {
		p_idx = (fn_idx) GetProcAddress(h, "tls_index"); p_slot = (fn_slot) GetProcAddress(h, "tls_slot");
		fprintf(g, "reload ok, index %s\n", p_idx() == idx ? "same" : "differs");
		dump_slot("main (reload)", p_slot());
		fprintf(g, "reload events:\n");
		dump_events(h, 0);
		FreeLibrary(h);
	}
	else fprintf(g, "reload FAILED err %lu\n", GetLastError());
	SetEvent(go_b); WaitForSingleObject(hb, 5000); CloseHandle(hb);
	fprintf(g, "end\n");
	fclose(g);
	return 0;
}
