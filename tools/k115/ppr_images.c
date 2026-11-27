/* Prints struct ppr_images as kstuff-dr-1.15's ppr_patch_run_target builds it,
 * for every firmware and target. This is the reference output that
 * ps5-kstuff-ldr/tests/ppr_images_test.c is compared against.
 *
 * Build and run on an x86-64 host with AVX2:
 *   cc -O1 -fcf-protection=none -o ppr_images ppr_images.c loader.c -ldl
 *   ./ppr_images kstuff-1.15-dr-test3-stable.elf
 *
 * The run stops at the layout-resolve call, so no A53 memory model is needed. */
#include "loader.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#define RUN_TARGET 0x40f070UL
#define PRINTF 0x40ffe0UL
#define RESOLVE 0x4100d0UL
#define TARGET_TABLE (K115_BASE + 0x1af5b0UL)
#define TARGET_COUNT 108
#define IMAGES_SIZE (0x4c + 0xa0 + 13 * 4 + 2 * 4)

static jmp_buf done;
static uint8_t captured[IMAGES_SIZE];

/* ppr_resolve(ctx, ...): ctx is { transport, profile, images }. */
static int fake_resolve(void **ctx) {
    memcpy(captured, ctx + 2, IMAGES_SIZE);
    longjmp(done, 1);
}

static void ignore(void *context, const char *message) {
    (void)context;
    (void)message;
}

int main(int argc, char **argv) {
    if (argc != 2 || k115_load(argv[1]) != 0) {
        fprintf(stderr, "usage: %s kstuff-1.15-dr-test3-stable.elf\n", argv[0]);
        return 1;
    }
    k115_patch_ret(PRINTF);
    k115_patch_jump(RESOLVE, fake_resolve);

    void *transport[16] = {0};
    transport[1] = ignore; /* read */
    transport[2] = ignore; /* write */
    transport[9] = ignore; /* log */
    int (*run)(void *, uint32_t, int, int, int) = K115_FN(RUN_TARGET);

    uint32_t previous = 0;
    for (int i = 0; i < TARGET_COUNT; i++) {
        uint32_t firmware;
        memcpy(&firmware, (const uint8_t *)TARGET_TABLE + 12 * i, 4);
        if (firmware == previous)
            continue;
        previous = firmware;
        for (int target = 0; target < 4; target++) {
            printf("%08x %d ", firmware, target);
            if (setjmp(done) == 0) {
                run(transport, firmware, target, 1, 1);
                printf("unsupported\n");
                continue;
            }
            for (int j = 0; j < IMAGES_SIZE; j++)
                printf("%02x", captured[j]);
            printf("\n");
        }
    }
    return 0;
}
