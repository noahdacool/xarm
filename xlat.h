#pragma once
#include "proc.h"

#define MIN_INSTR_SIZE 2
#define XBUF_FACTOR 32
#define XBUF_MIN (1u << 20) // 1 MB

struct fixaddr {
    haddr_t *fixup_site;
    gaddr_t target_gaddr;
};

struct xlat {
    byte *xbuf;
    size_t xbuf_sz;
    size_t xbuf_used;

    gaddr_t code_lo;
    gaddr_t code_hi;

    byte **amap;
    size_t nmap;

    gmeta_t *todo;
    size_t ntodo;
    size_t todo_cap;

    struct fixaddr *fixup;
    size_t nfixup;
    size_t fixup_cap;

    struct debug_xlat {
        size_t ninsn_translated;
        size_t ninsn_unimplemented;
        size_t ninsn_unknown;
        size_t ninsn_undefined;
        size_t ninsn_unpredictable;
        size_t ninsn_impossible;
        size_t ninsn_error;
        size_t ninsn_total;
        size_t ninsn_skipped;
    } debug;
};

void xlat_program(struct mm *mm, struct elf *elf, struct cpu *cpu, struct hargs *hargs);
int xlat_in_range(struct xlat *xlat, gaddr_t gaddr);
void xlat_get_amap(struct xlat *xlat, gaddr_t gaddr, byte **haddr);
void xlat_add_todo(struct xlat *xlat, gmeta_t gmeta);
void xlat_add_fixup(struct xlat *xlat, haddr_t *fixup_site, gaddr_t target_gaddr);
void xlat_run(struct mm *mm, struct cpu *cpu, struct xlat *xlat, gmeta_t gmeta, struct hargs *hargs);
