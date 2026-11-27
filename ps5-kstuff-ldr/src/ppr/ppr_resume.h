#ifndef KSTUFF_PPR_RESUME_H
#define KSTUFF_PPR_RESUME_H

typedef int (*ppr_resume_install_fn)(void);

int ppr_resume_prepare(void);
int ppr_resume_start(ppr_resume_install_fn install_patch);

#endif
