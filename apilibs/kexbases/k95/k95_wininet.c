/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  WININET connection functions for Windows 95 (see k95.h). Windows 95's WININET comes from Internet Explorer 3
 *  and lacks InternetGetConnectedState(Ex) and InternetCheckConnection, which Windows 98 SE's (IE 5) has. Inno
 *  Setup 4 and 5 import them, so every Inno setup failed to start on 95 ("Unable to execute file in the temporary
 *  directory", error 31). When the WININET in the process has a function itself (Internet Explorer 4 or 5 installed
 *  on 95), that one is called. Otherwise, as measured on Windows 98 SE (verify/k98inet.c):
 *  - InternetGetConnectedState: TRUE when connected; the flags are INTERNET_CONNECTION_LAN when the machine has an
 *    IP address other than loopback, INTERNET_CONNECTION_MODEM when Dial-Up Networking has a connection, and
 *    INTERNET_RAS_INSTALLED when Dial-Up Networking is there (98 SE on a network: 0x12). A NULL pointer is
 *    accepted; a nonzero reserved argument fails with ERROR_INVALID_PARAMETER.
 *  - InternetCheckConnection without FLAG_ICC_FORCE_CONNECTION: FALSE, the last error untouched, whatever the URL.
 *    With it, Windows 98 SE + KernelEx 4.5.2 faults inside KERNEL32; here it connects to the URL's host and port
 *    and answers TRUE, or FALSE with ERROR_INTERNET_CANNOT_CONNECT.
 *  WSOCK32 and RASAPI32 are loaded only while asking (kexbases' statics are shared by all processes).
 */

#include "k95.h"
#include <winsock.h>
#include <string.h>

#define K95_INTERNET_CONNECTION_MODEM 0x01
#define K95_INTERNET_CONNECTION_LAN 0x02
#define K95_INTERNET_RAS_INSTALLED 0x10
#define K95_FLAG_ICC_FORCE_CONNECTION 0x01
#define K95_ERROR_INTERNET_CANNOT_CONNECT 12029

/* the function the process's own WININET exports, NULL when it has none (IE 3's) */
static FARPROC native(const char* name)
{
	HMODULE h = GetModuleHandleA("WININET.DLL");
	IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*) h;
	IMAGE_NT_HEADERS* nt;
	IMAGE_DATA_DIRECTORY* dir;
	IMAGE_EXPORT_DIRECTORY* ex;
	DWORD i, *names, *funcs;
	WORD* ords;
	if (!h || dos->e_magic != IMAGE_DOS_SIGNATURE)
		return NULL;
	nt = (IMAGE_NT_HEADERS*) ((BYTE*) h + dos->e_lfanew);
	dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
	if (!dir->VirtualAddress)
		return NULL;
	ex = (IMAGE_EXPORT_DIRECTORY*) ((BYTE*) h + dir->VirtualAddress);
	names = (DWORD*) ((BYTE*) h + ex->AddressOfNames);
	ords = (WORD*) ((BYTE*) h + ex->AddressOfNameOrdinals);
	funcs = (DWORD*) ((BYTE*) h + ex->AddressOfFunctions);
	for (i = 0; i < ex->NumberOfNames; i++)
		if (!strcmp((const char*) h + names[i], name))
		{
			DWORD rva = funcs[ords[i]];
			if (rva >= dir->VirtualAddress && rva < dir->VirtualAddress + dir->Size)
				return NULL;                    /* a forwarder: leave it */
			return (FARPROC) ((BYTE*) h + rva);
		}
	return NULL;
}

typedef int (PASCAL* WSASTARTUP)(WORD, LPWSADATA);
typedef int (PASCAL* WSACLEANUP)(void);
typedef int (PASCAL* GETHOSTNAME)(char*, int);
typedef struct hostent* (PASCAL* GETHOSTBYNAME)(const char*);
typedef unsigned long (PASCAL* INETADDR)(const char*);
typedef SOCKET (PASCAL* SOCKETF)(int, int, int);
typedef int (PASCAL* CONNECTF)(SOCKET, const struct sockaddr*, int);
typedef int (PASCAL* CLOSESOCKET)(SOCKET);
typedef u_short (PASCAL* HTONS)(u_short);
typedef DWORD (WINAPI* RASENUM)(void*, LPDWORD, LPDWORD);

