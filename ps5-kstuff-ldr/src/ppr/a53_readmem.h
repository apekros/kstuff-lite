#ifndef PPR_A53_READMEM_H
#define PPR_A53_READMEM_H

#include <stdint.h>

#include "ppr_patch.h"
#include "readmem_transport.h"

struct a53_readmem_transport {
    struct readmem_transport readmem;
};

int a53_readmem_initialize(struct a53_readmem_transport *transport,
                           uint32_t firmware,
                           enum ppr_target_type target);
void a53_readmem_make_ppr(struct a53_readmem_transport *transport,
                          struct ppr_patch_transport *out);

#endif
