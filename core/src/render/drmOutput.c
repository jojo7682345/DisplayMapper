#include "drmOutput.h"
#include "wayland/drmLease.h"
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <AvUtils/avMemory.h>
#include <string.h>

#include "logging.h"

#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <errno.h>

typedef struct DrmFrameBuffer {
    uint32 handle;
    uint32 id;
} DrmFrameBuffer;

struct DrmOutput{
    drmModeObjectListPtr objects;
    drmModeConnectorPtr connector;

    uint32 crtcId;
    uint32 primaryPlaneId;

    drmModeModeInfo mode;

    dev_t deviceId;

    int fd;

    uint32 format;

    DrmFrameBuffer frontBuffer;
    DrmFrameBuffer backBuffer;
};

static drmModeModeInfo selectDisplayMode(
    drmModeConnectorPtr connector
) {
    for (int i = 0; i < connector->count_modes; i++) {
        if (connector->modes[i].type & DRM_MODE_TYPE_PREFERRED)
            return connector->modes[i];
    }

    return connector->modes[0];
}

static int isLeasedObject(
    const drmModeObjectListPtr objects,
    uint32_t id
) {
    for (int i = 0; i < objects->count; i++) {
        if (objects->objects[i] == id)
            return 1;
    }

    return 0;
}

static int getPlaneType(int fd, uint32_t planeId, uint64_t* type) {
    drmModeObjectPropertiesPtr properties =
        drmModeObjectGetProperties(
            fd,
            planeId,
            DRM_MODE_OBJECT_PLANE
        );

    if (!properties)
        return 0;

    int found = 0;

    for (uint32_t i = 0; i < properties->count_props; i++) {
        drmModePropertyPtr property =
            drmModeGetProperty(fd, properties->props[i]);

        if (!property)
            continue;

        if (strcmp(property->name, "type") == 0) {
            *type = properties->prop_values[i];
            found = 1;
        }

        drmModeFreeProperty(property);

        if (found)
            break;
    }

    drmModeFreeObjectProperties(properties);
    return found;
}

DrmOutput* drmOutputCreate(struct DrmLease* lease, uint32_t connectorId) {
    int fd = drmLeaseGetFd(lease);

    // Retrieve leased DRM objects.
    drmModeObjectListPtr objects = drmModeGetLease(fd);

    if (!objects) {
        avError("Failed to get objects from DRM lease");
        return NULL;
    }

    // Verify that the requested connector belongs to this lease.
    if (!isLeasedObject(objects, connectorId)) {
        avError("Connector is not part of DRM lease");
        goto error_objects;
    }

    // Retrieve connector information and available modes.
    drmModeConnectorPtr connector = drmModeGetConnector(fd, connectorId);

    if (!connector) {
        avError("Failed to get DRM connector");
        goto error_objects;
    }

    if (connector->connection != DRM_MODE_CONNECTED ||
    connector->count_modes == 0) {
    avError("Connector is disconnected or has no modes");
    goto error_connector;
}

    drmModeModeInfo mode = selectDisplayMode(connector);

    avInfo("Selected mode: %s (%ux%u)",
        mode.name,
        mode.hdisplay,
        mode.vdisplay);

    // Retrieve DRM resources.
    drmModeResPtr resources = drmModeGetResources(fd);

    if (!resources) {
        avError("Failed to retrieve DRM resources");
        goto error_connector;
    }

    // Find the leased CRTC and its index in the resource list.
    uint32_t crtcId = 0;
    int crtcIndex = -1;

    for (int i = 0; i < resources->count_crtcs; i++) {
        uint32_t id = resources->crtcs[i];

        if (!isLeasedObject(objects, id))
            continue;

        if (crtcId != 0) {
            avError("Multiple leased CRTCs found");
            goto error_resources;
        }

        crtcId = id;
        crtcIndex = i;
    }

    if (crtcIndex < 0) {
        avError("No leased CRTC found");
        goto error_resources;
    }

    // Find a compatible primary plane.
    uint32_t primaryPlaneId = 0;

    for (int i = 0; i < objects->count; i++) {
        uint32_t id = objects->objects[i];

        drmModePlanePtr plane = drmModeGetPlane(fd, id);

        if (!plane)
            continue;

        int supportsCrtc =
            plane->possible_crtcs & (1u << crtcIndex);

        drmModeFreePlane(plane);

        if (!supportsCrtc)
            continue;

        uint64_t type;

        if (!getPlaneType(fd, id, &type))
            continue;

        if (type == DRM_PLANE_TYPE_PRIMARY) {
            primaryPlaneId = id;
            break;
        }
    }

    if (!primaryPlaneId) {
        avError("No compatible primary plane found");
        goto error_resources;
    }

    // Create output.
    DrmOutput* output = avAllocate(sizeof(DrmOutput), "");

    if (!output)
        goto error_resources;

    output->objects = objects;
    output->connector = connector;
    output->crtcId = crtcId;
    output->primaryPlaneId = primaryPlaneId;
    output->mode = mode;
    output->fd = fd;
    output->format = DRM_FORMAT_ABGR8888;
    drmModeFreeResources(resources);

    return output;

error_resources:
    drmModeFreeResources(resources);

error_connector:
    drmModeFreeConnector(connector);

error_objects:
    drmFree(objects);

    return NULL;
}