static DWORD connected_flags(void)
{
	DWORD f = 0;
	HMODULE ws = LoadLibraryA("WSOCK32.DLL"), ras;
	if (ws)
	{
		WSASTARTUP start = (WSASTARTUP) GetProcAddress(ws, "WSAStartup");
		WSACLEANUP clean = (WSACLEANUP) GetProcAddress(ws, "WSACleanup");
		GETHOSTNAME ghn = (GETHOSTNAME) GetProcAddress(ws, "gethostname");
		GETHOSTBYNAME ghbn = (GETHOSTBYNAME) GetProcAddress(ws, "gethostbyname");
		WSADATA wd;
		if (start && clean && ghn && ghbn && !start(0x101, &wd))
		{
			char name[256];
			struct hostent* he;
			int i;
			if (!ghn(name, sizeof(name)) && (he = ghbn(name)) && he->h_addrtype == AF_INET)
				for (i = 0; he->h_addr_list[i]; i++)
					if ((BYTE) he->h_addr_list[i][0] != 127 && *(DWORD*) he->h_addr_list[i])
						f |= K95_INTERNET_CONNECTION_LAN;
			clean();
		}
		FreeLibrary(ws);
	}
	if ((ras = LoadLibraryA("RASAPI32.DLL")) != NULL)
	{
		RASENUM e = (RASENUM) GetProcAddress(ras, "RasEnumConnectionsA");
		DWORD buf[103] = { 412 }, cb = sizeof(buf), n = 0;      /* one RASCONNA (Windows 95 size 412) */
		f |= K95_INTERNET_RAS_INSTALLED;
		if (e)
		{
			e(buf, &cb, &n);
			if (n)
				f |= K95_INTERNET_CONNECTION_MODEM;
		}
		FreeLibrary(ras);
	}
	return f;
}

K95API("WININET", BOOL, InternetGetConnectedState, 8, (LPDWORD lpdwFlags, DWORD dwReserved))
{
	typedef BOOL (WINAPI* F)(LPDWORD, DWORD);
	F f = (F) native("InternetGetConnectedState");
	DWORD fl;
	if (f)
		return f(lpdwFlags, dwReserved);
	if (dwReserved)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	fl = connected_flags();
	if (lpdwFlags)
		*lpdwFlags = fl;
	return (fl & (K95_INTERNET_CONNECTION_LAN | K95_INTERNET_CONNECTION_MODEM)) != 0;
}

static BOOL connected_ex(LPDWORD lpdwFlags, void* name, DWORD len, DWORD dwReserved, BOOL wide)
{
	BOOL r = k95_InternetGetConnectedState(lpdwFlags, dwReserved);
	/* no connection name: a LAN, or a Dial-Up connection whose name this simple form does not look up */
	if (name && len)
	{
		if (wide)
			*(WCHAR*) name = 0;
		else
			*(char*) name = 0;
	}
	return r;
}

K95API("WININET", BOOL, InternetGetConnectedStateExA, 16, (LPDWORD lpdwFlags, LPSTR lpszConnectionName,
		DWORD dwNameLen, DWORD dwReserved))
{
	typedef BOOL (WINAPI* F)(LPDWORD, LPSTR, DWORD, DWORD);
	F f = (F) native("InternetGetConnectedStateExA");
	if (f)
		return f(lpdwFlags, lpszConnectionName, dwNameLen, dwReserved);
	return connected_ex(lpdwFlags, lpszConnectionName, dwNameLen, dwReserved, FALSE);
}

K95API("WININET", BOOL, InternetGetConnectedStateEx, 16, (LPDWORD lpdwFlags, LPSTR lpszConnectionName,
		DWORD dwNameLen, DWORD dwReserved))
{
	typedef BOOL (WINAPI* F)(LPDWORD, LPSTR, DWORD, DWORD);
	F f = (F) native("InternetGetConnectedStateEx");
	if (f)
		return f(lpdwFlags, lpszConnectionName, dwNameLen, dwReserved);
	return connected_ex(lpdwFlags, lpszConnectionName, dwNameLen, dwReserved, FALSE);
}

K95API("WININET", BOOL, InternetGetConnectedStateExW, 16, (LPDWORD lpdwFlags, LPWSTR lpszConnectionName,
		DWORD dwNameLen, DWORD dwReserved))
{
	typedef BOOL (WINAPI* F)(LPDWORD, LPWSTR, DWORD, DWORD);
	F f = (F) native("InternetGetConnectedStateExW");
	if (f)
		return f(lpdwFlags, lpszConnectionName, dwNameLen, dwReserved);
	return connected_ex(lpdwFlags, lpszConnectionName, dwNameLen, dwReserved, TRUE);
}

