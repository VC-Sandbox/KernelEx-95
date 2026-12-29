/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  SSE95.VXD - SSE for programs on Windows 95.
 *
 *  Windows 95 predates SSE: it never sets CR4.OSFXSR, so every SSE instruction faults (invalid opcode), and its
 *  VMM saves a thread's floating-point state with FNSAVE, which does not include the XMM registers. Windows 98 SE
 *  sets CR4.OSFXSR (and not OSXMMEXCPT: an unmasked SSE exception is an invalid opcode there - measured,
 *  verify/ksse.c). This VxD does the same on Windows 95 and gives every thread its own XMM0-7 and MXCSR:
 *
 *   - Sys_Critical_Init: only on Windows 95 (VMM 4.00), only on a CPU with CPUID, FXSR and SSE, and only while
 *     CR4.OSFXSR is still clear; otherwise the VxD stays inactive. From then on every new thread gets a save area.
 *     Device_Init sets CR4.OSFXSR and installs a thread-switch callback (Call_When_Thread_Switched, VMM 4.0).
 *   - On every thread switch the callback stores the old thread's XMM0-7 and MXCSR in that thread's save area and
 *     loads the new thread's. Plain MOVUPS/STMXCSR/LDMXCSR: the x87 registers, which the VMM switches lazily with
 *     CR0.TS and FNSAVE/FRSTOR, are not touched, and CR0.TS is put back as it was - the VMM's own floating-point
 *     handling is unchanged.
 *   - Save areas: one per thread, allocated at Create_Thread and freed at Destroy_Thread (a VM's initial thread,
 *     which gets neither: at VM_Init and Destroy_VM), found through a table keyed by thread handle (no VMM
 *     internals). A new thread starts with zero XMM registers and MXCSR 1F80h, as
 *     on Windows 98 SE. A thread without an area (one that existed before the VxD started) gets that same clean
 *     state and keeps nothing.
 *   - If something cleared CR4.OSFXSR (a BIOS on resume), the callback sets it again.
 *   - APM suspend/resume (Power_Event, the system control message VPOWERD sends every VxD, Windows 95 DDK): at the
 *     suspend request the running thread's XMM0-7/MXCSR go to its save area; at the resume notification
 *     (PWR_SUSPENDRESUME / PWR_CRITICALRESUME) CR4.OSFXSR is set again if the BIOS cleared it, and if no thread
 *     switch happened since the suspend request, that thread's registers are loaded back - so an SSE instruction
 *     right after the resume neither faults nor sees lost registers. The thread-switch repair stays as a fallback.
 *     (reasoned: no APM machine has been measured yet; the counters below show what happened)
 *
 *  Whose threads (version 3): CR4.OSFXSR is one bit for the whole machine, so it is switched with the threads. It is set
 *  only while a thread runs that asked for SSE (DeviceIoControl 4 - KernelEx does it for every thread of the programs it
 *  runs, k95/k95_sse.c). Programs KernelEx does not run, DOS boxes and the system get what plain Windows 95 gives: an SSE
 *  instruction is an invalid opcode. A switch between two such threads costs two table lookups and touches nothing.
 *  With the value AllPrograms = dword:1 in the VxD's registry key every thread has SSE (as before version 3).
 *
 *  DeviceIoControl 1 (\\.\SSE95): {version, active, switches, threads with an area, switches to threads without,
 *  CR4 fixes, table full}; 2: the first 16 threads switched to without an area {count, (handle, switches)...};
 *  3 (version 2): {Power_Event messages, suspend saves, resume CR4 repairs, resume register reloads}; 5: {all programs,
 *  threads that asked, switches that changed CR4} - for the tests. 4: SSE for the calling thread.
 *  Only documented VMM services. Built with Open Watcom like VKrnlEx.vxd (vmm.h: MIT, JHRobotics' vmdisp9x).
 */
#include "winhack.h"
#include "vmm.h"

#define SSE95_VERSION 3

#define VMM__Get_VMM_Version 0
#define VMM___HeapAllocate 79
#define VMM___HeapFree 81
#define VMM__Call_When_Thread_Switched 260
#define VMM__Get_Cur_Thread_Handle 264

void SSE95_control(void);

/* must be the first data of the image (VxD loader / wlink) */
DDB VXD_DDB = {
	0,                              /* next */
	DDK_VERSION,
	0,                              /* Undefined_Device_ID: no services exported */
	1, 0,                           /* version */
	0,                              /* flags */
	"SSE95   ",
	Undefined_Init_Order,
	(DWORD)SSE95_control,
	0, 0,                           /* V86 / PM API */
	0, 0, 0,                        /* V86/PM API CS:IP, reference data */
	0, 0,                           /* service table, count */
	0,                              /* Win32 service table */
	'Prev',
	sizeof(DDB),
	'Rsv1', 'Rsv2', 'Rsv3',
};

/* a thread's SSE state: XMM0-7, MXCSR (16-byte multiple) */
typedef struct
{
	BYTE xmm[128];
	DWORD mxcsr;
	DWORD on;                       /* this thread has SSE */
	DWORD pad[2];
} sse_area;

/* thread handle -> save area; linear probing, deletion by moving entries back */
#define TABLE_BITS 12                   /* 4096 threads: more than Windows 95 can run at once */
#define TABLE_SIZE (1 << TABLE_BITS)
typedef struct { DWORD thread; sse_area* area; } slot;
static slot table[TABLE_SIZE];

static DWORD ready;                     /* Sys_Critical_Init found Windows 95 and an SSE CPU: threads are tracked */
static DWORD active;                    /* Device_Init enabled SSE */
static DWORD all;                       /* every thread has SSE, not only those that asked */
static DWORD stat_asked, stat_cr4sw;
static DWORD stat_switches, stat_areas, stat_noarea, stat_cr4fix, stat_full;
/* APM: Power_Event messages, saves at a suspend request, CR4 repairs and register reloads at a resume */
static DWORD stat_power, stat_psave, stat_pcr4, stat_preload;
static DWORD susp_thread, susp_switches, susp_saved;    /* the thread saved at the suspend request */
/* diagnostics: the first threads switched to without an area (IOCTL 2) */
#define NOAREA_MAX 16
static DWORD noarea_thread[NOAREA_MAX], noarea_count[NOAREA_MAX], noarea_n;

static void __cdecl note_noarea(DWORD t)
{
	DWORD i;
	for (i = 0 ; i < noarea_n ; i++)
		if (noarea_thread[i] == t)
		{
			noarea_count[i]++;
			return;
		}
	if (noarea_n < NOAREA_MAX)
	{
		noarea_thread[noarea_n] = t;
		noarea_count[noarea_n++] = 1;
	}
}

static DWORD hash(DWORD t)
{
	return ((t >> 4) * 2654435761UL) >> (32 - TABLE_BITS);
}

/* (called with interrupts disabled from the switch callback, or by the control messages under cli) */
static sse_area* __cdecl find_area(DWORD t)
{
	DWORD i = hash(t), n;
	if (!t)
		return 0;
	for (n = 0 ; n < TABLE_SIZE ; n++, i = (i + 1) & (TABLE_SIZE - 1))
	{
		if (table[i].thread == t)
			return table[i].area;
		if (!table[i].thread)
			return 0;
	}
	return 0;
}

static int insert(DWORD t, sse_area* a)
{
	DWORD i = hash(t), n;
	for (n = 0 ; n < TABLE_SIZE ; n++, i = (i + 1) & (TABLE_SIZE - 1))
		if (!table[i].thread || table[i].thread == t)
		{
			table[i].thread = t;
			table[i].area = a;
			return 1;
		}
	return 0;
}

static sse_area* remove_thread(DWORD t)
{
	DWORD i = hash(t), j, n;
	sse_area* a;
	for (n = 0 ; n < TABLE_SIZE ; n++, i = (i + 1) & (TABLE_SIZE - 1))
	{
		if (!table[i].thread)
			return 0;
		if (table[i].thread == t)
			break;
	}
	if (n == TABLE_SIZE)
		return 0;
	a = table[i].area;
	table[i].thread = 0;
	table[i].area = 0;
	/* move back the entries after it that would no longer be found */
	for (j = (i + 1) & (TABLE_SIZE - 1) ; table[j].thread ; j = (j + 1) & (TABLE_SIZE - 1))
	{
		DWORD h = hash(table[j].thread);
		/* entry j stays if its home h lies cyclically in (i, j] */
		if (i <= j ? (h > i && h <= j) : (h > i || h <= j))
			continue;
		table[i] = table[j];
		table[j].thread = 0;
		table[j].area = 0;
		i = j;
	}
	return a;
}

static DWORD irq_off(void)
{
	DWORD f;
	_asm {
		pushfd
		pop eax
		mov f, eax
		cli
	}
	return f;
}

static void irq_restore(DWORD f)
{
	_asm {
		mov eax, f
		push eax
		popfd
	}
}

static sse_area* __cdecl heap_alloc(DWORD size)
{
	sse_area* p;
	_asm {
		push 0
		push size
		VMMCall(_HeapAllocate)
		add esp, 8
		mov p, eax
	}
	return p;
}

static void __cdecl heap_free(void* p)
{
	_asm {
		push 0
		push p
		VMMCall(_HeapFree)
		add esp, 8
	}
}

static void init_area(sse_area* a)
{
	DWORD i;
	for (i = 0 ; i < 128 ; i++)
		a->xmm[i] = 0;
	a->mxcsr = 0x1F80;
	a->on = 0;
}

/* Create_Thread (EDI = the new thread) */
static void __cdecl on_create(DWORD t)
{
	sse_area* a = heap_alloc(sizeof(sse_area));
	DWORD f;
	if (!a)
		return;
	init_area(a);
	f = irq_off();
	if (insert(t, a))
		stat_areas++;
	else
	{
		stat_full++;
		irq_restore(f);
		heap_free(a);
		return;
	}
	irq_restore(f);
}

/* Destroy_Thread (EDI = the thread) */
static void __cdecl on_destroy(DWORD t)
{
	DWORD f = irq_off();
	sse_area* a = remove_thread(t);
	if (a)
		stat_areas--;
	irq_restore(f);
	if (a)
		heap_free(a);
}

/* the thread switch: EAX = the old thread, EDI = the new thread (VMM 4.0 Call_When_Thread_Switched) */
static void __declspec(naked) on_switch(void)
{
	_asm {
		pushad
		pushfd
		cli
		inc stat_switches
		cmp all, 0
		je by_thread
		/* CR4.OSFXSR still set? */
		mov ecx, cr4
		test ecx, 200h
		jnz cr4_ok
		or ecx, 200h
		mov cr4, ecx
		inc stat_cr4fix
	cr4_ok:
		mov ebx, edi                    /* the new thread */
		push eax
		call find_area
		add esp, 4
		mov esi, eax                    /* old thread's area or 0 */
		push ebx
		call find_area
		add esp, 4
		mov edi, eax                    /* new thread's area or 0 */
	both:
		mov edx, cr0
		clts
#ifdef SSE95_NEGATIVE_CONTROL
		jmp loaded                      /* test build: SSE on, registers NOT switched - verify/ksse.c must fail */
#endif
		test esi, esi
		jz no_save
		movups [esi], xmm0
		movups [esi+16], xmm1
		movups [esi+32], xmm2
		movups [esi+48], xmm3
		movups [esi+64], xmm4
		movups [esi+80], xmm5
		movups [esi+96], xmm6
		movups [esi+112], xmm7
		stmxcsr [esi+128]
	no_save:
		test edi, edi
		jz fresh
		movups xmm0, [edi]
		movups xmm1, [edi+16]
		movups xmm2, [edi+32]
		movups xmm3, [edi+48]
		movups xmm4, [edi+64]
		movups xmm5, [edi+80]
		movups xmm6, [edi+96]
		movups xmm7, [edi+112]
		ldmxcsr [edi+128]
		jmp loaded
	fresh:
		/* a thread without an area: clean registers, nothing of the old thread */
		inc stat_noarea
		push edx                        /* CR0 as it was: note_noarea is C code and may change EDX */
		push ebx
		call note_noarea
		add esp, 4
		pop edx
		xorps xmm0, xmm0
		xorps xmm1, xmm1
		xorps xmm2, xmm2
		xorps xmm3, xmm3
		xorps xmm4, xmm4
		xorps xmm5, xmm5
		xorps xmm6, xmm6
		xorps xmm7, xmm7
		push 1F80h
		ldmxcsr [esp]
		add esp, 4
	loaded:
		test edx, 8                     /* CR0.TS as it was */
		jz ts_clear
		mov cr0, edx
	ts_clear:
		popfd
		popad
		ret

	by_thread:
		mov ebx, edi                    /* the new thread */
		push eax
		call find_area
		add esp, 4
		mov esi, eax                    /* old thread's area, 0 if it has no SSE */
		test esi, esi
		jz old_known
		cmp dword ptr [esi+132], 0
		jne old_known
		xor esi, esi
	old_known:
		push ebx
		call find_area
		add esp, 4
		mov edi, eax                    /* the same for the new thread */
		test edi, edi
		jz new_known
		cmp dword ptr [edi+132], 0
		jne new_known
		xor edi, edi
	new_known:
		mov ecx, cr4
		mov eax, esi
		or eax, edi
		jnz some_sse
		/* neither: the bit stays clear */
		test ecx, 200h
		jz ts_clear
		and ecx, not 200h
		mov cr4, ecx
		jmp ts_clear
	some_sse:
		test ecx, 200h
		jnz enabled
		or ecx, 200h                    /* the registers can only be moved while it is set */
		mov cr4, ecx
		inc stat_cr4sw
	enabled:
		test edi, edi
		jnz both
		/* from a thread with SSE to one without: save and switch SSE off */
		mov edx, cr0
		clts
		movups [esi], xmm0
		movups [esi+16], xmm1
		movups [esi+32], xmm2
		movups [esi+48], xmm3
		movups [esi+64], xmm4
		movups [esi+80], xmm5
		movups [esi+96], xmm6
		movups [esi+112], xmm7
		stmxcsr [esi+128]
		and ecx, not 200h
		mov cr4, ecx
		inc stat_cr4sw
		jmp loaded
	}
}

/* DeviceIoControl 4: SSE for the calling thread, from now on, with clean registers. EAX = 1 if it has it now. */
static DWORD __declspec(naked) thread_on(void)
{
	_asm {
		push ebx
		push esi
		push edi
		pushfd
		cli
		xor ebx, ebx
		cmp active, 0
		je done
		VMMCall(Get_Cur_Thread_Handle)  /* EDI = the running thread */
		push edi
		call find_area
		add esp, 4
		test eax, eax
		jz done
		mov ebx, 1
		cmp dword ptr [eax+132], 0
		jne done                        /* asked before: keep its registers */
		mov dword ptr [eax+132], 1
		inc stat_asked
		cmp all, 0
		jne done                        /* its registers are already its own */
		mov ecx, cr4
		or ecx, 200h
		mov cr4, ecx
		mov edx, cr0
		clts
		xorps xmm0, xmm0
		xorps xmm1, xmm1
		xorps xmm2, xmm2
		xorps xmm3, xmm3
		xorps xmm4, xmm4
		xorps xmm5, xmm5
		xorps xmm6, xmm6
		xorps xmm7, xmm7
		push 1F80h
		ldmxcsr [esp]
		add esp, 4
		test edx, 8
		jz done
		mov cr0, edx
	done:
		popfd
		mov eax, ebx
		pop edi
		pop esi
		pop ebx
		ret
	}
}

/* Power_Event (ESI = the event: 1 PWR_SUSPENDREQUEST, 2 PWR_SUSPENDRESUME, 3 PWR_CRITICALRESUME; EDI = the
 * return value, left alone). Only called once the VxD is active. */
#define PWR_SUSPENDREQUEST 1
#define PWR_SUSPENDRESUME 2
#define PWR_CRITICALRESUME 3
static void __declspec(naked) on_power(void)
{
	_asm {
		pushad
		pushfd
		cli
		inc stat_power
		mov ebx, esi                    /* the event */
		VMMCall(Get_Cur_Thread_Handle)  /* EDI = the running thread */
		push edi
		call find_area
		add esp, 4
		mov esi, eax                    /* its area or 0 */
		cmp ebx, PWR_SUSPENDREQUEST
		jne not_suspend
		test esi, esi
		jz done
		/* save the running thread's SSE state; CR4.OSFXSR is still set here */
		mov ecx, cr4
		test ecx, 200h
		jz done
		mov edx, cr0
		clts
		movups [esi], xmm0
		movups [esi+16], xmm1
		movups [esi+32], xmm2
		movups [esi+48], xmm3
		movups [esi+64], xmm4
		movups [esi+80], xmm5
		movups [esi+96], xmm6
		movups [esi+112], xmm7
		stmxcsr [esi+128]
		test edx, 8
		jz s_ts_clear
		mov cr0, edx
	s_ts_clear:
		mov susp_thread, edi
		mov eax, stat_switches
		mov susp_switches, eax
		mov susp_saved, 1
		inc stat_psave
		jmp done
	not_suspend:
		cmp ebx, PWR_SUSPENDRESUME
		je resume
		cmp ebx, PWR_CRITICALRESUME
		jne done
	resume:
		cmp all, 0
		jne wanted
		test esi, esi
		jz cr4_set
		cmp dword ptr [esi+132], 0
		je cr4_set                      /* this thread has no SSE: the bit stays clear */
	wanted:
		mov ecx, cr4
		test ecx, 200h
		jnz cr4_set
		or ecx, 200h
		mov cr4, ecx
		inc stat_pcr4
		/* the same thread still running, no switch since its registers were saved: load them back */
		cmp susp_saved, 0
		je cr4_set
		cmp susp_thread, edi
		jne cr4_set
		mov eax, stat_switches
		cmp susp_switches, eax
		jne cr4_set
		test esi, esi
		jz cr4_set
		mov edx, cr0
		clts
		movups xmm0, [esi]
		movups xmm1, [esi+16]
		movups xmm2, [esi+32]
		movups xmm3, [esi+48]
		movups xmm4, [esi+64]
		movups xmm5, [esi+80]
		movups xmm6, [esi+96]
		movups xmm7, [esi+112]
		ldmxcsr [esi+128]
		test edx, 8
		jz r_ts_clear
		mov cr0, edx
	r_ts_clear:
		inc stat_preload
	cr4_set:
		mov susp_saved, 0
	done:
		popfd
		popad
		ret
	}
}

static DWORD cpu_ok(void)
{
	DWORD ok = 0;
	_asm {
		/* CPUID exists when the EFLAGS ID bit can be changed */
		pushfd
		pop eax
		mov ecx, eax
		xor eax, 200000h
		push eax
		popfd
		pushfd
		pop eax
		push ecx
		popfd
		xor eax, ecx
		test eax, 200000h
		jz done
		xor eax, eax
		cpuid
		cmp eax, 1
		jb done
		mov eax, 1
		cpuid
		and edx, 03000000h              /* FXSR (24) and SSE (25) */
		cmp edx, 03000000h
		jne done
		mov ok, 1
	done:
	}
	return ok;
}

static DWORD vmm_version(void)
{
	DWORD v;
	_asm {
		VMMCall(Get_VMM_Version)
		movzx eax, ax
		mov v, eax
	}
	return v;
}

static DWORD cur_thread(void)
{
	DWORD t;
	_asm {
		VMMCall(Get_Cur_Thread_Handle)
		mov t, edi
	}
	return t;
}

/* a VM's initial thread gets no Create_Thread: VM_Init (in that thread) gives it an area, Destroy_VM frees it */
#define VMS_MAX 64
static DWORD vm_handle[VMS_MAX], vm_thread[VMS_MAX];

static void __cdecl on_vm_init(DWORD vm)
{
	DWORD t = cur_thread(), i, f;
	if (!find_area(t))
		on_create(t);
	f = irq_off();
	for (i = 0 ; i < VMS_MAX ; i++)
		if (!vm_handle[i])
		{
			vm_handle[i] = vm;
			vm_thread[i] = t;
			break;
		}
	irq_restore(f);
}

static void __cdecl on_vm_destroy(DWORD vm)
{
	DWORD i, t = 0, f = irq_off();
	for (i = 0 ; i < VMS_MAX ; i++)
		if (vm_handle[i] == vm)
		{
			t = vm_thread[i];
			vm_handle[i] = vm_thread[i] = 0;
			break;
		}
	irq_restore(f);
	if (t)
		on_destroy(t);
}

/* Sys_Critical_Init: decide early, so every thread created from now on gets an area */
static void __cdecl critical_init(void)
{
	DWORD cr4v;
	if (vmm_version() != 0x0400 || !cpu_ok())
		return;
	_asm {
		mov eax, cr4
		mov cr4v, eax
	}
	if (cr4v & 0x200)
		return;                         /* the system already handles SSE */
	ready = 1;
	/* the thread running now gets an area too */
	on_create(cur_thread());
}

static char reg_key[] = "System\\CurrentControlSet\\Services\\VxD\\SSE95";
static char reg_all[] = "AllPrograms";

/* the setup's check box: SSE for every program */
static void __cdecl read_option(void)
{
	static DWORD hk, type, value, size;
	DWORD r;
	size = 4;
	_asm {
		push offset hk
		push offset reg_key
		push 80000002h                  /* HKEY_LOCAL_MACHINE */
		VMMCall(_RegOpenKey)
		add esp, 12
		mov r, eax
	}
	if (r)
		return;
	_asm {
		push offset size
		push offset value
		push offset type
		push 0
		push offset reg_all
		push hk
		VMMCall(_RegQueryValueEx)
		add esp, 24
		mov r, eax
		push hk
		VMMCall(_RegCloseKey)
		add esp, 4
	}
	if (!r && type == 4 && size == 4 && value)
		all = 1;
}

static void __cdecl device_init(void)
{
	if (!ready)
		return;
	if (!find_area(cur_thread()))
		on_create(cur_thread());
	read_option();
	_asm {
		mov eax, cr4
		or eax, 200h
		mov cr4, eax
		/* clean SSE state to start from */
		mov edx, cr0
		clts
		xorps xmm0, xmm0
		xorps xmm1, xmm1
		xorps xmm2, xmm2
		xorps xmm3, xmm3
		xorps xmm4, xmm4
		xorps xmm5, xmm5
		xorps xmm6, xmm6
		xorps xmm7, xmm7
		push 1F80h
		ldmxcsr [esp]
		add esp, 4
		mov cr0, edx
		cmp all, 0
		jne keep_on
		mov eax, cr4                    /* off again until a thread asks */
		and eax, not 200h
		mov cr4, eax
	keep_on:
		mov esi, offset on_switch
		VMMCall(Call_When_Thread_Switched)
	}
	active = 1;
}

DWORD __stdcall SSE95_ioctl(DWORD vm, struct DIOCParams* p)
{
	DWORD* out = (DWORD*) p->lpOutBuffer;
	switch (p->dwIoControlCode)
	{
	case DIOC_OPEN:
		return 0;
	case 1:
		if (!out || p->cbOutBuffer < 28)
			return 87;
		out[0] = SSE95_VERSION;
		out[1] = active;
		out[2] = stat_switches;
		out[3] = stat_areas;
		out[4] = stat_noarea;
		out[5] = stat_cr4fix;
		out[6] = stat_full;
		if (p->lpcbBytesReturned)
			*(DWORD*) p->lpcbBytesReturned = 28;
		return 0;
	case 3:
		if (!out || p->cbOutBuffer < 16)
			return 87;
		out[0] = stat_power;
		out[1] = stat_psave;
		out[2] = stat_pcr4;
		out[3] = stat_preload;
		if (p->lpcbBytesReturned)
			*(DWORD*) p->lpcbBytesReturned = 16;
		return 0;
	case 4:
		if (!out || p->cbOutBuffer < 4)
			return 87;
		out[0] = thread_on();
		if (p->lpcbBytesReturned)
			*(DWORD*) p->lpcbBytesReturned = 4;
		return 0;
	case 5:
		if (!out || p->cbOutBuffer < 12)
			return 87;
		out[0] = all;
		out[1] = stat_asked;
		out[2] = stat_cr4sw;
		if (p->lpcbBytesReturned)
			*(DWORD*) p->lpcbBytesReturned = 12;
		return 0;
	case 2:
	{
		/* {count, then per thread: handle, switches to it} */
		DWORD i;
		if (!out || p->cbOutBuffer < 4 + NOAREA_MAX * 8)
			return 87;
		out[0] = noarea_n;
		for (i = 0 ; i < noarea_n ; i++)
		{
			out[1 + i * 2] = noarea_thread[i];
			out[2 + i * 2] = noarea_count[i];
		}
		if (p->lpcbBytesReturned)
			*(DWORD*) p->lpcbBytesReturned = 4 + noarea_n * 8;
		return 0;
	}
	}
	return 50;                          /* ERROR_NOT_SUPPORTED */
}

void __declspec(naked) SSE95_control(void)
{
	_asm {
		cmp eax, Sys_Critical_Init
		jnz not_critical
		pushad
		call critical_init
		popad
		clc
		ret
	not_critical:
		cmp eax, Device_Init
		jnz not_init
		pushad
		call device_init
		popad
		clc
		ret
	not_init:
		cmp eax, Create_Thread
		jnz not_create
		cmp ready, 0
		je done
		pushad
		push edi
		call on_create
		add esp, 4
		popad
		clc
		ret
	not_create:
		cmp eax, Destroy_Thread
		jnz not_destroy
		cmp ready, 0
		je done
		pushad
		push edi
		call on_destroy
		add esp, 4
		popad
		clc
		ret
	not_destroy:
		cmp eax, VM_Init
		jnz not_vminit
		cmp ready, 0
		je done
		pushad
		push ebx
		call on_vm_init
		add esp, 4
		popad
		clc
		ret
	not_vminit:
		cmp eax, Destroy_VM
		jnz not_vmdestroy
		cmp ready, 0
		je done
		pushad
		push ebx
		call on_vm_destroy
		add esp, 4
		popad
		clc
		ret
	not_vmdestroy:
		cmp eax, Power_Event
		jnz not_power
		cmp active, 0
		je done
		call on_power
		clc
		ret
	not_power:
		cmp eax, W32_DEVICEIOCONTROL
		jnz done
		push esi
		push ebx
		call SSE95_ioctl
		clc
		ret
	done:
		clc
		ret
	}
}
