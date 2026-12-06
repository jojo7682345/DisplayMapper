#include "screenCaputre.h"
#include <vulkan/vulkan_core.h>
#include <wayland-client.h>
#include <wayland-client-protocol.h>
#include "ext-image-copy-capture-v1.h"
#include "ext-image-capture-source-v1.h"
#include "linux-dmabuf-v1.h"
#include "outputListener.h"
#include "wayland/connection.h"

#include <AvUtils/avMemory.h>
#define _GNU_SOURCE
#define __USE_GNU
#include <sys/mman.h>
#include <linux/memfd.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

#include <sys/sysmacros.h>
#include <wayland-util.h>

#include "logging.h"

struct CaptureSource {
    uint32 width;
    uint32 height;
    uint32 refreshrate;
};

typedef struct DmaFormat {
    uint32 format;
    uint32 modifierCount;
    uint64* modifiers;
} DmaFormat;

typedef struct ShmBuffer {
    struct wl_buffer* buffer;
    void* data;

    uint32 size;
    uint32 width;
    uint32 height;
    uint32 stride;
    uint32 format;
} ShmBuffer;

typedef struct BufferRequirements {
    uint32 deviceCount;
    uint64* devices; // gpu devices for gpu things
    uint32 shmFormatCount;
    uint32* shmFormats;
    uint32 dmaFormatCount;
    DmaFormat* dmaFormats;
    uint32 width;
    uint32 height;
    bool32 complete;
} BufferRequirements;

struct ScreenCapture {
    Connection* connection;

    struct ext_output_image_capture_source_manager_v1* sourceManager;
    struct ext_image_copy_capture_manager_v1* captureManager;
    struct zwp_linux_dmabuf_v1* dmabuf;

    struct ext_image_capture_source_v1* source;
    struct ext_image_copy_capture_session_v1* session;

    bool32 globalsReady;

    struct wl_output* output;

    OutputList list;

    BufferRequirements requirements;

    struct wl_shm* shm;
    uint32 shmName;

    ShmBuffer sharedBuffer;


    uint32 damageAreaCount;
    VkRect2D damageAreas[32];
    uint32 transform;
    bool32 ready;
    bool32 failed;


    // uint32 format;
    // uint64 modifier;

    // bool32 hasFormat;
    // bool32 constraintsReady;
    // bool32 frameReady;
    // bool32 frameFailed;

    uint32 sourceManagerName;
    uint32 captureManagerName;
    uint32 dmabufName;
    uint32 outputName;
};

bool32 createShmBuffer(
    ScreenCapture capture,
    ShmBuffer* shm,
    uint32 width,
    uint32 height,
    uint32 format
) {
    memset(shm, 0, sizeof(*shm));

    shm->width = width;
    shm->height = height;
    shm->stride = width * 4;
    shm->format = format;
    shm->size = shm->stride * height;

    int fd = memfd_create("displayMapper-capture", MFD_CLOEXEC);
    if (fd < 0)
        return false;

    if (ftruncate(fd, shm->size) < 0) {
        close(fd);
        return false;
    }

    shm->data = mmap(
        NULL,
        shm->size,
        PROT_READ | PROT_WRITE,
        MAP_SHARED,
        fd,
        0
    );

    if (shm->data == MAP_FAILED) {
        shm->data = NULL;
        close(fd);
        return false;
    }

    struct wl_shm_pool* pool = wl_shm_create_pool(
        capture->shm,
        fd,
        shm->size
    );

    close(fd);

    if (!pool) {
        munmap(shm->data, shm->size);
        shm->data = NULL;
        return false;
    }

    shm->buffer = wl_shm_pool_create_buffer(
        pool,
        0,
        width,
        height,
        shm->stride,
        format
    );

    wl_shm_pool_destroy(pool);

    if (!shm->buffer) {
        munmap(shm->data, shm->size);
        shm->data = NULL;
        return false;
    }

    return true;
}


