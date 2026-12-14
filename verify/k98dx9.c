/*
 *  k98dx9 - DirectX 9.0c runtime check (GPL v2): with Microsoft's DirectX 9.0c installed, loads and creates the
 *  main objects - Direct3D 9 (adapters, identifier, display mode, HAL caps, a windowed HAL device), Direct3D 8,
 *  DirectDraw 7, DirectSound 8 (a secondary buffer played for half a second), DirectInput 8, D3DX 9 (D3DXCheckVersion of d3dx9_24..30) - and writes the results
 *  to C:\K98DX9.LOG (or argv[1]). Driver names and caps are each machine's own.
 *  Windows 95 has no DirectX 9 of its own: Microsoft's October 2006 runtime (the last for Windows 98/ME) refuses 95
 *  ("This package is not supported on this Operating System"); see WIN95.md for installing it with KernelEx.
 *  Build: i686-w64-mingw32-gcc -O2 -march=i586 -mno-sse -Wl,--subsystem,windows:4.0 -o k98dx9.exe k98dx9.c -lole32
 *         -luuid -ldxguid
 */
#define INITGUID
#include <windows.h>
#include <d3d9.h>
#include <ddraw.h>
#include <dsound.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <stdio.h>

static FILE* f;

static FARPROC proc(const char* dll, const char* name)
{
	HMODULE h = LoadLibraryA(dll);
	FARPROC p = h ? GetProcAddress(h, name) : NULL;
	fprintf(f, "%-12s %-22s %s\n", dll, name, !h ? "DLL not loaded" : p ? "found" : "missing");
	return p;
}

static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcA(h, m, w, l); }

