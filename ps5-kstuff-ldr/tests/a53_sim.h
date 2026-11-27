/* A small model of the kernel-side MP4 mailbox and of the A53 behind it, for
 * host tests. Every access goes through the functions below and is printed,
 * so two implementations driven against it can be compared line by line.
 * It models only what the READMEM install path touches. */
#ifndef A53_SIM_H
#define A53_SIM_H

#include <stddef.h>
#include <stdint.h>

#define SIM_MP4SC      0xffffff8000100000ULL
#define SIM_BAR2       0xffffff8000200000ULL
#define SIM_BUFFER     0xffffff8001000000ULL
#define SIM_OBERON     0xffffff8010000000ULL
#define SIM_BUFFER_SIZE 0x200000U
#define SIM_BUFFER_PA  0x78000000ULL
#define SIM_EL3_VA     0x88000000ULL
#define SIM_EL3_SIZE   0x100000U

/* softc offsets of the 12.xx/13.xx mailbox layout. */
#define SIM_STATE_OFF  0x4ecU
#define SIM_FLAGS_OFF  0x4f4U
#define SIM_SIZE_OFF   0x6a8U
#define SIM_IOMMU_OFF  0x6b0U
#define SIM_BUFFER_OFF 0x6b8U

void sim_reset(void);
/* Bytes the A53 holds at an EL3 virtual address. */
uint8_t *sim_el3(uint64_t va);

int sim_copyin(const void *src, uint64_t kva, size_t len);
int sim_copyout(uint64_t kva, void *dst, size_t len);
int sim_wait_event(void);
void sim_trace(const char *format, ...);
uint64_t sim_tsc(void);

#endif
