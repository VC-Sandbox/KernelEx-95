KernelEx 95 - Windows 98 programs (and more) on Windows 95
==========================================================

This CD holds the KernelEx 95 setup and a program that gets
Microsoft's updates for Windows 95. It contains no Microsoft files.

  K95UPD.EXE     downloads and installs updates for Windows 95
  K95SETUP.EXE   the KernelEx 95 setup program
  LICENSE.TXT    the GNU General Public License, version 2
  README.TXT     this file

To install
----------
1. Windows 95 OSR 2 or later is needed (also works on Windows 98,
   98 SE and ME).
2. On Windows 95, run K95UPD.EXE first (Windows 98 and ME do not
   need it). It shows which of Microsoft's updates for Windows 95
   are missing, downloads them from the Internet Archive, installs
   them and restarts Windows by itself. It needs TCP/IP and an
   internet connection. Without one, put the files into a folder
   UPDATES beside a copy of K95UPD.EXE on the hard disk.
   The updates are Microsoft's; this CD does not contain them.
3. Run K95SETUP.EXE. It needs UNICOWS.DLL (Microsoft Layer for
   Unicode), which K95UPD.EXE installs on Windows 95. If it is
   missing, setup offers to download it. Without a network, get
   UNICOWS.EXE on another computer (search legacyupdate.net for
   "Microsoft Layer for Unicode"), copy it and K95SETUP.EXE into
   one folder on the hard disk, and run setup from there.
4. Restart Windows when setup asks for it.

To choose the Windows version a program sees, right-click the program,
open Properties and use the KernelEx 95 tab.

This is a pre-release. Make a backup, or a snapshot of a virtual
machine, before you install it.

Source code, news and problem reports:
  https://github.com/VC-Sandbox/KernelEx-95