/* a TCP connection to the URL's host and port (default by scheme) */
static BOOL try_connect(const char* url)
{
	char host[256];
	const char* p = url, *q;
	int port = 80, n, ok = 0;
	HMODULE ws;
	if (!url || !*url)
		return FALSE;
	if ((q = strstr(p, "://")) != NULL)
	{
		if (!strncmp(p, "ftp", 3) && q - p == 3)
			port = 21;
		else if (!strncmp(p, "https", 5) && q - p == 5)
			port = 443;
		p = q + 3;
	}
	for (n = 0; p[n] && p[n] != '/' && p[n] != ':' && n < (int) sizeof(host) - 1; n++)
		host[n] = p[n];
	host[n] = 0;
	if (p[n] == ':')
	{
		int v = 0;
		for (q = p + n + 1; *q >= '0' && *q <= '9'; q++)
			v = v * 10 + (*q - '0');
		if (v > 0 && v < 65536)
			port = v;
	}
	if (!host[0] || !(ws = LoadLibraryA("WSOCK32.DLL")))
		return FALSE;
	{
		WSASTARTUP start = (WSASTARTUP) GetProcAddress(ws, "WSAStartup");
		WSACLEANUP clean = (WSACLEANUP) GetProcAddress(ws, "WSACleanup");
		GETHOSTBYNAME ghbn = (GETHOSTBYNAME) GetProcAddress(ws, "gethostbyname");
		INETADDR ia = (INETADDR) GetProcAddress(ws, "inet_addr");
		SOCKETF sk = (SOCKETF) GetProcAddress(ws, "socket");
		CONNECTF cn = (CONNECTF) GetProcAddress(ws, "connect");
		CLOSESOCKET cl = (CLOSESOCKET) GetProcAddress(ws, "closesocket");
		HTONS hs = (HTONS) GetProcAddress(ws, "htons");
		WSADATA wd;
		if (start && clean && ghbn && ia && sk && cn && cl && hs && !start(0x101, &wd))
		{
			struct sockaddr_in sa;
			unsigned long a = ia(host);
			memset(&sa, 0, sizeof(sa));
			sa.sin_family = AF_INET;
			sa.sin_port = hs((u_short) port);
			if (a == INADDR_NONE)
			{
				struct hostent* he = ghbn(host);
				if (he && he->h_addrtype == AF_INET && he->h_addr_list[0])
					a = *(unsigned long*) he->h_addr_list[0];
			}
			if (a != INADDR_NONE)
			{
				SOCKET s = sk(AF_INET, SOCK_STREAM, 0);
				sa.sin_addr.s_addr = a;
				if (s != INVALID_SOCKET)
				{
					ok = !cn(s, (struct sockaddr*) &sa, sizeof(sa));
					cl(s);
				}
			}
			clean();
		}
	}
	FreeLibrary(ws);
	return ok;
}

K95API("WININET", BOOL, InternetCheckConnectionA, 12, (LPCSTR lpszUrl, DWORD dwFlags, DWORD dwReserved))
{
	typedef BOOL (WINAPI* F)(LPCSTR, DWORD, DWORD);
	F f = (F) native("InternetCheckConnectionA");
	if (f)
		return f(lpszUrl, dwFlags, dwReserved);
	if (!(dwFlags & K95_FLAG_ICC_FORCE_CONNECTION))
		return FALSE;                           /* as Windows 98 SE: no error set */
	if (try_connect(lpszUrl))
		return TRUE;
	SetLastError(K95_ERROR_INTERNET_CANNOT_CONNECT);
	return FALSE;
}

K95API("WININET", BOOL, InternetCheckConnectionW, 12, (LPCWSTR lpszUrl, DWORD dwFlags, DWORD dwReserved))
{
	typedef BOOL (WINAPI* F)(LPCWSTR, DWORD, DWORD);
	F f = (F) native("InternetCheckConnectionW");
	char url[1024];
	if (f)
		return f(lpszUrl, dwFlags, dwReserved);
	if (lpszUrl && !WideCharToMultiByte(CP_ACP, 0, lpszUrl, -1, url, sizeof(url), NULL, NULL))
		url[0] = 0;
	return k95_InternetCheckConnectionA(lpszUrl ? url : NULL, dwFlags, dwReserved);
}
