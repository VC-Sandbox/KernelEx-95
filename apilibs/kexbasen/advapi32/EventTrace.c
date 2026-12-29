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
 * Event tracing (Windows 2000)
 *
 * Windows 95 and 98 have no event tracing. A program that offers events gets a handle and is never asked for any,
 * as on NT while nobody traces it; starting or controlling a session fails. The system refused to load Outlook 2003's
 * MSMAPI32.DLL, which imports these functions, and Outlook reported a wrong MAPI32.DLL.
 */

#include <windows.h>

static LONG last_handle;

static ULONG register_guids(ULONGLONG* handle)
{
	if (!handle)
		return ERROR_INVALID_PARAMETER;
	*handle = (ULONG)(InterlockedIncrement(&last_handle) & 0x7fffffff);
	return ERROR_SUCCESS;
}

/* MAKE_EXPORT RegisterTraceGuidsA_new=RegisterTraceGuidsA */
ULONG WINAPI RegisterTraceGuidsA_new(void* request, void* context, const GUID* control, ULONG count, void* reg, LPCSTR path, LPCSTR resource, ULONGLONG* handle)
{
	return register_guids(handle);
}

/* MAKE_EXPORT RegisterTraceGuidsW_new=RegisterTraceGuidsW */
ULONG WINAPI RegisterTraceGuidsW_new(void* request, void* context, const GUID* control, ULONG count, void* reg, LPCWSTR path, LPCWSTR resource, ULONGLONG* handle)
{
	return register_guids(handle);
}

/* MAKE_EXPORT UnregisterTraceGuids_new=UnregisterTraceGuids */
ULONG WINAPI UnregisterTraceGuids_new(ULONGLONG handle)
{
	return ERROR_SUCCESS;
}

/* MAKE_EXPORT GetTraceLoggerHandle_new=GetTraceLoggerHandle */
ULONGLONG WINAPI GetTraceLoggerHandle_new(void* buffer)
{
	SetLastError(ERROR_INVALID_HANDLE);
	return (ULONGLONG)-1;
}

/* MAKE_EXPORT GetTraceEnableLevel_new=GetTraceEnableLevel */
UCHAR WINAPI GetTraceEnableLevel_new(ULONGLONG session)
{
	return 0;
}

/* MAKE_EXPORT GetTraceEnableFlags_new=GetTraceEnableFlags */
ULONG WINAPI GetTraceEnableFlags_new(ULONGLONG session)
{
	return 0;
}

/* MAKE_EXPORT TraceEvent_new=TraceEvent */
ULONG WINAPI TraceEvent_new(ULONGLONG session, void* event)
{
	return ERROR_INVALID_HANDLE;
}

/* MAKE_EXPORT StartTraceA_new=StartTraceA */
ULONG WINAPI StartTraceA_new(ULONGLONG* session, LPCSTR name, void* properties)
{
	return ERROR_CALL_NOT_IMPLEMENTED;
}

/* MAKE_EXPORT StartTraceW_new=StartTraceW */
ULONG WINAPI StartTraceW_new(ULONGLONG* session, LPCWSTR name, void* properties)
{
	return ERROR_CALL_NOT_IMPLEMENTED;
}

/* MAKE_EXPORT ControlTraceA_new=ControlTraceA */
ULONG WINAPI ControlTraceA_new(ULONGLONG session, LPCSTR name, void* properties, ULONG code)
{
	return ERROR_CALL_NOT_IMPLEMENTED;
}

/* MAKE_EXPORT ControlTraceW_new=ControlTraceW */
ULONG WINAPI ControlTraceW_new(ULONGLONG session, LPCWSTR name, void* properties, ULONG code)
{
	return ERROR_CALL_NOT_IMPLEMENTED;
}

/* MAKE_EXPORT EnableTrace_new=EnableTrace */
ULONG WINAPI EnableTrace_new(ULONG enable, ULONG flags, ULONG level, const GUID* control, ULONGLONG session)
{
	return ERROR_CALL_NOT_IMPLEMENTED;
}
