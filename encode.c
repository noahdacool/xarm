#include "encode.h"
#include "util.h"
#include "x86.h"
#include "rt.h"

// Computes the second operand (immediate, shifted register, or register-shifted register).
// Used by data-processing instructions, and by load/store instructions for the offset.
// EDX := second operand after shift
// ECX := carry flag after shift
static void encode_operand2(struct xlat *xlat, struct intr *intr, struct cpu *cpu) {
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
        x86_emit_mov_r_imm32(xlat, X86_REG_EAX, (uint32_t)rt_shift);
        x86_emit_call_r(xlat, X86_REG_EAX);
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
        x86_emit_mov_r_imm32(xlat, X86_REG_EAX, (uint32_t)rt_shift);
        x86_emit_call_r(xlat, X86_REG_EAX);
        x86_emit_add_r_imm8(xlat, X86_REG_ESP, 16);
        x86_emit_mov_r_r(xlat, X86_REG_EDX, X86_REG_EAX);
        x86_emit_pop_r(xlat, X86_REG_ECX);
        break;
    }
}

// Encodes a jump to the specified address (bypasses the encoding tree)
void encode_jump_haddr(struct xlat *xlat, byte *target) {
    x86_emit_mov_r_imm32(xlat, X86_REG_EAX, (uint32_t)target);
    x86_emit_jmp_rm32(xlat, X86_REG_EAX);
}

// Jumps to the guest address in the register through the address map. Does not return.
static void encode_jump_rm32(struct xlat *xlat, enum x86_reg reg) {
    // byte *rt_get_amap(gaddr_t gaddr);
    x86_emit_sub_r_imm32(xlat, X86_REG_ESP, 12);
    x86_emit_push_r(xlat, reg); // gaddr
    x86_emit_mov_r_imm32(xlat, X86_REG_EAX, (uint32_t)rt_get_amap);
    x86_emit_call_r(xlat, X86_REG_EAX);
    x86_emit_add_r_imm8(xlat, X86_REG_ESP, 16);
    x86_emit_jmp_rm32(xlat, X86_REG_EAX);
}

