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
 * NETAPI32.DLL of Windows 95 and 98 has only Netbios. The system refused to load Outlook 2003's OUTEX.DLL, which
 * imports NetUserChangePassword for Exchange accounts; it also installs Outlook's forms, so Outlook ended in its
 * first start ("Failed to register a VB Script DLL").
 */

#include <windows.h>

/* MAKE_EXPORT NetUserChangePassword_new=NetUserChangePassword */
DWORD WINAPI NetUserChangePassword_new(LPCWSTR domain, LPCWSTR user, LPCWSTR old_password, LPCWSTR new_password)
{
	return ERROR_NOT_SUPPORTED;
}
