#pragma once
#include <stdint.h>

typedef uint8_t byte;
typedef uint32_t gaddr_t; // guest address
typedef uint32_t gmeta_t; // guest address with metadata (i.e., thumb bit)
typedef uint32_t haddr_t; // host address
typedef char Elf32_Str;

#define HARGS_DEBUG (1u << 0)
#define HARGS_LAZY  (1u << 1)

struct hargs {
    const char *path;
    const char *asm_path; // -a: x86 assembly listing output (NULL = disabled)
    uint32_t flags;
    int gargc;
    char **gargv;
};

/* S. D. G. */