static void encode_dataproc(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs __attribute__((unused))) {
    encode_operand2(xlat, intr, cpu);

    // EDX holds second operand after shift
    // ECX holds the carry flag after shift

    // Logical ops (AND, EOR, ORR, BIC, MOV, MVN, TST, TEQ) take C from the shifter (ECX)
    // and leave V unchanged. Arithmetic ops (ADD, ADC, SUB, SBC, RSB, RSC, CMP, CMN) take
    // C and V from the adder, so the x86 flags are captured right after the operation.
    // x86 CF after SUB/SBB is a borrow, which is the inverse of ARM's C.
    int arith = 0;
    enum x86_cc carry_cc = X86_CC_B;

    switch (intr->opcode) {
    case DATAPROC_AND:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_and_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case DATAPROC_TST:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_and_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        break;
    case DATAPROC_EOR:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_xor_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case DATAPROC_TEQ:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_xor_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        break;
    case DATAPROC_ORR:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_or_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case DATAPROC_BIC:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_not_r(xlat, X86_REG_EAX);
        x86_emit_and_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case DATAPROC_MOV:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case DATAPROC_MOVT:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_mov_m16_r(xlat, (uint16_t *)&cpu->reg[intr->dest_reg] + 1, X86_REG_EAX);
        break;
    case DATAPROC_MVN:
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_not_r(xlat, X86_REG_EAX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case DATAPROC_ADD:
        // Rn + op2
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_add_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        arith = 1;
        carry_cc = X86_CC_B;
        break;
    case DATAPROC_CMN:
        // Rn + op2
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_add_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        arith = 1;
        carry_cc = X86_CC_B;
        break;
    case DATAPROC_ADC:
        // Rn + op2 + C
        x86_emit_movzx_r_m8(xlat, X86_REG_ECX, &cpu->apsr_c);
        x86_emit_add_r_imm32(xlat, X86_REG_ECX, 0xFFFFFFFFu); // x86 carry flag = !ARM carry flag
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_adc_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        arith = 1;
        carry_cc = X86_CC_B;
        break;
    case DATAPROC_SUB:
        // Rn - op2
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_sub_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        arith = 1;
        carry_cc = X86_CC_AE;
        break;
    case DATAPROC_CMP:
        // Rn - op2
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_sub_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        arith = 1;
        carry_cc = X86_CC_AE;
        break;
    case DATAPROC_SBC:
        // Rn - op2 - NOT(C)
        x86_emit_movzx_r_m8(xlat, X86_REG_ECX, &cpu->apsr_c);
        x86_emit_sub_r_imm8(xlat, X86_REG_ECX, 1); // x86 carry flag := !ARM carry flag
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_sbb_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        arith = 1;
        carry_cc = X86_CC_AE;
        break;
    case DATAPROC_RSB:
        // op2 - Rn
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_sub_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        arith = 1;
        carry_cc = X86_CC_AE;
        break;
    case DATAPROC_RSC:
        // op2 - Rn - NOT(C)
        x86_emit_movzx_r_m8(xlat, X86_REG_ECX, &cpu->apsr_c);
        x86_emit_sub_r_imm8(xlat, X86_REG_ECX, 1); // x86 carry flag := !ARM carry flag
        x86_emit_mov_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
        x86_emit_sbb_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        arith = 1;
        carry_cc = X86_CC_AE;
        break;
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='DATAPROC', name='%s'", intr->gaddr, intr->name);
        break;
    }

    // EAX holds the result of the operation
    // ECX holds the carry flag for non-arithmetic ops
    // For arithmetic ops, the x86 flags still hold the outcome of the operation

    if (intr->flags & INTR_FLAGS_SET_FLAGS) {
        if (arith) {
            x86_emit_setcc_m8(xlat, carry_cc, &cpu->apsr_c);
            x86_emit_setcc_m8(xlat, X86_CC_O, &cpu->apsr_v);
        }
        else {
            x86_emit_mov_m8_r(xlat, &cpu->apsr_c, X86_REG_ECX);
        }

        x86_emit_test_r_r(xlat, X86_REG_EAX, X86_REG_EAX);
        x86_emit_setcc_m8(xlat, X86_CC_S, &cpu->apsr_n);
        x86_emit_setcc_m8(xlat, X86_CC_E, &cpu->apsr_z);
    }

    if (intr->flags & INTR_FLAGS_WRITE_PC)
        encode_jump_rm32(xlat, X86_REG_EAX);
}

// Set N and Z from the 64-bit result in EDX:EAX (also stored in RdHi). C and V are unchanged.
// Clobbers EAX.
static void encode_flags64(struct xlat *xlat, struct intr *intr, struct cpu *cpu) {
    x86_emit_test_r_r(xlat, X86_REG_EDX, X86_REG_EDX);
    x86_emit_setcc_m8(xlat, X86_CC_S, &cpu->apsr_n);                  // N = bit 63
    x86_emit_or_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->dsth_reg]); // RdLo | RdHi
    x86_emit_setcc_m8(xlat, X86_CC_E, &cpu->apsr_z);                  // Z = all 64 bits zero
}

static void encode_multiply(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs __attribute__((unused))) {
    switch (intr->opcode) {
    case MULTIPLY_MUL:
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_imul_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcm_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case MULTIPLY_MLA:
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_imul_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcm_reg]);
        x86_emit_add_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->accm_reg]);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case MULTIPLY_MLS:
        // Ra - Rn * Rm (no S variant)
        x86_emit_mov_r_m32(xlat, X86_REG_ECX, &cpu->reg[intr->srcn_reg]);
        x86_emit_imul_r_m32(xlat, X86_REG_ECX, &cpu->reg[intr->srcm_reg]);
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->accm_reg]);
        x86_emit_sub_r_r(xlat, X86_REG_EAX, X86_REG_ECX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        break;
    case MULTIPLY_UMULL:
    case MULTIPLY_UMLAL:
    case MULTIPLY_UMAAL:
    case MULTIPLY_SMULL:
    case MULTIPLY_SMLAL:
        // EDX:EAX = Rn * Rm as a 64-bit product (signed for SMULL/SMLAL)
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        if (intr->opcode == MULTIPLY_SMULL || intr->opcode == MULTIPLY_SMLAL)
            x86_emit_imul_m32(xlat, &cpu->reg[intr->srcm_reg]);
        else
            x86_emit_mul_m32(xlat, &cpu->reg[intr->srcm_reg]);

        if (intr->opcode == MULTIPLY_UMLAL || intr->opcode == MULTIPLY_SMLAL) {
            // EDX:EAX += RdHi:RdLo (the carry chain is the same for signed and unsigned)
            x86_emit_add_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->dest_reg]);
            x86_emit_adc_r_m32(xlat, X86_REG_EDX, &cpu->reg[intr->dsth_reg]);
        } else if (intr->opcode == MULTIPLY_UMAAL) {
            // EDX:EAX += zero-extended RdLo, then += zero-extended RdHi (cannot overflow 64 bits)
            x86_emit_add_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->dest_reg]);
            x86_emit_adc_r_imm8(xlat, X86_REG_EDX, 0);
            x86_emit_add_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->dsth_reg]);
            x86_emit_adc_r_imm8(xlat, X86_REG_EDX, 0);
        }

        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dsth_reg], X86_REG_EDX);
        if (intr->flags & INTR_FLAGS_SET_FLAGS) encode_flags64(xlat, intr, cpu);
        return; // flags handled above: the 32-bit flag update below does not apply
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='MULTIPLY', name='%s'", intr->gaddr, intr->name);
        break;
    }

    if (intr->flags & INTR_FLAGS_SET_FLAGS) {
        x86_emit_test_r_r(xlat, X86_REG_EAX, X86_REG_EAX);
        x86_emit_setcc_m8(xlat, X86_CC_S, &cpu->apsr_n);
        x86_emit_setcc_m8(xlat, X86_CC_E, &cpu->apsr_z);
    }
}

