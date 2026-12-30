/* Airlink OS - ATA/IDE disk driver (PIO mode, primary master). */
#include "kernel.h"

#define ATA_DATA       0x1F0
#define ATA_ERROR      0x1F1
#define ATA_SECCOUNT   0x1F2
#define ATA_LBA_LOW    0x1F3
#define ATA_LBA_MID    0x1F4
#define ATA_LBA_HIGH   0x1F5
#define ATA_DRIVE      0x1F6
#define ATA_STATUS     0x1F7
#define ATA_COMMAND    0x1F7
#define ATA_ALTSTATUS  0x3F6

#define ATA_SR_BSY     0x80
#define ATA_SR_DRDY    0x40
#define ATA_SR_DRQ     0x08
#define ATA_SR_ERR     0x01

#define ATA_CMD_READ   0x20
#define ATA_CMD_WRITE  0x30
#define ATA_CMD_IDENT  0xEC

static int ata_present = 0;
static uint64_t ata_sectors = 0;   /* total LBA28 sectors */
static char ata_model[41] = "none";

static void ata_wait_bsy(void) {
    while (inb(ATA_STATUS) & ATA_SR_BSY) { }
}
static void ata_wait_drq(void) {
    while (!(inb(ATA_STATUS) & ATA_SR_DRQ)) { }
}

int ata_init(void) {
    /* select primary master */
    outb(ATA_DRIVE, 0xA0);
    ktime_sleep_ms(1);
    /* IDENTIFY */
    outb(ATA_SECCOUNT, 0);
    outb(ATA_LBA_LOW, 0);
    outb(ATA_LBA_MID, 0);
    outb(ATA_LBA_HIGH, 0);
    outb(ATA_COMMAND, ATA_CMD_IDENT);
    /* wait */
    uint8_t st = inb(ATA_STATUS);
    if (st == 0) { ata_present = 0; return -1; }
    ata_wait_bsy();
    if (inb(ATA_STATUS) & ATA_SR_ERR) { ata_present = 0; return -1; }
    ata_wait_drq();
    /* read 256 words */
    uint16_t buf[256];
    for (int i = 0; i < 256; i++) buf[i] = inw(ATA_DATA);
    /* sectors (LBA28): words 60-61 */
    ata_sectors = ((uint64_t)buf[61] << 16) | buf[60];
    /* model: words 27-46, byte-swapped */
    for (int i = 0; i < 20; i++) {
        uint16_t w = buf[27 + i];
        ata_model[i*2]   = (char)(w >> 8);
        ata_model[i*2+1] = (char)(w & 0xFF);
    }
    ata_model[40] = 0;
    /* trim trailing spaces */
    for (int i = 39; i >= 0 && ata_model[i] == ' '; i--) ata_model[i] = 0;
    ata_present = 1;
    kprintf("[ata] disk present: %s, %lu sectors (%lu MB)\n", ata_model, (unsigned long)ata_sectors, (unsigned long)(ata_sectors * 512 / (1024*1024)));
    return 0;
}

int ata_present_flag(void) { return ata_present; }
uint64_t ata_sector_count(void) { return ata_sectors; }

int ata_read(uint64_t lba, uint32_t count, void *buf) {
    if (!ata_present || lba + count > ata_sectors) return -1;
    uint8_t *p = (uint8_t *)buf;
    for (uint32_t s = 0; s < count; s++) {
        ata_wait_bsy();
        outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
        outb(ATA_SECCOUNT, 1);
        outb(ATA_LBA_LOW,  (uint8_t)(lba & 0xFF));
        outb(ATA_LBA_MID,  (uint8_t)((lba >> 8) & 0xFF));
        outb(ATA_LBA_HIGH, (uint8_t)((lba >> 16) & 0xFF));
        outb(ATA_COMMAND, ATA_CMD_READ);
        ata_wait_bsy();
        if (inb(ATA_STATUS) & ATA_SR_ERR) return -1;
        ata_wait_drq();
        for (int i = 0; i < 256; i++) {
            uint16_t w = inw(ATA_DATA);
            p[s*512 + i*2]   = (uint8_t)(w & 0xFF);
            p[s*512 + i*2+1] = (uint8_t)(w >> 8);
        }
        lba++;
    }
    return 0;
}

int ata_write(uint64_t lba, uint32_t count, const void *buf) {
    if (!ata_present || lba + count > ata_sectors) return -1;
    const uint8_t *p = (const uint8_t *)buf;
    for (uint32_t s = 0; s < count; s++) {
        ata_wait_bsy();
        outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
        outb(ATA_SECCOUNT, 1);
        outb(ATA_LBA_LOW,  (uint8_t)(lba & 0xFF));
        outb(ATA_LBA_MID,  (uint8_t)((lba >> 8) & 0xFF));
        outb(ATA_LBA_HIGH, (uint8_t)((lba >> 16) & 0xFF));
        outb(ATA_COMMAND, ATA_CMD_WRITE);
        ata_wait_bsy();
        if (inb(ATA_STATUS) & ATA_SR_ERR) return -1;
        ata_wait_drq();
        for (int i = 0; i < 256; i++) {
            uint16_t w = (uint16_t)p[s*512 + i*2] | ((uint16_t)p[s*512 + i*2+1] << 8);
            outw(ATA_DATA, w);
        }
        /* flush cache */
        outb(ATA_COMMAND, 0xE7);
        ata_wait_bsy();
        lba++;
    }
    return 0;
}