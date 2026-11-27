#include "ppr_resume.h"
#include "ppr_resume_policy.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#define PPR_CONTROL_MAGIC 0x505052504c41494eull
#define PPR_READY_MAGIC 0x5050525245414459ull
#define PPR_PROTOCOL_VERSION 8ull
#define PPR_CONTROL_READINESS 13ull
#define PPR_CONTROL_RETAINED_COUNT 14ull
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

static uint64_t ppr_control(uint64_t mode, uint64_t arg0, uint64_t arg1,
                            uint64_t arg2, uint64_t arg3)
{
    uint64_t result;
    void *gate = (unsigned char *)(uintptr_t)getpid + 7;
    register uint64_t r10 __asm__("r10") = arg1;
    register uint64_t r8 __asm__("r8") = arg2;
    register uint64_t r9 __asm__("r9") = arg3;
    __asm__ volatile(
        "call *%[gate]"
        : "=a"(result), "+r"(r10), "+r"(r8), "+r"(r9)
        : "0"(PPR_KEKCALL_SYSCALL), "D"(PPR_CONTROL_MAGIC),
          "S"(mode), "d"(arg0), "c"(arg1), [gate] "r"(gate)
        : "r11", "memory", "cc");
    return result;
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

static void handle_request(uint64_t request)
{
    uint64_t mounts = 0;
    int have_mount_count = retained_mount_count(&mounts) == 0;
    struct ppr_resume_plan plan = ppr_resume_plan_request(
        request, system_is_working(), have_mount_count, mounts);
    int success = plan.permitted;

    /* Retaining live mount callbacks needs control mode 17. Until that path
     * is installed, the policy fails closed instead of suspending with
     * pointers that firmware will invalidate. */
    if(plan.disable_readiness && publish_readiness(0, 0) != 0)
        success = 0;
    if(plan.reinstall_patch
    && (!reinstall_patch || reinstall_patch() != 0))
        success = 0;
    if(success && plan.enable_readiness
    && publish_readiness(1, plan.reset_runtime) != 0)
        success = 0;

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
            (void)publish_readiness(0, 0);
        else if(transition.reinstall_patch && reinstall_patch
             && reinstall_patch() == 0)
            (void)publish_readiness(1, transition.reset_runtime);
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
