#include "encode.h"
#include "util.h"
#include "x86.h"
#include "rt.h"

static void encode_dataproc(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs) {
    switch (intr->opkind) {
    case OPKIND_IMM:
        x86_emit_mov_r_imm32(xlat, X86_REG_EDX, intr->imm);
        if (intr->flags & INTR_FLAGS_IMM_CARRY)
            x86_emit_mov_r_imm32(xlat, X86_REG_ECX, intr->imm >> 31);
        else
            x86_emit_movzx_r_m8(xlat, X86_REG_ECX, &cpu->apsr_c);
        break;
    case OPKIND_REG:
        if (intr->shft_type == SHFT_LSL && intr->shft_amt == 0) {
            x86_emit_mov_r_m32(xlat, X86_REG_EDX, &cpu->reg[intr->srcm_reg]);
            x86_emit_movzx_r_m8(xlat, X86_REG_ECX, &cpu->apsr_c);
            break;
        }
        // rt_shift(uint32_t value, uint32_t type, uint32_t amt, uint32_t *carry);
        x86_emit_movzx_r_m8(xlat, X86_REG_ECX, &cpu->apsr_c);
        x86_emit_push_r(xlat, X86_REG_ECX);
        x86_emit_push_r(xlat, X86_REG_ESP);                 // carry
        x86_emit_push_imm32(xlat, intr->shft_amt);          // amt
        x86_emit_push_imm32(xlat, intr->shft_type);         // type
        x86_emit_push_m32(xlat, &cpu->reg[intr->srcm_reg]); // value
        x86_emit_call_abs(xlat, rt_shift);
        x86_emit_add_r_imm8(xlat, X86_REG_ESP, 16);
        x86_emit_mov_r_r(xlat, X86_REG_EDX, X86_REG_EAX);
        x86_emit_pop_r(xlat, X86_REG_ECX);
        break;
    case OPKIND_REG_SHIFTED_REG:
        // rt_shift(uint32_t value, uint32_t type, uint32_t amt, uint32_t *carry);
        x86_emit_movzx_r_m8(xlat, X86_REG_EDX, &cpu->apsr_c);
        x86_emit_push_r(xlat, X86_REG_EDX);
        x86_emit_push_r(xlat, X86_REG_ESP);                 // carry
        x86_emit_push_m32(xlat, &cpu->reg[intr->shft_reg]); // amt
        x86_emit_push_imm32(xlat, intr->shft_type);         // type
        x86_emit_push_m32(xlat, &cpu->reg[intr->srcm_reg]); // value
        x86_emit_call_abs(xlat, rt_shift);
        x86_emit_add_r_imm8(xlat, X86_REG_ESP, 16);
        x86_emit_mov_r_r(xlat, X86_REG_EDX, X86_REG_EAX);
        x86_emit_pop_r(xlat, X86_REG_ECX);
        break;
    }

    // EDX holds second operand after shift
    // ECX holds the carry flag after shift

    switch (intr->opcode) {
    case DATAPROC_AND:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_and_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case DATAPROC_MOV:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='DATAPROC', name='%s'", intr->gaddr, intr->name);
        break;
    }

    // EAX holds the result of the operation

    if (intr->flags & INTR_FLAGS_SET_FLAGS) {
        x86_emit_test_r_r(xlat, X86_REG_EAX, X86_REG_EAX);
        x86_emit_setcc_m8(xlat, X86_CC_S, &cpu->apsr_n);
        x86_emit_setcc_m8(xlat, X86_CC_E, &cpu->apsr_z);
        x86_emit_mov_m8_r(xlat, &cpu->apsr_c, X86_REG_ECX);
    }

    if (hargs->flags & HARGS_DEBUG) debug("Encoded instruction: gmeta=0x%08x, family='DATAPROC', name='%s'", intr->gaddr, intr->name);
}

static void encode_multiply(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs) {
    fatal("Cannot encode insn: gmeta=0x%08x, family='MULTIPLY', name='%s'", intr->gaddr, intr->name);
    (void)xlat;
    (void)cpu;
    (void)hargs;
}

static void encode_loadstore(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs) {
    fatal("Cannot encode insn: gmeta=0x%08x, family='LOADSTORE', name='%s'", intr->gaddr, intr->name);
    (void)xlat;
    (void)cpu;
    (void)hargs;
}

static void encode_loadstoremulti(struct xlat *xlat, struct intr *intr, struct mm *mm, struct cpu *cpu, struct hargs *hargs) {
    switch (intr->opcode) {
    case LOADSTOREMULTI_STMDB:
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_add_r_imm32(xlat, X86_REG_EAX, (uint32_t)mm->base); // guest -> host
        for (int i = 15; i >= 0; i--) {
            if (intr->reg_list & (1u << i)) {
                x86_emit_sub_r_imm8(xlat, X86_REG_EAX, 4);
                x86_emit_mov_r_m32(xlat, X86_REG_ECX, &cpu->reg[i]);
                x86_emit_mov_rm32_r(xlat, X86_REG_EAX, X86_REG_ECX);
            }
        }
        x86_emit_sub_r_imm32(xlat, X86_REG_EAX, (uint32_t)mm->base); // host -> guest
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        break;
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='LOADSTOREMULTI', name='%s'", intr->gaddr, intr->name);
        break;
    }

    if (hargs->flags & HARGS_DEBUG) debug("Encoded instruction: gmeta=0x%08x, family='LOADSTOREMULTI', name='%s'", intr->gaddr, intr->name);
}

