#include "decode.h"
#include "proc.h"
#include "util.h"
#include "macros.h"

// ARM decoding is based on "ARM Architecture Reference Manual: ARMv7-A and ARMv7-R edition" (DDI 0406C).
// Function names match the section numbers in the manual.

// Manual A5.2.4 - ARMExpandImm
static uint32_t arm_expand_imm(uint32_t imm12) {
    uint32_t rot = bits(imm12, 11, 8) * 2;
    uint32_t val = bits(imm12,  7, 0);
    return rot ? (val >> rot) | (val << (32 - rot)) : val;
}

// Manual A8.4.3 - DecodeImmShift
static enum shft_type decode_imm_shift(uint32_t shft_type_raw, uint32_t *amt) {
    switch (shft_type_raw) {
    case 0b00:
        return SHFT_LSL;
        break;
    case 0b01:
        if (!*amt) *amt = 32;
        return SHFT_LSR;
        break;
    case 0b10:
        if (!*amt) *amt = 32;
        return SHFT_ASR;
        break;
    case 0b11:
        if (!*amt) {
            *amt = 1;
            return SHFT_RRX;
        }
        return SHFT_ROR;
        break;
    default:
        warning("Invalid shift type %u", shft_type_raw);
        break;
    }
    return SHFT_LSL;
}

// Manual A8.4.3 - DecodeRegShift
static enum shft_type decode_reg_shift(uint32_t *shft_type_raw) {
    switch (*shft_type_raw) {
    case 0b00:
        return SHFT_LSL;
        break;
    case 0b01:
        return SHFT_LSR;
        break;
    case 0b10:
        return SHFT_ASR;
        break;
    case 0b11:
        return SHFT_ROR;
        break;
    default:
        warning("Invalid shift type %u", *shft_type_raw);
        break;
    }
    return SHFT_LSL;
}

// Manual P.5.3 - BitCount
static uint8_t bit_count(uint32_t val) {
    uint8_t count = 0;
    for (; val; val >>= 1) count += val & 1;
    return count;
}

// Manual P.5.3 - SignExtend
static uint32_t sign_extend(uint32_t val, int nbits) {
    uint32_t sign = 1u << (nbits - 1);
    return (val ^ sign) - sign;
}

// This instruction appears to be valid, but it not yet supported by the decoder.
static void unimplemented(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->status = INTR_STATUS_UNIMPLEMENTED;
    intr->name = name;
}

// This instruction does not match any known encoding.
static void unknown(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->status = INTR_STATUS_UNKNOWN;
    intr->name = name;
}

// This instruction is classified as undefined in the ARM architecture reference manual.
static void undefined(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->status = INTR_STATUS_UNDEFINED;
    intr->name = name;
}

// This instruction is classified as unpredictable in the ARM architecture reference manual.
static void unpredictable(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->status = INTR_STATUS_UNPREDICTABLE;
    intr->name = name;
}

// This instruction may have caused a logic error in the decoder.
static void impossible(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->status = INTR_STATUS_IMPOSSIBLE;
    intr->name = name;
}

// Manual A8.8.1 - ADC (immediate)
//   - ADC{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 0101 S Rn Rd imm12
static void decode_a_8_8_1_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010101) {
        impossible(insn, intr, "ADC (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "ADC (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADC;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.2 - ADC (register)
//   - ADC{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 0101 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_2_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000101 || bit(insn, 4) != 0) {
        impossible(insn, intr, "ADC (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "ADC (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADC;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.3 - ADC (register-shifted register)
//   - ADC{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 0101 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_3_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000101 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "ADC (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "ADC (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "ADC (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADC;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.9 - ADD (SP plus immediate)
//   - ADD{S}<c> <Rd>, SP, #<const>
//   - cond 00 1 0100 S 1101 Rd imm12
static void decode_a_8_8_9_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010100 || bits(insn, 19, 16) != 0b1101) {
        impossible(insn, intr, "ADD (SP plus immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "ADD (SP plus immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADD;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = CPU_REG_SP;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.11 - ADD (SP plus register, ARM)
//   - ADD{S}<c> <Rd>, SP, <Rm>{, <shift>}
//   - cond 00 0 0100 S 1101 Rd imm5 type(2) 0 Rm
static void decode_a_8_8_11_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000100 || bits(insn, 19, 16) != 0b1101 || bit(insn, 4) != 0) {
        impossible(insn, intr, "ADD (SP plus register, ARM)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "ADD (SP plus register, ARM)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADD;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = CPU_REG_SP;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.5 - ADD (immediate, ARM)
//   - ADD{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 0100 S Rn Rd imm12
static void decode_a_8_8_5_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010100) {
        impossible(insn, intr, "ADD (immediate, ARM)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rn == CPU_REG_PC && !s) {
        impossible(insn, intr, "ADD (immediate, ARM)");
        return;
    }

    if (rn == CPU_REG_SP) {
        decode_a_8_8_9_a1(insn, intr);
        return;
    }

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "ADD (immediate, ARM)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADD;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.7 - ADD (register, ARM)
//   - ADD{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 0100 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_7_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000100 || bit(insn, 4) != 0) {
        impossible(insn, intr, "ADD (register, ARM)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    if (rn == CPU_REG_SP) {
        decode_a_8_8_11_a1(insn, intr);
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "ADD (register, ARM)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADD;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.8 - ADD (register-shifted register)
//   - ADD{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 0100 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_8_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000100 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "ADD (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "ADD (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "ADD (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADD;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.12 - ADR A1
//   - ADR<c> <Rd>, <label>
//   - cond 0010 1000 1111 Rd imm12
static void decode_a_8_8_12_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 16) != 0b001010001111) {
        impossible(insn, intr, "ADR A1");
        return;
    }

    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    intr->name      = "ADR A1";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ADD;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = CPU_REG_PC;
    intr->imm       = arm_expand_imm(imm12);

    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.12 - ADR A2
//   - ADR<c> <Rd>, <label>
//   - cond 0010 0100 1111 Rd imm12
static void decode_a_8_8_12_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 16) != 0b001001001111) {
        impossible(insn, intr, "ADR A2");
        return;
    }

    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    intr->name      = "ADR A2";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SUB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = CPU_REG_PC;
    intr->imm       = arm_expand_imm(imm12);

    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.13 - AND (immediate)
//   - AND{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 0000 S Rn Rd imm12
static void decode_a_8_8_13_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010000) {
        impossible(insn, intr, "AND (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "AND (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_AND;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                       intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC)        intr->flags |= INTR_FLAGS_WRITE_PC;
    if (bits(imm12, 11, 8) != 0) intr->flags |= INTR_FLAGS_IMM_CARRY;
}

// Manual A8.8.14 - AND (register)
//   - AND{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 0000 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_14_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000000 || bit(insn, 4) != 0) {
        impossible(insn, intr, "AND (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "AND (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_AND;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.15 - AND (register-shifted register)
//  - AND{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//  - cond 00 0 0000 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_15_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000000 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "AND (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "AND (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "AND (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_AND;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.16 - ASR (immediate)
//   - ASR{S}<c> <Rd>, <Rm>, #<imm>
//   - cond 00 0 1101 S 0000 Rd imm5 100 Rm
static void decode_a_8_8_16_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 6, 4) != 0b100) {
        impossible(insn, intr, "ASR (immediate)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(0b10, &amt);

    intr->name      = "ASR (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.17 - ASR (register)
//   - ASR{S}<c> <Rd>, <Rn>, <Rm>
//   - cond 00 0 1101 S 0000 Rd Rm 0101 Rn
static void decode_a_8_8_17_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 7, 4) != 0b0101) {
        impossible(insn, intr, "ASR (register)");
        return;
    }

    uint32_t s  = bit (insn, 20);
    uint32_t rd = bits(insn, 15, 12);
    uint32_t rm = bits(insn, 11,  8);
    uint32_t rn = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "ASR (register)");
        return;
    }

    intr->name      = "ASR (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rn;
    intr->shft_reg  = rm;
    intr->shft_type = SHFT_ASR;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.18 - B
//   - B<c> <label>
//   - cond 1010 imm24
static void decode_a_8_8_18_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b1010) {
        impossible(insn, intr, "B");
        return;
    }

    uint32_t imm24 = bits(insn, 23,  0);

    intr->name      = "B";
    intr->family    = INTR_FAM_BRANCH;
    intr->opcode    = BRANCH_B;
    intr->opkind    = OPKIND_IMM;
    intr->imm       = sign_extend(imm24 << 2, 26);

    intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.21 - BIC (immediate)
//   - BIC{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 1110 S Rn Rd imm12
static void decode_a_8_8_21_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0011110) {
        impossible(insn, intr, "BIC (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "BIC (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_BIC;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                       intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC)        intr->flags |= INTR_FLAGS_WRITE_PC;
    if (bits(imm12, 11, 8) != 0) intr->flags |= INTR_FLAGS_IMM_CARRY;
}

// Manual A8.8.22 - BIC (register)
//   - BIC{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 1110 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_22_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001110 || bit(insn, 4) != 0) {
        impossible(insn, intr, "BIC (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "BIC (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_BIC;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.23 - BIC (register-shifted register)
//   - BIC{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 1110 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_23_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001110 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "BIC (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "BIC (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "BIC (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_BIC;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.25 - BL, BLX (immediate) A1
//   - BL<c> <label>
//   - cond 1011 imm24
static void decode_a_8_8_25_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b1011) {
        impossible(insn, intr, "BL, BLX (immediate) A1");
        return;
    }

    uint32_t imm24 = bits(insn, 23,  0);

    intr->name      = "BL, BLX (immediate) A1";
    intr->family    = INTR_FAM_BRANCH;
    intr->opcode    = BRANCH_BL;
    intr->opkind    = OPKIND_IMM;
    intr->imm       = sign_extend(imm24 << 2, 26);

    intr->flags |= INTR_FLAGS_LINK;
    intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.25 - BL, BLX (immediate) A2
//   - BLX <label>
//   - 1111 101 H imm24
static void decode_a_8_8_25_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 31, 25) != 0b1111101) {
        impossible(insn, intr, "BL, BLX (immediate) A2");
        return;
    }

    uint32_t h     = bit (insn, 24);
    uint32_t imm24 = bits(insn, 23,  0);

    intr->name      = "BL, BLX (immediate) A2";
    intr->family    = INTR_FAM_BRANCH;
    intr->opcode    = BRANCH_BL;
    intr->opkind    = OPKIND_IMM;
    intr->imm       = sign_extend((imm24 << 2) | (h << 1), 26) | 1;

    intr->flags |= INTR_FLAGS_LINK;
    intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.26 - BLX (register)
//   - BLX<c> <Rm>
//   - cond 0001 0010 1111 1111 1111 0011 Rm
static void decode_a_8_8_26_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 4) != 0b000100101111111111110011) {
        impossible(insn, intr, "BLX (register)");
        return;
    }

    uint32_t rm = bits(insn, 3, 0);

    if (rm == CPU_REG_PC) {
        unpredictable(insn, intr, "BLX (register)");
        return;
    }

    intr->name     = "BLX (register)";
    intr->family   = INTR_FAM_BRANCH;
    intr->opcode   = BRANCH_BL;
    intr->opkind   = OPKIND_REG;
    intr->srcm_reg = rm;

    intr->flags |= INTR_FLAGS_LINK;
    intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.27 - BX
//   - BX<c> <Rm>
//   - cond 0001 0010 1111 1111 1111 0001 Rm
static void decode_a_8_8_27_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 4) != 0b000100101111111111110001) {
        impossible(insn, intr, "BX");
        return;
    }

    uint32_t rm = bits(insn, 3, 0);

    intr->name     = "BX";
    intr->family   = INTR_FAM_BRANCH;
    intr->opcode   = BRANCH_B;
    intr->opkind   = OPKIND_REG;
    intr->srcm_reg = rm;

    intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.33 - CLZ
//   - CLZ<c> <Rd>, <Rm>
//   - cond 0001 0110 1111 Rd 1111 0001 Rm
static void decode_a_8_8_33_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 16) != 0b000101101111 || bits(insn, 11, 4) != 0b11110001) {
        impossible(insn, intr, "CLZ");
        return;
    }

    uint32_t rd = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "CLZ");
        return;
    }

    intr->name      = "CLZ";
    intr->family    = INTR_FAM_MISCELLANEOUS;
    intr->opcode    = MISCELLANEOUS_CLZ;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
}

// Manual A8.8.34 - CMN (immediate)
//   - CMN<c> <Rn>, #<const>
//   - cond 00 1 1011 1 Rn 0000 imm12
static void decode_a_8_8_34_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00110111 || bits(insn, 15, 12) != 0b0000) {
        impossible(insn, intr, "CMN (immediate)");
        return;
    }

    uint32_t rn    = bits(insn, 19, 16);
    uint32_t imm12 = bits(insn, 11,  0);

    intr->name      = "CMN (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_CMN;
    intr->opkind    = OPKIND_IMM;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.35 - CMN (register)
//   - CMN<c> <Rn>, <Rm>{, <shift>}
//   - cond 00 0 1011 1 Rn 0000 imm5 type(2) 0 Rm
static void decode_a_8_8_35_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00010111 || bits(insn, 15, 12) != 0b0000 || bit(insn, 4) != 0) {
        impossible(insn, intr, "CMN (register)");
        return;
    }

    uint32_t rn   = bits(insn, 19, 16);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "CMN (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_CMN;
    intr->opkind    = OPKIND_REG;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.36 - CMN (register-shifted register)
//   - CMN<c> <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 1011 1 Rn 0000 Rs 0 type(2) 1 Rm
static void decode_a_8_8_36_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00010111 || bits(insn, 15, 12) != 0b0000 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "CMN (register-shifted register)");
        return;
    }

    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "CMN (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "CMN (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_CMN;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.37 - CMP (immediate)
//   - CMP<c> <Rn>, #<const>
//   - cond 00 1 1010 1 Rn 0000 imm12
static void decode_a_8_8_37_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00110101 || bits(insn, 15, 12) != 0b0000) {
        impossible(insn, intr, "CMP (immediate)");
        return;
    }

    uint32_t rn    = bits(insn, 19, 16);
    uint32_t imm12 = bits(insn, 11,  0);

    intr->name      = "CMP (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_CMP;
    intr->opkind    = OPKIND_IMM;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.38 - CMP (register)
//   - CMP<c> <Rn>, <Rm>{, <shift>}
//   - cond 00 0 1010 1 Rn 0000 imm5 type(2) 0 Rm
static void decode_a_8_8_38_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00010101 || bits(insn, 15, 12) != 0b0000 || bit(insn, 4) != 0) {
        impossible(insn, intr, "CMP (register)");
        return;
    }

    uint32_t rn   = bits(insn, 19, 16);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "CMP (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_CMP;
    intr->opkind    = OPKIND_REG;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.39 - CMP (register-shifted register)
//   - CMP<c> <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 1010 1 Rn 0000 Rs 0 type(2) 1 Rm
static void decode_a_8_8_39_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00010101 || bits(insn, 15, 12) != 0b0000 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "CMP (register-shifted register)");
        return;
    }

    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "CMP (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "CMP (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_CMP;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.43 - DMB
//   - DMB <option>
//   - 1111 0101 0111 1111 1111 0000 0101 option(4)
static void decode_a_8_8_43_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 31, 4) != 0b1111010101111111111100000101) {
        impossible(insn, intr, "DMB");
        return;
    }

    uint32_t option = bits(insn, 3, 0);

    intr->name   = "DMB";
    intr->family = INTR_FAM_SYSTEM;
    intr->opcode = SYSTEM_DMB;
    intr->opkind = OPKIND_IMM;
    intr->imm    = option;
}