static void encode_loadstore(struct xlat *xlat, struct intr *intr, struct mm *mm, struct cpu *cpu, struct hargs *hargs __attribute__((unused))) {
    encode_operand2(xlat, intr, cpu);

    // EDX holds the offset

    x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
    if (intr->flags & INTR_FLAGS_LDST_ADD)
        x86_emit_add_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
    else
        x86_emit_sub_r_r(xlat, X86_REG_EAX, X86_REG_EDX);
    if (intr->flags & INTR_FLAGS_LDST_INDEX)
        x86_emit_mov_r_r(xlat, X86_REG_ECX, X86_REG_EAX);
    else
        x86_emit_mov_r_m32(xlat, X86_REG_ECX, &cpu->reg[intr->srcn_reg]);
    x86_emit_add_r_imm32(xlat, X86_REG_ECX, (uint32_t)mm->base); // guest -> host

    // EAX holds the offset address (guest), used for writeback
    // ECX holds the transfer address (host)

    switch (intr->opcode) {
    case LOADSTORE_LDR:
        x86_emit_mov_r_rm32(xlat, X86_REG_EDX, X86_REG_ECX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EDX);
        if (intr->flags & INTR_FLAGS_WRITE_PC)
            encode_jump_rm32(xlat, X86_REG_EDX);
        break;
    case LOADSTORE_LDRB:
        x86_emit_movzx_r_rm8(xlat, X86_REG_EDX, X86_REG_ECX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EDX);
        break;
    case LOADSTORE_LDRD: // Rt2 is Rt + 1
        x86_emit_mov_r_rm32(xlat, X86_REG_EDX, X86_REG_ECX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EDX);
        x86_emit_add_r_imm8(xlat, X86_REG_ECX, 4);
        x86_emit_mov_r_rm32(xlat, X86_REG_EDX, X86_REG_ECX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg + 1], X86_REG_EDX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        break;
    case LOADSTORE_LDRH:
        x86_emit_movzx_r_rm16(xlat, X86_REG_EDX, X86_REG_ECX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EDX);
        break;
    case LOADSTORE_LDRSB:
        x86_emit_movsx_r_rm8(xlat, X86_REG_EDX, X86_REG_ECX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EDX);
        break;
    case LOADSTORE_LDRSH:
        x86_emit_movsx_r_rm16(xlat, X86_REG_EDX, X86_REG_ECX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EDX);
        break;
    case LOADSTORE_STR:
        x86_emit_mov_r_m32(xlat, X86_REG_EDX, &cpu->reg[intr->dest_reg]);
        x86_emit_mov_rm32_r(xlat, X86_REG_ECX, X86_REG_EDX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        break;
    case LOADSTORE_STRB:
        x86_emit_mov_r_m32(xlat, X86_REG_EDX, &cpu->reg[intr->dest_reg]);
        x86_emit_mov_rm8_r(xlat, X86_REG_ECX, X86_REG_EDX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        break;
    case LOADSTORE_STRD: // Rt2 is Rt + 1
        x86_emit_mov_r_m32(xlat, X86_REG_EDX, &cpu->reg[intr->dest_reg]);
        x86_emit_mov_rm32_r(xlat, X86_REG_ECX, X86_REG_EDX);
        x86_emit_add_r_imm8(xlat, X86_REG_ECX, 4);
        x86_emit_mov_r_m32(xlat, X86_REG_EDX, &cpu->reg[intr->dest_reg + 1]);
        x86_emit_mov_rm32_r(xlat, X86_REG_ECX, X86_REG_EDX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        break;
    case LOADSTORE_STRH:
        x86_emit_mov_r_m32(xlat, X86_REG_EDX, &cpu->reg[intr->dest_reg]);
        x86_emit_mov_rm16_r(xlat, X86_REG_ECX, X86_REG_EDX);
        if (intr->flags & INTR_FLAGS_WRITEBACK)
            x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
        break;
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='LOADSTORE', name='%s'", intr->gaddr, intr->name);
        break;
    }
}

static void encode_loadstoremulti(struct xlat *xlat, struct intr *intr, struct mm *mm, struct cpu *cpu, struct hargs *hargs  __attribute__((unused))) {
    // Offsets from R[n] of the lowest address transferred and of the written-back value
    uint32_t size = 4 * __builtin_popcount(intr->reg_list);
    uint32_t start, wback;
    int load;
    switch (intr->opcode) {
    case LOADSTOREMULTI_STMIA: load = 0; start = 0;           wback = size;      break;
    case LOADSTOREMULTI_STMIB: load = 0; start = 4;           wback = size;      break;
    case LOADSTOREMULTI_STMDA: load = 0; start = 4 - size;    wback = 0u - size; break;
    case LOADSTOREMULTI_STMDB: load = 0; start = 0u - size;   wback = 0u - size; break;
    case LOADSTOREMULTI_LDMIA: load = 1; start = 0;           wback = size;      break;
    case LOADSTOREMULTI_LDMIB: load = 1; start = 4;           wback = size;      break;
    case LOADSTOREMULTI_LDMDA: load = 1; start = 4 - size;    wback = 0u - size; break;
    case LOADSTOREMULTI_LDMDB: load = 1; start = 0u - size;   wback = 0u - size; break;
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='LOADSTOREMULTI', name='%s'", intr->gaddr, intr->name);
        return;
    }

    // Every mode transfers the lowest register to the lowest address, in ascending order
    x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
    x86_emit_add_r_imm32(xlat, X86_REG_EAX, (uint32_t)mm->base + start); // guest -> host
    for (int i = 0; i <= 15; i++) {
        if (!(intr->reg_list & (1u << i))) continue;
        if (load) {
            x86_emit_mov_r_rm32(xlat, X86_REG_ECX, X86_REG_EAX);
            x86_emit_mov_m32_r(xlat, &cpu->reg[i], X86_REG_ECX);
        } else {
            x86_emit_mov_r_m32(xlat, X86_REG_ECX, &cpu->reg[i]);
            x86_emit_mov_rm32_r(xlat, X86_REG_EAX, X86_REG_ECX);
        }
        if (intr->reg_list >> (i + 1)) x86_emit_add_r_imm8(xlat, X86_REG_EAX, 4);
    }

    if (intr->flags & INTR_FLAGS_WRITEBACK) {
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[intr->srcn_reg]);
        x86_emit_add_r_imm32(xlat, X86_REG_EAX, wback);
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->srcn_reg], X86_REG_EAX);
    }

    if (intr->flags & INTR_FLAGS_WRITE_PC)
        encode_jump_rm32(xlat, X86_REG_ECX); // PC is loaded last, through ECX
}

