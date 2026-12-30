/* Airlink OS - kmain: parse Multiboot2 info, bring up hardware, start the desktop. */
#include "kernel.h"
#include "apps/airlink_apps.h"

extern char __kernel_end[];
extern void pmm_init_range(uint64_t reserved_end);
extern void pmm_add_region(uint64_t base, uint64_t len);
extern void cpu_set_rsdp(uint64_t p);

#define MB2_BOOT_MAGIC 0x36D76289

static uint64_t module_start = 0, module_end = 0;
static int have_module = 0;

static void parse_mb2(uint32_t info_addr) {
    uint8_t *p = (uint8_t *)(uint64_t)info_addr;
    uint32_t total = *(uint32_t *)p;
    uint8_t *end = p + total;
    uint8_t *t = p + 8;
    while (t + 8 <= end) {
        uint32_t type = *(uint32_t *)t, size = *(uint32_t *)(t + 4);
        if (size < 8) break;
        if (type == 3) { /* module */
            uint64_t s = *(uint32_t *)(t + 8), e = *(uint32_t *)(t + 12);
            if (!have_module) { module_start = s; module_end = e; have_module = 1; }
        } else if (type == 8) { /* framebuffer info */
            uint64_t addr = *(uint64_t *)(t + 8);
            uint32_t pitch = *(uint32_t *)(t + 16), w = *(uint32_t *)(t + 20), h = *(uint32_t *)(t + 24);
            uint8_t bpp = *(uint8_t *)(t + 28), ftype = *(uint8_t *)(t + 29);
            fb_init(addr, pitch, w, h, bpp, ftype);
        } else if (type == 6) { /* memory map */
            uint32_t esz = *(uint32_t *)(t + 8);
            uint8_t *e = t + 16;
            while (e + esz <= t + size) {
                uint64_t base = *(uint64_t *)(e), len = *(uint64_t *)(e + 8);
                uint32_t mtype = *(uint32_t *)(e + 16);
                if (mtype == 1 && len > 0) pmm_add_region(base, len);
                e += esz;
            }
        } else if (type == 14) { /* ACPI RSDP */
            uint64_t rsdp = *(uint64_t *)(t + 8);
            if (!rsdp) rsdp = *(uint32_t *)(t + 8);
            cpu_set_rsdp(rsdp);
        }
        t += (size + 7) & ~7u;
    }
}

void kmain(uint32_t magic, uint32_t info_addr) {
    serial_init();
    serial_puts("\n[Airlink OS] kernel starting (from-scratch kernel)\n");
    if (magic != MB2_BOOT_MAGIC) {
        kprintf("bad multiboot2 magic: %x\n", magic);
        panic("not loaded by a Multiboot2 boot loader");
    }
    parse_mb2(info_addr);
    kprintf("[Airlink OS] framebuffer: %s present=%d\n", kfb.name, kfb.present);

    uint64_t reserved = (uint64_t)__kernel_end;
    if (have_module && module_end > reserved) reserved = module_end;
    pmm_init_range(reserved + (1u << 20));
    kprintf("[Airlink OS] physical memory: %lu MB\n", (unsigned long)(pmm_total_bytes() >> 20));

    cpu_init();
    ps2_init();

    if (have_module) {
        int rc = kfs_init((const void *)module_start, (uint32_t)(module_end - module_start));
        kprintf("[Airlink OS] ramfs image %lu KB, init=%d\n", (unsigned long)((module_end - module_start) >> 10), rc);
    } else {
        kprintf("[Airlink OS] WARNING: no ramfs module found\n");
    }

    hda_init();
    net_init();
    ata_init();
    diskfs_mount();
    kfs_load_from_disk();
    kprintf("[Airlink OS] audio: has_card=%d has_ctl=%d (%s)\n", audio_has_card, audio_has_ctl, audio_card_name);
    kprintf("[Airlink OS] network: present=%d link=%d (%s)\n", net_present, net_link, net_driver);

    kthread_init();   /* start the cooperative thread scheduler; desktop is thread 0 */
    desktop_start(); /* display manager + session, never returns except for reboot/poweroff */
    for (;;) hlt();
}