// Manual A8.8.46 - EOR (immediate)
//   - EOR{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 0001 S Rn Rd imm12
static void decode_a_8_8_46_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010001) {
        impossible(insn, intr, "EOR (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "EOR (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_EOR;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                       intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC)        intr->flags |= INTR_FLAGS_WRITE_PC;
    if (bits(imm12, 11, 8) != 0) intr->flags |= INTR_FLAGS_IMM_CARRY;
}

// Manual A8.8.47 - EOR (register)
//   - EOR{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 0001 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_47_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000001 || bit(insn, 4) != 0) {
        impossible(insn, intr, "EOR (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "EOR (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_EOR;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.48 - EOR (register-shifted register)
//   - EOR{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 0001 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_48_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000001 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "EOR (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "EOR (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "EOR (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_EOR;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.58 - LDM/LDMIA/LDMFD (ARM)
//   - LDM<c> <Rn>{!}, <registers>
//   - cond 100010 W 1 Rn register_list(16)
static void decode_a_8_8_58_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b100010 || bit(insn, 20) != 1) {
        impossible(insn, intr, "LDM/LDMIA/LDMFD (ARM)");
        return;
    }

    uint32_t w        = bit (insn, 21);
    uint32_t rn       = bits(insn, 19, 16);
    uint32_t reg_list = bits(insn, 15,  0);

    if (w == 1 && rn == 0b1101 && bit_count(reg_list) > 1) {
        impossible(insn, intr, "SEE POP (ARM)");
        return;
    }

    if (rn == CPU_REG_PC || bit_count(reg_list) < 1 ||
        (w && bit(reg_list, rn))) {
        unpredictable(insn, intr, "LDM/LDMIA/LDMFD (ARM)");
        return;
    }

    intr->name     = "LDM/LDMIA/LDMFD (ARM)";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_LDMIA;
    intr->srcn_reg = rn;
    intr->reg_list = reg_list;

    if (w)                         intr->flags |= INTR_FLAGS_WRITEBACK;
    if (bit(reg_list, CPU_REG_PC)) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.59 - LDMDA/LDMFA
//   - LDMDA<c> <Rn>{!}, <registers>
//   - cond 100000 W 1 Rn register_list(16)
static void decode_a_8_8_59_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b100000 || bit(insn, 20) != 1) {
        impossible(insn, intr, "LDMDA/LDMFA");
        return;
    }

    uint32_t w        = bit (insn, 21);
    uint32_t rn       = bits(insn, 19, 16);
    uint32_t reg_list = bits(insn, 15,  0);

    if (rn == CPU_REG_PC || bit_count(reg_list) < 1 ||
        (w && bit(reg_list, rn))) {
        unpredictable(insn, intr, "LDMDA/LDMFA");
        return;
    }

    intr->name     = "LDMDA/LDMFA";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_LDMDA;
    intr->srcn_reg = rn;
    intr->reg_list = reg_list;

    if (w)                         intr->flags |= INTR_FLAGS_WRITEBACK;
    if (bit(reg_list, CPU_REG_PC)) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.60 - LDMDB/LDMEA
//   - LDMDB<c> <Rn>{!}, <registers>
//   - cond 100100 W 1 Rn register_list(16)
static void decode_a_8_8_60_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b100100 || bit(insn, 20) != 1) {
        impossible(insn, intr, "LDMDB/LDMEA");
        return;
    }

    uint32_t w        = bit (insn, 21);
    uint32_t rn       = bits(insn, 19, 16);
    uint32_t reg_list = bits(insn, 15,  0);

    if (rn == CPU_REG_PC || bit_count(reg_list) < 1 ||
        (w && bit(reg_list, rn))) {
        unpredictable(insn, intr, "LDMDB/LDMEA");
        return;
    }

    intr->name     = "LDMDB/LDMEA";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_LDMDB;
    intr->srcn_reg = rn;
    intr->reg_list = reg_list;

    if (w)                         intr->flags |= INTR_FLAGS_WRITEBACK;
    if (bit(reg_list, CPU_REG_PC)) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.61 - LDMIB/LDMED
//   - LDMIB<c> <Rn>{!}, <registers>
//   - cond 100110 W 1 Rn register_list(16)
static void decode_a_8_8_61_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b100110 || bit(insn, 20) != 1) {
        impossible(insn, intr, "LDMIB/LDMED");
        return;
    }

    uint32_t w        = bit (insn, 21);
    uint32_t rn       = bits(insn, 19, 16);
    uint32_t reg_list = bits(insn, 15,  0);

    if (rn == CPU_REG_PC || bit_count(reg_list) < 1 ||
        (w && bit(reg_list, rn))) {
        unpredictable(insn, intr, "LDMIB/LDMED");
        return;
    }

    intr->name     = "LDMIB/LDMED";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_LDMIB;
    intr->srcn_reg = rn;
    intr->reg_list = reg_list;

    if (w)                         intr->flags |= INTR_FLAGS_WRITEBACK;
    if (bit(reg_list, CPU_REG_PC)) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.132 - POP (ARM) A1
//   - POP<c> <registers>
//   - cond 100010 1 1 1101 register_list(16)
static void decode_a_8_8_132_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 16) != 0b100010111101) {
        impossible(insn, intr, "POP (ARM) A1");
        return;
    }

    uint32_t reg_list = bits(insn, 15, 0);

    if (bit_count(reg_list) < 2) {
        decode_a_8_8_58_a1(insn, intr);
        return;
    }

    if (bit(reg_list, CPU_REG_SP)) {
        unpredictable(insn, intr, "POP (ARM) A1");
        return;
    }

    intr->name     = "POP (ARM) A1";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_LDMIA;
    intr->srcn_reg = CPU_REG_SP;
    intr->reg_list = reg_list;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (bit(reg_list, CPU_REG_PC)) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.132 - POP (ARM) A2
//   - POP<c> <registers>
//   - cond 0100 1001 1101 Rt 0000 0000 0100
static void decode_a_8_8_132_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 16) != 0b010010011101 || bits(insn, 11, 0) != 0b000000000100) {
        impossible(insn, intr, "POP (ARM) A2");
        return;
    }

    uint32_t rt = bits(insn, 15, 12);

    if (rt == CPU_REG_SP) {
        unpredictable(insn, intr, "POP (ARM) A2");
        return;
    }

    intr->name     = "POP (ARM) A2";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_LDMIA;
    intr->srcn_reg = CPU_REG_SP;
    intr->reg_list = 1u << rt;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (rt == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.63 - LDR (immediate, ARM)
//   - LDR<c> <Rt>, [<Rn>{, #+/-<imm12>}]
//   - LDR<c> <Rt>, [<Rn>], #+/-<imm12>
//   - LDR<c> <Rt>, [<Rn>, #+/-<imm12>]!
//   - cond 010 P U 0 W 1 Rn Rt imm12
static void decode_a_8_8_63_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b010 || bit(insn, 22) != 0 || bit(insn, 20) != 1) {
        impossible(insn, intr, "LDR (immediate, ARM)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rn == CPU_REG_PC) {
        impossible(insn, intr, "SEE LDR (literal)");
        return;
    }

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRT");
        return;
    }

    if (rn == 0b1101 && p == 0 && u == 1 && imm12 == 0b000000000100) {
        decode_a_8_8_132_a2(insn, intr);
        return;
    }

    if ((w || !p) && rn == rt) {
        unpredictable(insn, intr, "LDR (immediate, ARM)");
        return;
    }

    intr->name      = "LDR (immediate, ARM)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDR;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = imm12;

    if (p)                intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)                intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w)          intr->flags |= INTR_FLAGS_WRITEBACK;
    if (rt == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.64 - LDR (literal)
//   - LDR<c> <Rt>, <label>
//   - LDR<c> <Rt>, [PC, #-0] (special case)
//   - cond 010 1 U 0 0 1 1111 Rt imm12
static void decode_a_8_8_64_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0101 || bits(insn, 22, 16) != 0b0011111) {
        impossible(insn, intr, "LDR (literal)");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    intr->name      = "LDR (literal)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDR;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = CPU_REG_PC;
    intr->imm       = imm12;

    intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)                intr->flags |= INTR_FLAGS_LDST_ADD;
    if (rt == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.66 - LDR (register, ARM)
//   - LDR<c> <Rt>, [<Rn>,+/-<Rm>{, <shift>}]{!}
//   - LDR<c> <Rt>, [<Rn>],+/-<Rm>{, <shift>}
//   - cond 011 P U 0 W 1 Rn Rt imm5 type(2) 0 Rm
static void decode_a_8_8_66_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b011 || bit(insn, 22) != 0 || bit(insn, 20) != 1 || bit(insn, 4) != 0) {
        impossible(insn, intr, "LDR (register, ARM)");
        return;
    }

    uint32_t p    = bit (insn, 24);
    uint32_t u    = bit (insn, 23);
    uint32_t w    = bit (insn, 21);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rt   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRT");
        return;
    }

    if (rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "LDR (register, ARM)");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "LDR (register, ARM)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDR;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (p)                intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)                intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w)          intr->flags |= INTR_FLAGS_WRITEBACK;
    if (rt == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.68 - LDRB (immediate, ARM)
//   - LDRB<c> <Rt>, [<Rn>{, #+/-<imm12>}]
//   - LDRB<c> <Rt>, [<Rn>], #+/-<imm12>
//   - LDRB<c> <Rt>, [<Rn>, #+/-<imm12>]!
//   - cond 010 P U 1 W 1 Rn Rt imm12
static void decode_a_8_8_68_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b010 || bit(insn, 22) != 1 || bit(insn, 20) != 1) {
        impossible(insn, intr, "LDRB (immediate, ARM)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rn == 0b1111) {
        impossible(insn, intr, "SEE LDRB (literal)");
        return;
    }

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRBT");
        return;
    }

    if (rt == CPU_REG_PC || ((w || !p) && rn == rt)) {
        unpredictable(insn, intr, "LDRB (immediate, ARM)");
        return;
    }

    intr->name      = "LDRB (immediate, ARM)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = imm12;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.69 - LDRB (literal)
//   - LDRB<c> <Rt>, <label>
//   - LDRB<c> <Rt>, [PC, #-0] (special case)
//   - cond 010 1 U 1 0 1 1111 Rt imm12
static void decode_a_8_8_69_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0101 || bits(insn, 22, 16) != 0b1011111) {
        impossible(insn, intr, "LDRB (literal)");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rt == CPU_REG_PC) {
        unpredictable(insn, intr, "LDRB (literal)");
        return;
    }

    intr->name      = "LDRB (literal)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = CPU_REG_PC;
    intr->imm       = imm12;

    intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.70 - LDRB (register)
//   - LDRB<c> <Rt>, [<Rn>,+/-<Rm>{, <shift>}]{!}
//   - LDRB<c> <Rt>, [<Rn>],+/-<Rm>{, <shift>}
//   - cond 011 P U 1 W 1 Rn Rt imm5 type(2) 0 Rm
static void decode_a_8_8_70_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b011 || bit(insn, 22) != 1 || bit(insn, 20) != 1 || bit(insn, 4) != 0) {
        impossible(insn, intr, "LDRB (register)");
        return;
    }

    uint32_t p    = bit (insn, 24);
    uint32_t u    = bit (insn, 23);
    uint32_t w    = bit (insn, 21);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rt   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRBT");
        return;
    }

    if (rt == CPU_REG_PC || rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "LDRB (register)");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "LDRB (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRB;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.71 - LDRBT A1
//   - LDRBT<c> <Rt>, [<Rn>], #+/-<imm12>
//   - cond 0100 U 111 Rn Rt imm12
static void decode_a_8_8_71_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0100 || bits(insn, 22, 20) != 0b111) {
        impossible(insn, intr, "LDRBT A1");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rt == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rn == rt) {
        unpredictable(insn, intr, "LDRBT A1");
        return;
    }

    intr->name      = "LDRBT A1";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = imm12;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.71 - LDRBT A2
//   - LDRBT<c> <Rt>, [<Rn>],+/-<Rm>{, <shift>}
//   - cond 0110 U 111 Rn Rt imm5 type(2) 0 Rm
static void decode_a_8_8_71_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0110 || bits(insn, 22, 20) != 0b111 || bit(insn, 4) != 0) {
        impossible(insn, intr, "LDRBT A2");
        return;
    }

    uint32_t u    = bit (insn, 23);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rt   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rt == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rn == rt ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "LDRBT A2");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "LDRBT A2";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRB;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.72 - LDRD (immediate)
//   - LDRD<c> <Rt>, <Rt2>, [<Rn>{, #+/-<imm8>}]
//   - LDRD<c> <Rt>, <Rt2>, [<Rn>], #+/-<imm8>
//   - LDRD<c> <Rt>, <Rt2>, [<Rn>, #+/-<imm8>]!
//   - cond 000 P U 1 W 0 Rn Rt imm4H 1101 imm4L
static void decode_a_8_8_72_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 1 || bit(insn, 20) != 0 || bits(insn, 7, 4) != 0b1101) {
        impossible(insn, intr, "LDRD (immediate)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    uint32_t rt2 = rt + 1;

    if (rn == 0b1111) {
        impossible(insn, intr, "SEE LDRD (literal)");
        return;
    }

    if (bit(rt, 0) == 1 ||
        (p == 0 && w == 1) ||
        ((w || !p) && (rn == rt || rn == rt2)) ||
        rt2 == CPU_REG_PC) {
        unpredictable(insn, intr, "LDRD (immediate)");
        return;
    }

    intr->name      = "LDRD (immediate)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRD;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = (imm4h << 4) | imm4l;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.73 - LDRD (literal)
//   - LDRD<c> <Rt>, <Rt2>, <label>
//   - LDRD<c> <Rt>, <Rt2>, [PC, #-0] (special case)
//   - cond 000 1 U 1 0 0 1111 Rt imm4H 1101 imm4L
static void decode_a_8_8_73_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0001 || bits(insn, 22, 16) != 0b1001111 || bits(insn, 7, 4) != 0b1101) {
        impossible(insn, intr, "LDRD (literal)");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    uint32_t rt2 = rt + 1;

    if (bit(rt, 0) == 1 ||
        rt2 == CPU_REG_PC) {
        unpredictable(insn, intr, "LDRD (literal)");
        return;
    }

    intr->name      = "LDRD (literal)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRD;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = CPU_REG_PC;
    intr->imm       = (imm4h << 4) | imm4l;

    intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.74 - LDRD (register)
//   - LDRD<c> <Rt>, <Rt2>, [<Rn>,+/-<Rm>]{!}
//   - LDRD<c> <Rt>, <Rt2>, [<Rn>],+/-<Rm>
//   - cond 000 P U 0 W 0 Rn Rt 0000 1101 Rm
static void decode_a_8_8_74_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 0 || bit(insn, 20) != 0 || bits(insn, 11, 4) != 0b00001101) {
        impossible(insn, intr, "LDRD (register)");
        return;
    }

    uint32_t p  = bit (insn, 24);
    uint32_t u  = bit (insn, 23);
    uint32_t w  = bit (insn, 21);
    uint32_t rn = bits(insn, 19, 16);
    uint32_t rt = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    uint32_t rt2 = rt + 1;

    if (bit(rt, 0) == 1 ||
        (p == 0 && w == 1) ||
        rt2 == CPU_REG_PC || rm == CPU_REG_PC || rm == rt || rm == rt2 ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt || rn == rt2))) {
        unpredictable(insn, intr, "LDRD (register)");
        return;
    }

    intr->name      = "LDRD (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRD;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = 0;
    intr->shft_type = SHFT_LSL;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.80 - LDRH (immediate, ARM)
//   - LDRH<c> <Rt>, [<Rn>{, #+/-<imm8>}]
//   - LDRH<c> <Rt>, [<Rn>], #+/-<imm8>
//   - LDRH<c> <Rt>, [<Rn>, #+/-<imm8>]!
//   - cond 000 P U 1 W 1 Rn Rt imm4H 1011 imm4L
static void decode_a_8_8_80_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 1 || bit(insn, 20) != 1 || bits(insn, 7, 4) != 0b1011) {
        impossible(insn, intr, "LDRH (immediate, ARM)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    if (rn == 0b1111) {
        impossible(insn, intr, "SEE LDRH (literal)");
        return;
    }

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRHT");
        return;
    }

    if (rt == CPU_REG_PC ||
        ((w || !p) && rn == rt)) {
        unpredictable(insn, intr, "LDRH (immediate, ARM)");
        return;
    }

    intr->name      = "LDRH (immediate, ARM)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRH;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = (imm4h << 4) | imm4l;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.81 - LDRH (literal)
//   - LDRH<c> <Rt>, <label>
//   - LDRH<c> <Rt>, [PC, #-0] (special case)
//   - cond 000 P U 1 W 1 1111 Rt imm4H 1011 imm4L
static void decode_a_8_8_81_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 1 || bits(insn, 20, 16) != 0b11111 || bits(insn, 7, 4) != 0b1011) {
        impossible(insn, intr, "LDRH (literal)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRHT");
        return;
    }

    if (p == w ||
        rt == CPU_REG_PC) {
        unpredictable(insn, intr, "LDRH (literal)");
        return;
    }

    intr->name      = "LDRH (literal)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRH;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = CPU_REG_PC;
    intr->imm       = (imm4h << 4) | imm4l;

    intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.82 - LDRH (register)
