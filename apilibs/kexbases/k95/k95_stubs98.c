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
 *  - SetMessageWaitingIndicator: on 98 every handle a program can pass fails with ERROR_INVALID_PARAMETER - measured
 *    (verify/k98stub.c): NULL, INVALID_HANDLE_VALUE, a bad value, an event, a file and a mailslot, with counts 0, 1,
 *    5, -1 and 80000000h, all give FALSE and 87 (which check inside 98 refuses them was not traced). That answer.
 *  - GDI32 SetMagicColors: 98's is a thunk to GDI.EXE's SETMAGICCOLORS, which Windows 95's GDI.EXE has too:
 *    the same thunk (QT_Thunk; the same argument words and the same sign extension of AX as 98's GDI32). The value
 *    is GDI.EXE's own answer: 98 SE's is always 1455, 95's always 1391 (every DC, colour, index and boot measured), so
 *    a nonzero answer becomes 98's 1455; 0 stays 0.
 *    ColorCorrectPalette: 98's GDI.EXE corrects with its ICM 2 engine, which 95 does not have; with no colour
 *    transform the palette stays as it is. 98 checks the DC and the palette handle, not the entry range (measured:
 *    first 8 count 9 and first 16 count 1 of a 16-entry palette answer TRUE), and answers TRUE.
 *  - COMDLG32 LoadAlterBitmap: a bitmap resource of COMDLG32 with one colour replaced (Windows 3.1's common
 *    dialogs). The same steps on the installed COMDLG32. Windows 95's COMDLG32 has no bitmap resources (nor has
 *    any of Microsoft's updates for 95), so for 98's three ids KernelEx draws its own pictures (k95_own_bitmap,
 *    not Microsoft's artwork) of the sizes and colour layout measured on 98 SE: 38 is 80x24 (four 20x12 font type
 *    symbols, the upper row on blue, the lower row on magenta), 576 is 144x16 (nine 16x16 folder and drive
 *    pictures on blue), 800 is 16x16 (on light grey) - 4 bits per pixel with the 16 VGA colours, as 98's are, so the
 *    same colour replacement applies (98 SE gives a bitmap of the screen's depth: 80x24 32 bpp, ...). Other ids
 *    give NULL as on 98.
 *  - COMDLG32 WantArrows, dwLBSubclass, dwOKSubclass: 98's answers outside its own dialogs (below).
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
	/* 95's GDI.EXE answers 1391, 98 SE's 1455 - the same number for every DC, colour and index and on every boot
	 * measured (verify/k98gdi.c, verify/k98stub.c); 0 (NULL DC, not a DC) on both. 98's number, as 98 answers */
	return LOWORD(k95_call16(qt, target, args, 4)) ? 1455 : FALSE;
}

K95API("GDI32", BOOL, ColorCorrectPalette, 16, (HDC hdc, HPALETTE hpal, DWORD deFirst, DWORD num))
{
	if (!hdc || !GetObjectType(hdc) || !hpal || GetObjectType(hpal) != OBJ_PAL)
		return FALSE;
	return TRUE;
}

/* SetICMMode: the first SetICMMode(ICM_ON) of a process leaves last error 126 (ERROR_MOD_NOT_FOUND) on 98 SE, every
 * later one 0 - measured with verify/k98gdi.c on 98 SE (its own GDI32): [ccpal]'s first call (the screen DC) gives
 * 126 and the memory DC's after it 0 in three runs; in the three [icm2] children (screen DC first, memory DC first,
 * MSCMS.DLL loaded before it) the first call gives 126 and the three after it 0. 95's own SetICMMode gives the same
 * answers (2) with last error 0 for every one of them. So for a program on 95 the first ICM_ON call that 95 answers
 * with nonzero and last error 0 leaves 126; everything else is 95's own call. Not measured: a first call with
 * another mode, a failing first call (both left to 95). */
#ifndef ICM_ON
#define ICM_ON 2
#endif
K95API("GDI32", int, SetICMMode, 8, (HDC hdc, int mode))
{
	k95_proc* p;
	int r = SetICMMode(hdc, mode);
	if (mode == ICM_ON && r && GetLastError() == 0 && (p = k95_get_proc()) != NULL
			&& !InterlockedExchange(&p->icm_on_seen, 1))
		SetLastError(ERROR_MOD_NOT_FOUND);
	return r;
}

/********************************* COMDLG32 *********************************/

/* COLORREF 00BBGGRR -> RGBQUAD as a DWORD 00RRGGBB */
static DWORD rgbquad(DWORD c)
{
	return ((c >> 16) & 0xff) | (c & 0xff00) | ((c & 0xff) << 16);
}

/* KernelEx's own pictures for LoadAlterBitmap's ids on Windows 95 (simple shapes drawn here; the sizes, the colour
 * depth, the 16 VGA colours and the background colour of each part are those of 98 SE's bitmaps, so a program that
 * replaces the background colour or cuts the strip into cells gets the same layout). Colour indexes: */
enum { C_BLACK = 0, C_MAROON, C_GREEN, C_OLIVE, C_NAVY, C_PURPLE, C_TEAL, C_GRAY, C_SILVER, C_RED, C_LIME, C_YELLOW,
	C_BLUE, C_FUCHSIA, C_AQUA, C_WHITE };

typedef struct { BYTE* bits; int w, h, stride; } k95_canvas;

static void px(k95_canvas* c, int x, int y, int col)
{
	BYTE* b;
	if (x < 0 || y < 0 || x >= c->w || y >= c->h)
		return;
	b = c->bits + (c->h - 1 - y) * c->stride + x / 2;   /* bottom-up rows */
	*b = (x & 1) ? (BYTE) ((*b & 0xf0) | col) : (BYTE) ((*b & 0x0f) | (col << 4));
}

static void box(k95_canvas* c, int x0, int y0, int x1, int y1, int col)   /* filled, inclusive */
{
	for (int y = y0 ; y <= y1 ; y++)
		for (int x = x0 ; x <= x1 ; x++)
			px(c, x, y, col);
}

static void frame(k95_canvas* c, int x0, int y0, int x1, int y1, int col)
{
	box(c, x0, y0, x1, y0, col);
	box(c, x0, y1, x1, y1, col);
	box(c, x0, y0, x0, y1, col);
	box(c, x1, y0, x1, y1, col);
}

/* a font type symbol in a 20x12 cell at x: 0 two letters T (outline font), 1 a printer (printer font), 2 a ring,
 * 3 a small letter shape (screen font) */
static void font_symbol(k95_canvas* c, int x, int y, int kind)
{
	switch (kind)
	{
	case 0:
		box(c, x + 3, y + 1, x + 10, y + 2, C_GRAY);
		box(c, x + 6, y + 1, x + 7, y + 9, C_GRAY);
		box(c, x + 8, y + 3, x + 15, y + 4, C_BLACK);
		box(c, x + 11, y + 3, x + 12, y + 11, C_BLACK);
		break;
	case 1:
		box(c, x + 6, y + 1, x + 13, y + 4, C_WHITE);
		frame(c, x + 6, y + 1, x + 13, y + 4, C_BLACK);
		box(c, x + 3, y + 5, x + 16, y + 9, C_SILVER);
		frame(c, x + 3, y + 5, x + 16, y + 9, C_BLACK);
		box(c, x + 13, y + 7, x + 14, y + 7, C_LIME);
		box(c, x + 6, y + 10, x + 13, y + 11, C_WHITE);
		frame(c, x + 6, y + 10, x + 13, y + 11, C_BLACK);
		break;
	case 2:
		frame(c, x + 5, y + 2, x + 14, y + 10, C_TEAL);
		frame(c, x + 6, y + 3, x + 13, y + 9, C_TEAL);
		box(c, x + 5, y + 2, x + 5, y + 2, C_BLUE + (y ? 1 : 0));   /* rounded corners: the background colour */
		box(c, x + 14, y + 10, x + 14, y + 10, C_BLUE + (y ? 1 : 0));
		break;
	default:
		frame(c, x + 6, y + 4, x + 12, y + 10, C_PURPLE);
		box(c, x + 12, y + 2, x + 13, y + 11, C_PURPLE);
		box(c, x + 6, y + 2, x + 11, y + 2, C_PURPLE);
		break;
	}
}

/* a 16x16 cell at x of the folder and drive strip: 0 open folder, 1 closed folder, 2 closed folder (current),
 * 3 floppy drive, 4 hard disk, 5 network drive, 6 CD-ROM drive, 7 RAM drive, 8 removable drive */
static void drive_picture(k95_canvas* c, int x, int kind)
{
	if (kind <= 2)
	{
		box(c, x + 1, 3, x + 6, 4, C_YELLOW);
		frame(c, x + 1, 3, x + 6, 4, C_BLACK);
		box(c, x + 1, 5, x + 14, 13, kind == 2 ? C_OLIVE : C_YELLOW);
		frame(c, x + 1, 5, x + 14, 13, C_BLACK);
		if (kind == 0)
		{
			box(c, x + 3, 8, x + 15, 13, C_WHITE);
			frame(c, x + 3, 8, x + 15, 13, C_BLACK);
		}
		return;
	}
	box(c, x + 1, 6, x + 14, 12, C_SILVER);
	frame(c, x + 1, 6, x + 14, 12, C_BLACK);
	box(c, x + 2, 11, x + 13, 11, C_GRAY);
	switch (kind)
	{
	case 3:   /* floppy: slot */
		box(c, x + 4, 8, x + 11, 8, C_BLACK);
		break;
	case 4:   /* hard disk: light */
		box(c, x + 11, 9, x + 12, 9, C_LIME);
		break;
	case 5:   /* network: cable below */
		box(c, x + 7, 13, x + 8, 14, C_BLACK);
		box(c, x + 3, 15, x + 12, 15, C_BLACK);
		box(c, x + 11, 9, x + 12, 9, C_LIME);
		break;
	case 6:   /* CD-ROM: disc */
		box(c, x + 4, 2, x + 11, 5, C_WHITE);
		frame(c, x + 4, 2, x + 11, 5, C_GRAY);
		box(c, x + 7, 3, x + 8, 4, C_AQUA);
		break;
	case 7:   /* RAM drive: chips */
		box(c, x + 3, 8, x + 4, 9, C_GREEN);
		box(c, x + 6, 8, x + 7, 9, C_GREEN);
		box(c, x + 9, 8, x + 10, 9, C_GREEN);
		break;
	default:  /* removable: wide slot and eject button */
		box(c, x + 3, 8, x + 12, 8, C_BLACK);
		box(c, x + 12, 10, x + 12, 10, C_RED);
		break;
	}
}

/* a packed 4-bit DIB of KernelEx's own picture for id, or NULL (LocalFree it) */
static BITMAPINFOHEADER* k95_own_bitmap(int id, DWORD* size)
{
	static const DWORD vga[16] = { 0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080, 0x008080, 0x808080,
		0xc0c0c0, 0xff0000, 0x00ff00, 0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff };   /* 00RRGGBB */
	k95_canvas c;
	BITMAPINFOHEADER* bih;
	int i;
	switch (id)
	{
	case 38: c.w = 80; c.h = 24; break;
	case 576: c.w = 144; c.h = 16; break;
	case 800: c.w = 16; c.h = 16; break;
	default: return NULL;
	}
	c.stride = ((c.w * 4 + 31) / 32) * 4;
	*size = sizeof(BITMAPINFOHEADER) + 16 * 4 + c.stride * c.h;
	bih = (BITMAPINFOHEADER*) LocalAlloc(LPTR, *size);
	if (!bih)
		return NULL;
	bih->biSize = sizeof(BITMAPINFOHEADER);
	bih->biWidth = c.w;
	bih->biHeight = c.h;
	bih->biPlanes = 1;
	bih->biBitCount = 4;
	bih->biCompression = BI_RGB;
	bih->biSizeImage = c.stride * c.h;
	for (i = 0 ; i < 16 ; i++)
		((DWORD*) (bih + 1))[i] = vga[i];   /* RGBQUAD as a DWORD: 00RRGGBB */
	c.bits = (BYTE*) (bih + 1) + 16 * 4;
	switch (id)
	{
	case 38:
		box(&c, 0, 0, 79, 11, C_BLUE);
		box(&c, 0, 12, 79, 23, C_FUCHSIA);
		for (i = 0 ; i < 4 ; i++)
		{
			font_symbol(&c, i * 20, 0, i);
			font_symbol(&c, i * 20, 12, i);
		}
		break;
	case 576:
		box(&c, 0, 0, 143, 15, C_BLUE);
		for (i = 0 ; i < 9 ; i++)
			drive_picture(&c, i * 16, i);
		break;
	default:
		box(&c, 0, 0, 15, 15, C_SILVER);
		box(&c, 0, 15, 15, 15, C_BLACK);
		box(&c, 3, 1, 12, 14, C_WHITE);
		frame(&c, 3, 1, 12, 14, C_BLACK);
		box(&c, 5, 4, 10, 4, C_BLUE);
		box(&c, 5, 7, 10, 7, C_GRAY);
		box(&c, 5, 10, 8, 10, C_GRAY);
		break;
	}
	return bih;
}

K95API("COMDLG32", HBITMAP, LoadAlterBitmap, 12, (int id, DWORD rgbReplace, DWORD rgbInstead))
{
	DWORD err = GetLastError();   /* 98 SE leaves the last error alone, also for an unknown id (k98stub) */
	HMODULE cd = GetModuleHandleA("COMDLG32.DLL");
	HRSRC r = NULL;
	HGLOBAL g;
	DWORD size = 0, from, to, *p, *end;
	const void* src;
	BITMAPINFOHEADER* bih = NULL;
	HBITMAP hbm = NULL;
	HDC dc;
	if (cd && (r = FindResourceA(cd, MAKEINTRESOURCEA(LOWORD(id)), (LPCSTR) RT_BITMAP)) != NULL)
	{
		if (!(g = LoadResource(cd, r)) || !(size = SizeofResource(cd, r)) || !(src = LockResource(g))
				|| size < sizeof(BITMAPINFOHEADER) || !(bih = (BITMAPINFOHEADER*) LocalAlloc(LPTR, size)))
		{
			SetLastError(err);
			return NULL;
		}
		memcpy(bih, src, size);
	}
	else if (!(bih = k95_own_bitmap(id, &size)))   /* not in the installed COMDLG32: KernelEx's own picture */
	{
		SetLastError(err);
		return NULL;
	}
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
	SetLastError(err);
	return hbm;
}

/* COMDLG32's subclass procedures for the controls of its own dialogs (Windows 3.1's common dialogs exported them).
 * Inside 98's dialogs they pass messages to the procedure COMDLG32 saved when it subclassed the control; Windows 95's
 * COMDLG32 4.00 exports them only as "not implemented" stubs. A program can only call them outside 98's dialogs,
 * where 98 has no saved procedure: measured by calling 98 SE's COMDLG32 as a black box (under wine) on a plain edit
 * control - every message answers 0, except WantArrows' WM_GETDLGCODE: DLGC_WANTARROWS | DLGC_WANTCHARS (81h).
 * The same answers here, last error left alone. On Windows 98 SE itself `k98stub internal` faults in the first call
 * (WantArrows on a plain edit, WM_NULL - parity run 1): that fault is not copied, these clean answers stay. */
K95API("COMDLG32", LRESULT, WantArrows, 16, (HWND hwnd, UINT msg, WPARAM wp, LPARAM lp))
{
	return msg == WM_GETDLGCODE ? DLGC_WANTARROWS | DLGC_WANTCHARS : 0;
}

K95API("COMDLG32", LRESULT, dwLBSubclass, 16, (HWND hwnd, UINT msg, WPARAM wp, LPARAM lp))
{
	return 0;
}

K95API("COMDLG32", LRESULT, dwOKSubclass, 16, (HWND hwnd, UINT msg, WPARAM wp, LPARAM lp))
{
	return 0;
}

/***************************** SHELL32, COMCTL32 *****************************/

/* SHELL32 4.72's and COMCTL32 5.80's DllInstall run ADVPACK's RegInstall on their own REGINST resource
 * ("RegDll"/"UnregDll") and answer S_OK whatever happens. Windows 95's SHELL32 4.00 and COMCTL32 4.70 have no
 * such resource (and KernelEx ships none of Microsoft's), so there is nothing to register: 98's answer. */
K95API("SHELL32|COMCTL32", HRESULT, DllInstall, 8, (BOOL bInstall, LPCWSTR pszCmdLine))
{
	return S_OK;
}
