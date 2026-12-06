#include <sys/syscall.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <sys/mman.h>
#include <string.h>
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

static gaddr_t page_up(gaddr_t a) { return (a + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1); }

// The heap grows up from brk_start; mmap regions grow down from mmap_next.
// Like Linux, brk never fails with -errno: it returns the new break on
// success and the unchanged break otherwise (brk(0) is how libc queries it).
static int32_t rt_sys_brk(gaddr_t addr) {
    gaddr_t old_brk = sys_mm->brk_cur;
    if (addr < sys_mm->brk_start) return old_brk;
    if (addr > sys_mm->mmap_next || page_up(addr) > sys_mm->mmap_next) return old_brk;
    // Linux unmaps whole pages on shrink, so they read back as zero if the
    // heap grows over them again. Guest memory is one host buffer, so clear
    // them by hand. Bytes past the break in the last partial page are kept.
    if (page_up(addr) < page_up(old_brk))
        memset(sys_mm->base + page_up(addr), 0, page_up(old_brk) - page_up(addr));
    sys_mm->brk_cur = addr;
    return addr;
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

// Flags with the same values on ARM and i386 (asm-generic/mman-common.h)
// that are safe to pass to the host. MAP_FIXED is always added by us.
#define SYS_MAP_PASSTHRU (MAP_SHARED | MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_POPULATE)
#define SYS_MAP_TYPE     0x03 // MAP_SHARED | MAP_PRIVATE (3 = MAP_SHARED_VALIDATE)
#define SYS_MAP_FIXED_NOREPLACE 0x100000

// Guest memory is one host buffer, and base is page aligned, so every guest
// page is also a host page. A guest mapping is placed by mapping the host
// pages at base + gaddr with MAP_FIXED, which replaces whatever was there.
// That gives file mappings and fresh zeroed anonymous pages for free.
static int32_t rt_sys_mmap2(gaddr_t addr, uint32_t len, uint32_t prot, uint32_t flags, int32_t fd, uint32_t pgoff) {
    uint32_t type = flags & SYS_MAP_TYPE;
    if (len == 0 || (type != MAP_SHARED && type != MAP_PRIVATE)) return -EINVAL;
    if (len > sys_mm->stack_limit) return -ENOMEM;
    len = page_up(len);
    if (!(flags & MAP_ANONYMOUS) && sizeof(off_t) < 8 && pgoff >= (1u << 19)) return -EOVERFLOW;

    gaddr_t gaddr;
    if (flags & (MAP_FIXED | SYS_MAP_FIXED_NOREPLACE)) {
        if (addr % PAGE_SIZE) return -EINVAL;
        if (addr < NULL_GUARD) return -EPERM; // like Linux mmap_min_addr
        if (!rt_g2h(addr, len)) return -ENOMEM;
        if ((flags & SYS_MAP_FIXED_NOREPLACE) && !(flags & MAP_FIXED)) {
            // Without a VMA list, treat anything outside the free gap as taken
            if (addr < page_up(sys_mm->brk_cur) || addr + len > sys_mm->mmap_next) return -EEXIST;
        }
        gaddr = addr;
    } else {
        // Hints are ignored; take the next free range below previous mappings.
        if (sys_mm->mmap_next - page_up(sys_mm->brk_cur) < len) return -ENOMEM;
        gaddr = sys_mm->mmap_next - len;
    }

    // The translator reads guest code as data, so PROT_EXEC needs PROT_READ.
    int hprot = prot & (PROT_READ | PROT_WRITE);
    if (prot & PROT_EXEC) hprot |= PROT_READ;
    int hflags = (flags & SYS_MAP_PASSTHRU) | MAP_FIXED;
    byte *haddr = sys_mm->base + gaddr;
    void *res = mmap(haddr, len, hprot, hflags, (flags & MAP_ANONYMOUS) ? -1 : fd, (off_t)pgoff * PAGE_SIZE);
    if (res == MAP_FAILED) {
        int err = errno;
        // A failed MAP_FIXED may already have unmapped the range; never leave
        // a hole in guest memory that the host would fault on.
        if (mmap(haddr, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED)
            fatal("Failed to restore guest memory at 0x%08x", gaddr);
        return -err;
    }

    // Keep the heap from growing into a mapping placed inside the free gap.
    gaddr_t heap_end = page_up(sys_mm->brk_cur);
    if (gaddr < sys_mm->mmap_next && gaddr + len > heap_end)
        sys_mm->mmap_next = gaddr < heap_end ? heap_end : gaddr;
    return (int32_t)gaddr;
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
