/*
 *  k95_fiber.c - KernelEx 95 (GPL v2): fibers for Windows 95 (ConvertThreadToFiber, CreateFiber, SwitchToFiber,
 *  DeleteFiber), measured against Windows 98 SE with verify/k98fib.c.
 *
 *  Programs read the current fiber from TIB+10h (GetCurrentFiber, inline). Windows 95's KERNEL32 keeps something else
 *  there: the head of the thread's list of free LDT selectors for 16-bit thunks. Each entry is a free LDT slot whose
 *  first dword is the next entry; everything that reads the list (take, give back, trim, thread end) ends it at any
 *  value with bit 0 set, and passes that end value on unchanged. So a fiber here is a block at an ODD address: with
 *  that address in TIB+10h the list is simply empty for Windows 95, and GetCurrentFiber gives the fiber. No code of
 *  Windows 95 is changed, and threads that use no fibers are not touched.
 *
 *  After a call into USER/GDI the head is a free slot again and the list ends at the fiber (slot -> ... -> fiber), so
 *  GetCurrentFiber then gives the slot's address. Every function here takes such a value too (fiber_of follows the
 *  list to its end); each fiber keeps its own list while it is switched away, so the value stays good. What cannot be
 *  98's: GetFiberData (inline, *TIB+10h) after such a call reads the slot, not the parameter; and two values of
 *  GetCurrentFiber taken before and after a USER/GDI call differ.
 *
 *  Slots in switched-away fibers' lists go back to the thread's list when the fiber is deleted and at process end.
 */
#include "k95.h"
#include "kexcoresdk.h"

#define FIBER_MAGIC 0x4246394B   /* "K9FB" */

#pragma pack(push, 1)
typedef struct fiber95
{
	LPVOID param;            /* +0: GetFiberData */
	DWORD esp;               /* +4: saved stack pointer (fiber_switch) */
	DWORD magic;
	DWORD list;              /* TIB+10h while switched away */
	DWORD parked;            /* the thread's list from before ConvertThreadToFiber, 0 = none */
	LPVOID stack;            /* CreateFiber's allocation, NULL for a converted thread */
	LPFIBER_START_ROUTINE start;
	struct fiber95* next;
	struct fiber95* prev;
	void* block;
} fiber95;
#pragma pack(pop)

typedef struct { volatile LONG lock; fiber95* first; } fibers95;   /* one per process */

static LONG fibers_index = -1;
static LONG fibers_lock;

static DWORD tib10(void) { DWORD v; __asm__ volatile ("movl %%fs:0x10, %0" : "=r"(v)); return v; }
static void set_tib10(DWORD v) { __asm__ volatile ("movl %0, %%fs:0x10" : : "r"(v)); }

static fibers95* get_fibers(BOOL create)
{
	fibers95* fs;
	if (fibers_index < 0)
	{
		int i;
		if (!create || (i = kexPsAllocIndex()) < 0)
			return NULL;
		__sync_val_compare_and_swap(&fibers_index, -1, i);
	}
	fs = (fibers95*) kexPsGetValue(fibers_index);
	if (fs || !create)
		return fs;
	while (InterlockedExchange(&fibers_lock, 1))
		Sleep(1);
	fs = (fibers95*) kexPsGetValue(fibers_index);
	if (!fs && (fs = (fibers95*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*fs))) != NULL)
		kexPsSetValue(fibers_index, fs);
	InterlockedExchange(&fibers_lock, 0);
	return fs;
}

/* the end value of a selector list (odd), 0 if it is no list */
static DWORD list_end(DWORD v)
{
	int n;
	for (n = 0 ; v && !(v & 1) && n < 8192 ; n++)
		v = *(DWORD*) v;
	return (v & 1) ? v : 0;
}

/* put the slots of list a in front of list b (a's end value is dropped) */
static DWORD list_join(DWORD a, DWORD b)
{
	DWORD v = a;
	if (!a || (a & 1))
		return b;
	while (!(*(DWORD*) v & 1))
		v = *(DWORD*) v;
	*(DWORD*) v = b;
	return a;
}

