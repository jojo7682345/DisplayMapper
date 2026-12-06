#include "capture/screenCaputre.h"
#include "wayland/connection.h"
#include "wayland/drmLease.h"
#include "render/drmOutput.h"
#include "capture/screenCaputre.h"
#include "render/renderer.h"
#include "hyprland/monitors.h"
#include <AvUtils/avTypes.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <logging.h>
#include <signal.h>
#include "application.h"

#include <AvUtils/avMemory.h>
#include <drm_fourcc.h>
#include <math.h>

ProjectionConfig calib = {
        .surfaceWidth = 0.48f,
        .surfaceHeight = 0.27f,
        .angle = 0.0f,
        .x = 0.0f,
        .y = 0.0f,
        .z = 0.5f,
        .running = true,
    };
void intHandler(int dummy) {
    calib.running = false;
}


int runProgram(){
    int ret = EXIT_SUCCESS;
    Connection connection = {0};
    void* rendererState = NULL;
    DrmLeaseList* list = NULL;
    ScreenCapture capture = NULL;
    struct DrmLease* lease = NULL;
    DrmOutput* output = NULL;
    VirtualMonitor* monitor = NULL;

    uint32 width = 0;
    uint32 height = 0;
    uint32 fps = 0;

    CalibrationInput calibrationInput = {0};

    

    if(!createCalibrationInput(&calibrationInput))
        return EXIT_FAILURE;


    if(!connectWayland(&connection)){
        avError("Failed to connect to wayland");
        ret = EXIT_FAILURE;
        goto cleanup;
    }

    list = discoverDrmLeases(&connection);
    capture = screenCaptureInit(&connection);
    if(capture == NULL){
        avError("Failed to initialize screen capture");
        ret = EXIT_FAILURE;
        goto cleanup;
    }   
    if(list == NULL){
        avError("Failed to start discovery");
        ret = EXIT_FAILURE;
        goto cleanup;
    }
    if(!connectionRoundtrip(&connection) || !connectionRoundtrip(&connection)){
        avError("Failed");
        ret = EXIT_FAILURE;
        goto cleanup;
    }

    list = drmListDiscoveryComplete(list);
    if (!list) {
        ret = EXIT_FAILURE;
        goto cleanup;
    }
    const DrmLeaseDevice* selectedDevice = NULL;
    const DrmLeaseConnector* selectedConnector = NULL;

    for (size_t i = 0; i < drmLeaseDeviceCount(list); i++) {
        const DrmLeaseDevice* device = drmLeaseDeviceAt(list, i);

        if (!drmLeaseDeviceAvailable(device))
            continue;

        for (size_t j = 0; j < drmLeaseConnectorCount(device); j++) {
            const DrmLeaseConnector* connector =
                drmLeaseConnectorAt(device, j);

            if (!drmLeaseConnectorAvailable(connector))
                continue;

            selectedDevice = device;
            selectedConnector = connector;
            break;
        }

        if (selectedDevice)
            break;
    }

    if(selectedDevice==NULL || selectedConnector == NULL){
        avError("Failed to find suitable drm lease device and connector");
        ret = EXIT_FAILURE;
        goto cleanup;
    }

   lease = createDrmLease(selectedDevice, selectedConnector);
    if (!lease) {
        avError("Failed to create drm lease");
        ret = EXIT_FAILURE;
        goto cleanup;
    }
    
    avInfo("Succesfully created drmLease");

    output = drmOutputCreate(lease, drmLeaseConnectorGetId(selectedConnector));
    if(!output){
        avError("Failed to create drm output");
        ret = EXIT_FAILURE;
        goto cleanup;
    }

    avInfo("Succesfully created drmOutput");


    drmOutputGetSize(output, &width, &height);
    drmOutputGetRefreshRate(output, &fps);

    //TODO: maybe get scale and position from hyprland windowrule
    monitor = createVirtualMonitor(width, height, fps, "auto-left", "1.0");
    if(monitor==NULL){
        avError("Failed to create virtual monitor");
        ret = EXIT_FAILURE;
        goto cleanup;
    }

    // discover monitor
    if(!connectionRoundtrip(&connection) || !connectionRoundtrip(&connection)){
        avError("Failed");
        ret = EXIT_FAILURE;
        goto cleanup;
    }

    if(!screenCaptureStart(capture, monitor, drmOutputGetDeviceId(output))){
        avError("Failed to start screen capture");
        ret = EXIT_FAILURE;
        goto cleanup;
    }


    uint64 memoryRequirement = 0;
    RendererConfig config = {
        .appName = "displayMapper",
        .appVersion = {.major = 0, .minor = 1, .patch = 0},
        .engineName = "displayMapper",
        .engineVersion = {.major = 0, .minor = 1, .patch = 0},
        .enableValidation = false,
        .framesInFlight = 2,
        .output = output,
        .capture = capture,
    };
    if(!rendererStartup(&memoryRequirement, NULL, &config)){
        avError("Failed to start renderer");
        ret = EXIT_FAILURE;
        goto cleanup;
    }
    rendererState = avAllocate(memoryRequirement, "");
    if(!rendererStartup(&memoryRequirement, rendererState, &config)){
        avError("Failed to start renderer");
        ret = EXIT_FAILURE;
        goto cleanup;
    }

    rendererClearImage(1.0, 1.0, 0.0);
    rendererPresent();

    signal(SIGINT, intHandler);
    vec3 points[4];
    Mat4 projection;
    
    
    while(calib.running){

        //3.18198f
        if(!captureFrame(capture)) break;
        processCalibrationInput(&calibrationInput, &calib);
        
        constructProjectionMat(width, height, calib.surfaceWidth, calib.surfaceHeight, calib.angle, calib.z, calib.y, calib.x, &projection);
        rendererCopyCapturedImage(capture);
        rendererTransferCapturedImage(projection);
        rendererSwap();
    }

cleanup:
    if(rendererState) {
        rendererShutdown(rendererState);
        avFree(rendererState);
    }
    if(capture) screenCaptureCleanup(capture);
    if(monitor) destroyVirtualMonitor(monitor);
    if(output) drmOutputDestroy(output);
    if(lease) destroyDrmLease(lease);
    if(list) destroyDrmLeaseList(list);
    if(connection.display) disconnectWayland(&connection);
    destroyCalibrationInput(&calibrationInput);
    return ret;
}

int main(void) {

    AvLogConfig logConfig = {0};
    logConfig.queueSize = 4096;
    logConfig.assertLevel = AV_ASSERT_LEVEL_NORMAL;
    logConfig.level = AV_LOG_LEVEL_INFO;
    logConfig.useColors = true;
    avLogInit(&logConfig);
    avLogAddSink(avLogConsoleSink, NULL);


    int ret = runProgram();
    avInfo("Exited with code: %i", ret);

    avLogShutdown();
    return ret;

}