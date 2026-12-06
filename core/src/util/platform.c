#include "platform.h"
#include <unistd.h>
#include <stdlib.h>
#include <time.h>

double platformGetAbsoluteTime(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

void platformSleep(uint64 ms){
	usleep(ms*1000);
}
