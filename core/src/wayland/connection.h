#pragma once
#include <AvUtils/avTypes.h>


typedef void (*GlobalCallback)(
    void* data,
    void* registry,
    uint32 name,
    const char* interface,
    uint32 version
);

typedef void (*GlobalRemoveCallback)(
    void* data,
    uint32 name
);

typedef struct {
    GlobalCallback global;
    GlobalRemoveCallback globalRemove;
    void* data;
} GlobalListener;

#define MAX_LISTENERS 3
typedef struct Connection {
    struct wl_display *display;
    struct wl_registry *registry;
    uint32 listenerCount;
    GlobalListener listeners[MAX_LISTENERS];
} Connection;

bool8 connectWayland(Connection* connection);
void disconnectWayland(Connection* connection);


bool32 connectionAddGlobalListener(
    Connection* connection,
    GlobalCallback global,
    GlobalRemoveCallback globalRemove,
    void* data
);
bool32 connectionRoundtrip(Connection* connection);
bool32 connectionUpdate(Connection* connection);
bool32 connectionFlush(Connection* connection);