#include "x86.h"
#include "util.h"

/*
 * i386 instruction emitters.
 *
 * Every x86_emit_* function appends exactly one i386 instruction to
 * xlat->xbuf + xlat->xbuf_used and advances xlat->xbuf_used past it.
 * (x86_emit_jcc_rel_fix is the exception: it patches an earlier jump and
 * emits nothing.)
 *
 * Operand conventions:
 *   - Plain registers (r, rd, rs, rn, rm) are 32-bit, except in the *_m8 and
 *     *_r_imm8 forms of mov/cmp/or/xor, where the register is the 8-bit low
 *     byte (EAX -> AL, ECX -> CL, EDX -> DL, EBX -> BL).
 *   - m8/m32 are host pointers encoded as absolute [disp32] operands.
 *   - rm32 is a register used as a pointer: [reg].
 *   - and/add/sub *_r_imm8 operate on the full 32-bit register; the imm8 is
 *     treated as unsigned (zero-extended).
 */

#define MODRM(mod, reg, rm) ((byte)(((mod) << 6) | (((reg) & 7) << 3) | ((rm) & 7)))

#define MOD_IND    0 // [reg] (or [disp32] when rm = 5)
#define MOD_DISP8  1 // [reg + disp8]
#define MOD_REG    3 // register direct
#define RM_DISP32  5 // with MOD_IND: absolute [disp32]
#define RM_SIB     4 // with MOD_IND/MOD_DISP8: SIB byte follows
#define SIB_ESP    0x24 // scale=1, no index, base=ESP

// Group-1 opcode extensions (80/81/83 /n)
#define GRP1_ADD 0
#define GRP1_OR  1
#define GRP1_AND 4
#define GRP1_SUB 5
#define GRP1_XOR 6
#define GRP1_CMP 7

#define MAX_INSN_SZ 15

static const char *reg_name(enum x86_reg r) {
    static const char *names[] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi", "eip"};
    if ((unsigned)r < sizeof(names) / sizeof(names[0])) return names[r];
    return "???";
}

static void check_r32(enum x86_reg r, const char *who) {
    if ((unsigned)r > X86_REG_EDI) fatal("%s: invalid 32-bit register %s (%d)", who, reg_name(r), r);
}

static void check_r8(enum x86_reg r, const char *who) {
    // Only EAX..EBX have a low-byte register (AL/CL/DL/BL). Encodings 4-7 mean AH/CH/DH/BH.
    if ((unsigned)r > X86_REG_EBX) fatal("%s: register %s has no low-byte form", who, reg_name(r));
}

static void check_cc(enum x86_cc cc, const char *who) {
    if ((unsigned)cc > X86_CC_G) fatal("%s: invalid condition code %d", who, cc);
}

/* ---- raw byte output ---- */

static byte *cursor(struct xlat *xlat) {
    if (xlat->xbuf_used + MAX_INSN_SZ > xlat->xbuf_sz)
        fatal("Translation buffer full (%zu of %zu bytes used)", xlat->xbuf_used, xlat->xbuf_sz);
    return xlat->xbuf + xlat->xbuf_used;
}

static void emit8(struct xlat *xlat, uint8_t v) {
    *cursor(xlat) = v;
    xlat->xbuf_used += 1;
}

static void emit32(struct xlat *xlat, uint32_t v) {
    byte *p = cursor(xlat);
    // i386 is little-endian; write byte-by-byte so this is host-agnostic and alignment-safe
    p[0] = (byte)(v);
    p[1] = (byte)(v >> 8);
    p[2] = (byte)(v >> 16);
    p[3] = (byte)(v >> 24);
    xlat->xbuf_used += 4;
}

static uint32_t addr32(const void *p) {
    return (uint32_t)(uintptr_t)p;
}

/* ---- ModRM helpers ---- */

// ModRM for an absolute memory operand: [disp32]
static void emit_modrm_abs(struct xlat *xlat, unsigned reg, const void *mem) {
    emit8(xlat, MODRM(MOD_IND, reg, RM_DISP32));
    emit32(xlat, addr32(mem));
}

// ModRM for a register-indirect memory operand: [base]
static void emit_modrm_ind(struct xlat *xlat, unsigned reg, enum x86_reg base) {
    if (base == X86_REG_ESP) {
        // rm=4 means "SIB follows"; SIB 0x24 encodes plain [esp]
        emit8(xlat, MODRM(MOD_IND, reg, RM_SIB));
        emit8(xlat, SIB_ESP);
    } else if (base == X86_REG_EBP) {
        // mod=00 rm=5 means [disp32], so [ebp] must be encoded as [ebp + 0]
        emit8(xlat, MODRM(MOD_DISP8, reg, base));
        emit8(xlat, 0);
    } else {
        emit8(xlat, MODRM(MOD_IND, reg, base));
    }
}

// ModRM for register-direct operand
static void emit_modrm_reg(struct xlat *xlat, unsigned reg, enum x86_reg rm) {
    emit8(xlat, MODRM(MOD_REG, reg, rm));
}

/* ---- shared group-1 forms ---- */

