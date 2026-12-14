#include <stdio.h>
#include "util.h"
#include "xlat.h"
#include "kuser.h"

struct hargs *parse_args(int argc, char *argv[]) {
    struct hargs *hargs = calloc(1, sizeof(struct hargs));
    if (!hargs) fatal("Out of memory");

    const char *help =
        "Usage: %s [OPTIONS] <path> [args...]\n"
        "Options:\n"
        "  -a <path>      Write the translated x86 assembly to <path>\n"
        "  -d             Enable debug output\n"
        "  -h             Show this help message and exit\n"
        "  -l             Lazy translation (prioritize runtime translation)\n";

    int i = 1;

    while (i < argc && argv[i][0] == '-') {
        switch (argv[i++][1]) {
        case 'a':
            if (i >= argc) fatal(help, argv[0]);
            hargs->asm_path = argv[i++];
            break;
        case 'd':
            hargs->flags |= HARGS_DEBUG;
            break;
        case 'h':
            printf(help, argv[0]);
            exit(0);
        case 'l':
            hargs->flags |= HARGS_LAZY;
            break;
        default:
            fatal(help, argv[0]);
        }
    }

    if (i < argc) {
        hargs->path = argv[i];
        hargs->gargc = argc - i;
        hargs->gargv = argv + i;
    } else {
        fatal(help, argv[0]);
    }

    return hargs;
}

int main(int argc, char *argv[]) {
    struct hargs *hargs = parse_args(argc, argv);
    struct mm *mm = mm_init(hargs);
    kuser_init(mm, hargs);
    struct elf *elf = elf_load(mm, hargs);
    struct cpu *cpu = proc_setup(mm, elf, hargs);
    xlat_program(mm, elf, cpu, hargs);
    return 0;
}

/* S. D. G. */
