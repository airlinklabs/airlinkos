/* Airlink OS - CPU setup: serial, IDT, PIC, PIT, RTC, physical memory, power control. */
#include "kernel.h"

/* ------------------------------------------------------------------ */
/* serial console                                                      */
/* ------------------------------------------------------------------ */
#define COM1 0x3F8
void serial_init(void) {
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x80);
    outb(COM1 + 0, 0x01); /* 115200 baud */
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);
    outb(COM1 + 2, 0xC7);
    outb(COM1 + 4, 0x0B);
}
void serial_puts(const char *s) {
    for (; *s; s++) {
        if (*s == '\n') outb(COM1, '\r');
        outb(COM1, (uint8_t)*s);
    }
}
void kprintf(const char *fmt, ...) {
    char buf[1024];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    serial_puts(buf);
}
void panic(const char *msg) {
    kprintf("\n*** AIRLINK PANIC: %s ***\n", msg);
    cli();
    for (;;) hlt();
}

/* ------------------------------------------------------------------ */
/* IDT + PIC                                                           */
/* ------------------------------------------------------------------ */
typedef struct __attribute__((packed)) { uint16_t off_lo; uint16_t sel; uint8_t ist; uint8_t attr; uint16_t off_mid; uint32_t off_hi; uint32_t zero; } IdtEntry;
typedef struct __attribute__((packed)) { uint16_t limit; uint64_t base; } IdtPtr;
typedef struct __attribute__((packed)) { uint64_t r15,r14,r13,r12,r11,r10,r9,r8,rbp,rdi,rsi,rdx,rcx,rbx,rax; uint64_t vector; uint64_t err; uint64_t rip, cs, rflags; } Regs;

static IdtEntry idt[256];
static IdtPtr idt_ptr;

#define DECL_ISR(n) extern void isr##n(void);
DECL_ISR(0) DECL_ISR(1) DECL_ISR(2) DECL_ISR(3) DECL_ISR(4) DECL_ISR(5) DECL_ISR(6) DECL_ISR(7)
DECL_ISR(8) DECL_ISR(9) DECL_ISR(10) DECL_ISR(11) DECL_ISR(12) DECL_ISR(13) DECL_ISR(14) DECL_ISR(15)
DECL_ISR(16) DECL_ISR(17) DECL_ISR(18) DECL_ISR(19) DECL_ISR(20) DECL_ISR(21) DECL_ISR(22) DECL_ISR(23)
DECL_ISR(24) DECL_ISR(25) DECL_ISR(26) DECL_ISR(27) DECL_ISR(28) DECL_ISR(29) DECL_ISR(30) DECL_ISR(31)
#define DECL_IRQ(n) extern void irq##n(void);
DECL_IRQ(0) DECL_IRQ(1) DECL_IRQ(2) DECL_IRQ(3) DECL_IRQ(4) DECL_IRQ(5) DECL_IRQ(6) DECL_IRQ(7)
DECL_IRQ(8) DECL_IRQ(9) DECL_IRQ(10) DECL_IRQ(11) DECL_IRQ(12) DECL_IRQ(13) DECL_IRQ(14) DECL_IRQ(15)

static void idt_set(int vec, void (*fn)(void)) {
    uint64_t a = (uint64_t)fn;
    idt[vec].off_lo = (uint16_t)(a & 0xFFFF);
    idt[vec].sel = 0x08;
    idt[vec].ist = 0;
    idt[vec].attr = 0x8E;
    idt[vec].off_mid = (uint16_t)((a >> 16) & 0xFFFF);
    idt[vec].off_hi = (uint32_t)(a >> 32);
    idt[vec].zero = 0;
}

