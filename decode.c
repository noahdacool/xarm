#include "decode.h"
#include "util.h"

// ARM decoding is based on "ARM Architecture Reference Manual: ARMv7-A and ARMv7-R edition" (DDI 0406C).
// Function names match the section numbers in the manual.

static inline uint32_t bit(uint32_t word, int n) { return (word >> n) & 1; }
static inline uint32_t bits(uint32_t word, int hi, int lo) { return (word >> lo) & ((1u << (hi - lo + 1)) - 1); }

static void unimplemented(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->flags |= INTR_FLAGS_UNIMPLEMENTED;
    intr->name = name;
}

static void unknown(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->flags |= INTR_FLAGS_UNKNOWN;
    intr->name = name;
}

static void undefined(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->flags |= INTR_FLAGS_UNDEFINED;
    intr->name = name;
}

static void unpredictable(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->flags |= INTR_FLAGS_UNPREDICTABLE;
    intr->name = name;
}

static void impossible(uint32_t insn __attribute__((unused)), struct intr *intr, const char* name) {
    intr->flags |= INTR_FLAGS_IMPOSSIBLE;
    intr->name = name;
}

// Manual A5.2.1 - Data-processing (register)
static void decode_a_5_2_1(uint32_t insn, struct intr *intr) {
    uint32_t op   = bits(insn, 24, 20);
    uint32_t imm5 = bits(insn, 11,  7);
    uint32_t op2  = bits(insn,  6,  5);
    // op    | op2 | imm5      | name
    // 0000x |     |           | AND (register)
    // 0001x |     |           | EOR (register)
    // 0010x |     |           | SUB (register)
    // 0011x |     |           | RSB (register)
    // 0100x |     |           | ADD (register)
    // 0101x |     |           | ADC (register)
    // 0110x |     |           | SBC (register)
    // 0111x |     |           | RSC (register)
    // 10xx0 |     |           | Data-processing and miscellaneous instructions
    // 10001 |     |           | TST (register)
    // 10011 |     |           | TEQ (register)
    // 10101 |     |           | CMP (register)
    // 10111 |     |           | CMN (register)
    // 1100x |     |           | ORR (register)
    // 1101x | 00  | 00000     | MOV (register, ARM)
    // 1101x | 00  | not 00000 | LSL (immediate)
    // 1101x | 01  |           | LSR (immediate)
    // 1101x | 10  |           | ASR (immediate)
    // 1101x | 11  | 00000     | RRX
    // 1101x | 11  | not 00000 | ROR (immediate)
    // 1110x |     |           | BIC (register)
    // 1111x |     |           | MVN (register)
    if      ((op & 0b11110) == 0b00000)                                   unimplemented(insn, intr, "AND (register)");
    else if ((op & 0b11110) == 0b00010)                                   unimplemented(insn, intr, "EOR (register)");
    else if ((op & 0b11110) == 0b00100)                                   unimplemented(insn, intr, "SUB (register)");
    else if ((op & 0b11110) == 0b00110)                                   unimplemented(insn, intr, "RSB (register)");
    else if ((op & 0b11110) == 0b01000)                                   unimplemented(insn, intr, "ADD (register)");
    else if ((op & 0b11110) == 0b01010)                                   unimplemented(insn, intr, "ADC (register)");
    else if ((op & 0b11110) == 0b01100)                                   unimplemented(insn, intr, "SBC (register)");
    else if ((op & 0b11110) == 0b01110)                                   unimplemented(insn, intr, "RSC (register)");
    else if ((op & 0b11001) == 0b10000)                                   impossible(insn, intr, "Data-processing and miscellaneous instructions");
    else if ((op & 0b11111) == 0b10001)                                   unimplemented(insn, intr, "TST (register)");
    else if ((op & 0b11111) == 0b10011)                                   unimplemented(insn, intr, "TEQ (register)");
    else if ((op & 0b11111) == 0b10101)                                   unimplemented(insn, intr, "CMP (register)");
    else if ((op & 0b11111) == 0b10111)                                   unimplemented(insn, intr, "CMN (register)");
    else if ((op & 0b11110) == 0b11000)                                   unimplemented(insn, intr, "ORR (register)");
    else if ((op & 0b11110) == 0b11010 && op2 == 0b00 && imm5 == 0b00000) unimplemented(insn, intr, "MOV (register, ARM)");
    else if ((op & 0b11110) == 0b11010 && op2 == 0b00 && imm5 != 0b00000) unimplemented(insn, intr, "LSL (immediate)");
    else if ((op & 0b11110) == 0b11010 && op2 == 0b01)                    unimplemented(insn, intr, "LSR (immediate)");
    else if ((op & 0b11110) == 0b11010 && op2 == 0b10)                    unimplemented(insn, intr, "ASR (immediate)");
    else if ((op & 0b11110) == 0b11010 && op2 == 0b11 && imm5 == 0b00000) unimplemented(insn, intr, "RRX");
    else if ((op & 0b11110) == 0b11010 && op2 == 0b11 && imm5 != 0b00000) unimplemented(insn, intr, "ROR (immediate)");
    else if ((op & 0b11110) == 0b11100)                                   unimplemented(insn, intr, "BIC (register)");
    else if ((op & 0b11110) == 0b11110)                                   unimplemented(insn, intr, "MVN (register)");
    else unknown(insn, intr, "Data-processing (register)");
}

// Manual A5.2.2 - Data-processing (register-shifted register)
static void decode_a_5_2_2(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 24, 20);
    uint32_t op2 = bits(insn,  6,  5);
    // op1   | op2 | name
    // 0000x |     | AND (register-shifted register)
    // 0001x |     | EOR (register-shifted register)
    // 0010x |     | SUB (register-shifted register)
    // 0011x |     | RSB (register-shifted register)
    // 0100x |     | ADD (register-shifted register)
    // 0101x |     | ADC (register-shifted register)
    // 0110x |     | SBC (register-shifted register)
    // 0111x |     | RSC (register-shifted register)
    // 10xx0 |     | Data-processing and miscellaneous instructions
    // 10001 |     | TST (register-shifted register)
    // 10011 |     | TEQ (register-shifted register)
    // 10101 |     | CMP (register-shifted register)
    // 10111 |     | CMN (register-shifted register)
    // 1100x |     | ORR (register-shifted register)
    // 1101x | 00  | LSL (register)
    // 1101x | 01  | LSR (register)
    // 1101x | 10  | ASR (register)
    // 1101x | 11  | ROR (register)
    // 1110x |     | BIC (register-shifted register)
    // 1111x |     | MVN (register-shifted register)
    if      ((op1 & 0b11110) == 0b00000)                unimplemented(insn, intr, "AND (register-shifted register)");
    else if ((op1 & 0b11110) == 0b00010)                unimplemented(insn, intr, "EOR (register-shifted register)");
    else if ((op1 & 0b11110) == 0b00100)                unimplemented(insn, intr, "SUB (register-shifted register)");
    else if ((op1 & 0b11110) == 0b00110)                unimplemented(insn, intr, "RSB (register-shifted register)");
    else if ((op1 & 0b11110) == 0b01000)                unimplemented(insn, intr, "ADD (register-shifted register)");
    else if ((op1 & 0b11110) == 0b01010)                unimplemented(insn, intr, "ADC (register-shifted register)");
    else if ((op1 & 0b11110) == 0b01100)                unimplemented(insn, intr, "SBC (register-shifted register)");
    else if ((op1 & 0b11110) == 0b01110)                unimplemented(insn, intr, "RSC (register-shifted register)");
    else if ((op1 & 0b11001) == 0b10000)                unimplemented(insn, intr, "Data-processing and miscellaneous instructions");
    else if ((op1 & 0b11111) == 0b10001)                unimplemented(insn, intr, "TST (register-shifted register)");
    else if ((op1 & 0b11111) == 0b10011)                unimplemented(insn, intr, "TEQ (register-shifted register)");
    else if ((op1 & 0b11111) == 0b10101)                unimplemented(insn, intr, "CMP (register-shifted register)");
    else if ((op1 & 0b11111) == 0b10111)                unimplemented(insn, intr, "CMN (register-shifted register)");
    else if ((op1 & 0b11110) == 0b11000)                unimplemented(insn, intr, "ORR (register-shifted register)");
    else if ((op1 & 0b11110) == 0b11010 && op2 == 0b00) unimplemented(insn, intr, "LSL (register)");
    else if ((op1 & 0b11110) == 0b11010 && op2 == 0b01) unimplemented(insn, intr, "LSR (register)");
    else if ((op1 & 0b11110) == 0b11010 && op2 == 0b10) unimplemented(insn, intr, "ASR (register)");
    else if ((op1 & 0b11110) == 0b11010 && op2 == 0b11) unimplemented(insn, intr, "ROR (register)");
    else if ((op1 & 0b11110) == 0b11100)                unimplemented(insn, intr, "BIC (register-shifted register)");
    else if ((op1 & 0b11110) == 0b11110)                unimplemented(insn, intr, "MVN (register-shifted register)");
    else unknown(insn, intr, "Data-processing (register-shifted register)");
}

