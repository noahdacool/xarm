#pragma once
#include "xlat.h"

enum x86_reg {
    X86_REG_EAX,
    X86_REG_ECX,
    X86_REG_EDX,
    X86_REG_EBX,
    X86_REG_ESP,
    X86_REG_EBP,
    X86_REG_ESI,
    X86_REG_EDI,
    X86_REG_EIP,
};

enum x86_cc {
    X86_CC_O,
    X86_CC_NO,
    X86_CC_B,
    X86_CC_AE,
    X86_CC_E,
    X86_CC_NE,
    X86_CC_BE,
    X86_CC_A,
    X86_CC_S,
    X86_CC_NS,
    X86_CC_P,
    X86_CC_NP,
    X86_CC_L,
    X86_CC_GE,
    X86_CC_LE,
    X86_CC_G,
};

void x86_init(struct mm *mm, struct cpu *cpu, struct xlat *xlat, struct hargs *hargs);
void x86_open();
void x86_next_insn(gaddr_t gaddr, const char *name);
void x86_close(void);

void x86_emit_and_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8);
void x86_emit_and_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32);
void x86_emit_and_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_add_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_adc_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_adc_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8);
void x86_emit_add_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8);
void x86_emit_add_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32);
void x86_emit_add_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs);
void x86_emit_sub_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs);
void x86_emit_sub_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_sbb_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs);
void x86_emit_sbb_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_sub_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8);
void x86_emit_sub_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32);
void x86_emit_or_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_or_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8);
void x86_emit_or_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32);
void x86_emit_xor_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_xor_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8);
void x86_emit_not_r(struct xlat *xlat, enum x86_reg r);
void x86_emit_mov_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs);
void x86_emit_mov_r_rm32(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32);
void x86_emit_mov_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8);
void x86_emit_mov_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_mov_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8);
void x86_emit_mov_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32);
void x86_emit_mov_m8_r(struct xlat *xlat, uint8_t *m8, enum x86_reg r);
void x86_emit_mov_m16_r(struct xlat *xlat, uint16_t *m16, enum x86_reg r);
void x86_emit_mov_m32_r(struct xlat *xlat, uint32_t *m32, enum x86_reg r);
void x86_emit_mov_m32_imm32(struct xlat *xlat, uint32_t *m32, uint32_t imm32);
void x86_emit_mov_rm32_r(struct xlat *xlat, enum x86_reg rm32, enum x86_reg r);
void x86_emit_mov_rm8_r(struct xlat *xlat, enum x86_reg rm32, enum x86_reg r);
void x86_emit_movzx_r_rm8(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32);
void x86_emit_movzx_r_rm16(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32);
void x86_emit_mov_rm16_r(struct xlat *xlat, enum x86_reg rm32, enum x86_reg r);
void x86_emit_movsx_r_rm8(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32);
void x86_emit_movsx_r_rm16(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32);
void x86_emit_movzx_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8);
void x86_emit_cmp_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8);
void x86_emit_cmp_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8);
void x86_emit_cmp_m32_imm32(struct xlat *xlat, uint32_t *m32, uint32_t imm32);
void x86_emit_cmp_m8_imm8(struct xlat *xlat, uint8_t *m8, uint8_t imm8);
void x86_emit_bsr_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_imul_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32);
void x86_emit_mul_m32(struct xlat *xlat, uint32_t *m32);
void x86_emit_imul_m32(struct xlat *xlat, uint32_t *m32);
void x86_emit_test_r_r(struct xlat *xlat, enum x86_reg rn, enum x86_reg rm);
void x86_emit_jmp_rm32(struct xlat *xlat, enum x86_reg rm32);
void x86_emit_jcc_rel32_fwd(struct xlat *xlat, enum x86_cc cc, haddr_t **fixup_site);
void x86_emit_setcc_m8(struct xlat *xlat, enum x86_cc cc, uint8_t *m8);
void x86_emit_push_r(struct xlat *xlat, enum x86_reg r);
void x86_emit_push_m32(struct xlat *xlat, uint32_t *m32);
void x86_emit_push_imm32(struct xlat *xlat, uint32_t imm32);
void x86_emit_pop_r(struct xlat *xlat, enum x86_reg r);
void x86_emit_call_r(struct xlat *xlat, enum x86_reg r);

/* S. D. G. */
