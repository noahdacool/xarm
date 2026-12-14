#pragma once
#include "elf.h"

#define CPU_REG_SP 13
#define CPU_REG_LR 14
#define CPU_REG_PC 15

struct cpu {
    uint32_t reg[16];
    uint8_t apsr_n;
    uint8_t apsr_z;
    uint8_t apsr_c;
    uint8_t apsr_v;
};

struct cpu *proc_setup(struct mm *mm, const struct elf *elf, const struct hargs *hargs);

/* S. D. G. */
