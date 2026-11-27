#ifndef PPR_A53_TRANSPORT_H
#define PPR_A53_TRANSPORT_H

#include <stdint.h>

#include "ppr_patch.h"

struct a53_transport_options {
    int persistent;
    int batch;
    int mixed_io;
};

int a53_transport_initialize(const struct a53_transport_options *options);
int a53_transport_enable_time_acceleration(void);
int a53_transport_get_version(char *out, uint32_t out_size);
uint32_t a53_transport_parse_release(const char *version);
int a53_transport_verify_and_enable_fast(
    const struct a53_transport_options *requested);
void a53_transport_make_ppr(struct ppr_patch_transport *out, int fast_mode);
int a53_transport_get_buffer(uint64_t *buffer, uint32_t *size);
int a53_transport_exchange_raw(int core, const void *request,
                               uint32_t request_size, uint64_t *buffer,
                               uint32_t *buffer_size);
uint64_t a53_transport_mp4sc(void);
void a53_transport_shutdown(void);

#endif
