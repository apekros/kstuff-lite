#define PPR_RESUME_HOST_TEST 1

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/ppr/ppr_resume_policy.c"
#include "../src/ppr/ppr_resume.c"

struct memory_range {
    uint64_t address;
    unsigned char *data;
    size_t size;
};

static unsigned char registry[8];
static unsigned char list3[0x48];
static unsigned char list4[0x48];
static unsigned char name3[0x40];
static unsigned char name4[0x40];
static unsigned char callback3[0x40];
static unsigned char callback4[0x40];
static unsigned char context[0x1a1];
static unsigned char inner[0x480];
static unsigned char state[0xf0];
static unsigned char shadows[0x1a000];
static uint64_t fail_write_address;
static int fail_write_count;

#define A_REGISTRY 0xffffffff83b96778ull
#define A_LIST3    0xffff900000001000ull
#define A_LIST4    0xffff900000002000ull
#define A_NAME3    0xffff900000003000ull
#define A_NAME4    0xffff900000004000ull
#define A_CALLBACK3 0xffff900000005000ull
#define A_CALLBACK4 0xffff900000006000ull
#define A_CONTEXT  0xffff900000007000ull
#define A_INNER    0xffff900000008000ull
#define A_STATE    0xffff900000009000ull

static struct memory_range ranges[] = {
    {A_REGISTRY, registry, sizeof(registry)},
    {A_LIST3, list3, sizeof(list3)},
    {A_LIST4, list4, sizeof(list4)},
    {A_NAME3, name3, sizeof(name3)},
    {A_NAME4, name4, sizeof(name4)},
    {A_CALLBACK3, callback3, sizeof(callback3)},
    {A_CALLBACK4, callback4, sizeof(callback4)},
    {A_CONTEXT, context, sizeof(context)},
    {A_INNER, inner, sizeof(inner)},
    {A_STATE, state, sizeof(state)},
};

static void put64(unsigned char *data, size_t offset, uint64_t value)
{
    memcpy(data + offset, &value, sizeof(value));
}

static uint64_t get64(const unsigned char *data, size_t offset)
{
    uint64_t value;
    memcpy(&value, data + offset, sizeof(value));
    return value;
}

static struct memory_range *range_for(uint64_t address, size_t size)
{
    for(size_t i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++)
        if(address >= ranges[i].address
        && address - ranges[i].address <= ranges[i].size
        && size <= ranges[i].size - (address - ranges[i].address))
            return &ranges[i];
    return NULL;
}

int kernel_copyout(uint64_t source, void *destination, size_t size)
{
    struct memory_range *range = range_for(source, size);
    if(!range)
        return -1;
    memcpy(destination, range->data + (source - range->address), size);
    return 0;
}

int kernel_copyin(const void *source, uint64_t destination, size_t size)
{
    if(destination == fail_write_address && fail_write_count > 0)
    {
        fail_write_count--;
        return -1;
    }
    struct memory_range *range = range_for(destination, size);
    if(!range)
        return -1;
    memcpy(range->data + (destination - range->address), source, size);
    return 0;
}

payload_args_t *payload_get_args(void)
{
    static payload_args_t args = {
        .kdata_base_addr = 0xffffffff80210000ull,
    };
    return &args;
}

uint64_t ppr_resume_host_control(uint64_t mode, uint64_t arg0,
                                 uint64_t arg1, uint64_t arg2,
                                 uint64_t arg3)
{
    (void)arg0;
    (void)arg1;
    (void)arg3;
    if(mode == PPR_CONTROL_RETAINED_CONTEXT)
        return (uint64_t)(uintptr_t)shadows
             + arg2 * PPR_RETAINED_CONTEXT_SIZE;
    if(mode == PPR_CONTROL_RUN_RETAINED_CONTEXT)
    {
        uint64_t state_address;
        uint8_t zero = 0;
        if(kernel_copyout(arg2 + fw1320_profile.context_state_ptr_offset,
                          &state_address, sizeof(state_address))
        || kernel_copyin(&zero, arg2 + fw1320_profile.context_size, 1)
        || kernel_copyin(&zero, state_address + 0xe5, 1))
            return 1;
        return 0;
    }
    return 0;
}

