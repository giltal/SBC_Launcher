#pragma once
#include <stdint.h>
enum { DRM_MODE_OBJECT_CRTC = 0xcccccccc, DRM_MODE_OBJECT_CONNECTOR = 0xc0c0c0c0, DRM_MODE_OBJECT_PLANE = 0xeeeeeeee, DRM_MODE_PROP_RANGE = 2, DRM_MODE_PROP_IMMUTABLE = 4, DRM_MODE_PROP_BITMASK = 32, DRM_MODE_FLAG_INTERLACE = 16, DRM_MODE_TYPE_PREFERRED = 8,
	DRM_PLANE_TYPE_OVERLAY = 0, DRM_PLANE_TYPE_PRIMARY, DRM_MODE_PAGE_FLIP_EVENT = 1, DRM_MODE_ATOMIC_NONBLOCK = 0x200, DRM_MODE_ATOMIC_ALLOW_MODESET = 0x400 };
typedef enum { DRM_MODE_CONNECTED = 1, DRM_MODE_DISCONNECTED, DRM_MODE_UNKNOWNCONNECTION } drmModeConnection;
typedef struct { uint16_t hdisplay, vdisplay; uint32_t vrefresh, flags, type; } drmModeModeInfo;
typedef struct { int count_crtcs, count_connectors; uint32_t *crtcs, *connectors; } drmModeRes; typedef struct { uint32_t connector_id, connector_type; drmModeConnection connection; int count_modes, count_encoders; drmModeModeInfo *modes; uint32_t *encoders; } drmModeConnector;
typedef struct { uint32_t possible_crtcs; } drmModeEncoder; typedef struct { uint32_t count_planes, *planes; } drmModePlaneRes; typedef struct { uint32_t count_formats, *formats, plane_id, possible_crtcs; } drmModePlane;
struct drm_mode_property_enum { uint64_t value; char name[32]; }; typedef struct { uint32_t prop_id, flags; char name[32]; int count_values, count_enums; uint64_t *values; struct drm_mode_property_enum *enums; } drmModePropertyRes;
typedef struct { uint32_t count_props, *props; uint64_t *prop_values; } drmModeObjectProperties; typedef struct req drmModeAtomicReq;
drmModeRes *drmModeGetResources(int); void drmModeFreeResources(drmModeRes *); drmModeConnector *drmModeGetConnector(int, uint32_t), *drmModeGetConnectorCurrent(int, uint32_t); void drmModeFreeConnector(drmModeConnector *);
drmModeEncoder *drmModeGetEncoder(int, uint32_t); void drmModeFreeEncoder(drmModeEncoder *); drmModePlaneRes *drmModeGetPlaneResources(int); void drmModeFreePlaneResources(drmModePlaneRes *); drmModePlane *drmModeGetPlane(int, uint32_t); void drmModeFreePlane(drmModePlane *);
drmModeObjectProperties *drmModeObjectGetProperties(int, uint32_t, uint32_t); void drmModeFreeObjectProperties(drmModeObjectProperties *); drmModePropertyRes *drmModeGetProperty(int, uint32_t); void drmModeFreeProperty(drmModePropertyRes *);
drmModeAtomicReq *drmModeAtomicAlloc(void); void drmModeAtomicFree(drmModeAtomicReq *); int drmModeAtomicAddProperty(drmModeAtomicReq *, uint32_t, uint32_t, uint64_t), drmModeAtomicCommit(int, drmModeAtomicReq *, uint32_t, void *), drmModeCreatePropertyBlob(int, const void *, unsigned long, uint32_t *),
	drmModeAddFB2(int, uint32_t, uint32_t, uint32_t, const uint32_t[4], const uint32_t[4], const uint32_t[4], uint32_t *, uint32_t), drmModeRmFB(int, uint32_t), drmModeCreateDumbBuffer(int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t *, uint32_t *, uint64_t *), drmModeMapDumbBuffer(int, uint32_t, uint64_t *);
