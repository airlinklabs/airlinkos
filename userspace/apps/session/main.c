/* Airlink OS - airlink-session: macOS-style desktop environment.
 * Window manager, translucent menu bar, Dock, desktop icons and app launcher.
 */
#include "session.h"
#include "util.h"
#include "widgets.h"
#include "kernel.h"

Cv *SC = NULL;
int SW = 0, SH = 0;
Img *ICO[ICO_COUNT];

static Img *wall = NULL, *logo = NULL;
static Disp disp;

/* ------------------------------------------------------------------ */
/* window manager state                                               */
/* ------------------------------------------------------------------ */
enum { APPID_TERM = 0, APPID_FILES = 1, APPID_EDITOR = 2, APPID_CALC = 3, APPID_SETTINGS = 4, APPID_BROWSER = 5, NAPPS = 6 };
static const AppDef *app_defs[NAPPS] = { &app_term, &app_files, &app_editor, &app_calc, &app_settings, &app_browser };
static const char *app_titles[NAPPS] = { "Terminal", "Files", "TextEdit", "Calculator", "Settings", "Browser" };
static const int app_icos[NAPPS] = { ICO_TERM, ICO_FILES, ICO_EDITOR, ICO_CALC, ICO_SETTINGS, ICO_BROWSER };

#define MAXWIN 12
typedef struct {
    int used; int app; int x, y, w, h; void *st;
    int minimized, maxed;
    int px, py, pw, ph; /* restored geometry when maximized */
} Win;
static Win wins[MAXWIN];
static int zord[MAXWIN], nz = 0;
static int active = -1;
static int drag_win = -1, drag_dx = 0, drag_dy = 0;
static int menu_open = 0;
static int force_redraw = 1;

#define PANEL_H 30
#define TITLE_H 38
#define DOCK_H 76

/* clickable regions recorded while drawing (absolute screen coordinates) */
enum {
    A_LAUNCH = 1, A_PANEL_POWER, A_MENU_BLOCK, A_MENU_LOGOUT, A_MENU_REBOOT, A_MENU_POWEROFF,
    A_CLOSE, A_MIN, A_MAX, A_TITLE, A_APP, A_DESK, A_PANEL_VOLUME
};
typedef struct { int x, y, w, h, action, arg; } Hot;
static Hot hots[128];
static int nhots = 0;
static inline void add_hot(int x, int y, int w, int h, int action, int arg) {
    if (nhots < 128) { hots[nhots].x = x; hots[nhots].y = y; hots[nhots].w = w; hots[nhots].h = h; hots[nhots].action = action; hots[nhots].arg = arg; nhots++; }
}

static void dock_metrics(int *dx, int *dy, int *dw, int *dh) {
    int icon = 48, gap = 12, pad = 14;
    int w = NAPPS * icon + (NAPPS - 1) * gap + pad * 2;
    int h = 68;
    int x = (SW - w) / 2;
    int y = SH - h - 8;
    if (x < 8) x = 8;
    if (y < PANEL_H + 80) y = PANEL_H + 80;
    *dx = x; *dy = y; *dw = w; *dh = h;
}
static int work_bottom(void) {
    int dx, dy, dw, dh; dock_metrics(&dx, &dy, &dw, &dh);
    return dy;
}

