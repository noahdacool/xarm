// 64-bit off_t/ino_t in host structs on glibc i386 (musl always has them)
#define _FILE_OFFSET_BITS 64
#include <sys/syscall.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <fcntl.h>
#include <time.h>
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

// Translate a guest buffer passed to a syscall. Returns NULL if any part of
// [gaddr, gaddr + len) lies outside guest memory, so the caller can fail with
// -EFAULT instead of letting the host kernel touch emulator memory.
static void *rt_g2h(gaddr_t gaddr, uint32_t len) {
    gaddr_t limit = sys_mm->size - KUSER_SIZE;
    if (gaddr > limit || len > limit - gaddr) return NULL;
    return sys_mm->base + gaddr;
}

// Translate a NUL-terminated guest string. Returns NULL if the string runs
// past the end of guest memory before its terminator.
static const char *rt_g2h_str(gaddr_t gaddr) {
    gaddr_t limit = sys_mm->size - KUSER_SIZE;
    if (gaddr >= limit) return NULL;
    const char *s = (const char *)sys_mm->base + gaddr;
    return memchr(s, '\0', limit - gaddr) ? s : NULL;
}

// Linux syscalls return -errno on failure; host libc wrappers return -1 and
// set errno instead. ARM and i386 share the same errno numbers.
static int32_t sys_ret(long r) {
    return r < 0 ? -errno : (int32_t)r;
}

static int32_t sys_read(int fd, gaddr_t buf, uint32_t len) {
    void *hbuf = rt_g2h(buf, len);
    if (!hbuf) return -EFAULT;
    return sys_ret(read(fd, hbuf, len));
}

static int32_t sys_write(int fd, gaddr_t buf, uint32_t len) {
    void *hbuf = rt_g2h(buf, len);
    if (!hbuf) return -EFAULT;
    return sys_ret(write(fd, hbuf, len));
}

static gaddr_t page_up(gaddr_t a) { return (a + GPAGE_SIZE - 1) & ~(GPAGE_SIZE - 1); }

