#include "a53_sim.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OBERON_SIZE 0x800000U
#define MDSR0 0x700000U
#define MDSR1 0x780000U
#define MDSR_MAGIC 0xcbb3d18a1aa5daefULL
#define MDSR_VA 0x88700000ULL
#define DECI5S_MAGIC 0x73354450U

static uint8_t mp4sc[0x1000];
static uint8_t bar2[0x100000];
static uint8_t buffer[SIM_BUFFER_SIZE];
static uint8_t oberon[OBERON_SIZE];
static uint8_t el3[SIM_EL3_SIZE];
static uint64_t tsc;
static int event_pending;

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void put64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
static uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

void sim_trace(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    putchar('\n');
}

uint64_t sim_tsc(void) {
    tsc += 0x1000;
    return tsc;
}

uint8_t *sim_el3(uint64_t va) {
    if (va < SIM_EL3_VA || va - SIM_EL3_VA >= SIM_EL3_SIZE)
        return NULL;
    return el3 + (va - SIM_EL3_VA);
}

void sim_reset(void) {
    memset(mp4sc, 0, sizeof(mp4sc));
    memset(bar2, 0, sizeof(bar2));
    memset(buffer, 0, sizeof(buffer));
    memset(oberon, 0, sizeof(oberon));
    for (size_t i = 0; i < sizeof(el3); i++)
        el3[i] = (uint8_t)(i * 7U + (i >> 8));
    tsc = 0;
    event_pending = 0;

    put32(mp4sc + 0x160, 0x41);
    put64(mp4sc + 0x180, SIM_OBERON);
    put64(mp4sc + SIM_SIZE_OFF, SIM_BUFFER_SIZE);
    put64(mp4sc + SIM_IOMMU_OFF, 0x70000000ULL);
    put64(mp4sc + SIM_BUFFER_OFF, SIM_BUFFER);
    for (unsigned i = 0; i < 2; i++) {
        uint8_t *mdsr = oberon + (i ? MDSR1 : MDSR0);
        put64(mdsr, MDSR_MAGIC);
        put64(mdsr + 0x208, 0x1000);  /* log buffer offset */
        put64(mdsr + 0x210, 0x10000); /* size */
        put64(mdsr + 0x218, 0x240);   /* last */
        put64(mdsr + 0x220, 0);       /* wrap count */
    }
}

static uint8_t *kva_span(uint64_t kva, size_t len, const char **name,
                         uint64_t *offset) {
    static const struct { uint64_t base; uint8_t *bytes; size_t size; const char *name; } map[] = {
        {SIM_MP4SC, mp4sc, sizeof(mp4sc), "mp4sc"},
        {SIM_BAR2, bar2, sizeof(bar2), "bar2"},
        {SIM_BUFFER, buffer, sizeof(buffer), "buffer"},
        {SIM_OBERON, oberon, sizeof(oberon), "oberon"},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (kva >= map[i].base && kva - map[i].base <= map[i].size &&
            len <= map[i].size - (kva - map[i].base)) {
            *name = map[i].name;
            *offset = kva - map[i].base;
            return map[i].bytes + *offset;
        }
    }
    return NULL;
}

/* Where the A53 sees a physical or EL3 address. */
static uint8_t *a53_span(uint64_t address, size_t len) {
    if (address >= SIM_BUFFER_PA && address - SIM_BUFFER_PA <= sizeof(buffer) &&
        len <= sizeof(buffer) - (address - SIM_BUFFER_PA))
        return buffer + (address - SIM_BUFFER_PA);
    if (address >= SIM_EL3_VA && address - SIM_EL3_VA <= sizeof(el3) &&
        len <= sizeof(el3) - (address - SIM_EL3_VA))
        return el3 + (address - SIM_EL3_VA);
    return NULL;
}

static uint64_t hash(const uint8_t *bytes, size_t len) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; i++)
        h = (h ^ bytes[i]) * 0x100000001b3ULL;
    return h;
}

/* GET_MSGBUF: the reply goes to the aperture at the request's packet_size,
 * and its text is read from the debug-status block's log window. */
