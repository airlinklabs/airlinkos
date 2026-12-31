/* Airlink OS - Calculator: macOS-style dark calculator */
#include "session.h"
#include "util.h"
#include "widgets.h"

typedef struct {
    char disp[32];
    double acc;
    char op;
    int fresh;      /* next digit starts a new number */
    int error;
    int btn[20][4]; /* x, y, w, h per button */
} Calc;

static const char *keys[5][4] = {
    { "AC", "+/-", "%", "/" },
    { "7", "8", "9", "*" },
    { "4", "5", "6", "-" },
    { "1", "2", "3", "+" },
    { "0", ".", "=", "" }
};

static double parse_num(const char *s) {
    double v = 0; int sign = 1, i = 0;
    while (s[i] == ' ') i++;
    if (s[i] == '-') { sign = -1; i++; } else if (s[i] == '+') i++;
    int seen = 0;
    while (s[i] >= '0' && s[i] <= '9') { v = v * 10 + (s[i] - '0'); i++; seen = 1; }
    if (s[i] == '.') {
        i++; double f = 0.1;
        while (s[i] >= '0' && s[i] <= '9') { v += (s[i] - '0') * f; f *= 0.1; i++; seen = 1; }
    }
    (void)seen;
    return sign * v;
}

static void fmt_num(char *out, size_t n, double v) {
    if (v != v) { snprintf(out, n, "Error"); return; }
    if (v > 1e15 || v < -1e15) { snprintf(out, n, "Error"); return; }
    long long iv = (long long)v;
    double frac = v - (double)iv;
    if (frac < 0) frac = -frac;
    if (frac < 1e-9) { snprintf(out, n, "%lld", iv); return; }
    /* print fixed with 8 decimals, then trim zeros */
    int neg = v < 0;
    double av = neg ? -v : v;
    long long ip = (long long)av;
    double f = av - (double)ip;
    char dec[16]; int di = 0;
    for (int i = 0; i < 8; i++) { f *= 10; int d = (int)f; dec[di++] = (char)('0' + d); f -= d; }
    while (di > 0 && dec[di - 1] == '0') di--;
    dec[di] = 0;
    if (di == 0) snprintf(out, n, "%s%lld", neg ? "-" : "", ip);
    else snprintf(out, n, "%s%lld.%s", neg ? "-" : "", ip, dec);
}

static void calc_set(Calc *c, double v) { fmt_num(c->disp, sizeof(c->disp), v); }
static double calc_val(Calc *c) { return parse_num(c->disp); }

static void calc_digit(Calc *c, const char *s) {
    if (c->error) { snprintf(c->disp, sizeof(c->disp), "0"); c->error = 0; c->fresh = 1; }
    if (c->fresh) { c->disp[0] = 0; c->fresh = 0; }
    if (!strcmp(s, ".")) {
        if (strchr(c->disp, '.')) return;
        if (!c->disp[0]) snprintf(c->disp, sizeof(c->disp), "0");
    }
    int l = (int)strlen(c->disp);
    if (l >= 15) return;
    if (l == 1 && c->disp[0] == '0' && strcmp(s, ".") != 0) { c->disp[0] = s[0]; c->disp[1] = 0; return; }
    c->disp[l] = s[0]; c->disp[l + 1] = 0;
}

static void calc_op(Calc *c, char op) {
    if (c->error) return;
    double v = calc_val(c);
    if (c->op && !c->fresh) {
        if (c->op == '+') c->acc += v;
        else if (c->op == '-') c->acc -= v;
        else if (c->op == '*') c->acc *= v;
        else if (c->op == '/') { if (v == 0) { c->error = 1; snprintf(c->disp, sizeof(c->disp), "Error"); return; } c->acc /= v; }
        calc_set(c, c->acc);
    } else if (!c->op) {
        c->acc = v;
    }
    c->op = op;
    c->fresh = 1;
}
static void calc_eq(Calc *c) {
    if (c->error) return;
    if (!c->op) return;
    double v = calc_val(c);
    double r = c->acc;
    if (c->op == '+') r += v;
    else if (c->op == '-') r -= v;
    else if (c->op == '*') r *= v;
    else if (c->op == '/') { if (v == 0) { c->error = 1; snprintf(c->disp, sizeof(c->disp), "Error"); return; } r /= v; }
    c->acc = r; c->op = 0; c->fresh = 1;
    calc_set(c, r);
}
static void calc_press(Calc *c, const char *k) {
    if (!strcmp(k, "AC")) { c->acc = 0; c->op = 0; c->fresh = 1; c->error = 0; snprintf(c->disp, sizeof(c->disp), "0"); return; }
    if (!strcmp(k, "+/-")) {
        if (c->disp[0] == '-') memmove(c->disp, c->disp + 1, strlen(c->disp));
        else if (strcmp(c->disp, "0") != 0) { memmove(c->disp + 1, c->disp, strlen(c->disp) + 1); c->disp[0] = '-'; }
        return;
    }
    if (!strcmp(k, "%")) { double v = calc_val(c) / 100.0; calc_set(c, v); c->fresh = 1; return; }
    if (!strcmp(k, "=")) { calc_eq(c); return; }
    if (!strcmp(k, "+") || !strcmp(k, "-") || !strcmp(k, "*") || !strcmp(k, "/")) { calc_op(c, k[0]); return; }
    calc_digit(c, k);
}

