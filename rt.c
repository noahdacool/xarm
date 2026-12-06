#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <unistd.h>
#include <errno.h>
#include "rt.h"
#include "util.h"
#include "kuser.h"

struct mm *rt_mm;
struct cpu *rt_cpu;
struct xlat *rt_xlat;
struct hargs *rt_hargs;

void rt_init(struct mm *mm, struct cpu *cpu, struct xlat *xlat, struct hargs *hargs) {
    rt_mm = mm;
    rt_cpu = cpu;
    rt_xlat = xlat;
    rt_hargs = hargs;
}

byte *rt_get_amap(gaddr_t gaddr) {
    byte *haddr = NULL;
    xlat_get_amap(rt_xlat, gaddr, &haddr);
    if (!haddr) {
        if (!xlat_in_range(rt_xlat, gaddr)) fatal("Runtime jump to out-of-range haddr=0x%08x, gaddr=0x%08x", (uint32_t)haddr, gaddr);
        haddr = rt_xlat->xbuf + rt_xlat->xbuf_used;
        if (mprotect(rt_xlat->xbuf, rt_xlat->xbuf_sz, PROT_WRITE) != 0) fatal("Failed to set WRITE for x86 buffer (runtime)");
        xlat_run(rt_mm, rt_cpu, rt_xlat, gaddr, rt_hargs);
        if (mprotect(rt_xlat->xbuf, rt_xlat->xbuf_sz, PROT_READ | PROT_EXEC) != 0) fatal("Failed to set READ/EXEC for x86 buffer (runtime)");
    }
    return haddr;
}

// Manual A8.4.3 - Shift_C
uint32_t rt_shift(uint32_t value, uint32_t type, uint32_t amt, uint32_t *carry) {
    uint32_t carry_in = *carry & 1;
    uint32_t carry_out = carry_in;
    uint32_t result = value;
    amt &= 0xFF;

    switch (type) {
    case SHFT_LSL:
        if (amt == 0) break;
        else if (amt < 32) {
            carry_out = (value >> (32 - amt)) & 1;
            result = value << amt;
        }
        else if (amt == 32) {
            carry_out = value & 1;
            result = 0;
        }
        else {
            carry_out = 0;
            result = 0;
        }
        break;
    case SHFT_LSR:
        if (amt == 0) break;
        else if (amt < 32) {
            carry_out = (value >> (amt - 1)) & 1;
            result = value >> amt;
        }
        else if (amt == 32) {
            carry_out = value >> 31;
            result = 0;
        }
        else {
            carry_out = 0;
            result = 0;
        }
        break;
    case SHFT_ASR:
        if (amt == 0) break;
        else if (amt < 32) {
            carry_out = (value >> (amt - 1)) & 1;
            result = (uint32_t)((int32_t)value >> amt);
        }
        else {
            carry_out = value >> 31;
            result = (uint32_t)((int32_t)value >> 31);
        }
        break;
    case SHFT_ROR:
        if (amt == 0) break;
        else {
            uint32_t n = amt & 31;
            result = n ? (value >> n) | (value << (32 - n)) : value;
            carry_out = result >> 31;
        }
        break;
    case SHFT_RRX:
        carry_out = value & 1;
        result = (value >> 1) | (carry_in << 31);
        break;
    default:
        fatal("Invalid shift type %u", type);
        break;
    }

    *carry = carry_out;
    return result;
}

void rt_trap(gaddr_t gaddr, enum intr_status status, const char *name) {
    fatal("Runtime trap: gaddr=0x%08x, status=%u, name='%s'", gaddr, status, name);
}

const char *rt_syscall_name(uint32_t syscall_num) {
    switch (syscall_num) {
    case SYS_ARM_EXIT:               return "exit";
    case SYS_ARM_IOCTL:              return "ioctl";
    case SYS_ARM_WRITEV:             return "writev";
    case SYS_ARM_EXITGROUP:          return "exit_group";
    case SYS_ARM_SETTIDADDRESS:      return "set_tid_address";
    case SYS_ARM_SETTLS:             return "set_tls";
    default:                         return "<unknown>";
    }
}

// Translate a guest buffer passed to a syscall. Returns NULL if any part of
// [gaddr, gaddr + len) lies outside guest memory, so the caller can fail with
// -EFAULT instead of letting the host kernel touch emulator memory.
static void *rt_g2h(gaddr_t gaddr, uint32_t len) {
    gaddr_t limit = rt_mm->size - KUSER_SIZE;
    if (gaddr > limit || len > limit - gaddr) return NULL;
    return rt_mm->base + gaddr;
}

// Linux syscalls return -errno on failure; host libc wrappers return -1 and
// set errno instead. ARM and i386 share the same errno numbers.
static int32_t rt_ret(long r) {
    return r < 0 ? -errno : (int32_t)r;
}

static int32_t rt_sys_ioctl(int fd, uint32_t req, gaddr_t arg) {
    // Only requests whose argument is a pointer of known size are passed
    // through; an unknown request could be a guest pointer the host would
    // write through without translation.
    uint32_t size;
    switch (req) {
    case TIOCGWINSZ:
    case TIOCSWINSZ: size = sizeof(struct winsize); break;
    default:
        warning("Unsupported ioctl request 0x%x on fd %d", req, fd);
        return -ENOTTY;
    }
    void *harg = rt_g2h(arg, size);
    if (!harg) return -EFAULT;
    return rt_ret(ioctl(fd, req, harg));
}

#define RT_UIO_MAXIOV 1024 // Linux UIO_MAXIOV

static int32_t rt_sys_writev(int fd, gaddr_t iov, int32_t cnt) {
    if (cnt < 0 || cnt > RT_UIO_MAXIOV) return -EINVAL;
    if (cnt == 0) return 0;
    const uint32_t *giov = rt_g2h(iov, cnt * 2 * sizeof(uint32_t)); // {base, len} pairs
    if (!giov) return -EFAULT;
    struct iovec hiov[cnt];
    for (int i = 0; i < cnt; i++) {
        hiov[i].iov_len  = giov[2 * i + 1];
        hiov[i].iov_base = rt_g2h(giov[2 * i], hiov[i].iov_len);
        if (!hiov[i].iov_base) return -EFAULT;
    }
    return rt_ret(writev(fd, hiov, cnt));
}

int32_t rt_syscall() {
    uint32_t *r = rt_cpu->reg;
    if (rt_hargs->flags & HARGS_DEBUG) debug("rt_syscall ARM syscall '%s' (num=%d)", rt_syscall_name(r[7]), r[7]);
    switch (r[7]) {
    case SYS_ARM_EXIT:
        exit(r[0]);
    case SYS_ARM_IOCTL:
        return rt_sys_ioctl(r[0], r[1], r[2]);
    case SYS_ARM_WRITEV:
        return rt_sys_writev(r[0], r[1], r[2]);
    case SYS_ARM_EXITGROUP:
        exit(r[0]);
    case SYS_ARM_SETTIDADDRESS:
        // Single-threaded: nothing ever clears the tid address, so just
        // report the thread id.
        return getpid();
    case SYS_ARM_SETTLS:
        kuser_set_tls(rt_mm, r[0]);
        return 0;
    default:
        warning("Unimplemented ARM syscall '%s' (num=%d)", rt_syscall_name(r[7]), r[7]);
        return -ENOSYS;
    }
}

void rt_undefined(uint32_t imm32) {
    warning("Skipping ARM UDF %d instruction", imm32);
}

void rt_dmb(uint32_t option) {
    warning("Skipping ARM DMB %d instruction", option);
}
