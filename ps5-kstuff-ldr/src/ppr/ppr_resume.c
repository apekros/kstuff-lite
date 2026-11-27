#include "ppr_resume.h"
#include "ppr_resume_policy.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#ifdef PPR_RESUME_HOST_TEST
struct payload_args {
    intptr_t kdata_base_addr;
};
typedef struct payload_args payload_args_t;
payload_args_t *payload_get_args(void);
int kernel_copyout(uint64_t source, void *destination, size_t size);
int kernel_copyin(const void *source, uint64_t destination, size_t size);
uint64_t ppr_resume_host_control(uint64_t mode, uint64_t arg0,
                                 uint64_t arg1, uint64_t arg2,
                                 uint64_t arg3);
#else
#include <ps5/kernel.h>
#include <ps5/payload.h>
#endif

#define PPR_CONTROL_MAGIC 0x505052504c41494eull
#define PPR_READY_MAGIC 0x5050525245414459ull
#define PPR_PROTOCOL_VERSION 8ull
#define PPR_CONTROL_READINESS 13ull
#define PPR_CONTROL_RETAINED_COUNT 14ull
#define PPR_CONTROL_RETAINED_CONTEXT 16ull
#define PPR_CONTROL_RUN_RETAINED_CONTEXT 17ull
#define PPR_KEKCALL_SYSCALL 0x700000027ull

#define PPR_GATE_WORKING 0x10ull
#define PPR_REQUEST_RESUME 0x01ull
#define PPR_REQUEST_SUSPEND 0x20ull
#define PPR_REQUEST_SUSPEND_FAILED 0x40ull
#define PPR_REQUEST_MASK 0x61ull
#define PPR_RESPONSE_SUCCESS 0x1aull
#define PPR_RESPONSE_FAILURE 0x1cull

#define SYSTEM_STATE_WORKING 0x3e8u

int sceKernelCreateEventFlag(void **flag, const char *name, uint32_t attr,
                             uint64_t pattern, const void *options);
int sceKernelOpenEventFlag(void **flag, const char *name);
int sceKernelPollEventFlag(void *flag, uint64_t pattern, uint32_t mode,
                           uint64_t *result);
int sceKernelClearEventFlag(void *flag, uint64_t pattern);
int sceKernelSetEventFlag(void *flag, uint64_t pattern);
int sceKernelCloseEventFlag(void *flag);

static void *ppr_gate;
static void *system_state_flag;
static ppr_resume_install_fn reinstall_patch;
static pthread_t monitor_thread;
static int monitor_started;
static int readiness_enabled;
static int patch_validated;

enum {
    PPR_RETAINED_CONTEXT_LIMIT = 0x100,
    PPR_RETAINED_CONTEXT_SIZE = 0x1a0,
};

struct ppr_retained_callback {
    uint64_t primary_slot;
    uint64_t secondary_slot;
    uint64_t original_context;
    uint64_t shadow_context;
    uint64_t pending_context;
};

static struct ppr_retained_callback retained_callbacks[
    PPR_RETAINED_CONTEXT_LIMIT];
static uint32_t retained_callback_count;
static int retained_callbacks_armed;
static int retained_callbacks_broken;
static uint32_t ppr_firmware;

struct ppr_resume_profile {
    uint64_t kernel_base;
    uint64_t callback_registry;
    uint64_t phase3_callback;
    uint64_t phase4_callback;
    uint16_t context_state_ptr_offset;
    uint16_t context_size;
    uint16_t inner_status_offset;
};

static const struct ppr_resume_profile fw1320_profile = {
    0xffffffff80210000ull,
    0xffffffff83b96778ull,
    0xffffffff8046da60ull,
    0xffffffff8046da68ull,
    0x198, 0x1a0, 0x474,
};

void ppr_resume_set_firmware(uint32_t firmware)
{
    ppr_firmware = firmware;
}

static const struct ppr_resume_profile *ppr_resume_profile(void)
{
    return ppr_firmware == 0x13200000U ? &fw1320_profile : NULL;
}

static uint64_t relocate_kernel_address(
    const struct ppr_resume_profile *profile, uint64_t address)
{
    payload_args_t *args = payload_get_args();
    return address + (uint64_t)args->kdata_base_addr - profile->kernel_base;
}

static int read_kernel(uint64_t address, void *value, size_t size)
{
    return !address || kernel_copyout(address, value, size) != 0;
}

static int write_kernel(uint64_t address, const void *value, size_t size)
{
    return !address || kernel_copyin(value, address, size) != 0;
}

static int read_kernel_u64(uint64_t address, uint64_t *value)
{
    return read_kernel(address, value, sizeof(*value));
}

