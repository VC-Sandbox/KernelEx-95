/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  HID.DLL for Windows 95 (Windows 98 has it with its USB HID class driver; Windows 95 has no HID devices).
 *  HidD_*: each sends the HID class IOCTL the DDK documents for it (hidclass.h) to the handle it is given, as the
 *  DDK describes these routines; Windows 95 has no HID class driver, so no handle answers them and each fails with
 *  the error DeviceIoControl reports for that handle - the error Windows 98 SE reports for a handle that is not a
 *  HID collection (reasoned; verify/k98auxp.c compares). HidP_*: the report parser works only on preparsed data
 *  that HidD_GetPreparsedData returned, which never succeeds here, so every call with preparsed data answers
 *  HIDP_STATUS_INVALID_PREPARSED_DATA (the length functions 0), as Windows 98 SE's does for data that is not
 *  preparsed data. HidP_UsageListDifference needs none and is implemented in full (DDK description).
 *  HidP_TranslateUsagesToI8042ScanCodes stays HIDP_STATUS_NOT_IMPLEMENTED (generated stub).
 */
#include "../aux95.h"
#include <hidclass.h>

#define HIDP_STATUS_SUCCESS                0x00110000
#define HIDP_STATUS_INVALID_PREPARSED_DATA 0xC0110001
typedef LONG NTSTATUS_K95;