/* ------------------------------------------------------------------ */
/* window helpers                                                     */
/* ------------------------------------------------------------------ */
static int win_for_app(int app) {
    for (int i = 0; i < MAXWIN; i++) if (wins[i].used && wins[i].app == app) return i;
    return -1;
}
static void focus_win(int wi) {
    if (wi < 0 || wi >= MAXWIN || !wins[wi].used) return;
    wins[wi].minimized = 0;
    int pos = -1;
    for (int i = 0; i < nz; i++) if (zord[i] == wi) pos = i;
    if (pos >= 0) {
        for (int i = pos; i < nz - 1; i++) zord[i] = zord[i + 1];
        zord[nz - 1] = wi;
    } else if (nz < MAXWIN) {
        zord[nz++] = wi;
    }
    active = wi;
    force_redraw = 1;
}
static void pick_active(void) {
    active = -1;
    for (int i = nz - 1; i >= 0; i--) {
        int wi = zord[i];
        if (wins[wi].used && !wins[wi].minimized) { active = wi; break; }
    }
}
static void open_app(int app) {
    int ex = win_for_app(app);
    if (ex >= 0) {
        if (wins[ex].minimized) wins[ex].minimized = 0;
        focus_win(ex);
        menu_open = 0;
        force_redraw = 1;
        return;
    }
    int slot = -1;
    for (int i = 0; i < MAXWIN; i++) if (!wins[i].used) { slot = i; break; }
    if (slot < 0) return;
    int w = SW - 120, h = SH - 150;
    if (w > 880) w = 880;
    if (h > 560) h = 560;
    if (app == APPID_TERM) { w = SW - 140; if (w > 820) w = 820; h = SH - 170; if (h > 500) h = 500; }
    if (app == APPID_FILES) { w = 800; h = 520; }
    if (app == APPID_EDITOR) { w = 780; h = 520; }
    if (app == APPID_CALC) { w = 310; h = 460; }
    if (app == APPID_SETTINGS) { w = 840; h = 530; }
    if (app == APPID_BROWSER) { w = SW - 100; if (w > 1000) w = 1000; h = SH - 140; if (h > 620) h = 620; }
    if (w < 280) w = 280;
    if (h < 220) h = 220;
    if (w > SW - 20) w = SW - 20;
    int maxh = work_bottom() - PANEL_H - 10;
    if (maxh < 200) maxh = SH - PANEL_H - 20;
    if (h > maxh) h = maxh;
    int off = (nz % 5) * 24;
    Win *wn = &wins[slot];
    memset(wn, 0, sizeof(*wn));
    wn->used = 1; wn->app = app;
    wn->w = w; wn->h = h;
    wn->x = (SW - w) / 2 + off - 44;
    wn->y = PANEL_H + (work_bottom() - PANEL_H - h) / 2 + off - 30;
    if (wn->y < PANEL_H + 6) wn->y = PANEL_H + 6;
    if (wn->x < 8) wn->x = 8;
    if (wn->x + wn->w > SW - 8) wn->x = SW - 8 - wn->w;
    if (wn->y + wn->h > work_bottom() - 6) wn->y = work_bottom() - 6 - wn->h;
    wn->st = app_defs[app]->create();
    zord[nz++] = slot;
    active = slot;
    menu_open = 0;
    force_redraw = 1;
}
static void close_win(int wi) {
    if (wi < 0 || !wins[wi].used) return;
    app_defs[wins[wi].app]->destroy(wins[wi].st);
    wins[wi].used = 0; wins[wi].st = NULL;
    int pos = -1;
    for (int i = 0; i < nz; i++) { if (zord[i] == wi) { pos = i; break; } }
    if (pos >= 0) { for (int i = pos; i < nz - 1; i++) zord[i] = zord[i + 1]; nz--; }
    if (drag_win == wi) drag_win = -1;
    pick_active();
    force_redraw = 1;
}
static void minimize_win(int wi) {
    if (wi < 0 || !wins[wi].used) return;
    wins[wi].minimized = 1;
    if (drag_win == wi) drag_win = -1;
    pick_active();
    force_redraw = 1;
}
static void toggle_max(int wi) {
    if (wi < 0 || !wins[wi].used) return;
    Win *wn = &wins[wi];
    if (!wn->maxed) {
        wn->px = wn->x; wn->py = wn->y; wn->pw = wn->w; wn->ph = wn->h;
        wn->x = 8; wn->y = PANEL_H + 4;
        wn->w = SW - 16;
        wn->h = work_bottom() - PANEL_H - 10;
        wn->maxed = 1;
    } else {
        wn->x = wn->px; wn->y = wn->py; wn->w = wn->pw; wn->h = wn->ph;
        wn->maxed = 0;
    }
    focus_win(wi);
    force_redraw = 1;
}
static void quit_session(const char *what) {
    power_request(what);
}