static void encode_branch(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs) {
    gaddr_t target_gaddr;
    switch (intr->opkind) {
    case OPKIND_IMM:
        target_gaddr = intr->gaddr + 8 + intr->imm;
        if (!ga_thumb((gmeta_t)intr->imm)) target_gaddr &= ~2u;
        x86_emit_mov_r_imm32(xlat, X86_REG_EDX, target_gaddr);
        if (!(hargs->flags & HARGS_LAZY)) xlat_add_todo(xlat, target_gaddr);
        if (hargs->flags & HARGS_DEBUG) debug("Immediate jump to gaddr 0x%08x", target_gaddr);
        break;
    case OPKIND_REG:
        x86_emit_mov_r_m32(xlat, X86_REG_EDX, &cpu->reg[intr->srcm_reg]);
        break;
    default:
        fatal("Cannot encode opkind: gmeta=0x%08x, family='BRANCH', name='%s'", intr->gaddr, intr->name);
        break;
    }

    // EDX holds the target guest address

    switch (intr->opcode) {
    case BRANCH_B:
        encode_jump_rm32(xlat, X86_REG_EDX);
        break;
    case BRANCH_BL:
        x86_emit_mov_r_m32(xlat, X86_REG_EAX, &cpu->reg[CPU_REG_PC]);
        if (intr->flags & INTR_FLAGS_THUMB)
            x86_emit_or_r_imm32(xlat, X86_REG_EAX, 1u);
        else
            x86_emit_sub_r_imm32(xlat, X86_REG_EAX, 4u);
        x86_emit_mov_m32_r(xlat, &cpu->reg[CPU_REG_LR], X86_REG_EAX);
        encode_jump_rm32(xlat, X86_REG_EDX);
        break;
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='BRANCH', name='%s'", intr->gaddr, intr->name);
        break;
    }
}