void captureGlobal(
    void* data,
    struct wl_registry* registry,
    uint32 name,
    const char* interface,
    uint32 version
) {
    ScreenCapture capture = data;

    if (strcmp(
            interface,
            ext_output_image_capture_source_manager_v1_interface.name
        ) == 0) {

        capture->sourceManager =
            wl_registry_bind(
                registry,
                name,
                &ext_output_image_capture_source_manager_v1_interface,
                1
            );
        capture->sourceManagerName = name;
    } else if (strcmp(
            interface,
            ext_image_copy_capture_manager_v1_interface.name
        ) == 0) {

        capture->captureManager =
            wl_registry_bind(
                registry,
                name,
                &ext_image_copy_capture_manager_v1_interface,
                1
            );
        capture->captureManagerName = name;
    } else if (strcmp(
            interface,
            zwp_linux_dmabuf_v1_interface.name
        ) == 0) {

        uint32_t bindVersion = version < 5 ? version : 5;

        capture->dmabuf =
            wl_registry_bind(
                registry,
                name,
                &zwp_linux_dmabuf_v1_interface,
                bindVersion
            );
        capture->dmabufName = name;
    }else if (strcmp(interface, wl_output_interface.name) == 0) {
        uint32_t bindVersion = version < 4 ? version : 4;

        struct wl_output* output = wl_registry_bind(
            registry,
            name,
            &wl_output_interface,
            bindVersion
        );
        Output* o = addOutput(&capture->list, output);
        o->nameIdx = name;        
        wl_output_add_listener(output, outputListenerPtr, &capture->list);
    }else if (strcmp(interface, wl_shm_interface.name) == 0) {
        capture->shm = wl_registry_bind(
            registry,
            name,
            &wl_shm_interface,
            1
        );

        capture->shmName = name;
    }

    capture->globalsReady =
        capture->sourceManager != NULL &&
        capture->captureManager != NULL &&
        capture->dmabuf != NULL &&
        capture->shm != NULL;
}

void captureGlobalRemove(
    void* data,
    uint32_t name
) {
    ScreenCapture capture = data;

    if (name == capture->sourceManagerName)
        capture->sourceManager = NULL;

    if (name == capture->captureManagerName)
        capture->captureManager = NULL;

    if (name == capture->dmabufName)
        capture->dmabuf = NULL;
    
    for(uint32 i = 0; i < capture->list.count; i++){
        Output* output = &capture->list.outputs[i];
        if(name == output->nameIdx){
            avFree((void*)output->name);
            wl_output_destroy(output->output);
        }
    }
    if(name == capture->outputName){
        capture->output = NULL;
        //TODO: do something, the virtual monitor was removed
    }

}

ScreenCapture screenCaptureInit(Connection* connection){

    ScreenCapture capture = avAllocate(sizeof(struct ScreenCapture), "");
    memset(capture, 0, sizeof(*capture));
    capture->connection = connection;
    if(!connectionAddGlobalListener(connection, (GlobalCallback)captureGlobal, captureGlobalRemove, capture)){
        avError("Failed to add listener");
        avFree(capture);
        return NULL;
    }

    return capture;
}

void screenCaptureCleanup(ScreenCapture capture){
    if (!capture)
        return;

    if (capture->session)
        ext_image_copy_capture_session_v1_destroy(capture->session);

    
    if(capture->list.outputs || capture->list.capacity){
        avDebug("Freed outputs");
        for (uint32 i = 0; i < capture->list.count; i++) {
            Output* output = &capture->list.outputs[i];
            if(output->output) wl_output_destroy(output->output);
            free((void*)output->name);

            avMemset(output, 0, sizeof(Output));
            uint32 last = --capture->list.count;
            if(last != i) avMemcpy(&capture->list.outputs[i], &capture->list.outputs[last], sizeof(Output)); // swap with last and decrement count
        }


        avFree(capture->list.outputs);
    }

    if (capture->source)
        ext_image_capture_source_v1_destroy(capture->source);

    if (capture->sourceManager)
        ext_output_image_capture_source_manager_v1_destroy(
            capture->sourceManager
        );

    if (capture->shm)
        wl_shm_destroy(capture->shm);
    if (capture->captureManager)
        ext_image_copy_capture_manager_v1_destroy(
            capture->captureManager
        );

    if (capture->dmabuf)
        zwp_linux_dmabuf_v1_destroy(capture->dmabuf);

    avFree(capture);
}


static void sessionBufferSize(
    void* data,
    struct ext_image_copy_capture_session_v1* session,
    uint32_t width,
    uint32_t height
){
    ScreenCapture capture = data;
    capture->requirements.width = width;
    capture->requirements.height = height;
}

static void sessionShmFormat(void* data, struct ext_image_copy_capture_session_v1* session, uint32 format){
    ScreenCapture capture = data;

    uint32 count = capture->requirements.shmFormatCount;
    capture->requirements.shmFormats = avReallocate(capture->requirements.shmFormats, sizeof(uint32)*(count+1), "");
    capture->requirements.shmFormatCount = count + 1;
    capture->requirements.shmFormats[count] = format;
}