static uint64_t kstuff_call(uint64_t number, uint64_t arg0, uint64_t arg1,
                            uint64_t arg2, uint64_t arg3, uint64_t arg4,
                            uint64_t arg5)
{
#ifdef PPR_RESUME_HOST_TEST
    (void)arg0;
    if(number == PPR_KEKCALL_SYSCALL)
        return ppr_resume_host_control(arg1, arg2, arg3, arg4, arg5);
    return 1;
#else
    uint64_t result;
    void *gate = (unsigned char *)(uintptr_t)getpid + 7;
    register uint64_t r10 __asm__("r10") = arg3;
    register uint64_t r8 __asm__("r8") = arg4;
    register uint64_t r9 __asm__("r9") = arg5;
    __asm__ volatile(
        "call *%[gate]"
        : "=a"(result), "+r"(r10), "+r"(r8), "+r"(r9)
        : "0"(number), "D"(arg0), "S"(arg1), "d"(arg2),
          "c"(arg3), [gate] "r"(gate)
        : "r11", "memory", "cc");
    return result;
#endif
}

static uint64_t ppr_control(uint64_t mode, uint64_t arg0, uint64_t arg1,
                            uint64_t arg2, uint64_t arg3)
{
    return kstuff_call(PPR_KEKCALL_SYSCALL, PPR_CONTROL_MAGIC, mode,
                       arg0, arg1, arg2, arg3);
}

static int publish_readiness(int enabled, int reset)
{
    uint64_t flags = enabled ? 1ull : 0ull;
    if(enabled && reset)
        flags |= 2;
    uint64_t error = ppr_control(PPR_CONTROL_READINESS,
                                 PPR_PROTOCOL_VERSION, 0, flags,
                                 PPR_READY_MAGIC);
    if(error)
    {
        readiness_enabled = 0;
        return -1;
    }
    readiness_enabled = enabled;
    return 0;
}

static int retained_mount_count(uint64_t *count)
{
    uint64_t value = ppr_control(PPR_CONTROL_RETAINED_COUNT,
                                 PPR_PROTOCOL_VERSION, 0, 0,
                                 PPR_READY_MAGIC);
    /* Mode 14 returns the count directly. The manager only accepts values
     * representable by the 256 retained-context slots. */
    if(value > 0x100)
        return -1;
    *count = value;
    return 0;
}

static int system_is_working(void)
{
    uint64_t pattern = 0;
    if(system_state_flag
    && sceKernelPollEventFlag(system_state_flag, UINT64_MAX, 2,
                              &pattern) == 0)
        return (uint16_t)pattern == SYSTEM_STATE_WORKING;
    if(system_state_flag)
        sceKernelCloseEventFlag(system_state_flag);
    system_state_flag = NULL;
    if(sceKernelOpenEventFlag(&system_state_flag,
                              "SceSystemStateMgrInfo") < 0)
    {
        system_state_flag = NULL;
        return 0;
    }
    pattern = 0;
    if(sceKernelPollEventFlag(system_state_flag, UINT64_MAX, 2,
                              &pattern) < 0)
        return 0;
    return (uint16_t)pattern == SYSTEM_STATE_WORKING;
}

static void publish_response(uint64_t response)
{
    if(sceKernelSetEventFlag(ppr_gate, response) < 0)
        puts("[ppr-resume] failed to publish ShellCore response");
}

static int find_resume_callbacks(const struct ppr_resume_profile *profile,
                                 const char *phase_name,
                                 uint64_t callback_address,
                                 int secondary)
{
    uint64_t list = 0;
    if(read_kernel_u64(relocate_kernel_address(
                           profile, profile->callback_registry), &list))
        return -1;
    for(unsigned int list_index = 0; list && list_index < 0x100;
        list_index++)
    {
        uint64_t next;
        uint64_t name_address;
        uint64_t callbacks;
        char name[0x40] = {0};
        if(read_kernel_u64(list, &next)
        || read_kernel_u64(list + 0x30, &name_address)
        || read_kernel_u64(list + 0x40, &callbacks)
        || read_kernel(name_address, name, sizeof(name) - 1))
            return -1;
        if(strcmp(name, phase_name) != 0)
        {
            list = next;
            continue;
        }

        uint64_t wanted = relocate_kernel_address(profile, callback_address);
        for(unsigned int callback_index = 0;
            callbacks && callback_index < 0x400; callback_index++)
        {
            uint64_t callback[8];
            if(read_kernel(callbacks, callback, sizeof(callback)))
                return -1;
            uint64_t next_callback = callback[0];
            if(callback[6] == wanted)
            {
                uint64_t context = callback[7];
                uint64_t inner;
                int32_t status[2];
                if(!context
                || read_kernel_u64(context + 0x20, &inner)
                || read_kernel(inner + profile->inner_status_offset,
                               status, sizeof(status)))
                    return -1;
                if(status[0] == -3 && status[1] == -4)
                {
                    size_t record_index = retained_callback_count;
                    if(secondary)
                    {
                        for(record_index = 0;
                            record_index < retained_callback_count;
                            record_index++)
                            if(retained_callbacks[record_index]
                                   .original_context == context)
                                break;
                        if(record_index == retained_callback_count
                        || retained_callbacks[record_index].secondary_slot)
                            return -1;
                        retained_callbacks[record_index].secondary_slot =
                            callbacks + 0x38;
                    }
                    else
                    {
                        if(record_index == PPR_RETAINED_CONTEXT_LIMIT)
                            return -1;
                        retained_callbacks[record_index].primary_slot =
                            callbacks + 0x38;
                        retained_callbacks[record_index].original_context =
                            context;
                        retained_callback_count++;
                    }
                }
            }
            callbacks = next_callback;
        }
        return 0;
    }
    return -1;
}