// Manual A5.2.3 - Data-processing (immediate)
static void decode_a_5_2_3(uint32_t insn, struct intr *intr) {
    uint32_t op = bits(insn, 24, 20);
    uint32_t rn = bits(insn, 19, 16);
    // op    | rn       | name
    // 0000x |          | AND (immediate)
    // 0001x |          | EOR (immediate)
    // 0010x | not 1111 | SUB (immediate)
    // 0010x | 1111     | ADR
    // 0011x |          | RSB (immediate)
    // 0100x | not 1111 | ADD (immediate)
    // 0100x | 1111     | ADR
    // 0101x |          | ADC (immediate)
    // 0110x |          | SBC (immediate)
    // 0111x |          | RSC (immediate)
    // 10xx0 |          | Data-processing and miscellaneous instructions
    // 10001 |          | TST (immediate)
    // 10011 |          | TEQ (immediate)
    // 10101 |          | CMP (immediate)
    // 10111 |          | CMN (immediate)
    // 1100x |          | ORR (immediate)
    // 1101x |          | MOV (immediate)
    // 1110x |          | BIC (immediate)
    // 1111x |          | MVN (immediate)
    if      ((op & 0b11110) == 0b00000)                 unimplemented(insn, intr, "AND (immediate)");
    else if ((op & 0b11110) == 0b00010)                 unimplemented(insn, intr, "EOR (immediate)");
    else if ((op & 0b11110) == 0b00100 && rn != 0b1111) unimplemented(insn, intr, "SUB (immediate)");
    else if ((op & 0b11110) == 0b00100 && rn == 0b1111) unimplemented(insn, intr, "ADR");
    else if ((op & 0b11110) == 0b00110)                 unimplemented(insn, intr, "RSB (immediate)");
    else if ((op & 0b11110) == 0b01000 && rn != 0b1111) unimplemented(insn, intr, "ADD (immediate)");
    else if ((op & 0b11110) == 0b01000 && rn == 0b1111) unimplemented(insn, intr, "ADR");
    else if ((op & 0b11110) == 0b01010)                 unimplemented(insn, intr, "ADC (immediate)");
    else if ((op & 0b11110) == 0b01100)                 unimplemented(insn, intr, "SBC (immediate)");
    else if ((op & 0b11110) == 0b01110)                 unimplemented(insn, intr, "RSC (immediate)");
    else if ((op & 0b11001) == 0b10000)                 unimplemented(insn, intr, "Data-processing and miscellaneous instructions");
    else if ((op & 0b11111) == 0b10001)                 unimplemented(insn, intr, "TST (immediate)");
    else if ((op & 0b11111) == 0b10011)                 unimplemented(insn, intr, "TEQ (immediate)");
    else if ((op & 0b11111) == 0b10101)                 unimplemented(insn, intr, "CMP (immediate)");
    else if ((op & 0b11111) == 0b10111)                 unimplemented(insn, intr, "CMN (immediate)");
    else if ((op & 0b11110) == 0b11000)                 unimplemented(insn, intr, "ORR (immediate)");
    else if ((op & 0b11110) == 0b11010)                 unimplemented(insn, intr, "MOV (immediate)");
    else if ((op & 0b11110) == 0b11100)                 unimplemented(insn, intr, "BIC (immediate)");
    else if ((op & 0b11110) == 0b11110)                 unimplemented(insn, intr, "MVN (immediate)");
    else unknown(insn, intr, "Data-processing (immediate)");
}

// Manual A5.2.5 - Multiply and multiply accumulate
static void decode_a_5_2_5(uint32_t insn, struct intr *intr) {
    uint32_t op = bits(insn, 23, 20);
    // op   | name
    // 000x | MUL
    // 001x | MLA
    // 0100 | UMAAL
    // 0101 | Undefined
    // 0110 | MLS
    // 0111 | Undefined
    // 100x | UMULL
    // 101x | UMLAL
    // 110x | SMULL
    // 111x | SMLAL
    if      ((op & 0b1110) == 0b0000) unimplemented(insn, intr, "MUL");
    else if ((op & 0b1110) == 0b0010) unimplemented(insn, intr, "MLA");
    else if ((op & 0b1111) == 0b0100) unimplemented(insn, intr, "UMAAL");
    else if ((op & 0b1111) == 0b0101) undefined(insn, intr, "Multiply and multiply accumulate");
    else if ((op & 0b1111) == 0b0110) unimplemented(insn, intr, "MLS");
    else if ((op & 0b1111) == 0b0111) undefined(insn, intr, "Multiply and multiply accumulate");
    else if ((op & 0b1110) == 0b1000) unimplemented(insn, intr, "UMULL");
    else if ((op & 0b1110) == 0b1010) unimplemented(insn, intr, "UMLAL");
    else if ((op & 0b1110) == 0b1100) unimplemented(insn, intr, "SMULL");
    else if ((op & 0b1110) == 0b1110) unimplemented(insn, intr, "SMLAL");
    else unknown(insn, intr, "Multiply and multiply accumulate");
}

// Manual A5.2.6 - Saturating addition and subtraction
static void decode_a_5_2_6(uint32_t insn, struct intr *intr) {
    uint32_t op = bits(insn, 22, 21);
    // op | name
    // 00 | QADD
    // 01 | QSUB
    // 10 | QDADD
    // 11 | QDSUB
    if      (op == 0b00) unimplemented(insn, intr, "QADD");
    else if (op == 0b01) unimplemented(insn, intr, "QSUB");
    else if (op == 0b10) unimplemented(insn, intr, "QDADD");
    else if (op == 0b11) unimplemented(insn, intr, "QDSUB");
    else unknown(insn, intr, "Saturating addition and subtraction");
}

// Manual A5.2.7 - Halfword multiply and multiply accumulate
static void decode_a_5_2_7(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 22, 21);
    uint32_t op  = bit (insn,  5);
    // op1 | op | name
    // 00  |    | SMLABB, SMLABT, SMLATB, SMLATT
    // 01  | 0  | SMLAWB, SMLAWT
    // 01  | 1  | SMULWB, SMULWT
    // 10  |    | SMLALBB, SMLALBT, SMLALTB, SMLALTT
    // 11  |    | SMULBB, SMULBT, SMULTB, SMULTT
    if      (op1 == 0b00)            unimplemented(insn, intr, "SMLABB, SMLABT, SMLATB, SMLATT");
    else if (op1 == 0b01 && op == 0) unimplemented(insn, intr, "SMLAWB, SMLAWT");
    else if (op1 == 0b01 && op == 1) unimplemented(insn, intr, "SMULWB, SMULWT");
    else if (op1 == 0b10)            unimplemented(insn, intr, "SMLALBB, SMLALBT, SMLALTB, SMLALTT");
    else if (op1 == 0b11)            unimplemented(insn, intr, "SMULBB, SMULBT, SMULTB, SMULTT");
    else unknown(insn, intr, "Halfword multiply and multiply accumulate");
}

