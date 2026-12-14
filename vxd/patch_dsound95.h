/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  Windows 95 only: DirectX 9's DSOUND.VXD uses one of its objects after freeing it (see patch_dsound95.cpp).
 */
#ifndef __PATCH_DSOUND95_H
#define __PATCH_DSOUND95_H

bool apply_dsound95(void);

#endif
