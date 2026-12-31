# What works

Everything here was tested in virtual machines. Reports from real computers are welcome:
[tell us what works and what does not](https://github.com/VC-Sandbox/KernelEx-95/issues/new/choose).

## The test list

A script installs each program, starts it and looks at the windows it opens. That shows whether a program gets going, not
whether every function works. The runs are on Windows 95 OSR 2 with Microsoft's updates (pre-release 10) and on Windows 98 SE
with KernelEx 4.5.2; 109 of the 123 runs gave the same basic result.

What the words mean:

- **opens**: the program's main window appeared
- **opens a window or dialog**: something of the program appeared, for example a first-start wizard
- **no window seen**: nothing appeared; also normal for command line programs and packages without a program to start
- **nothing to start**: the setup refused to run or did not finish in this mode, or it installed something without a program of its
  own, such as a codec pack
- **error or crash**: an error message or a crash

"Default" means that no mode was set by hand. KernelEx's own list still chooses modes for some programs.

| Program | Mode | Windows 95 | Windows 98 SE |
|---|---|---|---|
| AcrobatReader 7.0.9 | default | error or crash | same |
| ALShow 1.7 | default | opens | same |
| AptDiff 1.1 | default | opens | same |
| AptDiff 1.1 | Windows 98 SE | opens | same |
| ArtWeaver 0.5.7 | default | opens | same |
| ArtWeaver 0.5.7 | Windows 2000 | opens | same |
| Avast 4.8 | default | opens | opens a window or dialog |
| AviDemux 2.5.2 | default | no window seen | same |
| AviDemux 2.5.2 | Windows 2000 | no window seen | same |
| BurnAwareFree 2.4.1 | default | opens | same |
| BurnAwareFree 2.4.1 | Windows 2000 | opens | same |
| CalcPlus 1.0.0 | default | nothing to start | same |
| CalcPlus 1.0.0 | Windows XP | nothing to start | same |
| Cole2k CodecPack 7.9.3 | default | opens a window or dialog | same |
| DirectX 8.1 | default | opens | same |
| DownThemAll 2.0.13 | default | no window seen | same |
| DownThemAll 2.0.13 | Windows 2000 | no window seen | same |
| Easy7Zip 0.1.2 | default | no window seen | same |
| Eraser 5.8.8 | default | opens | same |
| FFDShow rev3940 | default | opens a window or dialog | nothing to start |
| FileZilla 2.2.22 | default | no window seen | same |
| Firefox 2.0.0.20 | default | opens a window or dialog | same |
| Firefox 24.0 | default | no window seen | same |
| Firefox 24.0 | Windows XP | no window seen | same |
| Firefox 3.6.28 | default | opens a window or dialog | same |
| Firefox 3.6.28 | Windows 2000 | opens a window or dialog | same |
| Firefox 9.0.1 | default | opens a window or dialog | same |
| Firefox 9.0.1 | Windows 2000 | opens a window or dialog | same |
| FirefoxESR 31.8.0esr | default | no window seen | same |
| FirefoxESR 31.8.0esr | Windows XP | no window seen | same |
| FlashPlayer 11.2 | default | no window seen | same |
| FlashPlayer 11.2 | Windows XP | opens | nothing to start |
| foobar2000 0.9.4.5 | default | nothing to start | same |
| foobar2000 0.9.4.5 | Windows 2000 | nothing to start | same |
| FoxitReader 4.3.1 | default | opens | same |
| FoxitReader 4.3.1 | Windows XP | opens | same |
| FoxitReader 5.4.5.0124 | default | nothing to start | same |
| FoxitReader 5.4.5.0124 | Windows XP | nothing to start | same |
| GIMP 2.2.17 | default | nothing to start | same |
| GIMP 2.2.17 | Windows 2000 | opens | same |
| Graphviz 2.28 | default | no window seen | same |
| H2testw 1.4 | default | opens | same |
| HaaliMediaSplitter 1.13.138.14 | default | opens | same |
| HaihaisoftPDFReader 1.5.7.0 | default | nothing to start | same |
| HaihaisoftUniversalPlayer 1.5.8.0 | default | nothing to start | same |
| InfraRecorder 0.50 | default | opens | same |
| InfraRecorder 0.50 | Windows 2000 | opens | same |
| InternetExplorer6 6.0SP1 | default | opens a window or dialog | opens |
| JRE 1.5.0 22 | default | opens a window or dialog | same |
| JRE 6u31 | default | no window seen | nothing to start |
| JRE 6u31 | Windows 2000 | no window seen | nothing to start |
| KLite 5.9.0 | default | opens | same |
| KLite 5.9.0 | Windows 98 SE | nothing to start | same |
| KMPlayer 4.0.4.6 | default | no window seen | same |
| MDAC 2.8 | default | nothing to start | opens |
| MDAC 2.8 | Windows 98 SE | nothing to start | opens |
| mplayer2 2.0 | default | no window seen | same |
| MPlayer Sherpya r36443 | default | error or crash | same |
| MPlayerWW 20140124 | default | no window seen | same |
| MSNFireplace 2011 | default | error or crash | same |
| MSNMessenger 6.2 | default | opens | same |
| MSNMessenger 6.2 | Windows 98 SE | opens | same |
| Netscape 8.1.3 | default | nothing to start | same |
| OpenOffice.org 2.4.3 | default | nothing to start | same |
| OpenOffice 3.2.1 | default | opens a window or dialog | nothing to start |
| Opera 12.02 | default | nothing to start | same |
| Opera 12.02 | Windows 2000 | opens | same |
| PaleMoon 3.6.32 | default | opens a window or dialog | same |
| PaleMoon 3.6.32 | Windows 2000 | opens a window or dialog | same |
| PC-Wizard 2010.1.95 | default | error or crash | opens |
| PDFXChangeViewer 2.5.203 | default | opens a window or dialog | same |
| PHP 4.3.11 | default | opens | same |
| Picasa 3.0 | default | error or crash | same |
| Picasa 3.0 | Windows XP | error or crash | same |
| Pixelformer 0.9.6.3 | default | nothing to start | same |
| Pixelformer 0.9.6.3 | Windows XP | opens | same |
| Pluggo Runtime 3.6.1 | default | nothing to start | same |
| Pluggo Runtime 3.6.1 | Windows XP | nothing to start | same |
| Python 2.5.0 | default | opens | same |
| QtWeb 3.2 | default | opens | same |
| QtWeb 3.2 | Windows 2000 | opens | same |
| RealAlternative 2.0.1 | default | nothing to start | same |
| RealAlternative 2.0.1 | Windows 2000 | opens | same |
| Redxii MPlayer r36350 | default | no window seen | same |
| Redxii MPlayer r36350 | Windows XP | no window seen | same |
| SeaMonkey 2.1a3 | default | opens a window or dialog | error or crash |
| SeaMonkey 2.1a3 | Windows 2000 | opens a window or dialog | error or crash |
| ShockwavePlayer 10.2.0.23 | default | opens | same |
| ShockwavePlayer 10.2.0.23 | Windows 98 SE | opens | same |
| SISContents 1.7.4.4 | default | opens | same |
| SISContents 1.7.4.4 | Windows XP | opens | same |
| SMPlayer Portable 14.3.0 | default | opens | same |
| SMPlayer Portable 14.3.0 | Windows XP | opens | not tested |
| STDUViewer 1.6.205 | default | nothing to start | same |
| STDUViewer 1.6.205 | Windows 2000 | nothing to start | same |
| STDUViewer 1.6.205 | Windows 98 SE | nothing to start | same |
| SumatraPDF 1.1 | default | opens | same |
| SumatraPDF 1.1 | Windows 2000 | opens | same |
| SUPERAntiSpyware 2013 | default | opens a window or dialog | same |
| SyncBack 3.2.21 | default | opens a window or dialog | same |
| TextMakerViewer 2010 | default | nothing to start | same |
| TextMakerViewer 2010 | Windows 2000 | nothing to start | same |
| Thunderbird 3.1.20 | default | opens a window or dialog | same |
| Thunderbird 3.1.20 | Windows 2000 | opens a window or dialog | same |
| TopOCR 2.4 | default | opens a window or dialog | same |
| UMPlayer 0.98 | default | nothing to start | same |
| UMPlayer 0.98 | Windows XP | opens | same |
| USBView 2.0.1.0 | default | opens | same |
| VLC 1.1.1 | default | opens | same |
| VLC 1.1.1 | Windows 2000 | opens | same |
| VLC 2.0.5 | default | opens | same |
| VoxengoSPAN 2.5 | default | nothing to start | same |
| VoxengoSPAN 2.5 | Windows XP | nothing to start | same |
| WindowsMediaFormatRuntime 9 | default | no window seen | same |
| WindowsMediaFormatRuntime 9 | Windows 98 SE | no window seen | nothing to start |
| WindowsMediaPlayer 7.1 | default | opens | same |
| WindowsMediaPlayer 7.1 | Windows 98 SE | opens | same |
| Wings3D 1.0 | default | no window seen | same |
| Wings3D 1.0 | Windows 2000 | opens a window or dialog | same |
| XPCodecPack 2.5.0 | default | nothing to start | same |
| XPCodecPack 2.5.0 | Windows 98 SE | nothing to start | same |
| ZSoftUninstaller 2.5 | default | opens | same |
| ZSoftUninstaller 2.5 | Windows XP | opens | same |

Single results can change from run to run, PC Wizard 2010 for example. Without Active Accessibility on Windows 95 the
number is 108.

## Microsoft Office

**Office XP** installs and runs. Set `SETUP.EXE` and `C:\WINDOWS\SYSTEM\MSIEXEC.EXE` to Windows 98 SE mode, and set
`MSIEXEC.EXE` back afterwards. Word, Excel, PowerPoint and Access were used to write, save and open files; Outlook and
FrontPage were only started.

**Office 2003** needs a little more:

1. Start `PRO11.MSI`, not `SETUP.EXE`.
2. If error 1919 (ODBC) appears, click Ignore.
3. Set the programs in the folder `Microsoft Office` to Windows 2000 mode before you start them.

Word, Excel, PowerPoint, Access, Outlook and Publisher run. InfoPath needs Internet Explorer 6. "Windows configures Office"
appears at each start, as on Windows 98.

## Internet Explorer 6 and DirectX 9

Both refuse Windows 95 by themselves. With Windows 98 SE mode for their setup programs they install and work; see
[Internet Explorer 6](../WIN95.md#internet-explorer-6-on-windows-95) and [DirectX 9](../WIN95.md#directx-9-on-windows-95).

## Known limits

- One registry value can hold 16300 bytes on Windows 95 (16384 on Windows 98).
- Setups that check the version of the file `KERNEL32.DLL` still see Windows 95, also with a mode set. Windows Media Player 9
  is one; unpacking it with 7-Zip gets around that. Whether that player then works well was not tested.
- With SoftGPU installed, PC Wizard 2010 can crash in SoftGPU's `MESA3D.DLL`, also without KernelEx.
- Windows 95 itself hangs in about one of 200 shutdowns, also without KernelEx.
- Not possible: Windows 98's WDM drivers (most USB devices), several monitors.

The complete list of differences from Windows 98 SE is in
[WIN95.md](../WIN95.md#remaining-differences-final-measurement-parity-round-14).
