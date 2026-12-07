#include <string.h>
#include <stdio.h>
#include <sys/random.h>
#include <sys/auxv.h>
#include <unistd.h>
#include "proc.h"
#include "util.h"

gaddr_t push_stack(struct mm *mm, gaddr_t *sp, const void *data, size_t size) {
    *sp -= size;
    if (*sp < mm->stack_limit) fatal("Initial stack overflow");
    memcpy(mm->base + *sp, data, size);
    return *sp;
}

struct cpu *proc_setup(struct mm *mm, const struct elf *elf, const struct hargs *hargs) {
    gaddr_t sp = mm->stack_top - 4; // push four bytes of zeros

    uint32_t envc = 0;
    char *envp[] = { "PATH=/bin", NULL };
    while (envp[envc]) envc++;
    if (envc > 64) fatal("Too many environment variables");

    uint32_t argc = hargs->gargc;
    char **argv = hargs->gargv;
    if (argc > 64) fatal("Too many guest args");

    char *execfn = argv[0];
    gaddr_t execfn_addr = push_stack(mm, &sp, execfn, strlen(execfn) + 1);

    gaddr_t envp_addr[64];
    for (int i = envc - 1; i >= 0; i--) envp_addr[i] = push_stack(mm, &sp, envp[i], strlen(envp[i]) + 1);

    gaddr_t argv_addr[64];
    for (int i = argc - 1; i >= 0; i--) argv_addr[i] = push_stack(mm, &sp, argv[i], strlen(argv[i]) + 1);

    byte random[16];
    ssize_t nrand __attribute__((unused)) = getrandom(random, 16, 0);
    gaddr_t random_addr = push_stack(mm, &sp, random, 16);

    uint32_t auxv[32];
    int auxc = 0;
    auxv[auxc++] = AT_PHDR;     auxv[auxc++] = elf->phdr_gaddr;
    auxv[auxc++] = AT_PHENT;    auxv[auxc++] = elf->phentsize;
    auxv[auxc++] = AT_PHNUM;    auxv[auxc++] = elf->phnum;
    auxv[auxc++] = AT_PAGESZ;   auxv[auxc++] = GPAGE_SIZE;
    auxv[auxc++] = AT_BASE;     auxv[auxc++] = 0; // no interpreter
    auxv[auxc++] = AT_ENTRY;    auxv[auxc++] = elf->entry;
    auxv[auxc++] = AT_RANDOM;   auxv[auxc++] = random_addr;
    auxv[auxc++] = AT_EXECFN;   auxv[auxc++] = execfn_addr;
    auxv[auxc++] = AT_SECURE;   auxv[auxc++] = 0;
    auxv[auxc++] = AT_UID;      auxv[auxc++] = getuid();
    auxv[auxc++] = AT_EUID;     auxv[auxc++] = geteuid();
    auxv[auxc++] = AT_GID;      auxv[auxc++] = getgid();
    auxv[auxc++] = AT_EGID;     auxv[auxc++] = getegid();
    auxv[auxc++] = AT_NULL;     auxv[auxc++] = 0;

    int align = 16;
    uint32_t below = (auxc + envc + argc + 3) * sizeof(uint32_t);
    sp -= (sp - below) % align;

    push_stack(mm, &sp, auxv, auxc * sizeof(uint32_t));
    sp -= sizeof(uint32_t); // push four bytes of zeros
    push_stack(mm, &sp, envp_addr, envc * sizeof(gaddr_t));
    sp -= sizeof(uint32_t); // push four bytes of zeros
    push_stack(mm, &sp, argv_addr, argc * sizeof(gaddr_t));
    push_stack(mm, &sp, &argc, sizeof(uint32_t));

    if (hargs->flags & HARGS_DEBUG) {
        // Confirm 32-bit values are pushed as little-endian
        char buf[align * 3 + 1];
        debug("local argc = %08x", argc);
        debug("stack argc = %s", format_bytes(buf, mm->base + sp, sizeof(argc)));
        debug("local argv_addr[0] = %08x", argv_addr[0]);
        debug("stack argv_addr[0] = %s", format_bytes(buf, mm->base + sp + sizeof(argc), sizeof(argv_addr[0])));

        // Print full stack contents
        debug("Stack contents (from top to bottom):");
        for (gaddr_t addr = mm->stack_top; addr > sp; addr -= align)
            debug("0x%08x: %s", addr - align, format_bytes(buf, mm->base + addr - align, align));
    }
    if (sp % align) fatal("Stack is not aligned");

    struct cpu *cpu = calloc(1, sizeof(struct cpu));
    if (!cpu) fatal("Out of memory");
    cpu->reg[CPU_REG_SP] = sp;
    cpu->reg[CPU_REG_PC] = elf->entry;

    return cpu;
}

/* S. D. G. */
