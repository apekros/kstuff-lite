#include "a53_readmem.h"

#include "a53_transport.h"
#include "notify.h"

#include <stddef.h>
#include <stdint.h>
#include <unistd.h>

#include <ps5/kernel.h>

extern uint64_t sceKernelReadTsc(void);

static int callback_copyin(void *context, const void *source,
                           uint64_t destination, size_t size) {
    (void)context;
    return kernel_copyin(source, destination, size);
}

static int callback_copyout(void *context, uint64_t source,
                            void *destination, size_t size) {
    (void)context;
    return kernel_copyout(source, destination, size);
}

static int callback_get_buffer(void *context, uint64_t *buffer,
                               uint32_t *size) {
    (void)context;
    return a53_transport_get_buffer(buffer, size);
}

static int callback_exchange(void *context, int core, const void *request,
                             uint32_t request_size, uint64_t *buffer,
                             uint32_t *buffer_size) {
    (void)context;
    return a53_transport_exchange_raw(
        core, request, request_size, buffer, buffer_size);
}

static uint64_t callback_tsc(void *context) {
    (void)context;
    return sceKernelReadTsc();
}

static void callback_sleep(void *context, unsigned usec) {
    (void)context;
    (void)usleep(usec);
}

static void callback_log(void *context, const char *message) {
    (void)context;
    ppr_puts(message);
}

int a53_readmem_initialize(struct a53_readmem_transport *transport,
                           uint32_t firmware,
                           enum ppr_target_type target) {
    struct readmem_io io = {
        .mp4sc = a53_transport_mp4sc(),
        .copyin = callback_copyin,
        .copyout = callback_copyout,
        .get_buffer = callback_get_buffer,
        .exchange = callback_exchange,
        .read_tsc = callback_tsc,
        .sleep_us = callback_sleep,
        .log = callback_log,
    };
    return readmem_transport_initialize(
        &transport->readmem, &io, firmware, target);
}

void a53_readmem_make_ppr(struct a53_readmem_transport *transport,
                          struct ppr_patch_transport *out) {
    readmem_transport_make_ppr(&transport->readmem, out);
}
