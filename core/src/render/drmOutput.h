#pragma once 

#include "../wayland/drmLease.h"
#include "vulkan/image.h"


typedef struct DrmOutput DrmOutput;



DrmOutput* drmOutputCreate(struct DrmLease* lease, uint32 connectorId);

void drmOutputDestroy(DrmOutput* output);

int drmOutputGetFd(const DrmOutput* output);
const struct _drmModeModeInfo* drmOutputGetMode(const DrmOutput* output);

uint32 drmOutputGetConnectorId(const DrmOutput* output);

uint32 drmOutputGetCrtcId(const DrmOutput* output);

bool32 drmOutputGetDevice(const DrmOutput* output, uint32* drmMajor, uint32* drmMinor);

uint32 drmOutputGetPlaneId(const DrmOutput* output);

bool32 drmAssignFrameBuffer(DrmOutput* output, DrmImage* front, DrmImage* back, uint32 format);
void drmReleaseFrameBuffers(DrmOutput* output);

uint32 drmOutputGetFormat(const DrmOutput* output);

void drmOutputGetSize(const DrmOutput* output, uint32* width, uint32* height);
void drmOutputGetRefreshRate(const DrmOutput* output, uint32* fps);

uint32 drmOutputGetFramebufferId(const DrmOutput* output);
uint32 drmOutputGetBackBufferId(const DrmOutput* output);

uint64 drmOutputGetDeviceId(const DrmOutput* output);