#include "ppr_resume_policy.h"

#define PPR_REQUEST_RESUME 0x01ull
#define PPR_REQUEST_SUSPEND 0x20ull
#define PPR_REQUEST_SUSPEND_FAILED 0x40ull

static int safe_without_retained_contexts(int count_valid,
                                          uint64_t retained_mounts)
{
    return count_valid && retained_mounts == 0;
}

struct ppr_resume_plan ppr_resume_plan_request(uint64_t request,
                                                int system_working,
                                                int count_valid,
                                                uint64_t retained_mounts)
{
    struct ppr_resume_plan plan = {0};
    int safe = safe_without_retained_contexts(count_valid, retained_mounts);
    if(request == PPR_REQUEST_SUSPEND)
    {
        plan.disable_readiness = 1;
        plan.permitted = safe;
    }
    else if(request == PPR_REQUEST_RESUME)
    {
        plan.reinstall_patch = safe && system_working;
        plan.enable_readiness = plan.reinstall_patch;
        plan.reset_runtime = plan.reinstall_patch;
        plan.permitted = plan.reinstall_patch;
    }
    else if(request == PPR_REQUEST_SUSPEND_FAILED)
    {
        plan.enable_readiness = safe && system_working;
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
    if(!was_working
    && safe_without_retained_contexts(count_valid, retained_mounts))
    {
        plan.reinstall_patch = 1;
        plan.enable_readiness = 1;
        plan.reset_runtime = 1;
        plan.permitted = 1;
    }
    return plan;
}
