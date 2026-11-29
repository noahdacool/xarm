#pragma once
#include "xlat.h"
#include "decode.h"

void x86_emit_code(struct xlat *xlat, struct intr *intr, struct cpu *cpu, struct hargs *hargs);