/* ------------------------------------------------------------------ */
/* small helpers                                                      */
/* ------------------------------------------------------------------ */
static void get_net(char *name, size_t n, int *has_ip) {
    name[0] = 0; *has_ip = 0;
    if (!net_present) return;
    snprintf(name, n, "%s", net_ifname);
    *has_ip = net_link && net_dhcp_state == 2 && net_ip != 0;
}

/* ------------------------------------------------------------------ */
/* drawing: desktop background + icons + panel                        */
/* ------------------------------------------------------------------ */
static void draw_desktop_icons(void) {
    int x = SW - 102;
    for (int i = 0; i < NAPPS; i++) {
        int y = PANEL_H + 16 + i * 94;
        int hov = hit(mouse_x, mouse_y, x, y, 80, 86);
        if (hov) rrect(SC, (float)x, (float)y, 80, 86, 14, rgba(255, 255, 255, 20));
        if (ICO[app_icos[i]]) blit(SC, ICO[app_icos[i]], x + 24, y + 4, 52, 52, 1.0f);
        text_ell(SC, F_SANS, 12, x + 40 - text_w(F_SANS, 12, app_titles[i]) / 2, y + 62, hov ? C_TEXT : rgba(245, 245, 247, 230), app_titles[i], 76);
        add_hot(x, y, 80, 86, A_LAUNCH, i);
    }
    text(SC, F_SANS, 11, 18, SH - 22, rgba(245, 245, 247, 110),
         "Airlink OS " AIRLINK_VERSION "  \"" AIRLINK_CODENAME "\"");
}

static void draw_traffic_light(int cx, int cy, uint32_t base, uint32_t glyph, int kind, int hovered, int focused) {
    uint32_t col = focused ? base : rgba(255, 255, 255, 42);
    circle(SC, (float)cx, (float)cy, 7.0f, col);
    circle_line(SC, (float)cx, (float)cy, 7.0f, 1.0f, rgba(0, 0, 0, 70));
    if (!hovered || !focused) return;
    if (kind == 0) {
        ic_close(SC, (float)cx, (float)cy, 4.0f, glyph);
    } else if (kind == 1) {
        rrect(SC, (float)cx - 3.5f, (float)cy - 1.0f, 7.0f, 2.0f, 1.0f, glyph);
    } else {
        /* expand arrows: plus */
        rrect(SC, (float)cx - 3.5f, (float)cy - 1.0f, 7.0f, 2.0f, 1.0f, glyph);
        rrect(SC, (float)cx - 1.0f, (float)cy - 3.5f, 2.0f, 7.0f, 1.0f, glyph);
    }
}

