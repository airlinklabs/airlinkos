/* Airlink OS - software rendering library (draws on a RAM canvas, presents to /dev/fb0) */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

/* fonts */
#define F_SANS 0
#define F_BOLD 1
#define F_MONO 2

typedef struct { uint32_t *px; int w, h; } Cv;

typedef struct {
    int fd;
    uint8_t *mem;
    size_t mapsize;
    int w, h;      /* visible resolution */
    int bpp;
    int line_len;  /* bytes per line */
    uint32_t r_off, g_off, b_off; /* bit offsets */
    uint32_t r_len, g_len, b_len;
    char name[64]; /* framebuffer driver name, e.g. simpledrmdrmfb / nouveaudrmfb */
} Disp;

typedef struct { uint32_t *px; int w, h; } Img;

/* display */
int disp_open(Disp *d);                 /* 0 ok, -1 no framebuffer */
void disp_close(Disp *d);
void disp_present(Disp *d, Cv *c);
int disp_check(Disp *d);                /* returns 1 if the framebuffer changed and was reopened */
void cv_init(Cv *c, int w, int h);
void cv_free(Cv *c);

/* canvas basics */
void fill(Cv *c, uint32_t col);
void rect(Cv *c, int x, int y, int w, int h, uint32_t col);
void rect_f(Cv *c, float x, float y, float w, float h, uint32_t col);
void rrect(Cv *c, float x, float y, float w, float h, float r, uint32_t col);
void rrect_line(Cv *c, float x, float y, float w, float h, float r, float thick, uint32_t col);
void circle(Cv *c, float cx, float cy, float r, uint32_t col);
void circle_line(Cv *c, float cx, float cy, float r, float thick, uint32_t col);
void shadow(Cv *c, float x, float y, float w, float h, float r, int spread, uint32_t col, float strength);
void grad_rect(Cv *c, int x, int y, int w, int h, uint32_t top, uint32_t bottom);
void poly(Cv *c, const float *xy, int n, uint32_t col);

/* images */
Img *img_load(const char *path);
Img *img_scale(Img *src, int w, int h);
void img_free(Img *im);
void blit(Cv *c, Img *im, int x, int y, int w, int h, float alpha);
void blit_crop(Cv *c, Img *im, int sx, int sy, int sw, int sh, int x, int y, int w, int h, float alpha);
/* draw image scaled to cover the whole canvas (wallpaper) */
void blit_cover(Cv *c, Img *im, float alpha);

/* text */
int gfx_init(void);
int text_w(int font, int size, const char *s);
int text(Cv *c, int font, int size, int x, int y, uint32_t col, const char *s);
int textf(Cv *c, int font, int size, int x, int y, uint32_t col, const char *fmt, ...);
int text_center(Cv *c, int font, int size, int cx, int y, uint32_t col, const char *s);
int text_right(Cv *c, int font, int size, int rx, int y, uint32_t col, const char *s);

/* mouse cursor (arrow) drawn into the canvas at x,y */
void cursor_draw(Cv *c, int x, int y);

/* wall clock in ms */
long long now_ms(void);

#endif
