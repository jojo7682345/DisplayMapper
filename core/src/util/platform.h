#pragma once

#include <AvUtils/avTypes.h>


/**
 * @brief Gets the absolute time since the application started.
 *
 * @return The absolute time since the application started.
 */
double platformGetAbsoluteTime(void);

/**
 * @brief Sleep on the thread for the provided milliseconds. This blocks the main thread.
 * Should only be used for giving time back to the OS for unused update power.
 * Therefore it is not exported. Times are approximate.
 *
 * @param ms The number of milliseconds to sleep for.
 */
void platformSleep(uint64 ms);