static void draw_window(int wi) {
    Win *wn = &wins[wi];
    if (!wn->used || wn->minimized) return;
    int x = wn->x, y = wn->y, w = wn->w, h = wn->h;
    if (wn->maxed) { x = 8; y = PANEL_H + 4; w = SW - 16; h = work_bottom() - PANEL_H - 10; }
    int focused = wi == active;
    int r = 12;

    /* save bottom corners so we can restore the rounded shape after app content is drawn */
    int csz = r;
    uint32_t bl_save[16 * 16], br_save[16 * 16];
    if (csz > 16) csz = 16;
    for (int yy = 0; yy < csz; yy++) {
        int py = y + h - csz + yy;
        if (py < 0 || py >= SH) continue;
        for (int xx = 0; xx < csz; xx++) {
            int lx = x + xx, rx = x + w - csz + xx;
            bl_save[yy * csz + xx] = ((unsigned)lx < (unsigned)SW) ? SC->px[py * SW + lx] : 0;
            br_save[yy * csz + xx] = ((unsigned)rx < (unsigned)SW) ? SC->px[py * SW + rx] : 0;
        }
    }

    shadow(SC, (float)x, (float)y + 8, (float)w, (float)h, (float)r, 38, rgba(0, 0, 0, 255), focused ? 0.60f : 0.40f);
    rrect(SC, (float)x, (float)y, (float)w, (float)h, (float)r, rgba(28, 28, 30, 253));
    rrect_line(SC, x + 0.5f, y + 0.5f, (float)w - 1, (float)h - 1, (float)r, 1, focused ? rgba(255, 255, 255, 38) : rgba(255, 255, 255, 18));

    /* title bar background */
    rect(SC, x + 1, y + r, w - 2, TITLE_H - r, rgba(42, 42, 46, 253));
    rect(SC, x + 1, y + TITLE_H - 1, w - 2, 1, rgba(0, 0, 0, 130));
    /* subtle top highlight */
    rect(SC, x + r, y + 1, w - r * 2, 1, rgba(255, 255, 255, 24));

    /* centered title */
    int tmaxw = w - 168;
    if (tmaxw < 40) tmaxw = 40;
    int tfull = text_w(F_BOLD, 13, app_titles[wn->app]);
    int tw = tfull > tmaxw ? tmaxw : tfull;
    text_ell(SC, F_BOLD, 13, x + (w - tw) / 2, y + (TITLE_H - 17) / 2, focused ? C_TEXT : C_MUTED, app_titles[wn->app], tmaxw);

    /* traffic-light controls, top-left */
    int ccy = y + TITLE_H / 2;
    int cxs[3] = { x + 20, x + 40, x + 60 };
    uint32_t bases[3] = { 0xFFFF5F57, 0xFFFEBC2E, 0xFF28C840 };
    uint32_t glyphs[3] = { 0xFF7A0F0A, 0xFF9A6300, 0xFF0A6B14 };
    for (int k = 0; k < 3; k++) {
        int hov = !menu_open && hit(mouse_x, mouse_y, cxs[k] - 9, ccy - 10, 18, 20);
        draw_traffic_light(cxs[k], ccy, bases[k], glyphs[k], k, hov, focused);
    }

    /* app content */
    app_defs[wn->app]->draw(wn->st, SC, x + 1, y + TITLE_H, w - 2, h - TITLE_H - 1, focused);

    /* restore rounded bottom corners with soft mask */
    for (int yy = 0; yy < csz; yy++) {
        int py = y + h - csz + yy;
        if (py < 0 || py >= SH) continue;
        for (int xx = 0; xx < csz; xx++) {
            float lx = (float)xx + 0.5f, ly = (float)yy + 0.5f;
            float dd = (float)(csz - lx) * (csz - lx) + (float)(csz - ly) * (csz - ly);
            float dist = sqrtf(dd) - (float)r;
            float cov = 0.5f - dist; if (cov < 0) cov = 0; if (cov > 1) cov = 1;
            int plx = x + xx, prx = x + w - csz + xx;
            if ((unsigned)plx < (unsigned)SW && py < SH) {
                uint32_t cur = SC->px[py * SW + plx], sv = bl_save[yy * csz + xx];
                uint32_t o = 0;
                for (int sh = 0; sh < 32; sh += 8) {
                    float a = (cur >> sh) & 255, b = (sv >> sh) & 255;
                    o |= ((uint32_t)(a * cov + b * (1 - cov) + 0.5f) & 255) << sh;
                }
                SC->px[py * SW + plx] = o;
            }
            if ((unsigned)prx < (unsigned)SW && py < SH) {
                uint32_t cur = SC->px[py * SW + prx], sv = br_save[yy * csz + xx];
                uint32_t o = 0;
                for (int sh = 0; sh < 32; sh += 8) {
                    float a = (cur >> sh) & 255, b = (sv >> sh) & 255;
                    o |= ((uint32_t)(a * cov + b * (1 - cov) + 0.5f) & 255) << sh;
                }
                SC->px[py * SW + prx] = o;
            }
        }
    }

    /* click regions: title drag first, then controls in front */
    add_hot(x, y, w, TITLE_H, A_TITLE, wi);
    add_hot(cxs[0] - 10, y, 20, TITLE_H, A_CLOSE, wi);
    add_hot(cxs[1] - 10, y, 20, TITLE_H, A_MIN, wi);
    add_hot(cxs[2] - 10, y, 20, TITLE_H, A_MAX, wi);
    add_hot(x + 1, y + TITLE_H, w - 2, h - TITLE_H - 1, A_APP, wi);
}

