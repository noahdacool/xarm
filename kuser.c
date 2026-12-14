#include <string.h>
#include "kuser.h"
#include "util.h"

// Host address of a guest address inside the kuser region. Computed from
// mm->mbuf instead of mm->base + gaddr, which would overflow the pointer.
static byte *kuser_haddr(struct mm *mm, gaddr_t gaddr) {
    if (gaddr < KUSER_GADDR) fatal("Address 0x%08x is not in the kuser region", gaddr);
    return mm->mbuf + (gaddr - KUSER_GADDR);
}

static void kuser_write(struct mm *mm, gaddr_t gaddr, const uint32_t *words, size_t nwords) {
    memcpy(kuser_haddr(mm, gaddr), words, nwords * sizeof(uint32_t));
}

// Each helper matches the Linux uniprocessor (non-SMP) implementation for
// ARMv5. Encodings are little-endian ARM (A32) instructions.

static const uint32_t kuser_memory_barrier[] = {
    0xe12fff1e, // bx    lr
};

// r0 = oldval, r1 = newval, r2 = ptr
// Returns r0 == 0 and C set if *ptr was changed, nonzero and C clear otherwise.
static const uint32_t kuser_cmpxchg[] = {
    0xe5923000, // ldr   r3, [r2]
    0xe0533000, // subs  r3, r3, r0
    0x05821000, // streq r1, [r2]
    0xe2730000, // rsbs  r0, r3, #0
    0xe12fff1e, // bx    lr
};

// Returns the TLS value stored at KUSER_TLS_SLOT (pc + 8 + 8 = 0xffff0ff0).
static const uint32_t kuser_get_tls[] = {
    0xe59f0008, // ldr   r0, [pc, #8]
    0xe12fff1e, // bx    lr
};

void kuser_init(struct mm *mm, struct hargs *hargs) {
    memset(mm->mbuf, 0, KUSER_SIZE);

    kuser_write(mm, KUSER_MEMORY_BARRIER, kuser_memory_barrier, sizeof(kuser_memory_barrier) / sizeof(uint32_t));
    kuser_write(mm, KUSER_CMPXCHG, kuser_cmpxchg, sizeof(kuser_cmpxchg) / sizeof(uint32_t));
    kuser_write(mm, KUSER_GET_TLS, kuser_get_tls, sizeof(kuser_get_tls) / sizeof(uint32_t));

    kuser_set_tls(mm, 0);
    const uint32_t version = KUSER_VERSION;
    kuser_write(mm, KUSER_HELPER_VERSION, &version, 1);

    if (hargs->flags & HARGS_DEBUG) {
        debug("kuser helpers initialized (version %u):", KUSER_VERSION);
        debug("  - memory_barrier : gaddr=0x%08x", KUSER_MEMORY_BARRIER);
        debug("  - cmpxchg        : gaddr=0x%08x", KUSER_CMPXCHG);
        debug("  - get_tls        : gaddr=0x%08x", KUSER_GET_TLS);
        debug("  - kuser region   : haddr=%p..%p", (void *)mm->mbuf, (void *)(mm->mbuf + KUSER_SIZE));
    }
}

// Pre-ARMv6K kernels implement set_tls by storing the value in the kuser page.
void kuser_set_tls(struct mm *mm, uint32_t tls) {
    kuser_write(mm, KUSER_TLS_SLOT, &tls, 1);
}

/* S. D. G. */
