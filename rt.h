#pragma once
#include "decode.h"
#include "xlat.h"

byte *rt_get_amap(struct xlat *xlat, gaddr_t gaddr);

uint32_t rt_shift(uint32_t value, uint32_t type, uint32_t amt, uint32_t *carry);

void rt_trap(gaddr_t gaddr, enum intr_status status, const char *name);
