#pragma once
#include "decode.h"
#include "xlat.h"

void encode_jump_haddr(struct xlat *xlat, byte *target);
void encode(struct xlat *xlat, struct intr *intr, struct mm *mm, struct cpu *cpu, struct hargs *hargs);

/* S. D. G. */
