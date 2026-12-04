#include "rt.h"
#include "util.h"

byte *rt_get_amap(struct xlat *xlat, gaddr_t gaddr) {
    byte *haddr = NULL;
    xlat_get_amap(xlat, gaddr, &haddr);
    if (!haddr) fatal("Runtime jump to untranslated haddr=0x%08x, gaddr=0x%08x", (uint32_t)haddr, gaddr);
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
