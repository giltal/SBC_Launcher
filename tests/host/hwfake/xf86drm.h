/* As much of libdrm's headers as core/kms.c uses, for tests/host/kms_test.c: no libdrm and no display needed */
#pragma once
#include <stdint.h>
typedef struct { char *name; } drmVersion, *drmVersionPtr; typedef struct { int version; void *vblank_handler, *page_flip_handler; void (*page_flip_handler2)(int, unsigned, unsigned, unsigned, unsigned, void *); } drmEventContext;
enum { DRM_CLIENT_CAP_UNIVERSAL_PLANES = 2, DRM_CLIENT_CAP_ATOMIC };
drmVersionPtr drmGetVersion(int); void drmFreeVersion(drmVersionPtr); int drmIsMaster(int), drmSetMaster(int), drmSetClientCap(int, uint64_t, uint64_t), drmHandleEvent(int, drmEventContext *), drmPrimeFDToHandle(int, int, uint32_t *), drmCloseBufferHandle(int, uint32_t);
