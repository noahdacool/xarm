#pragma once
#include "mm.h"
#include "proc.h"

#define SYS_ARM_EXIT                1
#define SYS_ARM_READ                3
#define SYS_ARM_WRITE               4
#define SYS_ARM_CLOSE               6
#define SYS_ARM_BRK                 45
#define SYS_ARM_IOCTL               54
#define SYS_ARM_MUNMAP              91
#define SYS_ARM_MPROTECT            125
#define SYS_ARM__LLSEEK             140
#define SYS_ARM_WRITEV              146
#define SYS_ARM_UGETRLIMIT          191
#define SYS_ARM_MMAP2               192
#define SYS_ARM_GETUID32            199
#define SYS_ARM_GETGID32            200
#define SYS_ARM_GETEUID32           201
#define SYS_ARM_GETEGID32           202
#define SYS_ARM_EXITGROUP           248
#define SYS_ARM_SETTIDADDRESS       256
#define SYS_ARM_CLOCKGETTIME        263
#define SYS_ARM_OPENAT              322
#define SYS_ARM_FSTATAT64           327
#define SYS_ARM_READLINKAT          332
#define SYS_ARM_SETROBUSTLIST       338
#define SYS_ARM_GETRANDOM           384
#define SYS_ARM_STATX               397
#define SYS_ARM_RSEQ                398
#define SYS_ARM_CLOCKGETTIME64      403
#define SYS_ARM_SETTLS              983045

#define SYS_UIO_MAXIOV 1024

void sys_init(struct mm *mm, struct cpu *cpu, struct hargs *hargs);
int sys_handler();

/* S. D. G. */