static void sessionDmabufDevice(
    void* data,
    struct ext_image_copy_capture_session_v1* session,
    struct wl_array* device
){
    ScreenCapture capture = data;
    uint32 count = device->size / sizeof(dev_t);
    capture->requirements.devices = avReallocate(capture->requirements.devices, sizeof(uint64)*(capture->requirements.deviceCount + count), "");
    uint32 index = capture->requirements.deviceCount;
    capture->requirements.deviceCount += count;

    dev_t* dev;
    wl_array_for_each(dev, device) {
        capture->requirements.devices[index++] = *dev;
    }
}

static void sessionDmabufFormat(
    void* data,
    struct ext_image_copy_capture_session_v1* session,
    uint32_t format,
    struct wl_array* modifiers
){
    ScreenCapture capture = data;

    uint32 count = capture->requirements.dmaFormatCount;
    capture->requirements.dmaFormats = avReallocate(capture->requirements.dmaFormats, sizeof(DmaFormat)*(count+1), "");
    capture->requirements.dmaFormatCount = count + 1;
    uint32 modifierCount =  modifiers->size/sizeof(uint64);
    capture->requirements.dmaFormats[count] = (DmaFormat) {
        .format = format,
        .modifierCount = modifierCount,
        .modifiers = avAllocate(sizeof(uint64)*modifierCount, ""),
    };
    uint64* modifier;
    uint32 index = 0;
    wl_array_for_each(modifier, modifiers){
        capture->requirements.dmaFormats[count].modifiers[index++] = *modifier;
    }
}

static void sessionDone(
    void* data,
    struct ext_image_copy_capture_session_v1* session
){
    ScreenCapture capture = data;
    capture->requirements.complete = true;
}

static void sessionStopped(
    void* data,
    struct ext_image_copy_capture_session_v1* session
){
    avDebug("Stopped");
    avFatal("Not implemented");
}

static const struct ext_image_copy_capture_session_v1_listener sessionListener = {
    .buffer_size = sessionBufferSize,
    .shm_format = sessionShmFormat,
    .dmabuf_device = sessionDmabufDevice,
    .dmabuf_format = sessionDmabufFormat,
    .done = sessionDone,
    .stopped = sessionStopped,
};

static void cleanupBufferRequirements(ScreenCapture capture){
    if(capture->requirements.devices){
        avFree(capture->requirements.devices);
    }
    if(capture->requirements.shmFormats){
        avFree(capture->requirements.shmFormats);
    }
    if(capture->requirements.dmaFormats){
        for(uint32 i = 0; i < capture->requirements.dmaFormatCount; i++){
            if(capture->requirements.dmaFormats[i].modifiers){
                avFree(capture->requirements.dmaFormats[i].modifiers);
            }
        }
        avFree(capture->requirements.dmaFormats);
    }
}

void frameDamage(void* data, struct ext_image_copy_capture_frame_v1* frame, int32 x, int32 y, int32 width, int32 height){
    ScreenCapture capture = data;
    VkRect2D extent = {
        .extent = {
            .width = width,
            .height = height,
        },
        .offset = {
            .x = x,
            .y = y,
        },
    };
    capture->damageAreas[capture->damageAreaCount++] = extent;
}
void frameFailed(void* data, struct ext_image_copy_capture_frame_v1* frame, uint32 failed){
    ScreenCapture capture = data;
    capture->ready = false;
    capture->failed = true;
    capture->damageAreaCount = 0;
}
void framePresentTime(void* data, struct ext_image_copy_capture_frame_v1* frame, uint32 a, uint32 b, uint32 c){
    
}
void frameReady(void* data, struct ext_image_copy_capture_frame_v1* frame){
    ScreenCapture capture = data;
    capture->ready = true;
}
void frameTransform(void* data, struct ext_image_copy_capture_frame_v1* frame, uint32 transform){
    ScreenCapture capture = data;
    capture->transform = transform;
}

static const struct ext_image_copy_capture_frame_v1_listener frameListener = {
    .damage = frameDamage,
    .failed = frameFailed,
    .presentation_time = framePresentTime,
    .ready = frameReady,
    .transform = frameTransform,
};

