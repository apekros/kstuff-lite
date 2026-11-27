#ifndef KSTUFF_PPR_RESUME_H
#define KSTUFF_PPR_RESUME_H

#include <stdint.h>

typedef int (*ppr_resume_install_fn)(void);

void ppr_resume_set_firmware(uint32_t firmware);
int ppr_resume_prepare(void);
int ppr_resume_start(ppr_resume_install_fn install_patch);

#endif