// Manual A5.2.8 - Extra load/store instructions
static void decode_a_5_2_8(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 24, 20);
    uint32_t rn  = bits(insn, 19, 16);
    uint32_t op2 = bits(insn,  6,  5);
    // op2 | op1   | rn       | name
    // 01  | xx0x0 |          | STRH (register)
    // 01  | xx0x1 |          | LDRH (register)
    // 01  | xx1x0 |          | STRH (immediate, ARM)
    // 01  | xx1x1 | not 1111 | LDRH (immediate, ARM)
    // 01  | xx1x1 | 1111     | LDRH (literal)
    // 10  | xx0x0 |          | LDRD (register)
    // 10  | xx0x1 |          | LDRSB (register)
    // 10  | xx1x0 | not 1111 | LDRD (immediate)
    // 10  | xx1x0 | 1111     | LDRD (literal)
    // 10  | xx1x1 | not 1111 | LDRSB (immediate)
    // 10  | xx1x1 | 1111     | LDRSB (literal)
    // 11  | xx0x0 |          | STRD (register)
    // 11  | xx0x1 |          | LDRSH (register)
    // 11  | xx1x0 |          | STRD (immediate)
    // 11  | xx1x1 | not 1111 | LDRSH (immediate)
    // 11  | xx1x1 | 1111     | LDRSH (literal)
    if      (op2 == 0b01 && (op1 & 0b00101) == 0b00000)                 unimplemented(insn, intr, "STRH (register)");
    else if (op2 == 0b01 && (op1 & 0b00101) == 0b00001)                 unimplemented(insn, intr, "LDRH (register)");
    else if (op2 == 0b01 && (op1 & 0b00101) == 0b00100)                 unimplemented(insn, intr, "STRH (immediate, ARM)");
    else if (op2 == 0b01 && (op1 & 0b00101) == 0b00101 && rn != 0b1111) unimplemented(insn, intr, "LDRH (immediate, ARM)");
    else if (op2 == 0b01 && (op1 & 0b00101) == 0b00101 && rn == 0b1111) unimplemented(insn, intr, "LDRH (literal)");
    else if (op2 == 0b10 && (op1 & 0b00101) == 0b00000)                 unimplemented(insn, intr, "LDRD (register)");
    else if (op2 == 0b10 && (op1 & 0b00101) == 0b00001)                 unimplemented(insn, intr, "LDRSB (register)");
    else if (op2 == 0b10 && (op1 & 0b00101) == 0b00100 && rn != 0b1111) unimplemented(insn, intr, "LDRD (immediate)");
    else if (op2 == 0b10 && (op1 & 0b00101) == 0b00100 && rn == 0b1111) unimplemented(insn, intr, "LDRD (literal)");
    else if (op2 == 0b10 && (op1 & 0b00101) == 0b00101 && rn != 0b1111) unimplemented(insn, intr, "LDRSB (immediate)");
    else if (op2 == 0b10 && (op1 & 0b00101) == 0b00101 && rn == 0b1111) unimplemented(insn, intr, "LDRSB (literal)");
    else if (op2 == 0b11 && (op1 & 0b00101) == 0b00000)                 unimplemented(insn, intr, "STRD (register)");
    else if (op2 == 0b11 && (op1 & 0b00101) == 0b00001)                 unimplemented(insn, intr, "LDRSH (register)");
    else if (op2 == 0b11 && (op1 & 0b00101) == 0b00100)                 unimplemented(insn, intr, "STRD (immediate)");
    else if (op2 == 0b11 && (op1 & 0b00101) == 0b00101 && rn != 0b1111) unimplemented(insn, intr, "LDRSH (immediate)");
    else if (op2 == 0b11 && (op1 & 0b00101) == 0b00101 && rn == 0b1111) unimplemented(insn, intr, "LDRSH (literal)");
    else unknown(insn, intr, "Extra load/store instructions");
}

// Manual A5.2.9 - Extra load/store instructions, unprivileged
static void decode_a_5_2_9(uint32_t insn, struct intr *intr) {
    uint32_t op  = bit (insn, 20);
    uint32_t rt  = bits(insn, 15, 12);
    uint32_t op2 = bits(insn,  6,  5);
    // op2 | op | rt   | name
    // 01  | 0  |      | STRHT
    // 01  | 1  |      | LDRHT
    // 1x  | 0  | xxx0 | Unpredictable
    // 1x  | 0  | xxx1 | Undefined
    // 10  | 1  |      | LDRSBT
    // 11  | 1  |      | LDRSHT
    if      ((op2 & 0b11) == 0b01 && op == 0)                            unimplemented(insn, intr, "STRHT");
    else if ((op2 & 0b11) == 0b01 && op == 1)                            unimplemented(insn, intr, "LDRHT");
    else if ((op2 & 0b10) == 0b10 && op == 0 && (rt & 0b0001) == 0b0000) unpredictable(insn, intr, "Extra load/store instructions, unprivileged");
    else if ((op2 & 0b10) == 0b10 && op == 0 && (rt & 0b0001) == 0b0001) undefined(insn, intr, "Extra load/store instructions, unprivileged");
    else if ((op2 & 0b11) == 0b10 && op == 1)                            unimplemented(insn, intr, "LDRSBT");
    else if ((op2 & 0b11) == 0b11 && op == 1)                            unimplemented(insn, intr, "LDRSHT");
    else unknown(insn, intr, "Extra load/store instructions, unprivileged");
}

// Manual A5.2.10 - Synchronization primitives
static void decode_a_5_2_10(uint32_t insn, struct intr *intr) {
    uint32_t op = bits(insn, 23, 20);
    // op   | name
    // 0x00 | SWP, SWPB
    // 1000 | STREX
    // 1001 | LDREX
    // 1010 | STREXD
    // 1011 | LDREXD
    // 1100 | STREXB
    // 1101 | LDREXB
    // 1110 | STREXH
    // 1111 | LDREXH
    if      ((op & 0b1011) == 0b0000) unimplemented(insn, intr, "SWP, SWPB");
    else if ((op & 0b1111) == 0b1000) unimplemented(insn, intr, "STREX");
    else if ((op & 0b1111) == 0b1001) unimplemented(insn, intr, "LDREX");
    else if ((op & 0b1111) == 0b1010) unimplemented(insn, intr, "STREXD");
    else if ((op & 0b1111) == 0b1011) unimplemented(insn, intr, "LDREXD");
    else if ((op & 0b1111) == 0b1100) unimplemented(insn, intr, "STREXB");
    else if ((op & 0b1111) == 0b1101) unimplemented(insn, intr, "LDREXB");
    else if ((op & 0b1111) == 0b1110) unimplemented(insn, intr, "STREXH");
    else if ((op & 0b1111) == 0b1111) unimplemented(insn, intr, "LDREXH");
    else unknown(insn, intr, "Synchronization primitives");
}

// Manual A5.2.11 - MSR (immediate), and hints
static void decode_a_5_2_11(uint32_t insn, struct intr *intr) {
    uint32_t op  = bit (insn, 22);
    uint32_t op1 = bits(insn, 19, 16);
    uint32_t op2 = bits(insn,  7,  0);
    // op | op1  | op2      | name
    // 0  | 0000 | 00000000 | NOP
    // 0  | 0000 | 00000001 | YIELD
    // 0  | 0000 | 00000010 | WFE
    // 0  | 0000 | 00000011 | WFI
    // 0  | 0000 | 00000100 | SEV
    // 0  | 0000 | 1111xxxx | DBG
    // 0  | 0100 |          | MSR (immediate, application level)
    // 0  | 1x00 |          | MSR (immediate, application level)
    // 0  | xx01 |          | MSR (immediate, system level)
    // 0  | xx1x |          | MSR (immediate, system level)
    // 1  |      |          | MSR (immediate, system level)
    if      (op == 0 && (op1 & 0b1111) == 0b0000 && (op2 & 0b11111111) == 0b00000000) unimplemented(insn, intr, "NOP");
    else if (op == 0 && (op1 & 0b1111) == 0b0000 && (op2 & 0b11111111) == 0b00000001) unimplemented(insn, intr, "YIELD");
    else if (op == 0 && (op1 & 0b1111) == 0b0000 && (op2 & 0b11111111) == 0b00000010) unimplemented(insn, intr, "WFE");
    else if (op == 0 && (op1 & 0b1111) == 0b0000 && (op2 & 0b11111111) == 0b00000011) unimplemented(insn, intr, "WFI");
    else if (op == 0 && (op1 & 0b1111) == 0b0000 && (op2 & 0b11111111) == 0b00000100) unimplemented(insn, intr, "SEV");
    else if (op == 0 && (op1 & 0b1111) == 0b0000 && (op2 & 0b11110000) == 0b11110000) unimplemented(insn, intr, "DBG");
    else if (op == 0 && (op1 & 0b1111) == 0b0100)                                     unimplemented(insn, intr, "MSR (immediate, application level)");
    else if (op == 0 && (op1 & 0b1011) == 0b1000)                                     unimplemented(insn, intr, "MSR (immediate, application level)");
    else if (op == 0 && (op1 & 0b0011) == 0b0001)                                     unimplemented(insn, intr, "MSR (immediate, system level)");
    else if (op == 0 && (op1 & 0b0010) == 0b0010)                                     unimplemented(insn, intr, "MSR (immediate, system level)");
    else if (op == 1)                                                                 unimplemented(insn, intr, "MSR (immediate, system level)");
    else unknown(insn, intr, "MSR (immediate), and hints");
}

