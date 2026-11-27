#ifndef KSTUFF_PPR_RESUME_POLICY_H
#define KSTUFF_PPR_RESUME_POLICY_H

#include <stdint.h>

struct ppr_resume_plan {
    int disable_readiness;
    int reinstall_patch;
    int enable_readiness;
    int reset_runtime;
    int permitted;
};

struct ppr_resume_plan ppr_resume_plan_request(uint64_t request,
                                                int system_working,
                                                int count_valid,
                                                uint64_t retained_mounts);
struct ppr_resume_plan ppr_resume_plan_transition(int was_working,
                                                   int system_working,
                                                   int count_valid,
                                                   uint64_t retained_mounts);

#endif