//   - LDRH<c> <Rt>, [<Rn>,+/-<Rm>]{!}
//   - LDRH<c> <Rt>, [<Rn>],+/-<Rm>
//   - cond 000 P U 0 W 1 Rn Rt 0000 1011 Rm
static void decode_a_8_8_82_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 0 || bit(insn, 20) != 1 || bits(insn, 11, 4) != 0b00001011) {
        impossible(insn, intr, "LDRH (register)");
        return;
    }

    uint32_t p  = bit (insn, 24);
    uint32_t u  = bit (insn, 23);
    uint32_t w  = bit (insn, 21);
    uint32_t rn = bits(insn, 19, 16);
    uint32_t rt = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRHT");
        return;
    }

    if (rt == CPU_REG_PC || rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "LDRH (register)");
        return;
    }

    intr->name      = "LDRH (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRH;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = 0;
    intr->shft_type = SHFT_LSL;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.84 - LDRSB (immediate)
//   - LDRSB<c> <Rt>, [<Rn>{, #+/-<imm8>}]
//   - LDRSB<c> <Rt>, [<Rn>], #+/-<imm8>
//   - LDRSB<c> <Rt>, [<Rn>, #+/-<imm8>]!
//   - cond 000 P U 1 W 1 Rn Rt imm4H 1101 imm4L
static void decode_a_8_8_84_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 1 || bit(insn, 20) != 1 || bits(insn, 7, 4) != 0b1101) {
        impossible(insn, intr, "LDRSB (immediate)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    if (rn == 0b1111) {
        impossible(insn, intr, "SEE LDRSB (literal)");
        return;
    }

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRSBT");
        return;
    }

    if (rt == CPU_REG_PC ||
        ((w || !p) && rn == rt)) {
        unpredictable(insn, intr, "LDRSB (immediate)");
        return;
    }

    intr->name      = "LDRSB (immediate)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRSB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = (imm4h << 4) | imm4l;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.85 - LDRSB (literal)
//   - LDRSB<c> <Rt>, <label>
//   - LDRSB<c> <Rt>, [PC, #-0] (special case)
//   - cond 000 1 U 1 0 1 1111 Rt imm4H 1101 imm4L
static void decode_a_8_8_85_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0001 || bits(insn, 22, 16) != 0b1011111 || bits(insn, 7, 4) != 0b1101) {
        impossible(insn, intr, "LDRSB (literal)");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    if (rt == CPU_REG_PC) {
        unpredictable(insn, intr, "LDRSB (literal)");
        return;
    }

    intr->name      = "LDRSB (literal)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRSB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = CPU_REG_PC;
    intr->imm       = (imm4h << 4) | imm4l;

    intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.86 - LDRSB (register)
//   - LDRSB<c> <Rt>, [<Rn>,+/-<Rm>]{!}
//   - LDRSB<c> <Rt>, [<Rn>],+/-<Rm>
//   - cond 000 P U 0 W 1 Rn Rt 0000 1101 Rm
static void decode_a_8_8_86_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 0 || bit(insn, 20) != 1 || bits(insn, 11, 4) != 0b00001101) {
        impossible(insn, intr, "LDRSB (register)");
        return;
    }

    uint32_t p  = bit (insn, 24);
    uint32_t u  = bit (insn, 23);
    uint32_t w  = bit (insn, 21);
    uint32_t rn = bits(insn, 19, 16);
    uint32_t rt = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRSBT");
        return;
    }

    if (rt == CPU_REG_PC || rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "LDRSB (register)");
        return;
    }

    intr->name      = "LDRSB (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRSB;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = 0;
    intr->shft_type = SHFT_LSL;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.88 - LDRSH (immediate)
//   - LDRSH<c> <Rt>, [<Rn>{, #+/-<imm8>}]
//   - LDRSH<c> <Rt>, [<Rn>], #+/-<imm8>
//   - LDRSH<c> <Rt>, [<Rn>, #+/-<imm8>]!
//   - cond 000 P U 1 W 1 Rn Rt imm4H 1111 imm4L
static void decode_a_8_8_88_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 1 || bit(insn, 20) != 1 || bits(insn, 7, 4) != 0b1111) {
        impossible(insn, intr, "LDRSH (immediate)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    if (rn == 0b1111) {
        impossible(insn, intr, "SEE LDRSH (literal)");
        return;
    }

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRSHT");
        return;
    }

    if (rt == CPU_REG_PC ||
        ((w || !p) && rn == rt)) {
        unpredictable(insn, intr, "LDRSH (immediate)");
        return;
    }

    intr->name      = "LDRSH (immediate)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRSH;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = (imm4h << 4) | imm4l;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.89 - LDRSH (literal)
//   - LDRSH<c> <Rt>, <label>
//   - LDRSH<c> <Rt>, [PC, #-0] (special case)
//   - cond 000 1 U 1 0 1 1111 Rt imm4H 1111 imm4L
static void decode_a_8_8_89_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0001 || bits(insn, 22, 16) != 0b1011111 || bits(insn, 7, 4) != 0b1111) {
        impossible(insn, intr, "LDRSH (literal)");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    if (rt == CPU_REG_PC) {
        unpredictable(insn, intr, "LDRSH (literal)");
        return;
    }

    intr->name      = "LDRSH (literal)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRSH;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = CPU_REG_PC;
    intr->imm       = (imm4h << 4) | imm4l;

    intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.90 - LDRSH (register)
//   - LDRSH<c> <Rt>, [<Rn>,+/-<Rm>]{!}
//   - LDRSH<c> <Rt>, [<Rn>],+/-<Rm>
//   - cond 000 P U 0 W 1 Rn Rt 0000 1111 Rm
static void decode_a_8_8_90_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 0 || bit(insn, 20) != 1 || bits(insn, 11, 4) != 0b00001111) {
        impossible(insn, intr, "LDRSH (register)");
        return;
    }

    uint32_t p  = bit (insn, 24);
    uint32_t u  = bit (insn, 23);
    uint32_t w  = bit (insn, 21);
    uint32_t rn = bits(insn, 19, 16);
    uint32_t rt = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE LDRSHT");
        return;
    }

    if (rt == CPU_REG_PC || rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "LDRSH (register)");
        return;
    }

    intr->name      = "LDRSH (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDRSH;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = 0;
    intr->shft_type = SHFT_LSL;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.92 - LDRT A1
//   - LDRT<c> <Rt>, [<Rn>] {, #+/-<imm12>}
//   - cond 0100 U 011 Rn Rt imm12
static void decode_a_8_8_92_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0100 || bits(insn, 22, 20) != 0b011) {
        impossible(insn, intr, "LDRT A1");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rt == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rn == rt) {
        unpredictable(insn, intr, "LDRT A1");
        return;
    }

    intr->name      = "LDRT A1";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDR;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = imm12;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.92 - LDRT A2
//   - LDRT<c> <Rt>, [<Rn>],+/-<Rm>{, <shift>}
//   - cond 0110 U 011 Rn Rt imm5 type(2) 0 Rm
static void decode_a_8_8_92_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0110 || bits(insn, 22, 20) != 0b011 || bit(insn, 4) != 0) {
        impossible(insn, intr, "LDRT A2");
        return;
    }

    uint32_t u    = bit (insn, 23);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rt   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rt == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rn == rt ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "LDRT A2");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "LDRT A2";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_LDR;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.94 - LSL (immediate)
//   - LSL{S}<c> <Rd>, <Rm>, #<imm5>
//   - cond 00 0 1101 S 0000 Rd imm5 000 Rm
static void decode_a_8_8_94_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 6, 4) != 0b000) {
        impossible(insn, intr, "LSL (immediate)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t rm   = bits(insn,  3,  0);

    if (imm5 == 0b00000) {
        impossible(insn, intr, "LSL (immediate)");
        return;
    }

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(0b00, &amt);

    intr->name      = "LSL (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.95 - LSL (register)
//   - LSL{S}<c> <Rd>, <Rn>, <Rm>
//   - cond 00 0 1101 S 0000 Rd Rm 0001 Rn
static void decode_a_8_8_95_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 7, 4) != 0b0001) {
        impossible(insn, intr, "LSL (register)");
        return;
    }

    uint32_t s  = bit (insn, 20);
    uint32_t rd = bits(insn, 15, 12);
    uint32_t rm = bits(insn, 11,  8);
    uint32_t rn = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "LSL (register)");
        return;
    }

    intr->name      = "LSL (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rn;
    intr->shft_reg  = rm;
    intr->shft_type = SHFT_LSL;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.96 - LSR (immediate)
//   - LSR{S}<c> <Rd>, <Rm>, #<imm>
//   - cond 00 0 1101 S 0000 Rd imm5 010 Rm
static void decode_a_8_8_96_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 6, 4) != 0b010) {
        impossible(insn, intr, "LSR (immediate)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(0b01, &amt);

    intr->name      = "LSR (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.97 - LSR (register)
//   - LSR{S}<c> <Rd>, <Rn>, <Rm>
//   - cond 00 0 1101 S 0000 Rd Rm 0011 Rn
static void decode_a_8_8_97_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 7, 4) != 0b0011) {
        impossible(insn, intr, "LSR (register)");
        return;
    }

    uint32_t s  = bit (insn, 20);
    uint32_t rd = bits(insn, 15, 12);
    uint32_t rm = bits(insn, 11,  8);
    uint32_t rn = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "LSR (register)");
        return;
    }

    intr->name      = "LSR (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rn;
    intr->shft_reg  = rm;
    intr->shft_type = SHFT_LSR;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.100 - MLA
//   - MLA{S}<c> <Rd>, <Ra>, <Rm>, <Ra>
//   - cond 0000001 S Rd Ra Rm 1001 Ra
static void decode_a_8_8_100_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000001 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "MLA");
        return;
    }

    uint32_t s  = bit (insn, 20);
    uint32_t rd = bits(insn, 19, 16);
    uint32_t ra = bits(insn, 15, 12);
    uint32_t rm = bits(insn, 11,  8);
    uint32_t rn = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        ra == CPU_REG_PC) {
        unpredictable(insn, intr, "MLA");
        return;
    }

    intr->name      = "MLA";
    intr->family    = INTR_FAM_MULTIPLY;
    intr->opcode    = MULTIPLY_MLA;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->accm_reg  = ra;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.101 - MLS
//   - MLS<c> <Rd>, <Rn>, <Rm>, <Ra>
//   - cond 00000110 Rd Ra Rm 1001 Rn
static void decode_a_8_8_101_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00000110 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "MLS");
        return;
    }

    uint32_t rd = bits(insn, 19, 16);
    uint32_t ra = bits(insn, 15, 12);
    uint32_t rm = bits(insn, 11,  8);
    uint32_t rn = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        ra == CPU_REG_PC) {
        unpredictable(insn, intr, "MLS");
        return;
    }

    intr->name      = "MLS";
    intr->family    = INTR_FAM_MULTIPLY;
    intr->opcode    = MULTIPLY_MLS;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->accm_reg  = ra;
}

// Manual A8.8.102 - MOV (immediate) A1
//   - MOV{S}<c> <Rd>, #<const>
//   - cond 00 1 1101 S 0000 Rd imm12
static void decode_a_8_8_102_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0011101 || bits(insn, 19, 16) != 0b0000) {
        impossible(insn, intr, "MOV (immediate) A1");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "MOV (immediate) A1";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                       intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC)        intr->flags |= INTR_FLAGS_WRITE_PC;
    if (bits(imm12, 11, 8) != 0) intr->flags |= INTR_FLAGS_IMM_CARRY;
}

// Manual A8.8.102 - MOV (immediate) A2
//   - MOVW<c> <Rd>, #<imm16>
//   - cond 0011 0000 imm4 Rd imm12
static void decode_a_8_8_102_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00110000) {
        impossible(insn, intr, "MOV (immediate) A2");
        return;
    }

    uint32_t imm4  = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC) {
        unpredictable(insn, intr, "MOV (immediate) A2");
        return;
    }

    intr->name      = "MOV (immediate) A2";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->imm       = (imm4 << 12) | imm12;   // imm4:imm12, zero-extended
}

// Manual A8.8.104 - MOV (register, ARM)
//   - MOV{S}<c> <Rd>, <Rm>
//   - cond 00 0 1101 S 0000 Rd 0000 0000 Rm
static void decode_a_8_8_104_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 11, 4) != 0b00000000) {
        impossible(insn, intr, "MOV (register, ARM)");
        return;
    }

    uint32_t s  = bit (insn, 20);
    uint32_t rd = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "MOV (register, ARM)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.106 - MOVT
//   - MOVT<c> <Rd>, #<imm16>
//   - cond 0011 0100 imm4 Rd imm12
static void decode_a_8_8_106_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00110100) {
        impossible(insn, intr, "MOVT");
        return;
    }

    uint32_t imm4  = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC) {
        unpredictable(insn, intr, "MOVT");
        return;
    }

    intr->name      = "MOVT";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOVT;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->imm       = (imm4 << 12) | imm12;
}

// Manual A8.8.114 - MUL
//   - MUL{S}<c> <Rd>, <Rn>, <Rm>
//   - cond 0000000 S Rd 0000 Rm 1001 Rn
static void decode_a_8_8_114_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000000 || bits(insn, 15, 12) != 0b0000 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "MUL");
        return;
    }

    uint32_t s  = bit (insn, 20);
    uint32_t rd = bits(insn, 19, 16);
    uint32_t rm = bits(insn, 11,  8);
    uint32_t rn = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "MUL");
        return;
    }

    intr->name      = "MUL";
    intr->family    = INTR_FAM_MULTIPLY;
    intr->opcode    = MULTIPLY_MUL;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.115 - MVN (immediate)
//   - MVN{S}<c> <Rd>, #<const>
//   - cond 00 1 1111 S 0000 Rd imm12
static void decode_a_8_8_115_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0011111 || bits(insn, 19, 16) != 0b0000) {
        impossible(insn, intr, "MVN (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "MVN (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MVN;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                       intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC)        intr->flags |= INTR_FLAGS_WRITE_PC;
    if (bits(imm12, 11, 8) != 0) intr->flags |= INTR_FLAGS_IMM_CARRY;
}

// Manual A8.8.116 - MVN (register)
//   - MVN{S}<c> <Rd>, <Rm>{, <shift>}
//   - cond 00 0 1111 S 0000 Rd imm5 type(2) 0 Rm
static void decode_a_8_8_116_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001111 || bits(insn, 19, 16) != 0b0000 || bit(insn, 4) != 0) {
        impossible(insn, intr, "MVN (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "MVN (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MVN;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.117 - MVN (register-shifted register)
//   - MVN{S}<c> <Rd>, <Rm>, <type> <Rs>
//   - cond 00 0 1111 S 0000 Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_117_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001111 || bits(insn, 19, 16) != 0b0000 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "MVN (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "MVN (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "MVN (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MVN;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.122 - ORR (immediate)
//   - ORR{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 1100 S Rn Rd imm12
static void decode_a_8_8_122_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0011100) {
        impossible(insn, intr, "ORR (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "ORR (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ORR;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                       intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC)        intr->flags |= INTR_FLAGS_WRITE_PC;
    if (bits(imm12, 11, 8) != 0) intr->flags |= INTR_FLAGS_IMM_CARRY;
}

// Manual A8.8.123 - ORR (register)
//   - ORR{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 1100 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_123_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001100 || bit(insn, 4) != 0) {
        impossible(insn, intr, "ORR (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "ORR (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ORR;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.124 - ORR (register-shifted register)
//   - ORR{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 1100 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_124_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001100 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "ORR (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "ORR (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "ORR (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_ORR;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.201 - STMDB (STMFD)
//   - STMDB<c> <Rn>{!}, <registers>
//   - cond 100100 W 0 Rn register_list(16)
static void decode_a_8_8_201_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b100100 || bit(insn, 20) != 0) {
        impossible(insn, intr, "STMDB (STMFD)");
        return;
    }

    uint32_t w        = bit (insn, 21);
    uint32_t rn       = bits(insn, 19, 16);
    uint32_t reg_list = bits(insn, 15,  0);

    if (w == 1 && rn == 0b1101 && bit_count(reg_list) >= 2) {
        impossible(insn, intr, "SEE PUSH");
        return;
    }

    if (rn == CPU_REG_PC || bit_count(reg_list) < 1) {
        unpredictable(insn, intr, "STMDB (STMFD)");
        return;
    }

    intr->name     = "STMDB (STMFD)";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_STMDB;
    intr->srcn_reg = rn;
    intr->reg_list = reg_list;

    if (w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.133 - PUSH A1
//   - PUSH<c> <registers>
//   - cond 100100 1 0 1101 register_list(16)
static void decode_a_8_8_133_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 16) != 0b100100101101) {
        impossible(insn, intr, "PUSH A1");
        return;
    }

    uint32_t reg_list = bits(insn, 15, 0);

    if (bit_count(reg_list) < 2) {
        decode_a_8_8_201_a1(insn, intr);
        return;
    }

    intr->name     = "PUSH A1";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_STMDB;
    intr->srcn_reg = CPU_REG_SP;
    intr->reg_list = reg_list;

    intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.133 - PUSH A2
//   - PUSH<c> <registers>
//   - cond 0101 0010 1101 Rt 0000 0000 0100
static void decode_a_8_8_133_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 16) != 0b010100101101 || bits(insn, 11, 0) != 0b000000000100) {
        impossible(insn, intr, "PUSH A2");
        return;
    }

    uint32_t rt = bits(insn, 15, 12);

    if (rt == CPU_REG_SP) {
        unpredictable(insn, intr, "PUSH A2");
        return;
    }

    intr->name     = "PUSH A2";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_STMDB;
    intr->srcn_reg = CPU_REG_SP;
    intr->reg_list = 1u << rt;

    intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.149 - ROR (immediate)
//   - ROR{S}<c> <Rd>, <Rm>, #<imm>
//   - cond 00 0 1101 S 0000 Rd imm5 110 Rm
static void decode_a_8_8_149_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 6, 4) != 0b110) {
        impossible(insn, intr, "ROR (immediate)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t rm   = bits(insn,  3,  0);

    if (imm5 == 0b00000) {
        impossible(insn, intr, "ROR (immediate)");
        return;
    }

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(0b11, &amt);

    intr->name      = "ROR (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.150 - ROR (register)
//   - ROR{S}<c> <Rd>, <Rn>, <Rm>
//   - cond 00 0 1101 S 0000 Rd Rm 0111 Rn
static void decode_a_8_8_150_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 7, 4) != 0b0111) {
        impossible(insn, intr, "ROR (register)");
        return;
    }

    uint32_t s  = bit (insn, 20);
    uint32_t rd = bits(insn, 15, 12);
    uint32_t rm = bits(insn, 11,  8);
    uint32_t rn = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "ROR (register)");
        return;
    }

    intr->name      = "ROR (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rn;
    intr->shft_reg  = rm;
    intr->shft_type = SHFT_ROR;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.151 - RRX
