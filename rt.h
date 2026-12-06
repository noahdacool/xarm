#pragma once
#include "decode.h"
#include "xlat.h"

void rt_init(struct mm *mm, struct cpu *cpu, struct xlat *xlat, struct hargs *hargs);

byte *rt_get_amap(gaddr_t gaddr);

uint32_t rt_shift(uint32_t value, uint32_t type, uint32_t amt, uint32_t *carry);

void rt_trap(gaddr_t gaddr, enum intr_status status, const char *name);

const char *rt_syscall_name(uint32_t syscall_num);

int32_t rt_syscall();
void rt_undefined(uint32_t imm32);
void rt_dmb(uint32_t option);

#define SYS_ARM_EXIT                1
#define SYS_ARM_IOCTL               54
#define SYS_ARM_WRITEV              146
#define SYS_ARM_EXITGROUP           248
#define SYS_ARM_SETTIDADDRESS       256
#define SYS_ARM_SETTLS              983045
