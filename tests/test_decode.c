// test_decode.c - table-driven tests for the ARM decoder (decode.c).
//
//   build/tests/test_decode              run the tests
//   build/tests/test_decode --emit-asm   print an assembly file containing every test instruction,
//                                        with its expected encoding in a trailing comment. Feed it
//                                        to tests/check_words.sh to check the words against a real
//                                        assembler (`make check-words`).
//
// cases[]    Implemented instructions. The decoded fields are compared with the expectation.
// pending[]  Valid instructions the decoder does not implement yet. They must come back
//            UNIMPLEMENTED, which proves the dispatch tables reach the right row. When you
//            implement one, the test prints a NOTE: move it into cases[] with real expectations.
//
// Created by Claude Sonnet 5.5

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../decode.h"
#include "../util.h"

#define TEST_ADDR 0x10000u   // guest address each test word is placed at
#define MEM_SIZE  0x20000u   // size of the fake guest memory

// Which fields of a test case are compared. status, flags, gaddr and insn_sz are always checked.
enum {
    C_COND      = 1u << 0,  C_FAMILY   = 1u << 1,  C_OPCODE    = 1u << 2,  C_OPKIND = 1u << 3,
    C_DEST      = 1u << 4,  C_SRCN     = 1u << 5,  C_SRCM      = 1u << 6,
    C_SHFT_TYPE = 1u << 7,  C_SHFT_AMT = 1u << 8,  C_SHFT_REG  = 1u << 9,
    C_IMM       = 1u << 10, C_REGLIST  = 1u << 11,
};

struct tcase {
    uint32_t         word;
    const char      *text;       // GNU as syntax; or, when raw, a description
    int              raw;        // 1: the assembler cannot produce this word, so it is emitted as .word
    enum intr_status status;     // expected status (INTR_STATUS_OK = decoded successfully)
    const char      *name;       // expected intr->name, or NULL to skip
    uint32_t         flags;      // expected intr->flags, compared exactly
    unsigned         check;      // C_* bits: which of the fields below are compared
    uint32_t         cond, family, opcode, opkind;
    uint32_t         dest, srcn, srcm, shft_reg, shft_type, shft_amt, imm, reg_list;
};

struct pcase {
    uint32_t    word;
    const char *text;            // GNU as syntax
};

// Flag shorthands. An unconditional write to the PC also ends the run; a conditional one does not.
#define F_SET  INTR_FLAGS_SET_FLAGS
#define F_IMMC INTR_FLAGS_IMM_CARRY
#define F_WB   INTR_FLAGS_WRITEBACK
#define F_WPC  INTR_FLAGS_WRITE_PC
#define F_END  INTR_FLAGS_ENDS_RUN

// A successfully decoded data-processing instruction. Extra arguments are designated initializers
// for the fields named in `chk` (and optionally `.raw = 1`).
#define DP(w, txt, nm, opc, kind, cnd, fl, chk, ...)                                           \
    { .word = (w), .text = (txt), .name = (nm), .flags = (fl),                                 \
      .check = C_COND | C_FAMILY | C_OPCODE | C_OPKIND | (chk),                                \
      .cond = (cnd), .family = INTR_FAM_DATAPROC, .opcode = (opc), .opkind = (kind),           \
      __VA_ARGS__ }

// A successfully decoded load/store multiple instruction.
#define LSM(w, txt, nm, opc, cnd, fl, chk, ...)                                                \
    { .word = (w), .text = (txt), .name = (nm), .flags = (fl),                                 \
      .check = C_COND | C_FAMILY | C_OPCODE | (chk),                                           \
      .cond = (cnd), .family = INTR_FAM_LOADSTOREMULTI, .opcode = (opc),                       \
      __VA_ARGS__ }

// A word that must be rejected with a specific status.
#define ST(w, txt, st, nm, ...) { .word = (w), .text = (txt), .status = (st), .name = (nm), ##__VA_ARGS__ }