static int rollback_callback_slots(size_t installed)
{
    int failed = 0;
    while(installed)
    {
        struct ppr_retained_callback *record =
            &retained_callbacks[--installed];
        if(write_kernel(record->primary_slot,
                        &record->original_context, sizeof(uint64_t)))
            failed = 1;
        if(record->secondary_slot
        && write_kernel(record->secondary_slot,
                        &record->original_context, sizeof(uint64_t)))
            failed = 1;
    }
    return failed ? -1 : 0;
}

static int prepare_retained_callbacks(uint64_t mount_count)
{
    const struct ppr_resume_profile *profile = ppr_resume_profile();
    if(!profile || !mount_count
    || mount_count > PPR_RETAINED_CONTEXT_LIMIT
    || retained_callbacks_armed || retained_callback_count
    || retained_callbacks_broken)
        return -1;
    memset(retained_callbacks, 0, sizeof(retained_callbacks));
    if(find_resume_callbacks(profile, "system_resume_phase3",
                             profile->phase3_callback, 0)
    || find_resume_callbacks(profile, "system_resume_phase4",
                             profile->phase4_callback, 1)
    || retained_callback_count != mount_count)
        goto fail;

    uint64_t first_shadow = ppr_control(PPR_CONTROL_RETAINED_CONTEXT,
                                        PPR_PROTOCOL_VERSION, 0, 0,
                                        PPR_READY_MAGIC);
    uint64_t last_shadow = ppr_control(PPR_CONTROL_RETAINED_CONTEXT,
                                       PPR_PROTOCOL_VERSION, 0,
                                       mount_count - 1, PPR_READY_MAGIC);
    if(first_shadow >= 0x0000800000000000ull || (first_shadow & 7)
    || last_shadow != first_shadow
                    + (mount_count - 1) * PPR_RETAINED_CONTEXT_SIZE)
        goto fail;

    for(size_t i = 0; i < retained_callback_count; i++)
    {
        struct ppr_retained_callback *record = &retained_callbacks[i];
        unsigned char context[PPR_RETAINED_CONTEXT_SIZE];
        unsigned char verify[PPR_RETAINED_CONTEXT_SIZE];
        uint64_t current;
        if(read_kernel(record->original_context, context, sizeof(context)))
            goto fail;
        uint32_t *ids = (uint32_t *)(void *)(context + 0x38);
        if(ids[0] == UINT32_MAX || ids[1] == UINT32_MAX)
            goto fail;
        ids[0] = UINT32_MAX;
        record->shadow_context = first_shadow
                               + i * PPR_RETAINED_CONTEXT_SIZE;
        memcpy((void *)(uintptr_t)record->shadow_context,
               context, sizeof(context));
        memcpy(verify, (const void *)(uintptr_t)record->shadow_context,
               sizeof(verify));
        if(memcmp(context, verify, sizeof(context)) != 0
        || read_kernel_u64(record->primary_slot, &current)
        || current != record->original_context
        || (record->secondary_slot
            && (read_kernel_u64(record->secondary_slot, &current)
                || current != record->original_context)))
            goto fail;
    }

    for(size_t i = 0; i < retained_callback_count; i++)
    {
        struct ppr_retained_callback *record = &retained_callbacks[i];
        if(write_kernel(record->primary_slot,
                        &record->shadow_context, sizeof(uint64_t))
        || (record->secondary_slot
            && write_kernel(record->secondary_slot,
                            &record->shadow_context, sizeof(uint64_t))))
        {
            if(rollback_callback_slots(i + 1))
                retained_callbacks_broken = 1;
            goto fail;
        }
    }
    retained_callbacks_armed = 1;
    return 0;

fail:
    if(!retained_callbacks_broken)
    {
        memset(retained_callbacks, 0, sizeof(retained_callbacks));
        retained_callback_count = 0;
    }
    return -1;
}