static void a53_get_msgbuf(const uint8_t *request, uint32_t aperture) {
    const uint8_t *mdsr = oberon + MDSR0;
    uint64_t source = MDSR_VA + get64(mdsr + 0x208);
    uint64_t length = get64(mdsr + 0x220) ? get64(mdsr + 0x210)
                                          : get64(mdsr + 0x218);
    uint32_t reply_offset = get32(request + 8);
    uint8_t header[0x68] = {0};
    put32(header, DECI5S_MAGIC);
    put32(header + 0x60, (uint32_t)length);
    uint8_t *text = a53_span(source, length);
    uint8_t *reply = a53_span(SIM_BUFFER_PA + reply_offset, sizeof(header) + length);
    sim_trace("a53 msgbuf source=0x%lx length=0x%lx reply=0x%lx aperture=0x%x %s",
              (unsigned long)source, (unsigned long)length,
              (unsigned long)(SIM_BUFFER_PA + reply_offset), aperture,
              text && reply && reply_offset <= aperture ? "ok" : "dropped");
    if (!text || !reply || reply_offset > aperture)
        return;
    uint8_t copy[0x4000];
    if (length > sizeof(copy))
        return;
    memcpy(copy, text, length);
    memcpy(reply, header, sizeof(header));
    memcpy(reply + sizeof(header), copy, length);
    event_pending = 1;
}

/* GET_BACKTRACE on core 1. The model assumes the uploaded worker ran and
 * reports every record verified, with the nonce it found in the DMA source
 * block. A real A53 would only do that if the upload and branch are right,
 * so the test checks those bytes separately. */
static void a53_get_backtrace(uint32_t request_size) {
    uint8_t *reply = buffer + request_size;
    memset(reply, 0, 0x58);
    put32(reply, DECI5S_MAGIC);
    put32(reply + 4, 0x28);
    put32(reply + 8, 0x58);
    put32(reply + 0xc, 0x80ff0201U);
    put32(reply + 0x10, 0x80ff0180U);
    put32(reply + 0x14, 0x20000201U);
    put32(reply + 0x28, 0x18);
    put32(reply + 0x2c, 0x30);
    put32(reply + 0x38, 1);
    reply[0x3c] = 1;
    put32(reply + 0x40, 0x18);
    put32(reply + 0x44, 0x18);
    put32(reply + 0x48, 0x02050030U);

    uint8_t *side = buffer + 0x5200;
    put32(side, 0xc0de0002U);
    put32(side + 4, 0);
    put32(side + 8, 74);
    put32(side + 0xc, 74);
    put32(side + 0x10, 0);
    put64(side + 0x18, get64(buffer + 0x5000));
    sim_trace("a53 backtrace nonce=0x%lx", (unsigned long)get64(buffer + 0x5000));
    event_pending = 1;
}

static void a53_kick(int core1) {
    uint32_t aperture = get32(bar2 + (core1 ? 0xfe000 : 0xf9000));
    const uint8_t *request = buffer + (core1 ? 0x40 : 0);
    uint32_t type = get32(request + 0x48);
    sim_trace("a53 kick core%d type=0x%08x request=%016lx", core1, type,
              (unsigned long)hash(buffer, 0xa8));
    if (!core1 && type == 0x01190201U)
        a53_get_msgbuf(request, aperture);
    else if (core1 && type == 0x01050030U)
        a53_get_backtrace(0xa8);
}

int sim_copyin(const void *src, uint64_t kva, size_t len) {
    const char *name;
    uint64_t offset;
    uint8_t *dst = kva_span(kva, len, &name, &offset);
    if (!dst) {
        sim_trace("copyin BAD 0x%lx 0x%zx", (unsigned long)kva, len);
        return -1;
    }
    memcpy(dst, src, len);
    if (len <= 8) {
        uint64_t value = 0;
        memcpy(&value, src, len);
        sim_trace("copyin %s+0x%lx %zu 0x%lx", name, (unsigned long)offset, len,
                  (unsigned long)value);
    } else {
        sim_trace("copyin %s+0x%lx 0x%zx %016lx", name, (unsigned long)offset,
                  len, (unsigned long)hash(src, len));
        if (getenv("A53_SIM_HEX")) {
            fprintf(stderr, "hex %s+0x%lx", name, (unsigned long)offset);
            for (size_t i = 0; i < len; i++)
                fprintf(stderr, "%s%02x", i % 4 ? "" : " ",
                        ((const uint8_t *)src)[i]);
            fputc('\n', stderr);
        }
    }
    if (dst == bar2 + 0xf6000 && len == 4)
        a53_kick(0);
    if (dst == bar2 + 0xfb000 && len == 4)
        a53_kick(1);
    return 0;
}

int sim_copyout(uint64_t kva, void *dst, size_t len) {
    const char *name;
    uint64_t offset;
    uint8_t *src = kva_span(kva, len, &name, &offset);
    if (!src) {
        sim_trace("copyout BAD 0x%lx 0x%zx", (unsigned long)kva, len);
        return -1;
    }
    memcpy(dst, src, len);
    sim_trace("copyout %s+0x%lx 0x%zx", name, (unsigned long)offset, len);
    return 0;
}

int sim_wait_event(void) {
    int fired = event_pending;
    event_pending = 0;
    sim_trace("kevent %d", fired);
    return fired;
}