// Replace guest pages with fresh anonymous host pages. The old contents (and
// any file mapping) are dropped and the new pages read as zero.
static int32_t remap_anon(gaddr_t gaddr, uint32_t len, int hprot) {
    void *res = mmap(sys_mm->base + gaddr, len, hprot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
    return res == MAP_FAILED ? -errno : 0;
}

// The heap grows up from brk_start; mmap regions grow down from mmap_next.
// Like Linux, brk never fails with -errno: it returns the new break on
// success and the unchanged break otherwise (brk(0) is how libc queries it).
static int32_t sys_brk(gaddr_t addr) {
    gaddr_t old_brk = sys_mm->brk_cur;
    if (addr < sys_mm->brk_start) return old_brk;
    if (addr > sys_mm->mmap_next || page_up(addr) > sys_mm->mmap_next) return old_brk;
    gaddr_t old_end = page_up(old_brk), new_end = page_up(addr);
    // Growing maps fresh zeroed pages, since the range may have been
    // munmapped or released by an earlier shrink. Bytes past the break in
    // the last partial page are kept, as on Linux.
    if (new_end > old_end && remap_anon(old_end, new_end - old_end, PROT_READ | PROT_WRITE) < 0) return old_brk;
    // Shrinking releases whole pages: the host gets the memory back and the
    // guest faults if it touches them, like an unmapped page on Linux.
    if (new_end < old_end) remap_anon(new_end, old_end - new_end, PROT_NONE);
    sys_mm->brk_cur = addr;
    return addr;
}

// The TCGETS/TCSETS* argument is the kernel's struct termios: four 32-bit
// flag words, c_line and c_cc[19], with the same layout and flag values on
// ARM and i386. It is not libc's struct termios, which is larger (NCCS = 32
// plus speed fields), so sizeof(struct termios) would be wrong here.
#define SYS_KTERMIOS_SIZE (4 * sizeof(uint32_t) + 1 + 19)

static int32_t sys_ioctl(int fd, uint32_t req, gaddr_t arg) {
    // Only requests whose argument is a pointer of known size are passed
    // through; an unknown request could be a guest pointer the host would
    // write through without translation.
    uint32_t size;
    switch (req) {
    case TIOCGWINSZ:
    case TIOCSWINSZ: size = sizeof(struct winsize); break;
    case TCGETS:
    case TCSETS:
    case TCSETSW:
    case TCSETSF:    size = SYS_KTERMIOS_SIZE; break;
    default:
        warning("Unsupported ioctl request 0x%x on fd %d", req, fd);
        return -ENOTTY;
    }
    void *harg = rt_g2h(arg, size);
    if (!harg) return -EFAULT;
    return sys_ret(ioctl(fd, req, harg));
}

static int32_t sys__llseek(int fd, uint32_t offset_high, uint32_t offset_low, gaddr_t result, int whence) {
    void *hresult = rt_g2h(result, sizeof(uint64_t)); // the kernel writes a 64-bit loff_t
    if (!hresult) return -EFAULT;
    return sys_ret(syscall(SYS__llseek, fd, offset_high, offset_low, hresult, whence));
}

static int32_t sys_writev(int fd, gaddr_t iov, int32_t cnt) {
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
    return sys_ret(writev(fd, hiov, cnt));
}

// Guest code is never run in place: the translator reads it as data, so
// PROT_EXEC needs PROT_READ on the host and nothing needs host PROT_EXEC.
static int host_prot(uint32_t prot) {
    int hprot = prot & (PROT_READ | PROT_WRITE);
    if (prot & PROT_EXEC) hprot |= PROT_READ;
    return hprot;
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
static int32_t sys_mmap2(gaddr_t addr, uint32_t len, uint32_t prot, uint32_t flags, int32_t fd, uint32_t pgoff) {
    uint32_t type = flags & SYS_MAP_TYPE;
    if (len == 0 || (type != MAP_SHARED && type != MAP_PRIVATE)) return -EINVAL;
    if (len > sys_mm->stack_limit) return -ENOMEM;
    len = page_up(len);
    if (!(flags & MAP_ANONYMOUS) && sizeof(off_t) < 8 && pgoff >= (1u << 19)) return -EOVERFLOW;

    gaddr_t gaddr;
    if (flags & (MAP_FIXED | SYS_MAP_FIXED_NOREPLACE)) {
        if (addr % GPAGE_SIZE) return -EINVAL;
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

    int hprot = host_prot(prot);
    int hflags = (flags & SYS_MAP_PASSTHRU) | MAP_FIXED;
    byte *haddr = sys_mm->base + gaddr;
    void *res = mmap(haddr, len, hprot, hflags, (flags & MAP_ANONYMOUS) ? -1 : fd, (off_t)pgoff * GPAGE_SIZE);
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

// There is no list of mappings, so munmap works on raw pages: the range
// becomes inaccessible (PROT_NONE) and its memory goes back to the host.
// Unmapping a range that was never mapped succeeds, as on Linux.
static int32_t sys_munmap(gaddr_t addr, uint32_t len) {
    if (addr % GPAGE_SIZE || len == 0 || len > sys_mm->size) return -EINVAL;
    len = page_up(len);
    if (!rt_g2h(addr, len)) return -EINVAL;
    int32_t err = remap_anon(addr, len, PROT_NONE);
    if (err) return err;
    // mmap2 hands out addresses top-down from mmap_next, so freeing the
    // lowest mapping lets that space be reused. Holes higher up are not
    // tracked and stay unused.
    gaddr_t end = addr + len;
    if (end > sys_mm->stack_limit) end = sys_mm->stack_limit;
    if (addr <= sys_mm->mmap_next && end > sys_mm->mmap_next) sys_mm->mmap_next = end;
    return 0;
}


static int32_t sys_mprotect(gaddr_t addr, uint32_t len, uint32_t prot) {
    if (addr % GPAGE_SIZE) return -EINVAL;
    if (prot & ~(uint32_t)(PROT_READ | PROT_WRITE | PROT_EXEC)) return -EINVAL;
    if (len == 0) return 0;
    if (len > sys_mm->size) return -ENOMEM;
    len = page_up(len);
    // Below the null guard is unmapped as far as the guest is concerned.
    if (addr < NULL_GUARD || !rt_g2h(addr, len)) return -ENOMEM;
    return sys_ret(mprotect(sys_mm->base + addr, len, host_prot(prot)));
}

// ARM's struct rlimit is two 32-bit unsigned longs, where ~0 is infinity.
// The host's rlim_t may be 64-bit (musl), so values are clamped.
static int32_t sys_ugetrlimit(uint32_t resource, gaddr_t rlim) {
    uint32_t *grlim = rt_g2h(rlim, 2 * sizeof(uint32_t));
    if (!grlim) return -EFAULT;
    struct rlimit hrlim;
    if (resource == RLIMIT_STACK) {
        // The guest stack is a fixed region, not the host's stack.
        hrlim.rlim_cur = hrlim.rlim_max = STACK_SIZE;
    } else if (getrlimit(resource, &hrlim) < 0) {
        return -errno;
    }
    uint32_t out[2];
    out[0] = (hrlim.rlim_cur == RLIM_INFINITY || hrlim.rlim_cur > UINT32_MAX) ? UINT32_MAX : (uint32_t)hrlim.rlim_cur;
    out[1] = (hrlim.rlim_max == RLIM_INFINITY || hrlim.rlim_max > UINT32_MAX) ? UINT32_MAX : (uint32_t)hrlim.rlim_max;
    memcpy(grlim, out, sizeof(out));
    return 0;
}

// Clock ids are the same on ARM and i386. Guest pointers may be unaligned,
// so results are copied out with memcpy.
static int32_t sys_clock_gettime(uint32_t clk, gaddr_t tp) {
    void *gtp = rt_g2h(tp, 2 * sizeof(int32_t)); // old_timespec32: {s32 sec, s32 nsec}
    if (!gtp) return -EFAULT;
    struct timespec ts;
    if (clock_gettime(clk, &ts) < 0) return -errno;
    int32_t out[2] = { (int32_t)ts.tv_sec, (int32_t)ts.tv_nsec }; // seconds wrap in 2038, as on Linux
    memcpy(gtp, out, sizeof(out));
    return 0;
}

static int32_t sys_clock_gettime64(uint32_t clk, gaddr_t tp) {
    void *gtp = rt_g2h(tp, 2 * sizeof(int64_t)); // __kernel_timespec: {s64 sec, s64 nsec}
    if (!gtp) return -EFAULT;
    struct timespec ts;
    if (clock_gettime(clk, &ts) < 0) return -errno;
    int64_t out[2] = { (int64_t)ts.tv_sec, (int64_t)ts.tv_nsec };
    memcpy(gtp, out, sizeof(out));
    return 0;
}

// Returns 1 if path names this process's executable through /proc.
static int is_proc_self_exe(const char *path) {
    char pid_exe[32];
    snprintf(pid_exe, sizeof(pid_exe), "/proc/%d/exe", (int)getpid());
    return !strcmp(path, "/proc/self/exe") || !strcmp(path, pid_exe);
}

static int32_t sys_readlinkat(int32_t dirfd, gaddr_t path, gaddr_t buf, int32_t bufsiz) {
    if (bufsiz <= 0) return -EINVAL;
    const char *hpath = rt_g2h_str(path);
    if (!hpath) return -EFAULT;
    char *hbuf = rt_g2h(buf, bufsiz);
    if (!hbuf) return -EFAULT;
    // The host's /proc/self/exe is xarm itself; the guest expects its own binary.
    if (is_proc_self_exe(hpath)) {
        char exe[PATH_MAX];
        if (!realpath(sys_hargs->path, exe)) return -errno;
        size_t n = strlen(exe); // readlink does not NUL-terminate and truncates silently
        if (n > (size_t)bufsiz) n = bufsiz;
        memcpy(hbuf, exe, n);
        return n;
    }
    return sys_ret(readlinkat(dirfd, hpath, hbuf, bufsiz)); // AT_FDCWD is -100 on both
}

// ARM EABI struct stat64 (arch/arm/include/uapi/asm/stat.h). EABI aligns
// 64-bit fields to 8 bytes, but i386 only aligns them to 4, so the padding is
// spelled out and the struct is packed to get the ARM layout on the host.
struct arm_stat64 {
    uint64_t st_dev;            //  0
    uint8_t  __pad0[4];         //  8
    uint32_t __st_ino;          // 12 (low 32 bits of st_ino)
    uint32_t st_mode;           // 16
    uint32_t st_nlink;          // 20
    uint32_t st_uid;            // 24
    uint32_t st_gid;            // 28
    uint64_t st_rdev;           // 32
    uint8_t  __pad3[8];         // 40 (4 in the header, plus 4 of EABI alignment)
    int64_t  st_size;           // 48
    uint32_t st_blksize;        // 56
    uint8_t  __pad4[4];         // 60 (EABI alignment)
    uint64_t st_blocks;         // 64
    uint32_t st_atime_;         // 72
    uint32_t st_atime_nsec;     // 76
    uint32_t st_mtime_;         // 80
    uint32_t st_mtime_nsec;     // 84
    uint32_t st_ctime_;         // 88
    uint32_t st_ctime_nsec;     // 92
    uint64_t st_ino;            // 96
} __attribute__((packed));
_Static_assert(offsetof(struct arm_stat64, st_size) == 48, "arm_stat64 layout");
_Static_assert(offsetof(struct arm_stat64, st_blocks) == 64, "arm_stat64 layout");
_Static_assert(sizeof(struct arm_stat64) == 104, "arm_stat64 layout");

// /proc/self/exe on the host is xarm; point the guest at its own binary.
// Only when following symlinks, since without that the link itself is meant.
// Callers say whether the call follows symlinks, because the flag differs:
// AT_SYMLINK_NOFOLLOW (0x100) for *at calls, O_NOFOLLOW for open. 0x100 as an
// open flag is O_NOCTTY.
static const char *redirect_self_exe(const char *path, int nofollow) {
    return (!nofollow && is_proc_self_exe(path)) ? sys_hargs->path : path;
}

// Open flags where ARM (arch/arm/include/uapi/asm/fcntl.h) differs from i386
// (asm-generic/fcntl.h). Every other O_* bit has the same value on both.
// Spelled out because host headers may hide or redefine some of these
// (glibc only defines O_DIRECT with _GNU_SOURCE, for example).
#define ARM_O_DIRECTORY 0040000
#define ARM_O_NOFOLLOW  0100000
#define ARM_O_DIRECT    0200000
#define ARM_O_LARGEFILE 0400000
#define X86_O_DIRECT    0040000
#define X86_O_LARGEFILE 0100000
#define X86_O_DIRECTORY 0200000
#define X86_O_NOFOLLOW  0400000
#define ARM_O_DIFFERENT (ARM_O_DIRECTORY | ARM_O_NOFOLLOW | ARM_O_DIRECT | ARM_O_LARGEFILE)

static uint32_t host_open_flags(uint32_t flags) {
    uint32_t h = flags & ~ARM_O_DIFFERENT;
    if (flags & ARM_O_DIRECTORY) h |= X86_O_DIRECTORY; // also covers O_TMPFILE, which includes it
    if (flags & ARM_O_NOFOLLOW)  h |= X86_O_NOFOLLOW;
    if (flags & ARM_O_DIRECT)    h |= X86_O_DIRECT;
    if (flags & ARM_O_LARGEFILE) h |= X86_O_LARGEFILE;
    return h;
}

static int32_t sys_openat(int32_t dirfd, gaddr_t path, uint32_t flags, uint32_t mode) {
    const char *hpath = rt_g2h_str(path);
    if (!hpath) return -EFAULT;
    const char *target = redirect_self_exe(hpath, flags & ARM_O_NOFOLLOW);
    return sys_ret(openat(dirfd, target, host_open_flags(flags), mode));
}

// Linux fills in every field from the host stat, so the conversion is
// field by field. dev_t values use the same encoding on both kernels.
// Timestamps are 32-bit on ARM and wrap in 2038, as in the kernel.
static int32_t sys_fstatat64(int32_t dirfd, gaddr_t path, gaddr_t buf, uint32_t flags) {
    const char *hpath = rt_g2h_str(path);
    if (!hpath) return -EFAULT;
    void *gbuf = rt_g2h(buf, sizeof(struct arm_stat64));
    if (!gbuf) return -EFAULT;
    struct stat st;
    if (fstatat(dirfd, redirect_self_exe(hpath, flags & AT_SYMLINK_NOFOLLOW), &st, flags) < 0) return -errno; // AT_* flags match
    struct arm_stat64 out = {
        .st_dev = st.st_dev,
        .__st_ino = (uint32_t)st.st_ino,
        .st_mode = st.st_mode,
        .st_nlink = st.st_nlink,
        .st_uid = st.st_uid,
        .st_gid = st.st_gid,
        .st_rdev = st.st_rdev,
        .st_size = st.st_size,
        .st_blksize = st.st_blksize,
        .st_blocks = st.st_blocks,
        .st_atime_ = (uint32_t)st.st_atim.tv_sec, .st_atime_nsec = st.st_atim.tv_nsec,
        .st_mtime_ = (uint32_t)st.st_mtim.tv_sec, .st_mtime_nsec = st.st_mtim.tv_nsec,
        .st_ctime_ = (uint32_t)st.st_ctim.tv_sec, .st_ctime_nsec = st.st_ctim.tv_nsec,
        .st_ino = st.st_ino,
    };
    memcpy(gbuf, &out, sizeof(out));
    return 0;
}

// struct statx is the same on every architecture: fixed-width fields with
// explicit padding, 256 bytes. So the host kernel can write the guest buffer
// directly. Called through syscall() because older libcs lack a wrapper. If
// the host kernel predates statx (4.11), -ENOSYS sends libc to fstatat64.
#define SYS_STATX_SIZE 256
static int32_t sys_statx(int32_t dirfd, gaddr_t path, uint32_t flags, uint32_t mask, gaddr_t buf) {
    const char *hpath = rt_g2h_str(path);
    if (!hpath) return -EFAULT;
    void *gbuf = rt_g2h(buf, SYS_STATX_SIZE);
    if (!gbuf) return -EFAULT;
    return sys_ret(syscall(SYS_statx, dirfd, redirect_self_exe(hpath, flags & AT_SYMLINK_NOFOLLOW), flags, mask, gbuf));
}

static int32_t sys_getrandom(gaddr_t buf, uint32_t len, uint32_t flags) {
    void *hbuf = rt_g2h(buf, len);
    if (!hbuf) return -EFAULT;
    return sys_ret(getrandom(hbuf, len, flags)); // GRND_* flags match
}

// Robust futex lists only matter when a thread dies holding a lock, and xarm
// has a single guest thread. Never pass this to the host: the kernel would
// record a guest address as a host pointer and walk it at exit.
static int32_t sys_set_robust_list(gaddr_t head, uint32_t len) {
    (void)head;
    if (len != 3 * sizeof(uint32_t)) return -EINVAL; // sizeof(struct robust_list_head) on ARM
    return 0;
}

// Restartable sequences need the kernel to rewrite the guest pc when the
// thread is preempted, which xarm cannot do. -ENOSYS makes libc fall back.
// As with set_robust_list, it must never reach the host kernel.
static int32_t sys_rseq(void) {
    return -ENOSYS;
}

const char *sys_name(uint32_t syscall_num) {
    switch (syscall_num) {
    case SYS_ARM_EXIT:               return "exit";
    case SYS_ARM_READ:               return "read";
    case SYS_ARM_WRITE:              return "write";
    case SYS_ARM_CLOSE:              return "close";
    case SYS_ARM_BRK:                return "brk";
    case SYS_ARM_IOCTL:              return "ioctl";
    case SYS_ARM_MUNMAP:             return "munmap";
    case SYS_ARM_MPROTECT:           return "mprotect";
    case SYS_ARM__LLSEEK:            return "_llseek";
    case SYS_ARM_WRITEV:             return "writev";
    case SYS_ARM_UGETRLIMIT:         return "ugetrlimit";
    case SYS_ARM_MMAP2:              return "mmap2";
    case SYS_ARM_GETUID32:           return "getuid32";
    case SYS_ARM_GETGID32:           return "getgid32";
    case SYS_ARM_GETEUID32:          return "geteuid32";
    case SYS_ARM_GETEGID32:          return "getegid32";
    case SYS_ARM_EXITGROUP:          return "exit_group";
    case SYS_ARM_SETTIDADDRESS:      return "set_tid_address";
    case SYS_ARM_CLOCKGETTIME:       return "clock_gettime";
    case SYS_ARM_OPENAT:             return "openat";
    case SYS_ARM_FSTATAT64:          return "fstatat64";
    case SYS_ARM_READLINKAT:         return "readlinkat";
    case SYS_ARM_SETROBUSTLIST:      return "set_robust_list";
    case SYS_ARM_GETRANDOM:          return "getrandom";
    case SYS_ARM_STATX:              return "statx";
    case SYS_ARM_RSEQ:               return "rseq";
    case SYS_ARM_CLOCKGETTIME64:     return "clock_gettime64";
    case SYS_ARM_SETTLS:             return "set_tls";
    default:                         return "<unknown>";
    }
}

int sys_handler() {
    uint32_t *r = sys_cpu->reg;
    if (sys_hargs->flags & HARGS_DEBUG) debug("rt_syscall ARM syscall '%s' (num=%d)", sys_name(r[7]), r[7]);
    switch (r[7]) {
    case SYS_ARM_EXIT:                  exit(r[0]);
    case SYS_ARM_READ:                  return sys_read(r[0], r[1], r[2]);
    case SYS_ARM_WRITE:                 return sys_write(r[0], r[1], r[2]);
    case SYS_ARM_CLOSE:                 return sys_ret(close(r[0]));
    case SYS_ARM_BRK:                   return sys_brk(r[0]);
    case SYS_ARM_IOCTL:                 return sys_ioctl(r[0], r[1], r[2]);
    case SYS_ARM_MUNMAP:                return sys_munmap(r[0], r[1]);
    case SYS_ARM_MPROTECT:              return sys_mprotect(r[0], r[1], r[2]);
    case SYS_ARM__LLSEEK:               return sys__llseek(r[0], r[1], r[2], r[3], r[4]);
    case SYS_ARM_WRITEV:                return sys_writev(r[0], r[1], r[2]);
    case SYS_ARM_UGETRLIMIT:            return sys_ugetrlimit(r[0], r[1]);
    case SYS_ARM_MMAP2:                 return sys_mmap2(r[0], r[1], r[2], r[3], r[4], r[5]);
    case SYS_ARM_GETUID32:              return getuid();  // the *32 variants take full 32-bit ids;
    case SYS_ARM_GETGID32:              return getgid();  // these calls cannot fail
    case SYS_ARM_GETEUID32:             return geteuid();
    case SYS_ARM_GETEGID32:             return getegid();
    case SYS_ARM_EXITGROUP:             exit(r[0]);
    case SYS_ARM_SETTIDADDRESS:         return getpid();
    case SYS_ARM_CLOCKGETTIME:          return sys_clock_gettime(r[0], r[1]);
    case SYS_ARM_OPENAT:                return sys_openat(r[0], r[1], r[2], r[3]);
    case SYS_ARM_FSTATAT64:             return sys_fstatat64(r[0], r[1], r[2], r[3]);
    case SYS_ARM_READLINKAT:            return sys_readlinkat(r[0], r[1], r[2], r[3]);
    case SYS_ARM_SETROBUSTLIST:         return sys_set_robust_list(r[0], r[1]);
    case SYS_ARM_GETRANDOM:             return sys_getrandom(r[0], r[1], r[2]);
    case SYS_ARM_STATX:                 return sys_statx(r[0], r[1], r[2], r[3], r[4]);
    case SYS_ARM_RSEQ:                  return sys_rseq();
    case SYS_ARM_CLOCKGETTIME64:        return sys_clock_gettime64(r[0], r[1]);
    case SYS_ARM_SETTLS:                kuser_set_tls(sys_mm, r[0]); return 0;
    default:                            warning("Unimplemented ARM syscall '%s' (num=%d)", sys_name(r[7]), r[7]); return -ENOSYS;
    }
}

/* S. D. G. */
