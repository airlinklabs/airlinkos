/* Airlink OS - experimental Linux application compatibility layer.
 * This is a stub: it can detect Linux ELF binaries but does not yet
 * provide full syscall emulation or user-mode execution.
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

int linux_compat_detect(const void *data, uint32_t size) {
    if (size < sizeof(Elf64_Ehdr)) return 0;
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)data;
    if (*(uint32_t *)eh->e_ident != ELF_MAGIC) return 0;
    if (eh->e_ident[4] != 2) return 0;  /* ELFCLASS64 */
    if (eh->e_machine != 62) return 0;   /* EM_X86_64 */
    kprintf("[linux-compat] detected x86_64 ELF: entry=0x%lx phnum=%u\n",
            (unsigned long)eh->e_entry, eh->e_phnum);
    kprintf("[linux-compat] NOTE: full Linux syscall emulation is not yet implemented.\n");
    kprintf("[linux-compat] Only static binaries with no syscalls beyond exit/write are supported (experimental).\n");
    return 1;
}