//   - RRX{S}<c> <Rd>, <Rm>
//   - cond 00 0 1101 S 0000 Rd 0000 0110 Rm
static void decode_a_8_8_151_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0001101 || bits(insn, 19, 16) != 0b0000 || bits(insn, 11, 4) != 0b00000110) {
        impossible(insn, intr, "RRX");
        return;
    }

    uint32_t s  = bit (insn, 20);
    uint32_t rd = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "RRX";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_MOV;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->shft_amt  = 1;
    intr->shft_type = SHFT_RRX;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.152 - RSB (immediate)
//   - RSB{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 0011 S Rn Rd imm12
static void decode_a_8_8_152_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010011) {
        impossible(insn, intr, "RSB (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "RSB (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_RSB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.153 - RSB (register)
//   - RSB{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 0011 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_153_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000011 || bit(insn, 4) != 0) {
        impossible(insn, intr, "RSB (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "RSB (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_RSB;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.154 - RSB (register-shifted register)
//   - RSB{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 0011 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_154_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000011 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "RSB (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "RSB (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "RSB (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_RSB;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.155 - RSC (immediate)
//   - RSC{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 0111 S Rn Rd imm12
static void decode_a_8_8_155_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010111) {
        impossible(insn, intr, "RSC (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "RSC (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_RSC;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.156 - RSC (register)
//   - RSC{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 0111 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_156_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000111 || bit(insn, 4) != 0) {
        impossible(insn, intr, "RSC (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "RSC (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_RSC;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.157 - RSC (register-shifted register)
//   - RSC{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 0111 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_157_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000111 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "RSC (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "RSC (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "RSC (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_RSC;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.161 - SBC (immediate)
//   - SBC{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 0110 S Rn Rd imm12
static void decode_a_8_8_161_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010110) {
        impossible(insn, intr, "SBC (immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "SBC (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SBC;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.162 - SBC (register)
//   - SBC{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 0110 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_162_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000110 || bit(insn, 4) != 0) {
        impossible(insn, intr, "SBC (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "SBC (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SBC;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.163 - SBC (register-shifted register)
//   - SBC{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 0110 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_163_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000110 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "SBC (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "SBC (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "SBC (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SBC;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.178 - SMLAL
//   - SMLAL{S}<c> <RdLo>, <RdHi>, <Rn>, <Rm>
//   - cond 0000111 S RdHi RdLo Rm 1001 Rn
static void decode_a_8_8_178_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000111 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "SMLAL");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rdhi = bits(insn, 19, 16);
    uint32_t rdlo = bits(insn, 15, 12);
    uint32_t rm   = bits(insn, 11,  8);
    uint32_t rn   = bits(insn,  3,  0);

    if (rdlo == CPU_REG_PC ||
        rdhi == CPU_REG_PC ||
        rn   == CPU_REG_PC ||
        rm   == CPU_REG_PC ||
        rdhi == rdlo) {
        unpredictable(insn, intr, "SMLAL");
        return;
    }

    intr->name      = "SMLAL";
    intr->family    = INTR_FAM_MULTIPLY;
    intr->opcode    = MULTIPLY_SMLAL;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rdlo;
    intr->dsth_reg  = rdhi;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.189 - SMULL
//   - SMULL{S}<c> <RdLo>, <RdHi>, <Rn>, <Rm>
//   - cond 0000110 S RdHi RdLo Rm 1001 Rn
static void decode_a_8_8_189_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000110 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "SMULL");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rdhi = bits(insn, 19, 16);
    uint32_t rdlo = bits(insn, 15, 12);
    uint32_t rm   = bits(insn, 11,  8);
    uint32_t rn   = bits(insn,  3,  0);

    if (rdlo == CPU_REG_PC ||
        rdhi == CPU_REG_PC ||
        rn   == CPU_REG_PC ||
        rm   == CPU_REG_PC ||
        rdhi == rdlo) {
        unpredictable(insn, intr, "SMULL");
        return;
    }

    intr->name      = "SMULL";
    intr->family    = INTR_FAM_MULTIPLY;
    intr->opcode    = MULTIPLY_SMULL;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rdlo;
    intr->dsth_reg  = rdhi;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.199 - STM (STMIA, STMEA)
//   - STM<c> <Rn>{!}, <registers>
//   - cond 100010 W 0 Rn register_list(16)
static void decode_a_8_8_199_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b100010 || bit(insn, 20) != 0) {
        impossible(insn, intr, "STM (STMIA, STMEA)");
        return;
    }

    uint32_t w        = bit (insn, 21);
    uint32_t rn       = bits(insn, 19, 16);
    uint32_t reg_list = bits(insn, 15,  0);

    if (rn == CPU_REG_PC || bit_count(reg_list) < 1) {
        unpredictable(insn, intr, "STM (STMIA, STMEA)");
        return;
    }

    intr->name     = "STM (STMIA, STMEA)";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_STMIA;
    intr->srcn_reg = rn;
    intr->reg_list = reg_list;

    if (w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.200 - STMDA (STMED)
//   - STMDA<c> <Rn>{!}, <registers>
//   - cond 100000 W 0 Rn register_list(16)
static void decode_a_8_8_200_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b100000 || bit(insn, 20) != 0) {
        impossible(insn, intr, "STMDA (STMED)");
        return;
    }

    uint32_t w        = bit (insn, 21);
    uint32_t rn       = bits(insn, 19, 16);
    uint32_t reg_list = bits(insn, 15,  0);

    if (rn == CPU_REG_PC || bit_count(reg_list) < 1) {
        unpredictable(insn, intr, "STMDA (STMED)");
        return;
    }

    intr->name     = "STMDA (STMED)";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_STMDA;
    intr->srcn_reg = rn;
    intr->reg_list = reg_list;

    if (w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.202 - STMIB (STMFA)
//   - STMIB<c> <Rn>{!}, <registers>
//   - cond 100110 W 0 Rn register_list(16)
static void decode_a_8_8_202_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b100110 || bit(insn, 20) != 0) {
        impossible(insn, intr, "STMIB (STMFA)");
        return;
    }

    uint32_t w        = bit (insn, 21);
    uint32_t rn       = bits(insn, 19, 16);
    uint32_t reg_list = bits(insn, 15,  0);

    if (rn == CPU_REG_PC || bit_count(reg_list) < 1) {
        unpredictable(insn, intr, "STMIB (STMFA)");
        return;
    }

    intr->name     = "STMIB (STMFA)";
    intr->family   = INTR_FAM_LOADSTOREMULTI;
    intr->opcode   = LOADSTOREMULTI_STMIB;
    intr->srcn_reg = rn;
    intr->reg_list = reg_list;

    if (w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.204 - STR (immediate, ARM)
//   - STR<c> <Rt>, [<Rn>{, #+/-<imm12>}]
//   - STR<c> <Rt>, [<Rn>], #+/-<imm12>
//   - STR<c> <Rt>, [<Rn>, #+/-<imm12>]!
//   - cond 010 P U 0 W 0 Rn Rt imm12
static void decode_a_8_8_204_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b010 || bit(insn, 22) != 0 || bit(insn, 20) != 0) {
        impossible(insn, intr, "STR (immediate, ARM)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE STRT");
        return;
    }

    if (rn == 0b1101 && p == 1 && u == 0 && w == 1 && imm12 == 0b000000000100) {
        decode_a_8_8_133_a2(insn, intr);
        return;
    }

    if ((w || !p) && (rn == CPU_REG_PC || rn == rt)) {
        unpredictable(insn, intr, "STR (immediate, ARM)");
        return;
    }

    intr->name      = "STR (immediate, ARM)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STR;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = imm12;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.205 - STR (register)
//   - STR<c> <Rt>, [<Rn>,+/-<Rm>{, <shift>}]{!}
//   - STR<c> <Rt>, [<Rn>],+/-<Rm>{, <shift>}
//   - cond 011 P U 0 W 0 Rn Rt imm5 type(2) 0 Rm
static void decode_a_8_8_205_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b011 || bit(insn, 22) != 0 || bit(insn, 20) != 0 || bit(insn, 4) != 0) {
        impossible(insn, intr, "STR (register)");
        return;
    }

    uint32_t p    = bit (insn, 24);
    uint32_t u    = bit (insn, 23);
    uint32_t w    = bit (insn, 21);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rt   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE STRT");
        return;
    }

    if (rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "STR (register)");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "STR (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STR;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.207 - STRB (immediate, ARM)
//   - STRB<c> <Rt>, [<Rn>{, #+/-<imm12>}]
//   - STRB<c> <Rt>, [<Rn>], #+/-<imm12>
//   - STRB<c> <Rt>, [<Rn>, #+/-<imm12>]!
//   - cond 010 P U 1 W 0 Rn Rt imm12
static void decode_a_8_8_207_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b010 || bit(insn, 22) != 1 || bit(insn, 20) != 0) {
        impossible(insn, intr, "STRB (immediate, ARM)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE STRBT");
        return;
    }

    if (rt == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "STRB (immediate, ARM)");
        return;
    }

    intr->name      = "STRB (immediate, ARM)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STRB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = imm12;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.208 - STRB (register)
//   - STRB<c> <Rt>, [<Rn>,+/-<Rm>{, <shift>}]{!}
//   - STRB<c> <Rt>, [<Rn>],+/-<Rm>{, <shift>}
//   - cond 011 P U 1 W 0 Rn Rt imm5 type(2) 0 Rm
static void decode_a_8_8_208_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b011 || bit(insn, 22) != 1 || bit(insn, 20) != 0 || bit(insn, 4) != 0) {
        impossible(insn, intr, "STRB (register)");
        return;
    }

    uint32_t p    = bit (insn, 24);
    uint32_t u    = bit (insn, 23);
    uint32_t w    = bit (insn, 21);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rt   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE STRBT");
        return;
    }

    if (rt == CPU_REG_PC || rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "STRB (register)");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "STRB (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STRB;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.209 - STRBT A1
//   - STRBT<c> <Rt>, [<Rn>], #+/-<imm12>
//   - cond 0100 U 110 Rn Rt imm12
static void decode_a_8_8_209_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0100 || bits(insn, 22, 20) != 0b110) {
        impossible(insn, intr, "STRBT A1");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rt == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rn == rt) {
        unpredictable(insn, intr, "STRBT A1");
        return;
    }

    intr->name      = "STRBT A1";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STRB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = imm12;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.209 - STRBT A2
//   - STRBT<c> <Rt>, [<Rn>],+/-<Rm>{, <shift>}
//   - cond 0110 U 110 Rn Rt imm5 type(2) 0 Rm
static void decode_a_8_8_209_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0110 || bits(insn, 22, 20) != 0b110 || bit(insn, 4) != 0) {
        impossible(insn, intr, "STRBT A2");
        return;
    }

    uint32_t u    = bit (insn, 23);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rt   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rt == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rn == rt ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "STRBT A2");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "STRBT A2";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STRB;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.210 - STRD (immediate)
//   - STRD<c> <Rt>, <Rt2>, [<Rn>{, #+/-<imm8>}]
//   - STRD<c> <Rt>, <Rt2>, [<Rn>], #+/-<imm8>
//   - STRD<c> <Rt>, <Rt2>, [<Rn>, #+/-<imm8>]!
//   - cond 000 P U 1 W 0 Rn Rt imm4H 1111 imm4L
static void decode_a_8_8_210_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 1 || bit(insn, 20) != 0 || bits(insn, 7, 4) != 0b1111) {
        impossible(insn, intr, "STRD (immediate)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    uint32_t rt2 = rt + 1;

    if (bit(rt, 0) == 1 ||
        (p == 0 && w == 1) ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt || rn == rt2)) ||
        rt2 == CPU_REG_PC) {
        unpredictable(insn, intr, "STRD (immediate)");
        return;
    }

    intr->name      = "STRD (immediate)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STRD;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = (imm4h << 4) | imm4l;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.211 - STRD (register)
//   - STRD<c> <Rt>, <Rt2>, [<Rn>,+/-<Rm>]{!}
//   - STRD<c> <Rt>, <Rt2>, [<Rn>],+/-<Rm>
//   - cond 000 P U 0 W 0 Rn Rt 0000 1111 Rm
static void decode_a_8_8_211_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 0 || bit(insn, 20) != 0 || bits(insn, 11, 4) != 0b00001111) {
        impossible(insn, intr, "STRD (register)");
        return;
    }

    uint32_t p  = bit (insn, 24);
    uint32_t u  = bit (insn, 23);
    uint32_t w  = bit (insn, 21);
    uint32_t rn = bits(insn, 19, 16);
    uint32_t rt = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    uint32_t rt2 = rt + 1;

    if (bit(rt, 0) == 1 ||
        (p == 0 && w == 1) ||
        rt2 == CPU_REG_PC || rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt || rn == rt2))) {
        unpredictable(insn, intr, "STRD (register)");
        return;
    }

    intr->name      = "STRD (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STRD;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = 0;
    intr->shft_type = SHFT_LSL;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.217 - STRH (immediate, ARM)
//   - STRH<c> <Rt>, [<Rn>{, #+/-<imm8>}]
//   - STRH<c> <Rt>, [<Rn>], #+/-<imm8>
//   - STRH<c> <Rt>, [<Rn>, #+/-<imm8>]!
//   - cond 000 P U 1 W 0 Rn Rt imm4H 1011 imm4L
static void decode_a_8_8_217_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 1 || bit(insn, 20) != 0 || bits(insn, 7, 4) != 0b1011) {
        impossible(insn, intr, "STRH (immediate, ARM)");
        return;
    }

    uint32_t p     = bit (insn, 24);
    uint32_t u     = bit (insn, 23);
    uint32_t w     = bit (insn, 21);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm4h = bits(insn, 11,  8);
    uint32_t imm4l = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE STRHT");
        return;
    }

    if (rt == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "STRH (immediate, ARM)");
        return;
    }

    intr->name      = "STRH (immediate, ARM)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STRH;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = (imm4h << 4) | imm4l;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.218 - STRH (register)
