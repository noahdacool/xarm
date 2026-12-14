#include <stdio.h>
#include <stdarg.h>
#include "x86.h"
#include "util.h"
#include "rt.h"

/*
 * i386 instruction emitters.
 *
 * Every x86_emit_* function appends exactly one i386 instruction to
 * xlat->xbuf + xlat->xbuf_used and advances xlat->xbuf_used past it.
 *
 * Operand conventions:
 *   - Plain registers (r, rd, rs, rn, rm) are 32-bit, except in the *_m8 and
 *     *_r_imm8 forms of mov/cmp/or/xor, where the register is the 8-bit low
 *     byte (EAX -> AL, ECX -> CL, EDX -> DL, EBX -> BL).
 *   - m8/m32 are host pointers encoded as absolute [disp32] operands.
 *   - rm32 is a register used as a pointer: [reg].
 *   - and/add/sub *_r_imm8 operate on the full 32-bit register; the imm8 is
 *     treated as unsigned (zero-extended).
 *
 * Assembly listing (-a <path>):
 *   x86_init opens the file once; each emitter then writes one line,
 *   "<host address>: <Intel-syntax instruction>". Output goes through stdio's
 *   buffer, and x86_fini closes the file just before translated code runs.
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
#define GRP1_ADC 2
#define GRP1_AND 4
#define GRP1_SUB 5
#define GRP1_XOR 6
#define GRP1_CMP 7

#define MAX_INSN_SZ 15

// Register name for a given operand width in bits (32, 16 or 8).
// 8-bit names cover only the low-byte registers AL/CL/DL/BL.
static const char *reg_str(enum x86_reg r, int width) {
    static const char *r32[] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi", "eip"};
    static const char *r16[] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di", "ip"};
    static const char *r8[]  = {"al", "cl", "dl", "bl"};
    switch (width) {
    case 32: if ((unsigned)r < sizeof(r32) / sizeof(r32[0])) return r32[r]; break;
    case 16: if ((unsigned)r < sizeof(r16) / sizeof(r16[0])) return r16[r]; break;
    case 8:  if ((unsigned)r < sizeof(r8)  / sizeof(r8[0]))  return r8[r];  break;
    }
    return "???";
}

static const char *reg_name(enum x86_reg r) {
    return reg_str(r, 32);
}

static const char *cc_str(enum x86_cc cc) {
    static const char *names[] = {"o", "no", "b", "ae", "e", "ne", "be", "a",
                                  "s", "ns", "p", "np", "l", "ge", "le", "g"};
    if ((unsigned)cc < sizeof(names) / sizeof(names[0])) return names[cc];
    return "??";
}

#define R32(r) reg_str((r), 32)
#define R16(r) reg_str((r), 16)
#define R8(r)  reg_str((r), 8)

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

/* ---- assembly listing ---- */

static FILE *asm_out = NULL; // NULL when -a was not given or the file could not be opened
static struct mm *x86_mm;
static struct cpu *x86_cpu;
static struct xlat *x86_xlat;
static struct hargs *x86_hargs;

void x86_init(struct mm *mm, struct cpu *cpu, struct xlat *xlat, struct hargs *hargs) {
    x86_mm = mm;
    x86_cpu = cpu;
    x86_xlat = xlat;
    x86_hargs = hargs;
    if (x86_hargs->asm_path) asm_out = fopen(x86_hargs->asm_path, "w");
    if (x86_hargs->asm_path && !asm_out) warning("Cannot open assembly output file '%s'; continuing without it", x86_hargs->asm_path);
}

void x86_open(void) {
    if (x86_hargs->asm_path) asm_out = fopen(x86_hargs->asm_path, "a");
    if (x86_hargs->asm_path && !asm_out) warning("Cannot open assembly output file '%s'; continuing without it", x86_hargs->asm_path);
}

void x86_next_insn(gaddr_t gaddr, const char *name) {
    if (!asm_out) return;
    fprintf(asm_out, "\nARM : 0x%08x : %s\n", gaddr, name);
}

void x86_close(void) {
    if (!asm_out) return;
    fclose(asm_out);
    asm_out = NULL;
}