/* a fiber from what CreateFiber/ConvertThreadToFiber returned or GetCurrentFiber read; 1 ends 95's own lists */
static fiber95* fiber_of(LPVOID p)
{
	fiber95* f = (fiber95*) list_end((DWORD) p);
	return f && f != (fiber95*) 1 && f->magic == FIBER_MAGIC ? f : NULL;
}

static fiber95* fiber_new(LPVOID param)
{
	fibers95* fs = get_fibers(TRUE);
	char* b = fs ? (char*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(fiber95) + 1) : NULL;
	fiber95* f;
	if (!b)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	f = (fiber95*) (b + 1);        /* heap blocks are dword-aligned: odd */
	f->block = b;
	f->param = param;
	f->magic = FIBER_MAGIC;
	f->list = (DWORD) f;
	while (InterlockedExchange(&fs->lock, 1))
		Sleep(1);
	f->next = fs->first;
	if (f->next)
		f->next->prev = f;
	fs->first = f;
	InterlockedExchange(&fs->lock, 0);
	return f;
}

static void fiber_free(fiber95* f)
{
	fibers95* fs = get_fibers(FALSE);
	while (InterlockedExchange(&fs->lock, 1))
		Sleep(1);
	if (f->prev)
		f->prev->next = f->next;
	else
		fs->first = f->next;
	if (f->next)
		f->next->prev = f->prev;
	InterlockedExchange(&fs->lock, 0);
	f->magic = 0;
	if (f->stack)
		VirtualFree(f->stack, 0, MEM_RELEASE);
	HeapFree(GetProcessHeap(), 0, f->block);
}

/* fiber_switch(from, to): registers, SEH head and stack bounds go on the old stack, the rest is in the blocks */
extern "C" void __cdecl k95_fiber_switch(DWORD* save_esp, DWORD new_esp);
__asm__ (
	".text\n"
	".globl _k95_fiber_switch\n"
	"_k95_fiber_switch:\n"
	"	movl 4(%esp), %eax\n"
	"	movl 8(%esp), %edx\n"
	"	pushl %ebp\n"
	"	pushl %ebx\n"
	"	pushl %esi\n"
	"	pushl %edi\n"
	"	pushl %fs:0\n"
	"	pushl %fs:4\n"
	"	pushl %fs:8\n"
	"	movl %esp, (%eax)\n"
	"	movl %edx, %esp\n"
	"	popl %fs:8\n"
	"	popl %fs:4\n"
	"	popl %fs:0\n"
	"	popl %edi\n"
	"	popl %esi\n"
	"	popl %ebx\n"
	"	popl %ebp\n"
	"	ret\n");

static void __cdecl fiber_entry(fiber95* f)
{
	f->start(f->param);
	ExitThread((DWORD) -1);        /* as Windows 98 */
}

K95API("KERNEL32", LPVOID, ConvertThreadToFiber, 4, (LPVOID lpParameter))
{
	fiber95* f = fiber_new(lpParameter);
	if (!f)
		return NULL;
	f->parked = tib10();
	set_tib10((DWORD) f);
	return f;
}

/* Windows 95 grows a stack (commits the page a fault hits) only when it lies above the stack the running thread was
 * made with; below it the fault goes to the program (measured: verify/k98fib.c "deep stack", it does not matter which
 * thread made the stack). 95 puts thread stacks at the lowest free address, so fiber stacks go at the first free place
 * from 512 MB up, under the usual DLL addresses; anywhere if there is none. */
static BYTE* stack_reserve(DWORD size)
{
	MEMORY_BASIC_INFORMATION m;
	DWORD a = 0x20000000;
	while (a < 0x50000000 && VirtualQuery((void*) a, &m, sizeof(m)) == sizeof(m) && m.RegionSize)
	{
		DWORD end = (DWORD) m.BaseAddress + m.RegionSize;
		if (m.State == MEM_FREE && end - a >= size)
		{
			BYTE* st = (BYTE*) VirtualAlloc((void*) a, size, MEM_RESERVE, PAGE_NOACCESS);
			if (st)
				return st;
		}
		a = m.State == MEM_FREE && end - a >= size ? a + 0x10000 : (end + 0xFFFF) & ~0xFFFF;
	}
	return (BYTE*) VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS);
}

/* Windows 98's fiber (and thread) stack: reserve = the larger of the EXE's stack reserve and the size asked for, in
 * 64 KB steps, with 64 KB never committed at both ends; the size asked for (at least a page) committed at the top and
 * a no-access page under it, where the stack grows. */
