#ifndef PPR_READMEM_TRANSPORT_H
#define PPR_READMEM_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#include "ppr_patch.h"

struct readmem_io {
    void *context;
    uint64_t mp4sc;

    int (*copyin)(void *context, const void *source, uint64_t destination,
                  size_t size);
    int (*copyout)(void *context, uint64_t source, void *destination,
                   size_t size);
    int (*get_buffer)(void *context, uint64_t *buffer, uint32_t *size);
    int (*exchange)(void *context, int core, const void *request,
                    uint32_t request_size, uint64_t *buffer,
                    uint32_t *buffer_size);
    uint64_t (*read_tsc)(void *context);
    void (*sleep_us)(void *context, unsigned usec);
    void (*log)(void *context, const char *message);
};

struct readmem_transport {
    struct readmem_io io;
    uint32_t firmware;
    enum ppr_target_type target;
};

int readmem_transport_initialize(struct readmem_transport *transport,
                                 const struct readmem_io *io,
                                 uint32_t firmware,
                                 enum ppr_target_type target);
void readmem_transport_make_ppr(struct readmem_transport *transport,
                                struct ppr_patch_transport *out);

#endif
