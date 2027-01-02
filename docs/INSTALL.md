# Installing, updating and uninstalling

Make a backup first, or a snapshot if you use a virtual machine.

## Files in a release

| File | Use |
|---|---|
| `KernelEx-95.iso` | CD image with everything below. The easiest choice for virtual machines |
| `KernelEx-95-setup.exe` | KernelEx 95 alone (on the CD: `K95SETUP.EXE`) |
| `KernelEx-95-src.zip` | The source code |

`K95UPD.EXE`, the update program for Windows 95, is on the CD image.

## Windows 95: Microsoft's updates (`K95UPD.EXE`)

Windows 98 SE contains many things that Microsoft offered for Windows 95 as separate updates. `K95UPD.EXE` lists them,
shows which ones you have, and installs the others:

- DCOM95, Windows Sockets 2, Internet Explorer 5.5 SP2, Windows Installer 2.0
- Visual Basic 5 and Visual C++ 6 run-times, Jet 4.0, Data Access Components 2.6
- DirectX 8.0a, WMI, Active Accessibility 1.3
- the euro update, the Tahoma and Verdana fonts, the Microsoft Layer for Unicode

Tick the box for Microsoft's licence terms and click **Install**. The files come from the Internet Archive's copies of
Microsoft's own downloads and are checked before they are used. Nothing is installed before everything is downloaded.
Windows restarts several times and the program goes on by itself. It needs TCP/IP and an internet connection.

**Dial-Up Networking 1.4** is not ticked. Its setup asks questions and wants the Windows 95 CD; you only need it for a
modem.

The download is about 60 MB. Have clearly more free space than that on the Windows drive; the downloaded files are deleted at the
end.

**Without internet:** download the files from [the complete list](UPDATES95.md) on another computer. Keep their names, put them
into a folder `UPDATES` and copy `K95UPD.EXE` beside that folder. Files that are not exactly the right ones are ignored.
At a restart Windows may say that it got no network address (DHCP) and ask whether to show such messages again: click No.

The log is `K95UPD.TXT` in the Windows folder.

## KernelEx 95 (`K95SETUP.EXE`)

Run it, follow the pages and restart. Two pages need a word:

- **Default configuration:** leave KernelEx 95 enabled for all applications, as recommended. On Windows 95 there is also a box that
  lets programs without KernelEx 95 use SSE. Leave it off unless you need it; programs with KernelEx 95 can use SSE without it.
- **Microsoft updates for Windows 95** (only on Windows 95) is a checklist. It only informs you. The same list is saved as
  `UPDATES95.TXT` in `C:\WINDOWS\KernelEx`. TAPI 2.1, Dial-Up Networking 1.4 and Multilanguage Support stay marked as missing after
  `K95UPD.EXE`. That is normal, and most programs do not need them. Multilanguage Support is on the Windows 95 CD: Control Panel,
  Add/Remove Programs, Windows Setup.

If the right `UNICOWS.DLL` is not there, setup offers to download it. Without internet, get `unicows.exe` on another computer
([Legacy Update](https://legacyupdate.net/download-center/download/4237), "Microsoft Layer for Unicode"), copy it and
`K95SETUP.EXE` into one folder on the hard disk and start setup from there.

KernelEx 95 and the updates can be installed in either order since pre-release 10. With older versions, install the updates first.

## Updating

Install the new version over the old one and restart.

## Uninstalling

Control Panel, **Add/Remove Programs**, KernelEx 95, then restart. The uninstaller asks whether to keep your settings for single
programs. Microsoft's updates and `UNICOWS.DLL` stay installed.

Registry keys with more than about 60 KB of values: KernelEx 95 keeps what Windows 95 cannot store in a subkey named
`K95~more`. Do not delete such a subkey by hand. Without KernelEx 95, programs see only the first part of such a key.

## When something goes wrong

| Problem | What to do |
|---|---|
| Windows does not start any more | Press F8 at "Starting Windows 95" and choose **Safe Mode**. KernelEx 95 is not active there; uninstall it. (If an uninstaller up to pre-release 11 only says that a previous installation is unfinished: start `regedit`, delete the value `KexNeedsReboot` in `HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\RunServicesOnce` and try again.) |
| One program crashes or behaves oddly | Properties, **KernelEx** tab: **Disable KernelEx 95 extensions**, or try another mode |
| "Requires Windows 98" (or newer) | Choose that mode in the KernelEx tab. For a `.msi` package, or a setup that starts Windows Installer, set the mode for `C:\WINDOWS\SYSTEM\MSIEXEC.EXE` too, and set it back afterwards |
| The message stays although a mode is set | Up to pre-release 10, setups that read the version of the file `KERNEL32.DLL` still saw Windows 95 (Windows Media Player 9 is one). Update KernelEx 95. If it still happens, unpack the setup with 7-Zip and start the setup program inside, with the mode set for that one |
| A window "This program is not responding" at a restart | Click **End Task** |
| Random crashes in a virtual machine on an AMD Ryzen | [ZENFIX9X](https://github.com/VC-Sandbox/zenfix9x) |

Still stuck? [Report it](https://github.com/VC-Sandbox/KernelEx-95/issues/new/choose).