K95API("KERNEL32", LPVOID, CreateFiber, 12, (DWORD dwStackSize, LPFIBER_START_ROUTINE lpStartAddress, LPVOID lpParameter))
{
	BYTE* exe = (BYTE*) GetModuleHandleA(NULL);
	DWORD reserve = ((IMAGE_NT_HEADERS*) (exe + ((IMAGE_DOS_HEADER*) exe)->e_lfanew))->OptionalHeader.SizeOfStackReserve;
	DWORD commit = (dwStackSize + 0xFFF) & ~0xFFF, limit, top;
	DWORD* sp;
	BYTE* st;
	fiber95* f;
	if (!commit)
		commit = 0x1000;
	if (dwStackSize >= 0x70000000)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	if (reserve < commit)
		reserve = commit;
	reserve = (reserve + 0xFFFF) & ~0xFFFF;
	st = stack_reserve(reserve + 0x20000);
	if (!st)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	top = (DWORD) st + 0x10000 + reserve;
	limit = top - commit;
	if (!VirtualAlloc((void*) limit, commit, MEM_COMMIT, PAGE_READWRITE)
		|| (commit < reserve && !VirtualAlloc((void*) (limit -= 0x1000), 0x1000, MEM_COMMIT, PAGE_NOACCESS))
		|| !(f = fiber_new(lpParameter)))
	{
		VirtualFree(st, 0, MEM_RELEASE);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return NULL;
	}
	f->stack = st;
	f->start = lpStartAddress;
	sp = (DWORD*) top;
	*--sp = (DWORD) f;                       /* fiber_entry's argument */
	*--sp = 0;                               /* its return address: never used */
	*--sp = (DWORD) fiber_entry;
	*--sp = 0; *--sp = 0; *--sp = 0; *--sp = 0;   /* ebp ebx esi edi */
	*--sp = 0xFFFFFFFF;                      /* fs:0 */
	*--sp = top;                             /* fs:4 */
	*--sp = limit;                           /* fs:8 */
	f->esp = (DWORD) sp;
	return f;
}

K95API("KERNEL32", void, SwitchToFiber, 4, (LPVOID lpFiber))
{
	fiber95* to = fiber_of(lpFiber);
	fiber95* from = fiber_of((LPVOID) tib10());
	DWORD save;
	if (!to || to == from)
		return;
	if (from)
	{
		/* the slots from before ConvertThreadToFiber join the fiber's list: they stay reachable */
		from->list = list_join(from->parked, tib10());
		from->parked = 0;
	}
	set_tib10(to->list);
	to->list = (DWORD) to;     /* the thread owns those slots again: never give them back twice */
	k95_fiber_switch(from ? &from->esp : &save, to->esp);
}

K95API("KERNEL32", void, DeleteFiber, 4, (LPVOID lpFiber))
{
	fiber95* f = fiber_of(lpFiber);
	DWORD err = GetLastError();
	if (!f)
		return;
	if (f == fiber_of((LPVOID) tib10()))
		ExitThread(1);                   /* the running fiber: the thread ends, as on Windows 98 */
	set_tib10(list_join(f->parked, list_join(f->list, tib10())));
	fiber_free(f);
	SetLastError(err);
}

/* kexbases' process detach: slots in lists of fibers that are not running go back with this thread's list */
extern "C" void k95_fiber_detach(void)
{
	fibers95* fs = get_fibers(FALSE);
	fiber95 *f, *cur;
	if (!fs)
		return;
	cur = fiber_of((LPVOID) tib10());
	for (f = fs->first ; f ; f = f->next)
	{
		if (f != cur)
			set_tib10(list_join(f->list, tib10()));
		set_tib10(list_join(f->parked, tib10()));
		f->list = (DWORD) f;
		f->parked = 0;
	}
}

extern "C" LPVOID (WINAPI* k95_create_fiber)(DWORD, LPFIBER_START_ROUTINE, LPVOID);   /* common/k95imp.c */

/* kexbases' own CreateFiber import (CreateFiberEx) */
extern "C" void k95_fiber_attach(void)
{
	k95_create_fiber = k95_CreateFiber;
}
