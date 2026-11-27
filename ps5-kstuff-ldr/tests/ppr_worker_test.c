/* Host test: in worker mode ppr_patch_run_target must log and hand over
 * exactly what kstuff-dr-1.15 does, for every firmware, target and worker
 * kind (ppr_worker.golden, produced by tools/k115/ppr_worker.c). */
#include "../src/ppr/ppr_patch.c"

static int refuse_read(void *context, uint64_t pa, void *dst, uint32_t size) {
    (void)context;
    (void)dst;
    printf("read 0x%lx 0x%x\n", (unsigned long)pa, size);
    return -1;
}

static int refuse_write(void *context, uint64_t pa, const void *src,
                        uint32_t size) {
    (void)context;
    (void)src;
    printf("write 0x%lx 0x%x\n", (unsigned long)pa, size);
    return -1;
}

static void print_log(void *context, const char *message) {
    (void)context;
    printf("log %s\n", message);
}

static int print_records(void *context,
                         const struct ppr_worker_record *records,
                         uint32_t count) {
    (void)context;
    uint64_t hash = 0xcbf29ce484222325ULL;
    const uint8_t *bytes = (const uint8_t *)records;
    for (size_t i = 0; i < count * sizeof(*records); i++)
        hash = (hash ^ bytes[i]) * 0x100000001b3ULL;
    printf("records %u %016lx first 0x%lx last 0x%lx\n", count,
           (unsigned long)hash, (unsigned long)records[0].va,
           (unsigned long)records[count - 1].va);
    return 0;
}

int main(void) {
    uint32_t previous = 0;
    for (size_t i = 0;
         i < sizeof(ppr_target_profiles) / sizeof(ppr_target_profiles[0]);
         i++) {
        uint32_t firmware = ppr_target_profiles[i].firmware;
        if (firmware == previous)
            continue;
        previous = firmware;
        for (int target = 0; target < 4; target++) {
            for (int kind = 0; kind < 2; kind++) {
                for (int action = 1; action < 3; action++) {
                    struct ppr_patch_transport transport = {
                        .read = refuse_read,
                        .write = refuse_write,
                        .install_worker = print_records,
                        .worker_kind = kind,
                        .log = print_log,
                    };
                    printf("case %08x target=%d kind=%d action=%d\n", firmware,
                           target, kind, action);
                    printf("result %d\n",
                           ppr_patch_run_target(&transport, firmware, target,
                                                action, 1));
                }
            }
        }
    }
    return 0;
}
