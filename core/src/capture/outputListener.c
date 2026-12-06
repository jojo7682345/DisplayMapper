
#include <wayland-client-protocol.h>
#include <wayland-client.h>
#include "screenCaputre.h"

#include "outputListener.h"
#include <AvUtils/avMemory.h>
#include <string.h>
#include <stdlib.h>

#include "logging.h"
Output* findOutput(OutputList* list, struct wl_output* output){
    for(uint32 i = 0; i < list->count; i++){
        if(list->outputs[i].output == output){
            return list->outputs + i;
        }
    }
    return NULL;
}

Output* addOutput(OutputList* list, struct wl_output* output){
    if(list->count >= list->capacity){
        uint32 newCapacity = list->capacity==0?1:list->capacity*2;
        Output* outputs = avAllocate(sizeof(Output) * newCapacity, "");
        avMemset(outputs, 0, sizeof(Output) * newCapacity);
        if (list->outputs)
            avMemcpy(outputs, list->outputs, sizeof(Output) * list->count);

        avFree(list->outputs);
        list->outputs = outputs;
        list->capacity = newCapacity;
    }
    list->outputs[list->count].output = output;
    return list->outputs + list->count++;
}

void outputDescription(void* data, struct wl_output* output, const char* description){
    OutputList* list = data;
    Output* o;
    if(!(o = findOutput(list, output))){
        o = addOutput(list, output);
    }
}

void outputDone(void* data, struct wl_output* output){
    OutputList* list = data;
    Output* o;
    if(!(o = findOutput(list, output))){
        o = addOutput(list, output);
    }
    o->complete = o->name!=NULL;
}

void outputGeometry(void* data, struct wl_output* output, int32 x, int32 y, int32 width, int32 height, int32 subpixel, const char * make, const char * model, int32 transform){
    OutputList* list = data;
    Output* o;
    if(!(o = findOutput(list, output))){
        o = addOutput(list, output);
    }
}

void outputMode(void* data, struct wl_output* output, uint32 flags, int32 width, int32 height, int32 refreshRate){
    OutputList* list = data;
    Output* o;
    if(!(o = findOutput(list, output))){
        o = addOutput(list, output);
    }
    o->width = width;
    o->height = height;
    o->fps = refreshRate;
}

void outputName(void* data, struct wl_output* output, const char* name){
    OutputList* list = data;
    Output* o;
    if(!(o = findOutput(list, output))){
        o = addOutput(list, output);
    }
    free((void*)o->name);
    o->name = strdup(name);
}

void outputScale(void* data, struct wl_output* output, int32 scale){
    OutputList* list = data;
    Output* o;
    if(!(o = findOutput(list, output))){
        o = addOutput(list, output);
    }
}

const struct wl_output_listener outputListener = {
    .description = outputDescription,
    .done = outputDone,
    .geometry = outputGeometry,
    .mode = outputMode,
    .name = outputName,
    .scale = outputScale,
};
const struct wl_output_listener* outputListenerPtr = &outputListener;