// op r32, imm (unsigned). Uses the sign-extended imm8 form only when that
// yields the same value, otherwise the imm32 form.
static void emit_grp1_r32_imm(struct xlat *xlat, unsigned ext, enum x86_reg r, uint32_t imm) {
    if (imm < 0x80 || imm >= 0xFFFFFF80u) {
        emit8(xlat, 0x83);
        emit_modrm_reg(xlat, ext, r);
        emit8(xlat, (uint8_t)imm);
    } else if (r == X86_REG_EAX) {
        emit8(xlat, (uint8_t)(0x05 | (ext << 3))); // short form: op eax, imm32
        emit32(xlat, imm);
    } else {
        emit8(xlat, 0x81);
        emit_modrm_reg(xlat, ext, r);
        emit32(xlat, imm);
    }
}

/* ---- arithmetic / logic ---- */

void x86_emit_and_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_AND, r, imm8); // and r32, imm8 (zero-extended)
}

void x86_emit_and_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    check_r32(r, __func__);
    emit8(xlat, 0x23); // and r32, r/m32
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_add_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    check_r32(r, __func__);
    emit8(xlat, 0x03); // add r32, r/m32
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_adc_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    check_r32(r, __func__);
    emit8(xlat, 0x13); // adc r32, r/m32  (r += [m32] + CF)
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_add_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_ADD, r, imm8); // add r32, imm8 (zero-extended)
}

void x86_emit_add_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32) {
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_ADD, r, imm32); // add r32, imm32
}

void x86_emit_sub_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs) {
    check_r32(rd, __func__);
    check_r32(rs, __func__);
    emit8(xlat, 0x29); // sub r/m32, r32  (rd -= rs)
    emit_modrm_reg(xlat, rs, rd);
}

void x86_emit_sub_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    check_r32(r, __func__);
    emit8(xlat, 0x2B); // sub r32, r/m32
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_sbb_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs) {
    check_r32(rd, __func__);
    check_r32(rs, __func__);
    emit8(xlat, 0x19); // sbb r/m32, r32  (rd -= rs + CF)
    emit_modrm_reg(xlat, rs, rd);
}

void x86_emit_sbb_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    check_r32(r, __func__);
    emit8(xlat, 0x1B); // sbb r32, r/m32  (r -= [m32] + CF)
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_sub_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_SUB, r, imm8); // sub r32, imm8 (zero-extended)
}

void x86_emit_sub_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32) {
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_SUB, r, imm32); // sub r32, imm32
}

void x86_emit_or_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    check_r32(r, __func__);
    emit8(xlat, 0x0B); // or r32, r/m32
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_or_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    check_r8(r, __func__);
    emit8(xlat, 0x0A); // or r8, r/m8
    emit_modrm_abs(xlat, r, m8);
}

void x86_emit_xor_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    check_r32(r, __func__);
    emit8(xlat, 0x33); // xor r32, r/m32
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_xor_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    check_r8(r, __func__);
    emit8(xlat, 0x32); // xor r8, r/m8
    emit_modrm_abs(xlat, r, m8);
}

void x86_emit_not_r(struct xlat *xlat, enum x86_reg r) {
    check_r32(r, __func__);
    emit8(xlat, 0xF7); // not r/m32 (F7 /2); does not affect flags
    emit_modrm_reg(xlat, 2, r);
}

/* ---- moves ---- */

void x86_emit_mov_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs) {
    check_r32(rd, __func__);
    check_r32(rs, __func__);
    emit8(xlat, 0x89); // mov r/m32, r32
    emit_modrm_reg(xlat, rs, rd);
}

void x86_emit_mov_r_rm32(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32) {
    check_r32(r, __func__);
    check_r32(rm32, __func__);
    emit8(xlat, 0x8B); // mov r32, [rm32]
    emit_modrm_ind(xlat, r, rm32);
}

void x86_emit_mov_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    check_r8(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA0); // mov al, moffs8
        emit32(xlat, addr32(m8));
        return;
    }
    emit8(xlat, 0x8A); // mov r8, r/m8
    emit_modrm_abs(xlat, r, m8);
}

void x86_emit_mov_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    check_r32(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA1); // mov eax, moffs32
        emit32(xlat, addr32(m32));
        return;
    }
    emit8(xlat, 0x8B); // mov r32, r/m32
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_mov_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    check_r8(r, __func__);
    emit8(xlat, (uint8_t)(0xB0 + r)); // mov r8, imm8
    emit8(xlat, imm8);
}

void x86_emit_mov_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32) {
    check_r32(r, __func__);
    emit8(xlat, (uint8_t)(0xB8 + r)); // mov r32, imm32
    emit32(xlat, imm32);
}

void x86_emit_mov_m8_r(struct xlat *xlat, uint8_t *m8, enum x86_reg r) {
    check_r8(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA2); // mov moffs8, al
        emit32(xlat, addr32(m8));
        return;
    }
    emit8(xlat, 0x88); // mov r/m8, r8
    emit_modrm_abs(xlat, r, m8);
}

