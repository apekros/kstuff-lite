/* Runs kstuff-dr-1.15's READMEM install (firmware 11.60 and later) against
 * the A53 model in ps5-kstuff-ldr/tests/a53_sim.c and prints every kernel
 * access it makes. Reference output for tests/a53_readmem_test.c.
 *
 *   cc -O1 -fcf-protection=none -I../../ps5-kstuff-ldr/tests \
 *      -o readmem_install readmem_install.c loader.c \
 *      ../../ps5-kstuff-ldr/tests/a53_sim.c -ldl
 *   ./readmem_install kstuff-1.15-dr-test3-stable.elf */
#include "loader.h"
#include "a53_sim.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RUN_TARGET 0x40f070UL
#define SELECT_READMEM 0x412dc0UL
#define G(va) (*(uint64_t *)(uintptr_t)(va))

static int my_copyin(const void *src, uint64_t kva, size_t len) { return sim_copyin(src, kva, len); }
static int my_copyout(uint64_t kva, void *dst, size_t len) { return sim_copyout(kva, dst, len); }
static uint64_t get_authid(int pid) { (void)pid; sim_trace("get_authid"); return 0x4801000000000013ULL; }
static int set_authid(int pid, uint64_t id) { (void)pid; sim_trace("set_authid 0x%lx", (unsigned long)id); return 0; }
static void shutdown_transport(void) { sim_trace("shutdown"); }
static int open_pair(int *fd, int *kq) { *fd = 100; *kq = 101; sim_trace("open_pair"); return 0; }
static int say(const char *text) { fprintf(stderr, "  | %s\n", text); return 0; }
static int say_format(const char *format, ...) { fprintf(stderr, "  | %s", format); if (!strchr(format, '\n')) fputc('\n', stderr); return 0; }
static void report(const char *who, uint64_t n, const char *stage) { fprintf(stderr, "  | FAILED %s #%lu at %s\n", who, (unsigned long)n, stage); }
static int my_kevent(int kq, void *changes, int nchanges, void *events, int nevents, void *timeout) {
    (void)kq; (void)changes; (void)nchanges; (void)nevents; (void)timeout;
    memset(events, 0, 0x40);
    return sim_wait_event();
}
static int my_ioctl(int fd, unsigned long request, void *arg) { (void)arg; sim_trace("ioctl %d 0x%lx", fd, request); return 0; }
static int my_close(int fd) { sim_trace("close %d", fd); return 0; }
static int my_usleep(unsigned usec) { sim_trace("usleep %u", usec); return 0; }
static int my_getpid(void) { return 1234; }
static void log_line(void *context, const char *message) { (void)context; fprintf(stderr, "  | %s\n", message); }

int main(int argc, char **argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: %s kstuff-1.15-dr-test3-stable.elf <firmware hex> <target>\n", argv[0]);
        return 1;
    }
    k115_import("kevent", my_kevent);
    k115_import("ioctl", my_ioctl);
    k115_import("close", my_close);
    k115_import("usleep", my_usleep);
    k115_import("getpid", my_getpid);
    k115_import("sceKernelReadTsc", sim_tsc);
    k115_import("puts", say);
    k115_import("printf", say_format);
    if (k115_load(argv[1]) != 0)
        return 1;
    k115_patch_jump(0x5040b0, my_copyin);
    k115_patch_jump(0x5042a0, my_copyout);
    k115_patch_jump(0x505030, get_authid);
    k115_patch_jump(0x505120, set_authid);
    k115_patch_jump(0x404bd0, shutdown_transport);
    k115_patch_jump(0x40b570, open_pair);
    k115_patch_jump(0x40bd40, say_format);
    k115_patch_jump(0x40bef0, say);
    k115_patch_jump(0x40c070, say_format);
    k115_patch_jump(0x40c2c0, say_format);
    k115_patch_jump(0x40bfe0, say);
    k115_patch_jump(0x40b6e0, report);

    uint32_t firmware = strtoul(argv[2], 0, 16);
    int target = atoi(argv[3]);
    sim_reset();
    *(int *)(uintptr_t)0x5d22c0 = 1;
    *(int *)(uintptr_t)0x5cc008 = target;
    G(0x5d22f0) = SIM_MP4SC;
    G(0x5d2308) = SIM_BAR2;
    G(0x5d2310) = SIM_MP4SC + SIM_STATE_OFF;
    G(0x5d2318) = SIM_MP4SC + SIM_FLAGS_OFF;
    G(0x5d22f8) = SIM_MP4SC + SIM_SIZE_OFF;
    G(0x5d2320) = SIM_MP4SC + SIM_IOMMU_OFF;
    G(0x5d2300) = SIM_MP4SC + SIM_BUFFER_OFF;

    void *transport[16] = {0};
    transport[9] = log_line;
    int (*select_readmem)(void *, uint32_t, int) = K115_FN(SELECT_READMEM);
    int (*run)(void *, uint32_t, int, int, int) = K115_FN(RUN_TARGET);
    if (select_readmem(transport, firmware, target) != 0) {
        printf("no READMEM layout\n");
        return 0;
    }
    int result = run(transport, firmware, target, 1, 1);
    sim_trace("result %d", result);
    return 0;
}
