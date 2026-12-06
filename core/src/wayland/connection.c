#include <AvUtils/avTypes.h>
#include <AvUtils/avString.h>
#include <wayland-client-core.h>

#include "connection.h"
#include <stdio.h>
#include <wayland-client-protocol.h>
#include <wayland-client.h>


#include "logging.h"



static void registryGlobal(
    void* data,
    struct wl_registry* registry,
    uint32_t name,
    const char* interface,
    uint32_t version
) {
    Connection* connection = data;

    for (uint32_t i = 0; i < connection->listenerCount; i++) {
        GlobalListener* listener = &connection->listeners[i];

        listener->global(
            listener->data,
            registry,
            name,
            interface,
            version
        );
    }
}

static void registryGlobalRemove(
    void* data,
    struct wl_registry* registry,
    uint32_t name
) {
    Connection* connection = data;

    for (uint32_t i = 0; i < connection->listenerCount; i++) {
        GlobalListener* listener = &connection->listeners[i];

        if (listener->globalRemove)
            listener->globalRemove(listener->data, name);
    }
}

static void closeConnection(Connection *app) {

    if (app->registry) {
        wl_registry_destroy(app->registry);
    }

    if (app->display) {
        wl_display_disconnect(app->display);
    }
}

static const struct wl_registry_listener registryListener = {
    .global = registryGlobal,
    .global_remove = registryGlobalRemove,
};



bool8 connectWayland(Connection* connection){
    if(connection==NULL) return false;
    connection->display = wl_display_connect(NULL);
    if(!connection->display){
        avError("Failed to connect to Wayland display.");
        return false;
    }

    connection->registry = wl_display_get_registry(connection->display);
    if(!connection->registry){
        avError("Failed to obtain Wayland registry.");
        closeConnection(connection);
        return false;
    }

    if (wl_registry_add_listener(connection->registry, &registryListener, connection) < 0) {
        avError("Failed to add listener");
        closeConnection(connection);
        return false;
    }
    
    return true;
}

bool32 connectionRoundtrip(Connection* connection){
    if (wl_display_roundtrip(connection->display) < 0) {
        avError("Wayland communication failed.");
        return false;
    }
    return true;
}

bool32 connectionUpdate(Connection* connection){
    if (!connectionFlush(connection))
        return false;

    if (wl_display_dispatch(connection->display) < 0) {
        avError("Wayland communication failed.");
        return false;
    }

    return true;
}

bool32 connectionFlush(Connection* connection){
    if(wl_display_flush(connection->display) < 0){
        avError("Wayland communication failed");
        return false;
    }
    return true;
}

void disconnectWayland(Connection* connection){
    closeConnection(connection);
}


bool32 connectionAddGlobalListener(
    Connection* connection,
    GlobalCallback global,
    GlobalRemoveCallback globalRemove,
    void* data
){
    if(connection->listenerCount >= MAX_LISTENERS) return false;
    uint32 index = connection->listenerCount++;
    connection->listeners[index].data = data;
    connection->listeners[index].global = global;
    connection->listeners[index].globalRemove = globalRemove;
    return true;
}