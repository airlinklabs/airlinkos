/* Airlink OS - simple persistent disk filesystem (diskfs). */
#include "kernel.h"

#define DISKFS_MAGIC 0x4149524Bu  /* "AIRK" */
#define DISKFS_MAXFILES 128
#define DISKFS_NAMELEN  48

typedef struct {
    char name[DISKFS_NAMELEN];
    uint32_t size;       /* bytes */
    uint32_t start;      /* start sector */
    uint32_t flags;      /* 1 = used */
    uint32_t reserved;
} DiskFile;

typedef struct {
    uint32_t magic;
    uint32_t nfiles;
    uint32_t free_sector;  /* next free data sector */
    uint32_t total_sectors;
    uint8_t  pad[512 - 16];
} DiskSuper;

static DiskSuper super;
static DiskFile files[DISKFS_MAXFILES];
static int diskfs_mounted = 0;
static uint8_t sector_buf[512];

static int diskfs_read_super(void) {
    if (ata_read(0, 1, sector_buf) != 0) return -1;
    memcpy(&super, sector_buf, sizeof(DiskSuper));
    if (super.magic != DISKFS_MAGIC) return -1;
    /* read file table (sectors 1..) */
    int sectors_needed = (DISKFS_MAXFILES * sizeof(DiskFile) + 511) / 512;
    uint8_t *ft = (uint8_t *)files;
    for (int i = 0; i < sectors_needed; i++) {
        if (ata_read(1 + i, 1, sector_buf) != 0) return -1;
        memcpy(ft + i*512, sector_buf, 512);
    }
    return 0;
}

static int diskfs_write_super(void) {
    memset(sector_buf, 0, 512);
    memcpy(sector_buf, &super, sizeof(DiskSuper));
    if (ata_write(0, 1, sector_buf) != 0) return -1;
    int sectors_needed = (DISKFS_MAXFILES * sizeof(DiskFile) + 511) / 512;
    uint8_t *ft = (uint8_t *)files;
    for (int i = 0; i < sectors_needed; i++) {
        memcpy(sector_buf, ft + i*512, 512);
        if (ata_write(1 + i, 1, sector_buf) != 0) return -1;
    }
    return 0;
}

int diskfs_format(void) {
    if (!ata_present_flag()) return -1;
    uint64_t total = ata_sector_count();
    memset(&super, 0, sizeof(DiskSuper));
    super.magic = DISKFS_MAGIC;
    super.nfiles = 0;
    super.free_sector = 2 + (DISKFS_MAXFILES * sizeof(DiskFile) + 511) / 512;
    super.total_sectors = (uint32_t)total;
    memset(files, 0, sizeof(files));
    return diskfs_write_super();
}

int diskfs_mount(void) {
    if (!ata_present_flag()) return -1;
    if (diskfs_read_super() != 0) {
        /* not formatted: format now */
        if (diskfs_format() != 0) return -1;
    }
    diskfs_mounted = 1;
    kprintf("[diskfs] mounted: %u files, free sector %u\n", super.nfiles, super.free_sector);
    return 0;
}

int diskfs_is_mounted(void) { return diskfs_mounted; }

static DiskFile *diskfs_find(const char *name) {
    for (int i = 0; i < DISKFS_MAXFILES; i++) {
        if (files[i].flags & 1) {
            if (strncmp(files[i].name, name, DISKFS_NAMELEN) == 0) return &files[i];
        }
    }
    return NULL;
}

int diskfs_read_file(const char *name, void *buf, uint32_t maxsize, uint32_t *out_size) {
    if (!diskfs_mounted) return -1;
    DiskFile *f = diskfs_find(name);
    if (!f) return -1;
    uint32_t sz = f->size;
    if (sz > maxsize) sz = maxsize;
    uint32_t sectors = (f->size + 511) / 512;
    if (sectors == 0) sectors = 1;
    uint8_t *tmp = (uint8_t *)kmalloc(sectors * 512);
    if (!tmp) return -1;
    if (ata_read(f->start, sectors, tmp) != 0) { kfree(tmp); return -1; }
    memcpy(buf, tmp, sz);
    if (out_size) *out_size = f->size;
    kfree(tmp);
    return 0;
}

int diskfs_write_file(const char *name, const void *buf, uint32_t size) {
    if (!diskfs_mounted) return -1;
    DiskFile *f = diskfs_find(name);
    if (!f) {
        /* find free slot */
        for (int i = 0; i < DISKFS_MAXFILES; i++) {
            if (!(files[i].flags & 1)) { f = &files[i]; break; }
        }
        if (!f) return -1;
        memset(f, 0, sizeof(DiskFile));
        strncpy(f->name, name, DISKFS_NAMELEN - 1);
        f->start = super.free_sector;
        f->flags = 1;
        super.nfiles++;
    }
    uint32_t sectors = (size + 511) / 512;
    if (sectors == 0) sectors = 1;
    /* write data */
    uint8_t *tmp = (uint8_t *)kmalloc(sectors * 512);
    if (!tmp) return -1;
    memset(tmp, 0, sectors * 512);
    memcpy(tmp, buf, size);
    if (ata_write(f->start, sectors, tmp) != 0) { kfree(tmp); return -1; }
    kfree(tmp);
    f->size = size;
    super.free_sector = f->start + sectors;
    return diskfs_write_super();
}

int diskfs_delete_file(const char *name) {
    if (!diskfs_mounted) return -1;
    DiskFile *f = diskfs_find(name);
    if (!f) return -1;
    f->flags = 0;
    memset(f->name, 0, DISKFS_NAMELEN);
    super.nfiles--;
    return diskfs_write_super();
}

void diskfs_enumerate(void (*cb)(const char *name, uint32_t size)) {
    if (!diskfs_mounted) return;
    for (int i = 0; i < DISKFS_MAXFILES; i++) {
        if (files[i].flags & 1) cb(files[i].name, files[i].size);
    }
}

int diskfs_list(char *out, int max) {
    if (!diskfs_mounted) return -1;
    int pos = 0;
    for (int i = 0; i < DISKFS_MAXFILES && pos < max - 64; i++) {
        if (files[i].flags & 1) {
            pos += snprintf(out + pos, max - pos, "%s  (%u bytes)\n", files[i].name, files[i].size);
        }
    }
    return 0;
}