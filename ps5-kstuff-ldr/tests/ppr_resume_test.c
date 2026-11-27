#include <stdio.h>

#include "../src/ppr/ppr_resume_policy.c"

static void print_plan(const char *name, struct ppr_resume_plan plan)
{
    printf("%s disable=%d reinstall=%d enable=%d reset=%d permit=%d\n",
           name, plan.disable_readiness, plan.reinstall_patch,
           plan.enable_readiness, plan.reset_runtime, plan.permitted);
}

int main(void)
{
    print_plan("suspend-empty",
               ppr_resume_plan_request(0x20, 1, 1, 0));
    print_plan("suspend-mounted",
               ppr_resume_plan_request(0x20, 1, 1, 1));
    print_plan("suspend-unknown",
               ppr_resume_plan_request(0x20, 1, 0, 0));
    print_plan("resume-empty-working",
               ppr_resume_plan_request(1, 1, 1, 0));
    print_plan("resume-empty-sleeping",
               ppr_resume_plan_request(1, 0, 1, 0));
    print_plan("resume-mounted",
               ppr_resume_plan_request(1, 1, 1, 2));
    print_plan("suspend-failed-empty",
               ppr_resume_plan_request(0x40, 1, 1, 0));
    print_plan("transition-sleep",
               ppr_resume_plan_transition(1, 0, 1, 0));
    print_plan("transition-wake-empty",
               ppr_resume_plan_transition(0, 1, 1, 0));
    print_plan("transition-wake-mounted",
               ppr_resume_plan_transition(0, 1, 1, 1));
    return 0;
}
