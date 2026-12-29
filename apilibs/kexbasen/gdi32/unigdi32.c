/*
 *  KernelEx
 *  Copyright (C) 2008, Xeno86
 *
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 *
 *  KernelEx is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

#include <windows.h>
#include "unifwd.h"
#include "common.h"

FORWARD_TO_UNICOWS(CopyEnhMetaFileW);
FORWARD_TO_UNICOWS(CopyMetaFileW);
FORWARD_TO_UNICOWS(CreateColorSpaceW);
FORWARD_TO_UNICOWS(CreateDCW);
FORWARD_TO_UNICOWS(CreateEnhMetaFileW);
FORWARD_TO_UNICOWS(CreateFontIndirectW);
FORWARD_TO_UNICOWS(CreateFontW);
FORWARD_TO_UNICOWS(CreateICW);
FORWARD_TO_UNICOWS(CreateMetaFileW);
FORWARD_TO_UNICOWS(CreateScalableFontResourceW);
FORWARD_TO_UNICOWS(EnumICMProfilesW);
FORWARD_TO_UNICOWS(GetCharacterPlacementW);
FORWARD_TO_UNICOWS(GetEnhMetaFileDescriptionW);
FORWARD_TO_UNICOWS(GetEnhMetaFileW);
FORWARD_TO_UNICOWS(GetICMProfileW);
FORWARD_TO_UNICOWS(GetKerningPairsW);
FORWARD_TO_UNICOWS(GetLogColorSpaceW);
FORWARD_TO_UNICOWS(GetMetaFileW);
FORWARD_TO_UNICOWS(GetOutlineTextMetricsW);
FORWARD_TO_UNICOWS(GetTextExtentExPointW);
FORWARD_TO_UNICOWS(GetTextFaceW);
FORWARD_TO_UNICOWS(GetTextMetricsW);
FORWARD_TO_UNICOWS(ResetDCW);
FORWARD_TO_UNICOWS(SetICMProfileW);
FORWARD_TO_UNICOWS(StartDocW);
FORWARD_TO_UNICOWS(UpdateICMRegKeyW);

/* Unicows.dll 1.0 measures the description without looking whether there is one and crashes; 1.1 looks. A program
 * may bring its own old copy: Office 2003 does, and GDI+ records PowerPoint's preview picture without a
 * description, so PowerPoint crashed when it saved. No description: straight to the A function. */
/* MAKE_EXPORT CreateEnhMetaFileW_new=CreateEnhMetaFileW */
HDC WINAPI CreateEnhMetaFileW_new(HDC hdc, LPCWSTR file, const RECT* rect, LPCWSTR desc)
{
	typedef HDC (WINAPI *CEMF)(HDC, LPCSTR, const RECT*, LPCSTR);
	LPSTR fileA;
	CEMF fn;

	if (desc)
		return ((HDC (WINAPI*)(HDC, LPCWSTR, const RECT*, LPCWSTR)) CreateEnhMetaFileW_fwd)(hdc, file, rect, desc);
	/* asked for each time: on Windows 95 KernelEx's own A function has to see it */
	fn = (CEMF) GetProcAddress(GetModuleHandleA("GDI32.DLL"), "CreateEnhMetaFileA");
	STACK_WtoA(file, fileA);
	return fn(hdc, fileA, rect, NULL);
}
