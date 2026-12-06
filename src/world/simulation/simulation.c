//
// Created by bmorino on 29/01/2025.
//

#include "simulation.h"
#include "platform/platform.h"
#include "logger.h"
#include "world/data/level.h"

#include "platform/mc_thread.h"
#include "platform/time.h"

#include <math.h>
#include <stdlib.h>

static MCThread thread;
static bool running = false;

#define TICKS_PER_SEC 20
#define TICK_DURATION_NANOS (NANOS_IN_SEC / TICKS_PER_SEC)

static void tick_server(u64 tick_counter) {
    i64 modulo = (TICKS_PER_SEC * 15);

    double x = 0;
    if (((tick_counter / modulo) & 1) == 0) {
        for (u64 i = 0; i < (u64)tick_counter % modulo / 4 + 10000000; i++) {
            x += sin(i);
        }
    } else {
        for (u64 i = 0; i < (u64)pown(tick_counter % modulo, 3); i++) {
            x += sin(i);
        }
    }

    (void)x;
}

static bool should_skip_ticks(i64 missed_nanos, i64 tick_overrun_consecutive_count) {
    if (missed_nanos > TICK_DURATION_NANOS) {
        return tick_overrun_consecutive_count > 10;
    }

    return tick_overrun_consecutive_count > 200;
}

static void* simulate(void* unused) {

    UNUSED(unused);
    Level level;
    level_init(&level, str_view("./world"));

    level_load_chunk(&level, CHUNK_POS(-1, 2));

    struct timespec prev_time;
    platform_assert(timestamp(&prev_time), "Failed to get time");

    u64 tick_counter = 0;
    u64 second_tick_counter = 0;
    i64 tick_time = 0;
    i64 tick_overrun_count = 0;

    struct timespec stats_time;
    platform_assert(timestamp(&stats_time), "Failed to get time");
    stats_time = time_add(stats_time, 1 * NANOS_IN_SEC);

    while (running) {

        struct timespec tick_start_time;
        platform_assert(timestamp(&tick_start_time), "Failed to get time");
        struct timespec next_time = time_add(tick_start_time, TICK_DURATION_NANOS);

        tick_server(tick_counter);
        
        struct timespec tick_end_time;
        platform_assert(timestamp(&tick_end_time), "Failed to get time");

        i64 elapsed_nanos = time_elapsed(tick_start_time, tick_end_time);
        tick_time += elapsed_nanos;

        if (time_cmp(tick_end_time, stats_time) > 0) {
            log_debugf("TPS: %llu, avg: %.2f ms", second_tick_counter, tick_time / 1e6 / second_tick_counter);
            second_tick_counter = 0;
            tick_time = 0;
            stats_time = time_add(stats_time, 1 * NANOS_IN_SEC);
        }

        if (time_cmp(tick_end_time, next_time) > 0) {
            tick_overrun_count++;
            i64 missed_nanos = time_elapsed(next_time, tick_end_time);
            if (should_skip_ticks(missed_nanos, tick_overrun_count)) {
                // Wait for a seventh of the total duration, capping the CPU at 87.5% (7/8 of the time working, 1/8 sleeping)
                const i64 skip = elapsed_nanos / 7;
                log_warnf("Skipping ticks for %.2f ms", skip / 1e6);
                next_time = time_add(tick_end_time, skip);
            }
            //log_warnf("Tick has overrun its time by %.2f ms!", missed_nanos / 1e6);
        } else {
            tick_overrun_count = 0;
        }

        sleep_until(next_time);

        tick_counter++;
        second_tick_counter++;
    }

    level_destroy(&level);
    return NULL;
}

void sim_start(void) {
    running = true;
    mcthread_create(&thread, &simulate, NULL);
}

void sim_stop(void) {
    running = false;
    mcthread_join(&thread, NULL);
}
