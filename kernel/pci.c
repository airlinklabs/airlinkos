/* Airlink OS - PCI bus enumeration and configuration space access. */
#include "kernel.h"

PciDev kpci_first_gpu;
int kpci_has_gpu = 0;

static uint32_t cfg_addr(uint8_t bus, uint8_t slot, uint8_t func, uint8_t off) {
    return 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)slot << 11) | ((uint32_t)func << 8) | (off & 0xFC);
}
uint32_t kpci_read32(const PciDev *d, uint8_t off) {
    outl(0xCF8, cfg_addr(d->bus, d->slot, d->func, off));
    return inl(0xCFC);
}
void kpci_write32(const PciDev *d, uint8_t off, uint32_t v) {
    outl(0xCF8, cfg_addr(d->bus, d->slot, d->func, off));
    outl(0xCFC, v);
}
void kpci_enable_bus_master(const PciDev *d) {
    uint32_t cmd = kpci_read32(d, 4);
    kpci_write32(d, 4, cmd | 0x06); /* memory space + bus master */
}

int kpci_scan(PciDev *out, int max) {
    int n = 0;
    kpci_has_gpu = 0;
    for (int bus = 0; bus < 256 && n < max; bus++) {
        for (int slot = 0; slot < 32 && n < max; slot++) {
            for (int func = 0; func < 8 && n < max; func++) {
                outl(0xCF8, cfg_addr((uint8_t)bus, (uint8_t)slot, (uint8_t)func, 0));
                uint32_t id = inl(0xCFC);
                if ((id & 0xFFFF) == 0xFFFF) { if (func == 0) break; continue; }
                PciDev *d = &out[n];
                memset(d, 0, sizeof(*d));
                d->bus = (uint8_t)bus; d->slot = (uint8_t)slot; d->func = (uint8_t)func;
                d->vendor = (uint16_t)(id & 0xFFFF);
                d->device = (uint16_t)(id >> 16);
                uint32_t cls = kpci_read32(d, 8);
                d->class = (uint8_t)(cls >> 24);
                d->subclass = (uint8_t)(cls >> 16);
                d->progif = (uint8_t)(cls >> 8);
                d->irq = (uint8_t)(kpci_read32(d, 0x3C) & 0xFF);
                for (int b = 0; b < 6; b++) d->bar[b] = kpci_read32(d, (uint8_t)(0x10 + b * 4));
                if (!kpci_has_gpu && d->class == 0x03) { kpci_has_gpu = 1; kpci_first_gpu = *d; }
                n++;
                if (func == 0) {
                    uint32_t hdr = kpci_read32(d, 0x0C);
                    if (!((hdr >> 16) & 0x80)) break; /* not multi-function */
                }
            }
        }
    }
    return n;
}

uint64_t kpci_bar_addr(const PciDev *d, int bar, uint32_t *size_out) {
    uint32_t orig = d->bar[bar];
    if (orig & 1) return 0; /* I/O port BAR */
    uint8_t off = (uint8_t)(0x10 + bar * 4);
    kpci_write32(d, off, 0xFFFFFFF0u);
    uint32_t mask = kpci_read32(d, off);
    kpci_write32(d, off, orig);
    if (size_out) *size_out = mask ? (~(mask & ~0xFu) + 1) : 0;
    uint64_t addr = orig & ~0xFu;
    if (((orig >> 1) & 3) == 2 && bar < 5) addr |= ((uint64_t)d->bar[bar + 1]) << 32;
    return addr;
}
