/* Airlink OS - freestanding library: strings, formatting, heap, math, checksum. */
#include "kernel.h"

/* ------------------------------------------------------------------ */
/* memory primitives                                                   */
/* ------------------------------------------------------------------ */
void *memset(void *d, int c, size_t n) {
    uint8_t *p = (uint8_t *)d;
    while (n--) *p++ = (uint8_t)c;
    return d;
}
void *memcpy(void *d, const void *s, size_t n) {
    uint8_t *dp = (uint8_t *)d; const uint8_t *sp = (const uint8_t *)s;
    while (n--) *dp++ = *sp++;
    return d;
}
void *memmove(void *d, const void *s, size_t n) {
    uint8_t *dp = (uint8_t *)d; const uint8_t *sp = (const uint8_t *)s;
    if (dp < sp) { while (n--) *dp++ = *sp++; }
    else { dp += n; sp += n; while (n--) *--dp = *--sp; }
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, size_t n) {
    while (n && *a && *a == *b) { a++; b++; n--; }
    if (!n) return 0;
    return (unsigned char)*a - (unsigned char)*b;
}
static int lower(int c) { return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c; }
int strcasecmp(const char *a, const char *b) {
    while (*a && lower(*a) == lower(*b)) { a++; b++; }
    return lower((unsigned char)*a) - lower((unsigned char)*b);
}
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) {} return r; }
char *strncpy(char *d, const char *s, size_t n) {
    size_t i = 0; for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0; return d;
}
char *strcat(char *d, const char *s) { char *r = d; while (*d) d++; while ((*d++ = *s++)) {} return r; }
char *strncat(char *d, const char *s, size_t n) {
    char *r = d; while (*d) d++;
    while (n-- && *s) *d++ = *s++;
    *d = 0; return r;
}
char *strchr(const char *s, int c) {
    for (; *s; s++) if (*s == (char)c) return (char *)s;
    return c == 0 ? (char *)s : NULL;
}
char *strrchr(const char *s, int c) {
    const char *last = NULL;
    for (; *s; s++) if (*s == (char)c) last = s;
    return (c == 0) ? (char *)s : (char *)last;
}
char *strstr(const char *h, const char *n) {
    size_t nl = strlen(n);
    if (!nl) return (char *)h;
    for (; *h; h++) if (!strncmp(h, n, nl)) return (char *)h;
    return NULL;
}
char *strtok_r(char *s, const char *delim, char **save) {
    if (!s) s = *save;
    if (!s) return NULL;
    while (*s && strchr(delim, *s)) s++;
    if (!*s) { *save = NULL; return NULL; }
    char *start = s;
    while (*s && !strchr(delim, *s)) s++;
    if (*s) { *s = 0; *save = s + 1; } else *save = NULL;
    return start;
}
int atoi(const char *s) {
    int sign = 1; long v = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { sign = -1; s++; } else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return (int)(v * sign);
}
long atol(const char *s) { return (long)atoi(s); }
unsigned long strtoul(const char *s, char **end, int base) {
    unsigned long v = 0; int neg = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    if (base == 0) { if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = 16; s += 2; } else base = 10; }
    else if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (;; s++) {
        int c = *s, d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        if (d >= base) break;
        v = v * (unsigned long)base + (unsigned long)d;
    }
    if (end) *end = (char *)s;
    return neg ? (unsigned long)-(long)v : v;
}
char *strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *d = (char *)kmalloc(n);
    if (d) memcpy(d, s, n);
    return d;
}
int abs(int v) { return v < 0 ? -v : v; }

/* ------------------------------------------------------------------ */
/* heap: free list with block headers, pages from the physical bump allocator */
/* ------------------------------------------------------------------ */
typedef struct Blk { size_t size; struct Blk *next; int free; uint64_t magic; } Blk;
#define BLK_MAGIC 0xA1B1C1D1E1F10101ULL
static Blk *heap_head = NULL;

