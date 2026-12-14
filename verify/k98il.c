/*
 *  k98il - ImageList_Read and the flags word of an image-list stream (GPL v2). For 8 colour formats writes a list
 *  of 8 32x32 images with the installed COMCTL32, then reads it back as is and with each flag bit 0x0100-0x8000
 *  set (and prints where the stream is left). Newer COMCTL32 versions write 0x1000; Delphi 2009+ programs keep
 *  such streams in their forms.
 *  Measured on 98 SE (COMCTL32 5.80): 0x0100, 0x0800, 0x1000 read (0x1000 without a mask moves the stream 2 bytes
 *  further), 0x0200, 0x0400, 0x4000, 0x8000 refused, 0x2000 read only for lists with a mask.
 *  Windows 95's COMCTL32 4.70 refuses 0x1000 and 0x2000; with KernelEx-95 it reads both as 98 does.
 *  After the single bits: combinations (0x3000, 0x2800, 0x2100, 0x1800) with the stream position also after a
 *  refusal (not measured on 98 yet).
 *  Build: i686-w64-mingw32-gcc -O2 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98il.exe k98il.c
 *         -lcomctl32 -lole32 -lgdi32
 */
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <stdio.h>
#include <string.h>

static BYTE* data;
static DWORD len;

static void try_read(const char* what, WORD set, int refusedpos)
{
	HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, len);
	BYTE* p = (BYTE*) GlobalLock(g);
	IStream* st = NULL;
	HIMAGELIST il;
	ULARGE_INTEGER pos;
	LARGE_INTEGER zero;
	memcpy(p, data, len);
	*(WORD*) (p + 18) |= set;                     /* the flags word of the 28-byte header */
	GlobalUnlock(g);
	if (FAILED(CreateStreamOnHGlobal(g, TRUE, &st)))
		return;
	il = ImageList_Read(st);
	zero.QuadPart = 0;
	st->lpVtbl->Seek(st, zero, STREAM_SEEK_CUR, &pos);
	printf("%-14s %s", what, il ? "read" : "refused");
	if (!il && refusedpos)
		printf(", stream at %lu of %lu", pos.LowPart, len);
	if (il)
	{
		int cx = 0, cy = 0;
		ImageList_GetIconSize(il, &cx, &cy);
		printf(", %d images %dx%d, stream at %lu of %lu", ImageList_GetImageCount(il), cx, cy, pos.LowPart, len);
		ImageList_Destroy(il);
	}
	printf("\n");
	st->lpVtbl->Release(st);
}

static int one_list(UINT create)
{
	HIMAGELIST il;
	HGLOBAL g;
	IStream* st = NULL;
	STATSTG ss;
	HDC dc = GetDC(NULL);
	HBITMAP bm = CreateCompatibleBitmap(dc, 32, 32);
	int i, b;
	il = ImageList_Create(32, 32, create, 8, 4);
	for (i = 0 ; il && i < 8 ; i++)
		ImageList_Add(il, bm, NULL);
	g = GlobalAlloc(GMEM_MOVEABLE, 0);
	CreateStreamOnHGlobal(g, FALSE, &st);
	if (!il || !ImageList_Write(il, st))
	{
		printf("create %04x: ImageList_Create/Write failed\n", create);
		return 1;
	}
	st->lpVtbl->Stat(st, &ss, STATFLAG_NONAME);
	len = ss.cbSize.LowPart;
	data = (BYTE*) GlobalLock(g);
	printf("create %04x: stream %lu bytes, version %04x, flags %04x\n", create, len, *(WORD*) (data + 2),
			*(WORD*) (data + 18));
	try_read("  as written", 0, 0);
	for (b = 8 ; b < 16 ; b++)
	{
		char what[16];
		sprintf(what, "  flag 0x%04x", 1 << b);
		try_read(what, (WORD) (1 << b), 0);
	}
	{
		static const WORD combo[] = { 0x3000, 0x2800, 0x2100, 0x1800 };
		for (b = 0 ; b < 4 ; b++)
		{
			char what[16];
			sprintf(what, "  flags 0x%04x", combo[b]);
			try_read(what, combo[b], 1);
		}
	}
	GlobalUnlock(g);
	st->lpVtbl->Release(st);
	GlobalFree(g);
	ImageList_Destroy(il);
	DeleteObject(bm);
	ReleaseDC(NULL, dc);
	return 0;
}

int main(void)
{
	static const UINT creates[] = { ILC_COLOR24 | ILC_MASK, ILC_COLOR32 | ILC_MASK, ILC_COLOR32, ILC_COLOR16 | ILC_MASK,
		ILC_COLOR8 | ILC_MASK, ILC_COLOR4 | ILC_MASK, ILC_COLORDDB | ILC_MASK, ILC_COLOR | ILC_MASK };
	int i;
	InitCommonControls();
	CoInitialize(NULL);
	for (i = 0 ; i < (int) (sizeof(creates) / sizeof(creates[0])) ; i++)
		one_list(creates[i]);
	return 0;
}
