#include <AvUtils/avTypes.h>

typedef struct VirtualMonitor VirtualMonitor;
#define MONITOR_NAME "HEADLESS-DISPLAY-MAPPER-VIRTUAL-MONITOR"

VirtualMonitor* createVirtualMonitor(uint32 width, uint32 height, uint32 fps, const char* position, const char* scale);
void destroyVirtualMonitor(VirtualMonitor* monitor);