static void encode_branch(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs) {
    fatal("Cannot encode insn: gmeta=0x%08x, family='BRANCH', name='%s'", intr->gaddr, intr->name);
    (void)xlat;
    (void)cpu;
    (void)hargs;
}

static void encode_system(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs) {
    fatal("Cannot encode insn: gmeta=0x%08x, family='SYSTEM', name='%s'", intr->gaddr, intr->name);
    (void)xlat;
    (void)cpu;
    (void)hargs;
}

static void encode_runtime_error(struct xlat *xlat, struct intr *intr, struct cpu *cpu __attribute__((unused)), struct hargs *hargs) {
    // rt_trap(uint32_t gaddr, uint32_t status, const char *name);
    x86_emit_sub_r_imm32(xlat, X86_REG_ESP, 4);
    x86_emit_push_imm32(xlat, (uint32_t)intr->name); // name
    x86_emit_push_imm32(xlat, intr->status);         // status
    x86_emit_push_imm32(xlat, intr->gaddr);          // gaddr
    x86_emit_call_abs(xlat, rt_trap);

    if (hargs->flags & HARGS_DEBUG) {
        debug_color(COLOR_YELLOW);
        debug("Encoded instruction: gmeta=0x%08x, family='RUNTIME_ERROR', name='%s'", intr->gaddr, intr->name);
        debug_color(COLOR_DEFAULT);
    }
}

static void encode_condition(struct xlat *xlat, struct intr *intr, struct cpu *cpu, uint8_t **skip_addr, struct hargs *hargs __attribute((unused))) {
    switch (intr->condition) {
    case COND_EQ:  // Z == 1 (skip if Z == 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_z, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_E, skip_addr);
        break;
    case COND_NE:  // Z == 0 (skip if Z != 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_z, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_NE, skip_addr);
        break;
    case COND_CS:  // C == 1 (skip if C == 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_c, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_E, skip_addr);
        break;
    case COND_CC:  // C == 0 (skip if C != 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_c, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_NE, skip_addr);
        break;
    case COND_MI:  // N == 1 (skip if N == 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_n, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_E, skip_addr);
        break;
    case COND_PL:  // N == 0 (skip if N != 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_n, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_NE, skip_addr);
        break;
    case COND_VS:  // V == 1 (skip if V == 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_v, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_E, skip_addr);
        break;
    case COND_VC:  // V == 0 (skip if V != 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_v, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_NE, skip_addr);
        break;
    case COND_HI:  // C == 1 && Z == 0 (skip if C <= Z)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_c);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_z);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_BE, skip_addr);
        break;
    case COND_LS:  // C == 0 || Z == 1 (skip if C > Z)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_c);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_z);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_A, skip_addr);
        break;
    case COND_GE: // N == V (skip if N != V)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_n);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_v);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_NE, skip_addr);
        break;
    case COND_LT: // N != V (skip if N == V)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_n);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_v);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_E, skip_addr);
        break;
    case COND_GT: // Z == 0 && N == V (skip if (Z | (N ^ V)) != 0)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_n);
        x86_emit_xor_r_m8(xlat, X86_REG_EAX, &cpu->apsr_v);
        x86_emit_or_r_m8(xlat, X86_REG_EAX, &cpu->apsr_z);
        x86_emit_cmp_r_imm8(xlat, X86_REG_EAX, 0);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_NE, skip_addr);
        break;
    case COND_LE: // Z == 1 || N != V (skip if Z > (N ^ V))
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_n);
        x86_emit_xor_r_m8(xlat, X86_REG_EAX, &cpu->apsr_v);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_z);
        x86_emit_jcc_rel_fwd(xlat, X86_CC_A, skip_addr);
        break;
    case COND_AL: // unconditional
        break;
    default:
        fatal("Unrecognized condition code %d", intr->condition);
        break;
    }
}

void encode(struct xlat *xlat, struct intr *intr, struct mm *mm, struct cpu *cpu, struct hargs *hargs) {

    x86_emit_mov_m32_imm32(xlat, &cpu->reg[CPU_REG_PC], intr->gaddr + 8);

    if (intr->status != INTR_STATUS_OK) {
        encode_runtime_error(xlat, intr, cpu, hargs);
        return;
    }

    uint8_t *skip_addr = NULL;
    encode_condition(xlat, intr, cpu, &skip_addr, hargs);

    switch (intr->family) {
    case INTR_FAM_DATAPROC:       encode_dataproc(xlat, intr, cpu, hargs); break;
    case INTR_FAM_MULTIPLY:       encode_multiply(xlat, intr, cpu, hargs); break;
    case INTR_FAM_LOADSTORE:      encode_loadstore(xlat, intr, cpu, hargs); break;
    case INTR_FAM_LOADSTOREMULTI: encode_loadstoremulti(xlat, intr, mm, cpu, hargs); break;
    case INTR_FAM_BRANCH:         encode_branch(xlat, intr, cpu, hargs); break;
    case INTR_FAM_SYSTEM:         encode_system(xlat, intr, cpu, hargs); break;
    default: fatal("Unrecognized instruction family %d", intr->family); break;
    }

    x86_emit_jcc_rel_fix(xlat, skip_addr);
}