int sceKernelCreateEventFlag(void **flag, const char *name, uint32_t attr,
                             uint64_t pattern, const void *options)
{
    (void)flag; (void)name; (void)attr; (void)pattern; (void)options;
    return -1;
}
int sceKernelOpenEventFlag(void **flag, const char *name)
{
    (void)flag; (void)name; return -1;
}
int sceKernelPollEventFlag(void *flag, uint64_t pattern, uint32_t mode,
                           uint64_t *result)
{
    (void)flag; (void)pattern; (void)mode; (void)result; return -1;
}
int sceKernelClearEventFlag(void *flag, uint64_t pattern)
{
    (void)flag; (void)pattern; return -1;
}
int sceKernelSetEventFlag(void *flag, uint64_t pattern)
{
    (void)flag; (void)pattern; return -1;
}
int sceKernelCloseEventFlag(void *flag)
{
    (void)flag; return 0;
}

static int check(int condition, const char *message)
{
    if(condition)
        return 0;
    printf("FAIL %s\n", message);
    return -1;
}

int main(void)
{
    put64(registry, 0, A_LIST3);
    put64(list3, 0, A_LIST4);
    put64(list3, 0x30, A_NAME3);
    put64(list3, 0x40, A_CALLBACK3);
    put64(list4, 0, 0);
    put64(list4, 0x30, A_NAME4);
    put64(list4, 0x40, A_CALLBACK4);
    memcpy(name3, "system_resume_phase3", sizeof("system_resume_phase3"));
    memcpy(name4, "system_resume_phase4", sizeof("system_resume_phase4"));
    put64(callback3, 0x30, fw1320_profile.phase3_callback);
    put64(callback3, 0x38, A_CONTEXT);
    put64(callback4, 0x30, fw1320_profile.phase4_callback);
    put64(callback4, 0x38, A_CONTEXT);
    put64(context, 0x20, A_INNER);
    put64(context, fw1320_profile.context_state_ptr_offset, A_STATE);
    ((uint32_t *)(void *)(context + 0x38))[0] = 10;
    ((uint32_t *)(void *)(context + 0x38))[1] = 11;
    context[fw1320_profile.context_size] = 1;
    ((int32_t *)(void *)(inner + fw1320_profile.inner_status_offset))[0] = -3;
    ((int32_t *)(void *)(inner + fw1320_profile.inner_status_offset))[1] = -4;
    state[0xe5] = 1;
    state[0xee] = 0x20;

    ppr_resume_set_firmware(0x13200000U);
    if(check(prepare_retained_callbacks(1) == 0, "prepare")
    || check(retained_callback_count == 1, "count")
    || check(get64(callback3, 0x38) == (uint64_t)(uintptr_t)shadows,
             "phase3 shadow")
    || check(get64(callback4, 0x38) == (uint64_t)(uintptr_t)shadows,
             "phase4 shadow")
    || check(((uint32_t *)(void *)(shadows + 0x38))[0] == UINT32_MAX,
             "shadow sentinel")
    || check(restore_retained_callbacks() == 0, "restore")
    || check(get64(callback3, 0x38) == A_CONTEXT, "phase3 original")
    || check(get64(callback4, 0x38) == A_CONTEXT, "phase4 original")
    || check(run_retained_callbacks() == 0, "callback")
    || check(context[fw1320_profile.context_size] == 0,
             "context inactive")
    || check((state[0xe5] & 1) == 0, "state inactive"))
        return 1;

    context[fw1320_profile.context_size] = 1;
    state[0xe5] = 1;
    put64(callback3, 0x38, A_CONTEXT);
    put64(callback4, 0x38, A_CONTEXT);
    fail_write_address = A_CALLBACK4 + 0x38;
    fail_write_count = 1;
    if(check(prepare_retained_callbacks(1) != 0, "prepare rollback")
    || check(get64(callback3, 0x38) == A_CONTEXT,
             "phase3 rollback")
    || check(get64(callback4, 0x38) == A_CONTEXT,
             "phase4 rollback")
    || check(!retained_callbacks_broken, "rollback remained recoverable"))
        return 1;
    puts("retained-context suspend/resume: ok");
    return 0;
}