//   - STRH<c> <Rt>, [<Rn>,+/-<Rm>]{!}
//   - STRH<c> <Rt>, [<Rn>],+/-<Rm>
//   - cond 000 P U 0 W 0 Rn Rt 0000 1011 Rm
static void decode_a_8_8_218_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 22) != 0 || bit(insn, 20) != 0 || bits(insn, 11, 4) != 0b00001011) {
        impossible(insn, intr, "STRH (register)");
        return;
    }

    uint32_t p  = bit (insn, 24);
    uint32_t u  = bit (insn, 23);
    uint32_t w  = bit (insn, 21);
    uint32_t rn = bits(insn, 19, 16);
    uint32_t rt = bits(insn, 15, 12);
    uint32_t rm = bits(insn,  3,  0);

    if (p == 0 && w == 1) {
        impossible(insn, intr, "SEE STRHT");
        return;
    }

    if (rt == CPU_REG_PC || rm == CPU_REG_PC ||
        ((w || !p) && (rn == CPU_REG_PC || rn == rt))) {
        unpredictable(insn, intr, "STRH (register)");
        return;
    }

    intr->name      = "STRH (register)";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STRH;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = 0;
    intr->shft_type = SHFT_LSL;

    if (p)       intr->flags |= INTR_FLAGS_LDST_INDEX;
    if (u)       intr->flags |= INTR_FLAGS_LDST_ADD;
    if (!p || w) intr->flags |= INTR_FLAGS_WRITEBACK;
}

// Manual A8.8.220 - STRT A1
//   - STRT<c> <Rt>, [<Rn>] {, #+/-<imm12>}
//   - cond 0100 U 010 Rn Rt imm12
static void decode_a_8_8_220_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0100 || bits(insn, 22, 20) != 0b010) {
        impossible(insn, intr, "STRT A1");
        return;
    }

    uint32_t u     = bit (insn, 23);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rt    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rn == CPU_REG_PC ||
        rn == rt) {
        unpredictable(insn, intr, "STRT A1");
        return;
    }

    intr->name      = "STRT A1";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STR;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rt;
    intr->srcn_reg  = rn;
    intr->imm       = imm12;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.220 - STRT A2
//   - STRT<c> <Rt>, [<Rn>],+/-<Rm>{, <shift>}
//   - cond 0110 U 010 Rn Rt imm5 type(2) 0 Rm
static void decode_a_8_8_220_a2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0110 || bits(insn, 22, 20) != 0b010 || bit(insn, 4) != 0) {
        impossible(insn, intr, "STRT A2");
        return;
    }

    uint32_t u    = bit (insn, 23);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rt   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rn == CPU_REG_PC ||
        rn == rt ||
        rm == CPU_REG_PC) {
        unpredictable(insn, intr, "STRT A2");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "STRT A2";
    intr->family    = INTR_FAM_LOADSTORE;
    intr->opcode    = LOADSTORE_STR;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rt;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    intr->flags |= INTR_FLAGS_WRITEBACK;
    if (u) intr->flags |= INTR_FLAGS_LDST_ADD;
}

// Manual A8.8.225 - SUB (SP minus immediate)
//   - SUB{S}<c> <Rd>, SP, #<const>
//   - cond 00 1 0010 S 1101 Rd imm12
static void decode_a_8_8_225_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010010 || bits(insn, 19, 16) != 0b1101) {
        impossible(insn, intr, "SUB (SP minus immediate)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "SUB (SP minus immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SUB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = CPU_REG_SP;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.226 - SUB (SP minus register)
//   - SUB{S}<c> <Rd>, SP, <Rm>{, <shift>}
//   - cond 00 0 0010 S 1101 Rd imm5 type(2) 0 Rm
static void decode_a_8_8_226_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000010 || bits(insn, 19, 16) != 0b1101 || bit(insn, 4) != 0) {
        impossible(insn, intr, "SUB (SP minus register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "SUB (SP minus register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SUB;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = CPU_REG_SP;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.222 - SUB (immediate, ARM)
//   - SUB{S}<c> <Rd>, <Rn>, #<const>
//   - cond 00 1 0010 S Rn Rd imm12
static void decode_a_8_8_222_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0010010) {
        impossible(insn, intr, "SUB (immediate, ARM)");
        return;
    }

    uint32_t s     = bit (insn, 20);
    uint32_t rn    = bits(insn, 19, 16);
    uint32_t rd    = bits(insn, 15, 12);
    uint32_t imm12 = bits(insn, 11,  0);

    if (rn == CPU_REG_PC && !s) {
        impossible(insn, intr, "SUB (immediate, ARM)");
        return;
    }

    if (rn == CPU_REG_SP) {
        decode_a_8_8_225_a1(insn, intr);
        return;
    }

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    intr->name      = "SUB (immediate, ARM)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SUB;
    intr->opkind    = OPKIND_IMM;
    intr->dest_reg  = rd;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.223 - SUB (register)
//   - SUB{S}<c> <Rd>, <Rn>, <Rm>{, <shift>}
//   - cond 00 0 0010 S Rn Rd imm5 type(2) 0 Rm
static void decode_a_8_8_223_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000010 || bit(insn, 4) != 0) {
        impossible(insn, intr, "SUB (register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC && s) {
        unimplemented(insn, intr, "SUBS PC, LR and related instructions");
        return;
    }

    if (rn == CPU_REG_SP) {
        decode_a_8_8_226_a1(insn, intr);
        return;
    }

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "SUB (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SUB;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    if (s)                intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (rd == CPU_REG_PC) intr->flags |= INTR_FLAGS_WRITE_PC;
}

// Manual A8.8.224 - SUB (register-shifted register)
//   - SUB{S}<c> <Rd>, <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 0010 S Rn Rd Rs 0 type(2) 1 Rm
static void decode_a_8_8_224_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000010 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "SUB (register-shifted register)");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rd == CPU_REG_PC ||
        rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "SUB (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "SUB (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_SUB;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->dest_reg  = rd;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.237 - TEQ (immediate)
//   - TEQ<c> <Rn>, #<const>
//   - cond 00 1 1001 1 Rn 0000 imm12
static void decode_a_8_8_237_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00110011 || bits(insn, 15, 12) != 0b0000) {
        impossible(insn, intr, "TEQ (immediate)");
        return;
    }

    uint32_t rn    = bits(insn, 19, 16);
    uint32_t imm12 = bits(insn, 11,  0);

    intr->name      = "TEQ (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_TEQ;
    intr->opkind    = OPKIND_IMM;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (bits(imm12, 11, 8) != 0) intr->flags |= INTR_FLAGS_IMM_CARRY;
}

// Manual A8.8.238 - TEQ (register)
//   - TEQ<c> <Rn>, <Rm>{, <shift>}
//   - cond 00 0 1001 1 Rn 0000 imm5 type(2) 0 Rm
static void decode_a_8_8_238_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00010011 || bits(insn, 15, 12) != 0b0000 || bit(insn, 4) != 0) {
        impossible(insn, intr, "TEQ (register)");
        return;
    }

    uint32_t rn   = bits(insn, 19, 16);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "TEQ (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_TEQ;
    intr->opkind    = OPKIND_REG;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.239 - TEQ (register-shifted register)
//   - TEQ<c> <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 1001 1 Rn 0000 Rs 0 type(2) 1 Rm
static void decode_a_8_8_239_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00010011 || bits(insn, 15, 12) != 0b0000 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "TEQ (register-shifted register)");
        return;
    }

    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "TEQ (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "TEQ (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_TEQ;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.240 - TST (immediate)
//   - TST<c> <Rn>, #<const>
//   - cond 00 1 1000 1 Rn 0000 imm12
static void decode_a_8_8_240_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00110001 || bits(insn, 15, 12) != 0b0000) {
        impossible(insn, intr, "TST (immediate)");
        return;
    }

    uint32_t rn    = bits(insn, 19, 16);
    uint32_t imm12 = bits(insn, 11,  0);

    intr->name      = "TST (immediate)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_TST;
    intr->opkind    = OPKIND_IMM;
    intr->srcn_reg  = rn;
    intr->imm       = arm_expand_imm(imm12);

    intr->flags |= INTR_FLAGS_SET_FLAGS;
    if (bits(imm12, 11, 8) != 0) intr->flags |= INTR_FLAGS_IMM_CARRY;
}

// Manual A8.8.241 - TST (register)
//   - TST<c> <Rn>, <Rm>{, <shift>}
//   - cond 00 0 1000 1 Rn 0000 imm5 type(2) 0 Rm
static void decode_a_8_8_241_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00010001 || bits(insn, 15, 12) != 0b0000 || bit(insn, 4) != 0) {
        impossible(insn, intr, "TST (register)");
        return;
    }

    uint32_t rn   = bits(insn, 19, 16);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    uint32_t amt = imm5;
    enum shft_type shft_type = decode_imm_shift(type, &amt);

    intr->name      = "TST (register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_TST;
    intr->opkind    = OPKIND_REG;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_amt  = amt;
    intr->shft_type = shft_type;
    intr->imm       = imm5;

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.242 - TST (register-shifted register)
//   - TST<c> <Rn>, <Rm>, <type> <Rs>
//   - cond 00 0 1000 1 Rn 0000 Rs 0 type(2) 1 Rm
static void decode_a_8_8_242_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00010001 || bits(insn, 15, 12) != 0b0000 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "TST (register-shifted register)");
        return;
    }

    uint32_t rn   = bits(insn, 19, 16);
    uint32_t rs   = bits(insn, 11,  8);
    uint32_t type = bits(insn,  6,  5);
    uint32_t rm   = bits(insn,  3,  0);

    if (rn == CPU_REG_PC ||
        rm == CPU_REG_PC ||
        rs == CPU_REG_PC) {
        unpredictable(insn, intr, "TST (register-shifted register)");
        return;
    }

    enum shft_type shft_type = decode_reg_shift(&type);

    intr->name      = "TST (register-shifted register)";
    intr->family    = INTR_FAM_DATAPROC;
    intr->opcode    = DATAPROC_TST;
    intr->opkind    = OPKIND_REG_SHIFTED_REG;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
    intr->shft_reg  = rs;
    intr->shft_type = shft_type;

    intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.255 - UMAAL
//   - UMAAL<c> <RdLo>, <RdHi>, <Rn>, <Rm>
//   - cond 00000100 RdHi RdLo Rm 1001 Rn
static void decode_a_8_8_255_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 20) != 0b00000100 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "UMAAL");
        return;
    }

    uint32_t rdhi = bits(insn, 19, 16);
    uint32_t rdlo = bits(insn, 15, 12);
    uint32_t rm   = bits(insn, 11,  8);
    uint32_t rn   = bits(insn,  3,  0);

    if (rdlo == CPU_REG_PC ||
        rdhi == CPU_REG_PC ||
        rn   == CPU_REG_PC ||
        rm   == CPU_REG_PC ||
        rdhi == rdlo) {
        unpredictable(insn, intr, "UMAAL");
        return;
    }

    intr->name      = "UMAAL";
    intr->family    = INTR_FAM_MULTIPLY;
    intr->opcode    = MULTIPLY_UMAAL;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rdlo;
    intr->dsth_reg  = rdhi;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;
}

// Manual A8.8.256 - UMLAL
//   - UMLAL{S}<c> <RdLo>, <RdHi>, <Rn>, <Rm>
//   - cond 0000101 S RdHi RdLo Rm 1001 Rn
static void decode_a_8_8_256_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000101 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "UMLAL");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rdhi = bits(insn, 19, 16);
    uint32_t rdlo = bits(insn, 15, 12);
    uint32_t rm   = bits(insn, 11,  8);
    uint32_t rn   = bits(insn,  3,  0);

    if (rdlo == CPU_REG_PC ||
        rdhi == CPU_REG_PC ||
        rn   == CPU_REG_PC ||
        rm   == CPU_REG_PC ||
        rdhi == rdlo) {
        unpredictable(insn, intr, "UMLAL");
        return;
    }

    intr->name      = "UMLAL";
    intr->family    = INTR_FAM_MULTIPLY;
    intr->opcode    = MULTIPLY_UMLAL;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rdlo;
    intr->dsth_reg  = rdhi;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.257 - UMULL
//   - UMULL{S}<c> <RdLo>, <RdHi>, <Rn>, <Rm>
//   - cond 0000100 S RdHi RdLo Rm 1001 Rn
static void decode_a_8_8_257_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 21) != 0b0000100 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "UMULL");
        return;
    }

    uint32_t s    = bit (insn, 20);
    uint32_t rdhi = bits(insn, 19, 16);
    uint32_t rdlo = bits(insn, 15, 12);
    uint32_t rm   = bits(insn, 11,  8);
    uint32_t rn   = bits(insn,  3,  0);

    if (rdlo == CPU_REG_PC ||
        rdhi == CPU_REG_PC ||
        rn   == CPU_REG_PC ||
        rm   == CPU_REG_PC ||
        rdhi == rdlo) {
        unpredictable(insn, intr, "UMULL");
        return;
    }

    intr->name      = "UMULL";
    intr->family    = INTR_FAM_MULTIPLY;
    intr->opcode    = MULTIPLY_UMULL;
    intr->opkind    = OPKIND_REG;
    intr->dest_reg  = rdlo;
    intr->dsth_reg  = rdhi;
    intr->srcm_reg  = rm;
    intr->srcn_reg  = rn;

    if (s) intr->flags |= INTR_FLAGS_SET_FLAGS;
}

// Manual A8.8.247 - UDF
//   - UDF<c> #<imm16>
//   - 1110 011 11111 imm12 1111 imm4
static void decode_a_8_8_247_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 31, 20) != 0b111001111111 || bits(insn, 7, 4) != 0b1111) {
        impossible(insn, intr, "UDF");
        return;
    }

    uint32_t imm12 = bits(insn, 19, 8);
    uint32_t imm4  = bits(insn,  3, 0);

    intr->name   = "UDF";
    intr->family = INTR_FAM_SYSTEM;
    intr->opcode = SYSTEM_UDF;
    intr->opkind = OPKIND_IMM;
    intr->imm    = (imm12 << 4) | imm4;
}

// Manual A8.8.288 - SVC
//   - SVC<c> #<imm24>
//   - cond 1111 imm24
static void decode_a_8_8_288_a1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b1111) {
        impossible(insn, intr, "SVC");
        return;
    }

    uint32_t imm24 = bits(insn, 23, 0);

    intr->name   = "SVC";
    intr->family = INTR_FAM_SYSTEM;
    intr->opcode = SYSTEM_SVC;
    intr->opkind = OPKIND_IMM;
    intr->imm    = imm24;
}

// Manual A5.2.1 - Data-processing (register)
//   - cond 000 op(5) xxxx xxxx imm5 op2(2) 0 xxxx
static void decode_a_5_2_1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 4) != 0) {
        impossible(insn, intr, "Data-processing (register)");
        return;
    }
    uint32_t op   = bits(insn, 24, 20);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t op2  = bits(insn,  6,  5);
    if      (BC(op, 0000x))                                   decode_a_8_8_14_a1(insn, intr);
    else if (BC(op, 0001x))                                   decode_a_8_8_47_a1(insn, intr);
    else if (BC(op, 0010x))                                   decode_a_8_8_223_a1(insn, intr);
    else if (BC(op, 0011x))                                   decode_a_8_8_153_a1(insn, intr);
    else if (BC(op, 0100x))                                   decode_a_8_8_7_a1(insn, intr);
    else if (BC(op, 0101x))                                   decode_a_8_8_2_a1(insn, intr);
    else if (BC(op, 0110x))                                   decode_a_8_8_162_a1(insn, intr);
    else if (BC(op, 0111x))                                   decode_a_8_8_156_a1(insn, intr);
    else if (BC(op, 10xx0))                                   impossible(insn, intr, "Data-processing and miscellaneous instructions");
    else if (BC(op, 10001))                                   decode_a_8_8_241_a1(insn, intr);
    else if (BC(op, 10011))                                   decode_a_8_8_238_a1(insn, intr);
    else if (BC(op, 10101))                                   decode_a_8_8_38_a1(insn, intr);
    else if (BC(op, 10111))                                   decode_a_8_8_35_a1(insn, intr);
    else if (BC(op, 1100x))                                   decode_a_8_8_123_a1(insn, intr);
    else if (BC(op, 1101x) && op2 == 0b00 && imm5 == 0b00000) decode_a_8_8_104_a1(insn, intr);
    else if (BC(op, 1101x) && op2 == 0b00 && imm5 != 0b00000) decode_a_8_8_94_a1(insn, intr);
    else if (BC(op, 1101x) && op2 == 0b01)                    decode_a_8_8_96_a1(insn, intr);
    else if (BC(op, 1101x) && op2 == 0b10)                    decode_a_8_8_16_a1(insn, intr);
    else if (BC(op, 1101x) && op2 == 0b11 && imm5 == 0b00000) decode_a_8_8_151_a1(insn, intr);
    else if (BC(op, 1101x) && op2 == 0b11 && imm5 != 0b00000) decode_a_8_8_149_a1(insn, intr);
    else if (BC(op, 1110x))                                   decode_a_8_8_22_a1(insn, intr);
    else if (BC(op, 1111x))                                   decode_a_8_8_116_a1(insn, intr);
    else unknown(insn, intr, "Data-processing (register)");
}

