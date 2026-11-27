#ifndef A53_PPR_PATCH_H
#define A53_PPR_PATCH_H

#include <stdint.h>

enum ppr_patch_action {
    PPR_PATCH_STATUS = 0,
    PPR_PATCH_INSTALL,
    PPR_PATCH_UNINSTALL,
    PPR_PATCH_MODE_NATIVE,
    PPR_PATCH_MODE_PLAINTEXT_NOAUTH,
};

enum ppr_target_type {
    PPR_TARGET_ANY = 0,
    PPR_TARGET_RETAIL,
    PPR_TARGET_TESTKIT,
    PPR_TARGET_DEVKIT,
};

/* One word of the patch: the A53 must find `stock` (or already
 * `replacement`) at `va` and leave `replacement` there. A record whose two
 * values are equal is a guard that must hold and is not written. */
struct ppr_worker_record {
    uint64_t va;
    uint32_t stock;
    uint32_t replacement;
};

enum ppr_worker_kind {
    PPR_WORKER_READMEM = 0,
    PPR_WORKER_WRITE_MEMORY,
};

/* Guards, both caves, internal hooks and callers. */
#define PPR_WORKER_RECORD_COUNT 74U

/*
 * The PPR patcher deliberately knows nothing about the PS5 kernel API or the
 * DECI5S packet format.  A frontend supplies the transport operations
 * below. Scalar read returns the exact transferred-byte count; scalar write,
 * read_many, write_many_read_many and write_pair_read_pair return zero on
 * success. The batched callbacks are optional accelerators. The current PPR
 * state machine submits at most eight write/readback items (sixteen ordered
 * SDBGP commands) per write_many_read_many call.
 */
struct ppr_patch_transport {
    void *context;

    int (*read)(void *context, uint64_t pa, void *dst, uint32_t size);
    int (*write)(void *context, uint64_t pa, const void *src,
                 uint32_t size);
    int (*read_many)(void *context, const uint64_t *addresses,
                     const uint32_t *sizes, void *const *destinations,
                     uint32_t count);
    int (*write_many_read_many)(void *context, const uint64_t *addresses,
                                const void *const *sources,
                                const uint32_t *sizes,
                                void *const *destinations, uint32_t count);
    /* Compatibility accelerator for frontends that only support two items. */
    int (*write_pair_read_pair)(void *context,
                                uint64_t pa0, const void *src0,
                                uint32_t size0, void *readback0,
                                uint64_t pa1, const void *src1,
                                uint32_t size1, void *readback1);

    /* Optional. When set, the patch is not written through the callbacks
     * above: the complete list of words is handed over once and the
     * transport installs and checks it on the A53 itself. Addresses are A53
     * virtual addresses and nothing is read back here. Returns zero on
     * success and -2 when the A53 may have been left modified. */
    int (*install_worker)(void *context,
                          const struct ppr_worker_record *records,
                          uint32_t count);
    enum ppr_worker_kind worker_kind;
    /* Optional. Makes the preceding writes visible to every A53 core. */
    int (*publish)(void *context);

    /* One complete, newline-free message per call. */
    void (*log)(void *context, const char *message);

    uint64_t (*transaction_count)(void *context);
    uint64_t (*transport_open_count)(void *context);
    uint64_t (*elapsed_ticks)(void *context);

    int fast_mode;
    int batch_enabled;
    int mixed_io_enabled;
};

/* Physical address of the PSP-populated A53 runtime layout. */
#define PPR_PATCH_LAYOUT_PA 0x887F0000ULL

int ppr_patch_firmware_supported(uint32_t firmware);
int ppr_patch_target_supported(uint32_t firmware,
                               enum ppr_target_type target);
enum ppr_target_type ppr_patch_parse_target(const char *version);
const char *ppr_patch_target_name(enum ppr_target_type target);
int ppr_patch_run_target(const struct ppr_patch_transport *transport,
                         uint32_t firmware, enum ppr_target_type target,
                         enum ppr_patch_action action,
                         int idle_acknowledged);
/* Compatibility entry point: prefers a generic or retail profile. */
int ppr_patch_run(const struct ppr_patch_transport *transport,
                  uint32_t firmware, enum ppr_patch_action action,
                  int idle_acknowledged);

#endif