bool32 screenCaptureStart(ScreenCapture capture, VirtualMonitor* monitor, uint64 device){
    if(!capture->globalsReady){
        avError("Screen capture globals not ready");
        return false;
    }


    if(capture->list.outputs==NULL){
        avError("No outputs received");
        return false;
    }

    struct wl_output* output = NULL;
    uint32 outputName = -1;
    for(uint32 i = 0; i < capture->list.count; i++){
        Output* o = &capture->list.outputs[i];
        if(o->complete==false) continue;
        if(strcmp(o->name, MONITOR_NAME)==0){
            output = o->output;
            outputName = o->nameIdx;
            break;
        }
    }
    
    if(output==NULL){
        avError("Failed to enumerate created virtual monitor");
        return false;
    }

    capture->output = output;
    capture->outputName = outputName; 


    capture->source = ext_output_image_capture_source_manager_v1_create_source(
        capture->sourceManager,
        capture->output
    );

    if(capture->source == NULL){
        avError("Failed to create image source");
        return false;
    }

    capture->session = ext_image_copy_capture_manager_v1_create_session(
        capture->captureManager,
        capture->source,
        1
    );
    if(capture->session == NULL){
        avError("Failed to create capture session");
        return false;
    }

    ext_image_copy_capture_session_v1_add_listener(
        capture->session,
        &sessionListener,
        capture
    );

    if(!connectionRoundtrip(capture->connection) || !connectionRoundtrip(capture->connection)){
        avError("Failed");
        return false;
    }

    if(!capture->requirements.complete){
        avError("Failed to querry buffer requirements");
        return false;
    }

    bool32 foundSuitableDeviceForDma = false;
    for(uint32 i = 0; i < capture->requirements.deviceCount; i++){
        if(capture->requirements.devices[i] == device){
            foundSuitableDeviceForDma = true;
        }
    }

    if(foundSuitableDeviceForDma){
        avFatal("Not implemented yet");
        return false;
    }

    bool32 foundFormat = false;
    uint32 shmFormat = 0;
    for(uint32 i = 0; i < capture->requirements.shmFormatCount; i++){
        if(capture->requirements.shmFormats[i] == WL_SHM_FORMAT_ARGB8888){
            foundFormat = true;
            shmFormat = WL_SHM_FORMAT_ARGB8888;
            continue;
        }
        if(!foundFormat && capture->requirements.shmFormats[i] == WL_SHM_FORMAT_XRGB8888){
            foundFormat = true;
            shmFormat = WL_SHM_FORMAT_XRGB8888;
            continue;
        }
    }
    if(!foundFormat){
        avError("Failed to find suitable shm buffer format");
        cleanupBufferRequirements(capture);
        return false;
    }

    // use shared memory buffer
    if(!createShmBuffer(capture, &capture->sharedBuffer, capture->requirements.width, capture->requirements.height, shmFormat)){
        avError("Failed to create shm buffer");
        cleanupBufferRequirements(capture);
        return false;
    }
    cleanupBufferRequirements(capture);
    return true;
}

bool32 captureFrame(ScreenCapture capture){
    struct ext_image_copy_capture_frame_v1* frame = ext_image_copy_capture_session_v1_create_frame(
            capture->session
        );

    ext_image_copy_capture_frame_v1_add_listener(
        frame,
        &frameListener,
        capture
    );

    ext_image_copy_capture_frame_v1_attach_buffer(
        frame,
        capture->sharedBuffer.buffer
    );

    ext_image_copy_capture_frame_v1_damage_buffer(
        frame,
        0,
        0,
        capture->sharedBuffer.width,
        capture->sharedBuffer.height
    );

    capture->damageAreaCount = 0;
    capture->transform = 0;
    capture->ready = false;
    capture->failed = false;

    ext_image_copy_capture_frame_v1_capture(frame);
    while (!capture->ready && !capture->failed) {
        if (!connectionUpdate(capture->connection)) {
            avError("Failed to dispatch Wayland events");
            ext_image_copy_capture_frame_v1_destroy(frame);
            return false;
        }
    }
    if(capture->failed){
        avError("Capture failed");
        return false;
    }
    ext_image_copy_capture_frame_v1_destroy(frame);
    return true;
}

uint64 screenCaptureGetSize(ScreenCapture capture){
    return capture->sharedBuffer.width * capture->sharedBuffer.height * 4;
}

void* screenCaptureGetBuffer(ScreenCapture capture){
    return capture->sharedBuffer.data;
}

void screenCaptureStop(ScreenCapture capture){

}