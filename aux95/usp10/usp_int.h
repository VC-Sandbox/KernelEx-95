/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  USP10.DLL for Windows 95 (Uniscribe; Windows 98 SE has version 1.0175): what its files share.
 *  Every answer follows measurements of Windows 98 SE's USP10.DLL (verify/k98usp*.c), including its oddities.
 */
#ifndef __USP_INT_H
#define __USP_INT_H

#include "../aux95.h"
#include <usp10.h>

/* script numbers of Windows 98 SE's Uniscribe (ScriptGetProperties lists 53) */
#define USC_UNDEF       0
#define USC_SPACE       1       /* white space */
#define USC_PUNCT       2       /* ! " % ( ) * + - . / : = [ ] */
#define USC_LATIN       3
#define USC_DIGIT       4
#define USC_OTHER       5       /* anything else without an engine: Latin-1 letters, symbols, zero-width ... */
#define USC_DIGIT2      6       /* superscript and other digits */
#define USC_CJK         0x0c
#define USC_CONTROL     0x0d
#define USC_HEBREW      0x0e
#define USC_ARABIC      0x10
#define USC_ARABICDIGIT 0x11
#define USC_THAI        0x15
#define USC_DEVANAGARI  0x17
#define USC_SURROGATE   0x0a
#define USC_COMBINING   0x33    /* Latin with combining marks */
#define USC_COUNT       53

/* coarse direction class Windows 98 shows for one character alone */
#define UCO_L   0
#define UCO_R   1
#define UCO_AN  2
#define UCO_EN  3
#define UCO_N   4

/* bidirectional classes */
enum { UB_L, UB_R, UB_AL, UB_EN, UB_ES, UB_ET, UB_AN, UB_CS, UB_NSM, UB_BN, UB_B, UB_S, UB_WS, UB_ON,
	UB_LRE, UB_LRO, UB_RLE, UB_RLO, UB_PDF };

typedef struct
{
	WORD first;
	BYTE script;
	BYTE coarse;
	BYTE fine;
	BYTE complex;       /* bit 0: complex, bit 1: complex with SIC_ASCIIDIGIT | SIC_NEUTRAL, bit 2: a mark */
} USP_RANGE;

const USP_RANGE* usp_char(WCHAR c);
WCHAR usp_compose_pair(WCHAR base, WCHAR mark);
int usp_digit_script(int lang);
WCHAR usp_digit_zero(int script);

void* usp_alloc(DWORD size);
void usp_free(void* p);

#endif
