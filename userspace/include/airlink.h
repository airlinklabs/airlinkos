/* Airlink OS - common definitions */
#ifndef AIRLINK_H
#define AIRLINK_H

#include <stdint.h>
#include <stddef.h>

#define AIRLINK_VERSION "1.1"
#define AIRLINK_CODENAME "Nova"
#define AIRLINK_NAME "Airlink OS"
#define AIRLINK_SHARE "/usr/share/airlink"
#define AIRLINK_FONTS AIRLINK_SHARE "/fonts"
#define AIRLINK_ICONS AIRLINK_SHARE "/icons"
#define AIRLINK_WALLPAPER AIRLINK_SHARE "/wallpaper.png"
#define AIRLINK_LOGO AIRLINK_SHARE "/logo.png"
#define AIRLINK_USERS "/etc/airlink/users"
#define AIRLINK_RUN "/run/airlink"

/* Palette (ARGB) */
#define C_BLACK   0xFF000000
#define C_WHITE   0xFFFFFFFF
#define C_BG      0xFF0B0B0E
#define C_SURFACE 0xFF1C1C1E
#define C_SURFACE2 0xFF2C2C2E
#define C_SURFACE3 0xFF3A3A3C
#define C_BORDER  0xFF48484A
#define C_TEXT    0xFFF5F5F7
#define C_MUTED   0xFFA1A1A6
#define C_DIM     0xFF6E6E73
#define C_ACCENT  0xFF0A84FF
#define C_ACCENT_HI 0xFF409CFF
#define C_ACCENT_DIM 0xFF0A3F77
#define C_DANGER  0xFFFF453A
#define C_GREEN   0xFF30D158
#define C_YELLOW  0xFFFFD60A
#define C_TERM_BG 0xFF0B0B0D

static inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}
static inline uint32_t with_alpha(uint32_t c, uint8_t a) {
    return (c & 0x00FFFFFF) | ((uint32_t)a << 24);
}
static inline uint32_t mix(uint32_t a, uint32_t b, float t) {
    int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
    int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    int r = ar + (int)((br - ar) * t), g = ag + (int)((bg - ag) * t), bl = ab + (int)((bb - ab) * t);
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}

#endif