// If the value is a known host address, return the name of the special address.
// Otherwise, convert the address to hex string format.
// Set 'full' when the value is always an address to add leading zeros.
static const char *resolve_addr(const void *p, uint8_t full) {
    static char buf[4][11];
    static int i = 0;
    if      (p ==  x86_mm->base)                         return "mm->base";
    else if (p == &x86_cpu->reg[0])                      return "r0";
    else if (p == &x86_cpu->reg[1])                      return "r1";
    else if (p == &x86_cpu->reg[2])                      return "r2";
    else if (p == &x86_cpu->reg[3])                      return "r3";
    else if (p == &x86_cpu->reg[4])                      return "r4";
    else if (p == &x86_cpu->reg[5])                      return "r5";
    else if (p == &x86_cpu->reg[6])                      return "r6";
    else if (p == &x86_cpu->reg[7])                      return "r7";
    else if (p == &x86_cpu->reg[8])                      return "r8";
    else if (p == &x86_cpu->reg[9])                      return "r9";
    else if (p == &x86_cpu->reg[10])                     return "r10";
    else if (p == &x86_cpu->reg[11])                     return "r11";
    else if (p == &x86_cpu->reg[12])                     return "r12";
    else if (p == &x86_cpu->reg[CPU_REG_SP])             return "sp";
    else if (p == &x86_cpu->reg[CPU_REG_LR])             return "lr";
    else if (p == &x86_cpu->reg[CPU_REG_PC])             return "pc";
    else if (p == &x86_cpu->apsr_n)                      return "apsr.n";
    else if (p == &x86_cpu->apsr_z)                      return "apsr.z";
    else if (p == &x86_cpu->apsr_c)                      return "apsr.c";
    else if (p == &x86_cpu->apsr_v)                      return "apsr.v";
    else if (p ==  x86_xlat->xbuf)                       return "xlat->xbuf";
    else if (p ==  x86_xlat->xbuf + x86_xlat->xbuf_used) return "xlat->xbuf + x86_xlat->xbuf_used";
    else if (p ==  rt_get_amap)                          return "rt_get_amap";
    else if (p ==  rt_shift)                             return "rt_shift";
    else if (p ==  rt_trap)                              return "rt_trap";
    else if (p ==  rt_syscall)                           return "rt_syscall";
    else if (p ==  rt_undefined)                         return "rt_undefined";
    else if (p ==  rt_dmb)                               return "rt_dmb";
    else {
        i = (i + 1) % 4;
        sprintf(buf[i], full ? "0x%08x" : "0x%x", (uint32_t)p);
        return buf[i];
    }
}

// Write one listing line for the instruction that starts at xbuf offset `at`.
__attribute__((format(printf, 3, 4)))
static void asm_line(struct xlat *xlat, size_t at, const char *format, ...) {
    if (!asm_out) return;
    fprintf(asm_out, "x86 : 0x%08x : ", addr32(xlat->xbuf + at));
    va_list args;
    va_start(args, format);
    vfprintf(asm_out, format, args);
    va_end(args);
    fputc('\n', asm_out);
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
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_AND, r, imm8); // and r32, imm8 (zero-extended)
    asm_line(xlat, at, "and %s, 0x%x", R32(r), imm8);
}

void x86_emit_and_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x23); // and r32, r/m32
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "and %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_add_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x03); // add r32, r/m32
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "add %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_adc_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x13); // adc r32, r/m32  (r += [m32] + CF)
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "adc %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_adc_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_ADC, r, imm8); // adc r32, imm8 (zero-extended)
    asm_line(xlat, at, "adc %s, 0x%x", R32(r), imm8);
}

void x86_emit_add_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_ADD, r, imm8); // add r32, imm8 (zero-extended)
    asm_line(xlat, at, "add %s, 0x%x", R32(r), imm8);
}

void x86_emit_add_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_ADD, r, imm32); // add r32, imm32
    asm_line(xlat, at, "add %s, %s", R32(r), resolve_addr((void *)imm32, 0));
}

