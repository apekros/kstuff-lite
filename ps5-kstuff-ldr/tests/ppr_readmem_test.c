#include "a53_sim.h"
#include "../src/ppr/ppr_patch.h"
#include "../src/ppr/readmem_transport.h"

#include <stdio.h>
#include <string.h>

static int io_copyin(void *context, const void *source, uint64_t destination,
                     size_t size) {
    (void)context;
    return sim_copyin(source, destination, size);
}

static int io_copyout(void *context, uint64_t source, void *destination,
                      size_t size) {
    (void)context;
    return sim_copyout(source, destination, size);
}

static int get_buffer(void *context, uint64_t *buffer, uint32_t *size) {
    (void)context;
    *buffer = SIM_BUFFER;
    *size = SIM_BUFFER_SIZE;
    return 0;
}

static int exchange(void *context, int core, const void *request,
                    uint32_t request_size, uint64_t *buffer,
                    uint32_t *buffer_size) {
    (void)context;
    uint32_t aperture = core ? SIM_BUFFER_SIZE : UINT32_MAX;
    uint32_t kick = 0x20303000U;
    uint64_t request_address = SIM_BUFFER;
    if (sim_copyin(request, request_address, request_size) != 0 ||
        sim_copyin(&aperture,
                   SIM_BAR2 + (core ? 0xfe000 : 0xf9000),
                   sizeof(aperture)) != 0 ||
        sim_copyin(&kick, SIM_BAR2 + (core ? 0xfb000 : 0xf6000),
                   sizeof(kick)) != 0 ||
        sim_wait_event() != 1)
        return -1;
    *buffer = SIM_BUFFER;
    *buffer_size = SIM_BUFFER_SIZE;
    return 0;
}

static uint64_t read_tsc(void *context) {
    (void)context;
    return sim_tsc();
}

static void sleep_us(void *context, unsigned usec) {
    (void)context;
    sim_trace("usleep %u", usec);
}

static void log_message(void *context, const char *message) {
    (void)context;
    printf("log %s\n", message);
}

static uint64_t hash_bytes(const void *data, size_t size) {
    const uint8_t *bytes = data;
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < size; i++)
        hash = (hash ^ bytes[i]) * 0x100000001b3ULL;
    return hash;
}

int main(void) {
    sim_reset();
    struct readmem_io io = {
        .mp4sc = SIM_MP4SC,
        .copyin = io_copyin,
        .copyout = io_copyout,
        .get_buffer = get_buffer,
        .exchange = exchange,
        .read_tsc = read_tsc,
        .sleep_us = sleep_us,
        .log = log_message,
    };
    struct readmem_transport readmem;
    struct ppr_patch_transport ppr;
    if (readmem_transport_initialize(&readmem, &io, 0x13200000U,
                                     PPR_TARGET_RETAIL) != 0)
        return 1;
    readmem_transport_make_ppr(&readmem, &ppr);
    int result = ppr_patch_run_target(
        &ppr, 0x13200000U, PPR_TARGET_RETAIL,
        PPR_PATCH_MODE_PLAINTEXT_NOAUTH, 1);

    uint8_t source[0x220];
    if (sim_copyout(SIM_BUFFER + 0x5000, source, sizeof(source)) != 0)
        return 1;
    const uint8_t expected_branch[0x24] = {
        0xca, 0xfe, 0xff, 0x17, 0x05, 0x48, 0x00, 0x14,
        0xfd, 0x7b, 0x13, 0xa9, 0xfc, 0x6f, 0x14, 0xa9,
        0xfa, 0x67, 0x15, 0xa9, 0xf8, 0x5f, 0x16, 0xa9,
        0xf6, 0x57, 0x17, 0xa9, 0xf4, 0x4f, 0x18, 0xa9,
        0xfd, 0xc3, 0x04, 0x91,
    };
    uint8_t *worker = sim_el3(0x88023608ULL);
    uint8_t *branch = sim_el3(0x880115f0ULL);
    printf("result %d\n", result);
    printf("source %016lx\n",
           (unsigned long)hash_bytes(source, sizeof(source)));
    printf("worker %016lx\n",
           (unsigned long)hash_bytes(worker, 0x4d0));
    printf("branch %s\n",
           branch && memcmp(branch, expected_branch,
                            sizeof(expected_branch)) == 0 ? "match" : "mismatch");
    return result != 0;
}
