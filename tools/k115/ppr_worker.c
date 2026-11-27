/* Runs kstuff-dr-1.15's ppr_patch_run_target in worker mode, where the whole
 * patch is handed to the transport as one list of records, and prints the log
 * lines and records. In this mode the function never reads A53 memory, so the
 * output only depends on the firmware, target and action. Reference output
 * for ps5-kstuff-ldr/tests/ppr_worker_test.c.
 *
 *   cc -O1 -fcf-protection=none -o ppr_worker ppr_worker.c loader.c -ldl
 *   ./ppr_worker kstuff-1.15-dr-test3-stable.elf */
#include "loader.h"
#include <stdio.h>
#include <string.h>

#define RUN_TARGET 0x40f070UL
#define TARGET_TABLE (K115_BASE + 0x1af5b0UL)
#define TARGET_COUNT 108

struct record {
    uint64_t va;
    uint32_t stock;
    uint32_t replacement;
};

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

/* FNV-1a over the record bytes keeps the reference file small. The images
 * the records are built from are compared in full by ppr_images. */
static int print_records(void *context, const struct record *records,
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

int main(int argc, char **argv) {
    if (argc != 2 || k115_load(argv[1]) != 0) {
        fprintf(stderr, "usage: %s kstuff-1.15-dr-test3-stable.elf\n", argv[0]);
        return 1;
    }
    int (*run)(void *, uint32_t, int, int, int) = K115_FN(RUN_TARGET);

    uint32_t previous = 0;
    for (int i = 0; i < TARGET_COUNT; i++) {
        uint32_t firmware;
        memcpy(&firmware, (const uint8_t *)TARGET_TABLE + 12 * i, 4);
        if (firmware == previous)
            continue;
        previous = firmware;
        for (int target = 0; target < 4; target++) {
            for (int kind = 0; kind < 2; kind++) {
                for (int action = 1; action < 3; action++) {
                    void *transport[16] = {0};
                    transport[1] = refuse_read;
                    transport[2] = refuse_write;
                    transport[6] = print_records;
                    transport[7] = (void *)(uintptr_t)kind;
                    transport[9] = print_log;
                    printf("case %08x target=%d kind=%d action=%d\n", firmware,
                           target, kind, action);
                    printf("result %d\n",
                           run(transport, firmware, target, action, 1));
                }
            }
        }
    }
    return 0;
}
