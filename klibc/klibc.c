/* Airlink OS - klibc runtime: file helpers, time, users, string to number, POSIX-like shims over ramfs. */
#include "airlink_posix.h"

/* keep in sync with kernel/kernel.h */
int kfs_read(const char *path, void *buf, uint32_t max);
uint8_t *kfs_map(const char *path, uint32_t *size);
int kfs_write(const char *path, const void *data, uint32_t len);
int kfs_mkdir(const char *path);
int kfs_unlink(const char *path);
int kfs_stat(const char *path, int *isdir, uint32_t *size);
int kfs_exists(const char *path);
int kfs_list(const char *path, void *out, int max);
typedef struct { char name[64]; int isdir; uint32_t size; } KDirEnt;
void kfs_normalize(const char *cwd, const char *arg, char *out, int n);
uint64_t ktime_unix(void);
void ktime_sleep_ms(uint32_t ms);
void cpu_reboot(void);
void cpu_poweroff(void);
void ktime_sleep_us(uint32_t us);

int errno = 0;

char *strerror(int e) {
    switch (e) {
    case ENOENT: return "No such file or directory";
    case EPERM: return "Operation not permitted";
    case EACCES: return "Permission denied";
    case EEXIST: return "File exists";
    case EISDIR: return "Is a directory";
    case ENOTDIR: return "Not a directory";
    case ENOMEM: return "Out of memory";
    case EINVAL: return "Invalid argument";
    case ENOSYS: return "Function not implemented";
    default: return "Error";
    }
}

/* double-precision math wrappers (used by the stb single-header libs) */
double ceil(double x) { long long i = (long long)x; if ((double)i < x) i++; return (double)i; }
double fmod(double x, double y) { if (y == 0) return 0; long long q = (long long)(x / y); return x - (double)q * y; }
double pow(double x, double y) { return (double)powf((float)x, (float)y); }
static double katan(double z) {
    if (z > 1.0) return 1.5707963267948966 - katan(1.0 / z);
    if (z < -1.0) return -1.5707963267948966 - katan(1.0 / z);
    double z2 = z * z;
    return z * (0.99997726 - z2 * (0.33262347 - z2 * (0.19354346 - z2 * (0.11643287 - z2 * (0.05265332 - z2 * 0.01172120)))));
}
double atan2(double y, double x) {
    if (x > 0) return katan(y / x);
    if (x < 0) return katan(y / x) + (y >= 0 ? 3.1415926535897932 : -3.1415926535897932);
    if (y > 0) return 1.5707963267948966;
    if (y < 0) return -1.5707963267948966;
    return 0;
}
double acos(double x) { x = x < -1 ? -1 : (x > 1 ? 1 : x); return atan2(sqrt(1.0 - x * x), x); }
double cos(double x) { return (double)cosf((float)x); }
double sin(double x) { return (double)sinf((float)x); }
double tan(double x) { return (double)sinf((float)x) / (double)cosf((float)x); }
double exp(double x) { return (double)expf((float)x); }
double log(double x) { return (double)logf((float)x); }

/* ---------------- current user ---------------- */
static const char *g_user = "airlink";
static const char *g_home = "/home/airlink";
static int g_uid = 1000, g_gid = 1000;
void kset_user(const char *user, int uid, int gid, const char *home) {
    g_user = user; g_uid = uid; g_gid = gid; g_home = home;
}
const char *kget_user(void) { return g_user; }
const char *kget_home(void) { return g_home; }
int getuid(void) { return g_uid; }
int getgid(void) { return g_gid; }
int gethostname(char *buf, size_t n) { snprintf(buf, n, "airlink"); return 0; }

char *getenv(const char *name) {
    if (!strcmp(name, "HOME")) return (char *)g_home;
    if (!strcmp(name, "USER") || !strcmp(name, "LOGNAME")) return (char *)g_user;
    if (!strcmp(name, "SHELL")) return "/bin/sh";
    if (!strcmp(name, "PATH")) return "/usr/bin:/bin";
    if (!strcmp(name, "TERM")) return "airlink";
    return NULL;
}

void exit(int code) { (void)code; for (;;) __asm__ volatile("hlt"); }
void abort(void) { exit(139); }

int usleep(unsigned int usec) { ktime_sleep_ms(usec / 1000 + (usec % 1000 ? 1 : 0)); return 0; }
unsigned int sleep(unsigned int sec) { ktime_sleep_ms(sec * 1000); return 0; }
sighandler_t signal(int sig, sighandler_t h) { (void)sig; return h; }
int reboot(int cmd) { (void)cmd; cpu_reboot(); return 0; }