// Manual A5.2.12 - Miscellaneous instructions
static void decode_a_5_2_12(uint32_t insn, struct intr *intr) {
    uint32_t op  = bits(insn, 22, 21);
    uint32_t op1 = bits(insn, 19, 16);
    uint32_t b   = bit (insn,  9);
    uint32_t op2 = bits(insn,  6,  4);
    // op2 | b | op | op1  | name
    // 000 | 1 | x0 |      | MRS (Banked register)
    // 000 | 1 | x1 |      | MSR (Banked register)
    // 000 | 0 | x0 |      | MRS
    // 000 | 0 | 01 | xx00 | MSR (register, application level)
    // 000 | 0 | 01 | xx01 | MSR (register, system level)
    // 000 | 0 | 01 | xx1x | MSR (register, system level)
    // 000 | 0 | 11 |      | MSR (register, system level)
    // 001 |   | 01 |      | BX
    // 001 |   | 11 |      | CLZ
    // 010 |   | 01 |      | BXJ
    // 011 |   | 01 |      | BLX (register)
    // 101 |   |    |      | Saturating addition and subtraction
    // 110 |   | 11 |      | ERET
    // 111 |   | 01 |      | BKPT
    // 111 |   | 10 |      | HVC
    // 111 |   | 11 |      | SMC
    if      (op2 == 0b000 && b == 1 && (op & 0b01) == 0b00)                             unimplemented(insn, intr, "MRS (Banked register)");
    else if (op2 == 0b000 && b == 1 && (op & 0b01) == 0b01)                             unimplemented(insn, intr, "MSR (Banked register)");
    else if (op2 == 0b000 && b == 0 && (op & 0b01) == 0b00)                             unimplemented(insn, intr, "MRS");
    else if (op2 == 0b000 && b == 0 && (op & 0b11) == 0b01 && (op1 & 0b0011) == 0b0000) unimplemented(insn, intr, "MSR (register, application level)");
    else if (op2 == 0b000 && b == 0 && (op & 0b11) == 0b01 && (op1 & 0b0011) == 0b0001) unimplemented(insn, intr, "MSR (register, system level)");
    else if (op2 == 0b000 && b == 0 && (op & 0b11) == 0b01 && (op1 & 0b0010) == 0b0010) unimplemented(insn, intr, "MSR (register, system level)");
    else if (op2 == 0b000 && b == 0 && (op & 0b11) == 0b11)                             unimplemented(insn, intr, "MSR (register, system level)");
    else if (op2 == 0b001           && (op & 0b11) == 0b01)                             unimplemented(insn, intr, "BX");
    else if (op2 == 0b001           && (op & 0b11) == 0b11)                             unimplemented(insn, intr, "CLZ");
    else if (op2 == 0b010           && (op & 0b11) == 0b01)                             unimplemented(insn, intr, "BXJ");
    else if (op2 == 0b011           && (op & 0b11) == 0b01)                             unimplemented(insn, intr, "BLX (register)");
    else if (op2 == 0b101)                                                              decode_a_5_2_6(insn, intr);
    else if (op2 == 0b110           && (op & 0b11) == 0b11)                             unimplemented(insn, intr, "ERET");
    else if (op2 == 0b111           && (op & 0b11) == 0b01)                             unimplemented(insn, intr, "BKPT");
    else if (op2 == 0b111           && (op & 0b11) == 0b10)                             unimplemented(insn, intr, "HVC");
    else if (op2 == 0b111           && (op & 0b11) == 0b11)                             unimplemented(insn, intr, "SMC");
    else unknown(insn, intr, "Miscellaneous instructions");
}

// Manual A5.4.1 - Parallel addition and subtraction, signed
static void decode_a_5_4_1(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 21, 20);
    uint32_t op2 = bits(insn,  7,  5);
    // op1 | op2 | name
    // 01  | 000 | SADD16
    // 01  | 001 | SASX
    // 01  | 010 | SSAX
    // 01  | 011 | SSUB16
    // 01  | 100 | SADD8
    // 01  | 111 | SSUB8
    // 10  | 000 | QADD16
    // 10  | 001 | QASX
    // 10  | 010 | QSAX
    // 10  | 011 | QSUB16
    // 10  | 100 | QADD8
    // 10  | 111 | QSUB8
    // 11  | 000 | SHADD16
    // 11  | 001 | SHASX
    // 11  | 010 | SHSAX
    // 11  | 011 | SHSUB16
    // 11  | 100 | SHADD8
    // 11  | 111 | SHSUB8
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
static void decode_a_5_4_2(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 21, 20);
    uint32_t op2 = bits(insn,  7,  5);
    // op1 | op2 | name
    // 01  | 000 | UADD16
    // 01  | 001 | UASX
    // 01  | 010 | USAX
    // 01  | 011 | USUB16
    // 01  | 100 | UADD8
    // 01  | 111 | USUB8
    // 10  | 000 | UQADD16
    // 10  | 001 | UQASX
    // 10  | 010 | UQSAX
    // 10  | 011 | UQSUB16
    // 10  | 100 | UQADD8
    // 10  | 111 | UQSUB8
    // 11  | 000 | UHADD16
    // 11  | 001 | UHASX
    // 11  | 010 | UHSAX
    // 11  | 011 | UHSUB16
    // 11  | 100 | UHADD8
    // 11  | 111 | UHSUB8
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
static void decode_a_5_4_3(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 22, 20);
    uint32_t a   = bits(insn, 19, 16);
    uint32_t op2 = bits(insn,  7,  5);
    // op1 | op2 | a        | name
    // 000 | xx0 |          | PKH
    // 000 | 011 | not 1111 | SXTAB16
    // 000 | 011 | 1111     | SXTB16
    // 000 | 101 |          | SEL
    // 01x | xx0 |          | SSAT
    // 010 | 001 |          | SSAT16
    // 010 | 011 | not 1111 | SXTAB
    // 010 | 011 | 1111     | SXTB
    // 011 | 001 |          | REV
    // 011 | 011 | not 1111 | SXTAH
    // 011 | 011 | 1111     | SXTH
    // 011 | 101 |          | REV16
    // 100 | 011 | not 1111 | UXTAB16
    // 100 | 011 | 1111     | UXTB16
    // 11x | xx0 |          | USAT
    // 110 | 001 |          | USAT16
    // 110 | 011 | not 1111 | UXTAB
    // 110 | 011 | 1111     | UXTB
    // 111 | 001 |          | RBIT
    // 111 | 011 | not 1111 | UXTAH
    // 111 | 011 | 1111     | UXTH
    // 111 | 101 |          | REVSH
    if      ((op1 & 0b111) == 0b000 && (op2 & 0b001) == 0b000)                unimplemented(insn, intr, "PKH");
    else if ((op1 & 0b111) == 0b000 && (op2 & 0b111) == 0b011 && a != 0b1111) unimplemented(insn, intr, "SXTAB16");
    else if ((op1 & 0b111) == 0b000 && (op2 & 0b111) == 0b011 && a == 0b1111) unimplemented(insn, intr, "SXTB16");
    else if ((op1 & 0b111) == 0b000 && (op2 & 0b111) == 0b101)                unimplemented(insn, intr, "SEL");
    else if ((op1 & 0b110) == 0b010 && (op2 & 0b001) == 0b000)                unimplemented(insn, intr, "SSAT");
    else if ((op1 & 0b111) == 0b010 && (op2 & 0b111) == 0b001)                unimplemented(insn, intr, "SSAT16");
    else if ((op1 & 0b111) == 0b010 && (op2 & 0b111) == 0b011 && a != 0b1111) unimplemented(insn, intr, "SXTAB");
    else if ((op1 & 0b111) == 0b010 && (op2 & 0b111) == 0b011 && a == 0b1111) unimplemented(insn, intr, "SXTB");
    else if ((op1 & 0b111) == 0b011 && (op2 & 0b001) == 0b001)                unimplemented(insn, intr, "REV");
    else if ((op1 & 0b111) == 0b011 && (op2 & 0b111) == 0b011 && a != 0b1111) unimplemented(insn, intr, "SXTAH");
    else if ((op1 & 0b111) == 0b011 && (op2 & 0b111) == 0b011 && a == 0b1111) unimplemented(insn, intr, "SXTH");
    else if ((op1 & 0b111) == 0b011 && (op2 & 0b111) == 0b101)                unimplemented(insn, intr, "REV16");
    else if ((op1 & 0b111) == 0b100 && (op2 & 0b111) == 0b011 && a != 0b1111) unimplemented(insn, intr, "UXTAB16");
    else if ((op1 & 0b111) == 0b100 && (op2 & 0b111) == 0b011 && a == 0b1111) unimplemented(insn, intr, "UXTB16");
    else if ((op1 & 0b110) == 0b110 && (op2 & 0b001) == 0b000)                unimplemented(insn, intr, "USAT");
    else if ((op1 & 0b111) == 0b110 && (op2 & 0b111) == 0b001)                unimplemented(insn, intr, "USAT16");
    else if ((op1 & 0b111) == 0b110 && (op2 & 0b111) == 0b011 && a != 0b1111) unimplemented(insn, intr, "UXTAB");
    else if ((op1 & 0b111) == 0b110 && (op2 & 0b111) == 0b011 && a == 0b1111) unimplemented(insn, intr, "UXTB");
    else if ((op1 & 0b111) == 0b111 && (op2 & 0b111) == 0b001)                unimplemented(insn, intr, "RBIT");
    else if ((op1 & 0b111) == 0b111 && (op2 & 0b111) == 0b011 && a != 0b1111) unimplemented(insn, intr, "UXTAH");
    else if ((op1 & 0b111) == 0b111 && (op2 & 0b111) == 0b011 && a == 0b1111) unimplemented(insn, intr, "UXTH");
    else if ((op1 & 0b111) == 0b111 && (op2 & 0b111) == 0b101)                unimplemented(insn, intr, "REVSH");
    else unknown(insn, intr, "Packing, unpacking, saturation, and reversal");
}

