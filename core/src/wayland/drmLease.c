
#include "drmLease.h"

#include <wayland-client.h>
#include <wayland-client-protocol.h>
#include "drm-lease-v1-client-protocol.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>

#include "logging.h"

struct DrmLeaseConnector {
    struct wp_drm_lease_connector_v1* proxy;

    char* name;
    char* description;
    uint32_t connectorId;

    int hasName;
    int hasDescription;
    int hasConnectorId;
    int done;
    int available;
};

struct DrmLeaseDevice {
    Connection* connection;
    struct DrmLeaseList* list;

    struct wp_drm_lease_device_v1* proxy;
    uint32_t globalName;

    int drmFd;
    int done;
    int available;

    size_t connectorCount;
    DrmLeaseConnector** connectors;
};

struct DrmLeaseList {
    Connection* connection;

    size_t deviceCount;
    DrmLeaseDevice** devices;

    int discovering;
    int failed;
};


/* ---------------------------------------------------------
 * Array helpers
 * --------------------------------------------------------- */

static int appendPointer(
    void*** array,
    size_t* count,
    void* element
) {
    void** newArray = realloc(
        *array,
        sizeof(void*) * (*count + 1)
    );

    if (!newArray)
        return 0;

    newArray[*count] = element;

    *array = newArray;
    (*count)++;

    return 1;
}


/* ---------------------------------------------------------
 * Connector events
 * --------------------------------------------------------- */

static void connectorName(
    void* data,
    struct wp_drm_lease_connector_v1* proxy,
    const char* name
) {
    DrmLeaseConnector* connector = data;

    char* copy = strdup(name);
    if (!copy)
        return;

    free(connector->name);
    connector->name = copy;
    connector->hasName = 1;
}

static void connectorDescription(
    void* data,
    struct wp_drm_lease_connector_v1* proxy,
    const char* description
) {
    DrmLeaseConnector* connector = data;

    char* copy = strdup(description);
    if (!copy)
        return;

    free(connector->description);
    connector->description = copy;
    connector->hasDescription = 1;
}

static void connectorId(
    void* data,
    struct wp_drm_lease_connector_v1* proxy,
    uint32_t id
) {
    DrmLeaseConnector* connector = data;

    connector->connectorId = id;
    connector->hasConnectorId = 1;
}

static void connectorDone(
    void* data,
    struct wp_drm_lease_connector_v1* proxy
) {
    DrmLeaseConnector* connector = data;
    connector->done = 1;
}

static void connectorWithdrawn(
    void* data,
    struct wp_drm_lease_connector_v1* proxy
) {
    DrmLeaseConnector* connector = data;
    connector->available = 0;
}

static const struct wp_drm_lease_connector_v1_listener connectorListener = {
    .name = connectorName,
    .description = connectorDescription,
    .connector_id = connectorId,
    .done = connectorDone,
    .withdrawn = connectorWithdrawn,
};


/* ---------------------------------------------------------
 * Device events
 * --------------------------------------------------------- */

static void deviceDrmFd(
    void* data,
    struct wp_drm_lease_device_v1* proxy,
    int32_t fd
) {
    DrmLeaseDevice* device = data;

    if (device->drmFd >= 0)
        close(device->drmFd);

    device->drmFd = fd;
}

static void deviceConnector(
    void* data,
    struct wp_drm_lease_device_v1* proxy,
    struct wp_drm_lease_connector_v1* connectorProxy
) {
    DrmLeaseDevice* device = data;

    DrmLeaseConnector* connector = calloc(1, sizeof(*connector));
    if (!connector) {
        wp_drm_lease_connector_v1_destroy(connectorProxy);
        device->list->failed = 1;
        return;
    }

    connector->proxy = connectorProxy;
    connector->available = 1;

    if (wp_drm_lease_connector_v1_add_listener(
            connectorProxy,
            &connectorListener,
            connector
        ) < 0) {
        wp_drm_lease_connector_v1_destroy(connectorProxy);
        free(connector);
        device->list->failed = 1;
        return;
    }

    if (!appendPointer(
            (void***)&device->connectors,
            &device->connectorCount,
            connector
        )) {
        wp_drm_lease_connector_v1_destroy(connectorProxy);
        free(connector);
        device->list->failed = 1;
    }
}