// Manual A5.2.2 - Data-processing (register-shifted register)
//   - cond 000 op1(5) xxxx xxxx xxxx 0 op2(2) 1 xxxx
static void decode_a_5_2_2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 7) != 0 || bit(insn, 4) != 1) {
        impossible(insn, intr, "Data-processing (register-shifted register)");
        return;
    }
    uint32_t op1 = bits(insn, 24, 20);
    uint32_t op2 = bits(insn,  6,  5);
    if      (BC(op1, 0000x))                decode_a_8_8_15_a1(insn, intr);
    else if (BC(op1, 0001x))                decode_a_8_8_48_a1(insn, intr);
    else if (BC(op1, 0010x))                decode_a_8_8_224_a1(insn, intr);
    else if (BC(op1, 0011x))                decode_a_8_8_154_a1(insn, intr);
    else if (BC(op1, 0100x))                decode_a_8_8_8_a1(insn, intr);
    else if (BC(op1, 0101x))                decode_a_8_8_3_a1(insn, intr);
    else if (BC(op1, 0110x))                decode_a_8_8_163_a1(insn, intr);
    else if (BC(op1, 0111x))                decode_a_8_8_157_a1(insn, intr);
    else if (BC(op1, 10xx0))                impossible(insn, intr, "Data-processing and miscellaneous instructions");
    else if (BC(op1, 10001))                decode_a_8_8_242_a1(insn, intr);
    else if (BC(op1, 10011))                decode_a_8_8_239_a1(insn, intr);
    else if (BC(op1, 10101))                decode_a_8_8_39_a1(insn, intr);
    else if (BC(op1, 10111))                decode_a_8_8_36_a1(insn, intr);
    else if (BC(op1, 1100x))                decode_a_8_8_124_a1(insn, intr);
    else if (BC(op1, 1101x) && op2 == 0b00) decode_a_8_8_95_a1(insn, intr);
    else if (BC(op1, 1101x) && op2 == 0b01) decode_a_8_8_97_a1(insn, intr);
    else if (BC(op1, 1101x) && op2 == 0b10) decode_a_8_8_17_a1(insn, intr);
    else if (BC(op1, 1101x) && op2 == 0b11) decode_a_8_8_150_a1(insn, intr);
    else if (BC(op1, 1110x))                decode_a_8_8_23_a1(insn, intr);
    else if (BC(op1, 1111x))                decode_a_8_8_117_a1(insn, intr);
    else unknown(insn, intr, "Data-processing (register-shifted register)");
}

// Manual A5.2.3 - Data-processing (immediate)
//   - cond 001 op(5) Rn xxxx xxxx xxxx xxxx
static void decode_a_5_2_3(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b001) {
        impossible(insn, intr, "Data-processing (immediate)");
        return;
    }
    uint32_t op = bits(insn, 24, 20);
    uint32_t rn = bits(insn, 19, 16);
    if      (BC(op, 0000x))                 decode_a_8_8_13_a1(insn, intr);
    else if (BC(op, 0001x))                 decode_a_8_8_46_a1(insn, intr);
    else if (BC(op, 0010x) && rn != 0b1111) decode_a_8_8_222_a1(insn, intr);
    else if (BC(op, 0010x) && rn == 0b1111) decode_a_8_8_12_a2(insn, intr);
    else if (BC(op, 0011x))                 decode_a_8_8_152_a1(insn, intr);
    else if (BC(op, 0100x) && rn != 0b1111) decode_a_8_8_5_a1(insn, intr);
    else if (BC(op, 0100x) && rn == 0b1111) decode_a_8_8_12_a1(insn, intr);
    else if (BC(op, 0101x))                 decode_a_8_8_1_a1(insn, intr);
    else if (BC(op, 0110x))                 decode_a_8_8_161_a1(insn, intr);
    else if (BC(op, 0111x))                 decode_a_8_8_155_a1(insn, intr);
    else if (BC(op, 10xx0))                 impossible(insn, intr, "Data-processing and miscellaneous instructions");
    else if (BC(op, 10001))                 decode_a_8_8_240_a1(insn, intr);
    else if (BC(op, 10011))                 decode_a_8_8_237_a1(insn, intr);
    else if (BC(op, 10101))                 decode_a_8_8_37_a1(insn, intr);
    else if (BC(op, 10111))                 decode_a_8_8_34_a1(insn, intr);
    else if (BC(op, 1100x))                 decode_a_8_8_122_a1(insn, intr);
    else if (BC(op, 1101x))                 decode_a_8_8_102_a1(insn, intr);
    else if (BC(op, 1110x))                 decode_a_8_8_21_a1(insn, intr);
    else if (BC(op, 1111x))                 decode_a_8_8_115_a1(insn, intr);
    else unknown(insn, intr, "Data-processing (immediate)");
}

// Manual A5.2.5 - Multiply and multiply accumulate
//   - cond 0000 op(4) xxxx xxxx xxxx 1001 xxxx
static void decode_a_5_2_5(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0000 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "Multiply and multiply accumulate");
        return;
    }
    uint32_t op = bits(insn, 23, 20);
    if      (BC(op, 000x)) decode_a_8_8_114_a1(insn, intr);
    else if (BC(op, 001x)) decode_a_8_8_100_a1(insn, intr);
    else if (BC(op, 0100)) decode_a_8_8_255_a1(insn, intr);
    else if (BC(op, 0101)) undefined(insn, intr, "Multiply and multiply accumulate");
    else if (BC(op, 0110)) decode_a_8_8_101_a1(insn, intr);
    else if (BC(op, 0111)) undefined(insn, intr, "Multiply and multiply accumulate");
    else if (BC(op, 100x)) decode_a_8_8_257_a1(insn, intr);
    else if (BC(op, 101x)) decode_a_8_8_256_a1(insn, intr);
    else if (BC(op, 110x)) decode_a_8_8_189_a1(insn, intr);
    else if (BC(op, 111x)) decode_a_8_8_178_a1(insn, intr);
    else unknown(insn, intr, "Multiply and multiply accumulate");
}

// Manual A5.2.6 - Saturating addition and subtraction
//   - cond 0001 0 op(2) 0 xxxx xxxx xxxx 0101 xxxx
static void decode_a_5_2_6(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 23) != 0b00010 || bit(insn, 20) != 0 || bits(insn, 7, 4) != 0b0101) {
        impossible(insn, intr, "Saturating addition and subtraction");
        return;
    }
    uint32_t op = bits(insn, 22, 21);
    if      (op == 0b00) unimplemented(insn, intr, "QADD");
    else if (op == 0b01) unimplemented(insn, intr, "QSUB");
    else if (op == 0b10) unimplemented(insn, intr, "QDADD");
    else if (op == 0b11) unimplemented(insn, intr, "QDSUB");
    else unknown(insn, intr, "Saturating addition and subtraction");
}

// Manual A5.2.7 - Halfword multiply and multiply accumulate
//   - cond 0001 0 op1(2) 0 xxxx xxxx xxxx 1 x op(1) 0 xxxx
static void decode_a_5_2_7(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 23) != 0b00010 || bit(insn, 20) != 0 || bit(insn, 7) != 1 || bit(insn, 4) != 0) {
        impossible(insn, intr, "Halfword multiply and multiply accumulate");
        return;
    }
    uint32_t op1 = bits(insn, 22, 21);
    uint32_t op  = bit (insn,  5);
    if      (op1 == 0b00)            unimplemented(insn, intr, "SMLABB, SMLABT, SMLATB, SMLATT");
    else if (op1 == 0b01 && op == 0) unimplemented(insn, intr, "SMLAWB, SMLAWT");
    else if (op1 == 0b01 && op == 1) unimplemented(insn, intr, "SMULWB, SMULWT");
    else if (op1 == 0b10)            unimplemented(insn, intr, "SMLALBB, SMLALBT, SMLALTB, SMLALTT");
    else if (op1 == 0b11)            unimplemented(insn, intr, "SMULBB, SMULBT, SMULTB, SMULTT");
    else unknown(insn, intr, "Halfword multiply and multiply accumulate");
}

// Manual A5.2.8 - Extra load/store instructions
//   - cond 000 op1(5) Rn xxxx xxxx 1 op2(2) 1 xxxx
static void decode_a_5_2_8(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b000 || bit(insn, 7) != 1 || bit(insn, 4) != 1) {
        impossible(insn, intr, "Extra load/store instructions");
        return;
    }
    uint32_t op1 = bits(insn, 24, 20);
    uint32_t rn  = bits(insn, 19, 16);
    uint32_t op2 = bits(insn,  6,  5);
    if      (op2 == 0b01 && BC(op1, xx0x0))                 decode_a_8_8_218_a1(insn, intr);
    else if (op2 == 0b01 && BC(op1, xx0x1))                 decode_a_8_8_82_a1(insn, intr);
    else if (op2 == 0b01 && BC(op1, xx1x0))                 decode_a_8_8_217_a1(insn, intr);
    else if (op2 == 0b01 && BC(op1, xx1x1) && rn != 0b1111) decode_a_8_8_80_a1(insn, intr);
    else if (op2 == 0b01 && BC(op1, xx1x1) && rn == 0b1111) decode_a_8_8_81_a1(insn, intr);
    else if (op2 == 0b10 && BC(op1, xx0x0))                 decode_a_8_8_74_a1(insn, intr);
    else if (op2 == 0b10 && BC(op1, xx0x1))                 decode_a_8_8_86_a1(insn, intr);
    else if (op2 == 0b10 && BC(op1, xx1x0) && rn != 0b1111) decode_a_8_8_72_a1(insn, intr);
    else if (op2 == 0b10 && BC(op1, xx1x0) && rn == 0b1111) decode_a_8_8_73_a1(insn, intr);
    else if (op2 == 0b10 && BC(op1, xx1x1) && rn != 0b1111) decode_a_8_8_84_a1(insn, intr);
    else if (op2 == 0b10 && BC(op1, xx1x1) && rn == 0b1111) decode_a_8_8_85_a1(insn, intr);
    else if (op2 == 0b11 && BC(op1, xx0x0))                 decode_a_8_8_211_a1(insn, intr);
    else if (op2 == 0b11 && BC(op1, xx0x1))                 decode_a_8_8_90_a1(insn, intr);
    else if (op2 == 0b11 && BC(op1, xx1x0))                 decode_a_8_8_210_a1(insn, intr);
    else if (op2 == 0b11 && BC(op1, xx1x1) && rn != 0b1111) decode_a_8_8_88_a1(insn, intr);
    else if (op2 == 0b11 && BC(op1, xx1x1) && rn == 0b1111) decode_a_8_8_89_a1(insn, intr);
    else unknown(insn, intr, "Extra load/store instructions");
}

// Manual A5.2.9 - Extra load/store instructions, unprivileged
//   - cond 0000 xx 1 op(1) xxxx Rt xxxx 1 op2(2) 1 xxxx
static void decode_a_5_2_9(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0000 || bit(insn, 21) != 1 || bit(insn, 7) != 1 || bit(insn, 4) != 1) {
        impossible(insn, intr, "Extra load/store instructions, unprivileged");
        return;
    }
    uint32_t op  = bit (insn, 20);
    uint32_t rt  = bits(insn, 15, 12);
    uint32_t op2 = bits(insn,  6,  5);
    if      (BC(op2, 01) && op == 0)                 unimplemented(insn, intr, "STRHT");
    else if (BC(op2, 01) && op == 1)                 unimplemented(insn, intr, "LDRHT");
    else if (BC(op2, 1x) && op == 0 && BC(rt, xxx0)) unpredictable(insn, intr, "Extra load/store instructions, unprivileged");
    else if (BC(op2, 1x) && op == 0 && BC(rt, xxx1)) undefined(insn, intr, "Extra load/store instructions, unprivileged");
    else if (BC(op2, 10) && op == 1)                 unimplemented(insn, intr, "LDRSBT");
    else if (BC(op2, 11) && op == 1)                 unimplemented(insn, intr, "LDRSHT");
    else unknown(insn, intr, "Extra load/store instructions, unprivileged");
}

// Manual A5.2.10 - Synchronization primitives
//   - cond 0001 op(4) xxxx xxxx xxxx 1001 xxxx
static void decode_a_5_2_10(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 24) != 0b0001 || bits(insn, 7, 4) != 0b1001) {
        impossible(insn, intr, "Synchronization primitives");
        return;
    }
    uint32_t op = bits(insn, 23, 20);
    if      (BC(op, 0x00)) unimplemented(insn, intr, "SWP, SWPB");
    else if (BC(op, 1000)) unimplemented(insn, intr, "STREX");
    else if (BC(op, 1001)) unimplemented(insn, intr, "LDREX");
    else if (BC(op, 1010)) unimplemented(insn, intr, "STREXD");
    else if (BC(op, 1011)) unimplemented(insn, intr, "LDREXD");
    else if (BC(op, 1100)) unimplemented(insn, intr, "STREXB");
    else if (BC(op, 1101)) unimplemented(insn, intr, "LDREXB");
    else if (BC(op, 1110)) unimplemented(insn, intr, "STREXH");
    else if (BC(op, 1111)) unimplemented(insn, intr, "LDREXH");
    else unknown(insn, intr, "Synchronization primitives");
}

// Manual A5.2.11 - MSR (immediate), and hints
//   - cond 00110 op(1) 10 op1(4) xxxx xxxx op2(8)
static void decode_a_5_2_11(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 23) != 0b00110 || bits(insn, 21, 20) != 0b10) {
        impossible(insn, intr, "MSR (immediate), and hints");
        return;
    }
    uint32_t op  = bit (insn, 22);
    uint32_t op1 = bits(insn, 19, 16);
    uint32_t op2 = bits(insn,  7,  0);
    if      (op == 0 && BC(op1, 0000) && BC(op2, 00000000)) unimplemented(insn, intr, "NOP");
    else if (op == 0 && BC(op1, 0000) && BC(op2, 00000001)) unimplemented(insn, intr, "YIELD");
    else if (op == 0 && BC(op1, 0000) && BC(op2, 00000010)) unimplemented(insn, intr, "WFE");
    else if (op == 0 && BC(op1, 0000) && BC(op2, 00000011)) unimplemented(insn, intr, "WFI");
    else if (op == 0 && BC(op1, 0000) && BC(op2, 00000100)) unimplemented(insn, intr, "SEV");
    else if (op == 0 && BC(op1, 0000) && BC(op2, 1111xxxx)) unimplemented(insn, intr, "DBG");
    else if (op == 0 && BC(op1, 0100))                      unimplemented(insn, intr, "MSR (immediate, application level)");
    else if (op == 0 && BC(op1, 1x00))                      unimplemented(insn, intr, "MSR (immediate, application level)");
    else if (op == 0 && BC(op1, xx01))                      unimplemented(insn, intr, "MSR (immediate, system level)");
    else if (op == 0 && BC(op1, xx1x))                      unimplemented(insn, intr, "MSR (immediate, system level)");
    else if (op == 1)                                       unimplemented(insn, intr, "MSR (immediate, system level)");
    else unknown(insn, intr, "MSR (immediate), and hints");
}

