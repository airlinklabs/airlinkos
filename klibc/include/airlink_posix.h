/* Airlink OS - minimal freestanding C library interface used by the desktop programs. */
#ifndef AIRLINK_POSIX_H
#define AIRLINK_POSIX_H

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdbool.h>

/* string.h */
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
char *strdup(const char *s);

/* stdlib.h */
void *kmalloc(size_t n);
void *kzalloc(size_t n);
void *krealloc(void *p, size_t n);
void kfree(void *p);
static inline void *malloc(size_t n) { return kmalloc(n); }
static inline void *calloc(size_t a, size_t b) { return kzalloc(a * b); }
static inline void *realloc(void *p, size_t n) { return krealloc(p, n); }
static inline void free(void *p) { kfree(p); }
int atoi(const char *s);
long atol(const char *s);
unsigned long strtoul(const char *s, char **end, int base);
int abs(int v);
void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *));
char *getenv(const char *name);
void exit(int code) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));

/* stdio.h */
int snprintf(char *buf, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int sprintf(char *buf, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);
void kprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
typedef struct { const uint8_t *data; int size, pos; } FILE;
FILE *fopen(const char *path, const char *mode);
size_t fread(void *ptr, size_t size, size_t n, FILE *f);
size_t fwrite(const void *ptr, size_t size, size_t n, FILE *f);
int fseek(FILE *f, long off, int whence);
long ftell(FILE *f);
int fclose(FILE *f);
char *fgets(char *s, int n, FILE *f);
int fgetc(FILE *f);
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

/* math.h */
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
double ceil(double x);
double fmod(double x, double y);
double pow(double x, double y);
double acos(double x);
double cos(double x);
double sin(double x);
double atan2(double y, double x);
double tan(double x);
double exp(double x);
double log(double x);
static inline double fabs(double x) { return x < 0 ? -x : x; }
static inline float fabs_float(float x) { return x < 0 ? -x : x; }
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ctype.h */
static inline int isdigit(int c) { return c >= '0' && c <= '9'; }
static inline int isalpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static inline int isalnum(int c) { return isalpha(c) || isdigit(c); }
static inline int isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
static inline int isupper(int c) { return c >= 'A' && c <= 'Z'; }
static inline int islower(int c) { return c >= 'a' && c <= 'z'; }
static inline int isprint(int c) { return c >= 32 && c < 127; }
static inline int toupper(int c) { return islower(c) ? c - 32 : c; }
static inline int tolower(int c) { return isupper(c) ? c + 32 : c; }

/* time.h */
typedef long time_t;
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
time_t time(time_t *t);
struct tm *localtime_r(const time_t *t, struct tm *out);
size_t strftime(char *buf, size_t max, const char *fmt, const struct tm *tm);

/* errno */
extern int errno;
#define EPERM 1
#define ENOENT 2
#define EIO 5
#define EAGAIN 11
#define ENOMEM 12
#define EACCES 13
#define EEXIST 17
#define ENOTDIR 20
#define EISDIR 21
#define EINVAL 22
#define ENOSYS 38
char *strerror(int e);

/* unistd.h */
typedef int pid_t;
typedef long ssize_t;
void kset_user(const char *user, int uid, int gid, const char *home);
const char *kget_user(void);
const char *kget_home(void);
uint64_t ktime_ms(void);
uint64_t ktime_unix(void);
void ktime_sleep_ms(uint32_t ms);
void ktime_sleep_us(uint32_t us);
#ifndef assert
#define assert(x) ((void)0)
#endif
typedef unsigned int uid_t;
typedef unsigned int gid_t;
int getuid(void);
int getgid(void);
int usleep(unsigned int usec);
unsigned int sleep(unsigned int sec);
int gethostname(char *buf, size_t n);
void kset_user(const char *user, int uid, int gid, const char *home);
const char *kget_user(void);
const char *kget_home(void);

/* fcntl / unistd file I/O over ramfs */
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0100
#define O_TRUNC 01000
int open(const char *path, int flags, ...);
int read(int fd, void *buf, size_t n);
int write(int fd, const void *buf, size_t n);
int close(int fd);
long lseek(int fd, long off, int whence);

/* sys/stat.h */
struct stat { unsigned int st_mode; long st_size; };
#define S_IFMT 0170000
#define S_IFDIR 0040000
#define S_IFREG 0100000
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
int stat(const char *path, struct stat *st);
int mkdir(const char *path, unsigned int mode);
int rmdir(const char *path);
int unlink(const char *path);

/* dirent.h */
struct dirent { char d_name[64]; int d_type; };
typedef struct { struct dirent ents[160]; int n, pos; } DIR;
DIR *opendir(const char *path);
struct dirent *readdir(DIR *d);
int closedir(DIR *d);

/* sys/utsname.h */
struct utsname { char sysname[32], nodename[32], release[64], version[64], machine[32]; };
int uname(struct utsname *u);

/* signal.h (single task kernel, signals are no-ops) */
typedef void (*sighandler_t)(int);
#define SIG_IGN ((sighandler_t)1)
#define SIG_DFL ((sighandler_t)0)
#define SIGPIPE 13
#define SIGINT 2
#define SIGTERM 15
#define SIGCHLD 17
#define SIGSEGV 11
#define SIGBUS 7
#define SIGABRT 6
#define SIGFPE 8
#define SIGHUP 1
sighandler_t signal(int sig, sighandler_t h);

/* sys/reboot.h */
int reboot(int cmd);

/* ip helpers (kernel network stack) */
int net_dhcp_start(void);
void net_poll(void);
extern int net_present, net_link, net_dhcp_state;
extern char net_driver[32], net_ifname[16];
extern uint8_t net_mac[6];
extern uint32_t net_ip, net_mask, net_gw, net_dns;
int net_ping(uint32_t ip, int seq, int timeout_ms);
int net_dns_resolve(const char *name, uint32_t *ip_out);
void ip_to_str(uint32_t ip, char *buf, int n);
uint32_t ip_parse(const char *s);
void net_mac_str(char *out18);

/* power requests (desktop -> display manager) */
void power_request(const char *what);
int power_take_request(char *out, int n);
int power_pending(void);
void sync_all(void);
void cpu_reboot(void);
void cpu_poweroff(void);

#endif