void *kmalloc(size_t n) {
    if (!n) n = 1;
    n = (n + 15) & ~(size_t)15;
    for (Blk *b = heap_head; b; b = b->next) {
        if (b->free && b->size >= n) {
            if (b->size >= n + sizeof(Blk) + 32) {
                Blk *nb = (Blk *)((uint8_t *)(b + 1) + n);
                nb->size = b->size - n - sizeof(Blk);
                nb->free = 1; nb->next = b->next; nb->magic = BLK_MAGIC;
                b->size = n; b->next = nb;
            }
            b->free = 0;
            return (void *)(b + 1);
        }
    }
    /* extend heap: ask the page allocator (declared in cpu.c) */
    extern void *pmm_alloc_pages(size_t bytes);
    size_t need = n + sizeof(Blk) + (n > (2u << 20) ? 0 : (2u << 20));
    void *mem = pmm_alloc_pages(need);
    if (!mem) return NULL;
    Blk *b = (Blk *)mem;
    b->size = need - sizeof(Blk); b->free = 0; b->next = NULL; b->magic = BLK_MAGIC;
    /* put the new block at the head so the remainder gets used next time */
    if (heap_head) { b->next = heap_head->next; heap_head->next = b; }
    else heap_head = b;
    if (b->size >= n + sizeof(Blk) + 32) {
        Blk *nb = (Blk *)((uint8_t *)(b + 1) + n);
        nb->size = b->size - n - sizeof(Blk);
        nb->free = 1; nb->next = NULL; nb->magic = BLK_MAGIC;
        b->size = n; b->next = nb;
    }
    return (void *)(b + 1);
}
void *kzalloc(size_t n) { void *p = kmalloc(n); if (p) memset(p, 0, n); return p; }
void kfree(void *p) {
    if (!p) return;
    Blk *b = ((Blk *)p) - 1;
    if (b->magic != BLK_MAGIC) return;
    b->free = 1;
}
void *krealloc(void *p, size_t n) {
    if (!p) return kmalloc(n);
    Blk *b = ((Blk *)p) - 1;
    if (b->size >= n) return p;
    void *np = kmalloc(n);
    if (!np) return NULL;
    memcpy(np, p, b->size);
    kfree(p);
    return np;
}

/* ------------------------------------------------------------------ */
/* printf family                                                       */
/* ------------------------------------------------------------------ */
static void putc_buf(char *buf, size_t n, size_t *pos, char c) {
    if (*pos + 1 < n) buf[*pos] = c;
    (*pos)++;
}
static void emit_uint(char *buf, size_t n, size_t *pos, uint64_t v, int base, int upper, int width, char pad, int neg) {
    char tmp[32]; int len = 0;
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    if (!v) tmp[len++] = '0';
    while (v) { tmp[len++] = digits[v % (uint64_t)base]; v /= (uint64_t)base; }
    int total = len + (neg ? 1 : 0);
    while (width > total) { putc_buf(buf, n, pos, pad); width--; }
    if (neg) putc_buf(buf, n, pos, '-');
    while (len--) putc_buf(buf, n, pos, tmp[len]);
}
int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap) {
    size_t pos = 0;
    if (!n) return 0;
    for (; *fmt; fmt++) {
        if (*fmt != '%') { putc_buf(buf, n, &pos, *fmt); continue; }
        fmt++;
        char pad = ' '; int width = 0; int is_long = 0; int left = 0;
        if (*fmt == '-') { left = 1; fmt++; }
        if (*fmt == '0') { pad = '0'; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); fmt++; }
        if (*fmt == 'l') { is_long = 1; fmt++; if (*fmt == 'l') { is_long = 2; fmt++; } }
        else if (*fmt == 'z') { is_long = 1; fmt++; }
        switch (*fmt) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            int len = (int)strlen(s);
            if (!left) for (int i = len; i < width; i++) putc_buf(buf, n, &pos, ' ');
            for (int i = 0; i < len && (!width || left || i < width); i++) putc_buf(buf, n, &pos, s[i]);
            if (left) for (int i = len; i < width; i++) putc_buf(buf, n, &pos, ' ');
            break;
        }
        case 'c': putc_buf(buf, n, &pos, (char)va_arg(ap, int)); break;
        case 'd': case 'i': {
            long long v = is_long == 2 ? va_arg(ap, long long) : is_long ? (long long)va_arg(ap, long) : (long long)va_arg(ap, int);
            int neg = v < 0;
            unsigned long long uv = neg ? (unsigned long long)(-(v + 1)) + 1 : (unsigned long long)v;
            emit_uint(buf, n, &pos, uv, 10, 0, width, pad, neg);
            break;
        }
        case 'u': case 'x': case 'X': {
            unsigned long long v = is_long == 2 ? va_arg(ap, unsigned long long) : is_long ? (unsigned long long)va_arg(ap, unsigned long) : (unsigned long long)va_arg(ap, unsigned int);
            emit_uint(buf, n, &pos, v, (*fmt == 'u') ? 10 : 16, *fmt == 'X', width, pad, 0);
            break;
        }
        case 'p': {
            void *p = va_arg(ap, void *);
            putc_buf(buf, n, &pos, '0'); putc_buf(buf, n, &pos, 'x');
            emit_uint(buf, n, &pos, (uint64_t)p, 16, 0, width, '0', 0);
            break;
        }
        case '%': putc_buf(buf, n, &pos, '%'); break;
        default: putc_buf(buf, n, &pos, '%'); if (*fmt) putc_buf(buf, n, &pos, *fmt); break;
        }
    }
    if (pos < n) buf[pos] = 0; else buf[n - 1] = 0;
    return (int)pos;
}
int snprintf(char *buf, size_t n, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = vsnprintf(buf, n, fmt, ap); va_end(ap); return r;
}
int sprintf(char *buf, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = vsnprintf(buf, 1024, fmt, ap); va_end(ap); return r;
}

