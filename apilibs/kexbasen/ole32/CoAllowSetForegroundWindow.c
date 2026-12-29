/*
 *  KernelEx
 *  Copyright (C) 2026, the KernelEx-95 authors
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

/*
 * CoAllowSetForegroundWindow (Windows 2000): lets the process behind an object take the foreground. OLE32 of
 * Windows 95 and 98 does not have it, so the system refused to load Outlook 2003. The proxy cannot be asked for
 * its server here; where the system guards the foreground (98), the next process that asks may have it.
 */

#include <windows.h>

/* MAKE_EXPORT CoAllowSetForegroundWindow_new=CoAllowSetForegroundWindow */
HRESULT WINAPI CoAllowSetForegroundWindow_new(IUnknown* unk, void* reserved)
{
	typedef BOOL (WINAPI *ASFW)(DWORD);
	ASFW allow;

	if (!unk || reserved)
		return E_INVALIDARG;
	allow = (ASFW)GetProcAddress(GetModuleHandleA("USER32.DLL"), "AllowSetForegroundWindow");
	if (allow)
		allow((DWORD)-1 /* ASFW_ANY */);
	return S_OK;
}