static int restore_retained_callbacks(void)
{
    const struct ppr_resume_profile *profile = ppr_resume_profile();
    if(!profile || !retained_callbacks_armed || !retained_callback_count
    || retained_callbacks_broken)
        return -1;
    for(size_t i = 0; i < retained_callback_count; i++)
    {
        struct ppr_retained_callback *record = &retained_callbacks[i];
        uint64_t current;
        uint64_t state;
        uint8_t context_active;
        uint8_t state_active;
        record->pending_context = 0;
        if(read_kernel_u64(record->primary_slot, &current)
        || current != record->shadow_context
        || (record->secondary_slot
            && (read_kernel_u64(record->secondary_slot, &current)
                || current != record->shadow_context))
        || read_kernel_u64(record->original_context
                           + profile->context_state_ptr_offset, &state)
        || read_kernel(record->original_context + profile->context_size,
                       &context_active, sizeof(context_active))
        || read_kernel(state + 0xe5, &state_active, sizeof(state_active))
        || context_active > 1 || (state_active & 1) != context_active)
            return -1;
        if(context_active)
            record->pending_context = record->original_context;
    }

    size_t restored = 0;
    for(; restored < retained_callback_count; restored++)
    {
        struct ppr_retained_callback *record =
            &retained_callbacks[restored];
        if(write_kernel(record->primary_slot,
                        &record->original_context, sizeof(uint64_t))
        || (record->secondary_slot
            && write_kernel(record->secondary_slot,
                            &record->original_context, sizeof(uint64_t))))
            break;
    }
    if(restored != retained_callback_count)
    {
        size_t touched = restored + 1;
        while(touched)
        {
            struct ppr_retained_callback *record =
                &retained_callbacks[--touched];
            if(write_kernel(record->primary_slot,
                            &record->shadow_context, sizeof(uint64_t))
            || (record->secondary_slot
                && write_kernel(record->secondary_slot,
                                &record->shadow_context,
                                sizeof(uint64_t))))
                retained_callbacks_broken = 1;
        }
        return -1;
    }
    retained_callbacks_armed = 0;
    return 0;
}

static void discard_retained_callbacks(void)
{
    if(retained_callbacks_armed || retained_callbacks_broken)
        return;
    memset(retained_callbacks, 0, sizeof(retained_callbacks));
    retained_callback_count = 0;
}

static int run_retained_callbacks(void)
{
    const struct ppr_resume_profile *profile = ppr_resume_profile();
    if(!profile)
        return -1;
    for(size_t i = 0; i < retained_callback_count; i++)
    {
        struct ppr_retained_callback *record = &retained_callbacks[i];
        if(!record->pending_context)
            continue;
        if(ppr_control(PPR_CONTROL_RUN_RETAINED_CONTEXT,
                       PPR_PROTOCOL_VERSION, 0,
                       record->pending_context, PPR_READY_MAGIC) != 0)
            return -1;
        uint64_t state;
        uint8_t context_active = 1;
        uint8_t state_active = 1;
        if(read_kernel_u64(record->pending_context
                           + profile->context_state_ptr_offset, &state)
        || read_kernel(record->pending_context + profile->context_size,
                       &context_active, sizeof(context_active))
        || read_kernel(state + 0xe5, &state_active, sizeof(state_active))
        || context_active != 0 || (state_active & 1) != 0)
            return -1;
        record->pending_context = 0;
    }
    memset(retained_callbacks, 0, sizeof(retained_callbacks));
    retained_callback_count = 0;
    return 0;
}

