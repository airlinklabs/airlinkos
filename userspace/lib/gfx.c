/* Airlink OS - software renderer, text rasterizer, image loader (freestanding, runs inside the kernel image) */
#define STB_TRUETYPE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#include "stb_truetype.h"
#include "stb_image.h"

#include "gfx.h"
#include "airlink.h"
#include "airlink_posix.h"
#include "kernel.h"

long long now_ms(void) { return (long long)ktime_ms(); }

/* ------------------------------------------------------------------ */
/* Canvas                                                             */
/* ------------------------------------------------------------------ */
void cv_init(Cv *c, int w, int h) {
    c->w = w; c->h = h;
    c->px = (uint32_t *)calloc((size_t)w * h, 4);
}
void cv_free(Cv *c) { free(c->px); c->px = NULL; c->w = c->h = 0; }

static inline void blend_px(Cv *c, int x, int y, uint32_t col, float a) {
    if ((unsigned)x >= (unsigned)c->w || (unsigned)y >= (unsigned)c->h) return;
    if (a <= 0.0f) return;
    if (a > 1.0f) a = 1.0f;
    uint32_t d = c->px[y * c->w + x];
    float ia = 1.0f - a;
    int r = (int)(((col >> 16) & 255) * a + ((d >> 16) & 255) * ia + 0.5f);
    int g = (int)(((col >> 8) & 255) * a + ((d >> 8) & 255) * ia + 0.5f);
    int b = (int)((col & 255) * a + (d & 255) * ia + 0.5f);
    c->px[y * c->w + x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

void fill(Cv *c, uint32_t col) {
    if ((col >> 24) == 255) {
        uint32_t v = col;
        size_t n = (size_t)c->w * c->h;
        /* pixel format in canvas memory is 0xAARRGGBB as uint32 */
        for (size_t i = 0; i < n; i++) c->px[i] = v;
    } else {
        for (int y = 0; y < c->h; y++)
            for (int x = 0; x < c->w; x++) blend_px(c, x, y, col, (col >> 24) / 255.0f);
    }
}

void rect(Cv *c, int x, int y, int w, int h, uint32_t col) {
    if (w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > c->w ? c->w : x + w, y1 = y + h > c->h ? c->h : y + h;
    if (x1 <= x0 || y1 <= y0) return;
    float a = (col >> 24) / 255.0f;
    for (int yy = y0; yy < y1; yy++) {
        if (a >= 1.0f) {
            uint32_t *row = c->px + (size_t)yy * c->w;
            for (int xx = x0; xx < x1; xx++) row[xx] = col;
        } else {
            for (int xx = x0; xx < x1; xx++) blend_px(c, xx, yy, col, a);
        }
    }
}
void rect_f(Cv *c, float x, float y, float w, float h, uint32_t col) {
    rect(c, (int)lroundf(x), (int)lroundf(y), (int)lroundf(w), (int)lroundf(h), col);
}

static inline float sd_rrect(float px, float py, float x, float y, float w, float h, float r) {
    float cx = x + w * 0.5f, cy = y + h * 0.5f;
    float hx = w * 0.5f - r, hy = h * 0.5f - r;
    if (hx < 0) hx = 0;
    if (hy < 0) hy = 0;
    float qx = fabsf(px - cx) - hx, qy = fabsf(py - cy) - hy;
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float m = qx > qy ? qx : qy;
    if (m > 0) m = 0;
    return sqrtf(ox * ox + oy * oy) + m - r;
}

void rrect(Cv *c, float x, float y, float w, float h, float r, uint32_t col) {
    if (w <= 0 || h <= 0) return;
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    int x0 = (int)floorf(x) - 1, y0 = (int)floorf(y) - 1;
    int x1 = (int)ceilf(x + w) + 1, y1 = (int)ceilf(y + h) + 1;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
    if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    float a = (col >> 24) / 255.0f;
    for (int yy = y0; yy < y1; yy++) {
        for (int xx = x0; xx < x1; xx++) {
            float px = xx + 0.5f, py = yy + 0.5f;
            /* fast path for interior */
            if (px >= x + r && px <= x + w - r) {
                if (py < y || py > y + h) continue;
                if (py >= y + 1 && py <= y + h - 1) { blend_px(c, xx, yy, col, a); continue; }
            }
            if (py >= y + r && py <= y + h - r) {
                if (px < x || px > x + w) continue;
                if (px >= x + 1 && px <= x + w - 1) { blend_px(c, xx, yy, col, a); continue; }
            }
            float d = sd_rrect(px, py, x, y, w, h, r);
            float cov = 0.5f - d;
            if (cov <= 0) continue;
            if (cov > 1) cov = 1;
            blend_px(c, xx, yy, col, cov * a);
        }
    }
}

void rrect_line(Cv *c, float x, float y, float w, float h, float r, float thick, uint32_t col) {
    if (w <= 0 || h <= 0) return;
    float half = thick * 0.5f;
    int x0 = (int)floorf(x - half) - 1, y0 = (int)floorf(y - half) - 1;
    int x1 = (int)ceilf(x + w + half) + 1, y1 = (int)ceilf(y + h + half) + 1;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
    if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    float a = (col >> 24) / 255.0f;
    for (int yy = y0; yy < y1; yy++) {
        for (int xx = x0; xx < x1; xx++) {
            float d = fabsf(sd_rrect(xx + 0.5f, yy + 0.5f, x, y, w, h, r)) - half;
            float cov = 0.5f - d;
            if (cov <= 0) continue;
            if (cov > 1) cov = 1;
            blend_px(c, xx, yy, col, cov * a);
        }
    }
}

void circle(Cv *c, float cx, float cy, float r, uint32_t col) {
    rrect(c, cx - r, cy - r, r * 2, r * 2, r, col);
}
void circle_line(Cv *c, float cx, float cy, float r, float thick, uint32_t col) {
    rrect_line(c, cx - r, cy - r, r * 2, r * 2, r, thick, col);
}

void shadow(Cv *c, float x, float y, float w, float h, float r, int spread, uint32_t col, float strength) {
    int x0 = (int)x - spread, y0 = (int)y - spread;
    int x1 = (int)(x + w) + spread, y1 = (int)(y + h) + spread;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
    if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    float a = (col >> 24) / 255.0f * strength;
    for (int yy = y0; yy < y1; yy++) {
        for (int xx = x0; xx < x1; xx++) {
            float d = sd_rrect(xx + 0.5f, yy + 0.5f, x, y, w, h, r);
            float t = d <= 0 ? 0 : d / (float)spread;
            if (t >= 1) continue;
            float k = 1.0f - t;
            blend_px(c, xx, yy, col, a * k * k);
        }
    }
}

void grad_rect(Cv *c, int x, int y, int w, int h, uint32_t top, uint32_t bottom) {
    if (w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > c->w ? c->w : x + w, y1 = y + h > c->h ? c->h : y + h;
    for (int yy = y0; yy < y1; yy++) {
        float t = h > 1 ? (float)(yy - y) / (float)(h - 1) : 0;
        uint32_t col = mix(top, bottom, t);
        float a = (col >> 24) / 255.0f;
        for (int xx = x0; xx < x1; xx++) blend_px(c, xx, yy, col, a);
    }
}

static int point_in_poly(const float *xy, int n, float px, float py) {
    int in = 0;
    for (int i = 0, j = n - 1; i < n; j = i++) {
        float xi = xy[i * 2], yi = xy[i * 2 + 1], xj = xy[j * 2], yj = xy[j * 2 + 1];
        if (((yi > py) != (yj > py)) && (px < (xj - xi) * (py - yi) / (yj - yi) + xi)) in = !in;
    }
    return in;
}

void poly(Cv *c, const float *xy, int n, uint32_t col) {
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    for (int i = 0; i < n; i++) {
        float x = xy[i * 2], y = xy[i * 2 + 1];
        if (x < minx) minx = x; if (x > maxx) maxx = x;
        if (y < miny) miny = y; if (y > maxy) maxy = y;
    }
    int x0 = (int)minx, y0 = (int)miny, x1 = (int)maxx + 1, y1 = (int)maxy + 1;
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
    if (x1 > c->w) x1 = c->w; if (y1 > c->h) y1 = c->h;
    float a = (col >> 24) / 255.0f;
    for (int yy = y0; yy < y1; yy++) {
        for (int xx = x0; xx < x1; xx++) {
            int hit = 0;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++)
                    hit += point_in_poly(xy, n, xx + 0.25f + sx * 0.5f, yy + 0.25f + sy * 0.5f);
            if (hit) blend_px(c, xx, yy, col, a * hit / 4.0f);
        }
    }
}

void cursor_draw(Cv *c, int x, int y) {
    static const float arrow[] = {
        0, 0,  0, 17.2f,  4.3f, 13.2f,  7.2f, 19.6f,  9.6f, 18.6f,  6.8f, 12.2f,  12.2f, 12.2f
    };
    float px[14], out[14];
    for (int i = 0; i < 7; i++) { px[i * 2] = x + arrow[i * 2]; px[i * 2 + 1] = y + arrow[i * 2 + 1]; }
    /* outline: grow polygon about tip */
    for (int i = 0; i < 7; i++) {
        float dx = px[i * 2] - x, dy = px[i * 2 + 1] - y;
        float l = sqrtf(dx * dx + dy * dy);
        float k = l > 0 ? (l + 1.6f) / l : 1;
        out[i * 2] = x + dx * k + 0.4f; out[i * 2 + 1] = y + dy * k + 0.4f;
    }
    poly(c, out, 7, 0xFFFFFFFF);
    poly(c, px, 7, 0xFF0B0B10);
}

/* ------------------------------------------------------------------ */
/* Images                                                             */
/* ------------------------------------------------------------------ */
Img *img_load(const char *path) {
    int w = 0, h = 0, n = 0;
    uint32_t sz = 0;
    uint8_t *src = kfs_map(path, &sz);
    if (!src || !sz) return NULL;
    unsigned char *data = stbi_load_from_memory(src, (int)sz, &w, &h, &n, 4);
    if (!data) return NULL;
    Img *im = (Img *)calloc(1, sizeof(Img));
    im->w = w; im->h = h;
    im->px = (uint32_t *)malloc((size_t)w * h * 4);
    memcpy(im->px, data, (size_t)w * h * 4);
    stbi_image_free(data);
    return im;
}
void img_free(Img *im) { if (im) { free(im->px); free(im); } }

Img *img_scale(Img *src, int w, int h) {
    Img *dst = (Img *)calloc(1, sizeof(Img));
    dst->w = w; dst->h = h;
    dst->px = (uint32_t *)malloc((size_t)w * h * 4);
    for (int y = 0; y < h; y++) {
        float fy = (y + 0.5f) * src->h / h - 0.5f;
        int y0 = (int)floorf(fy); float ty = fy - y0;
        int y1 = y0 + 1;
        if (y0 < 0) y0 = 0; if (y1 >= src->h) y1 = src->h - 1; if (y0 >= src->h) y0 = src->h - 1;
        for (int x = 0; x < w; x++) {
            float fx = (x + 0.5f) * src->w / w - 0.5f;
            int x0 = (int)floorf(fx); float tx = fx - x0;
            int x1 = x0 + 1;
            if (x0 < 0) x0 = 0; if (x1 >= src->w) x1 = src->w - 1; if (x0 >= src->w) x0 = src->w - 1;
            uint32_t p00 = src->px[y0 * src->w + x0], p10 = src->px[y0 * src->w + x1];
            uint32_t p01 = src->px[y1 * src->w + x0], p11 = src->px[y1 * src->w + x1];
            uint32_t o = 0;
            for (int sh = 0; sh < 32; sh += 8) {
                float a = (p00 >> sh) & 255, b = (p10 >> sh) & 255, c2 = (p01 >> sh) & 255, d = (p11 >> sh) & 255;
                float top = a + (b - a) * tx, bot = c2 + (d - c2) * tx;
                uint32_t v = (uint32_t)(top + (bot - top) * ty + 0.5f) & 255;
                o |= v << sh;
            }
            dst->px[y * w + x] = o;
        }
    }
    return dst;
}

/* sample source pixel with bilinear interpolation, returns ARGB (straight alpha) */
static inline uint32_t sample_img(Img *im, float fx, float fy) {
    if (fx < 0) fx = 0; if (fy < 0) fy = 0;
    if (fx > im->w - 1) fx = im->w - 1;
    if (fy > im->h - 1) fy = im->h - 1;
    int x0 = (int)fx, y0 = (int)fy;
    int x1 = x0 + 1 < im->w ? x0 + 1 : x0, y1 = y0 + 1 < im->h ? y0 + 1 : y0;
    float tx = fx - x0, ty = fy - y0;
    uint32_t p00 = im->px[y0 * im->w + x0], p10 = im->px[y0 * im->w + x1];
    uint32_t p01 = im->px[y1 * im->w + x0], p11 = im->px[y1 * im->w + x1];
    uint32_t o = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        float a = (p00 >> sh) & 255, b = (p10 >> sh) & 255, c2 = (p01 >> sh) & 255, d = (p11 >> sh) & 255;
        float top = a + (b - a) * tx, bot = c2 + (d - c2) * tx;
        o |= ((uint32_t)(top + (bot - top) * ty + 0.5f) & 255) << sh;
    }
    return o;
}

void blit_crop(Cv *c, Img *im, int sx, int sy, int sw, int sh, int x, int y, int w, int h, float alpha) {
    if (!im || w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > c->w ? c->w : x + w, y1 = y + h > c->h ? c->h : y + h;
    for (int yy = y0; yy < y1; yy++) {
        float fy = sy + (yy - y + 0.5f) * sh / h - 0.5f;
        for (int xx = x0; xx < x1; xx++) {
            float fx = sx + (xx - x + 0.5f) * sw / w - 0.5f;
            uint32_t p = sample_img(im, fx, fy);
            float a = ((p >> 24) & 255) / 255.0f * alpha;
            if (a > 0.002f) blend_px(c, xx, yy, p, a);
        }
    }
}

void blit(Cv *c, Img *im, int x, int y, int w, int h, float alpha) {
    if (!im) return;
    blit_crop(c, im, 0, 0, im->w, im->h, x, y, w, h, alpha);
}

void blit_cover(Cv *c, Img *im, float alpha) {
    if (!im) return;
    float sc = (float)c->w / im->w;
    float sy = (float)c->h / im->h;
    if (sy > sc) sc = sy;
    float dw = im->w * sc, dh = im->h * sc;
    float ox = (c->w - dw) * 0.5f, oy = (c->h - dh) * 0.5f;
    for (int yy = 0; yy < c->h; yy++) {
        float fy = (yy + 0.5f - oy) / sc - 0.5f;
        for (int xx = 0; xx < c->w; xx++) {
            float fx = (xx + 0.5f - ox) / sc - 0.5f;
            uint32_t p = sample_img(im, fx, fy);
            float a = ((p >> 24) & 255) / 255.0f * alpha;
            blend_px(c, xx, yy, p, a);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Fonts and text                                                     */
/* ------------------------------------------------------------------ */
typedef struct {
    stbtt_fontinfo fi;
    unsigned char *data;
} Font;

typedef struct {
    uint32_t key; /* font | size | codepoint */
    int w, h, xoff, yoff, adv;
    unsigned char *bmp;
} Glyph;

#define GCACHE 16384
static Font g_fonts[3];
static int g_fonts_ok = 0;
static Glyph g_glyphs[GCACHE];
static int g_nglyphs = 0;

static unsigned char *read_all(const char *path, long *len) {
    uint32_t size = 0;
    unsigned char *d = kfs_map(path, &size);
    if (!d) return NULL;
    if (len) *len = (long)size;
    return d;
}

int gfx_init(void) {
    if (g_fonts_ok) return 0;
    const char *names[3] = { "DejaVuSans.ttf", "DejaVuSans-Bold.ttf", "DejaVuSansMono.ttf" };
    char path[256];
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof(path), "%s/%s", AIRLINK_FONTS, names[i]);
        long len;
        g_fonts[i].data = read_all(path, &len);
        if (!g_fonts[i].data) return -1;
        int off = stbtt_GetFontOffsetForIndex(g_fonts[i].data, 0);
        if (!stbtt_InitFont(&g_fonts[i].fi, g_fonts[i].data, off)) return -1;
    }
    g_fonts_ok = 1;
    return 0;
}

static Glyph *get_glyph(int font, int size, uint32_t cp) {
    uint32_t key = ((uint32_t)font << 28) | ((uint32_t)size << 16) | (cp & 0xFFFF);
    /* linear probe lookup */
    uint32_t h = (key * 2654435761u) & (GCACHE - 1);
    for (int i = 0; i < GCACHE; i++) {
        Glyph *g = &g_glyphs[(h + i) & (GCACHE - 1)];
        if (g->key == key) return g;
        if (g->key == 0) {
            /* create */
            Font *f = &g_fonts[font];
            float scale = stbtt_ScaleForPixelHeight(&f->fi, (float)size);
            int adv, lsb;
            stbtt_GetCodepointHMetrics(&f->fi, (int)cp, &adv, &lsb);
            int w = 0, hh = 0, xo = 0, yo = 0;
            unsigned char *bmp = stbtt_GetCodepointBitmap(&f->fi, 0, scale, (int)cp, &w, &hh, &xo, &yo);
            g->key = key; g->w = w; g->h = hh; g->xoff = xo; g->yoff = yo;
            g->adv = (int)lroundf(adv * scale);
            if (w > 0 && hh > 0) {
                g->bmp = (unsigned char *)malloc((size_t)w * hh);
                memcpy(g->bmp, bmp, (size_t)w * hh);
            } else g->bmp = NULL;
            if (bmp) stbtt_FreeBitmap(bmp, NULL);
            if (g->key == 0) g->key = 1;
            g_nglyphs++;
            return g;
        }
    }
    return NULL;
}

/* decode one utf-8 codepoint, advance pointer */
static uint32_t utf8_next(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    uint32_t cp = *s++;
    if (cp >= 0xF0 && s[0] && s[1] && s[2]) { cp = ((cp & 7) << 18) | ((s[0] & 63) << 12) | ((s[1] & 63) << 6) | (s[2] & 63); s += 3; }
    else if (cp >= 0xE0 && s[0] && s[1]) { cp = ((cp & 15) << 12) | ((s[0] & 63) << 6) | (s[1] & 63); s += 2; }
    else if (cp >= 0xC0 && s[0]) { cp = ((cp & 31) << 6) | (s[0] & 63); s += 1; }
    *ps = (const char *)s;
    return cp;
}

static float font_scale(int font, int size) {
    return stbtt_ScaleForPixelHeight(&g_fonts[font].fi, (float)size);
}

int text_w(int font, int size, const char *s) {
    if (!g_fonts_ok) return 0;
    float scale = font_scale(font, size);
    int w = 0, prev = 0;
    while (*s) {
        uint32_t cp = utf8_next(&s);
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&g_fonts[font].fi, (int)cp, &adv, &lsb);
        if (prev) w += (int)lroundf(stbtt_GetCodepointKernAdvance(&g_fonts[font].fi, prev, (int)cp) * scale);
        w += (int)lroundf(adv * scale);
        prev = (int)cp;
    }
    return w;
}

int text(Cv *c, int font, int size, int x, int y, uint32_t col, const char *s) {
    if (!g_fonts_ok || !s) return 0;
    float scale = font_scale(font, size);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&g_fonts[font].fi, &asc, &desc, &gap);
    int baseline = y + (int)lroundf(asc * scale);
    float pen = (float)x;
    int prev = 0;
    float ca = (col >> 24) / 255.0f;
    while (*s) {
        uint32_t cp = utf8_next(&s);
        if (prev) pen += stbtt_GetCodepointKernAdvance(&g_fonts[font].fi, prev, (int)cp) * scale;
        Glyph *g = cp < 0x10000 ? get_glyph(font, size, cp) : NULL;
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&g_fonts[font].fi, (int)cp, &adv, &lsb);
        if (g && g->bmp) {
            int gx = (int)lroundf(pen) + g->xoff, gy = baseline + g->yoff;
            for (int yy = 0; yy < g->h; yy++) {
                int py = gy + yy;
                if (py < 0 || py >= c->h) continue;
                const unsigned char *row = g->bmp + yy * g->w;
                for (int xx = 0; xx < g->w; xx++) {
                    if (!row[xx]) continue;
                    blend_px(c, gx + xx, py, col, row[xx] / 255.0f * ca);
                }
            }
        }
        pen += adv * scale;
        prev = (int)cp;
    }
    return (int)lroundf(pen - x);
}

int textf(Cv *c, int font, int size, int x, int y, uint32_t col, const char *fmt, ...) {
    char buf[1024];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return text(c, font, size, x, y, col, buf);
}
int text_center(Cv *c, int font, int size, int cx, int y, uint32_t col, const char *s) {
    int w = text_w(font, size, s);
    return text(c, font, size, cx - w / 2, y, col, s);
}
int text_right(Cv *c, int font, int size, int rx, int y, uint32_t col, const char *s) {
    int w = text_w(font, size, s);
    return text(c, font, size, rx - w, y, col, s);
}

/* ------------------------------------------------------------------ */
/* Display: present the canvas on the firmware framebuffer             */
/* ------------------------------------------------------------------ */
int disp_open(Disp *d) {
    memset(d, 0, sizeof(*d));
    if (!kfb.present) return -1;
    d->fd = 1;
    d->mem = kfb.addr;
    d->w = (int)kfb.w; d->h = (int)kfb.h; d->bpp = (int)kfb.bpp;
    d->line_len = (int)kfb.pitch;
    d->mapsize = (size_t)kfb.pitch * kfb.h;
    d->r_off = 16; d->g_off = 8; d->b_off = 0;
    snprintf(d->name, sizeof(d->name), "%s", kfb.name);
    return 0;
}
void disp_close(Disp *d) { d->mem = NULL; d->fd = -1; }
int disp_check(Disp *d) { (void)d; return 0; }

void disp_present(Disp *d, Cv *c) {
    if (!d->mem) return;
    int n = d->w < c->w ? d->w : c->w;
    int rows = d->h < c->h ? d->h : c->h;
    if (d->bpp == 32) {
        for (int y = 0; y < rows; y++) {
            uint32_t *dst = (uint32_t *)(d->mem + (size_t)y * (size_t)d->line_len);
            uint32_t *src = c->px + (size_t)y * (size_t)c->w;
            memcpy(dst, src, (size_t)n * 4);
        }
    } else if (d->bpp == 24) {
        for (int y = 0; y < rows; y++) {
            uint8_t *dst = d->mem + (size_t)y * (size_t)d->line_len;
            uint32_t *src = c->px + (size_t)y * (size_t)c->w;
            for (int x = 0; x < n; x++) {
                uint32_t p = src[x];
                dst[x * 3 + 0] = (uint8_t)(p & 255);
                dst[x * 3 + 1] = (uint8_t)((p >> 8) & 255);
                dst[x * 3 + 2] = (uint8_t)((p >> 16) & 255);
            }
        }
    } else if (d->bpp == 16) {
        for (int y = 0; y < rows; y++) {
            uint16_t *dst = (uint16_t *)(d->mem + (size_t)y * (size_t)d->line_len);
            uint32_t *src = c->px + (size_t)y * (size_t)c->w;
            for (int x = 0; x < n; x++) {
                uint32_t p = src[x];
                uint32_t r = ((p >> 16) & 255) >> 3, g = ((p >> 8) & 255) >> 2, b = (p & 255) >> 3;
                dst[x] = (uint16_t)((r << 11) | (g << 5) | b);
            }
        }
    }
}