static void draw_power_menu(void) {
    int mw = 196, mh = 3 * 40 + 12;
    int mx = SW - mw - 10, my = PANEL_H + 6;
    shadow(SC, (float)mx, (float)my, (float)mw, (float)mh, 12, 24, rgba(0, 0, 0, 255), 0.55f);
    rrect(SC, (float)mx, (float)my, (float)mw, (float)mh, 12, rgba(36, 36, 40, 252));
    rrect_line(SC, mx + 0.5f, my + 0.5f, (float)mw - 1, (float)mh - 1, 12, 1, rgba(255, 255, 255, 28));
    add_hot(0, 0, SW, SH, A_MENU_BLOCK, 0);
    const char *labels[3] = { "Log out", "Restart", "Power off" };
    int actions[3] = { A_MENU_LOGOUT, A_MENU_REBOOT, A_MENU_POWEROFF };
    for (int i = 0; i < 3; i++) {
        int iy = my + 6 + i * 40;
        int hov = hit(mouse_x, mouse_y, mx + 6, iy, mw - 12, 38);
        if (hov) rrect(SC, (float)mx + 6, (float)iy, (float)mw - 12, 38, 8, rgba(255, 255, 255, 16));
        uint32_t col = hov ? (i == 2 ? C_DANGER : C_TEXT) : C_TEXT;
        if (i == 0) {
            rrect_line(SC, (float)mx + 21, (float)iy + 13, 11, 13, 3, 2.0f, col);
            rrect(SC, (float)mx + 27, (float)iy + 19, 12, 2.4f, 1.2f, col);
            poly(SC, (const float[]){ (float)mx + 34, (float)iy + 15.5f, (float)mx + 40, (float)iy + 20.2f, (float)mx + 34, (float)iy + 24.9f }, 3, col);
        } else if (i == 1) {
            ic_arc(SC, (float)mx + 27, (float)iy + 20, 6.5f, -M_PI * 0.9f, M_PI * 0.7f, 2.0f, col);
            circle(SC, (float)mx + 32.5f, (float)iy + 13.5f, 2.1f, col);
        } else {
            ic_power(SC, (float)mx + 27, (float)iy + 20, 7.0f, col);
        }
        text(SC, F_SANS, 14, mx + 48, iy + 10, col, labels[i]);
        add_hot(mx + 6, iy, mw - 12, 38, actions[i], 0);
    }
}

static void draw_panel(void) {
    /* translucent menu bar */
    rect(SC, 0, 0, SW, PANEL_H, rgba(22, 22, 26, 232));
    rect(SC, 0, PANEL_H - 1, SW, 1, rgba(255, 255, 255, 18));
    /* brand */
    int lx = 14;
    if (logo) {
        int lh = 17, lw = lh * logo->w / logo->h;
        blit(SC, logo, 14, (PANEL_H - lh) / 2, lw, lh, 1.0f);
        lx = 14 + lw + 10;
    }
    const char *appname = (active >= 0 && wins[active].used) ? app_titles[wins[active].app] : "Airlink OS";
    text(SC, F_BOLD, 13, lx, (PANEL_H - 17) / 2, C_TEXT, appname);
    int mx = lx + text_w(F_BOLD, 13, appname) + 22;
    static const char *menus[] = { "File", "Edit", "View", "Window", "Help" };
    for (int i = 0; i < 5; i++) {
        text(SC, F_SANS, 13, mx, (PANEL_H - 17) / 2, rgba(245, 245, 247, 205), menus[i]);
        mx += text_w(F_SANS, 13, menus[i]) + 20;
    }

    /* right side, from the right edge */
    int rx = SW - 8;
    /* control / power button */
    int pbs = 26, pbx = rx - pbs, pby = 2;
    int phov = hit(mouse_x, mouse_y, pbx, pby, pbs, pbs) || menu_open;
    if (phov) rrect(SC, (float)pbx, (float)pby, (float)pbs, (float)pbs, 7, rgba(255, 255, 255, 26));
    ic_power(SC, (float)pbx + 13, (float)pby + 13, 7.0f, phov ? C_TEXT : rgba(245, 245, 247, 220));
    add_hot(pbx, pby, pbs, pbs, A_PANEL_POWER, 0);
    rx = pbx - 8;

    /* clock + date */
    time_t tt = time(NULL);
    struct tm tmv; localtime_r(&tt, &tmv);
    char clk[32], dte[32];
    strftime(clk, sizeof(clk), "%a %d %b  %H:%M", &tmv);
    snprintf(dte, sizeof(dte), "%s", clk);
    int cw = text_w(F_SANS, 13, dte);
    text(SC, F_SANS, 13, rx - cw, (PANEL_H - 17) / 2, C_TEXT, dte);
    rx -= cw + 16;

    /* volume */
    int vol = audio_has_ctl ? audio_volume_get() : -1;
    ic_volume(SC, (float)(rx - 8), (float)(PANEL_H / 2), 7.5f, vol >= 0 && !audio_muted ? C_TEXT : C_DIM, !(vol > 0));
    rx -= 26;

    /* network */
    char nn[32]; int has_ip = 0;
    get_net(nn, sizeof(nn), &has_ip);
    ic_bars(SC, (float)(rx - 8), (float)(PANEL_H / 2 + 1), 7.5f, has_ip ? C_TEXT : C_DIM);
}

