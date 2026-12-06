#pragma once
#include "application.h"
#include "renderer.h"
#include <AvUtils/avTypes.h>


typedef struct PipelinePushConstants {
    Mat4 projection;
    uint32 width;
    uint32 height;
} PipelinePushConstants;

bool32 createPipeline();