static void pic_init(void) {
    outb(0x20, 0x11); io_wait();
    outb(0xA0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait();
    outb(0xA1, 0x28); io_wait();
    outb(0x21, 0x04); io_wait();
    outb(0xA1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait();
    outb(0xA1, 0x01); io_wait();
    /* unmask: timer, keyboard, cascade, mouse */
    outb(0x21, (uint8_t)~((1 << 0) | (1 << 1) | (1 << 2)));
    outb(0xA1, (uint8_t)~(1 << 4));
}

static volatile uint64_t g_ticks = 0;
static uint64_t g_boot_unix = 0;

static int cmos_read(uint8_t reg) { outb(0x70, reg); return inb(0x71); }
static uint64_t rtc_unix_now(void) {
    while (cmos_read(0x0A) & 0x80) {}
    int sec = cmos_read(0x00), min = cmos_read(0x02), hour = cmos_read(0x04), day = cmos_read(0x07), mon = cmos_read(0x08), year = cmos_read(0x09);
    int regb = cmos_read(0x0B);
    if (!(regb & 0x04)) {
        sec = (sec & 15) + ((sec >> 4) * 10);
        min = (min & 15) + ((min >> 4) * 10);
        hour = (hour & 15) + ((hour >> 4) * 10);
        day = (day & 15) + ((day >> 4) * 10);
        mon = (mon & 15) + ((mon >> 4) * 10);
        year = (year & 15) + ((year >> 4) * 10);
    }
    if (!(regb & 0x02) && (hour & 0x80)) hour = ((hour & 0x7F) + 12) % 24;
    int y = 2000 + year;
    if (mon < 1) mon = 1; if (day < 1) day = 1;
    /* days from civil (Howard Hinnant's algorithm) */
    int yy = y - (mon <= 2);
    long era = (yy >= 0 ? yy : yy - 399) / 400;
    long yoe = yy - era * 400;
    long doy = (153 * (mon + (mon > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long days = era * 146097 + doe - 719468;
    return (uint64_t)days * 86400 + (uint64_t)hour * 3600 + (uint64_t)min * 60 + (uint64_t)sec;
}

static const char *exc_names[32] = {
    "divide error", "debug", "NMI", "breakpoint", "overflow", "bound range", "invalid opcode", "device not available",
    "double fault", "coprocessor segment", "invalid TSS", "segment not present", "stack fault", "general protection",
    "page fault", "reserved", "x87 error", "alignment check", "machine check", "SIMD error", "virtualization",
    "control protection", "reserved", "reserved", "reserved", "reserved", "reserved", "reserved", "hypervisor injection",
    "VMM communication", "security", "reserved"
};

void isr_handler(Regs *r) {
    uint64_t v = r->vector;
    if (v < 32) {
        uint64_t cr2 = 0;
        if (v == 14) __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        kprintf("\n*** AIRLINK EXCEPTION %lu: %s, err=%lx rip=%lx cs=%lx rflags=%lx cr2=%lx ***\n",
                v, exc_names[v], r->err, r->rip, r->cs, r->rflags, cr2);
        kprintf("rax=%lx rbx=%lx rcx=%lx rdx=%lx rsi=%lx rdi=%lx\n", r->rax, r->rbx, r->rcx, r->rdx, r->rsi, r->rdi);
        cli();
        for (;;) hlt();
    }
    if (v == 32) {
        g_ticks++;
    } else if (v == 33) {
        extern void ps2_kbd_irq(void);
        ps2_kbd_irq();
    } else if (v == 44) {
        extern void ps2_mouse_irq(void);
        ps2_mouse_irq();
    }
    outb(0x20, 0x20);
    if (v >= 40) outb(0xA0, 0x20);
}

/* ------------------------------------------------------------------ */
/* physical memory: bump allocator over Multiboot2 memory map          */
/* ------------------------------------------------------------------ */
typedef struct { uint64_t base, len; } Region;
static Region pmm_regions[64];
static int pmm_nregions = 0;
static uint64_t pmm_cur = 0, pmm_cur_end = 0, pmm_used = 0, pmm_total = 0;
extern char __kernel_end[];

static uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) & ~(a - 1); }

void pmm_init_range(uint64_t reserved_end) {
    uint64_t start = align_up(reserved_end, 4096);
    if (start < 0x100000) start = 0x100000;
    int best = -1;
    for (int i = 0; i < pmm_nregions; i++) {
        uint64_t b = pmm_regions[i].base, e = b + pmm_regions[i].len;
        pmm_total += pmm_regions[i].len;
        if (b <= start && e > start + (4u << 20)) { best = i; break; }
        if (best < 0 && b >= start && e - b > (16u << 20)) best = i;
    }
    if (best < 0) { panic("no usable memory region"); return; }
    pmm_cur = (pmm_regions[best].base <= start && start < pmm_regions[best].base + pmm_regions[best].len)
                  ? start : align_up(pmm_regions[best].base, 4096);
    pmm_cur_end = pmm_regions[best].base + pmm_regions[best].len;
}
void pmm_add_region(uint64_t base, uint64_t len) {
    if (pmm_nregions < 64) { pmm_regions[pmm_nregions].base = base; pmm_regions[pmm_nregions].len = len; pmm_nregions++; }
}
void *pmm_alloc_pages(size_t bytes) {
    bytes = (bytes + 4095) & ~(size_t)4095;
    if (pmm_cur + bytes > pmm_cur_end) {
        /* move to the next region above the current one */
        uint64_t next_base = ~0ULL, next_end = 0;
        for (int i = 0; i < pmm_nregions; i++) {
            uint64_t b = align_up(pmm_regions[i].base, 4096), e = pmm_regions[i].base + pmm_regions[i].len;
            if (b >= pmm_cur_end && e - b >= bytes && b < next_base) { next_base = b; next_end = e; }
            if (b <= pmm_cur_end && e > pmm_cur_end && e - pmm_cur_end >= bytes && pmm_cur_end >= pmm_regions[i].base && next_base == ~0ULL) { next_base = align_up(pmm_cur_end, 4096); next_end = e; }
        }
        if (next_base == ~0ULL) return NULL;
        pmm_cur = next_base; pmm_cur_end = next_end;
    }
    void *p = (void *)pmm_cur;
    pmm_cur += bytes;
    pmm_used += bytes;
    return p;
}
uint64_t pmm_total_bytes(void) { return pmm_total; }
uint64_t pmm_used_bytes(void) { return pmm_used; }

/* ------------------------------------------------------------------ */
/* time                                                                */
/* ------------------------------------------------------------------ */
uint64_t get_ticks(void) { return g_ticks; } /* 100 Hz */
uint64_t ktime_ms(void) { return g_ticks * 10; }
uint64_t ktime_unix(void) { return g_boot_unix + g_ticks / 100; }
void ktime_sleep_ms(uint32_t ms) {
    if (kthread_active()) { kthread_sleep_ms(ms); return; }
    uint64_t target = g_ticks + (ms + 9) / 10;
    while (g_ticks < target) hlt();
}

/* ------------------------------------------------------------------ */
/* power / reboot (ACPI + chipset fallbacks)                           */
/* ------------------------------------------------------------------ */
static uint8_t *scan_rsdp(uint8_t *start, uint8_t *end) {
    for (uint8_t *p = start; p + 20 <= end; p += 16)
        if (!memcmp(p, "RSD PTR ", 8)) return p;
    return NULL;
}
static void *acpi_find_table(void *rsdt, const char *sig) {
    uint8_t *r = (uint8_t *)rsdt;
    if (memcmp(r, "RSDT", 4)) return NULL;
    uint32_t len = *(uint32_t *)(r + 4);
    uint32_t count = (len - 36) / 4;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t *t = (uint8_t *)(uint64_t)(*(uint32_t *)(r + 36 + i * 4));
        if (!memcmp(t, sig, 4)) return t;
    }
    return NULL;
}
static uint8_t *g_rsdp = NULL;
void cpu_set_rsdp(uint64_t p) { g_rsdp = (uint8_t *)p; }

void cpu_poweroff(void) {
    cli();
    /* RSDP from the boot loader, or scan legacy BIOS memory areas */
    uint8_t *rsdp = g_rsdp;
    if (!rsdp || memcmp(rsdp, "RSD PTR ", 8)) rsdp = scan_rsdp((uint8_t *)0xE0000, (uint8_t *)0x100000);
    if (!rsdp) {
        uint16_t ebda = *(uint16_t *)0x40E;
        if (ebda) rsdp = scan_rsdp((uint8_t *)(uint64_t)ebda, (uint8_t *)(uint64_t)(ebda + 1024));
    }
    if (rsdp) {
        uint8_t *rsdt = (uint8_t *)(uint64_t)(*(uint32_t *)(rsdp + 16));
        if (*(uint64_t *)(rsdp + 8) >= 2) { /* ACPI 2.0+: prefer XSDT if RSDT pointer is unusable */
            uint64_t xsdt = *(uint64_t *)(rsdp + 24);
            if (!rsdt && xsdt) rsdt = (uint8_t *)xsdt;
        }
        uint8_t *fadt = (uint8_t *)acpi_find_table(rsdt, "FACP");
        if (fadt) {
            uint32_t pm1a = *(uint32_t *)(fadt + 64);
            if (pm1a) {
                for (uint16_t v = 0; v < 8; v++) {
                    outw((uint16_t)pm1a, (uint16_t)((v << 10) | (1 << 13)));
                    for (volatile int i = 0; i < 2000000; i++) {}
                }
            }
        }
    }
    /* QEMU/Bochs specific ACPI shutdown port fallback */
    outw(0x604, 0x2000);
    outw(0xB004, 0x2000);
    for (;;) { cli(); hlt(); }
}
void cpu_reboot(void) {
    cli();
    for (volatile int i = 0; i < 1000000; i++) {}
    outb(0xCF9, 0x06); /* reset control register */
    for (volatile int i = 0; i < 1000000; i++) {}
    outb(0x64, 0xFE); /* keyboard controller reset */
    for (volatile int i = 0; i < 1000000; i++) {}
    /* triple fault */
    IdtPtr zero = { 0, 0 };
    __asm__ volatile("lidt %0" :: "m"(zero));
    __asm__ volatile("int $3");
    for (;;) hlt();
}

/* ------------------------------------------------------------------ */
void cpu_init(void) {
    /* IDT */
    for (int i = 0; i < 256; i++) idt[i] = (IdtEntry){0};
    void (*exc[32])(void) = { isr0, isr1, isr2, isr3, isr4, isr5, isr6, isr7, isr8, isr9, isr10, isr11, isr12, isr13, isr14, isr15,
                              isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23, isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31 };
    for (int i = 0; i < 32; i++) idt_set(i, exc[i]);
    void (*irqs[16])(void) = { irq0, irq1, irq2, irq3, irq4, irq5, irq6, irq7, irq8, irq9, irq10, irq11, irq12, irq13, irq14, irq15 };
    for (int i = 0; i < 16; i++) idt_set(32 + i, irqs[i]);
    idt_ptr.limit = sizeof(idt) - 1;
    idt_ptr.base = (uint64_t)&idt;
    __asm__ volatile("lidt %0" :: "m"(idt_ptr));
    pic_init();
    /* PIT: 100 Hz */
    uint16_t div = (uint16_t)(1193182 / 100);
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(div & 0xFF));
    outb(0x40, (uint8_t)(div >> 8));
    g_boot_unix = rtc_unix_now();
    sti();
}
