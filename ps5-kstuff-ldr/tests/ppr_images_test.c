/* Host test: the A53 patch images built for every firmware and target must
 * match what kstuff-dr-1.15 builds (ppr_images.golden, produced by
 * tools/k115/ppr_images.c from that binary). */
#include "../src/ppr/ppr_patch.c"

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
            struct ppr_context ctx = {
                .profile = ppr_find_profile(firmware, target),
            };
            printf("%08x %d ", firmware, target);
            if (!ctx.profile || ppr_build_images(&ctx) != 0) {
                printf("unsupported\n");
                continue;
            }
            const uint8_t *image = (const uint8_t *)&ctx.images;
            for (size_t j = 0; j < sizeof(ctx.images); j++)
                printf("%02x", image[j]);
            printf("\n");
        }
    }
    return 0;
}
