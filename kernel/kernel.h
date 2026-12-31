/* Airlink OS kernel - common declarations (no external libraries) */
#ifndef KERNEL_H
#define KERNEL_H

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdbool.h>

#define AIRLINK_VERSION "1.2"
#define AIRLINK_CODENAME "Nova"
#define AIRLINK_NAME "Airlink OS"

/* ---------- port I/O ---------- */
static inline void outb(uint16_t p, uint8_t v) { __asm__ volatile("outb %0,%1" :: "a"(v), "Nd"(p)); }
static inline uint8_t inb(uint16_t p) { uint8_t v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline void outw(uint16_t p, uint16_t v) { __asm__ volatile("outw %0,%1" :: "a"(v), "Nd"(p)); }
static inline uint16_t inw(uint16_t p) { uint16_t v; __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline void outl(uint16_t p, uint32_t v) { __asm__ volatile("outl %0,%1" :: "a"(v), "Nd"(p)); }
static inline uint32_t inl(uint16_t p) { uint32_t v; __asm__ volatile("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline void io_wait(void) { outb(0x80, 0); }
static inline void cli(void) { __asm__ volatile("cli"); }
static inline void sti(void) { __asm__ volatile("sti"); }
static inline void hlt(void) { __asm__ volatile("hlt"); }
static inline uint64_t rdtsc(void) { uint32_t a, d; __asm__ volatile("rdtsc" : "=a"(a), "=d"(d)); return ((uint64_t)d << 32) | a; }

/* ---------- serial / logging ---------- */
void serial_init(void);
void serial_puts(const char *s);
void kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void panic(const char *msg);

/* ---------- cpu ---------- */
void cpu_init(void);            /* gdt, idt, pic, pit, rtc */
uint64_t ktime_ms(void);        /* milliseconds since boot */
uint64_t ktime_unix(void);      /* unix seconds */
void ktime_sleep_ms(uint32_t ms);
void ktime_sleep_us(uint32_t us);
void cpu_reboot(void);
void cpu_poweroff(void);
uint64_t pmm_total_bytes(void);
uint64_t pmm_used_bytes(void);
void pmm_init(uint32_t mb_info_addr);

/* ---------- memory / strings (klibc, also used by apps) ---------- */
void *kmalloc(size_t n);
void *kzalloc(size_t n);
void *krealloc(void *p, size_t n);
void kfree(void *p);
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
int strcasecmp(const char *a, const char *b);
char *strcpy(char *d, const char *s);
char *strncpy(char *d, const char *s, size_t n);
char *strcat(char *d, const char *s);
char *strncat(char *d, const char *s, size_t n);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strstr(const char *h, const char *n);
char *strtok_r(char *s, const char *delim, char **save);
int atoi(const char *s);
long atol(const char *s);
unsigned long strtoul(const char *s, char **end, int base);
char *strdup(const char *s);
int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);
int snprintf(char *buf, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int sprintf(char *buf, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *));
int abs(int v);
uint32_t crc32(const void *data, size_t len);

/* float math (own implementations for freestanding code) */
float sqrtf(float x);
float fabsf(float x);
float floorf(float x);
float ceilf(float x);
float roundf(float x);
long lroundf(float x);
float powf(float x, float y);
float expf(float x);
float logf(float x);
float sinf(float x);
float cosf(float x);
double sqrt(double x);
double floor(double x);

/* ---------- framebuffer ---------- */
typedef struct {
    uint8_t *addr;
    uint32_t w, h, pitch, bpp;
    int present;      /* 1 if a linear framebuffer from the boot loader exists */
    char name[64];
} KFb;
extern KFb kfb;
void fb_init(uint64_t addr, uint32_t pitch, uint32_t w, uint32_t h, uint8_t bpp, uint8_t type);

/* ---------- input (PS/2) ---------- */
void ps2_init(void);
void input_handle_scancode(uint8_t sc);
void input_handle_mouse_packet(const uint8_t *p, int len);
void input_mouse_event(int dx, int dy, int buttons, int wheel);
void input_handle_scancode(uint8_t sc);

/* ---------- PCI ---------- */
typedef struct {
    uint8_t bus, slot, func;
    uint16_t vendor, device;
    uint8_t class, subclass, progif;
    uint32_t bar[6];
    uint8_t irq;
} PciDev;
int kpci_scan(PciDev *out, int max);
uint32_t kpci_read32(const PciDev *d, uint8_t off);
void kpci_write32(const PciDev *d, uint8_t off, uint32_t v);
void kpci_enable_bus_master(const PciDev *d);
uint64_t kpci_bar_addr(const PciDev *d, int bar, uint32_t *size_out);
extern PciDev kpci_first_gpu;
extern int kpci_has_gpu;

/* ---------- audio (HDA, own driver) ---------- */
int hda_init(void);
int hda_play_tone(void);
extern int audio_has_card, audio_has_ctl, audio_muted;
extern char audio_card_name[80], audio_ctl_name[40];
int audio_init(void);
int audio_volume_get(void);
int audio_volume_set(int pct);
int audio_mute_set(int muted);
int audio_play_chime(void);

/* ---------- network (own e1000 driver + own stack) ---------- */
int net_init(void);
int ata_init(void);
int ata_present_flag(void);
int diskfs_format(void);
int diskfs_mount(void);
int diskfs_is_mounted(void);
int diskfs_read_file(const char *name, void *buf, uint32_t maxsize, uint32_t *out_size);
int diskfs_write_file(const char *name, const void *buf, uint32_t size);
int diskfs_delete_file(const char *name);
int diskfs_list(char *out, int max);
void diskfs_enumerate(void (*cb)(const char *name, uint32_t size));
int linux_compat_detect(const void *data, uint32_t size);
int linux_compat_syscall(int num, long a1, long a2, long a3);
uint64_t ata_sector_count(void);
int ata_read(uint64_t lba, uint32_t count, void *buf);
int ata_write(uint64_t lba, uint32_t count, const void *buf);
void net_poll(void);
extern int net_present;
extern int net_link;
extern char net_driver[32];
extern char net_ifname[16];
extern uint8_t net_mac[6];
extern uint32_t net_ip, net_mask, net_gw, net_dns; /* network byte order */
extern int net_dhcp_state; /* 0 none, 1 discovering, 2 bound */
int net_dhcp_start(void);
int net_ping(uint32_t ip_be, int seq, int timeout_ms);
int net_dns_resolve(const char *name, uint32_t *ip_out);
int tcp_connect(uint32_t ip, uint16_t port);
int tcp_send_data(const void *data, int len);
int tcp_recv_data(void *buf, int max, int timeout_ms);
void tcp_close_conn(void);
int tcp_is_connected(void);
int net_http_get(const char *url, void *buf, int maxsize);
void ip_to_str(uint32_t ip, char *buf, int n);
void net_mac_str(char *out18);
uint32_t ip_parse(const char *s);

/* ---------- filesystem (ramfs image in memory) ---------- */
typedef struct { char name[64]; int isdir; uint32_t size; } KDirEnt;
int kfs_init(const void *img, uint32_t size);
int kfs_list(const char *path, KDirEnt *out, int max);
int kfs_read(const char *path, void *buf, uint32_t max);
uint8_t *kfs_map(const char *path, uint32_t *size);
int kfs_write(const char *path, const void *data, uint32_t len);
int kfs_mkdir(const char *path);
int kfs_unlink(const char *path);
int kfs_stat(const char *path, int *isdir, uint32_t *size);
int kfs_exists(const char *path);
void kfs_load_from_disk(void);

/* built-in apps */
int browser_main(int argc, char **argv);
int hello_main(int argc, char **argv);
int kfs_read_text(const char *path, char *buf, int max, int *len);
void kfs_normalize(const char *cwd, const char *arg, char *out, int n);
void kfs_default_cwd(char *out, int n);

/* ---------- threading (cooperative kernel threads) ---------- */
void kthread_init(void);
int kthread_active(void);
int kthread_spawn(const char *name, void (*fn)(void *), void *arg);
void kthread_yield(void);
void kthread_sleep_ms(uint32_t ms);
void kthread_exit(void);
int kthread_status(char *out, int max);
int term_exec_capture(const char *line, char *out, int max);

/* ---------- misc ---------- */
uint64_t get_ticks(void);

#endif
