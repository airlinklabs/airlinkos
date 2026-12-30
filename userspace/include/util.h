/* Airlink OS - system helpers, own SHA-256, own user database */
#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>

#define MAX_USERS 16
typedef struct {
    char name[32];
    int uid, gid;
    char home[64];
    char shell[32];
    char salt[40];
    char hash[80];
} User;

/* sha256 */
void sha256(const void *data, size_t len, unsigned char out[32]);
void sha256_hex(const void *data, size_t len, char out[65]);

/* user database /etc/airlink/users */
int users_load(User *out, int max);
int auth_check(const char *user, const char *password, User *out);

/* files */
int read_file(const char *path, char *buf, size_t max);   /* returns length or -1 */
int write_file(const char *path, const char *s);
int read_line(const char *path, char *buf, size_t n);

/* power handshake between session and display manager */
int request_power(const char *what);          /* "poweroff" | "reboot" */
int take_power_request(char *out, size_t n);  /* 1 if a request existed */

/* misc */
void trim(char *s);
int starts_with(const char *s, const char *p);
const char *base_name(const char *path);
void fmt_uptime(char *buf, size_t n, long secs);
void human_size(char *buf, size_t n, unsigned long long bytes);

/* kernel log (shows on the serial console) */
void klog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