int main(int argc, char** argv)
{
	HWND wnd;
	WNDCLASSA wc;
	f = fopen(argc > 1 ? argv[1] : "C:\\K98DX9.LOG", "w");
	if (!f)
		return 1;
	setvbuf(f, NULL, _IONBF, 0); /* each line reaches the disk at once: a call that stops the machine is the last one */
	ZeroMemory(&wc, sizeof(wc));
	wc.lpfnWndProc = wp;
	wc.hInstance = GetModuleHandleA(NULL);
	wc.lpszClassName = "k98dx9";
	RegisterClassA(&wc);
	wnd = CreateWindowA("k98dx9", "k98dx9", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240, NULL, NULL, wc.hInstance, NULL);

	{	/* Direct3D 9 */
		IDirect3D9* (WINAPI *create9)(UINT) = (void*) proc("d3d9.dll", "Direct3DCreate9");
		IDirect3D9* d3d;
		fprintf(f, "  -> Direct3DCreate9\n");
		d3d = create9 ? create9(D3D_SDK_VERSION) : NULL;
		fprintf(f, "Direct3DCreate9(%d) %s\n", D3D_SDK_VERSION, d3d ? "ok" : "NULL");
		if (d3d)
		{
			D3DADAPTER_IDENTIFIER9 id;
			D3DDISPLAYMODE mode;
			D3DCAPS9 caps;
			D3DPRESENT_PARAMETERS pp;
			IDirect3DDevice9* dev = NULL;
			HRESULT hr;
			fprintf(f, "  adapters %u\n", IDirect3D9_GetAdapterCount(d3d));
			fprintf(f, "  -> %s\n", "GetAdapterIdentifier");
			hr = IDirect3D9_GetAdapterIdentifier(d3d, 0, 0, &id);
			fprintf(f, "  identifier %08lx '%s' driver '%s'\n", hr, SUCCEEDED(hr) ? id.Description : "", SUCCEEDED(hr) ? id.Driver : "");
			fprintf(f, "  -> %s\n", "GetAdapterDisplayMode");
			hr = IDirect3D9_GetAdapterDisplayMode(d3d, 0, &mode);
			fprintf(f, "  display mode %08lx %ux%u format %u\n", hr, mode.Width, mode.Height, mode.Format);
			fprintf(f, "  -> %s\n", "GetDeviceCaps");
			hr = IDirect3D9_GetDeviceCaps(d3d, 0, D3DDEVTYPE_HAL, &caps);
			fprintf(f, "  HAL caps %08lx\n", hr);
			ZeroMemory(&pp, sizeof(pp));
			pp.Windowed = TRUE;
			pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
			pp.BackBufferFormat = D3DFMT_UNKNOWN;
			fprintf(f, "  -> %s\n", "CreateDevice");
			hr = IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, wnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
			fprintf(f, "  CreateDevice HAL windowed %08lx\n", hr);
			if (dev)
			{
				hr = IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xff336699, 1.0f, 0);
				fprintf(f, "  Clear %08lx Present %08lx\n", hr, IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL));
				IDirect3DDevice9_Release(dev);
			}
			IDirect3D9_Release(d3d);
		}
	}
	{	/* Direct3D 8 */
		IUnknown* (WINAPI *create8)(UINT) = (void*) proc("d3d8.dll", "Direct3DCreate8");
		IUnknown* d3d8 = create8 ? create8(220) : NULL;
		fprintf(f, "Direct3DCreate8(220) %s\n", d3d8 ? "ok" : "NULL");
		if (d3d8)
			d3d8->lpVtbl->Release(d3d8);
	}
	{	/* DirectDraw 7 */
		HRESULT (WINAPI *ddc)(GUID*, LPVOID*, REFIID, IUnknown*) = (void*) proc("ddraw.dll", "DirectDrawCreateEx");
		IDirectDraw7* dd = NULL;
		HRESULT hr = ddc ? ddc(NULL, (LPVOID*) &dd, &IID_IDirectDraw7, NULL) : E_FAIL;
		fprintf(f, "DirectDrawCreateEx %08lx\n", hr);
		if (dd)
		{
			DDCAPS caps;
			ZeroMemory(&caps, sizeof(caps));
			caps.dwSize = sizeof(caps);
			fprintf(f, "  -> %s\n", "DirectDraw GetCaps");
			hr = IDirectDraw7_GetCaps(dd, &caps, NULL);
			fprintf(f, "  GetCaps %08lx video memory %lu KB\n", hr, caps.dwVidMemTotal / 1024);
			IDirectDraw7_Release(dd);
		}
	}
	{	/* DirectSound 8 */
		HRESULT (WINAPI *dsc)(LPCGUID, LPDIRECTSOUND8*, LPUNKNOWN) = (void*) proc("dsound.dll", "DirectSoundCreate8");
		LPDIRECTSOUND8 ds = NULL;
		HRESULT hr = dsc ? dsc(NULL, &ds, NULL) : E_FAIL;
		fprintf(f, "DirectSoundCreate8 %08lx%s\n", hr, hr == DSERR_NODRIVER ? " DSERR_NODRIVER (no sound card)" : "");
		if (ds)
		{	/* a secondary buffer with a 440 Hz tone: play it for half a second */
			HWND w = CreateWindowA("STATIC", "k98dx9", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
			WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };
			DSBUFFERDESC bd;
			LPDIRECTSOUNDBUFFER b = NULL;
			hr = IDirectSound8_SetCooperativeLevel(ds, w, DSSCL_PRIORITY);
			fprintf(f, "  SetCooperativeLevel %08lx\n", hr);
			ZeroMemory(&bd, sizeof(bd));
			bd.dwSize = sizeof(bd);
			bd.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_GLOBALFOCUS;
			bd.dwBufferBytes = 44100;
			bd.lpwfxFormat = &wf;
			hr = IDirectSound8_CreateSoundBuffer(ds, &bd, &b, NULL);
			fprintf(f, "  CreateSoundBuffer %08lx\n", hr);
			if (b)
			{
				void* p1; void* p2; DWORD n1, n2, play = 0, write = 0, i;
				hr = IDirectSoundBuffer_Lock(b, 0, 44100, &p1, &n1, &p2, &n2, 0);
				fprintf(f, "  Lock %08lx (%lu bytes)\n", hr, n1);
				if (SUCCEEDED(hr))
				{
					for (i = 0; i < n1 / 2; i++)	/* triangle wave, 440 Hz */
						((short*) p1)[i] = (short) ((((i * 440 * 4) / 22050) % 4 < 2 ? (int) ((i * 440 * 4 * 8000 / 22050) % 16000) - 8000 : 8000 - (int) ((i * 440 * 4 * 8000 / 22050) % 16000)));
					IDirectSoundBuffer_Unlock(b, p1, n1, p2, n2);
				}
				hr = IDirectSoundBuffer_Play(b, 0, 0, 0);
				fprintf(f, "  Play %08lx\n", hr);
				Sleep(500);
				hr = IDirectSoundBuffer_GetCurrentPosition(b, &play, &write);
				fprintf(f, "  GetCurrentPosition %08lx, moved %s\n", hr, play > 0 ? "yes" : "no");
				hr = IDirectSoundBuffer_Stop(b);
				fprintf(f, "  Stop %08lx\n", hr);
				IDirectSoundBuffer_Release(b);
			}
			IDirectSound8_Release(ds);
			DestroyWindow(w);
		}
	}
	{	/* DirectInput 8 */
		HRESULT (WINAPI *dic)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN) = (void*) proc("dinput8.dll", "DirectInput8Create");
		IDirectInput8A* di = NULL;
		HRESULT hr = dic ? dic(GetModuleHandleA(NULL), DIRECTINPUT_VERSION, &IID_IDirectInput8A, (LPVOID*) &di, NULL) : E_FAIL;
		fprintf(f, "DirectInput8Create %08lx\n", hr);
		if (di)
		{
			IDirectInputDevice8A* kb = NULL;
			hr = IDirectInput8_CreateDevice(di, &GUID_SysKeyboard, &kb, NULL);
			fprintf(f, "  keyboard device %08lx\n", hr);
			if (kb)
				IDirectInputDevice8_Release(kb);
			IDirectInput8_Release(di);
		}
	}
	{	/* D3DX 9 */
		int v;
		for (v = 24 ; v <= 30 ; v++)
		{
			char dll[32];
			BOOL (WINAPI *chk)(UINT, UINT);
			sprintf(dll, "d3dx9_%d.dll", v);
			chk = (void*) proc(dll, "D3DXCheckVersion");
			if (chk)
				fprintf(f, "  D3DXCheckVersion(%d, %d) %s\n", D3D_SDK_VERSION, v, chk(D3D_SDK_VERSION, v) ? "TRUE" : "FALSE");
		}
	}
	DestroyWindow(wnd);
	fclose(f);
	return 0;
}
