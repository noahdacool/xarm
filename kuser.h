#pragma once
#include "mm.h"

// Linux ARM "kuser helpers": a page the kernel maps at 0xffff0000 in every
// process. Pre-ARMv6K libcs (e.g. musl built for ARMv5) read the helper
// version at 0xffff0ffc during startup and call the helpers for TLS lookup,
// compare-and-swap and memory barriers.
//
// Guest addresses 0xffff0000..0xffffffff wrap (mod 2^32) to the KUSER_SIZE
// bytes directly below mm->base, which is the start of mm->mbuf.

#define KUSER_GADDR          0xffff0000u
#define KUSER_MEMORY_BARRIER 0xffff0fa0u // void __kuser_memory_barrier(void)
#define KUSER_CMPXCHG        0xffff0fc0u // int __kuser_cmpxchg(int old, int new, volatile int *ptr)
#define KUSER_GET_TLS        0xffff0fe0u // void *__kuser_get_tls(void)
#define KUSER_TLS_SLOT       0xffff0ff0u // TLS value read by __kuser_get_tls
#define KUSER_HELPER_VERSION 0xffff0ffcu // number of 32-byte helper slots

// Helpers 0xffff0fa0..0xffff0fff (3 slots). __kuser_cmpxchg64 (0xffff0f60,
// version 5) is not provided.
#define KUSER_VERSION 3

void kuser_init(struct mm *mm, struct hargs *hargs);
void kuser_set_tls(struct mm *mm, uint32_t tls);

/* S. D. G. */
