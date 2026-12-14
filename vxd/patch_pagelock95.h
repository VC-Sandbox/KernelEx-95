/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Windows 95 only: keeps shared-arena pages resident once a VxD makes them writeable with
 *  _PageModifyPermissions (see patch_pagelock95.cpp).
 */
#ifndef __PATCH_PAGELOCK95_H
#define __PATCH_PAGELOCK95_H

bool apply_pagelock95(void);

#endif
