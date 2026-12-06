#include "definitions.h"
#include "event/event.h"
#include "logger.h"
#include "memory/mem_tags.h"
#include "memory/memory.h"
#include "network/network.h"
#include "platform/mc_thread.h"
#include "platform/platform.h"
#include "platform/time.h"
#include "registry/registry.h"
#include "utils/iomux.h"

#include <world/simulation/simulation.h>

typedef struct server_ctx {
    bool running;
} ServerContext;

static ServerContext server_ctx;

static i32 init(char* host, i32 port, u64 max_connections) {
    i32 code = 0;

    logger_system_init();
    platform_init();
    memory_init();

    iomux_system_init();
    event_system_init();
    // memory_dump_stats();
    registry_system_init();
    code = network_init(host, port, max_connections);

    if (code != 0) {
        log_fatal("Failed to initialize the server.");
        server_ctx.running = false;
        return code;
    }

    sim_start();
    server_ctx.running = true;

    return code;
}

static void cleanup(void) {
    server_ctx.running = false;

    sim_stop();

    network_stop();
    registry_system_cleanup();
    event_system_cleanup();
    iomux_system_cleanup();

    platform_cleanup();
    memory_cleanup();
    logger_system_cleanup();
}

int main(int argc, char** argv) {
    (void) argc;
    (void) argv;
    i32 res = 0;

    struct timespec init_start_time;
    platform_assert(timestamp(&init_start_time), "Failed to get time");

    res = init("0.0.0.0", 25565, 10);

    struct timespec init_end_time;
    platform_assert(timestamp(&init_end_time), "Failed to get time");

    log_debugf("Initialization took %.2f ms", time_elapsed(init_start_time, init_end_time) / 1e6);

    if (res != 0) {
        return res;
    }

    mcthread_set_name("main");

    event_handle();

    cleanup();
    log_info("Goodbye!");

    return res;
}