void x86_emit_add_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs) {
    size_t at = xlat->xbuf_used;
    check_r32(rd, __func__);
    check_r32(rs, __func__);
    emit8(xlat, 0x01); // add r/m32, r32  (rd += rs)
    emit_modrm_reg(xlat, rs, rd);
    asm_line(xlat, at, "add %s, %s", R32(rd), R32(rs));
}

void x86_emit_sub_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs) {
    size_t at = xlat->xbuf_used;
    check_r32(rd, __func__);
    check_r32(rs, __func__);
    emit8(xlat, 0x29); // sub r/m32, r32  (rd -= rs)
    emit_modrm_reg(xlat, rs, rd);
    asm_line(xlat, at, "sub %s, %s", R32(rd), R32(rs));
}

void x86_emit_sub_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x2B); // sub r32, r/m32
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "sub %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_sbb_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs) {
    size_t at = xlat->xbuf_used;
    check_r32(rd, __func__);
    check_r32(rs, __func__);
    emit8(xlat, 0x19); // sbb r/m32, r32  (rd -= rs + CF)
    emit_modrm_reg(xlat, rs, rd);
    asm_line(xlat, at, "sbb %s, %s", R32(rd), R32(rs));
}

void x86_emit_sbb_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x1B); // sbb r32, r/m32  (r -= [m32] + CF)
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "sbb %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_sub_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_SUB, r, imm8); // sub r32, imm8 (zero-extended)
    asm_line(xlat, at, "sub %s, 0x%x", R32(r), imm8);
}

void x86_emit_sub_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_SUB, r, imm32); // sub r32, imm32
    asm_line(xlat, at, "sub %s, %s", R32(r), resolve_addr((void *)imm32, 0));
}

void x86_emit_or_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x0B); // or r32, r/m32
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "or %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_or_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit_grp1_r32_imm(xlat, GRP1_OR, r, imm32); // or r32, imm32
    asm_line(xlat, at, "or %s, %s", R32(r), resolve_addr((void *)imm32, 0));
}

void x86_emit_or_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    size_t at = xlat->xbuf_used;
    check_r8(r, __func__);
    emit8(xlat, 0x0A); // or r8, r/m8
    emit_modrm_abs(xlat, r, m8);
    asm_line(xlat, at, "or %s, [%s]", R8(r), resolve_addr(m8, 1));
}

void x86_emit_xor_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x33); // xor r32, r/m32
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "xor %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_xor_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    size_t at = xlat->xbuf_used;
    check_r8(r, __func__);
    emit8(xlat, 0x32); // xor r8, r/m8
    emit_modrm_abs(xlat, r, m8);
    asm_line(xlat, at, "xor %s, [%s]", R8(r), resolve_addr(m8, 1));
}

void x86_emit_not_r(struct xlat *xlat, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0xF7); // not r/m32 (F7 /2); does not affect flags
    emit_modrm_reg(xlat, 2, r);
    asm_line(xlat, at, "not %s", R32(r));
}

/* ---- moves ---- */

void x86_emit_mov_r_r(struct xlat *xlat, enum x86_reg rd, enum x86_reg rs) {
    size_t at = xlat->xbuf_used;
    check_r32(rd, __func__);
    check_r32(rs, __func__);
    emit8(xlat, 0x89); // mov r/m32, r32
    emit_modrm_reg(xlat, rs, rd);
    asm_line(xlat, at, "mov %s, %s", R32(rd), R32(rs));
}

void x86_emit_mov_r_rm32(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    check_r32(rm32, __func__);
    emit8(xlat, 0x8B); // mov r32, [rm32]
    emit_modrm_ind(xlat, r, rm32);
    asm_line(xlat, at, "mov %s, [%s]", R32(r), R32(rm32));
}

void x86_emit_mov_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    size_t at = xlat->xbuf_used;
    check_r8(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA0); // mov al, moffs8
        emit32(xlat, addr32(m8));
    } else {
        emit8(xlat, 0x8A); // mov r8, r/m8
        emit_modrm_abs(xlat, r, m8);
    }
    asm_line(xlat, at, "mov %s, [%s]", R8(r), resolve_addr(m8, 1));
}

