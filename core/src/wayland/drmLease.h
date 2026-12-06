
#ifndef DRM_LEASE_H
#define DRM_LEASE_H

#include <stdint.h>
#include <stddef.h>

#include "connection.h"

typedef struct DrmLeaseList DrmLeaseList;
typedef struct DrmLeaseDevice DrmLeaseDevice;
typedef struct DrmLeaseConnector DrmLeaseConnector;

/* Discover available DRM lease devices and their connectors. */
DrmLeaseList* discoverDrmLeases(Connection* connection);
DrmLeaseList* drmListDiscoveryComplete(DrmLeaseList* list);

/* Destroy the discovery results and their Wayland objects. */
void destroyDrmLeaseList(DrmLeaseList* list);

/* Device iteration. */
size_t drmLeaseDeviceCount(const DrmLeaseList* list);
const DrmLeaseDevice* drmLeaseDeviceAt(
    const DrmLeaseList* list,
    size_t index
);

/* Device information. */
int drmLeaseDeviceAvailable(const DrmLeaseDevice* device);
int drmLeaseDeviceFd(const DrmLeaseDevice* device);
size_t drmLeaseConnectorCount(const DrmLeaseDevice* device);

/* Connector iteration. */
const DrmLeaseConnector* drmLeaseConnectorAt(
    const DrmLeaseDevice* device,
    size_t index
);

/* Connector information. */
const char* drmLeaseConnectorName(const DrmLeaseConnector* connector);
const char* drmLeaseConnectorDescription(const DrmLeaseConnector* connector);
uint32_t drmLeaseConnectorId(const DrmLeaseConnector* connector);
int drmLeaseConnectorAvailable(const DrmLeaseConnector* connector);



struct DrmLease* createDrmLease(const DrmLeaseDevice* device, const DrmLeaseConnector* connector);
void destroyDrmLease(struct DrmLease* lease);
int drmLeaseGetFd(struct DrmLease* lease);


uint32 drmLeaseConnectorGetId(const DrmLeaseConnector* connector);

#endif
