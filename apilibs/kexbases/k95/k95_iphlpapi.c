/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  IPHLPAPI functions for Windows 95 (see k95.h). Windows 95 has no IPHLPAPI.DLL; KernelEx-95 serves its own
 *  (aux95/iphlpapi) while none is installed. A Microsoft update installs IPHLPAPI 4.00.1500 on some 95 machines (the
 *  test machine with updates has it): its tables, statistics and route/ARP functions are real, but GetAdaptersInfo,
 *  GetNetworkParams and GetInterfaceInfo are stubs that only return ERROR_NOT_SUPPORTED, so programs found no network
 *  adapter; GetBestInterface fails with 1003 for an address GetBestRoute answers, and GetRTTAndHopCount leaves the
 *  last error 0 for a host that does not answer (98 SE: 11010). For programs KernelEx runs the functions below take
 *  the place of those five (tools/k95gen.py OPTIONAL_OWN: the three stubs as 'u', the others as 'o'); they are
 *  aux95's own, which answer as Windows 98 SE's (verify/k98iph.c, verify/k98auxp.c). Everything else stays the
 *  installed DLL's. Native Windows 95 programs keep the installed DLL as it is.
 */

#include "k95.h"

#define K95_IN_KEXBASES
#define X95 static __attribute__((unused))
#include "../../../aux95/iphlpapi/iphlpapi.c"

K95API("IPHLPAPI", DWORD, GetAdaptersInfo, 8, (PIP_ADAPTER_INFO info, PULONG size))
{
	return x95_GetAdaptersInfo(info, size);
}

K95API("IPHLPAPI", DWORD, GetNetworkParams, 8, (PFIXED_INFO info, PULONG size))
{
	return x95_GetNetworkParams(info, size);
}

K95API("IPHLPAPI", DWORD, GetInterfaceInfo, 8, (PIP_INTERFACE_INFO info, PULONG size))
{
	return x95_GetInterfaceInfo(info, size);
}

K95API("IPHLPAPI", DWORD, GetBestInterface, 8, (DWORD dest, PDWORD index))
{
	return x95_GetBestInterface(dest, index);
}

K95API("IPHLPAPI", BOOL, GetRTTAndHopCount, 16, (DWORD dest, PULONG hops, ULONG maxhops, PULONG rtt))
{
	return x95_GetRTTAndHopCount(dest, hops, maxhops, rtt);
}
