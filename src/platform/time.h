//
// Created by bmorino on 09/01/2025.
//

#ifndef TIME_H
#define TIME_H

#include "definitions.h"
#include <time.h>

#define NANOS_IN_SEC 1000000000ll

bool timestamp(struct timespec* out_timestamp);

void milli_sleep(u64 millis);

bool sleep_until(struct timespec ts);

static inline i64 time_elapsed(struct timespec a, struct timespec b) {
    i64 secs = b.tv_sec - a.tv_sec;

    i64 nanos = b.tv_nsec - a.tv_nsec;

    return secs * NANOS_IN_SEC + nanos;
}

static inline struct timespec time_add(struct timespec ts, i64 delay) {

    i64 ts_total = ts.tv_sec * NANOS_IN_SEC + ts.tv_nsec + delay;

    return (struct timespec) {
        .tv_sec = ts_total / NANOS_IN_SEC,
        .tv_nsec = ts_total % NANOS_IN_SEC,
    };
}

static inline i64 time_cmp(struct timespec a, struct timespec b) {
    i64 total_a = a.tv_sec * NANOS_IN_SEC + a.tv_nsec;
    i64 total_b = b.tv_sec * NANOS_IN_SEC + b.tv_nsec;

    return total_a - total_b;
}

#endif /* ! TIME_H */
