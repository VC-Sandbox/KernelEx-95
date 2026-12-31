# Installing, updating and uninstalling

Make a backup first, or a snapshot if you use a virtual machine.

## Files in a release

| File | Use |
|---|---|
| `KernelEx-95.iso` | CD image with everything below. The easiest choice for virtual machines |
| `KernelEx-95-setup.exe` | KernelEx alone (on the CD: `K95SETUP.EXE`) |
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

**Without internet:** download the files on another computer (the addresses are in
[`util/update95/filelist.py`](../util/update95/filelist.py)), put them into a folder `UPDATES` and copy `K95UPD.EXE` beside
that folder. It uses files it finds there when they are the right ones.

The log is `K95UPD.TXT` in the Windows folder.

## KernelEx (`K95SETUP.EXE`)

Run it, follow the pages and restart. On Windows 95 two pages are new:

- **Default configuration** has a box "let programs without KernelEx use SSE too". Leave it off unless you need it.
  Programs with KernelEx can use SSE without it.
- **Microsoft updates for Windows 95** is a checklist. It only informs you. The same list is saved as `UPDATES95.TXT` in the
  KernelEx folder.

If `UNICOWS.DLL` is missing, setup offers to download it. Without internet, put Microsoft's `unicows.exe` or `unicows.dll`
into the same folder as the setup program and start it again.

KernelEx and the updates can be installed in either order since pre-release 10. With older versions, install the updates first.

## Updating

Install the new version over the old one and restart.

## Uninstalling

Control Panel, **Add/Remove Programs**, KernelEx, then restart. The uninstaller asks whether to keep your settings for single
programs. Microsoft's updates stay installed.

Registry keys with more than about 60 KB of values: KernelEx keeps what Windows 95 cannot store in a subkey named
`K95~more`. Do not delete such a subkey by hand. Without KernelEx, programs see only the first part of such a key.

## When something goes wrong

| Problem | What to do |
|---|---|
| Windows does not start any more | Press F8 at "Starting Windows 95" and choose **Safe Mode**. KernelEx is not active there; uninstall it |
| One program crashes or behaves oddly | Properties, **KernelEx** tab: switch KernelEx off for it, or try another mode |
| "Requires Windows 98" (or newer) | Choose that mode in the KernelEx tab. For a `.msi` package, or a setup that starts Windows Installer, set the mode for `C:\WINDOWS\SYSTEM\MSIEXEC.EXE` too, and set it back afterwards |
| The message stays although a mode is set | Some setups read the version of the file `KERNEL32.DLL` instead of asking Windows (Windows Media Player 9 does). Unpack the setup with 7-Zip and start the setup program inside, with the mode set for that one |
| The mode cannot be set for a program on a CD | Copy the program to the hard disk first |
| A window "This program is not responding" at a restart | Click **End Task** |
| Random crashes in a virtual machine on an AMD Ryzen | [ZENFIX9X](https://github.com/VC-Sandbox/zenfix9x) |

Still stuck? [Report it](https://github.com/VC-Sandbox/KernelEx-95/issues/new/choose).
