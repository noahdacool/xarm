#pragma once
#include "decode.h"
#include "xlat.h"

void encode(struct xlat *xlat, struct intr *intr, struct mm *mm, struct cpu *cpu, struct hargs *hargs);