void x86_emit_mov_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA1); // mov eax, moffs32
        emit32(xlat, addr32(m32));
    } else {
        emit8(xlat, 0x8B); // mov r32, r/m32
        emit_modrm_abs(xlat, r, m32);
    }
    asm_line(xlat, at, "mov %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_mov_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    size_t at = xlat->xbuf_used;
    check_r8(r, __func__);
    emit8(xlat, (uint8_t)(0xB0 + r)); // mov r8, imm8
    emit8(xlat, imm8);
    asm_line(xlat, at, "mov %s, 0x%x", R8(r), imm8);
}

void x86_emit_mov_r_imm32(struct xlat *xlat, enum x86_reg r, uint32_t imm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, (uint8_t)(0xB8 + r)); // mov r32, imm32
    emit32(xlat, imm32);
    asm_line(xlat, at, "mov %s, %s", R32(r), resolve_addr((void *)imm32, 0));
}

void x86_emit_mov_m8_r(struct xlat *xlat, uint8_t *m8, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r8(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA2); // mov moffs8, al
        emit32(xlat, addr32(m8));
    } else {
        emit8(xlat, 0x88); // mov r/m8, r8
        emit_modrm_abs(xlat, r, m8);
    }
    asm_line(xlat, at, "mov [%s]" ", %s", resolve_addr(m8, 1), R8(r));
}

void x86_emit_mov_m16_r(struct xlat *xlat, uint16_t *m16, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x66); // operand-size prefix
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA3); // mov moffs16, ax
        emit32(xlat, addr32(m16));
    } else {
        emit8(xlat, 0x89); // mov r/m16, r16
        emit_modrm_abs(xlat, r, m16);
    }
    asm_line(xlat, at, "mov [%s]" ", %s", resolve_addr(m16, 1), R16(r));
}

void x86_emit_mov_m32_r(struct xlat *xlat, uint32_t *m32, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0xA3); // mov moffs32, eax
        emit32(xlat, addr32(m32));
    } else {
        emit8(xlat, 0x89); // mov r/m32, r32
        emit_modrm_abs(xlat, r, m32);
    }
    asm_line(xlat, at, "mov [%s]" ", %s", resolve_addr(m32, 1), R32(r));
}

void x86_emit_mov_m32_imm32(struct xlat *xlat, uint32_t *m32, uint32_t imm32) {
    size_t at = xlat->xbuf_used;
    emit8(xlat, 0xC7); // mov r/m32, imm32
    emit_modrm_abs(xlat, 0, m32);
    emit32(xlat, imm32);
    asm_line(xlat, at, "mov dword [%s], %s", resolve_addr(m32, 1), resolve_addr((void *)imm32, 0));
}

void x86_emit_mov_rm32_r(struct xlat *xlat, enum x86_reg rm32, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(rm32, __func__);
    check_r32(r, __func__);
    emit8(xlat, 0x89); // mov [rm32], r32
    emit_modrm_ind(xlat, r, rm32);
    asm_line(xlat, at, "mov [%s], %s", R32(rm32), R32(r));
}

void x86_emit_mov_rm8_r(struct xlat *xlat, enum x86_reg rm32, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(rm32, __func__);
    check_r8(r, __func__);
    emit8(xlat, 0x88); // mov [rm32], r8
    emit_modrm_ind(xlat, r, rm32);
    asm_line(xlat, at, "mov byte [%s], %s", R32(rm32), R8(r));
}

void x86_emit_movzx_r_rm8(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    check_r32(rm32, __func__);
    emit8(xlat, 0x0F); // movzx r32, byte [rm32]
    emit8(xlat, 0xB6);
    emit_modrm_ind(xlat, r, rm32);
    asm_line(xlat, at, "movzx %s, byte [%s]", R32(r), R32(rm32));
}

void x86_emit_movzx_r_rm16(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    check_r32(rm32, __func__);
    emit8(xlat, 0x0F); // movzx r32, word [rm32]
    emit8(xlat, 0xB7);
    emit_modrm_ind(xlat, r, rm32);
    asm_line(xlat, at, "movzx %s, word [%s]", R32(r), R32(rm32));
}