void drmOutputDestroy(DrmOutput* output){
    if(output==NULL) return;
    drmModeFreeConnector(output->connector);
    drmFree(output->objects);
    avFree(output);
}


int drmOutputGetFd(const DrmOutput* output){
    return output->fd;
}

const drmModeModeInfo* drmOutputGetMode(const DrmOutput* output){
    return &output->mode;
}

uint32 drmOutputGetConnectorId(const DrmOutput* output){
    return output->connector->connector_id;
}

uint32 drmOutputGetCrtcId(const DrmOutput* output){
    return output->crtcId;
}

bool32 drmOutputGetDevice(const DrmOutput* output, uint32* drmMajor, uint32* drmMinor){
    struct stat drmStat;

    if (fstat(output->fd, &drmStat) < 0){
        avError("Failed to stat drm device");
        return false;
    }

    *drmMajor = major(drmStat.st_rdev);
    *drmMinor = minor(drmStat.st_rdev);
    return true;
}

uint32 drmOutputGetPlaneId(const DrmOutput* output){
    return output->primaryPlaneId;
}

bool32 drmAssignFrameBuffer(DrmOutput* output, DrmImage* front, DrmImage* back, uint32 format){
    uint32 handle = 0;

    DrmImage* images[2] = { front, back };
    DrmFrameBuffer* buffers[2] = {
        &output->frontBuffer,
        &output->backBuffer
    };
    for (uint32 i = 0; i < 2; i++) {
        if (drmPrimeFDToHandle(
            output->fd,
            images[i]->fd,
            &buffers[i]->handle
        ) != 0) {
            avError("Failed to import DMA-BUF: %s", strerror(errno));
            goto error;
        }

        uint32 handles[4] = { buffers[i]->handle };
        uint32 pitches[4] = { images[i]->pitch };
        uint32 offsets[4] = { images[i]->offset };
        uint64 modifiers[4] = { images[i]->modifier };

        if (drmModeAddFB2WithModifiers(
            output->fd,
            images[i]->width,
            images[i]->height,
            format,
            handles,
            pitches,
            offsets,
            modifiers,
            &buffers[i]->id,
            DRM_MODE_FB_MODIFIERS
        ) != 0) {
            avError("Failed to create DRM framebuffer: %s", strerror(errno));
            goto error;
        }
    }

    return true;

error:
    drmReleaseFrameBuffers(output);
    return false;
}
 
void drmReleaseFrameBuffers(DrmOutput* output){
    drmModeRmFB(output->fd, output->frontBuffer.id);
    drmModeCloseFB(output->fd, output->frontBuffer.handle);
    drmModeRmFB(output->fd, output->backBuffer.id);
    drmModeCloseFB(output->fd, output->backBuffer.handle);
}

uint32 drmOutputGetFormat(const DrmOutput* output){
    return output->format;
}

void drmOutputGetSize(const DrmOutput *output, uint32* width, uint32 *height){
    *width = output->mode.hdisplay;
    *height = output->mode.vdisplay;
}

void drmOutputGetRefreshRate(const DrmOutput* output, uint32* fps){
    *fps = output->mode.vrefresh;
}

uint32 drmOutputGetFramebufferId(const DrmOutput* output){
    return output->frontBuffer.id;
}

uint32 drmOutputGetBackBufferId(const DrmOutput* output){
    return output->backBuffer.id;
}

uint64 drmOutputGetDeviceId(const DrmOutput* output){
    struct stat st;

    if (fstat(output->fd, &st) == 0) {
        dev_t drmDevice = st.st_rdev;
        return drmDevice;
    }else{
        return (uint32)-1;
    }
}