static void *calc_create(void) {
    Calc *c = (Calc *)calloc(1, sizeof(Calc));
    snprintf(c->disp, sizeof(c->disp), "0");
    c->fresh = 1;
    return c;
}
static void calc_destroy(void *st) { free(st); }

static void calc_draw(void *st, Cv *c, int x, int y, int w, int h, int focused) {
    (void)focused;
    Calc *cl = (Calc *)st;
    if (!cl) return;
    rect(c, x, y, w, h, 0xFF1C1C1E);
    int pad = 16;
    /* display */
    int dh = 74;
    rrect(c, (float)x + pad, (float)y + 12, (float)(w - pad * 2), (float)dh, 12, 0xFF121214);
    int fsize = (int)strlen(cl->disp) > 10 ? 20 : 30;
    text_right(c, F_BOLD, fsize, x + w - pad - 16, y + 12 + (dh - fsize - 6) / 2, C_TEXT, cl->disp);
    /* buttons */
    int gx = x + pad, gy = y + 12 + dh + 14;
    int gw = w - pad * 2, gh = h - (12 + dh + 14) - pad;
    int gap = 8;
    int bw = (gw - gap * 3) / 4;
    int bh = (gh - gap * 4) / 5;
    if (bw < 20) bw = 20;
    if (bh < 20) bh = 20;
    for (int r = 0; r < 5; r++) {
        for (int col = 0; col < 4; col++) {
            if (r == 4 && col == 3) continue;
            const char *k = keys[r][col];
            int bx = gx + col * (bw + gap), by = gy + r * (bh + gap);
            int w2 = (r == 4 && col == 0) ? bw * 2 + gap : bw;
            cl->btn[r * 4 + col][0] = bx; cl->btn[r * 4 + col][1] = by;
            cl->btn[r * 4 + col][2] = w2; cl->btn[r * 4 + col][3] = bh;
            int hov = hit(mouse_x, mouse_y, bx, by, w2, bh);
            uint32_t bg;
            if (col == 3) bg = hov ? 0xFFFFB340 : 0xFFFF9F0A;
            else if (r == 0) bg = hov ? 0xFF8E8E93 : 0xFF636366;
            else bg = hov ? 0xFF6E6E73 : 0xFF4A4A4E;
            rrect(c, (float)bx, (float)by, (float)w2, (float)bh, 12, bg);
            text_center(c, F_SANS, 18, bx + w2 / 2, by + bh / 2 - 11, C_TEXT, k);
        }
    }
}

static void calc_click(void *st, int mx, int my) {
    Calc *cl = (Calc *)st;
    if (!cl) return;
    for (int r = 0; r < 5; r++) {
        for (int col = 0; col < 4; col++) {
            if (r == 4 && col == 3) continue;
            int *b = cl->btn[r * 4 + col];
            if (b[2] > 0 && hit(mx, my, b[0], b[1], b[2], b[3])) { calc_press(cl, keys[r][col]); return; }
        }
    }
}

static void calc_key(void *st, KeyEv e, int ctrl, int shift) {
    (void)ctrl; (void)shift;
    Calc *cl = (Calc *)st;
    if (!cl) return;
    if (e.ch >= '0' && e.ch <= '9') { char k[2] = { (char)e.ch, 0 }; calc_digit(cl, k); return; }
    if (e.ch == '.') { calc_digit(cl, "."); return; }
    if (e.ch == '+') { calc_op(cl, '+'); return; }
    if (e.ch == '-') { calc_op(cl, '-'); return; }
    if (e.ch == '*') { calc_op(cl, '*'); return; }
    if (e.ch == '/') { calc_op(cl, '/'); return; }
    if (e.key == ALK_ENTER || e.ch == '=') { calc_eq(cl); return; }
    if (e.key == ALK_BACKSPACE) {
        int l = (int)strlen(cl->disp);
        if (l > 1) cl->disp[l - 1] = 0; else snprintf(cl->disp, sizeof(cl->disp), "0");
        cl->fresh = 0;
        return;
    }
    if (e.key == ALK_ESCAPE) { calc_press(cl, "AC"); return; }
}

static void calc_scroll(void *st, int delta) { (void)st; (void)delta; }
static void calc_drag(void *st, int mx, int my, int down) { (void)st; (void)mx; (void)my; (void)down; }
static int calc_wants_exit(void *st) { (void)st; return 0; }

const AppDef app_calc = { calc_create, calc_destroy, calc_draw, calc_key,
                          calc_click, calc_scroll, calc_drag, calc_wants_exit };