// Manual A5.4.4 - Signed multiply, signed and unsigned divide
static void decode_a_5_4_4(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 22, 20);
    uint32_t a   = bits(insn, 15, 12);
    uint32_t op2 = bits(insn,  7,  5);
    // op1 | op2 | a        | name
    // 000 | 00x | not 1111 | SMLAD
    // 000 | 00x | 1111     | SMUAD
    // 000 | 01x | not 1111 | SMLSD
    // 000 | 01x | 1111     | SMUSD
    // 001 | 000 |          | SDIV
    // 011 | 000 |          | UDIV
    // 100 | 00x |          | SMLALD
    // 100 | 01x |          | SMLSLD
    // 101 | 00x | not 1111 | SMMLA
    // 101 | 00x | 1111     | SMMUL
    // 101 | 11x |          | SMMLS
    if      (op1 == 0b000 && (op2 & 0b110) == 0b000 && a != 0b1111) unimplemented(insn, intr, "SMLAD");
    else if (op1 == 0b000 && (op2 & 0b110) == 0b000 && a == 0b1111) unimplemented(insn, intr, "SMUAD");
    else if (op1 == 0b000 && (op2 & 0b110) == 0b010 && a != 0b1111) unimplemented(insn, intr, "SMLSD");
    else if (op1 == 0b000 && (op2 & 0b110) == 0b010 && a == 0b1111) unimplemented(insn, intr, "SMUSD");
    else if (op1 == 0b001 && (op2 & 0b111) == 0b000)                unimplemented(insn, intr, "SDIV");
    else if (op1 == 0b011 && (op2 & 0b111) == 0b000)                unimplemented(insn, intr, "UDIV");
    else if (op1 == 0b100 && (op2 & 0b110) == 0b000)                unimplemented(insn, intr, "SMLALD");
    else if (op1 == 0b100 && (op2 & 0b110) == 0b010)                unimplemented(insn, intr, "SMLSLD");
    else if (op1 == 0b101 && (op2 & 0b110) == 0b000 && a != 0b1111) unimplemented(insn, intr, "SMMLA");
    else if (op1 == 0b101 && (op2 & 0b110) == 0b000 && a == 0b1111) unimplemented(insn, intr, "SMMUL");
    else if (op1 == 0b101 && (op2 & 0b110) == 0b110)                unimplemented(insn, intr, "SMMLS");
    else unknown(insn, intr, "Signed multiply, signed and unsigned divide");
}