static void deviceDone(
    void* data,
    struct wp_drm_lease_device_v1* proxy
) {
    DrmLeaseDevice* device = data;
    device->done = 1;
}

static void deviceReleased(
    void* data,
    struct wp_drm_lease_device_v1* proxy
) {
    DrmLeaseDevice* device = data;
    device->available = 0;
}

static const struct wp_drm_lease_device_v1_listener deviceListener = {
    .drm_fd = deviceDrmFd,
    .connector = deviceConnector,
    .done = deviceDone,
    .released = deviceReleased,
};


/* ---------------------------------------------------------
 * Registry events
 * --------------------------------------------------------- */

void registryGlobal(
    void* data,
    struct wl_registry* registry,
    uint32 name,
    const char* interface,
    uint32 version
) {
    DrmLeaseList* list = data;

    if (!list->discovering)
        return;

    if (strcmp(interface, wp_drm_lease_device_v1_interface.name) != 0)
        return;

    if (version < 1)
        return;

    DrmLeaseDevice* device = calloc(1, sizeof(*device));
    if (!device) {
        list->failed = 1;
        return;
    }

    device->connection = list->connection;
    device->globalName = name;
    device->drmFd = -1;
    device->available = 1;
    device->list = list;

    device->proxy = wl_registry_bind(
        registry,
        name,
        &wp_drm_lease_device_v1_interface,
        1
    );

    if (!device->proxy) {
        free(device);
        list->failed = 1;
        return;
    }

    if (wp_drm_lease_device_v1_add_listener(
            device->proxy,
            &deviceListener,
            device
        ) < 0) {
        wp_drm_lease_device_v1_destroy(device->proxy);
        free(device);
        list->failed = 1;
        return;
    }

    if (!appendPointer(
            (void***)&list->devices,
            &list->deviceCount,
            device
        )) {
        wp_drm_lease_device_v1_destroy(device->proxy);
        free(device);
        list->failed = 1;
    }
}

void registryGlobalRemove(
    void* data,
    uint32_t name
) {
    DrmLeaseList* list = data;

    if (!list->discovering)
        return;

    for (size_t i = 0; i < list->deviceCount; i++) {
        DrmLeaseDevice* device = list->devices[i];

        if (device->globalName == name)
            device->available = 0;
    }
}



/* ---------------------------------------------------------
 * Public API
 * --------------------------------------------------------- */

DrmLeaseList* discoverDrmLeases(Connection* connection) {
    if (!connection || !connection->display || !connection->registry)
        return NULL;

    DrmLeaseList* list = calloc(1, sizeof(*list));
    if (!list)
        return NULL;

    list->connection = connection;
    list->discovering = 1;

    if (!connectionAddGlobalListener(
            connection,
            (GlobalCallback)registryGlobal,
            registryGlobalRemove,
            list
        )) {
        destroyDrmLeaseList(list);
        return NULL;
    }

    return list;
}

DrmLeaseList* drmListDiscoveryComplete(DrmLeaseList* list){

    list->discovering = 0;

    if (list->failed) {
        destroyDrmLeaseList(list);
        return NULL;
    }

    return list;
}

void destroyDrmLeaseList(DrmLeaseList* list) {
    if (!list)
        return;

    for (size_t i = 0; i < list->deviceCount; i++) {
        DrmLeaseDevice* device = list->devices[i];

        for (size_t j = 0; j < device->connectorCount; j++) {
            DrmLeaseConnector* connector = device->connectors[j];

            if (connector->proxy)
                wp_drm_lease_connector_v1_destroy(connector->proxy);

            free(connector->name);
            free(connector->description);
            free(connector);
        }

        free(device->connectors);

        if (device->proxy)
            wp_drm_lease_device_v1_destroy(device->proxy);

        if (device->drmFd >= 0)
            close(device->drmFd);

        free(device);
    }

    free(list->devices);
    free(list);
}


/* ---------------------------------------------------------
 * Accessors
 * --------------------------------------------------------- */

