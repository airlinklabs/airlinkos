/* Airlink OS - common definitions */
#ifndef AIRLINK_H
#define AIRLINK_H

#include <stdint.h>
#include <stddef.h>

#define AIRLINK_VERSION "1.0"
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
#define C_BG      0xFF0E0E13
#define C_SURFACE 0xFF17171E
#define C_SURFACE2 0xFF20202A
#define C_SURFACE3 0xFF2A2A36
#define C_BORDER  0xFF2E2E3C
#define C_TEXT    0xFFF3F1F6
#define C_MUTED   0xFF9B99A8
#define C_DIM     0xFF6E6C7C
#define C_ACCENT  0xFF7B6CFF
#define C_ACCENT_HI 0xFF9A8EFF
#define C_ACCENT_DIM 0xFF3A3380
#define C_DANGER  0xFFF0666B
#define C_GREEN   0xFF3DDC97
#define C_YELLOW  0xFFF5C451
#define C_TERM_BG 0xFF0C0C11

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