X95 void WINAPI x95_HidD_GetHidGuid(GUID* g)
{
	static const GUID hid = { 0x4d1e55b2, 0xf16f, 0x11cf, { 0x88, 0xcb, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };
	if (g)
		*g = hid;
}

static BOOL ioctl(HANDLE h, DWORD code, void* in, DWORD inlen, void* out, DWORD outlen)
{
	DWORD got;
	return DeviceIoControl(h, code, in, inlen, out, outlen, &got, NULL);
}

typedef struct { ULONG Size; USHORT VendorID, ProductID, VersionNumber; } k95_HIDD_ATTRIBUTES;

X95 BOOLEAN WINAPI x95_HidD_GetAttributes(HANDLE h, k95_HIDD_ATTRIBUTES* a)
{
	HID_COLLECTION_INFORMATION ci;
	if (!ioctl(h, IOCTL_HID_GET_COLLECTION_INFORMATION, NULL, 0, &ci, sizeof(ci)))
		return FALSE;
	a->Size = sizeof(*a);
	a->VendorID = ci.VendorID;
	a->ProductID = ci.ProductID;
	a->VersionNumber = ci.VersionNumber;
	return TRUE;
}

/* the preparsed data comes from the collection descriptor; with no HID collection on Windows 95 it never does */
X95 BOOLEAN WINAPI x95_HidD_GetPreparsedData(HANDLE h, void** pp)
{
	HID_COLLECTION_INFORMATION ci;
	void* p;
	if (!ioctl(h, IOCTL_HID_GET_COLLECTION_INFORMATION, NULL, 0, &ci, sizeof(ci)))
		return FALSE;
	p = LocalAlloc(LPTR, ci.DescriptorSize ? ci.DescriptorSize : 1);
	if (!p)
		return FALSE;
	if (!ioctl(h, IOCTL_HID_GET_COLLECTION_DESCRIPTOR, NULL, 0, p, ci.DescriptorSize))
	{
		LocalFree(p);
		return FALSE;
	}
	*pp = p;
	return TRUE;
}

/* nothing this DLL hands out can be freed: preparsed data never exists here. Windows 98 SE answers a block that is
   not preparsed data with FALSE and leaves the last error alone (measured, verify/k98auxp.c) */
X95 BOOLEAN WINAPI x95_HidD_FreePreparsedData(void* p)
{
	return FALSE;
}

X95 BOOLEAN WINAPI x95_HidD_FlushQueue(HANDLE h)
{
	return (BOOLEAN) ioctl(h, IOCTL_HID_FLUSH_QUEUE, NULL, 0, NULL, 0);
}

/* HIDD_CONFIGURATION (hidsdi.h): the cookie is for the DLL. Windows 98 SE writes the caller's structure even when
   the handle is no HID collection, and refuses a structure GetConfiguration did not fill without touching the
   last error (measured with verify/k98auxp.c: GetConfiguration "out written" with err 87/6, SetConfiguration of a
   0x55-filled structure FALSE, last error unchanged). The cookie's value on 98 is not measured yet (the probe
   prints whether it points into HID.DLL); here it is the address of a variable of this DLL. */
typedef struct { void* cookie; ULONG size, RingBufferSize; } k95_HIDD_CONFIGURATION;
static const BYTE config_cookie = 1;

X95 BOOLEAN WINAPI x95_HidD_GetConfiguration(HANDLE h, k95_HIDD_CONFIGURATION* c, ULONG len)
{
	if (c && len >= sizeof(*c))
		c->cookie = (void*) &config_cookie;
	return (BOOLEAN) ioctl(h, IOCTL_HID_GET_DRIVER_CONFIG, NULL, 0, c, len);
}

X95 BOOLEAN WINAPI x95_HidD_SetConfiguration(HANDLE h, k95_HIDD_CONFIGURATION* c, ULONG len)
{
	if (!c || len < sizeof(*c) || c->cookie != (void*) &config_cookie)
		return FALSE;
	return (BOOLEAN) ioctl(h, IOCTL_HID_SET_DRIVER_CONFIG, c, len, NULL, 0);
}

X95 BOOLEAN WINAPI x95_HidD_GetFeature(HANDLE h, void* b, ULONG len)
{
	return (BOOLEAN) ioctl(h, IOCTL_HID_GET_FEATURE, NULL, 0, b, len);
}

X95 BOOLEAN WINAPI x95_HidD_SetFeature(HANDLE h, void* b, ULONG len)
{
	return (BOOLEAN) ioctl(h, IOCTL_HID_SET_FEATURE, b, len, NULL, 0);
}

X95 BOOLEAN WINAPI x95_HidD_GetNumInputBuffers(HANDLE h, PULONG n)
{
	return (BOOLEAN) ioctl(h, IOCTL_GET_NUM_DEVICE_INPUT_BUFFERS, NULL, 0, n, sizeof(*n));
}

X95 BOOLEAN WINAPI x95_HidD_SetNumInputBuffers(HANDLE h, ULONG n)
{
	return (BOOLEAN) ioctl(h, IOCTL_SET_NUM_DEVICE_INPUT_BUFFERS, &n, sizeof(n), NULL, 0);
}

X95 BOOLEAN WINAPI x95_HidD_GetPhysicalDescriptor(HANDLE h, void* b, ULONG len)
{
	return (BOOLEAN) ioctl(h, IOCTL_GET_PHYSICAL_DESCRIPTOR, NULL, 0, b, len);
}

X95 BOOLEAN WINAPI x95_HidD_GetManufacturerString(HANDLE h, void* b, ULONG len)
{
	return (BOOLEAN) ioctl(h, IOCTL_HID_GET_MANUFACTURER_STRING, NULL, 0, b, len);
}

X95 BOOLEAN WINAPI x95_HidD_GetProductString(HANDLE h, void* b, ULONG len)
{
	return (BOOLEAN) ioctl(h, IOCTL_HID_GET_PRODUCT_STRING, NULL, 0, b, len);
}

X95 BOOLEAN WINAPI x95_HidD_GetSerialNumberString(HANDLE h, void* b, ULONG len)
{
	return (BOOLEAN) ioctl(h, IOCTL_HID_GET_SERIALNUMBER_STRING, NULL, 0, b, len);
}

X95 BOOLEAN WINAPI x95_HidD_GetIndexedString(HANDLE h, ULONG index, void* b, ULONG len)
{
	return (BOOLEAN) ioctl(h, IOCTL_HID_GET_INDEXED_STRING, &index, sizeof(index), b, len);
}

/******************************** HidP_* ********************************/

/* no preparsed data exists on Windows 95 (see above) */
#define NO_PPD return (NTSTATUS_K95) HIDP_STATUS_INVALID_PREPARSED_DATA

X95 NTSTATUS_K95 WINAPI x95_HidP_GetCaps(void* ppd, void* caps) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetButtonCaps(int rt, void* caps, PUSHORT len, void* ppd) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetSpecificButtonCaps(int rt, USHORT page, USHORT lc, USHORT usage, void* caps,
		PUSHORT len, void* ppd) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetValueCaps(int rt, void* caps, PUSHORT len, void* ppd) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetSpecificValueCaps(int rt, USHORT page, USHORT lc, USHORT usage, void* caps,
		PUSHORT len, void* ppd) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetLinkCollectionNodes(void* nodes, PULONG len, void* ppd) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetExtendedAttributes(int rt, USHORT idx, void* ppd, void* attr, PULONG len) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetData(int rt, void* list, PULONG len, void* ppd, PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_SetData(int rt, void* list, PULONG len, void* ppd, PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetUsages(int rt, USHORT page, USHORT lc, PUSHORT list, PULONG len, void* ppd,
		PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_SetUsages(int rt, USHORT page, USHORT lc, PUSHORT list, PULONG len, void* ppd,
		PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_UnsetUsages(int rt, USHORT page, USHORT lc, PUSHORT list, PULONG len, void* ppd,
		PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetUsagesEx(int rt, USHORT lc, void* list, PULONG len, void* ppd, PCHAR rep,
		ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetUsageValue(int rt, USHORT page, USHORT lc, USHORT usage, PULONG v, void* ppd,
		PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_SetUsageValue(int rt, USHORT page, USHORT lc, USHORT usage, ULONG v, void* ppd,
		PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetScaledUsageValue(int rt, USHORT page, USHORT lc, USHORT usage, PLONG v,
		void* ppd, PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_SetScaledUsageValue(int rt, USHORT page, USHORT lc, USHORT usage, LONG v,
		void* ppd, PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_GetUsageValueArray(int rt, USHORT page, USHORT lc, USHORT usage, PCHAR v,
		USHORT vlen, void* ppd, PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_SetUsageValueArray(int rt, USHORT page, USHORT lc, USHORT usage, PCHAR v,
		USHORT vlen, void* ppd, PCHAR rep, ULONG rlen) { NO_PPD; }
X95 NTSTATUS_K95 WINAPI x95_HidP_InitializeReportForID(int rt, UCHAR id, void* ppd, PCHAR rep, ULONG rlen) { NO_PPD; }
X95 ULONG WINAPI x95_HidP_MaxUsageListLength(int rt, USHORT page, void* ppd) { return 0; }
X95 ULONG WINAPI x95_HidP_MaxDataListLength(int rt, void* ppd) { return 0; }

/* the usages of the previous list missing from the current one go to the break list, the current ones missing
   from the previous list to the make list; a list ends at a zero usage or after len entries, the rest of both
   output lists is zeroed */
static BOOL has_usage(const USHORT* l, ULONG len, USHORT u)
{
	ULONG i;
	for (i = 0 ; i < len && l[i] ; i++)
		if (l[i] == u)
			return TRUE;
	return FALSE;
}

X95 NTSTATUS_K95 WINAPI x95_HidP_UsageListDifference(PUSHORT prev, PUSHORT cur, PUSHORT brk, PUSHORT make, ULONG len)
{
	ULONG i, nb = 0, nm = 0;
	for (i = 0 ; i < len && prev[i] ; i++)
		if (!has_usage(cur, len, prev[i]))
			brk[nb++] = prev[i];
	for (i = 0 ; i < len && cur[i] ; i++)
		if (!has_usage(prev, len, cur[i]))
			make[nm++] = cur[i];
	while (nb < len)
		brk[nb++] = 0;
	while (nm < len)
		make[nm++] = 0;
	return (NTSTATUS_K95) HIDP_STATUS_SUCCESS;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(h);
	return TRUE;
}
