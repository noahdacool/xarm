#pragma once
#include "types.h"
#include <stdlib.h>

__attribute__((format(printf, 1, 2)))
void fatal(const char *format, ...);

__attribute__((format(printf, 1, 2)))
void warning(const char *format, ...);

__attribute__((format(printf, 1, 2)))
void debug(const char *format, ...);

enum color {
    COLOR_DEFAULT,
    COLOR_RED,
    COLOR_GREEN,
    COLOR_YELLOW,
    COLOR_BLUE,
    COLOR_MAGENTA,
    COLOR_CYAN,
};

void debug_color(enum color color);

const char *format_bytes(char *buf, const byte *data, size_t nbytes);

#define MEM "[0x%08x]"

gaddr_t gaddr_of(gmeta_t gmeta);
uint8_t ga_thumb(gmeta_t gmeta);
gmeta_t to_gmeta(gaddr_t gaddr, uint8_t thumb);

uint32_t bit(uint32_t word, int n);
uint32_t bits(uint32_t word, int hi, int lo);
