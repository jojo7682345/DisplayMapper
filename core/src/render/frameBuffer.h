#pragma once
#include "drmOutput.h"

typedef struct FrameBuffer FrameBuffer;

FrameBuffer* createFrameBuffer(DrmOutput* output);

void destroyFrameBuffer(FrameBuffer* buffer);

void frameBufferFill(FrameBuffer* buffer, uint32_t color);

int frameBufferPresent(FrameBuffer* buffer, DrmOutput* output);