static void draw_dock(void) {
    int dx, dy, dw, dh;
    dock_metrics(&dx, &dy, &dw, &dh);
    int hover_app = -1;
    for (int i = 0; i < NAPPS; i++) {
        int bx = dx + 14 + i * 60;
        int by = dy + 10;
        if (hit(mouse_x, mouse_y, bx, by, 48, 48)) hover_app = i;
    }
    shadow(SC, (float)dx, (float)dy + 4, (float)dw, (float)dh, 18, 22, rgba(0, 0, 0, 255), 0.45f);
    rrect(SC, (float)dx, (float)dy, (float)dw, (float)dh, 18, rgba(48, 48, 54, 170));
    rrect_line(SC, dx + 0.5f, dy + 0.5f, (float)dw - 1, (float)dh - 1, 18, 1, rgba(255, 255, 255, 42));
    for (int i = 0; i < NAPPS; i++) {
        int bx = dx + 14 + i * 60;
        int by = dy + 10;
        int wi = win_for_app(i);
        int is_open = wi >= 0;
        int is_hover = hover_app == i;
        int sz = is_hover ? 56 : 48;
        int ox = bx - (sz - 48) / 2, oy = by - (sz - 48) / 2 - (is_hover ? 4 : 0);
        if (is_hover) {
            rrect(SC, (float)(bx - 2), (float)(by - 2), 52, 52, 13, rgba(255, 255, 255, 20));
        }
        if (ICO[app_icos[i]]) blit(SC, ICO[app_icos[i]], ox, oy, sz, sz, 1.0f);
        else {
            rrect(SC, (float)bx, (float)by, 48, 48, 12, C_SURFACE2);
            text_center(SC, F_BOLD, 18, bx + 24, by + 14, C_TEXT, app_titles[i]);
        }
        if (is_open) circle(SC, (float)(bx + 24), (float)(dy + dh - 5), 2.2f, 0xFFE5E5EA);
        add_hot(bx, dy, 48, dh, A_LAUNCH, i);
    }
    if (hover_app >= 0) {
        const char *name = app_titles[hover_app];
        int tw = text_w(F_BOLD, 12, name) + 20;
        int bx = dx + 14 + hover_app * 60 + 24 - tw / 2;
        int ty = dy - 30;
        rrect(SC, (float)bx, (float)ty, (float)tw, 24, 8, rgba(40, 40, 44, 245));
        rrect_line(SC, bx + 0.5f, ty + 0.5f, (float)tw - 1, 23, 8, 1, rgba(255, 255, 255, 30));
        text_center(SC, F_BOLD, 12, bx + tw / 2, ty + 4, C_TEXT, name);
    }
}

static void render(void) {
    if (wall) blit_cover(SC, wall, 1.0f);
    else fill(SC, C_BG);
    nhots = 0;
    add_hot(0, 0, SW, SH, A_DESK, 0);
    draw_desktop_icons();
    for (int i = 0; i < nz; i++) draw_window(zord[i]);
    draw_panel();
    draw_dock();
    if (menu_open) draw_power_menu();
    cursor_draw(SC, mouse_x, mouse_y);
    disp_present(&disp, SC);
    force_redraw = 0;
}