/* ---------------- time ---------------- */
time_t time(time_t *t) {
    time_t v = (time_t)ktime_unix();
    if (t) *t = v;
    return v;
}
struct tm *localtime_r(const time_t *tp, struct tm *out) {
    long long t = *tp;
    long long days = t / 86400;
    int rem = (int)(t % 86400);
    if (rem < 0) { rem += 86400; days--; }
    out->tm_hour = rem / 3600; out->tm_min = (rem % 3600) / 60; out->tm_sec = rem % 60;
    out->tm_wday = (int)((days + 4) % 7); if (out->tm_wday < 0) out->tm_wday += 7;
    long long z = days + 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = (long long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned d = doy - (153 * mp + 2) / 5 + 1;
    unsigned m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2);
    out->tm_year = (int)y - 1900; out->tm_mon = (int)m - 1; out->tm_mday = (int)d;
    out->tm_yday = 0; out->tm_isdst = 0;
    return out;
}
size_t strftime(char *buf, size_t max, const char *fmt, const struct tm *tm) {
    static const char *wd[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *mo[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    size_t p = 0;
    for (; *fmt && p + 1 < max; fmt++) {
        if (*fmt != '%') { buf[p++] = *fmt; continue; }
        fmt++;
        char tmp[32];
        const char *s = tmp;
        switch (*fmt) {
        case 'Y': snprintf(tmp, sizeof(tmp), "%04d", tm->tm_year + 1900); break;
        case 'm': snprintf(tmp, sizeof(tmp), "%02d", tm->tm_mon + 1); break;
        case 'd': snprintf(tmp, sizeof(tmp), "%02d", tm->tm_mday); break;
        case 'e': snprintf(tmp, sizeof(tmp), "%2d", tm->tm_mday); break;
        case 'H': snprintf(tmp, sizeof(tmp), "%02d", tm->tm_hour); break;
        case 'M': snprintf(tmp, sizeof(tmp), "%02d", tm->tm_min); break;
        case 'S': snprintf(tmp, sizeof(tmp), "%02d", tm->tm_sec); break;
        case 'a': s = wd[tm->tm_wday % 7]; break;
        case 'b': case 'h': s = mo[tm->tm_mon % 12]; break;
        case 'Z': s = "UTC"; break;
        case '%': s = "%"; break;
        default: tmp[0] = '%'; tmp[1] = *fmt; tmp[2] = 0; break;
        }
        while (*s && p + 1 < max) buf[p++] = *s++;
    }
    if (max) buf[p] = 0;
    return p;
}

/* ---------------- stdio over ramfs ---------------- */
FILE *fopen(const char *path, const char *mode) {
    (void)mode;
    uint32_t size = 0;
    uint8_t *data = kfs_map(path, &size);
    if (!data) { errno = ENOENT; return NULL; }
    FILE *f = (FILE *)malloc(sizeof(FILE));
    if (!f) return NULL;
    f->data = data; f->size = (int)size; f->pos = 0;
    return f;
}
size_t fread(void *ptr, size_t size, size_t n, FILE *f) {
    if (!f || !size || !n) return 0;
    int want = (int)(size * n);
    int avail = f->size - f->pos;
    if (avail <= 0) return 0;
    if (want > avail) want = avail;
    memcpy(ptr, f->data + f->pos, (size_t)want);
    f->pos += want;
    return (size_t)want / size;
}
size_t fwrite(const void *ptr, size_t size, size_t n, FILE *f) { (void)ptr; (void)size; (void)n; (void)f; return 0; }
int fseek(FILE *f, long off, int whence) {
    if (!f) return -1;
    long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? f->pos : f->size;
    long np = base + off;
    if (np < 0) np = 0;
    if (np > f->size) np = f->size;
    f->pos = (int)np;
    return 0;
}
long ftell(FILE *f) { return f ? f->pos : -1; }
int fclose(FILE *f) { free(f); return 0; }
int fgetc(FILE *f) { return (f && f->pos < f->size) ? f->data[f->pos++] : -1; }
char *fgets(char *s, int n, FILE *f) {
    if (!f || n <= 0) return NULL;
    int i = 0;
    while (i < n - 1 && f->pos < f->size) {
        char c = (char)f->data[f->pos++];
        s[i++] = c;
        if (c == '\n') break;
    }
    if (i == 0) return NULL;
    s[i] = 0;
    return s;
}

/* ---------------- file descriptor table ---------------- */
#define NFDS 12
typedef struct { int used; uint8_t *data; int size, pos; } KFd;
static KFd fds[NFDS];

int open(const char *path, int flags, ...) {
    for (int i = 0; i < NFDS; i++) {
        if (fds[i].used) continue;
        struct stat st;
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) { errno = EISDIR; return -1; }
        if (stat(path, &st) != 0) {
            if (!(flags & O_CREAT)) { errno = ENOENT; return -1; }
            if (kfs_write(path, "", 0) != 0) { errno = EACCES; return -1; }
        }
        uint32_t size = 0;
        uint8_t *src = kfs_map(path, &size);
        uint8_t *buf = (uint8_t *)malloc(size ? size : 1);
        if (!buf) return -1;
        if (src && size) memcpy(buf, src, size);
        fds[i].used = 1; fds[i].data = buf; fds[i].size = (int)size; fds[i].pos = 0;
        return i;
    }
    errno = ENOMEM;
    return -1;
}
int read(int fd, void *buf, size_t n) {
    if (fd < 0 || fd >= NFDS || !fds[fd].used) { errno = EINVAL; return -1; }
    int avail = fds[fd].size - fds[fd].pos;
    if (avail <= 0) return 0;
    int len = (int)n < avail ? (int)n : avail;
    memcpy(buf, fds[fd].data + fds[fd].pos, (size_t)len);
    fds[fd].pos += len;
    return len;
}
int write(int fd, const void *buf, size_t n) { (void)fd; (void)buf; (void)n; return -1; }
int close(int fd) {
    if (fd < 0 || fd >= NFDS || !fds[fd].used) return -1;
    free(fds[fd].data);
    fds[fd].used = 0;
    return 0;
}
long lseek(int fd, long off, int whence) {
    if (fd < 0 || fd >= NFDS || !fds[fd].used) return -1;
    long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? fds[fd].pos : fds[fd].size;
    long np = base + off;
    if (np < 0) np = 0;
    if (np > fds[fd].size) np = fds[fd].size;
    fds[fd].pos = (int)np;
    return np;
}

/* ---------------- stat, dir, mkdir ---------------- */
int stat(const char *path, struct stat *st) {
    int isdir = 0; uint32_t size = 0;
    if (kfs_stat(path, &isdir, &size) != 0) { errno = ENOENT; return -1; }
    st->st_mode = isdir ? (S_IFDIR | 0755) : (S_IFREG | 0644);
    st->st_size = (long)size;
    return 0;
}
int mkdir(const char *path, unsigned int mode) { (void)mode; return kfs_mkdir(path) == 0 ? 0 : -1; }
int rmdir(const char *path) { return kfs_unlink(path) == 0 ? 0 : -1; }
int unlink(const char *path) { return kfs_unlink(path) == 0 ? 0 : -1; }

DIR *opendir(const char *path) {
    KDirEnt *list = (KDirEnt *)malloc(sizeof(KDirEnt) * 160);
    if (!list) return NULL;
    int n = kfs_list(path, list, 160);
    if (n < 0) { free(list); errno = ENOENT; return NULL; }
    DIR *d = (DIR *)malloc(sizeof(DIR));
    if (!d) { free(list); return NULL; }
    d->n = n < 160 ? n : 160; d->pos = 0;
    for (int i = 0; i < d->n; i++) {
        snprintf(d->ents[i].d_name, sizeof(d->ents[i].d_name), "%s", list[i].name);
        d->ents[i].d_type = list[i].isdir ? 4 : 8;
    }
    free(list);
    return d;
}
struct dirent *readdir(DIR *d) {
    if (!d || d->pos >= d->n) return NULL;
    return &d->ents[d->pos++];
}
int closedir(DIR *d) { free(d); return 0; }

/* ---------------- power requests from the desktop ---------------- */
static char g_power_req[16];
void power_request(const char *what) { snprintf(g_power_req, sizeof(g_power_req), "%s", what); }
int power_pending(void) { return g_power_req[0] != 0; }
void sync_all(void) { __asm__ volatile("wbinvd" ::: "memory"); }
int power_take_request(char *out, int n) {
    if (!g_power_req[0]) return 0;
    snprintf(out, (size_t)n, "%s", g_power_req);
    g_power_req[0] = 0;
    return 1;
}

int uname(struct utsname *u) {
    snprintf(u->sysname, sizeof(u->sysname), "AirlinkOS");
    snprintf(u->nodename, sizeof(u->nodename), "airlink");
    snprintf(u->release, sizeof(u->release), "1.1-Nova");
    snprintf(u->version, sizeof(u->version), "#1 AIRLINK x86_64");
    snprintf(u->machine, sizeof(u->machine), "x86_64");
    return 0;
}
