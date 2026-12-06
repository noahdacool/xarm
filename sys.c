#include <sys/syscall.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <unistd.h>
#include <errno.h>
#include "sys.h"
#include "util.h"
#include "kuser.h"

static struct mm *sys_mm;
static struct cpu *sys_cpu;
static struct hargs *sys_hargs;

void sys_init(struct mm *mm, struct cpu *cpu, struct hargs *hargs) {
    sys_mm = mm;
    sys_cpu = cpu;
    sys_hargs = hargs;
}

const char *sys_name(uint32_t syscall_num) {
    switch (syscall_num) {
    case SYS_ARM_EXIT:               return "exit";
    case SYS_ARM_WRITE:              return "write";
    case SYS_ARM_BRK:                return "brk";
    case SYS_ARM_IOCTL:              return "ioctl";
    case SYS_ARM_WRITEV:             return "writev";
    case SYS_ARM_MMAP2:              return "mmap2";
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
    gaddr_t limit = sys_mm->size - KUSER_SIZE;
    if (gaddr > limit || len > limit - gaddr) return NULL;
    return sys_mm->base + gaddr;
}

// Linux syscalls return -errno on failure; host libc wrappers return -1 and
// set errno instead. ARM and i386 share the same errno numbers.
static int32_t rt_ret(long r) {
    return r < 0 ? -errno : (int32_t)r;
}

static int32_t rt_sys_write(int fd, gaddr_t buf, uint32_t len) {
    void *hbuf = rt_g2h(buf, len);
    if (!hbuf) return -EFAULT;
    return rt_ret(write(fd, hbuf, len));
}

static int32_t rt_sys_brk(gaddr_t addr) {
    gaddr_t new_brk = addr;
    if (new_brk >= sys_mm->stack_limit) return -ENOMEM;
    sys_mm->brk_cur = new_brk;
    return (int32_t)new_brk;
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

static int32_t rt_sys_writev(int fd, gaddr_t iov, int32_t cnt) {
    if (cnt < 0 || cnt > SYS_UIO_MAXIOV) return -EINVAL;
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

static void *rt_sys_mmap2(gaddr_t addr, uint32_t len, uint32_t prot, uint32_t flags, int32_t fd, uint32_t pgoff) {
    warning("Unimplemented ARM syscall 'mmap2'");
    return NULL;
}

int sys_handler() {
    uint32_t *r = sys_cpu->reg;
    if (sys_hargs->flags & HARGS_DEBUG) debug("rt_syscall ARM syscall '%s' (num=%d)", sys_name(r[7]), r[7]);
    switch (r[7]) {
    case SYS_ARM_EXIT:                  exit(r[0]);
    case SYS_ARM_WRITE:                 return rt_sys_write(r[0], r[1], r[2]);
    case SYS_ARM_BRK:                   return rt_sys_brk(r[0]);
    case SYS_ARM_IOCTL:                 return rt_sys_ioctl(r[0], r[1], r[2]);
    case SYS_ARM_WRITEV:                return rt_sys_writev(r[0], r[1], r[2]);
    case SYS_ARM_MMAP2:                 return rt_sys_mmap2(r[0], r[1], r[2], r[3], r[4], r[5]);
    case SYS_ARM_EXITGROUP:             exit(r[0]);
    case SYS_ARM_SETTIDADDRESS:         return getpid();
    case SYS_ARM_SETTLS:                kuser_set_tls(sys_mm, r[0]); return 0;
    default:                            warning("Unimplemented ARM syscall '%s' (num=%d)", sys_name(r[7]), r[7]); return -ENOSYS;
    }
}