// Manual A5.7.1 - Memory hints, Advanced SIMD instructions, and miscellaneous intructions
static void decode_a_5_7_1(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 26, 20);
    uint32_t rn  = bits(insn, 19, 16);
    uint32_t op2 = bits(insn,  7,  4);
    // op1     | op2  | rn       | name
    // 0010000 | xx0x | xxx0     | CPS (ARM)
    // 0010000 | 0000 | xxx1     | SETEND
    // 01xxxxx |      |          | Advanced SIMD data-processing instructions
    // 100xxx0 |      |          | Advanced SIMD element or structure load/store instructions
    // 100x001 |      |          | Unallocated memory hint
    // 100x101 |      |          | PLI (immediate, literal)
    // 100xx11 |      |          | Unpredictable
    // 101x001 |      | not 1111 | PLD, PLDW (immediate)
    // 101x001 |      | 1111     | Unpredictable
    // 101x101 |      | not 1111 | PLD, PLDW (immediate)
    // 101x101 |      | 1111     | PLD, PLDW (literal)
    // 1010011 |      |          | Unpredictable
    // 1010111 | 0000 |          | Unpredictable
    // 1010111 | 0001 |          | CLREX
    // 1010111 | 001x |          | Unpredictable
    // 1010111 | 0100 |          | DSB
    // 1010111 | 0101 |          | DMB
    // 1010111 | 0110 |          | ISB
    // 1010111 | 0111 |          | Unpredictable
    // 1010111 | 1xxx |          | Unpredictable
    // 1011x11 |      |          | Unpredictable
    // 110x001 | xxx0 |          | Unallocated memory hint
    // 110x101 | xxx0 |          | PLI (register)
    // 111x001 | xxx0 |          | PLD, PLDW (register)
    // 111x101 | xxx0 |          | PLD, PLDW (register)
    // 11xxx11 | xxx0 |          | Unpredictable
    // 1111111 | 1111 |          | Undefined
    if      ((op1 & 0b1111111) == 0b0010000 && (op2 & 0b0010) == 0b0000 && (rn & 0b0001) == 0b0000) unimplemented(insn, intr, "CPS (ARM)");
    else if ((op1 & 0b1111111) == 0b0010000 && (op2 & 0b1111) == 0b0000 && (rn & 0b0001) == 0b0001) unimplemented(insn, intr, "SETEND");
    else if ((op1 & 0b1100000) == 0b0100000)                                                        unimplemented(insn, intr, "Advanced SIMD data-processing instructions");
    else if ((op1 & 0b1110001) == 0b1000000)                                                        unimplemented(insn, intr, "Advanced SIMD element or structure load/store instructions");
    else if ((op1 & 0b1110111) == 0b1000001)                                                        unimplemented(insn, intr, "Unallocated memory hint");
    else if ((op1 & 0b1110111) == 0b1000101)                                                        unimplemented(insn, intr, "PLI (immediate, literal)");
    else if ((op1 & 0b1110011) == 0b1000011)                                                        unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1110111) == 0b1010001                             && (rn & 0b1111) != 0b1111) unimplemented(insn, intr, "PLD, PLDW (immediate)");
    else if ((op1 & 0b1110111) == 0b1010001                             && (rn & 0b1111) == 0b1111) unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1110111) == 0b1010101                             && (rn & 0b1111) != 0b1111) unimplemented(insn, intr, "PLD, PLDW (immediate)");
    else if ((op1 & 0b1110111) == 0b1010101                             && (rn & 0b1111) == 0b1111) unimplemented(insn, intr, "PLD, PLDW (literal)");
    else if ((op1 & 0b1111111) == 0b1010011)                                                        unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1111111) == 0b1010111 && (op2 & 0b1111) == 0b0000)                            unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1111111) == 0b1010111 && (op2 & 0b1111) == 0b0001)                            unimplemented(insn, intr, "CLREX");
    else if ((op1 & 0b1111111) == 0b1010111 && (op2 & 0b1110) == 0b0010)                            unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1111111) == 0b1010111 && (op2 & 0b1111) == 0b0100)                            unimplemented(insn, intr, "DSB");
    else if ((op1 & 0b1111111) == 0b1010111 && (op2 & 0b1111) == 0b0101)                            unimplemented(insn, intr, "DMB");
    else if ((op1 & 0b1111111) == 0b1010111 && (op2 & 0b1111) == 0b0110)                            unimplemented(insn, intr, "ISB");
    else if ((op1 & 0b1111111) == 0b1010111 && (op2 & 0b1111) == 0b0111)                            unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1111111) == 0b1010111 && (op2 & 0b1000) == 0b1000)                            unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1111011) == 0b1011011)                                                        unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1110111) == 0b1100001 && (rn & 0b0001) == 0b0000)                             unimplemented(insn, intr, "Unallocated memory hint");
    else if ((op1 & 0b1110111) == 0b1100101 && (rn & 0b0001) == 0b0000)                             unimplemented(insn, intr, "PLI (register)");
    else if ((op1 & 0b1110111) == 0b1110001 && (rn & 0b0001) == 0b0000)                             unimplemented(insn, intr, "PLD, PLDW (register)");
    else if ((op1 & 0b1110111) == 0b1110101 && (rn & 0b0001) == 0b0000)                             unimplemented(insn, intr, "PLD, PLDW (register)");
    else if ((op1 & 0b1100011) == 0b1100011 && (rn & 0b0001) == 0b0000)                             unpredictable(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else if ((op1 & 0b1111111) == 0b1111111 && (rn & 0b1111) == 0b1111)                             undefined(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
    else unknown(insn, intr, "Memory hints, Advanced SIMD instructions, and miscellaneous intructions");
}

// Manual A5.2 - Data-processing and miscellaneous instructions
static void decode_a_5_2(uint32_t insn, struct intr *intr) {
    uint32_t op  = bit (insn, 25);
    uint32_t op1 = bits(insn, 24, 20);
    uint32_t op2 = bits(insn,  7,  4);
    // op | op1       | op2  | name
    // 0  | not 10xx0 | xxx0 | Data-processing (register)
    // 0  | not 10xx0 | 0xx1 | Data-processing (register-shifted register)
    // 0  | 10xx0     | 0xxx | Miscellaneous instructions
    // 0  | 10xx0     | 1xx0 | Halfword multiply and multiply accumulate
    // 0  | 0xxxx     | 1001 | Multiply and multiply accumulate
    // 0  | 1xxxx     | 1001 | Synchronization primitives
    // 0  | not 0xx1x | 1011 | Extra load/store instructions
    // 0  | not 0xx1x | 1101 | Extra load/store instructions
    // 0  | 0xx1x     | 1011 | Extra load/store instructions, unprivileged
    // 0  | 0xx1x     | 11x1 | Extra load/store instructions, unprivileged
    // 1  | not 10xxx |      | Data-processing (immediate)
    // 1  | 10000     |      | MOV (immediate)
    // 1  | 10100     |      | MOVT
    // 1  | 10x10     |      | MSR (immediate), and hints
    if      (op == 0 && (op1 & 0b11001) != 0b10000 && (op2 & 0b0001) == 0b0000) decode_a_5_2_1(insn, intr);
    else if (op == 0 && (op1 & 0b11001) != 0b10000 && (op2 & 0b1001) == 0b0001) decode_a_5_2_2(insn, intr);
    else if (op == 0 && (op1 & 0b11001) == 0b10000 && (op2 & 0b1000) == 0b0000) decode_a_5_2_12(insn, intr);
    else if (op == 0 && (op1 & 0b11001) == 0b10000 && (op2 & 0b1001) == 0b1000) decode_a_5_2_7(insn, intr);
    else if (op == 0 && (op1 & 0b10000) == 0b00000 && (op2 & 0b1111) == 0b1001) decode_a_5_2_5(insn, intr);
    else if (op == 0 && (op1 & 0b10000) == 0b10000 && (op2 & 0b1111) == 0b1001) decode_a_5_2_10(insn, intr);
    else if (op == 0 && (op1 & 0b10010) != 0b00010 && (op2 & 0b1111) == 0b1011) decode_a_5_2_8(insn, intr);
    else if (op == 0 && (op1 & 0b10010) != 0b00010 && (op2 & 0b1101) == 0b1101) decode_a_5_2_8(insn, intr);
    else if (op == 0 && (op1 & 0b10010) == 0b00010 && (op2 & 0b1111) == 0b1011) decode_a_5_2_9(insn, intr);
    else if (op == 0 && (op1 & 0b10010) == 0b00010 && (op2 & 0b1101) == 0b1101) decode_a_5_2_9(insn, intr);
    else if (op == 1 && (op1 & 0b11001) != 0b10000)                             decode_a_5_2_3(insn, intr);
    else if (op == 1 && (op1 & 0b11111) == 0b10000)                             unimplemented(insn, intr, "MOV (immediate)");
    else if (op == 1 && (op1 & 0b11111) == 0b10100)                             unimplemented(insn, intr, "MOVT");
    else if (op == 1 && (op1 & 0b11011) == 0b10010)                             decode_a_5_2_11(insn, intr);
    else unknown(insn, intr, "Data-processing and miscellaneous instructions");
}

// Manual A5.3 - Load/store word and unsigned byte
static void decode_a_5_3(uint32_t insn, struct intr *intr) {
    uint32_t a =   bit (insn, 25);
    uint32_t op1 = bits(insn, 24, 20);
    uint32_t rn =  bits(insn, 19, 16);
    uint32_t b =   bit (insn, 4);
    // A | op1             | b | rn       | name
    // 0 | xx0x0 not 0x010 |   |          | STR (immediate, ARM)
    // 1 | xx0x0 not 0x010 | 0 |          | STR (register)
    // 0 | 0x010           |   |          | STRT
    // 1 | 0x010           | 0 |          | STRT
    // 0 | xx0x1 not 0x011 |   | not 1111 | LDR (immediate, ARM)
    // 0 | xx0x1 not 0x011 |   | 1111     | LDR (literal)
    // 1 | xx0x1 not 0x011 | 0 |          | LDR (register, ARM)
    // 0 | 0x011           |   |          | LDRT
    // 1 | 0x011           | 0 |          | LDRT
    // 0 | xx1x0 not 0x110 |   |          | STRB (immediate, ARM)
    // 1 | xx1x0 not 0x110 | 0 |          | STRB (register)
    // 0 | 0x110           |   |          | STRBT
    // 1 | 0x110           | 0 |          | STRBT
    // 0 | xx1x1 not 0x111 |   | not 1111 | LDRB (immediate, ARM)
    // 0 | xx1x1 not 0x111 |   | 1111     | LDRB (literal)
    // 1 | xx1x1 not 0x111 | 0 |          | LDRB (register)
    // 0 | 0x111           |   |          | LDRBT
    // 1 | 0x111           | 0 |          | LDRBT
    if      (a == 0 && (op1 & 0b00101) == 0b00000 && (op1 & 0b10111) != 0b00010)                           unimplemented(insn, intr, "STR (immediate, ARM)");
    else if (a == 1 && (op1 & 0b00101) == 0b00000 && (op1 & 0b10111) != 0b00010 && b == 0)                 unimplemented(insn, intr, "STR (register)");
    else if (a == 0 && (op1 & 0b10111) == 0b00010)                                                         unimplemented(insn, intr, "STRT");
    else if (a == 1 && (op1 & 0b10111) == 0b00010                               && b == 0)                 unimplemented(insn, intr, "STRT");
    else if (a == 0 && (op1 & 0b00101) == 0b00001 && (op1 & 0b10111) != 0b00011           && rn != 0b1111) unimplemented(insn, intr, "LDR (immediate, ARM)");
    else if (a == 0 && (op1 & 0b00101) == 0b00001 && (op1 & 0b10111) != 0b00011           && rn == 0b1111) unimplemented(insn, intr, "LDR (literal)");
    else if (a == 1 && (op1 & 0b00101) == 0b00001                               && b == 0)                 unimplemented(insn, intr, "LDR (register, ARM)");
    else if (a == 0 && (op1 & 0b10111) == 0b00011)                                                         unimplemented(insn, intr, "LDRT");
    else if (a == 1 && (op1 & 0b10111) == 0b00011                               && b == 0)                 unimplemented(insn, intr, "LDRT");
    else if (a == 0 && (op1 & 0b00101) == 0b00100 && (op1 & 0b10111) != 0b00110)                           unimplemented(insn, intr, "STRB (immediate, ARM)");
    else if (a == 1 && (op1 & 0b00101) == 0b00100 && (op1 & 0b10111) != 0b00110 && b == 0)                 unimplemented(insn, intr, "STRB (register)");
    else if (a == 0 && (op1 & 0b10111) == 0b00110)                                                         unimplemented(insn, intr, "STRBT");
    else if (a == 1 && (op1 & 0b10111) == 0b00110                               && b == 0)                 unimplemented(insn, intr, "STRBT");
    else if (a == 0 && (op1 & 0b00101) == 0b00101 && (op1 & 0b10111) != 0b00111           && rn != 0b1111) unimplemented(insn, intr, "LDRB (immediate, ARM)");
    else if (a == 0 && (op1 & 0b00101) == 0b00101 && (op1 & 0b10111) != 0b00111           && rn == 0b1111) unimplemented(insn, intr, "LDRB (literal)");
    else if (a == 1 && (op1 & 0b00101) == 0b00101 && (op1 & 0b10111) != 0b00111 && b == 0)                 unimplemented(insn, intr, "LDRB (register)");
    else if (a == 0 && (op1 & 0b10111) == 0b00111)                                                         unimplemented(insn, intr, "LDRBT");
    else if (a == 1 && (op1 & 0b10111) == 0b00111                               && b == 0)                 unimplemented(insn, intr, "LDRBT");
    else unknown(insn, intr, "Load/store word and unsigned byte");
}

// Manual A5.4 - Media instructions
static void decode_a_5_4(uint32_t insn, struct intr *intr) {
    uint32_t cond = bits(insn, 31, 28);
    uint32_t op1  = bits(insn, 24, 20);
    uint32_t rd   = bits(insn, 15, 12);
    uint32_t op2  = bits(insn,  7,  5);
    uint32_t rn   = bits(insn,  3,  0);
    // op1   | op2 | rd       | rn       | cond     | name
    // 000xx |     |          |          |          | Parallel addition and subtraction, signed
    // 001xx |     |          |          |          | Parallel addition and subtraction, unsigned
    // 01xxx |     |          |          |          | Packing, unpacking, saturation, and reversal
    // 10xxx |     |          |          |          | Signed multiply, signed and unsigned divide
    // 11000 | 000 | 1111     |          |          | USAD8
    // 11000 | 000 | not 1111 |          |          | USADA8
    // 1101x | x10 |          |          |          | SBFX
    // 1110x | x00 |          | 1111     |          | BFC
    // 1110x | x00 |          | not 1111 |          | BFI
    // 1111x | x10 |          |          |          | UBFX
    // 11111 | 111 |          |          | 1110     | UDF
    // 11111 | 111 |          |          | not 1110 | Undefined
    if      ((op1 & 0b11100) == 0b00000)                                                             decode_a_5_4_1(insn, intr);
    else if ((op1 & 0b11100) == 0b00100)                                                             decode_a_5_4_2(insn, intr);
    else if ((op1 & 0b11000) == 0b01000)                                                             decode_a_5_4_3(insn, intr);
    else if ((op1 & 0b11000) == 0b10000)                                                             decode_a_5_4_4(insn, intr);
    else if ((op1 & 0b11111) == 0b11000 && (op2 & 0b111) == 0b000 && rd == 0b1111)                   unimplemented(insn, intr, "USAD8");
    else if ((op1 & 0b11111) == 0b11000 && (op2 & 0b111) == 0b000 && rd != 0b1111)                   unimplemented(insn, intr, "USADA8");
    else if ((op1 & 0b11110) == 0b11010 && (op2 & 0b011) == 0b010)                                   unimplemented(insn, intr, "SBFX");
    else if ((op1 & 0b11110) == 0b11100 && (op2 & 0b011) == 0b000 && rn == 0b1111)                   unimplemented(insn, intr, "BFC");
    else if ((op1 & 0b11110) == 0b11100 && (op2 & 0b011) == 0b000 && rn != 0b1111)                   unimplemented(insn, intr, "BFI");
    else if ((op1 & 0b11110) == 0b11110 && (op2 & 0b011) == 0b010)                                   unimplemented(insn, intr, "UBFX");
    else if ((op1 & 0b11111) == 0b11111 && (op2 & 0b111) == 0b111                 && cond == 0b1110) unimplemented(insn, intr, "UDF");
    else if ((op1 & 0b11111) == 0b11111 && (op2 & 0b111) == 0b111                 && cond != 0b1110) undefined(insn, intr, "Media instructions");
    else unknown(insn, intr, "Media instructions");
}

// Manual A5.5 - Branch, branch with link, and block data transfer
static void decode_a_5_5(uint32_t insn, struct intr *intr) {
    uint32_t op = bits(insn, 25, 20);
    uint32_t rn = bits(insn, 19, 16);
    uint32_t r  = bit (insn, 15);
    // op     | r | rn       | name
    // 0000x0 |   |          | STMDA (STMED)
    // 0000x1 |   |          | LDMDA/LDMFA
    // 0010x0 |   |          | STM (STMIA, STMEA)
    // 001001 |   |          | LDM/LDMIA/LDMFD
    // 001011 |   | not 1101 | LDM/LDMIA/LDMFD
    // 001011 |   | 1101     | POP (ARM)
    // 010000 |   |          | STMDB (STMFD)
    // 010010 |   | not 1101 | STMDB (STMFD)
    // 010010 |   | 1101     | PUSH
    // 0100x1 |   |          | LDMDB/LDMEA
    // 0110x0 |   |          | STMID (STMFA)
    // 0110x1 |   |          | LDMIB/LDMED
    // 0xx1x0 |   |          | STM (User registers)
    // 0xx1x1 | 0 |          | LDM (User registers)
    // 0xx1x1 | 1 |          | LDM (exception return)
    // 10xxxx |   |          | B
    // 11xxxx |   |          | BL, BLX (immediate)
    if      ((op & 0b111101) == 0b000000)                           unimplemented(insn, intr, "STMDA (STMED)");
    else if ((op & 0b111101) == 0b000001)                           unimplemented(insn, intr, "LDMDA/LDMFA");
    else if ((op & 0b111101) == 0b001000)                           unimplemented(insn, intr, "STM (STMIA, STMEA)");
    else if ((op & 0b111111) == 0b001001)                           unimplemented(insn, intr, "LDM/LDMIA/LDMFD");
    else if ((op & 0b111111) == 0b001011           && rn != 0b1101) unimplemented(insn, intr, "LDM/LDMIA/LDMFD");
    else if ((op & 0b111111) == 0b001011           && rn == 0b1101) unimplemented(insn, intr, "POP (ARM)");
    else if ((op & 0b111111) == 0b010000)                           unimplemented(insn, intr, "STMDB (STMFD)");
    else if ((op & 0b111111) == 0b010010           && rn != 0b1101) unimplemented(insn, intr, "STMDB (STMFD)");
    else if ((op & 0b111111) == 0b010010           && rn == 0b1101) unimplemented(insn, intr, "PUSH");
    else if ((op & 0b111101) == 0b010001)                           unimplemented(insn, intr, "LDMDB/LDMEA");
    else if ((op & 0b111101) == 0b011000)                           unimplemented(insn, intr, "STMID (STMFA)");
    else if ((op & 0b111101) == 0b011001)                           unimplemented(insn, intr, "LDMIB/LDMED");
    else if ((op & 0b100101) == 0b000100)                           unimplemented(insn, intr, "STM (User registers)");
    else if ((op & 0b100101) == 0b000101 && r == 0)                 unimplemented(insn, intr, "LDM (User registers)");
    else if ((op & 0b100101) == 0b000101 && r == 1)                 unimplemented(insn, intr, "LDM (exception return)");
    else if ((op & 0b110000) == 0b100000)                           unimplemented(insn, intr, "B");
    else if ((op & 0b110000) == 0b110000)                           unimplemented(insn, intr, "BL, BLX (immediate)");
    else unknown(insn, intr, "Branch, branch with link, and block data transfer");
}

// Manual A5.6 - Coprocessor instructions, and Supervisor Call
static void decode_a_5_6(uint32_t insn, struct intr *intr) {
    uint32_t op1    = bits(insn, 25, 20);
    uint32_t rn     = bits(insn, 19, 16);
    uint32_t coproc = bits(insn, 11,  8);
    uint32_t op     = bit (insn,  4);
    // coproc   | op1               | op | rn       | name
    //          | 00000x            |    |          | Undefined
    //          | 11xxxx            |    |          | SVC
    // not 101x | 0xxxx0 not 000x00 |    |          | STC, STC2
    // not 101x | 0xxxx1 not 000x01 |    | not 1111 | LDC, LDC2 (immediate)
    // not 101x | 0xxxx1 not 000x01 |    | 1111     | LDC, LDC2 (literal)
    // not 101x | 000100            |    |          | MCRR, MCRR2
    // not 101x | 000101            |    |          | MRRC, MRRC2
    // not 101x | 10xxxx            | 0  |          | CDP, CDP2
    // not 101x | 10xxx0            | 1  |          | MCR, MCR2
    // not 101x | 10xxx1            | 1  |          | MRC, MRC2
    // 101x     | 0xxxxx not 000x0x |    |          | Extension register load/store instructions
    // 101x     | 00010x            |    |          | 64-bit transfers between ARM core and extension registers
    // 101x     | 10xxxx            | 0  |          | Floating-point data-processing instructions
    // 101x     | 10xxxx            | 1  |          | 8, 16, and 32-bit transfer between ARM core and extension registers
    if      (                               (op1 & 0b111110) == 0b000000)                                                            undefined(insn, intr, "Coprocessor instructions, and Supervisor Call");
    else if (                               (op1 & 0b110000) == 0b110000)                                                            unimplemented(insn, intr, "SVC");
    else if ((coproc & 0b1110) != 0b1010 && (op1 & 0b100001) == 0b000000 && (op1 & 0b111011) != 0b000000)                            unimplemented(insn, intr, "STC, STC2");
    else if ((coproc & 0b1110) != 0b1010 && (op1 & 0b100001) == 0b000001 && (op1 & 0b111011) != 0b000001            && rn != 0b1111) unimplemented(insn, intr, "LDC, LDC2 (immediate)");
    else if ((coproc & 0b1110) != 0b1010 && (op1 & 0b100001) == 0b000001 && (op1 & 0b111011) != 0b000001            && rn == 0b1111) unimplemented(insn, intr, "LDC, LDC2 (literal)");
    else if ((coproc & 0b1110) != 0b1010 && (op1 & 0b111111) == 0b000100)                                                            unimplemented(insn, intr, "MCRR, MCRR2");
    else if ((coproc & 0b1110) != 0b1010 && (op1 & 0b111111) == 0b000101)                                                            unimplemented(insn, intr, "MRRC, MRRC2");
    else if ((coproc & 0b1110) != 0b1010 && (op1 & 0b110000) == 0b100000                                 && op == 0)                 unimplemented(insn, intr, "CDP, CDP2");
    else if ((coproc & 0b1110) != 0b1010 && (op1 & 0b110001) == 0b100000                                 && op == 1)                 unimplemented(insn, intr, "MCR, MCR2");
    else if ((coproc & 0b1110) != 0b1010 && (op1 & 0b110001) == 0b100001                                 && op == 1)                 unimplemented(insn, intr, "MRC, MRC2");
    else if ((coproc & 0b1110) == 0b1010 && (op1 & 0b100000) == 0b000000 && (op1 & 0b111010) != 0b000000)                            unimplemented(insn, intr, "Extension register load/store instructions");
    else if ((coproc & 0b1110) == 0b1010 && (op1 & 0b111110) == 0b000100)                                                            unimplemented(insn, intr, "64-bit transfers between ARM core and extension registers");
    else if ((coproc & 0b1110) == 0b1010 && (op1 & 0b110000) == 0b100000                                 && op == 0)                 unimplemented(insn, intr, "Floating-point data-processing instructions");
    else if ((coproc & 0b1110) == 0b1010 && (op1 & 0b110000) == 0b100000                                 && op == 1)                 unimplemented(insn, intr, "8, 16, and 32-bit transfer between ARM core and extension registers");
    else unknown(insn, intr, "Coprocessor instructions, and Supervisor Call");
}

// Manual A5.7 - Unconditional instructions
static void decode_a_5_7(uint32_t insn, struct intr *intr) {
    uint32_t op1 = bits(insn, 27, 20);
    uint32_t rn  = bits(insn, 19, 16);
    uint32_t op  = bit (insn,  4);
    // op1                   | op | rn       | name
    // 0xxxxxxx              |    |          | Memory hints, Advanced SIMD instructions, and miscellaneous instructions
    // 100xx1x0              |    |          | SRS, ARM
    // 100xx0x1              |    |          | RFE
    // 101xxxxx              |    |          | BL, BLX (immediate)
    // 110xxxx0 not 11000x00 |    |          | STC, STC2
    // 110xxxx1 not 11000x01 |    | not 1111 | LDC, LDC2 (immediate)
    // 110xxxx1 not 11000x01 |    | 1111     | LDC, LDC2 (literal)
    // 11000100              |    |          | MCRR, MCRR2
    // 11000101              |    |          | MRRC, MRRC2
    // 1110xxxx              | 0  |          | CDP, CDP2
    // 1110xxx0              | 1  |          | MCR, MCR2
    // 1110xxx1              | 1  |          | MRC, MRC2
    if      ((op1 & 0b10000000) == 0b00000000)                                                                decode_a_5_7_1(insn, intr);
    else if ((op1 & 0b11100101) == 0b10000100)                                                                unimplemented(insn, intr, "SRS, ARM");
    else if ((op1 & 0b11100101) == 0b10000001)                                                                unimplemented(insn, intr, "RFE");
    else if ((op1 & 0b11100000) == 0b10100000)                                                                unimplemented(insn, intr, "BL, BLX (immediate)");
    else if ((op1 & 0b11100001) == 0b11000000 && (op1 & 0b11111011) != 0b11000000)                            unimplemented(insn, intr, "STC, STC2");
    else if ((op1 & 0b11100001) == 0b11000001 && (op1 & 0b11111011) != 0b11000001            && rn != 0b1111) unimplemented(insn, intr, "LDC, LDC2 (immediate)");
    else if ((op1 & 0b11100001) == 0b11000001 && (op1 & 0b11111011) != 0b11000001            && rn == 0b1111) unimplemented(insn, intr, "LDC, LDC2 (literal)");
    else if ((op1 & 0b11111111) == 0b11000100)                                                                unimplemented(insn, intr, "MCRR, MCRR2");
    else if ((op1 & 0b11111111) == 0b11000101)                                                                unimplemented(insn, intr, "MRRC, MRRC2");
    else if ((op1 & 0b11110000) == 0b11100000                                     && op == 0)                 unimplemented(insn, intr, "CDP, CDP2");
    else if ((op1 & 0b11110001) == 0b11100000                                     && op == 1)                 unimplemented(insn, intr, "MCR, MCR2");
    else if ((op1 & 0b11110001) == 0b11100001                                     && op == 1)                 unimplemented(insn, intr, "MRC, MRC2");
    else unknown(insn, intr, "Unconditional instructions");
}

// Manual A5.1 - ARM instruction set encoding
static void decode_a_5_1(uint32_t insn, struct intr *intr) {
    uint32_t cond = bits(insn, 31, 28);
    uint32_t op1  = bits(insn, 27, 25);
    uint32_t op   = bit (insn,  4);
    // cond     | op1 | op | name
    // not 1111 | 00x |    | Data-processing and miscellaneous instructions
    // not 1111 | 010 |    | Load/store word and unsigned byte
    // not 1111 | 011 | 0  | Load/store word and unsigned byte
    // not 1111 | 011 | 1  | Media instructions
    // not 1111 | 10x |    | Branch, branch with link, and block data transfer
    // not 1111 | 11x |    | Coprocessor instructions, and Supervisor Call
    // 1111     |     |    | Unconditional instructions
    if      (cond != 0b1111 && (op1 & 0b110) == 0b000)            decode_a_5_2(insn, intr);
    else if (cond != 0b1111 && (op1 & 0b111) == 0b010)            decode_a_5_3(insn, intr);
    else if (cond != 0b1111 && (op1 & 0b111) == 0b011 && op == 0) decode_a_5_3(insn, intr);
    else if (cond != 0b1111 && (op1 & 0b111) == 0b011 && op == 1) decode_a_5_4(insn, intr);
    else if (cond != 0b1111 && (op1 & 0b110) == 0b100)            decode_a_5_5(insn, intr);
    else if (cond != 0b1111 && (op1 & 0b110) == 0b110)            decode_a_5_6(insn, intr);
    else if (cond == 0b1111)                                      decode_a_5_7(insn, intr);
    else unknown(insn, intr, "ARM instruction set encoding");
}

static void decode_arm(struct mm *mm, gaddr_t gaddr, struct intr *intr, struct hargs *hargs __attribute__((unused))) {
    intr->insn_sz = 4;

    if (gaddr > mm->size - intr->insn_sz) {
        warning("Instruction address 0x%08x out of guest memory range", gaddr);
        intr->flags |= INTR_FLAGS_RUNTIME_ERROR | INTR_FLAGS_ENDS_RUN;
        return;
    }
    uint32_t insn = *(uint32_t *)(mm->base + gaddr);

    decode_a_5_1(insn, intr);
}

static void decode_thumb(struct mm *mm, gaddr_t gaddr, struct intr *intr, struct hargs *hargs __attribute__((unused))) {
    intr->insn_sz = 4;

    if (gaddr > mm->size - intr->insn_sz) fatal("Address 0x%08x out of guest memory range", gaddr);
    uint32_t insn = *(uint32_t *)(mm->base + gaddr);

    unimplemented(insn, intr, "thumb");
}

struct intr *decode(struct mm *mm, gmeta_t gmeta, struct intr *intr, struct hargs *hargs) {
    intr->name = "no name";

    if (ga_thumb(gmeta)) decode_thumb(mm, gaddr_of(gmeta), intr, hargs);
    else decode_arm(mm, gaddr_of(gmeta), intr, hargs);

    return intr;
}
