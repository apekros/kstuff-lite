#include "ppr_resume_policy.h"

#define PPR_REQUEST_RESUME 0x01ull
#define PPR_REQUEST_SUSPEND 0x20ull
#define PPR_REQUEST_SUSPEND_FAILED 0x40ull

static int retained_count_supported(int count_valid,
                                    uint64_t retained_mounts)
{
    return count_valid && retained_mounts <= 0x100;
}

struct ppr_resume_plan ppr_resume_plan_request(uint64_t request,
                                                int system_working,
                                                int count_valid,
                                                uint64_t retained_mounts)
{
    struct ppr_resume_plan plan = {0};
    int supported = retained_count_supported(count_valid, retained_mounts);
    if(request == PPR_REQUEST_SUSPEND)
    {
        plan.disable_readiness = 1;
        plan.permitted = supported;
    }
    else if(request == PPR_REQUEST_RESUME)
    {
        plan.reinstall_patch = supported && system_working;
        plan.enable_readiness = plan.reinstall_patch;
        plan.reset_runtime = plan.reinstall_patch && retained_mounts == 0;
        plan.permitted = plan.reinstall_patch;
    }
    else if(request == PPR_REQUEST_SUSPEND_FAILED)
    {
        plan.enable_readiness = supported && system_working;
        plan.permitted = plan.enable_readiness;
    }
    return plan;
}

struct ppr_resume_plan ppr_resume_plan_transition(int was_working,
                                                   int system_working,
                                                   int count_valid,
                                                   uint64_t retained_mounts)
{
    struct ppr_resume_plan plan = {0};
    if(!system_working)
    {
        plan.disable_readiness = 1;
        return plan;
    }
    if(!was_working && count_valid && retained_mounts == 0)
    {
        plan.reinstall_patch = 1;
        plan.enable_readiness = 1;
        plan.reset_runtime = 1;
        plan.permitted = 1;
    }
    return plan;
}
