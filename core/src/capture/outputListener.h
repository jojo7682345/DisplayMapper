#pragma once
#include <AvUtils/avTypes.h>


typedef struct Output {
    const char* name;
    uint32 width;
    uint32 height;
    uint32 fps;
    struct wl_output* output;

    uint32 nameIdx;
    bool32 complete;
} Output;

typedef struct OutputList {
    Output* outputs;
    uint32 capacity;
    uint32 count;
} OutputList;

Output* addOutput(OutputList* list, struct wl_output* output);
extern const struct wl_output_listener* outputListenerPtr;