/* ------------------------------------------------------------------ */
/* input handling                                                     */
/* ------------------------------------------------------------------ */
static void do_action(const Hot *h) {
    switch (h->action) {
    case A_LAUNCH:
        open_app(h->arg);
        break;
    case A_PANEL_POWER:
        menu_open = !menu_open;
        break;
    case A_MENU_BLOCK:
        menu_open = 0;
        break;
    case A_MENU_LOGOUT:
        quit_session("logout");
        break;
    case A_MENU_REBOOT:
        quit_session("reboot");
        break;
    case A_MENU_POWEROFF:
        quit_session("poweroff");
        break;
    case A_CLOSE:
        close_win(h->arg);
        break;
    case A_MIN:
        focus_win(h->arg);
        minimize_win(h->arg);
        break;
    case A_MAX:
        toggle_max(h->arg);
        break;
    case A_TITLE: {
        int wi = h->arg;
        focus_win(wi);
        if (!wins[wi].maxed) {
            drag_win = wi;
            drag_dx = mouse_x - wins[wi].x;
            drag_dy = mouse_y - wins[wi].y;
        }
        menu_open = 0;
        break;
    }
    case A_APP: {
        int wi = h->arg;
        focus_win(wi);
        menu_open = 0;
        app_defs[wins[wi].app]->click(wins[wi].st, mouse_x, mouse_y);
        break;
    }
    case A_DESK:
        active = -1;
        menu_open = 0;
        break;
    default: break;
    }
}

static void handle_click(void) {
    /* dock always takes priority (it is drawn on top of windows) */
    for (int i = nhots - 1; i >= 0; i--) {
        if (hots[i].action != A_LAUNCH) continue;
        if (hit(mouse_x, mouse_y, hots[i].x, hots[i].y, hots[i].w, hots[i].h)) {
            Hot h = hots[i];
            do_action(&h);
            return;
        }
    }
    int dx, dy, dw, dh; dock_metrics(&dx, &dy, &dw, &dh);
    if (hit(mouse_x, mouse_y, dx, dy, dw, dh)) return;
    for (int i = nhots - 1; i >= 0; i--) {
        if (hots[i].action == A_LAUNCH) continue;
        if (hit(mouse_x, mouse_y, hots[i].x, hots[i].y, hots[i].w, hots[i].h)) {
            Hot h = hots[i];
            do_action(&h);
            return;
        }
    }
}

static void reload_layout(void) {
    /* framebuffer changed (resolution or driver): rebuild canvas and clamp windows */
    cv_free(SC);
    SC = (Cv *)calloc(1, sizeof(Cv));
    cv_init(SC, disp.w, disp.h);
    SW = disp.w; SH = disp.h;
    input_set_screen(SW, SH);
    for (int i = 0; i < nz; i++) {
        Win *wn = &wins[zord[i]];
        if (wn->maxed) continue;
        if (wn->x + wn->w > SW) wn->x = SW - wn->w - 10;
        if (wn->y + wn->h > SH) wn->y = SH - wn->h - 10;
        if (wn->x < 0) wn->x = 0;
        if (wn->y < PANEL_H) wn->y = PANEL_H;
        if (wn->w > SW - 20) wn->w = SW - 20;
        if (wn->h > SH - PANEL_H - 80) wn->h = SH - PANEL_H - 80;
    }
    force_redraw = 1;
}

