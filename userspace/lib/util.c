/* Airlink OS - own SHA-256, own user database (/etc/airlink/users), small helpers. */
#include "util.h"
#include "airlink.h"
#include "airlink_posix.h"
#include "kernel.h"

/* ---------------- SHA-256 (FIPS 180-4), written from scratch ---------------- */
static const uint32_t K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
#define ROR(x,n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(uint32_t h[8], const unsigned char *p) {
    uint32_t w[64], a, b, c, d, e, f, g, hh;
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[i*4] << 24) | ((uint32_t)p[i*4+1] << 16) | ((uint32_t)p[i*4+2] << 8) | p[i*4+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i-15],7) ^ ROR(w[i-15],18) ^ (w[i-15] >> 3);
        uint32_t s1 = ROR(w[i-2],17) ^ ROR(w[i-2],19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a=h[0]; b=h[1]; c=h[2]; d=h[3]; e=h[4]; f=h[5]; g=h[6]; hh=h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ROR(e,6) ^ ROR(e,11) ^ ROR(e,25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = hh + S1 + ch + K256[i] + w[i];
        uint32_t S0 = ROR(a,2) ^ ROR(a,13) ^ ROR(a,22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
}

void sha256(const void *data, size_t len, unsigned char out[32]) {
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const unsigned char *p = (const unsigned char *)data;
    size_t full = len / 64;
    for (size_t i = 0; i < full; i++) sha256_block(h, p + i * 64);
    unsigned char tail[128];
    size_t rem = len - full * 64;
    memset(tail, 0, sizeof(tail));
    memcpy(tail, p + full * 64, rem);
    tail[rem] = 0x80;
    size_t total = rem + 1 + 8 <= 64 ? 64 : 128;
    uint64_t bits = (uint64_t)len * 8;
    for (int i = 0; i < 8; i++) tail[total - 1 - i] = (unsigned char)(bits >> (8 * i));
    sha256_block(h, tail);
    if (total == 128) sha256_block(h, tail + 64);
    for (int i = 0; i < 8; i++) {
        out[i*4] = (unsigned char)(h[i] >> 24); out[i*4+1] = (unsigned char)(h[i] >> 16);
        out[i*4+2] = (unsigned char)(h[i] >> 8); out[i*4+3] = (unsigned char)h[i];
    }
}

void sha256_hex(const void *data, size_t len, char out[65]) {
    unsigned char d[32];
    sha256(data, len, d);
    static const char *hex = "0123456789abcdef";
    for (int i = 0; i < 32; i++) { out[i*2] = hex[d[i] >> 4]; out[i*2+1] = hex[d[i] & 15]; }
    out[64] = 0;
}

/* ---------------- user database ---------------- */
int users_load(User *out, int max) {
    static char buf[8192];
    int n = read_file(AIRLINK_USERS, buf, sizeof(buf) - 1);
    if (n < 0) return 0;
    buf[n] = 0;
    int count = 0;
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line && count < max; line = strtok_r(NULL, "\n", &save)) {
        trim(line);
        if (!line[0] || line[0] == '#') continue;
        User *u = &out[count];
        memset(u, 0, sizeof(*u));
        char *f[8]; int nf = 0;
        char *sv2 = NULL;
        for (char *tok = strtok_r(line, ":", &sv2); tok && nf < 8; tok = strtok_r(NULL, ":", &sv2)) f[nf++] = tok;
        if (nf < 7) continue;
        snprintf(u->name, sizeof(u->name), "%s", f[0]);
        u->uid = atoi(f[1]); u->gid = atoi(f[2]);
        snprintf(u->home, sizeof(u->home), "%s", f[3]);
        snprintf(u->shell, sizeof(u->shell), "%s", f[4]);
        snprintf(u->salt, sizeof(u->salt), "%s", f[5]);
        snprintf(u->hash, sizeof(u->hash), "%s", f[6]);
        count++;
    }
    return count;
}

int auth_check(const char *user, const char *password, User *out) {
    User us[MAX_USERS];
    int n = users_load(us, MAX_USERS);
    for (int i = 0; i < n; i++) {
        if (!strcmp(us[i].name, user)) {
            char buf[512];
            snprintf(buf, sizeof(buf), "%s:%s", us[i].salt, password);
            char hex[65];
            sha256_hex(buf, strlen(buf), hex);
            if (!strcmp(hex, us[i].hash)) {
                if (out) *out = us[i];
                return 1;
            }
            return 0;
        }
    }
    return 0;
}

/* ---------------- files ---------------- */
int read_file(const char *path, char *buf, size_t max) {
    int r = kfs_read(path, buf, (uint32_t)max);
    if (r < 0) return -1;
    if ((size_t)r < max) buf[r] = 0;
    return r;
}
int write_file(const char *path, const char *s) {
    return kfs_write(path, s, (uint32_t)strlen(s));
}
int read_line(const char *path, char *buf, size_t n) {
    char tmp[512];
    int r = kfs_read(path, tmp, (uint32_t)(sizeof(tmp) - 1));
    if (r < 0) { if (n) buf[0] = 0; return -1; }
    tmp[r] = 0;
    char *nl = strchr(tmp, '\n');
    if (nl) *nl = 0;
    snprintf(buf, n, "%s", tmp);
    trim(buf);
    return 0;
}

/* ---------------- kernel log ---------------- */
void klog(const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    kprintf("%s", buf);
}

/* ---------------- misc ---------------- */
void trim(char *s) {
    size_t l = strlen(s);
    while (l && (s[l-1] == '\n' || s[l-1] == '\r' || s[l-1] == ' ' || s[l-1] == '\t')) s[--l] = 0;
    size_t st = 0;
    while (s[st] == ' ' || s[st] == '\t') st++;
    if (st) memmove(s, s + st, l - st + 1);
}
int starts_with(const char *s, const char *p) { return strncmp(s, p, strlen(p)) == 0; }
const char *base_name(const char *path) {
    const char *b = strrchr(path, '/');
    return b ? b + 1 : path;
}
void fmt_uptime(char *buf, size_t n, long secs) {
    long d = secs / 86400, h = (secs % 86400) / 3600, m = (secs % 3600) / 60, s = secs % 60;
    if (d > 0) snprintf(buf, n, "%ldd %ldh %ldm", d, h, m);
    else if (h > 0) snprintf(buf, n, "%ldh %ldm", h, m);
    else if (m > 0) snprintf(buf, n, "%ldm %lds", m, s);
    else snprintf(buf, n, "%lds", s);
}
void human_size(char *buf, size_t n, unsigned long long b) {
    if (b < 1024) snprintf(buf, n, "%llu B", b);
    else if (b < 1024ULL * 1024) snprintf(buf, n, "%.1f KB", b / 1024.0);
    else if (b < 1024ULL * 1024 * 1024) snprintf(buf, n, "%.1f MB", b / (1024.0 * 1024));
    else snprintf(buf, n, "%.2f GB", b / (1024.0 * 1024 * 1024));
}
