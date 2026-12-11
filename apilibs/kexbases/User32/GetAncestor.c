/*
 *  KernelEx
 *  Copyright (C) 2008, Xeno86
 *  Copyright (C) 1998-2001 Avery Lee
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
#include "../k95/k95.h"

extern "C" BOOL k95_is_message_root(HWND);

//MAKE_EXPORT GetAncestor_fix=GetAncestor
HWND APIENTRY GetAncestor_fix(HWND hwnd, UINT gaFlags)
{
	// Believe it or not, HWND_MESSAGE works under Windows 98 -- and if you call GetAncestor()
	// on such a window, user32 crashes in 16-bit code. :(
	if (gaFlags == GA_ROOT && GetParent(hwnd) == NULL)
		return hwnd;
	// Windows 95: a message-only window is a child of a hidden root there (k95/k95_user32.c); 98 answers GA_ROOT
	// and GA_ROOTOWNER with the window itself
	if ((gaFlags == GA_ROOT || gaFlags == GA_ROOTOWNER) && k95_is_win95() && k95_is_message_root(GetParent(hwnd)))
		return hwnd;

	return GetAncestor(hwnd, gaFlags);
}