size_t drmLeaseDeviceCount(const DrmLeaseList* list) {
    return list ? list->deviceCount : 0;
}

const DrmLeaseDevice* drmLeaseDeviceAt(
    const DrmLeaseList* list,
    size_t index
) {
    if (!list || index >= list->deviceCount)
        return NULL;

    return list->devices[index];
}

int drmLeaseDeviceAvailable(const DrmLeaseDevice* device) {
    return device && device->available;
}

int drmLeaseDeviceFd(const DrmLeaseDevice* device) {
    return device ? device->drmFd : -1;
}

size_t drmLeaseConnectorCount(const DrmLeaseDevice* device) {
    return device ? device->connectorCount : 0;
}

const DrmLeaseConnector* drmLeaseConnectorAt(
    const DrmLeaseDevice* device,
    size_t index
) {
    if (!device || index >= device->connectorCount)
        return NULL;

    return device->connectors[index];
}

const char* drmLeaseConnectorName(const DrmLeaseConnector* connector) {
    return connector && connector->hasName ? connector->name : NULL;
}

const char* drmLeaseConnectorDescription(const DrmLeaseConnector* connector) {
    return connector && connector->hasDescription
        ? connector->description
        : NULL;
}

uint32_t drmLeaseConnectorId(const DrmLeaseConnector* connector) {
    return connector && connector->hasConnectorId
        ? connector->connectorId
        : 0;
}

int drmLeaseConnectorAvailable(const DrmLeaseConnector* connector) {
    return connector &&
        connector->available &&
        connector->done &&
        connector->hasName &&
        connector->hasDescription &&
        connector->hasConnectorId;
}


typedef struct DrmLease {
    Connection* connection;

    struct wp_drm_lease_v1* proxy;
    int fd;

    int receivedFd;
    int finished;
}DrmLease;

static void leaseFd(
    void* data,
    struct wp_drm_lease_v1* proxy,
    int32_t fd
) {
    DrmLease* lease = data;

    lease->fd = fd;
    lease->receivedFd = 1;
}

static void leaseFinished(
    void* data,
    struct wp_drm_lease_v1* proxy
) {
    DrmLease* lease = data;

    lease->finished = 1;

    if (lease->fd >= 0) {
        close(lease->fd);
        lease->fd = -1;
    }
}

static const struct wp_drm_lease_v1_listener leaseListener = {
    .lease_fd = leaseFd,
    .finished = leaseFinished,
};

DrmLease* createDrmLease(
    const DrmLeaseDevice* device,
    const DrmLeaseConnector* connector
) {
    if (!device || !connector ||
        !device->available ||
        !connector->available)
        return NULL;

    DrmLease* lease = calloc(1, sizeof(*lease));
    if (!lease)
        return NULL;

    lease->connection = device->connection;
    lease->fd = -1;

    struct wp_drm_lease_request_v1* request =
        wp_drm_lease_device_v1_create_lease_request(device->proxy);

    if (!request)
        goto error;

    wp_drm_lease_request_v1_request_connector(
        request,
        connector->proxy
    );

    lease->proxy = wp_drm_lease_request_v1_submit(request);

    if (!lease->proxy)
        goto error;

    if (wp_drm_lease_v1_add_listener(
            lease->proxy,
            &leaseListener,
            lease
        ) < 0)
        goto error;

    /*
     * Wait for the lease response.
     * The server sends either lease_fd or finished.
     */
    while (!lease->receivedFd && !lease->finished) {
        if (wl_display_dispatch(lease->connection->display) < 0)
            goto error;
    }

    if (!lease->receivedFd || lease->finished)
        goto error;

    return lease;

error:
    destroyDrmLease(lease);
    return NULL;
}

void destroyDrmLease(DrmLease* lease) {
    if (!lease)
        return;

    if (lease->proxy)
        wp_drm_lease_v1_destroy(lease->proxy);

    if (lease->fd >= 0)
        close(lease->fd);

    free(lease);
}

int drmLeaseGetFd(DrmLease* lease){
    return lease->fd;
}

uint32 drmLeaseConnectorGetId(const DrmLeaseConnector* connector){
    return connector->connectorId;
}