static void encode_system(struct xlat *xlat, struct intr *intr, struct cpu *cpu __attribute__((unused)), struct hargs *hargs __attribute__((unused))) {
    switch (intr->opcode) {
    case SYSTEM_SVC:
        if (intr->imm != 0) {
            warning("Skipping SVC instruction '%d'", intr->imm);
            return;
        }
        // int32_t rt_syscall();
        x86_emit_mov_r_imm32(xlat, X86_REG_EAX, (uint32_t)rt_syscall);
        x86_emit_call_r(xlat, X86_REG_EAX);
        x86_emit_mov_m32_r(xlat, &cpu->reg[0], X86_REG_EAX);
        return;
    case SYSTEM_UDF:
        // rt_undefined(uint32_t imm32);
        x86_emit_sub_r_imm32(xlat, X86_REG_ESP, 12);
        x86_emit_push_imm32(xlat, intr->imm);
        x86_emit_mov_r_imm32(xlat, X86_REG_EAX, (uint32_t)rt_undefined);
        x86_emit_call_r(xlat, X86_REG_EAX);
        x86_emit_add_r_imm8(xlat, X86_REG_ESP, 16);
        return;
    case SYSTEM_DMB:
        // rt_dmb(uint32_t option);
        x86_emit_sub_r_imm32(xlat, X86_REG_ESP, 12);
        x86_emit_push_imm32(xlat, intr->imm);
        x86_emit_mov_r_imm32(xlat, X86_REG_EAX, (uint32_t)rt_dmb);
        x86_emit_call_r(xlat, X86_REG_EAX);
        x86_emit_add_r_imm8(xlat, X86_REG_ESP, 16);
        return;
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='SYSTEM', name='%s'", intr->gaddr, intr->name);
        break;
    }
}

static void encode_miscellaneous(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs __attribute__((unused))) {
    haddr_t *fixup_site = NULL;
    byte *fixup_base;
    switch (intr->opcode) {
    case MISCELLANEOUS_CLZ:
        x86_emit_mov_r_imm32(xlat, X86_REG_EAX, 32); // result when Rm == 0, where BSR is undefined
        x86_emit_cmp_m32_imm32(xlat, &cpu->reg[intr->srcm_reg], 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_E, &fixup_site);
        fixup_base = xlat->xbuf + xlat->xbuf_used;
        x86_emit_bsr_r_m32(xlat, X86_REG_ECX, &cpu->reg[intr->srcm_reg]);
        x86_emit_mov_r_imm32(xlat, X86_REG_EAX, 31);
        x86_emit_sub_r_r(xlat, X86_REG_EAX, X86_REG_ECX);
        *fixup_site = xlat->xbuf + xlat->xbuf_used - fixup_base;
        x86_emit_mov_m32_r(xlat, &cpu->reg[intr->dest_reg], X86_REG_EAX);
        return;
    default:
        fatal("Cannot encode insn: gmeta=0x%08x, family='MISCELLANEOUS', name='%s'", intr->gaddr, intr->name);
        break;
    }
}

static void encode_runtime_error(struct xlat *xlat, struct intr *intr, struct cpu *cpu __attribute__((unused)), struct hargs *hargs  __attribute__((unused))) {
    // rt_trap(gaddr_t gaddr, enum intr_status status, const char *name);
    x86_emit_sub_r_imm32(xlat, X86_REG_ESP, 4);
    x86_emit_push_imm32(xlat, (uint32_t)intr->name); // name
    x86_emit_push_imm32(xlat, intr->status);         // status
    x86_emit_push_imm32(xlat, intr->gaddr);          // gaddr
    x86_emit_mov_r_imm32(xlat, X86_REG_EAX, (uint32_t)rt_trap);
    x86_emit_call_r(xlat, X86_REG_EAX);
}

