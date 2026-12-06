#include "monitors.h"
#include "ipc.h"
#include <stdio.h>
#include <AvUtils/avMemory.h>
#include <string.h>
#include "logging.h"

typedef struct VirtualMonitor{
    char name[256];
    uint32 width;
    uint32 height;
    uint32 fps;
} VirtualMonitor;


// int main(void) {
//     char response[256];

//     // 1. Create a headless output named "HEADLESS-C" (name is optional)
//     if (send_hyprland_ipc("output create headless HEADLESS-C", response, sizeof(response)) == 0) {
//         avError("Create output response: %s", response);
//     }

//     // 2. (Optional) Configure resolution, refresh rate, position, and scale
//     if (send_hyprland_ipc("keyword monitor HEADLESS-C,1920x1080@60,auto,1", response, sizeof(response)) == 0) {
//         avError("Configure monitor response: %s", response);
//     }

//     // To remove it later, send: "output remove HEADLESS-C"
//     return 0;
// }

VirtualMonitor* createVirtualMonitor(uint32 width, uint32 height, uint32 fps, const char* position, const char* scale){
    char name[256] = MONITOR_NAME;
    char response[256];
    if(sendHyrplandCommand("output create headless " MONITOR_NAME, response, sizeof(response))){
        avInfo("Create output response: %s", response);
    }else if(strcmp(response, "Name already taken")==0){

    }else{
        avError("Failed to create virtual monitor");
        return NULL;
    }
    char resizeCommand[512];
    snprintf(
        resizeCommand,
        sizeof(resizeCommand),
        "eval hl.monitor({ output = \"" MONITOR_NAME
        "\", mode = \"%ux%u@%u\", position = \"%s\", scale = %s })",
        width, height, fps, position, scale
    );
    resizeCommand[sizeof(resizeCommand)-1] = 0;
    if(sendHyrplandCommand(resizeCommand, response, sizeof(response))){
        avInfo("Configure monitor response: %s", response);
    }else{
        fprintf(stderr, "Failed to configure virtual monitor");
        if(sendHyrplandCommand("output remove " MONITOR_NAME, response, sizeof(response))){
            avError("Removing monitor response: %s\n", response);
        }else{
            avError("Removing monitor failed, please run \'output remove " MONITOR_NAME "\'");
            return NULL;
        }
        return NULL;
    }

    VirtualMonitor* monitor = avAllocate(sizeof(VirtualMonitor), "");
    if(monitor==NULL){
        avError("OOM");
        if(sendHyrplandCommand("output remove " MONITOR_NAME, response, sizeof(response))){
            avInfo("Removing monitor response: %s", response);
        }else{
            avError("Removing monitor failed, please run \'output remove " MONITOR_NAME "\'");
            return NULL;
        }
        return NULL;
    }
    avMemcpy(monitor->name, &MONITOR_NAME, sizeof(MONITOR_NAME));
    monitor->fps = fps;
    monitor->width = width;
    monitor->height = height;
    return monitor;

}
void destroyVirtualMonitor(VirtualMonitor* monitor){
    char response[256];
    if(monitor==NULL) return;
    if(sendHyrplandCommand("output remove " MONITOR_NAME, response, sizeof(response))){
        avInfo("Removing monitor response: %s", response);
    }else{
        avError("Removing monitor failed, please run \'output remove " MONITOR_NAME "\'");
        return;
    }
    avFree(monitor);
}