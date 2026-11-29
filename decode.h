#pragma once
#include "xlat.h"

#define INTR_FLAGS_ENDS_RUN      (1u << 0)
#define INTR_FLAGS_WRITE_PC      (1u << 1)
#define INTR_FLAGS_UNIMPLEMENTED (1u << 2)
#define INTR_FLAGS_UNKNOWN       (1u << 3)
#define INTR_FLAGS_UNDEFINED     (1u << 4)
#define INTR_FLAGS_UNPREDICTABLE (1u << 5)
#define INTR_FLAGS_IMPOSSIBLE    (1u << 6)
#define INTR_FLAGS_RUNTIME_ERROR (1u << 7)
#define INTR_FLAGS_THUMB         (1u << 8)
#define INTR_FLAGS_IMM_CARRY     (1u << 9)

#define PC_REG 15
#define COND_AL 0b1110

// intermediate form
struct intr {
    uint8_t insn_sz;
    uint32_t flags;
    const char *name;

    uint8_t condition;
    uint8_t family;
    uint8_t opcode;
    uint8_t set_flags;
    uint8_t dest_reg;
    uint8_t srcm_reg;
    uint8_t srcn_reg;
    uint8_t accm_reg;
    uint8_t shft_reg;
    uint8_t shft_imm;
    uint8_t shft_src;
    uint8_t shft_type;
    uint32_t imm;
    uint32_t link;
};

struct intr *decode(struct mm *mm, gmeta_t gmeta, struct intr *intr, struct hargs *hargs);
