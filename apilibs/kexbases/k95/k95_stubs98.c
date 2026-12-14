/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Functions Windows 95 exports only as "not implemented" stubs, or lacks, while Windows 98 SE has them working
 *  (see k95.h and WIN95.md, "Windows 98 API level on Windows 95"). Only Windows 95 gets these (K95API tables);
 *  what each does on 98 was taken from 98's documentation and the parameter checks visible at its entry, and
 *  verify/k98stub.c logs every answer so a 98 log and a 95 log can be compared line by line.
 *
 *  - VirtualUnlock: 98 fails (FALSE, last error untouched) for a range ending above 7FFFFFFFh or starting below
 *    400000h, answers TRUE for size 0, and otherwise asks VMM to drop the pages from the working set and answers
 *    TRUE (98 locks nothing: its VirtualLock is a stub answering TRUE). Windows 95 has no ring-3 way to trim the
 *    working set; the pages keep their contents either way, so only the answer matters.
 *  - DefineDosDeviceA: 98 makes and removes SUBST drives with Int 21h function 71AAh (BH 0 create, 1 terminate),
 *    which Windows 95's IFSMGR has too; called like KERNEL32 does it (VWIN32's Int21Dispatch through VxDCall).
 *    The device name must be "X:"; a drive that exists is first terminated as a SUBST drive (a real drive cannot
 *    be: ERROR_ACCESS_DENIED); DDD_REMOVE_DEFINITION of a drive that does not exist answers 1; the target goes
 *    through GetFullPathName; success is -1 (TRUE), as 98 returns it. The other flags are ignored, as on 98.
 *  - SetMessageWaitingIndicator: 98 looks the handle up as a kernel object of a kind no Win32 function makes (a
 *    message indicator), so for every handle a program can pass it fails with ERROR_INVALID_PARAMETER - measured
 *    (verify/k98stub.c): NULL, INVALID_HANDLE_VALUE, a bad value, an event, a file and a mailslot, with counts 0, 1,
 *    5, -1 and 80000000h, all give FALSE and 87. That answer.
 *  - GDI32 SetMagicColors: 98's is a thunk to GDI.EXE's SETMAGICCOLORS, which Windows 95's GDI.EXE has too:
 *    the same thunk (QT_Thunk; the same argument words and the same sign extension of AX as 98's GDI32). The value
 *    is GDI.EXE's own answer, so 95's and 98's GDI.EXE give different numbers.
 *    ColorCorrectPalette: 98's GDI.EXE corrects with its ICM 2 engine, which 95 does not have; with no colour
 *    transform the palette stays as it is. 98 checks the DC and the palette handle, not the entry range (measured:
 *    first 8 count 9 and first 16 count 1 of a 16-entry palette answer TRUE), and answers TRUE.
 *  - COMDLG32 LoadAlterBitmap: a bitmap resource of COMDLG32 with one colour replaced (Windows 3.1's common
 *    dialogs). The same steps on the installed COMDLG32; Windows 95's has no bitmap resources, so every id gives
 *    NULL there (98's ids 38, 576 and 800 included - their pictures are Microsoft's and are not shipped).
 *  - SHELL32 and COMCTL32 DllInstall: S_OK, as 98's answer whatever their REGINST resource does (below).
 */

#include "k95.h"
#include "k32ord.h"
#include <string.h>

/* Int 21h from Win32 as KERNEL32 itself does it: push ecx, push eax, push 2A0010h (VWIN32_Int21Dispatch) and call
 * VxDCall (KERNEL32 ordinal 1), which takes the three dwords off the stack; the carry flag comes back as Int 21h set
 * it. cdecl (vxdcall, eax, ebx, ecx, edx) -> 0 when carry is clear. Plain assembly: no import is touched in it. */
extern "C" int k95_int21(void* vxdcall, DWORD eax, DWORD ebx, DWORD ecx, DWORD edx);
__asm__(
	".text\n"
	".globl _k95_int21\n"
	"_k95_int21:\n"
	"\tpushl %ebx\n\tpushl %esi\n\tpushl %edi\n\tpushl %ebp\n"
	"\tmovl 20(%esp), %esi\n"
	"\tmovl 24(%esp), %eax\n\tmovl 28(%esp), %ebx\n\tmovl 32(%esp), %ecx\n\tmovl 36(%esp), %edx\n"
	"\tpushl %ecx\n\tpushl %eax\n\tpushl $0x2a0010\n"
	"\tcall *%esi\n"
	"\tsbbl %eax, %eax\n"
	"\tpopl %ebp\n\tpopl %edi\n\tpopl %esi\n\tpopl %ebx\n"
	"\tret\n"
);

/* a 16-bit far (pascal) function through KERNEL32's QT_Thunk: the frame QT_Thunk expects (EBP, 40h bytes of locals
 * below it, then the arguments as 16-bit words, first argument first), the 16:16 target in EDX; DX:AX comes back.
 * cdecl (qt_thunk, target, words, count) -> DX:AX */
extern "C" DWORD k95_call16(void* qt, DWORD target, const WORD* args, int nwords);
__asm__(
	".text\n"
	".globl _k95_call16\n"
	"_k95_call16:\n"
	"\tpushl %ebx\n\tpushl %esi\n\tpushl %edi\n\tpushl %ebp\n"
	"\tmovl %esp, %ebp\n"
	"\tsubl $0x40, %esp\n"
	"\tmovl 28(%ebp), %esi\n"
	"\tmovl 32(%ebp), %ecx\n"
	"1:\n\ttestl %ecx, %ecx\n\tjz 2f\n"
	"\tmovw (%esi), %ax\n\tpushw %ax\n"
	"\taddl $2, %esi\n\tdecl %ecx\n\tjmp 1b\n"
	"2:\n\tmovl 24(%ebp), %edx\n\tmovl 20(%ebp), %eax\n"
	"\tcall *%eax\n"
	"\tmovzwl %ax, %eax\n\tshll $16, %edx\n\torl %edx, %eax\n"
	"\tmovl %ebp, %esp\n"
	"\tpopl %ebp\n\tpopl %edi\n\tpopl %esi\n\tpopl %ebx\n"
	"\tret\n"
);

/********************************* KERNEL32 *********************************/

K95API("KERNEL32", BOOL, VirtualUnlock, 8, (LPVOID lpAddress, SIZE_T dwSize))
{
	DWORD a = (DWORD) lpAddress, end = a + dwSize;
	if (end > 0x7fffffff || a < 0x400000)
		return FALSE;
	return TRUE;
}

#ifndef DDD_REMOVE_DEFINITION
#define DDD_REMOVE_DEFINITION 2
#endif

/* Int 21h 71AAh: BH = 0 create, 1 terminate; BL = drive (1 = A:); DS:EDX = path for create */
static BOOL subst(BYTE op, int drive, const char* path)
{
	return !k95_int21((void*) VxDCall1, 0x71aa, ((DWORD) op << 8) | (DWORD) drive, 0, (DWORD) path);
}

K95API("KERNEL32", BOOL, DefineDosDeviceA, 12, (DWORD dwFlags, LPCSTR lpDeviceName, LPCSTR lpTargetPath))
{
	char full[MAX_PATH + 16], oem[MAX_PATH];
	const char* target = lpTargetPath;
	int drive;
	if (!lpDeviceName || (!(dwFlags & DDD_REMOVE_DEFINITION) && !lpTargetPath))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	drive = lpDeviceName[0] & 0xdf;
	if (!lpDeviceName[0] || lpDeviceName[1] != ':' || lpDeviceName[2] || drive < 'A' || drive > 'Z')
	{
		SetLastError(ERROR_BAD_PATHNAME);
		return FALSE;
	}
	drive -= 'A';
	if (GetLogicalDrives() & (1u << drive))
	{
		/* the drive exists: only a SUBST drive can be terminated */
		if (!subst(1, drive + 1, NULL))
		{
			SetLastError(ERROR_ACCESS_DENIED);
			return FALSE;
		}
		if (dwFlags & DDD_REMOVE_DEFINITION)
			return -1;
	}
	else if (dwFlags & DDD_REMOVE_DEFINITION)
		return 1;
	/* with the file functions set to OEM, the target is converted the way KERNEL32 converts file names */
	if (!AreFileApisANSI() && lstrlenA(target) < MAX_PATH)
	{
		OemToCharA(target, oem);
		target = oem;
	}
	if (!GetFullPathNameA(target, MAX_PATH, full, NULL))
		return FALSE;
	if (!subst(0, drive + 1, full))
	{
		SetLastError(ERROR_BAD_PATHNAME);
		return FALSE;
	}
	return -1;
}

K95API("KERNEL32", BOOL, SetMessageWaitingIndicator, 8, (HANDLE hMsgIndicator, ULONG ulMsgCount))
{
	SetLastError(ERROR_INVALID_PARAMETER);
	return FALSE;
}

/********************************** GDI32 **********************************/

static void* qt_thunk(void)
{
	HMODULE k = GetModuleHandleA("KERNEL32.DLL");
	return k ? (void*) GetProcAddress(k, "QT_Thunk") : NULL;
}

/* 16:16 address of a GDI.EXE export (16-bit modules are system-wide: the same in every process) */
static DWORD gdi16(const char* name)
{
	DWORD h = LoadLibrary16((LPSTR) "GDI.EXE"), f = 0;
	if (h >= 32)
	{
		f = GetProcAddress16(h, name);
		FreeLibrary16(h);
	}
	return f;
}

K95API("GDI32", BOOL, SetMagicColors, 12, (HDC hdc, DWORD peMagic, ULONG Index))
{
	static DWORD target;          /* shared by all processes, like GDI.EXE itself */
	void* qt = qt_thunk();
	WORD args[4];
	if (!target)
		target = gdi16("SETMAGICCOLORS");
	if (!target || !qt)
	{
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return FALSE;
	}
	args[0] = LOWORD((DWORD) hdc);
	args[1] = HIWORD(peMagic);    /* a DWORD argument: high word pushed first */
	args[2] = LOWORD(peMagic);
	args[3] = LOWORD(Index);
	return (BOOL) (short) LOWORD(k95_call16(qt, target, args, 4));
}

K95API("GDI32", BOOL, ColorCorrectPalette, 16, (HDC hdc, HPALETTE hpal, DWORD deFirst, DWORD num))
{
	if (!hdc || !GetObjectType(hdc) || !hpal || GetObjectType(hpal) != OBJ_PAL)
		return FALSE;
	return TRUE;
}

/********************************* COMDLG32 *********************************/

/* COLORREF 00BBGGRR -> RGBQUAD as a DWORD 00RRGGBB */
static DWORD rgbquad(DWORD c)
{
	return ((c >> 16) & 0xff) | (c & 0xff00) | ((c & 0xff) << 16);
}

K95API("COMDLG32", HBITMAP, LoadAlterBitmap, 12, (int id, DWORD rgbReplace, DWORD rgbInstead))
{
	HMODULE cd = GetModuleHandleA("COMDLG32.DLL");
	HRSRC r;
	HGLOBAL g;
	DWORD size, from, to, *p, *end;
	const void* src;
	BITMAPINFOHEADER* bih;
	HBITMAP hbm = NULL;
	HDC dc;
	if (!cd || !(r = FindResourceA(cd, MAKEINTRESOURCEA(LOWORD(id)), (LPCSTR) RT_BITMAP)) || !(g = LoadResource(cd, r))
			|| !(size = SizeofResource(cd, r)) || !(src = LockResource(g)) || size < sizeof(BITMAPINFOHEADER))
		return NULL;
	bih = (BITMAPINFOHEADER*) LocalAlloc(LPTR, size);
	if (!bih)
		return NULL;
	memcpy(bih, src, size);
	from = rgbquad(rgbReplace);
	to = rgbquad(rgbInstead);
	/* the first colour table entry equal to rgbReplace (98 searches on until it finds one; here to the end of the
	 * resource) */
	end = (DWORD*) ((BYTE*) bih + (size & ~3));
	for (p = (DWORD*) ((BYTE*) bih + bih->biSize) ; p < end ; p++)
		if (*p == from)
		{
			*p = to;
			break;
		}
	if (bih->biBitCount <= 8 && sizeof(BITMAPINFOHEADER) + ((DWORD) 4 << bih->biBitCount) <= size)
	{
		dc = GetDC(NULL);
		if (dc)
		{
			hbm = CreateDIBitmap(dc, bih, CBM_INIT, (BYTE*) bih + sizeof(BITMAPINFOHEADER) + ((DWORD) 4 << bih->biBitCount),
					(BITMAPINFO*) bih, DIB_RGB_COLORS);
			ReleaseDC(NULL, dc);
		}
	}
	LocalFree(bih);
	return hbm;
}

/***************************** SHELL32, COMCTL32 *****************************/

/* SHELL32 4.72's and COMCTL32 5.80's DllInstall run ADVPACK's RegInstall on their own REGINST resource
 * ("RegDll"/"UnregDll") and answer S_OK whatever happens. Windows 95's SHELL32 4.00 and COMCTL32 4.70 have no
 * such resource (and KernelEx ships none of Microsoft's), so there is nothing to register: 98's answer. */
K95API("SHELL32|COMCTL32", HRESULT, DllInstall, 8, (BOOL bInstall, LPCWSTR pszCmdLine))
{
	return S_OK;
}
