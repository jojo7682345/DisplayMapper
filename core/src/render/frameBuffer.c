#include "frameBuffer.h"

#include <xf86drm.h>
#include <xf86drmMode.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

#include <AvUtils/avMemory.h>

#include <drm_fourcc.h>
#include <stdint.h>

#include "logging.h"

struct FrameBuffer {
    int fd;

    uint32_t handle;
    uint32_t framebufferId;

    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint64_t size;

    void* mapping;
};

FrameBuffer* createFrameBuffer(DrmOutput* output) {
    if (!output)
        return NULL;

    int fd = drmOutputGetFd(output);

    if (fd < 0)
        return NULL;

    const drmModeModeInfo* mode = drmOutputGetMode(output);

    if (!mode)
        return NULL;

    FrameBuffer* buffer = avAllocate(sizeof(FrameBuffer), "");

    if (!buffer)
        return NULL;

    memset(buffer, 0, sizeof(FrameBuffer));

    buffer->fd = fd;
    buffer->width = mode->hdisplay;
    buffer->height = mode->vdisplay;

    // Allocate dumb buffer.
    struct drm_mode_create_dumb create = {
        .width = buffer->width,
        .height = buffer->height,
        .bpp = 32
    };

    if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &create) < 0) {
        fprintf(stderr, "Failed to create dumb buffer: %s\n",
            strerror(errno));
        goto error;
    }

    buffer->handle = create.handle;
    buffer->pitch = create.pitch;
    buffer->size = create.size;

    // Map dumb buffer into userspace.
    struct drm_mode_map_dumb map = {
        .handle = buffer->handle
    };

    if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map) < 0) {
        fprintf(stderr, "Failed to map dumb buffer: %s\n",
            strerror(errno));
        goto error;
    }

    buffer->mapping = mmap(
        NULL,
        buffer->size,
        PROT_READ | PROT_WRITE,
        MAP_SHARED,
        fd,
        map.offset
    );

    if (buffer->mapping == MAP_FAILED) {
        buffer->mapping = NULL;
        avError("mmap failed: %s", strerror(errno));
        goto error;
    }

    // Register buffer as a DRM framebuffer.
    uint32_t handles[4] = {
        buffer->handle, 0, 0, 0
    };

    uint32_t pitches[4] = {
        buffer->pitch, 0, 0, 0
    };

    uint32_t offsets[4] = {
        0, 0, 0, 0
    };

    if (drmModeAddFB2(
        fd,
        buffer->width,
        buffer->height,
        DRM_FORMAT_XRGB8888,
        handles,
        pitches,
        offsets,
        &buffer->framebufferId,
        0
    ) != 0) {
        fprintf(stderr, "Failed to create DRM framebuffer: %s\n",
            strerror(errno));
        goto error;
    }

    return buffer;

error:
    destroyFrameBuffer(buffer);
    return NULL;
}

void destroyFrameBuffer(FrameBuffer* buffer) {
    if (!buffer)
        return;

    if (buffer->framebufferId)
        drmModeRmFB(buffer->fd, buffer->framebufferId);

    if (buffer->mapping)
        munmap(buffer->mapping, buffer->size);

    if (buffer->handle) {
        struct drm_mode_destroy_dumb destroy = {
            .handle = buffer->handle
        };

        drmIoctl(buffer->fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
    }

    avFree(buffer);
}

void frameBufferFill(FrameBuffer* buffer, uint32_t color) {
    uint32_t* pixels = buffer->mapping;

    for (uint32_t y = 0; y < buffer->height; y++) {
        for (uint32_t x = 0; x < buffer->width; x++) {
            pixels[y * (buffer->pitch / 4) + x] = color;
        }
    }
}

int frameBufferPresent(FrameBuffer* buffer, DrmOutput* output) {
    if (!buffer || !output)
        return 0;

    uint32_t connectorId = drmOutputGetConnectorId(output);

    return drmModeSetCrtc(
        drmOutputGetFd(output),
        drmOutputGetCrtcId(output),
        buffer->framebufferId,
        0,
        0,
        &connectorId,
        1,
        (drmModeModeInfoPtr) drmOutputGetMode(output)
    ) == 0;
}