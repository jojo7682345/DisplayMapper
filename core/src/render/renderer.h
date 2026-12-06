#pragma once
#include "application.h"
#include "render/drmOutput.h"
#include "../capture/screenCaputre.h"
#include <AvUtils/avTypes.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_core.h>

typedef struct Version {
    uint8 major;
    uint8 minor;
    uint8 patch;
} Version;

typedef enum RendererFramesInFlight {
    RENDERER_FRAMES_IN_FLIGHT_SINGLE_BUFFER = 1,
    RENDERER_FRAMES_IN_FLIGHT_DOUBLE_BUFFERED = 2,
    RENDERER_FRAMES_IN_FLIGHT_TRIPPLE_BUFFERED = 3,
}RendererFramesInFlight;

typedef struct  RendererConfig {
    const char* appName;
    const char* engineName;
    Version engineVersion;
    Version appVersion;
    bool8 enableValidation;

    RendererFramesInFlight framesInFlight;
    DrmOutput* output;
    ScreenCapture capture;
} RendererConfig;

bool8 rendererStartup(uint64* memoryRequirement, void* state, void* config);
void rendererShutdown(void* state);

bool8 rendererPresent();
void rendererClearImage(float r, float g, float b);

void rendererCopyCapturedImage(ScreenCapture capture);
void rendererTransferCapturedImage(Mat4 projection);
bool8 rendererSwap();
