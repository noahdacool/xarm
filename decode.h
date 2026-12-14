#pragma once
#include "mm.h"

#define INTR_FLAGS_ENDS_RUN      (1u << 0)
#define INTR_FLAGS_WRITE_PC      (1u << 1)
#define INTR_FLAGS_THUMB         (1u << 2)
#define INTR_FLAGS_IMM_CARRY     (1u << 3)
#define INTR_FLAGS_SET_FLAGS     (1u << 4)
#define INTR_FLAGS_WRITEBACK     (1u << 5)
#define INTR_FLAGS_LDST_ADD      (1u << 6)
#define INTR_FLAGS_LDST_INDEX    (1u << 7)
#define INTR_FLAGS_LINK          (1u << 8)

#define COND_EQ 0b0000
#define COND_NE 0b0001
#define COND_CS 0b0010
#define COND_CC 0b0011
#define COND_MI 0b0100
#define COND_PL 0b0101
#define COND_VS 0b0110
#define COND_VC 0b0111
#define COND_HI 0b1000
#define COND_LS 0b1001
#define COND_GE 0b1010
#define COND_LT 0b1011
#define COND_GT 0b1100
#define COND_LE 0b1101
#define COND_AL 0b1110

enum intr_status {
    INTR_STATUS_OK,
    INTR_STATUS_UNIMPLEMENTED,
    INTR_STATUS_UNKNOWN,
    INTR_STATUS_UNDEFINED,
    INTR_STATUS_UNPREDICTABLE,
    INTR_STATUS_IMPOSSIBLE,
    INTR_STATUS_ERROR,
};

enum intr_family {
    INTR_FAM_DATAPROC,
    INTR_FAM_MULTIPLY,
    INTR_FAM_LOADSTORE,
    INTR_FAM_LOADSTOREMULTI,
    INTR_FAM_BRANCH,
    INTR_FAM_SYSTEM,
    INTR_FAM_MISCELLANEOUS,
};

enum intr_opcode {
    DATAPROC_AND,
    DATAPROC_EOR,
    DATAPROC_SUB,
    DATAPROC_RSB,
    DATAPROC_ADD,
    DATAPROC_ADC,
    DATAPROC_SBC,
    DATAPROC_RSC,
    DATAPROC_TST,
    DATAPROC_TEQ,
    DATAPROC_CMP,
    DATAPROC_CMN,
    DATAPROC_ORR,
    DATAPROC_MOV,
    DATAPROC_MOVT,
    DATAPROC_BIC,
    DATAPROC_MVN,
    MULTIPLY_MUL,
    MULTIPLY_MLA,
    MULTIPLY_MLS,
    MULTIPLY_UMULL,
    MULTIPLY_UMLAL,
    MULTIPLY_UMAAL,
    MULTIPLY_SMULL,
    MULTIPLY_SMLAL,
    LOADSTOREMULTI_STMIA,
    LOADSTOREMULTI_STMIB,
    LOADSTOREMULTI_STMDA,
    LOADSTOREMULTI_STMDB,
    LOADSTOREMULTI_LDMIA,
    LOADSTOREMULTI_LDMIB,
    LOADSTOREMULTI_LDMDA,
    LOADSTOREMULTI_LDMDB,
    LOADSTORE_LDR,
    LOADSTORE_LDRB,
    LOADSTORE_LDRD,
    LOADSTORE_LDRH,
    LOADSTORE_LDRSB,
    LOADSTORE_LDRSH,
    LOADSTORE_STR,
    LOADSTORE_STRB,
    LOADSTORE_STRD,
    LOADSTORE_STRH,
    BRANCH_B,
    BRANCH_BL,
    SYSTEM_DMB,
    SYSTEM_SVC,
    SYSTEM_UDF,
    MISCELLANEOUS_CLZ,
};

enum intr_opkind {
    OPKIND_IMM,
    OPKIND_REG,
    OPKIND_REG_SHIFTED_REG,
};

enum shft_type {
    SHFT_LSL,
    SHFT_LSR,
    SHFT_ASR,
    SHFT_ROR,
    SHFT_RRX,
};

// intermediate form
struct intr {
    gaddr_t gaddr;
    uint8_t insn_sz;
    uint32_t flags;
    enum intr_status status;
    const char *name;

    enum intr_family family;
    enum intr_opcode opcode;
    enum intr_opkind opkind;
    uint8_t condition;
    uint8_t dest_reg;
    uint8_t dsth_reg;     // high word of a 64-bit result (RdHi); dest_reg holds RdLo
    uint8_t srcm_reg;
    uint8_t srcn_reg;
    uint8_t accm_reg;
    uint8_t shft_reg;
    uint8_t shft_amt;
    uint8_t shft_src;
    enum shft_type shft_type;
    uint32_t imm;
    uint16_t reg_list;
};

struct intr *decode(struct mm *mm, gmeta_t gmeta, struct intr *intr, struct hargs *hargs);

/* S. D. G. */