// Manual A5.2.12 - Miscellaneous instructions
//   - cond 000 10 op(2) 0 op1(4) xxxx xx B(1) x 0 op2(3) xxxx
static void decode_a_5_2_12(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 23) != 0b00010 || bit(insn, 20) != 0 || bit(insn, 7) != 0) {
        impossible(insn, intr, "Miscellaneous instructions");
        return;
    }
    uint32_t op  = bits(insn, 22, 21);
    uint32_t op1 = bits(insn, 19, 16);
    uint32_t b   = bit (insn,  9);
    uint32_t op2 = bits(insn,  6,  4);
    if      (op2 == 0b000 && b == 1 && BC(op, x0))                  unimplemented(insn, intr, "MRS (Banked register)");
    else if (op2 == 0b000 && b == 1 && BC(op, x1))                  unimplemented(insn, intr, "MSR (Banked register)");
    else if (op2 == 0b000 && b == 0 && BC(op, x0))                  unimplemented(insn, intr, "MRS");
    else if (op2 == 0b000 && b == 0 && BC(op, 01) && BC(op1, xx00)) unimplemented(insn, intr, "MSR (register, application level)");
    else if (op2 == 0b000 && b == 0 && BC(op, 01) && BC(op1, xx01)) unimplemented(insn, intr, "MSR (register, system level)");
    else if (op2 == 0b000 && b == 0 && BC(op, 01) && BC(op1, xx1x)) unimplemented(insn, intr, "MSR (register, system level)");
    else if (op2 == 0b000 && b == 0 && BC(op, 11))                  unimplemented(insn, intr, "MSR (register, system level)");
    else if (op2 == 0b001           && BC(op, 01))                  decode_a_8_8_27_a1(insn, intr);
    else if (op2 == 0b001           && BC(op, 11))                  decode_a_8_8_33_a1(insn, intr);
    else if (op2 == 0b010           && BC(op, 01))                  unimplemented(insn, intr, "BXJ");
    else if (op2 == 0b011           && BC(op, 01))                  decode_a_8_8_26_a1(insn, intr);
    else if (op2 == 0b101)                                          decode_a_5_2_6(insn, intr);
    else if (op2 == 0b110           && BC(op, 11))                  unimplemented(insn, intr, "ERET");
    else if (op2 == 0b111           && BC(op, 01))                  unimplemented(insn, intr, "BKPT");
    else if (op2 == 0b111           && BC(op, 10))                  unimplemented(insn, intr, "HVC");
    else if (op2 == 0b111           && BC(op, 11))                  unimplemented(insn, intr, "SMC");
    else unknown(insn, intr, "Miscellaneous instructions");
}

// Manual A5.4.1 - Parallel addition and subtraction, signed
//   - cond 011000 op1(2) xxxx xxxx xxxx op2(3) 1 xxxx
static void decode_a_5_4_1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b011000 || bit(insn, 4) != 1) {
        impossible(insn, intr, "Parallel addition and subtraction, signed");
        return;
    }
    uint32_t op1 = bits(insn, 21, 20);
    uint32_t op2 = bits(insn,  7,  5);
    if      (op1 == 0b01 && op2 == 0b000) unimplemented(insn, intr, "SADD16");
    else if (op1 == 0b01 && op2 == 0b001) unimplemented(insn, intr, "SASX");
    else if (op1 == 0b01 && op2 == 0b010) unimplemented(insn, intr, "SSAX");
    else if (op1 == 0b01 && op2 == 0b011) unimplemented(insn, intr, "SSUB16");
    else if (op1 == 0b01 && op2 == 0b100) unimplemented(insn, intr, "SADD8");
    else if (op1 == 0b01 && op2 == 0b111) unimplemented(insn, intr, "SSUB8");
    else if (op1 == 0b10 && op2 == 0b000) unimplemented(insn, intr, "QADD16");
    else if (op1 == 0b10 && op2 == 0b001) unimplemented(insn, intr, "QASX");
    else if (op1 == 0b10 && op2 == 0b010) unimplemented(insn, intr, "QSAX");
    else if (op1 == 0b10 && op2 == 0b011) unimplemented(insn, intr, "QSUB16");
    else if (op1 == 0b10 && op2 == 0b100) unimplemented(insn, intr, "QADD8");
    else if (op1 == 0b10 && op2 == 0b111) unimplemented(insn, intr, "QSUB8");
    else if (op1 == 0b11 && op2 == 0b000) unimplemented(insn, intr, "SHADD16");
    else if (op1 == 0b11 && op2 == 0b001) unimplemented(insn, intr, "SHASX");
    else if (op1 == 0b11 && op2 == 0b010) unimplemented(insn, intr, "SHSAX");
    else if (op1 == 0b11 && op2 == 0b011) unimplemented(insn, intr, "SHSUB16");
    else if (op1 == 0b11 && op2 == 0b100) unimplemented(insn, intr, "SHADD8");
    else if (op1 == 0b11 && op2 == 0b111) unimplemented(insn, intr, "SHSUB8");
    else unknown(insn, intr, "Parallel addition and subtraction, signed");
}

// Manual A5.4.2 - Parallel addition and subtraction, unsigned
//   - cond 011001 op1(2) xxxx xxxx xxxx op2(3) 1 xxxx
static void decode_a_5_4_2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b011001 || bit(insn, 4) != 1) {
        impossible(insn, intr, "Parallel addition and subtraction, unsigned");
        return;
    }
    uint32_t op1 = bits(insn, 21, 20);
    uint32_t op2 = bits(insn,  7,  5);
    if      (op1 == 0b01 && op2 == 0b000) unimplemented(insn, intr, "UADD16");
    else if (op1 == 0b01 && op2 == 0b001) unimplemented(insn, intr, "UASX");
    else if (op1 == 0b01 && op2 == 0b010) unimplemented(insn, intr, "USAX");
    else if (op1 == 0b01 && op2 == 0b011) unimplemented(insn, intr, "USUB16");
    else if (op1 == 0b01 && op2 == 0b100) unimplemented(insn, intr, "UADD8");
    else if (op1 == 0b01 && op2 == 0b111) unimplemented(insn, intr, "USUB8");
    else if (op1 == 0b10 && op2 == 0b000) unimplemented(insn, intr, "UQADD16");
    else if (op1 == 0b10 && op2 == 0b001) unimplemented(insn, intr, "UQASX");
    else if (op1 == 0b10 && op2 == 0b010) unimplemented(insn, intr, "UQSAX");
    else if (op1 == 0b10 && op2 == 0b011) unimplemented(insn, intr, "UQSUB16");
    else if (op1 == 0b10 && op2 == 0b100) unimplemented(insn, intr, "UQADD8");
    else if (op1 == 0b10 && op2 == 0b111) unimplemented(insn, intr, "UQSUB8");
    else if (op1 == 0b11 && op2 == 0b000) unimplemented(insn, intr, "UHADD16");
    else if (op1 == 0b11 && op2 == 0b001) unimplemented(insn, intr, "UHASX");
    else if (op1 == 0b11 && op2 == 0b010) unimplemented(insn, intr, "UHSAX");
    else if (op1 == 0b11 && op2 == 0b011) unimplemented(insn, intr, "UHSUB16");
    else if (op1 == 0b11 && op2 == 0b100) unimplemented(insn, intr, "UHADD8");
    else if (op1 == 0b11 && op2 == 0b111) unimplemented(insn, intr, "UHSUB8");
    else unknown(insn, intr, "Parallel addition and subtraction, unsigned");
}

// Manual A5.4.3 - Packing, unpacking, saturation, and reversal
//   - cond 01101 op1(3) A(4) xxxx xxxx op2(3) 1 xxxx
static void decode_a_5_4_3(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b01101 || bit(insn, 4) != 1) {
        impossible(insn, intr, "Packing, unpacking, saturation, and reversal");
        return;
    }
    uint32_t op1 = bits(insn, 22, 20);
    uint32_t a   = bits(insn, 19, 16);
    uint32_t op2 = bits(insn,  7,  5);
    if      (BC(op1, 000) && BC(op2, xx0))                unimplemented(insn, intr, "PKH");
    else if (BC(op1, 000) && BC(op2, 011) && a != 0b1111) unimplemented(insn, intr, "SXTAB16");
    else if (BC(op1, 000) && BC(op2, 011) && a == 0b1111) unimplemented(insn, intr, "SXTB16");
    else if (BC(op1, 000) && BC(op2, 101))                unimplemented(insn, intr, "SEL");
    else if (BC(op1, 01x) && BC(op2, xx0))                unimplemented(insn, intr, "SSAT");
    else if (BC(op1, 010) && BC(op2, 001))                unimplemented(insn, intr, "SSAT16");
    else if (BC(op1, 010) && BC(op2, 011) && a != 0b1111) unimplemented(insn, intr, "SXTAB");
    else if (BC(op1, 010) && BC(op2, 011) && a == 0b1111) unimplemented(insn, intr, "SXTB");
    else if (BC(op1, 011) && BC(op2, 001))                unimplemented(insn, intr, "REV");
    else if (BC(op1, 011) && BC(op2, 011) && a != 0b1111) unimplemented(insn, intr, "SXTAH");
    else if (BC(op1, 011) && BC(op2, 011) && a == 0b1111) unimplemented(insn, intr, "SXTH");
    else if (BC(op1, 011) && BC(op2, 101))                unimplemented(insn, intr, "REV16");
    else if (BC(op1, 100) && BC(op2, 011) && a != 0b1111) unimplemented(insn, intr, "UXTAB16");
    else if (BC(op1, 100) && BC(op2, 011) && a == 0b1111) unimplemented(insn, intr, "UXTB16");
    else if (BC(op1, 11x) && BC(op2, xx0))                unimplemented(insn, intr, "USAT");
    else if (BC(op1, 110) && BC(op2, 001))                unimplemented(insn, intr, "USAT16");
    else if (BC(op1, 110) && BC(op2, 011) && a != 0b1111) unimplemented(insn, intr, "UXTAB");
    else if (BC(op1, 110) && BC(op2, 011) && a == 0b1111) unimplemented(insn, intr, "UXTB");
    else if (BC(op1, 111) && BC(op2, 001))                unimplemented(insn, intr, "RBIT");
    else if (BC(op1, 111) && BC(op2, 011) && a != 0b1111) unimplemented(insn, intr, "UXTAH");
    else if (BC(op1, 111) && BC(op2, 011) && a == 0b1111) unimplemented(insn, intr, "UXTH");
    else if (BC(op1, 111) && BC(op2, 101))                unimplemented(insn, intr, "REVSH");
    else unknown(insn, intr, "Packing, unpacking, saturation, and reversal");
}

// Manual A5.4.4 - Signed multiply, signed and unsigned divide
//   - cond 01110 op1(3) xxxx A(4) xxxx op2(3) 1 xxxx
static void decode_a_5_4_4(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 22) != 0b01110 || bit(insn, 4) != 1) {
        impossible(insn, intr, "Signed multiply, signed and unsigned divide");
        return;
    }
    uint32_t op1 = bits(insn, 22, 20);
    uint32_t a   = bits(insn, 15, 12);
    uint32_t op2 = bits(insn,  7,  5);
    if      (op1 == 0b000 && BC(op2, 00x) && a != 0b1111) unimplemented(insn, intr, "SMLAD");
    else if (op1 == 0b000 && BC(op2, 00x) && a == 0b1111) unimplemented(insn, intr, "SMUAD");
    else if (op1 == 0b000 && BC(op2, 01x) && a != 0b1111) unimplemented(insn, intr, "SMLSD");
    else if (op1 == 0b000 && BC(op2, 01x) && a == 0b1111) unimplemented(insn, intr, "SMUSD");
    else if (op1 == 0b001 && BC(op2, 000))                unimplemented(insn, intr, "SDIV");
    else if (op1 == 0b011 && BC(op2, 000))                unimplemented(insn, intr, "UDIV");
    else if (op1 == 0b100 && BC(op2, 00x))                unimplemented(insn, intr, "SMLALD");
    else if (op1 == 0b100 && BC(op2, 01x))                unimplemented(insn, intr, "SMLSLD");
    else if (op1 == 0b101 && BC(op2, 00x) && a != 0b1111) unimplemented(insn, intr, "SMMLA");
    else if (op1 == 0b101 && BC(op2, 00x) && a == 0b1111) unimplemented(insn, intr, "SMMUL");
    else if (op1 == 0b101 && BC(op2, 11x))                unimplemented(insn, intr, "SMMLS");
    else unknown(insn, intr, "Signed multiply, signed and unsigned divide");
}

// Manual A5.7.1 - Memory hints, Advanced SIMD instructions, and miscellaneous intructions
//   - cond 11110 op1(7) Rn xxxx xxxx op2(4) xxxx
static void decode_a_5_7_1(uint32_t insn, struct intr *intr) {
    if (bits(insn, 31, 27) != 0b11110) {
        impossible(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
        return;
    }
    uint32_t op1 = bits(insn, 26, 20);
    uint32_t rn  = bits(insn, 19, 16);
    uint32_t op2 = bits(insn,  7,  4);
    if      (BC(op1, 0010000) && BC(op2, xx0x) && BC(rn,  xxx0)) unimplemented(insn, intr, "CPS (ARM)");
    else if (BC(op1, 0010000) && BC(op2, 0000) && BC(rn,  xxx1)) unimplemented(insn, intr, "SETEND");
    else if (BC(op1, 01xxxxx))                                   unimplemented(insn, intr, "Advanced SIMD data-processing instructions");
    else if (BC(op1, 100xxx0))                                   unimplemented(insn, intr, "Advanced SIMD element or structure load/store instructions");
    else if (BC(op1, 100x001))                                   unimplemented(insn, intr, "Unallocated memory hint");
    else if (BC(op1, 100x101))                                   unimplemented(insn, intr, "PLI (immediate, literal)");
    else if (BC(op1, 100xx11))                                   unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 101x001)                  && BC(rn, !1111)) unimplemented(insn, intr, "PLD, PLDW (immediate)");
    else if (BC(op1, 101x001)                  && BC(rn,  1111)) unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 101x101)                  && BC(rn, !1111)) unimplemented(insn, intr, "PLD, PLDW (immediate)");
    else if (BC(op1, 101x101)                  && BC(rn,  1111)) unimplemented(insn, intr, "PLD, PLDW (literal)");
    else if (BC(op1, 1010011))                                   unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 1010111) && BC(op2, 0000))                  unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 1010111) && BC(op2, 0001))                  unimplemented(insn, intr, "CLREX");
    else if (BC(op1, 1010111) && BC(op2, 001x))                  unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 1010111) && BC(op2, 0100))                  unimplemented(insn, intr, "DSB");
    else if (BC(op1, 1010111) && BC(op2, 0101))                  decode_a_8_8_43_a1(insn, intr);
    else if (BC(op1, 1010111) && BC(op2, 0110))                  unimplemented(insn, intr, "ISB");
    else if (BC(op1, 1010111) && BC(op2, 0111))                  unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 1010111) && BC(op2, 1xxx))                  unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 1011x11))                                   unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 110x001) && BC(op2, xxx0))                  unimplemented(insn, intr, "Unallocated memory hint");
    else if (BC(op1, 110x101) && BC(op2, xxx0))                  unimplemented(insn, intr, "PLI (register)");
    else if (BC(op1, 111x001) && BC(op2, xxx0))                  unimplemented(insn, intr, "PLD, PLDW (register)");
    else if (BC(op1, 111x101) && BC(op2, xxx0))                  unimplemented(insn, intr, "PLD, PLDW (register)");
    else if (BC(op1, 11xxx11) && BC(op2, xxx0))                  unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if (BC(op1, 1111111) && BC(op2, 1111))                  undefined(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else unknown(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
}

// Manual A5.2 - Data-processing and miscellaneous instructions
//   - cond 00 op(1) op1(5) xxxx xxxx xxxx op2(4) xxxx
static void decode_a_5_2(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 26) != 0b00) {
        impossible(insn, intr, "Data-processing and miscellaneous instructions");
        return;
    }
    uint32_t op  = bit (insn, 25);
    uint32_t op1 = bits(insn, 24, 20);
    uint32_t op2 = bits(insn,  7,  4);
    if      (op == 0 && BC(op1, !10xx0) && BC(op2, xxx0)) decode_a_5_2_1(insn, intr);
    else if (op == 0 && BC(op1, !10xx0) && BC(op2, 0xx1)) decode_a_5_2_2(insn, intr);
    else if (op == 0 && BC(op1,  10xx0) && BC(op2, 0xxx)) decode_a_5_2_12(insn, intr);
    else if (op == 0 && BC(op1,  10xx0) && BC(op2, 1xx0)) decode_a_5_2_7(insn, intr);
    else if (op == 0 && BC(op1,  0xxxx) && BC(op2, 1001)) decode_a_5_2_5(insn, intr);
    else if (op == 0 && BC(op1,  1xxxx) && BC(op2, 1001)) decode_a_5_2_10(insn, intr);
    else if (op == 0 && BC(op1, !0xx1x) && BC(op2, 1011)) decode_a_5_2_8(insn, intr);
    else if (op == 0 && BC(op1, !0xx1x) && BC(op2, 11x1)) decode_a_5_2_8(insn, intr);
    else if (op == 0 && BC(op1,  0xx1x) && BC(op2, 1011)) decode_a_5_2_9(insn, intr);
    else if (op == 0 && BC(op1,  0xx1x) && BC(op2, 11x1)) decode_a_5_2_9(insn, intr);
    else if (op == 1 && BC(op1, !10xx0))                  decode_a_5_2_3(insn, intr);
    else if (op == 1 && BC(op1,  10000))                  decode_a_8_8_102_a2(insn, intr);
    else if (op == 1 && BC(op1,  10100))                  decode_a_8_8_106_a1(insn, intr);
    else if (op == 1 && BC(op1,  10x10))                  decode_a_5_2_11(insn, intr);
    else unknown(insn, intr, "Data-processing and miscellaneous instructions");
}

