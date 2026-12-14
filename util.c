#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "util.h"

void fatal(const char *format, ...) {
    fprintf(stderr, "\033[0;31m");
    char buf[512];
    snprintf(buf, sizeof(buf), "[FATAL] %s\n", format);
    va_list args;
    va_start(args, format);
    vfprintf(stderr, buf, args);
    va_end(args);
    fprintf(stderr, "\033[0m");
    exit(1);
}

void warning(const char *format, ...) {
    fprintf(stderr, "\033[0;33m");
    char buf[512];
    snprintf(buf, sizeof(buf), "[WARNING] %s\n", format);
    va_list args;
    va_start(args, format);
    vfprintf(stderr, buf, args);
    va_end(args);
    fprintf(stderr, "\033[0m");
}

void debug(const char *format, ...) {
    char buf[512];
    snprintf(buf, sizeof(buf), "[DEBUG] %s\n", format);
    va_list args;
    va_start(args, format);
    vfprintf(stdout, buf, args);
    va_end(args);
}

void debug_color(enum color color) {
    switch (color) {
    case COLOR_DEFAULT: printf("\033[0m"); break;
    case COLOR_RED:     printf("\033[0;31m"); break;
    case COLOR_GREEN:   printf("\033[0;32m"); break;
    case COLOR_YELLOW:  printf("\033[0;33m"); break;
    case COLOR_BLUE:    printf("\033[0;34m"); break;
    case COLOR_MAGENTA: printf("\033[0;35m"); break;
    case COLOR_CYAN:    printf("\033[0;36m"); break;
    }
}

const char *format_bytes(char *buf, const byte *data, size_t nbytes) {
    for (size_t i = 0; i < nbytes; i++) sprintf(buf + i * 3, "%02x ", data[i]);
    buf[nbytes * 3 - 1] = '\0'; // replace trailing space with null terminator
    return buf;
}

inline gaddr_t gaddr_of(gmeta_t gmeta) { return gmeta & ~1u; }
inline uint8_t ga_thumb(gmeta_t gmeta) { return gmeta &  1u; }
inline gmeta_t to_gmeta(gaddr_t gaddr, uint8_t thumb) { return (gaddr & ~1u) | (thumb & 1u); }

inline uint32_t bit(uint32_t word, int n) { return (word >> n) & 1; }
inline uint32_t bits(uint32_t word, int hi, int lo) { return (word >> lo) & ((1u << (hi - lo + 1)) - 1); }

/* S. D. G. */