static void handle_request(uint64_t request)
{
    uint64_t mounts = 0;
    int have_mount_count = retained_mount_count(&mounts) == 0;
    int working = system_is_working();
    struct ppr_resume_plan plan = ppr_resume_plan_request(
        request, working, have_mount_count, mounts);
    int success = 0;

    if(!plan.permitted)
        goto done;
    if(request == PPR_REQUEST_SUSPEND)
    {
        patch_validated = 0;
        if(publish_readiness(0, 0) == 0 && have_mount_count)
            success = mounts == 0
                   || prepare_retained_callbacks(mounts) == 0;
    }
    else if(request == PPR_REQUEST_RESUME)
    {
        if(have_mount_count && working && reinstall_patch)
        {
            if(mounts == 0)
                success = (patch_validated || reinstall_patch() == 0)
                       && publish_readiness(1, plan.reset_runtime) == 0;
            else if(mounts == retained_callback_count
                 && ((!retained_callbacks_armed && retained_callback_count)
                     || restore_retained_callbacks() == 0)
                 && (patch_validated || reinstall_patch() == 0)
                 && publish_readiness(1, 0) == 0
                 && run_retained_callbacks() == 0)
                success = 1;
            if(success)
                patch_validated = 1;
        }
    }
    else if(request == PPR_REQUEST_SUSPEND_FAILED)
    {
        if(have_mount_count && working
        && (mounts == 0
            || (mounts == retained_callback_count
                && ((!retained_callbacks_armed && retained_callback_count)
                    || restore_retained_callbacks() == 0)))
        && publish_readiness(1, 0) == 0)
        {
            if(mounts)
                discard_retained_callbacks();
            patch_validated = 1;
            success = 1;
        }
    }

done:
    if(!success && request != PPR_REQUEST_SUSPEND)
        (void)publish_readiness(0, 0);
    if(retained_callbacks_broken)
        puts("[ppr-resume] callback rollback failed, reboot required");
    publish_response(success ? PPR_RESPONSE_SUCCESS : PPR_RESPONSE_FAILURE);
}

static void *ppr_power_monitor(void *unused)
{
    (void)unused;
    int was_working = system_is_working();
    for(;;)
    {
        int working = system_is_working();
        uint64_t mounts = 0;
        int have_mount_count = 0;
        if(working && !was_working)
            have_mount_count = retained_mount_count(&mounts) == 0;
        struct ppr_resume_plan transition = ppr_resume_plan_transition(
            was_working, working, have_mount_count, mounts);
        if(transition.disable_readiness && readiness_enabled)
        {
            patch_validated = 0;
            (void)publish_readiness(0, 0);
        }
        else if(transition.reinstall_patch && reinstall_patch
             && reinstall_patch() == 0)
        {
            patch_validated = 1;
            (void)publish_readiness(1, transition.reset_runtime);
        }
        was_working = working;

        uint64_t pattern = 0;
        if(sceKernelPollEventFlag(ppr_gate, PPR_REQUEST_MASK, 2,
                                  &pattern) == 0)
        {
            uint64_t request = pattern & PPR_REQUEST_MASK;
            if(request && (working || request != PPR_REQUEST_RESUME))
            {
                if(sceKernelClearEventFlag(ppr_gate,
                                           ~PPR_REQUEST_MASK) < 0)
                    publish_response(PPR_RESPONSE_FAILURE);
                else if(request == PPR_REQUEST_RESUME
                     || request == PPR_REQUEST_SUSPEND
                     || request == PPR_REQUEST_SUSPEND_FAILED)
                    handle_request(request);
                else
                    publish_response(PPR_RESPONSE_FAILURE);
            }
        }
        usleep(10000);
    }
    return NULL;
}

int ppr_resume_prepare(void)
{
    if(ppr_gate)
        return 0;
    if(kstuff_call(0xffffffff00000027ull, 0, 0, 0, 0, 0, 0) == 0)
    {
        puts("[ppr-resume] kstuff is already resident");
        return -1;
    }
    if(sceKernelCreateEventFlag(&ppr_gate, "KstuffPprResume", 0x121,
                                PPR_GATE_WORKING, NULL) < 0)
    {
        ppr_gate = NULL;
        puts("[ppr-resume] cannot create gate");
        return -1;
    }
    return 0;
}

int ppr_resume_start(ppr_resume_install_fn install_patch)
{
    if(monitor_started)
        return 0;
    if(!ppr_gate || !install_patch)
        return -1;
    reinstall_patch = install_patch;
    if(sceKernelOpenEventFlag(&system_state_flag,
                              "SceSystemStateMgrInfo") < 0)
    {
        system_state_flag = NULL;
        (void)publish_readiness(0, 0);
        return -1;
    }
    if(system_is_working())
    {
        patch_validated = 1;
        if(publish_readiness(1, 0) != 0)
            goto fail;
    }
    else
        (void)publish_readiness(0, 0);
    if(pthread_create(&monitor_thread, NULL, ppr_power_monitor, NULL) != 0)
        goto fail;
    pthread_detach(monitor_thread);
    monitor_started = 1;
    return 0;

fail:
    sceKernelCloseEventFlag(system_state_flag);
    system_state_flag = NULL;
    (void)publish_readiness(0, 0);
    return -1;
}