void x86_emit_mov_m32_r(struct xlat *xlat, uint32_t *m32, enum x86_reg r) {
    check_r32(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA3); // mov moffs32, eax
        emit32(xlat, addr32(m32));
        return;
    }
    emit8(xlat, 0x89); // mov r/m32, r32
    emit_modrm_abs(xlat, r, m32);
}

void x86_emit_mov_m32_imm32(struct xlat *xlat, uint32_t *m32, uint32_t imm32) {
    emit8(xlat, 0xC7); // mov r/m32, imm32
    emit_modrm_abs(xlat, 0, m32);
    emit32(xlat, imm32);
}

void x86_emit_mov_rm32_r(struct xlat *xlat, enum x86_reg rm32, enum x86_reg r) {
    check_r32(rm32, __func__);
    check_r32(r, __func__);
    emit8(xlat, 0x89); // mov [rm32], r32
    emit_modrm_ind(xlat, r, rm32);
}

void x86_emit_movzx_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    check_r32(r, __func__);
    emit8(xlat, 0x0F); // movzx r32, r/m8
    emit8(xlat, 0xB6);
    emit_modrm_abs(xlat, r, m8);
}

/* ---- compare / test ---- */

void x86_emit_cmp_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    check_r8(r, __func__);
    emit8(xlat, 0x3A); // cmp r8, r/m8
    emit_modrm_abs(xlat, r, m8);
}

void x86_emit_cmp_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    check_r8(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0x3C); // cmp al, imm8
        emit8(xlat, imm8);
        return;
    }
    emit8(xlat, 0x80); // cmp r/m8, imm8
    emit_modrm_reg(xlat, GRP1_CMP, r);
    emit8(xlat, imm8);
}

void x86_emit_cmp_m8_imm8(struct xlat *xlat, uint8_t *m8, uint8_t imm8) {
    emit8(xlat, 0x80); // cmp r/m8, imm8
    emit_modrm_abs(xlat, GRP1_CMP, m8);
    emit8(xlat, imm8);
}

void x86_emit_test_r_r(struct xlat *xlat, enum x86_reg rn, enum x86_reg rm) {
    check_r32(rn, __func__);
    check_r32(rm, __func__);
    emit8(xlat, 0x85); // test r/m32, r32
    emit_modrm_reg(xlat, rm, rn);
}

/* ---- control flow ---- */

void x86_emit_jcc_rel_fwd(struct xlat *xlat, enum x86_cc cc, byte **rel_addr) {
    check_cc(cc, __func__);
    // Always the rel32 form: the skipped block can easily exceed 127 bytes
    // (e.g. STMDB with many registers).
    emit8(xlat, 0x0F); // jcc rel32
    emit8(xlat, (uint8_t)(0x80 + cc));
    *rel_addr = xlat->xbuf + xlat->xbuf_used;
    emit32(xlat, 0); // patched by x86_emit_jcc_rel_fix
}

void x86_emit_jcc_rel_fix(struct xlat *xlat, byte *rel_addr) {
    if (!rel_addr) return; // no jump was emitted (e.g. unconditional instruction)
    if (rel_addr < xlat->xbuf || rel_addr + 4 > xlat->xbuf + xlat->xbuf_used)
        fatal("%s: jump displacement %p is outside the translation buffer", __func__, (void *)rel_addr);
    // rel32 is relative to the end of the jcc instruction, i.e. just past the displacement
    uint32_t rel = (uint32_t)((xlat->xbuf + xlat->xbuf_used) - (rel_addr + 4));
    rel_addr[0] = (byte)(rel);
    rel_addr[1] = (byte)(rel >> 8);
    rel_addr[2] = (byte)(rel >> 16);
    rel_addr[3] = (byte)(rel >> 24);
}

void x86_emit_setcc_m8(struct xlat *xlat, enum x86_cc cc, uint8_t *m8) {
    check_cc(cc, __func__);
    emit8(xlat, 0x0F); // setcc r/m8
    emit8(xlat, (uint8_t)(0x90 + cc));
    emit_modrm_abs(xlat, 0, m8);
}

/* ---- stack ---- */

void x86_emit_push_r(struct xlat *xlat, enum x86_reg r) {
    check_r32(r, __func__);
    emit8(xlat, (uint8_t)(0x50 + r)); // push r32
}

void x86_emit_push_m32(struct xlat *xlat, uint32_t *m32) {
    emit8(xlat, 0xFF); // push r/m32 (FF /6)
    emit_modrm_abs(xlat, 6, m32);
}

void x86_emit_push_imm32(struct xlat *xlat, uint32_t imm32) {
    emit8(xlat, 0x68); // push imm32
    emit32(xlat, imm32);
}

void x86_emit_pop_r(struct xlat *xlat, enum x86_reg r) {
    check_r32(r, __func__);
    emit8(xlat, (uint8_t)(0x58 + r)); // pop r32
}

void x86_emit_call_abs(struct xlat *xlat, void *func) {
    // call rel32: the displacement is relative to the address of the next
    // instruction, so the code must run from xlat->xbuf where it was emitted.
    uint32_t next = addr32(xlat->xbuf + xlat->xbuf_used + 5);
    emit8(xlat, 0xE8);
    emit32(xlat, addr32(func) - next);
}
