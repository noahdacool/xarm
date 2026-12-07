#include <sys/mman.h>
#include "rt.h"
#include "util.h"
#include "sys.h"
#include "x86.h"

struct mm *rt_mm;
struct elf *rt_elf;
struct cpu *rt_cpu;
struct xlat *rt_xlat;
struct hargs *rt_hargs;

void rt_init(struct mm *mm, struct elf *elf, struct cpu *cpu, struct xlat *xlat, struct hargs *hargs) {
    rt_mm = mm;
    rt_elf = elf;
    rt_cpu = cpu;
    rt_xlat = xlat;
    rt_hargs = hargs;
    sys_init(mm, cpu, hargs);
}

byte *rt_get_amap(gaddr_t gaddr) {
    if (!xlat_in_range(rt_xlat, gaddr) && gaddr < rt_mm->stack_limit && gaddr >= rt_mm->mmap_next) {
        return rt_mm->base + gaddr;
    }
    byte *haddr = NULL;
    xlat_get_amap(rt_xlat, gaddr, &haddr);
    if (!haddr) {
        if (!xlat_in_range(rt_xlat, gaddr)) fatal("Runtime jump to out-of-range haddr=0x%08x, gaddr=0x%08x", (uint32_t)haddr, gaddr);
        haddr = rt_xlat->xbuf + rt_xlat->xbuf_used;
        if (mprotect(rt_xlat->xbuf, rt_xlat->xbuf_sz, PROT_WRITE) != 0) fatal("Failed to set WRITE for x86 buffer (runtime)");
        x86_open();
        xlat_run(rt_mm, rt_elf, rt_cpu, rt_xlat, gaddr, rt_hargs);
        x86_close();
        if (mprotect(rt_xlat->xbuf, rt_xlat->xbuf_sz, PROT_READ | PROT_EXEC) != 0) fatal("Failed to set READ/EXEC for x86 buffer (runtime)");
    }
    return haddr;
}

// Manual A8.4.3 - Shift_C
uint32_t rt_shift(uint32_t value, uint32_t type, uint32_t amt, uint32_t *carry) {
    uint32_t carry_in = *carry & 1;
    uint32_t carry_out = carry_in;
    uint32_t result = value;
    amt &= 0xFF;

    switch (type) {
    case SHFT_LSL:
        if (amt == 0) break;
        else if (amt < 32) {
            carry_out = (value >> (32 - amt)) & 1;
            result = value << amt;
        }
        else if (amt == 32) {
            carry_out = value & 1;
            result = 0;
        }
        else {
            carry_out = 0;
            result = 0;
        }
        break;
    case SHFT_LSR:
        if (amt == 0) break;
        else if (amt < 32) {
            carry_out = (value >> (amt - 1)) & 1;
            result = value >> amt;
        }
        else if (amt == 32) {
            carry_out = value >> 31;
            result = 0;
        }
        else {
            carry_out = 0;
            result = 0;
        }
        break;
    case SHFT_ASR:
        if (amt == 0) break;
        else if (amt < 32) {
            carry_out = (value >> (amt - 1)) & 1;
            result = (uint32_t)((int32_t)value >> amt);
        }
        else {
            carry_out = value >> 31;
            result = (uint32_t)((int32_t)value >> 31);
        }
        break;
    case SHFT_ROR:
        if (amt == 0) break;
        else {
            uint32_t n = amt & 31;
            result = n ? (value >> n) | (value << (32 - n)) : value;
            carry_out = result >> 31;
        }
        break;
    case SHFT_RRX:
        carry_out = value & 1;
        result = (value >> 1) | (carry_in << 31);
        break;
    default:
        fatal("Invalid shift type %u", type);
        break;
    }

    *carry = carry_out;
    return result;
}

void rt_trap(gaddr_t gaddr, enum intr_status status, const char *name) {
    fatal("Runtime trap: gaddr=0x%08x, status=%u, name='%s'", gaddr, status, name);
}

int32_t rt_syscall() {
    return sys_handler();
}

void rt_undefined(uint32_t imm32) {
    warning("Skipping ARM UDF %d instruction", imm32);
}

void rt_dmb(uint32_t option) {
    warning("Skipping ARM DMB %d instruction", option);
}

/* S. D. G. */