/* ------------------------------------------------------------------ */
/* qsort (shell sort, no recursion)                                    */
/* ------------------------------------------------------------------ */
void qsort(void *base, size_t n, size_t sz, int (*cmp)(const void *, const void *)) {
    uint8_t *a = (uint8_t *)base;
    uint8_t tmp[256];
    if (sz > sizeof(tmp)) return;
    for (size_t gap = n / 2; gap > 0; gap /= 2) {
        for (size_t i = gap; i < n; i++) {
            memcpy(tmp, a + i * sz, sz);
            size_t j = i;
            while (j >= gap && cmp(a + (j - gap) * sz, tmp) > 0) {
                memcpy(a + j * sz, a + (j - gap) * sz, sz);
                j -= gap;
            }
            memcpy(a + j * sz, tmp, sz);
        }
    }
}

/* ------------------------------------------------------------------ */
/* CRC32 (Ethernet)                                                    */
/* ------------------------------------------------------------------ */
uint32_t crc32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int)(c & 1)));
    }
    return ~c;
}

/* ------------------------------------------------------------------ */
/* float math (own implementations, SSE square root)                   */
/* ------------------------------------------------------------------ */
float sqrtf(float x) { float r; __asm__("sqrtss %1, %0" : "=x"(r) : "x"(x)); return r; }
double sqrt(double x) { double r; __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x)); return r; }
float fabsf(float x) { return x < 0 ? -x : x; }
float floorf(float x) { long long i = (long long)x; if ((float)i > x) i--; return (float)i; }
double floor(double x) { long long i = (long long)x; if ((double)i > x) i--; return (double)i; }
float ceilf(float x) { long long i = (long long)x; if ((float)i < x) i++; return (float)i; }
float roundf(float x) { return x >= 0 ? floorf(x + 0.5f) : ceilf(x - 0.5f); }
long lroundf(float x) { return (long)roundf(x); }
float expf(float x) {
    if (x > 88.0f) x = 88.0f; if (x < -88.0f) return 0;
    x = x / 256.0f;
    float s = 1.0f, t = 1.0f;
    for (int i = 1; i < 12; i++) { t *= x / (float)i; s += t; }
    for (int i = 0; i < 8; i++) s *= s;
    return s;
}
float logf(float x) {
    if (x <= 0) return -88.0f;
    float r = 0;
    while (x > 2.0f) { x *= 0.5f; r += 0.69314718f; }
    while (x < 0.5f) { x *= 2.0f; r -= 0.69314718f; }
    float z = (x - 1) / (x + 1), z2 = z * z, t = z, s = 0;
    for (int i = 0; i < 14; i++) { s += t / (float)(2 * i + 1); t *= z2; }
    return r + 2.0f * s;
}
float powf(float x, float y) {
    if (!y) return 1.0f;
    if (x <= 0) return 0.0f;
    return expf(y * logf(x));
}
static float reduce_angle(float x) {
    const float PI2 = 6.28318530718f;
    long long k = (long long)(x / PI2);
    x -= (float)k * PI2;
    return x;
}
float sinf(float x) {
    x = reduce_angle(x);
    const float PI = 3.14159265359f;
    if (x > PI / 2) x = PI - x; else if (x < -PI / 2) x = -PI - x;
    float x2 = x * x, t = x, s = x;
    for (int i = 1; i < 9; i++) { t *= -x2 / (float)((2 * i) * (2 * i + 1)); s += t; }
    return s;
}
float cosf(float x) { return sinf(x + 1.57079632679f); }
