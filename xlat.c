#include <sys/mman.h>
#include "util.h"
#include "encode.h"
#include "x86.h"
#include "rt.h"

static struct xlat *xlat_init(struct elf *elf, struct hargs *hargs __attribute__((unused))) {
    struct xlat *xlat = calloc(1, sizeof(struct xlat));
    if (!xlat) fatal("Out of memory");

    gaddr_t code_lo = ~(gaddr_t)0;
    gaddr_t code_hi = 0;
    size_t code_bytes = 0;
    for (size_t i = 0; i < elf->ncode; i++) {
        if (elf->code[i].start < code_lo) code_lo = elf->code[i].start;
        if (elf->code[i].end > code_hi) code_hi = elf->code[i].end;
        code_bytes += elf->code[i].end - elf->code[i].start;
    }
    if (code_lo % MIN_INSTR_SIZE) code_lo -= code_lo % MIN_INSTR_SIZE;
    if (code_hi % MIN_INSTR_SIZE) code_hi += MIN_INSTR_SIZE - (code_hi % MIN_INSTR_SIZE);

    xlat->nmap = (code_hi - code_lo + KUSER_SIZE) / MIN_INSTR_SIZE;
    xlat->amap = calloc(xlat->nmap, sizeof(*xlat->amap));
    if (!xlat->amap) fatal("Out of memory");

    xlat->code_lo = code_lo;
    xlat->code_hi = code_hi;