// Manual A5.3 - Load/store word and unsigned byte
//   - cond 01 a op1(5) Rn xxxx xxxx xxx B(1) xxxx
static void decode_a_5_3(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 26) != 0b01) {
        impossible(insn, intr, "Load/store word and unsigned byte");
        return;
    }
    uint32_t a =   bit (insn, 25);
    uint32_t op1 = bits(insn, 24, 20);
    uint32_t rn =  bits(insn, 19, 16);
    uint32_t b =   bit (insn, 4);
    if      (a == 0 && BC(op1, xx0x0) && BC(op1, !0x010))                           decode_a_8_8_204_a1(insn, intr);
    else if (a == 1 && BC(op1, xx0x0) && BC(op1, !0x010) && b == 0)                 decode_a_8_8_205_a1(insn, intr);
    else if (a == 0 && BC(op1, 0x010))                                              decode_a_8_8_220_a1(insn, intr);
    else if (a == 1 && BC(op1, 0x010)                    && b == 0)                 decode_a_8_8_220_a2(insn, intr);
    else if (a == 0 && BC(op1, xx0x1) && BC(op1, !0x011)           && rn != 0b1111) decode_a_8_8_63_a1(insn, intr);
    else if (a == 0 && BC(op1, xx0x1) && BC(op1, !0x011)           && rn == 0b1111) decode_a_8_8_64_a1(insn, intr);
    else if (a == 1 && BC(op1, xx0x1) && BC(op1, !0x011) && b == 0)                 decode_a_8_8_66_a1(insn, intr);
    else if (a == 0 && BC(op1, 0x011))                                              decode_a_8_8_92_a1(insn, intr);
    else if (a == 1 && BC(op1, 0x011)                    && b == 0)                 decode_a_8_8_92_a2(insn, intr);
    else if (a == 0 && BC(op1, xx1x0) && BC(op1, !0x110))                           decode_a_8_8_207_a1(insn, intr);
    else if (a == 1 && BC(op1, xx1x0) && BC(op1, !0x110) && b == 0)                 decode_a_8_8_208_a1(insn, intr);
    else if (a == 0 && BC(op1, 0x110))                                              decode_a_8_8_209_a1(insn, intr);
    else if (a == 1 && BC(op1, 0x110)                    && b == 0)                 decode_a_8_8_209_a2(insn, intr);
    else if (a == 0 && BC(op1, xx1x1) && BC(op1, !0x111)           && rn != 0b1111) decode_a_8_8_68_a1(insn, intr);
    else if (a == 0 && BC(op1, xx1x1) && BC(op1, !0x111)           && rn == 0b1111) decode_a_8_8_69_a1(insn, intr);
    else if (a == 1 && BC(op1, xx1x1) && BC(op1, !0x111) && b == 0)                 decode_a_8_8_70_a1(insn, intr);
    else if (a == 0 && BC(op1, 0x111))                                              decode_a_8_8_71_a1(insn, intr);
    else if (a == 1 && BC(op1, 0x111)                    && b == 0)                 decode_a_8_8_71_a2(insn, intr);
    else unknown(insn, intr, "Load/store word and unsigned byte");
}

// Manual A5.4 - Media instructions
//   - cond 011 op1(5) xxxx Rd xxxx op2(3) 1 Rn
static void decode_a_5_4(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 25) != 0b011 || bit(insn, 4) != 1) {
        impossible(insn, intr, "Media instructions");
        return;
    }
    uint32_t cond = bits(insn, 31, 28);
    uint32_t op1  = bits(insn, 24, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t op2  = bits(insn,  7,  5);
    uint32_t rn   = bits(insn,  3,  0);
    if      (BC(op1, 000xx))                                                   decode_a_5_4_1(insn, intr);
    else if (BC(op1, 001xx))                                                   decode_a_5_4_2(insn, intr);
    else if (BC(op1, 01xxx))                                                   decode_a_5_4_3(insn, intr);
    else if (BC(op1, 10xxx))                                                   decode_a_5_4_4(insn, intr);
    else if (BC(op1, 11000) && BC(op2, 000) && rd == 0b1111)                   unimplemented(insn, intr, "USAD8");
    else if (BC(op1, 11000) && BC(op2, 000) && rd != 0b1111)                   unimplemented(insn, intr, "USADA8");
    else if (BC(op1, 1101x) && BC(op2, x10))                                   unimplemented(insn, intr, "SBFX");
    else if (BC(op1, 1110x) && BC(op2, x00) && rn == 0b1111)                   unimplemented(insn, intr, "BFC");
    else if (BC(op1, 1110x) && BC(op2, x00) && rn != 0b1111)                   unimplemented(insn, intr, "BFI");
    else if (BC(op1, 1111x) && BC(op2, x10))                                   unimplemented(insn, intr, "UBFX");
    else if (BC(op1, 11111) && BC(op2, 111)                 && cond == 0b1110) decode_a_8_8_247_a1(insn, intr);
    else if (BC(op1, 11111) && BC(op2, 111)                 && cond != 0b1110) undefined(insn, intr, "Media instructions");
    else unknown(insn, intr, "Media instructions");
}

// Manual A5.5 - Branch, branch with link, and block data transfer
//   - cond 10 op(6) Rn R(1) xxx xxxx xxxx xxxx
static void decode_a_5_5(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 26) != 0b10) {
        impossible(insn, intr, "Branch, branch with link, and block data transfer");
        return;
    }
    uint32_t op = bits(insn, 25, 20);
    uint32_t rn = bits(insn, 19, 16);
    uint32_t r  = bit (insn, 15);
    if      (BC(op, 0000x0))                           decode_a_8_8_200_a1(insn, intr);
    else if (BC(op, 0000x1))                           decode_a_8_8_59_a1(insn, intr);
    else if (BC(op, 0010x0))                           decode_a_8_8_199_a1(insn, intr);
    else if (BC(op, 001001))                           decode_a_8_8_58_a1(insn, intr);
    else if (BC(op, 001011)           && rn != 0b1101) decode_a_8_8_58_a1(insn, intr);
    else if (BC(op, 001011)           && rn == 0b1101) decode_a_8_8_132_a1(insn, intr);
    else if (BC(op, 010000))                           decode_a_8_8_201_a1(insn, intr);
    else if (BC(op, 010010)           && rn != 0b1101) decode_a_8_8_201_a1(insn, intr);
    else if (BC(op, 010010)           && rn == 0b1101) decode_a_8_8_133_a1(insn, intr);
    else if (BC(op, 0100x1))                           decode_a_8_8_60_a1(insn, intr);
    else if (BC(op, 0110x0))                           decode_a_8_8_202_a1(insn, intr);
    else if (BC(op, 0110x1))                           decode_a_8_8_61_a1(insn, intr);
    else if (BC(op, 0xx1x0))                           unimplemented(insn, intr, "STM (User registers)");
    else if (BC(op, 0xx1x1) && r == 0)                 unimplemented(insn, intr, "LDM (User registers)");
    else if (BC(op, 0xx1x1) && r == 1)                 unimplemented(insn, intr, "LDM (exception return)");
    else if (BC(op, 10xxxx))                           decode_a_8_8_18_a1(insn, intr);
    else if (BC(op, 11xxxx))                           decode_a_8_8_25_a1(insn, intr);
    else unknown(insn, intr, "Branch, branch with link, and block data transfer");
}

// Manual A5.6 - Coprocessor instructions, and Supervisor Call
//   - cond 11 op1(6) Rn xxxx coproc(4) xxx op(1) xxxx
static void decode_a_5_6(uint32_t insn, struct intr *intr) {
    if (bits(insn, 27, 26) != 0b11) {
        impossible(insn, intr, "Coprocessor instructions, and Supervisor Call");
        return;
    }
    uint32_t op1    = bits(insn, 25, 20);
    uint32_t rn     = bits(insn, 19, 16);
    uint32_t coproc = bits(insn, 11,  8);
    uint32_t op     = bit (insn,  4);
    if      (                     BC(op1, 00000x))                                                undefined(insn, intr, "Coprocessor instructions, and Supervisor Call");
    else if (                     BC(op1, 11xxxx))                                                decode_a_8_8_288_a1(insn, intr);
    else if (BC(coproc, !101x) && BC(op1, 0xxxx0) && BC(op1, !000x00))                            unimplemented(insn, intr, "STC, STC2");
    else if (BC(coproc, !101x) && BC(op1, 0xxxx1) && BC(op1, !000x01)            && rn != 0b1111) unimplemented(insn, intr, "LDC, LDC2 (immediate)");
    else if (BC(coproc, !101x) && BC(op1, 0xxxx1) && BC(op1, !000x01)            && rn == 0b1111) unimplemented(insn, intr, "LDC, LDC2 (literal)");
    else if (BC(coproc, !101x) && BC(op1, 000100))                                                unimplemented(insn, intr, "MCRR, MCRR2");
    else if (BC(coproc, !101x) && BC(op1, 000101))                                                unimplemented(insn, intr, "MRRC, MRRC2");
    else if (BC(coproc, !101x) && BC(op1, 10xxxx)                     && op == 0)                 unimplemented(insn, intr, "CDP, CDP2");
    else if (BC(coproc, !101x) && BC(op1, 10xxx0)                     && op == 1)                 unimplemented(insn, intr, "MCR, MCR2");
    else if (BC(coproc, !101x) && BC(op1, 10xxx1)                     && op == 1)                 unimplemented(insn, intr, "MRC, MRC2");
    else if (BC(coproc,  101x) && BC(op1, 0xxxxx) && BC(op1, !000x0x))                            unimplemented(insn, intr, "Extension register load/store instructions");
    else if (BC(coproc,  101x) && BC(op1, 00010x))                                                unimplemented(insn, intr, "64-bit transfers between ARM core and extension registers");
    else if (BC(coproc,  101x) && BC(op1, 10xxxx)                     && op == 0)                 unimplemented(insn, intr, "Floating-point data-processing instructions");
    else if (BC(coproc,  101x) && BC(op1, 10xxxx)                     && op == 1)                 unimplemented(insn, intr, "8, 16, and 32-bit transfer between ARM core and extension registers");
    else unknown(insn, intr, "Coprocessor instructions, and Supervisor Call");
}

// Manual A5.7 - Unconditional instructions
//   - 1111 op1(8) Rn xxxx xxxx xxx op(1) xxxx
static void decode_a_5_7(uint32_t insn, struct intr *intr) {
    if (bits(insn, 31, 28) != 0b1111) {
        impossible(insn, intr, "Unconditional instructions");
        return;
    }
    uint32_t op1 = bits(insn, 27, 20);
    uint32_t rn  = bits(insn, 19, 16);
    uint32_t op  = bit (insn,  4);
    if      (BC(op1, 0xxxxxxx))                                                  decode_a_5_7_1(insn, intr);
    else if (BC(op1, 100xx1x0))                                                  unimplemented(insn, intr, "SRS, ARM");
    else if (BC(op1, 100xx0x1))                                                  unimplemented(insn, intr, "RFE");
    else if (BC(op1, 101xxxxx))                                                  decode_a_8_8_25_a2(insn, intr);
    else if (BC(op1, 110xxxx0) && BC(op1, !11000x00))                            unimplemented(insn, intr, "STC, STC2");
    else if (BC(op1, 110xxxx1) && BC(op1, !11000x01)            && rn != 0b1111) unimplemented(insn, intr, "LDC, LDC2 (immediate)");
    else if (BC(op1, 110xxxx1) && BC(op1, !11000x01)            && rn == 0b1111) unimplemented(insn, intr, "LDC, LDC2 (literal)");
    else if (BC(op1, 11000100))                                                  unimplemented(insn, intr, "MCRR, MCRR2");
    else if (BC(op1, 11000101))                                                  unimplemented(insn, intr, "MRRC, MRRC2");
    else if (BC(op1, 1110xxxx)                       && op == 0)                 unimplemented(insn, intr, "CDP, CDP2");
    else if (BC(op1, 1110xxx0)                       && op == 1)                 unimplemented(insn, intr, "MCR, MCR2");
    else if (BC(op1, 1110xxx1)                       && op == 1)                 unimplemented(insn, intr, "MRC, MRC2");
    else unknown(insn, intr, "Unconditional instructions");
}

// Manual A5.1 - ARM instruction set encoding
//   - cond(4) op1(3) x xxxx xxxx xxxx xxxx xxx op(1) xxxx
static void decode_a_5_1(uint32_t insn, struct intr *intr) {
    uint32_t cond = bits(insn, 31, 28);
    uint32_t op1  = bits(insn, 27, 25);
    uint32_t op   = bit (insn,  4);
    if      (cond != 0b1111 && BC(op1, 00x))            decode_a_5_2(insn, intr);
    else if (cond != 0b1111 && BC(op1, 010))            decode_a_5_3(insn, intr);
    else if (cond != 0b1111 && BC(op1, 011) && op == 0) decode_a_5_3(insn, intr);
    else if (cond != 0b1111 && BC(op1, 011) && op == 1) decode_a_5_4(insn, intr);
    else if (cond != 0b1111 && BC(op1, 10x))            decode_a_5_5(insn, intr);
    else if (cond != 0b1111 && BC(op1, 11x))            decode_a_5_6(insn, intr);
    else if (cond == 0b1111)                            decode_a_5_7(insn, intr);
    else unknown(insn, intr, "ARM instruction set encoding");
}

// Decode an ARM instruction.
static void decode_arm(struct mm *mm, gaddr_t gaddr, struct intr *intr, struct hargs *hargs __attribute__((unused))) {
    intr->insn_sz = 4;

    if (gaddr > mm->size - KUSER_SIZE - intr->insn_sz && gaddr < -KUSER_SIZE) {
        warning("Instruction address 0x%08x out of guest memory range", gaddr);
        intr->status = INTR_STATUS_ERROR;
        return;
    }
    uint32_t insn = *(uint32_t *)(mm->base + gaddr);

    uint32_t cond = bits(insn, 31, 28);
    intr->condition = (cond == 0b1111) ? COND_AL : cond;

    decode_a_5_1(insn, intr);
}

// Decode a Thumb instruction.
static void decode_thumb(struct mm *mm, gaddr_t gaddr, struct intr *intr, struct hargs *hargs __attribute__((unused))) {
    intr->insn_sz = 4;
    intr->flags |= INTR_FLAGS_THUMB;

    if (gaddr > mm->size - KUSER_SIZE - intr->insn_sz && gaddr < -KUSER_SIZE) {
        warning("Instruction address 0x%08x out of guest memory range", gaddr);
        intr->status = INTR_STATUS_ERROR;
        return;
    }
    uint32_t insn = *(uint32_t *)(mm->base + gaddr);

    unimplemented(insn, intr, "thumb");
}

// Decode an ARM or Thumb instruction.
struct intr *decode(struct mm *mm, gmeta_t gmeta, struct intr *intr, struct hargs *hargs) {
    intr->gaddr = gaddr_of(gmeta);
    intr->name = "no name";

    if (ga_thumb(gmeta)) decode_thumb(mm, gaddr_of(gmeta), intr, hargs);
    else decode_arm(mm, gaddr_of(gmeta), intr, hargs);

    if (intr->flags & INTR_FLAGS_WRITE_PC && !(intr->flags & INTR_FLAGS_LINK) && intr->condition == COND_AL) {
        intr->flags |= INTR_FLAGS_ENDS_RUN;
    }

    return intr;
}

/* S. D. G. */