void x86_emit_mov_rm16_r(struct xlat *xlat, enum x86_reg rm32, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(rm32, __func__);
    check_r32(r, __func__);
    emit8(xlat, 0x66); // operand-size prefix
    emit8(xlat, 0x89); // mov [rm32], r16
    emit_modrm_ind(xlat, r, rm32);
    asm_line(xlat, at, "mov word [%s], %s", R32(rm32), R16(r));
}

void x86_emit_movsx_r_rm8(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    check_r32(rm32, __func__);
    emit8(xlat, 0x0F); // movsx r32, byte [rm32]
    emit8(xlat, 0xBE);
    emit_modrm_ind(xlat, r, rm32);
    asm_line(xlat, at, "movsx %s, byte [%s]", R32(r), R32(rm32));
}

void x86_emit_movsx_r_rm16(struct xlat *xlat, enum x86_reg r, enum x86_reg rm32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    check_r32(rm32, __func__);
    emit8(xlat, 0x0F); // movsx r32, word [rm32]
    emit8(xlat, 0xBF);
    emit_modrm_ind(xlat, r, rm32);
    asm_line(xlat, at, "movsx %s, word [%s]", R32(r), R32(rm32));
}

void x86_emit_movzx_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x0F); // movzx r32, r/m8
    emit8(xlat, 0xB6);
    emit_modrm_abs(xlat, r, m8);
    asm_line(xlat, at, "movzx %s, byte [%s]", R32(r), resolve_addr(m8, 1));
}

/* ---- compare / test ---- */

void x86_emit_cmp_r_m8(struct xlat *xlat, enum x86_reg r, uint8_t *m8) {
    size_t at = xlat->xbuf_used;
    check_r8(r, __func__);
    emit8(xlat, 0x3A); // cmp r8, r/m8
    emit_modrm_abs(xlat, r, m8);
    asm_line(xlat, at, "cmp %s, [%s]", R8(r), resolve_addr(m8, 1));
}

void x86_emit_cmp_r_imm8(struct xlat *xlat, enum x86_reg r, uint8_t imm8) {
    size_t at = xlat->xbuf_used;
    check_r8(r, __func__);
    if (r == X86_REG_EAX) {
        emit8(xlat, 0x3C); // cmp al, imm8
    } else {
        emit8(xlat, 0x80); // cmp r/m8, imm8
        emit_modrm_reg(xlat, GRP1_CMP, r);
    }
    emit8(xlat, imm8);
    asm_line(xlat, at, "cmp %s, 0x%x", R8(r), imm8);
}

void x86_emit_cmp_m32_imm32(struct xlat *xlat, uint32_t *m32, uint32_t imm32) {
    size_t at = xlat->xbuf_used;
    if (imm32 < 0x80 || imm32 >= 0xFFFFFF80u) {
        emit8(xlat, 0x83); // cmp r/m32, imm8 (sign-extended)
        emit_modrm_abs(xlat, GRP1_CMP, m32);
        emit8(xlat, (uint8_t)imm32);
    } else {
        emit8(xlat, 0x81); // cmp r/m32, imm32
        emit_modrm_abs(xlat, GRP1_CMP, m32);
        emit32(xlat, imm32);
    }
    asm_line(xlat, at, "cmp dword [%s], 0x%x", resolve_addr(m32, 1), imm32);
}

void x86_emit_bsr_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x0F); // bsr r32, r/m32
    emit8(xlat, 0xBD);
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "bsr %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_imul_r_m32(struct xlat *xlat, enum x86_reg r, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0x0F); // imul r32, r/m32
    emit8(xlat, 0xAF);
    emit_modrm_abs(xlat, r, m32);
    asm_line(xlat, at, "imul %s, [%s]", R32(r), resolve_addr(m32, 1));
}

void x86_emit_mul_m32(struct xlat *xlat, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    emit8(xlat, 0xF7); // mul r/m32 (F7 /4): EDX:EAX = EAX * r/m32, unsigned
    emit_modrm_abs(xlat, 4, m32);
    asm_line(xlat, at, "mul dword [%s]", resolve_addr(m32, 1));
}

void x86_emit_imul_m32(struct xlat *xlat, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    emit8(xlat, 0xF7); // imul r/m32 (F7 /5): EDX:EAX = EAX * r/m32, signed
    emit_modrm_abs(xlat, 5, m32);
    asm_line(xlat, at, "imul dword [%s]", resolve_addr(m32, 1));
}