    xlat->xbuf_sz = code_bytes * XBUF_FACTOR;
    if (xlat->xbuf_sz < XBUF_MIN) xlat->xbuf_sz = XBUF_MIN;
    xlat->xbuf = mmap(NULL, xlat->xbuf_sz, PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (xlat->xbuf == MAP_FAILED) fatal("Failed to allocate translation buffer (%zu bytes)", xlat->xbuf_sz);

    xlat->todo_cap = 1024;
    xlat->todo = malloc(xlat->todo_cap * sizeof(*xlat->todo));
    if (!xlat->todo) fatal("Out of memory");

    return xlat;
}

int xlat_in_range(struct xlat *xlat, gaddr_t gaddr) {
    return (gaddr >= xlat->code_lo && gaddr < xlat->code_hi) || gaddr >= -KUSER_SIZE;
}

static void xlat_add_amap(struct xlat *xlat, gaddr_t gaddr, byte *haddr) {
    size_t idx = 0;
    if (gaddr >= xlat->code_lo && gaddr < xlat->code_hi) idx = (gaddr + KUSER_SIZE - xlat->code_lo) / MIN_INSTR_SIZE;
    else if (gaddr >= -KUSER_SIZE)                       idx = (gaddr + KUSER_SIZE) / MIN_INSTR_SIZE;
    else fatal("Address 0x%08x out of translation range", gaddr);
    xlat->amap[idx] = haddr;
}

void xlat_get_amap(struct xlat *xlat, gaddr_t gaddr, byte **haddr) {
    size_t idx = 0;
    if (gaddr >= xlat->code_lo && gaddr < xlat->code_hi) idx = (gaddr + KUSER_SIZE - xlat->code_lo) / MIN_INSTR_SIZE;
    else if (gaddr >= -KUSER_SIZE)                       idx = (gaddr + KUSER_SIZE) / MIN_INSTR_SIZE;
    else fatal("Address 0x%08x out of translation range", gaddr);
    *haddr = xlat->amap[idx];
}

void xlat_add_todo(struct xlat *xlat, gmeta_t gmeta) {
    if (!xlat_in_range(xlat, gaddr_of(gmeta))) {
        warning("Ignoring translation target 0x%08x outside the code range", gaddr_of(gmeta));
        return;
    }
    if (xlat->ntodo == xlat->todo_cap) {
        xlat->todo_cap *= 2;
        xlat->todo = realloc(xlat->todo, xlat->todo_cap * sizeof(*xlat->todo));
        if (!xlat->todo) fatal("Out of memory");
    }
    xlat->todo[xlat->ntodo] = gmeta;
    xlat->ntodo++;
}

static int xlat_get_todo(struct xlat *xlat, gmeta_t *gmeta) {
    if (xlat->ntodo == 0) return 0;
    *gmeta = xlat->todo[--xlat->ntodo];
    return 1;
}

void xlat_run(struct mm *mm, struct elf *elf, struct cpu *cpu, struct xlat *xlat, gmeta_t gmeta, struct hargs *hargs) {
    gaddr_t literal = ~(gaddr_t)0;
    for (size_t i = 0; i < elf->ndata; i++)
        if (elf->data[i] > gaddr_of(gmeta) && elf->data[i] < literal)
            literal = elf->data[i];

    for (;;) {
        struct intr intr = {0};

        byte *haddr = NULL;
        xlat_get_amap(xlat, gaddr_of(gmeta), &haddr);
        if (haddr) {
            if (hargs->flags & HARGS_DEBUG) {
                debug_color(COLOR_GREEN);
                debug("Successfully translated run (gaddr=0x%08x haddr=0x%08x already translated)", gaddr_of(gmeta), (uint32_t)haddr);
                debug_color(COLOR_DEFAULT);
            }
            x86_next_insn(0, "B (custom) jump to already translated instruction");
            encode_jump_haddr(xlat, haddr);
            break;
        }

        if (gaddr_of(gmeta) == literal) {
            if (hargs->flags & HARGS_DEBUG) {
                debug_color(COLOR_GREEN);
                debug("Run ended at literal pool (gaddr=0x%08x haddr=0x%08x)", gaddr_of(gmeta), (uint32_t)(xlat->xbuf + xlat->xbuf_used));
                debug_color(COLOR_DEFAULT);
            }
            break;
        }

        xlat_add_amap(xlat, gaddr_of(gmeta), xlat->xbuf + xlat->xbuf_used);
        decode(mm, gmeta, &intr, hargs);
        xlat->debug.ninsn_total++;

        char buf[intr.insn_sz * 3 + 1];
        switch (intr.status) {
        case INTR_STATUS_OK:
            if (hargs->flags & HARGS_DEBUG) debug("Translated instruction: gmeta=0x%08x, haddr=0x%08x, insn='%s', name='%s'", gmeta, (uint32_t)(xlat->xbuf + xlat->xbuf_used), format_bytes(buf, mm->base + gaddr_of(gmeta), intr.insn_sz), intr.name);
            xlat->debug.ninsn_translated++;
            break;
        case INTR_STATUS_UNIMPLEMENTED:
            warning("Unimplemented instruction: gmeta=0x%08x, haddr=0x%08x, insn='%s', name='%s'", gmeta, (uint32_t)(xlat->xbuf + xlat->xbuf_used), format_bytes(buf, mm->base + gaddr_of(gmeta), intr.insn_sz), intr.name);
            xlat->debug.ninsn_unimplemented++;
            break;
        case INTR_STATUS_UNKNOWN:
            warning("Unknown instruction: gmeta=0x%08x, haddr=0x%08x, insn='%s', name='%s'", gmeta, (uint32_t)(xlat->xbuf + xlat->xbuf_used), format_bytes(buf, mm->base + gaddr_of(gmeta), intr.insn_sz), intr.name);
            xlat->debug.ninsn_unknown++;
            break;
        case INTR_STATUS_UNDEFINED:
            warning("Undefined instruction: gmeta=0x%08x, haddr=0x%08x, insn='%s', name='%s'", gmeta, (uint32_t)(xlat->xbuf + xlat->xbuf_used), format_bytes(buf, mm->base + gaddr_of(gmeta), intr.insn_sz), intr.name);
            xlat->debug.ninsn_undefined++;
            break;
        case INTR_STATUS_UNPREDICTABLE:
            warning("Unpredictable instruction: gmeta=0x%08x, haddr=0x%08x, insn='%s', name='%s'", gmeta, (uint32_t)(xlat->xbuf + xlat->xbuf_used), format_bytes(buf, mm->base + gaddr_of(gmeta), intr.insn_sz), intr.name);
            xlat->debug.ninsn_unpredictable++;
            break;
        case INTR_STATUS_IMPOSSIBLE:
            warning("Impossible instruction: gmeta=0x%08x, haddr=0x%08x, insn='%s', name='%s'", gmeta, (uint32_t)(xlat->xbuf + xlat->xbuf_used), format_bytes(buf, mm->base + gaddr_of(gmeta), intr.insn_sz), intr.name);
            xlat->debug.ninsn_impossible++;
            break;
        case INTR_STATUS_ERROR:
            // warning is printed by the decoder
            xlat->debug.ninsn_error++;
            break;
        }

        if (intr.status == INTR_STATUS_OK) x86_next_insn(intr.gaddr, intr.name);
        else x86_next_insn(0, "runtime trap");
        encode(xlat, &intr, mm, cpu, hargs);

        gmeta += intr.insn_sz;
        if (intr.flags & INTR_FLAGS_ENDS_RUN || intr.status != INTR_STATUS_OK) {
            if (hargs->flags & HARGS_DEBUG && intr.status == INTR_STATUS_OK) {
                debug_color(COLOR_GREEN);
                debug("Successfully translated run");
                debug_color(COLOR_DEFAULT);
            };
            break;
        }

        if (!xlat_in_range(xlat, gaddr_of(gmeta))) {
            if (hargs->flags & HARGS_DEBUG) debug("Run reached the end of the code range at gaddr 0x%08x", gaddr_of(gmeta));
            break;
        }
    }
}

static void xlat_all(struct mm *mm, struct elf *elf, struct cpu *cpu, struct xlat *xlat, struct hargs *hargs) {
    xlat_add_todo(xlat, elf->entry);

    if (!(hargs->flags & HARGS_LAZY)) {
        for (size_t i = 0; i < elf->nregions; i++) xlat_add_todo(xlat, elf->regions[i]);
        for (size_t i = 0; i < elf->nfuncs; i++) xlat_add_todo(xlat, elf->funcs[i]);
    }

    x86_init(mm, cpu, xlat, hargs);
    rt_init(mm, elf, cpu, xlat, hargs);

    gmeta_t todo;
    while (xlat_get_todo(xlat, &todo)) {

        byte *haddr;
        xlat_get_amap(xlat, gaddr_of(todo), &haddr);
        if (haddr) {
            xlat->debug.ninsn_skipped++;
            continue;
        }

        if (hargs->flags & HARGS_DEBUG) {
            if (todo == elf->entry)
            {
                debug_color(COLOR_MAGENTA);
                debug("TRANSLATING PROGRAM ENTRY POINT");
                debug_color(COLOR_DEFAULT);
            }
        }

        xlat_run(mm, elf, cpu, xlat, todo, hargs);
    }

    x86_close();

    if (hargs->flags & HARGS_DEBUG) {
        debug("Translation complete:");
        debug("  Instructions translated: %zu", xlat->debug.ninsn_translated);
        debug("  Instructions unimplemented: %zu", xlat->debug.ninsn_unimplemented);
        debug("  Instructions unknown: %zu", xlat->debug.ninsn_unknown);
        debug("  Instructions undefined: %zu", xlat->debug.ninsn_undefined);
        debug("  Instructions unpredictable: %zu", xlat->debug.ninsn_unpredictable);
        debug("  Instructions impossible: %zu", xlat->debug.ninsn_impossible);
        debug("  Instructions error: %zu", xlat->debug.ninsn_error);
        debug("  Instructions total: %zu", xlat->debug.ninsn_total);
        debug("  Instructions skipped: %zu", xlat->debug.ninsn_skipped);
    }
}

__attribute__((noreturn))
void xlat_execute(struct mm *mm, struct elf *elf, struct cpu *cpu, struct xlat *xlat, struct hargs *hargs) {
    byte *entry = NULL;
    xlat_get_amap(xlat, elf->entry, &entry);
    if (!entry) fatal("Failed to find translated entry point for gaddr=0x%08x", elf->entry);
    if (hargs->flags & HARGS_DEBUG) debug("Executing translated program at gaddr=0x%08x, haddr=%p", elf->entry, entry);
    if (mprotect(mm->mbuf, mm->size, PROT_READ | PROT_WRITE) != 0) fatal("Failed to set READ/WRITE for guest memory");
    if (mprotect(mm->base, NULL_GUARD, PROT_NONE) != 0) fatal("Failed to protect null guard page");
    if (mprotect(xlat->xbuf, xlat->xbuf_sz, PROT_READ | PROT_EXEC) != 0) fatal("Failed to set READ/EXEC for x86 buffer");

#ifdef __arm__

    register void *r_cpu   __asm__("r4") = cpu;    /* force &cpu into r4   */
    register void *r_entry __asm__("r5") = entry;  /* force entry into r5  */
    __asm__ volatile(
        "mov  ip, sp\n\t"
        "bic  ip, ip, #15\n\t"                     /* align the host stack */
        "mov  sp, ip\n\t"
        "bx   %1"                                  /* never returns        */
        :
        : "r"(r_cpu), "r"(r_entry)
        : "ip", "memory");
    __builtin_unreachable();

#else

    __asm__ volatile(
        "andl $-16, %%esp\n\t"     /* align the host stack */
        "jmp  *%%eax"              /* never returns        */
        :
        : "b"(cpu),                /* force &cpu into ebx  */
          "a"(entry)               /* force entry into eax */
        : "memory");
    __builtin_unreachable();

#endif
}

void xlat_program(struct mm *mm, struct elf *elf, struct cpu *cpu, struct hargs *hargs) {
    struct xlat *xlat = xlat_init(elf, hargs);
    xlat_all(mm, elf, cpu, xlat, hargs);

    if (hargs->flags & HARGS_DEBUG) {
        debug("Important host addresses:");
        debug("  - &cpu->reg[0] : 0x%08x", (uint32_t)&cpu->reg[0]);
        debug("  - &cpu->apsr_n : 0x%08x", (uint32_t)&cpu->apsr_n);
        debug("  - mm->mbuf     : 0x%08x", (uint32_t)mm->mbuf);
        debug("  - mm->base     : 0x%08x", (uint32_t)mm->base);
        debug("  - mm limit     : 0x%08x", (uint32_t)mm->mbuf + mm->size);
        debug("  - xlat->xbuf   : 0x%08x", (uint32_t)xlat->xbuf);
        debug("  - xlat limit   : 0x%08x", (uint32_t)xlat->xbuf + xlat->xbuf_used);
        debug("  - rt_get_amap  : 0x%08x", (uint32_t)rt_get_amap);
        debug("  - rt_shift     : 0x%08x", (uint32_t)rt_shift);
        debug("  - rt_trap      : 0x%08x", (uint32_t)rt_trap);
        debug("  - rt_syscall   : 0x%08x", (uint32_t)rt_syscall);
        debug("  - rt_undefined : 0x%08x", (uint32_t)rt_undefined);
        debug("  - rt_dmb       : 0x%08x", (uint32_t)rt_dmb);
    }

    xlat_execute(mm, elf, cpu, xlat, hargs);
}

/* S. D. G. */
