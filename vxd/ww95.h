/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Windows 95 only: exact write watching through the page table Dirty bits (see ww95.cpp, ww95_ioctl.h).
 */
#ifndef __WW95_H
#define __WW95_H

DWORD _stdcall VKernelEx_IOCTL_WW95(DWORD hDevice, PDIOCPARAMETERS lpDIOCParms);

#endif