static const struct tcase cases[] = {
    // ---- MOV (immediate) A1 ----
    DP(0xE3A00001, "mov r0, #1",                   "MOV (immediate) A1", DATAPROC_MOV, OPKIND_IMM, 14, 0,           C_DEST | C_IMM, .dest = 0,  .imm = 0x1),
    DP(0xE3A00104, "mov r0, #1 via rotated encoding (4 ror 2)",
                                                   "MOV (immediate) A1", DATAPROC_MOV, OPKIND_IMM, 14, F_IMMC,      C_DEST | C_IMM, .dest = 0,  .imm = 0x1, .raw = 1),
    DP(0xE3A004FF, "mov r0, #0xff000000",          "MOV (immediate) A1", DATAPROC_MOV, OPKIND_IMM, 14, F_IMMC,      C_DEST | C_IMM, .dest = 0,  .imm = 0xFF000000),
    DP(0xE3A01FFF, "mov r1, #0x3fc",               "MOV (immediate) A1", DATAPROC_MOV, OPKIND_IMM, 14, F_IMMC,      C_DEST | C_IMM, .dest = 1,  .imm = 0x3FC),
    DP(0xE3B004FF, "movs r0, #0xff000000",         "MOV (immediate) A1", DATAPROC_MOV, OPKIND_IMM, 14, F_SET|F_IMMC, C_DEST | C_IMM, .dest = 0,  .imm = 0xFF000000),
    DP(0xE3B00000, "movs r0, #0",                  "MOV (immediate) A1", DATAPROC_MOV, OPKIND_IMM, 14, F_SET,       C_DEST | C_IMM, .dest = 0,  .imm = 0x0),
    DP(0x03A00001, "moveq r0, #1",                 "MOV (immediate) A1", DATAPROC_MOV, OPKIND_IMM,  0, 0,           C_DEST | C_IMM, .dest = 0,  .imm = 0x1),
    DP(0xE3A0F001, "mov pc, #1",                   "MOV (immediate) A1", DATAPROC_MOV, OPKIND_IMM, 14, F_WPC|F_END, C_DEST | C_IMM, .dest = 15, .imm = 0x1),
    ST(0xE3B0F000, "movs pc, #0", INTR_STATUS_UNIMPLEMENTED, "SUBS PC, LR and related instructions"),

    // ---- MOV (immediate) A2 (movw) ----
    DP(0xE3010234, "movw r0, #0x1234",             "MOV (immediate) A2", DATAPROC_MOV, OPKIND_IMM, 14, 0,           C_DEST | C_IMM, .dest = 0,  .imm = 0x1234),
    ST(0xE300F000, "movw pc, #0 (UNPREDICTABLE)", INTR_STATUS_UNPREDICTABLE, "MOV (immediate) A2", .raw = 1),

    // ---- MOV (register, ARM) ----
    DP(0xE1A00001, "mov r0, r1",                   "MOV (register, ARM)", DATAPROC_MOV, OPKIND_REG, 14, 0,           C_DEST | C_SRCM, .dest = 0,  .srcm = 1),
    DP(0xE1A0F00E, "mov pc, lr",                   "MOV (register, ARM)", DATAPROC_MOV, OPKIND_REG, 14, F_WPC|F_END, C_DEST | C_SRCM, .dest = 15, .srcm = 14),
    DP(0x11A0F00E, "movne pc, lr",                 "MOV (register, ARM)", DATAPROC_MOV, OPKIND_REG,  1, F_WPC,       C_DEST | C_SRCM, .dest = 15, .srcm = 14),

    // ---- AND (immediate) ----
    DP(0xE20100FF, "and r0, r1, #0xff",            "AND (immediate)", DATAPROC_AND, OPKIND_IMM, 14, 0,            C_DEST | C_SRCN | C_IMM, .dest = 0, .srcn = 1, .imm = 0xFF),
    DP(0xE2110CFF, "ands r0, r1, #0xff00",         "AND (immediate)", DATAPROC_AND, OPKIND_IMM, 14, F_SET|F_IMMC, C_DEST | C_SRCN | C_IMM, .dest = 0, .srcn = 1, .imm = 0xFF00),

    // ---- AND (register): the shift normalizations ----
    DP(0xE0010002, "and r0, r1, r2",               "AND (register)", DATAPROC_AND, OPKIND_REG, 14, 0,
       C_DEST | C_SRCN | C_SRCM | C_SHFT_TYPE | C_SHFT_AMT, .dest = 0, .srcn = 1, .srcm = 2, .shft_type = SHFT_LSL, .shft_amt = 0),
    DP(0xE0010182, "and r0, r1, r2, lsl #3",       "AND (register)", DATAPROC_AND, OPKIND_REG, 14, 0,
       C_DEST | C_SRCN | C_SRCM | C_SHFT_TYPE | C_SHFT_AMT, .dest = 0, .srcn = 1, .srcm = 2, .shft_type = SHFT_LSL, .shft_amt = 3),
    DP(0xE0010022, "and r0, r1, r2, lsr #32",      "AND (register)", DATAPROC_AND, OPKIND_REG, 14, 0,      // encoded as lsr #0
       C_DEST | C_SRCN | C_SRCM | C_SHFT_TYPE | C_SHFT_AMT, .dest = 0, .srcn = 1, .srcm = 2, .shft_type = SHFT_LSR, .shft_amt = 32),
    DP(0xE0010062, "and r0, r1, r2, rrx",          "AND (register)", DATAPROC_AND, OPKIND_REG, 14, 0,      // encoded as ror #0
       C_DEST | C_SRCN | C_SRCM | C_SHFT_TYPE | C_SHFT_AMT, .dest = 0, .srcn = 1, .srcm = 2, .shft_type = SHFT_RRX, .shft_amt = 1),

    // ---- AND (register-shifted register) ----
    DP(0xE0010312, "and r0, r1, r2, lsl r3",       "AND (register-shifted register)", DATAPROC_AND, OPKIND_REG_SHIFTED_REG, 14, 0,
       C_DEST | C_SRCN | C_SRCM | C_SHFT_REG | C_SHFT_TYPE, .dest = 0, .srcn = 1, .srcm = 2, .shft_reg = 3, .shft_type = SHFT_LSL),
    ST(0xE0010F12, "and r0, r1, r2, lsl pc (UNPREDICTABLE)", INTR_STATUS_UNPREDICTABLE, "AND (register-shifted register)", .raw = 1),
    ST(0xE011F002, "ands pc, r1, r2",             INTR_STATUS_UNIMPLEMENTED, "SUBS PC, LR and related instructions"),

    // ---- PUSH (A1): decodes to STMDB with base SP and writeback ----
    LSM(0xE92D4010, "push {r4, lr}",         "PUSH A1", LOADSTOREMULTI_STMDB, 14, F_WB, C_SRCN | C_REGLIST, .srcn = 13, .reg_list = 0x4010),
    LSM(0xE92D4070, "push {r4, r5, r6, lr}", "PUSH A1", LOADSTOREMULTI_STMDB, 14, F_WB, C_SRCN | C_REGLIST, .srcn = 13, .reg_list = 0x4070),
    LSM(0xE92D000F, "push {r0-r3}",          "PUSH A1", LOADSTOREMULTI_STMDB, 14, F_WB, C_SRCN | C_REGLIST, .srcn = 13, .reg_list = 0x000F),
    LSM(0x192D4010, "pushne {r4, lr}",       "PUSH A1", LOADSTOREMULTI_STMDB,  1, F_WB, C_SRCN | C_REGLIST, .srcn = 13, .reg_list = 0x4010),
    // Fewer than two registers: the manual sends A1 to the STMDB page, so these stay unimplemented for now.
    ST(0xE92D0001, "stmdb sp!, {r0}",              INTR_STATUS_UNIMPLEMENTED, "STMDB/STMFD", .raw = 1),
    ST(0xE92D0000, "stmdb sp!, {} (empty list)",   INTR_STATUS_UNIMPLEMENTED, "STMDB/STMFD", .raw = 1),
    // Not PUSH A1: another base register, and the single-register A2 form (str with pre-index).
    ST(0xE9200006, "stmdb r0!, {r1, r2}",          INTR_STATUS_UNIMPLEMENTED, "STMDB (STMFD)"),
    ST(0xE52D4004, "str r4, [sp, #-4]!",           INTR_STATUS_UNIMPLEMENTED, NULL),

    // ---- Unconditional space: the 1111 in the cond field must become "always" (14) ----
    { .word = 0xFA000000, .text = "blx .+8", .status = INTR_STATUS_UNIMPLEMENTED,
      .check = C_COND, .cond = 14 },
};

