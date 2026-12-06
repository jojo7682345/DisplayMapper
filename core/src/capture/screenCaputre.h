#pragma once
#include "../wayland/connection.h"
#include "../hyprland/monitors.h"

typedef struct ScreenCapture* ScreenCapture;
ScreenCapture screenCaptureInit(Connection* connection);

bool32 screenCaptureStart(ScreenCapture capture, VirtualMonitor* monitor, uint64 device);

// void screenCaptureStop(ScreenCapture capture);

bool32 captureFrame(ScreenCapture capture);

void screenCaptureCleanup(ScreenCapture capture);

uint64 screenCaptureGetSize(ScreenCapture capture);
void* screenCaptureGetBuffer(ScreenCapture capture);