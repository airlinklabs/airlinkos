/* Airlink OS - small vector icons and helpers shared by the display manager and the desktop */
#ifndef WIDGETS_H
#define WIDGETS_H

#include "gfx.h"
#include "airlink.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

static inline void ic_arc(Cv *c, float cx, float cy, float r, float a0, float a1, float thick, uint32_t col) {
    float steps = (a1 - a0) * r * 1.3f + 8;
    for (float i = 0; i <= steps; i++) {
        float a = a0 + (a1 - a0) * (i / steps);
        circle(c, cx + cosf(a) * r, cy + sinf(a) * r, thick * 0.5f, col);
    }
}

static inline void ic_power(Cv *c, float cx, float cy, float r, uint32_t col) {
    ic_arc(c, cx, cy, r * 0.82f, -M_PI * 0.32f, M_PI * 1.32f, r * 0.24f, col);
    rrect(c, cx - r * 0.13f, cy - r * 1.08f, r * 0.26f, r * 0.86f, r * 0.13f, col);
}

static inline void ic_volume(Cv *c, float cx, float cy, float r, uint32_t col, int muted) {
    /* speaker body */
    const float sp[] = {
        -1.05f, -0.32f,  -0.62f, -0.32f,  -0.12f, -0.80f,  -0.12f, 0.80f,  -0.62f, 0.32f,  -1.05f, 0.32f
    };
    float pts[12];
    for (int i = 0; i < 6; i++) { pts[i * 2] = cx + sp[i * 2] * r; pts[i * 2 + 1] = cy + sp[i * 2 + 1] * r; }
    poly(c, pts, 6, col);
    if (muted) {
        float t = r * 0.16f;
        for (int i = 0; i < 3; i++) {
            float o = (i - 1) * 0.30f;
            rrect(c, cx + r * 0.25f + o, cy - r * 0.62f, t, r * 1.24f, t * 0.4f, col);
        }
    } else {
        ic_arc(c, cx + r * 0.05f, cy, r * 0.42f, -0.75f, 0.75f, r * 0.18f, col);
        ic_arc(c, cx + r * 0.05f, cy, r * 0.78f, -0.75f, 0.75f, r * 0.18f, col);
    }
}

static inline void ic_bars(Cv *c, float cx, float cy, float r, uint32_t col) {
    /* network signal bars */
    for (int i = 0; i < 4; i++) {
        float bw = r * 0.24f, gap = r * 0.12f;
        float x = cx - (4 * bw + 3 * gap) * 0.5f + i * (bw + gap);
        float h = r * (0.45f + i * 0.28f);
        rrect(c, x, cy + r * 0.55f - h, bw, h, bw * 0.35f, col);
    }
}

static inline void ic_close(Cv *c, float cx, float cy, float r, uint32_t col) {
    float t = r * 0.32f, l = r * 1.15f;
    rrect(c, cx - t * 0.5f, cy - l * 0.5f, t, l, t * 0.4f, col); /* placeholder dot */
    /* two diagonal strokes drawn as thin rotated polygons */
    float a[8], b[8];
    float d = 0.7071f;
    float w = t * 0.5f, L = l * 0.5f;
    a[0] = cx - L * d - w * d; a[1] = cy - L * d + w * d;
    a[2] = cx + L * d - w * d; a[3] = cy + L * d + w * d;
    a[4] = cx + L * d + w * d; a[5] = cy + L * d - w * d;
    a[6] = cx - L * d + w * d; a[7] = cy - L * d - w * d;
    b[0] = cx - L * d - w * d; b[1] = cy + L * d + w * d;
    b[2] = cx + L * d - w * d; b[3] = cy - L * d + w * d;
    b[4] = cx + L * d + w * d; b[5] = cy - L * d - w * d;
    b[6] = cx - L * d + w * d; b[7] = cy + L * d - w * d;
    poly(c, a, 4, col);
    poly(c, b, 4, col);
}

static inline void ic_square(Cv *c, float cx, float cy, float r, uint32_t col) {
    rrect(c, cx - r * 0.75f, cy - r * 0.75f, r * 1.5f, r * 1.5f, r * 0.2f, col);
}

static inline int hit(int mx, int my, int x, int y, int w, int h) {
    return mx >= x && my >= y && mx < x + w && my < y + h;
}

/* draw text with ellipsis if longer than maxw */
static inline void text_ell(Cv *c, int font, int size, int x, int y, uint32_t col, const char *s, int maxw) {
    if (text_w(font, size, s) <= maxw) { text(c, font, size, x, y, col, s); return; }
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", s);
    size_t n = strlen(buf);
    while (n > 1 && text_w(font, size, buf) > maxw) {
        n--;
        buf[n] = 0;
        if (n > 3) { buf[n - 1] = '.'; buf[n - 2] = '.'; }
    }
    text(c, font, size, x, y, col, buf);
}

#endif
