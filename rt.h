#pragma once
#include <stdint.h>

uint32_t rt_shift(uint32_t value, uint32_t type, uint32_t amt, uint32_t *carry);
// remember to take amt & 0xFF

void rt_trap(uint32_t gaddr, uint32_t status, const char *name);