static const struct pcase pending[] = {
    { 0xE2800004, "add r0, r0, #4" },
    { 0xEA000000, "b .+8" },
    { 0xEB000001, "bl .+12" },
    { 0x1A000000, "bne .+8" },
    { 0xE0810002, "add r0, r1, r2" },
    { 0xE1500001, "cmp r0, r1" },
    { 0xE1A00FA1, "lsr r0, r1, #31" },
    { 0xE1B00061, "rrxs r0, r1" },
    { 0xE1A00110, "lsl r0, r0, r1" },
    { 0xE12FFF1E, "bx lr" },
    { 0xE12FFF33, "blx r3" },
    { 0xE16F0F11, "clz r0, r1" },
    { 0xE0000291, "mul r0, r1, r2" },
    { 0xE0203291, "mla r0, r1, r2, r3" },
    { 0xE0810392, "umull r0, r1, r2, r3" },
    { 0xE0910392, "umulls r0, r1, r2, r3" },
    { 0xE0C10392, "smull r0, r1, r2, r3" },
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

// Decode the instruction at `addr` into `out`, which decode() expects to be zeroed.
static struct intr *decode_at(struct mm *mm, gaddr_t addr, uint8_t thumb, struct intr *out) {
    memset(out, 0, sizeof *out);
    return decode(mm, to_gmeta(addr, thumb), out, NULL);
}

static void place_word(uint8_t *mem, gaddr_t addr, uint32_t word) {
    memcpy(mem + addr, &word, sizeof word);   // host is little-endian, like ARM
}

static int check_case(const struct tcase *t, const struct intr *r) {
    int bad = 0;
#define EXPECT(what, got, want)                                                              \
    do {                                                                                     \
        if ((uint32_t)(got) != (uint32_t)(want)) {                                           \
            printf("FAIL %08X  %-36s %s: want 0x%X, got 0x%X\n", (unsigned)t->word, t->text, \
                   what, (unsigned)(want), (unsigned)(got));                                 \
            bad = 1;                                                                         \
        }                                                                                    \
    } while (0)

    EXPECT("status",  r->status,  t->status);
    EXPECT("flags",   r->flags,   t->flags);
    EXPECT("gaddr",   r->gaddr,   TEST_ADDR);
    EXPECT("insn_sz", r->insn_sz, 4);
    if (t->check & C_COND)      EXPECT("condition", r->condition, t->cond);
    if (t->check & C_FAMILY)    EXPECT("family",    r->family,    t->family);
    if (t->check & C_OPCODE)    EXPECT("opcode",    r->opcode,    t->opcode);
    if (t->check & C_OPKIND)    EXPECT("opkind",    r->opkind,    t->opkind);
    if (t->check & C_DEST)      EXPECT("dest_reg",  r->dest_reg,  t->dest);
    if (t->check & C_SRCN)      EXPECT("srcn_reg",  r->srcn_reg,  t->srcn);
    if (t->check & C_SRCM)      EXPECT("srcm_reg",  r->srcm_reg,  t->srcm);
    if (t->check & C_SHFT_TYPE) EXPECT("shft_type", r->shft_type, t->shft_type);
    if (t->check & C_SHFT_AMT)  EXPECT("shft_amt",  r->shft_amt,  t->shft_amt);
    if (t->check & C_SHFT_REG)  EXPECT("shft_reg",  r->shft_reg,  t->shft_reg);
    if (t->check & C_IMM)       EXPECT("imm",       r->imm,       t->imm);
    if (t->check & C_REGLIST)   EXPECT("reg_list",  r->reg_list,  t->reg_list);

    if (t->name && strcmp(r->name, t->name) != 0) {
        printf("FAIL %08X  %-36s name: want \"%s\", got \"%s\"\n",
               (unsigned)t->word, t->text, t->name, r->name);
        bad = 1;
    }
#undef EXPECT
    return bad;
}

// Cases that are about the address or mode rather than the instruction word.
static int check_special(struct mm *mm, uint8_t *mem) {
    int bad = 0;
    struct intr r;

#define CHECK(cond, ...)                                  \
    do { if (!(cond)) { printf("FAIL " __VA_ARGS__); printf("\n"); bad++; } } while (0)

    // The last whole word in guest memory decodes normally; the next aligned address is a runtime
    // error. (Odd addresses can't be tested here: bit 0 of a gmeta is the Thumb flag.)
    place_word(mem, MEM_SIZE - 4, 0xE3A00001);
    decode_at(mm, MEM_SIZE - 4, 0, &r);
    CHECK(!(r.flags & INTR_FLAGS_RUNTIME_ERROR) && r.status == INTR_STATUS_OK,
          "address MEM_SIZE-4 should decode normally (flags 0x%X, status %d)", (unsigned)r.flags, r.status);

    // Expect two "out of guest memory range" warnings on stderr from the next two calls.
    decode_at(mm, MEM_SIZE, 0, &r);
    CHECK(r.flags & INTR_FLAGS_RUNTIME_ERROR, "address MEM_SIZE should set RUNTIME_ERROR");
    decode_at(mm, 0xFFFFFFFCu, 0, &r);
    CHECK(r.flags & INTR_FLAGS_RUNTIME_ERROR, "address 0xFFFFFFFC should set RUNTIME_ERROR");

    // Thumb is not decoded yet: the stub must mark the mode and report UNIMPLEMENTED.
    place_word(mem, TEST_ADDR, 0xE3A00001);
    decode_at(mm, TEST_ADDR, 1, &r);
    CHECK(r.status == INTR_STATUS_UNIMPLEMENTED && (r.flags & INTR_FLAGS_THUMB),
          "thumb stub: want UNIMPLEMENTED with THUMB flag (status %d, flags 0x%X)", r.status, (unsigned)r.flags);
#undef CHECK
    return bad;
}

// Print an assembly file with every test instruction. Each line ends with "@ <expected encoding>".
static void emit_asm(void) {
    printf("@ Generated by test_decode --emit-asm. Do not edit.\n");
    printf("@ Every instruction line ends with its expected encoding for tests/check_words.sh.\n");
    printf("        .syntax unified\n        .arch   armv7-a\n        .arm\n        .text\n\n");
    for (size_t i = 0; i < COUNT(cases); i++) {
        const struct tcase *t = &cases[i];
        if (t->raw) printf("        .word   0x%08x%-18s@ %08x   %s\n", t->word, "", t->word, t->text);
        else        printf("        %-32s@ %08x\n", t->text, t->word);
    }
    printf("\n@ ---- pending: valid, not decoded yet ----\n");
    for (size_t i = 0; i < COUNT(pending); i++)
        printf("        %-32s@ %08x\n", pending[i].text, pending[i].word);
}

int main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "--emit-asm") == 0) { emit_asm(); return 0; }

    static uint8_t mem[MEM_SIZE];
    struct mm mm;
    memset(&mm, 0, sizeof mm);
    mm.base = mem;
    mm.size = MEM_SIZE;

    int failed = 0, passed = 0, promoted = 0;
    struct intr r;

    for (size_t i = 0; i < COUNT(cases); i++) {
        place_word(mem, TEST_ADDR, cases[i].word);
        decode_at(&mm, TEST_ADDR, 0, &r);
        if (check_case(&cases[i], &r)) failed++; else passed++;
    }

    for (size_t i = 0; i < COUNT(pending); i++) {
        const struct pcase *p = &pending[i];
        place_word(mem, TEST_ADDR, p->word);
        decode_at(&mm, TEST_ADDR, 0, &r);
        if (r.status == INTR_STATUS_UNIMPLEMENTED) {
            passed++;
        } else if (r.status == INTR_STATUS_OK) {
            printf("NOTE %08X  %-36s now decodes as \"%s\": move it into cases[]\n",
                   (unsigned)p->word, p->text, r.name);
            promoted++; passed++;
        } else {
            printf("FAIL %08X  %-36s expected UNIMPLEMENTED, got status %d (\"%s\"): check the A5 tables\n",
                   (unsigned)p->word, p->text, r.status, r.name);
            failed++;
        }
    }

    int special_failures = check_special(&mm, mem);
    failed += special_failures;

    printf("%d passed, %d failed (%zu implemented, %zu pending, %d now implemented, special checks %s)\n",
           passed, failed, COUNT(cases), COUNT(pending), promoted, special_failures ? "FAILED" : "ok");
    return failed ? 1 : 0;
}
