/* Airlink OS - experimental Linux application compatibility layer.
 * Detects Linux ELF binaries, parses their headers and program segments,
 * and provides a framework for syscall emulation. Full user-mode execution
 * is not yet implemented (kernel runs everything in ring 0).
 */
#include "kernel.h"

#define ELF_MAGIC 0x464C457F  /* \x7F ELF */

typedef struct {
    unsigned char e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} Elf64_Ehdr;

typedef struct {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} Elf64_Phdr;

#define PT_LOAD 1
#define PT_INTERP 3
#define PT_DYNAMIC 2

int linux_compat_detect(const void *data, uint32_t size) {
    if (size < sizeof(Elf64_Ehdr)) return 0;
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)data;
    if (*(uint32_t *)eh->e_ident != ELF_MAGIC) return 0;
    if (eh->e_ident[4] != 2) return 0;  /* ELFCLASS64 */
    if (eh->e_machine != 62) return 0;   /* EM_X86_64 */
    kprintf("[linux-compat] ELF64 x86_64 detected: type=%u entry=0x%lx phnum=%u\n",
            eh->e_type, (unsigned long)eh->e_entry, eh->e_phnum);
    /* parse program headers */
    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (eh->e_phoff + (i+1) * sizeof(Elf64_Phdr) > size) break;
        const Elf64_Phdr *ph = (const Elf64_Phdr *)((const uint8_t *)data + eh->e_phoff + i * sizeof(Elf64_Phdr));
        const char *type = "OTHER";
        if (ph->p_type == PT_LOAD) type = "LOAD";
        else if (ph->p_type == PT_INTERP) type = "INTERP";
        else if (ph->p_type == PT_DYNAMIC) type = "DYNAMIC";
        kprintf("[linux-compat]   seg %u: %s vaddr=0x%lx filesz=%lu memsz=%lu\n",
                i, type, (unsigned long)ph->p_vaddr, (unsigned long)ph->p_filesz, (unsigned long)ph->p_memsz);
    }
    kprintf("[linux-compat] NOTE: full Linux syscall emulation is not yet implemented.\n");
    kprintf("[linux-compat] Only static binaries with no syscalls beyond exit/write are supported (experimental).\n");
    return 1;
}

/* Basic syscall shim: map Linux syscall numbers to Airlink equivalents.
 * This is a stub - real implementation would need user-mode (ring 3) and
 * a proper syscall entry point (syscall/sysret or int 0x80).
 */
int linux_compat_syscall(int num, long a1, long a2, long a3) {
    (void)a1; (void)a2; (void)a3;
    /* Linux syscall numbers (x86_64) */
    switch (num) {
        case 0:  /* read */  return -1; /* ENOSYS */
        case 1:  /* write */ return -1;
        case 60: /* exit */  return 0;
        default: return -1; /* ENOSYS */
    }
}