void x86_emit_cmp_m8_imm8(struct xlat *xlat, uint8_t *m8, uint8_t imm8) {
    size_t at = xlat->xbuf_used;
    emit8(xlat, 0x80); // cmp r/m8, imm8
    emit_modrm_abs(xlat, GRP1_CMP, m8);
    emit8(xlat, imm8);
    asm_line(xlat, at, "cmp byte [%s]" ", 0x%x", resolve_addr(m8, 1), imm8);
}

void x86_emit_test_r_r(struct xlat *xlat, enum x86_reg rn, enum x86_reg rm) {
    size_t at = xlat->xbuf_used;
    check_r32(rn, __func__);
    check_r32(rm, __func__);
    emit8(xlat, 0x85); // test r/m32, r32
    emit_modrm_reg(xlat, rm, rn);
    asm_line(xlat, at, "test %s, %s", R32(rn), R32(rm));
}

/* ---- control flow ---- */

void x86_emit_jmp_rm32(struct xlat *xlat, enum x86_reg rm32) {
    // Register-direct: jumps to the address held in the register (jmp eax),
    // not to the address stored at [reg] as in mov_r_rm32.
    size_t at = xlat->xbuf_used;
    check_r32(rm32, __func__);
    emit8(xlat, 0xFF); // jmp r/m32 (FF /4)
    emit_modrm_reg(xlat, 4, rm32);
    asm_line(xlat, at, "jmp %s", R32(rm32));
}

void x86_emit_jcc_rel32_fwd(struct xlat *xlat, enum x86_cc cc, haddr_t **fixup_site) {
    size_t at = xlat->xbuf_used;
    check_cc(cc, __func__);
    emit8(xlat, 0x0F); // jcc rel32
    emit8(xlat, (uint8_t)(0x80 + cc));
    *fixup_site = (haddr_t *)(xlat->xbuf + xlat->xbuf_used);
    emit32(xlat, 0); // patched later, once the skip target is known
    // The target isn't known yet, and the listing is written as we go.
    asm_line(xlat, at, "j%s <forward, patched later>", cc_str(cc));
}

void x86_emit_setcc_m8(struct xlat *xlat, enum x86_cc cc, uint8_t *m8) {
    size_t at = xlat->xbuf_used;
    check_cc(cc, __func__);
    emit8(xlat, 0x0F); // setcc r/m8
    emit8(xlat, (uint8_t)(0x90 + cc));
    emit_modrm_abs(xlat, 0, m8);
    asm_line(xlat, at, "set%s byte [%s]", cc_str(cc), resolve_addr(m8, 1));
}

/* ---- stack ---- */

void x86_emit_push_r(struct xlat *xlat, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, (uint8_t)(0x50 + r)); // push r32
    asm_line(xlat, at, "push %s", R32(r));
}

void x86_emit_push_m32(struct xlat *xlat, uint32_t *m32) {
    size_t at = xlat->xbuf_used;
    emit8(xlat, 0xFF); // push r/m32 (FF /6)
    emit_modrm_abs(xlat, 6, m32);
    asm_line(xlat, at, "push dword [%s]", resolve_addr(m32, 1));
}

void x86_emit_push_imm32(struct xlat *xlat, uint32_t imm32) {
    size_t at = xlat->xbuf_used;
    emit8(xlat, 0x68); // push imm32
    emit32(xlat, imm32);
    asm_line(xlat, at, "push %s", resolve_addr((void *)imm32, 0));
}

void x86_emit_pop_r(struct xlat *xlat, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, (uint8_t)(0x58 + r)); // pop r32
    asm_line(xlat, at, "pop %s", R32(r));
}

void x86_emit_call_r(struct xlat *xlat, enum x86_reg r) {
    size_t at = xlat->xbuf_used;
    check_r32(r, __func__);
    emit8(xlat, 0xFF); // call r/m32 (FF /2), register-direct
    emit_modrm_reg(xlat, 2, r);
    asm_line(xlat, at, "call %s", R32(r));
}

/* S. D. G. */
