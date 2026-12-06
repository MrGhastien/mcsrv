//
// Created by bmorino on 09/01/2025.
//

#ifdef MC_PLATFORM_LINUX


#include "platform/time.h"
#include <unistd.h>
#include <bits/time.h>

bool timestamp(struct timespec* out_timestamp) {
    return clock_gettime(CLOCK_MONOTONIC, out_timestamp) == 0;
}

void milli_sleep(u64 millis) {
    usleep(millis * 1000);
}

bool sleep_until(struct timespec ts) {
    return clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr) == 0;
}

#endif