void session_run(const char *user, int uid, int gid, const char *home) {
    kset_user(user, uid, gid, home);
    nz = 0; active = -1; drag_win = -1; menu_open = 0; force_redraw = 1;
    for (int i = 0; i < MAXWIN; i++) { wins[i].used = 0; wins[i].st = NULL; }
    if (disp_open(&disp) != 0) { klog("airlink-session: no framebuffer\n"); return; }
    gfx_init();
    SC = (Cv *)calloc(1, sizeof(Cv));
    cv_init(SC, disp.w, disp.h);
    SW = disp.w; SH = disp.h;
    wall = img_load(AIRLINK_WALLPAPER);
    logo = img_load(AIRLINK_LOGO);
    static const char *ico_names[ICO_COUNT] = { "terminal.png", "files.png", "settings.png", "network.png", "audio.png", "display.png", "gpu.png", "logo-small.png", "textedit.png", "calc.png", "browser.png" };
    for (int i = 0; i < ICO_COUNT; i++) {
        char p[256]; snprintf(p, sizeof(p), "%s/%s", AIRLINK_ICONS, ico_names[i]);
        ICO[i] = img_load(p);
    }
    input_init();
    input_set_screen(SW, SH);
    mouse_x = SW / 2; mouse_y = SH / 2;

    int last_mx = -1, last_my = -1, last_down = -1;
    long long last_sec = -1, last_power_check = 0;
    KeyEv e;
    while (input_key(&e)) {}
    for (;;) {
        int ev = input_poll(30);
        long long now = now_ms();
        net_poll();
        if (now - last_power_check > 300) {
            last_power_check = now;
            if (power_pending()) break;
            if (disp_check(&disp)) reload_layout();
        }
        int wheel = mouse_wheel;
        if (mouse_pressed == 2) { menu_open = 0; }
        if (mouse_pressed == 1) { handle_click(); }
        while (input_key(&e)) {
            if (e.key == ALK_ESCAPE) menu_open = 0;
            if (e.key == ALK_F1 + 3 && alt_down) { /* Alt+F4: close focused window */
                if (active >= 0) close_win(active);
                continue;
            }
            if (ctrl_down && alt_down && e.ch) { /* Ctrl+Alt+<key>: open apps */
                int lc = (e.ch >= 'A' && e.ch <= 'Z') ? e.ch + 32 : e.ch;
                int app = -1;
                if (lc == 't') app = APPID_TERM;
                else if (lc == 'f') app = APPID_FILES;
                else if (lc == 'e') app = APPID_EDITOR;
                else if (lc == 'c') app = APPID_CALC;
                else if (lc == 's') app = APPID_SETTINGS;
                else if (lc == 'b') app = APPID_BROWSER;
                if (app >= 0) { open_app(app); continue; }
                if (lc == 'w' && active >= 0) { close_win(active); continue; }
                if (lc == 'm' && active >= 0) { minimize_win(active); continue; }
            }
            if (active >= 0 && wins[active].used) app_defs[wins[active].app]->key(wins[active].st, e, ctrl_down, shift_down);
        }
        if (drag_win >= 0) {
            Win *wn = &wins[drag_win];
            if (mouse_down && wn->used && !wn->minimized) {
                wn->x = mouse_x - drag_dx;
                wn->y = mouse_y - drag_dy;
                if (wn->y < PANEL_H) wn->y = PANEL_H;
                if (wn->y > SH - 40) wn->y = SH - 40;
                if (wn->x > SW - 90) wn->x = SW - 90;
                if (wn->x < 90 - wn->w) wn->x = 90 - wn->w;
            } else drag_win = -1;
        }
        /* continuous drag for app controls (sliders) */
        for (int i = 0; i < nz; i++) {
            Win *wn = &wins[zord[i]];
            if (wn->used && !wn->minimized) app_defs[wn->app]->drag(wn->st, mouse_x, mouse_y, mouse_down);
        }
        if (wheel && active >= 0 && wins[active].used)
            app_defs[wins[active].app]->scroll(wins[active].st, wheel);

        long long sec = now / 1000;
        int moved = mouse_x != last_mx || mouse_y != last_my || mouse_down != last_down;
        int needs = ev || moved || wheel || sec != last_sec || force_redraw || menu_open || drag_win >= 0;
        if (needs) {
            render();
            last_sec = sec;
        }
        last_mx = mouse_x; last_my = mouse_y; last_down = mouse_down;
    }
    /* clean up user windows before returning to the display manager */
    while (nz > 0) close_win(zord[nz - 1]);
    cv_free(SC);
    free(SC);
    SC = NULL;
    for (int i = 0; i < ICO_COUNT; i++) { if (ICO[i]) { img_free(ICO[i]); ICO[i] = NULL; } }
    if (wall) { img_free(wall); wall = NULL; }
    if (logo) { img_free(logo); logo = NULL; }
}