static void encode_condition(struct xlat *xlat, struct intr *intr, struct cpu *cpu, haddr_t **skip_fixup_site, struct hargs *hargs __attribute((unused))) {
    switch (intr->condition) {
    case COND_EQ:  // Z == 1 (skip if Z == 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_z, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_E, skip_fixup_site);
        break;
    case COND_NE:  // Z == 0 (skip if Z != 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_z, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_NE, skip_fixup_site);
        break;
    case COND_CS:  // C == 1 (skip if C == 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_c, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_E, skip_fixup_site);
        break;
    case COND_CC:  // C == 0 (skip if C != 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_c, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_NE, skip_fixup_site);
        break;
    case COND_MI:  // N == 1 (skip if N == 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_n, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_E, skip_fixup_site);
        break;
    case COND_PL:  // N == 0 (skip if N != 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_n, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_NE, skip_fixup_site);
        break;
    case COND_VS:  // V == 1 (skip if V == 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_v, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_E, skip_fixup_site);
        break;
    case COND_VC:  // V == 0 (skip if V != 0)
        x86_emit_cmp_m8_imm8(xlat, &cpu->apsr_v, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_NE, skip_fixup_site);
        break;
    case COND_HI:  // C == 1 && Z == 0 (skip if C <= Z)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_c);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_z);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_BE, skip_fixup_site);
        break;
    case COND_LS:  // C == 0 || Z == 1 (skip if C > Z)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_c);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_z);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_A, skip_fixup_site);
        break;
    case COND_GE: // N == V (skip if N != V)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_n);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_v);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_NE, skip_fixup_site);
        break;
    case COND_LT: // N != V (skip if N == V)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_n);
        x86_emit_cmp_r_m8(xlat, X86_REG_EAX, &cpu->apsr_v);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_E, skip_fixup_site);
        break;
    case COND_GT: // Z == 0 && N == V (skip if (Z | (N ^ V)) != 0)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_n);
        x86_emit_xor_r_m8(xlat, X86_REG_EAX, &cpu->apsr_v);
        x86_emit_or_r_m8(xlat, X86_REG_EAX, &cpu->apsr_z);
        x86_emit_cmp_r_imm8(xlat, X86_REG_EAX, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_NE, skip_fixup_site);
        break;
    case COND_LE: // Z == 1 || N != V (skip if (Z | (N ^ V)) == 0)
        x86_emit_mov_r_m8(xlat, X86_REG_EAX, &cpu->apsr_n);
        x86_emit_xor_r_m8(xlat, X86_REG_EAX, &cpu->apsr_v);
        x86_emit_or_r_m8(xlat, X86_REG_EAX, &cpu->apsr_z);
        x86_emit_cmp_r_imm8(xlat, X86_REG_EAX, 0);
        x86_emit_jcc_rel32_fwd(xlat, X86_CC_E, skip_fixup_site);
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

    //if (intr->family == INTR_FAM_DATAPROC &&
    //    intr->opcode == DATAPROC_ADD &&
    //    intr->opkind == OPKIND_REG) {
    //    debug_color(COLOR_RED);
    //    debug("ENCODING RUNTIME ERROR instead of '%s'", intr->name);
    //    debug_color(COLOR_DEFAULT);
    //    encode_runtime_error(xlat, intr, cpu, hargs);
    //    return;
    //}

    haddr_t *skip_fixup_site = NULL;
    encode_condition(xlat, intr, cpu, &skip_fixup_site, hargs);
    byte *skip_fixup_base = xlat->xbuf + xlat->xbuf_used;

    switch (intr->family) {
    case INTR_FAM_DATAPROC:       encode_dataproc(xlat, intr, cpu, hargs); break;
    case INTR_FAM_MULTIPLY:       encode_multiply(xlat, intr, cpu, hargs); break;
    case INTR_FAM_LOADSTORE:      encode_loadstore(xlat, intr, mm, cpu, hargs); break;
    case INTR_FAM_LOADSTOREMULTI: encode_loadstoremulti(xlat, intr, mm, cpu, hargs); break;
    case INTR_FAM_BRANCH:         encode_branch(xlat, intr, cpu, hargs); break;
    case INTR_FAM_SYSTEM:         encode_system(xlat, intr, cpu, hargs); break;
    case INTR_FAM_MISCELLANEOUS:  encode_miscellaneous(xlat, intr, cpu, hargs); break;
    default: fatal("Unrecognized instruction family %d", intr->family); break;
    }

    if (skip_fixup_site) *skip_fixup_site = xlat->xbuf + xlat->xbuf_used - skip_fixup_base;
}

/* S. D. G. */
