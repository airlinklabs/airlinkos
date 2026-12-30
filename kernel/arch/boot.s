/* Airlink OS - boot code: Multiboot2 entry, 32-bit -> 64-bit long mode switch, interrupt stubs. */
.set MB_MAGIC, 0xE85250D6

.section .multiboot, "a"
.align 8
mb_header:
    .long MB_MAGIC
    .long 0
    .long mb_header_end - mb_header
    .long -(MB_MAGIC + 0 + (mb_header_end - mb_header))
    /* framebuffer info request: no fixed preference, GRUB picks the native mode */
    .align 8
    .short 5, 0
    .long 20
    .long 1600
    .long 1200
    .long 32
    /* end tag */
    .align 8
    .short 0, 0
    .long 8
mb_header_end:

.section .data
.align 8
mb_magic_save: .long 0
mb_info_save:  .long 0
.align 16
gdt64:
    .quad 0
    .quad 0x00AF9A000000FFFF      /* 0x08: 64-bit kernel code */
    .quad 0x00CF92000000FFFF      /* 0x10: kernel data */
gdt64_end:
gdt64_ptr:
    .short gdt64_end - gdt64 - 1
    .quad gdt64

.section .bss
.align 4096
.global pml4
pml4: .skip 4096
pdpt: .skip 4096
pds:  .skip 4096 * 64
.align 16
boot_stack: .skip 65536
boot_stack_top:

.section .text.boot, "ax"
.code32
.global _start
_start:
    cli
    mov $boot_stack_top, %esp
    mov %eax, mb_magic_save
    mov %ebx, mb_info_save
    cld
    /* clear BSS */
    mov $__bss_start, %edi
    mov $__bss_end, %ecx
    sub %edi, %ecx
    xor %eax, %eax
    rep stosb

    /* PML4[0] -> PDPT */
    mov $pdpt, %eax
    or $3, %eax
    mov %eax, pml4

    /* PDPT[0..63] -> 64 page directories covering 64 GB */
    mov $pdpt, %edi
    mov $pds, %eax
    or $3, %eax
    mov $64, %ecx
1:  mov %eax, (%edi)
    movl $0, 4(%edi)
    add $4096, %eax
    add $8, %edi
    loop 1b

    /* 32768 page-directory entries: identity map with 2 MB pages, PS|RW|P */
    mov $pds, %edi
    mov $0x83, %eax
    mov $32768, %ecx
2:  mov %eax, (%edi)
    movl $0, 4(%edi)
    add $0x200000, %eax
    add $8, %edi
    loop 2b

    /* enable PAE, load CR3, set LME, enable paging */
    mov %cr4, %eax
    or $0x620, %eax      /* PAE | OSFXSR | OSXMMEXCPT (the kernel is compiled with SSE2 enabled) */
    mov %eax, %cr4
    mov $pml4, %eax
    mov %eax, %cr3
    mov $0xC0000080, %ecx
    rdmsr
    or $0x100, %eax
    wrmsr
    mov %cr0, %eax
    or $0x80000001, %eax
    mov %eax, %cr0
    lgdt gdt64_ptr
    ljmp $0x08, $long_mode_start

.code64
long_mode_start:
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov %ax, %fs
    mov %ax, %gs
    mov $boot_stack_top, %rsp
    xor %ebp, %ebp
    mov mb_magic_save(%rip), %edi
    mov mb_info_save(%rip), %esi
    call kmain
4:  cli
    hlt
    jmp 4b

/* ---------------- interrupt stubs ---------------- */
.macro ISR_NOERR n
.global isr\n
isr\n:
    pushq $0
    pushq $\n
    jmp isr_common
.endm
.macro ISR_ERR n
.global isr\n
isr\n:
    pushq $\n
    jmp isr_common
.endm
.macro IRQ n, vec
.global irq\n
irq\n:
    pushq $0
    pushq $\vec
    jmp isr_common
.endm

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_NOERR 29
ISR_ERR   30
ISR_NOERR 31

IRQ 0, 32
IRQ 1, 33
IRQ 2, 34
IRQ 3, 35
IRQ 4, 36
IRQ 5, 37
IRQ 6, 38
IRQ 7, 39
IRQ 8, 40
IRQ 9, 41
IRQ 10, 42
IRQ 11, 43
IRQ 12, 44
IRQ 13, 45
IRQ 14, 46
IRQ 15, 47

.global isr_common
isr_common:
    push %rax
    push %rbx
    push %rcx
    push %rdx
    push %rsi
    push %rdi
    push %rbp
    push %r8
    push %r9
    push %r10
    push %r11
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, %rdi
    call isr_handler
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %r11
    pop %r10
    pop %r9
    pop %r8
    pop %rbp
    pop %rdi
    pop %rsi
    pop %rdx
    pop %rcx
    pop %rbx
    pop %rax
    add $16, %rsp
    iretq

/* cooperative thread context switch: thread_switch(uint64_t *old_rsp, uint64_t new_rsp) */
.global thread_switch
thread_switch:
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, (%rdi)
    mov %rsi, %rsp
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    ret

/* syscall-less user land entry is not used; all code runs in ring 0 */
.global gdt64_load
gdt64_load:
    lgdt gdt64_ptr
    ret
