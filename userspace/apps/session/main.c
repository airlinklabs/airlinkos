/* Airlink OS - airlink-session: desktop environment.
 * Window manager, top panel, desktop icons and app launcher. Runs as the logged-in user.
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
enum { APPID_TERM = 0, APPID_FILES = 1, APPID_SETTINGS = 2, NAPPS = 3 };
static const AppDef *app_defs[NAPPS] = { &app_term, &app_files, &app_settings };
static const char *app_titles[NAPPS] = { "Terminal", "Files", "Settings" };
static const int app_icos[NAPPS] = { ICO_TERM, ICO_FILES, ICO_SETTINGS };

#define MAXWIN 12
typedef struct { int used; int app; int x, y, w, h; void *st; } Win;
static Win wins[MAXWIN];
static int zord[MAXWIN], nz = 0;
static int active = -1;
static int drag_win = -1, drag_dx = 0, drag_dy = 0;
static int menu_open = 0;
static int force_redraw = 1;

#define PANEL_H 40
#define TITLE_H 42

/* clickable regions recorded while drawing (absolute screen coordinates) */
enum {
    A_LAUNCH = 1, A_PANEL_POWER, A_MENU_BLOCK, A_MENU_LOGOUT, A_MENU_REBOOT, A_MENU_POWEROFF,
    A_CLOSE, A_TITLE, A_APP, A_DESK, A_PANEL_VOLUME
};
typedef struct { int x, y, w, h, action, arg; } Hot;
static Hot hots[96];
static int nhots = 0;
static inline void add_hot(int x, int y, int w, int h, int action, int arg) {
    if (nhots < 96) { hots[nhots].x = x; hots[nhots].y = y; hots[nhots].w = w; hots[nhots].h = h; hots[nhots].action = action; hots[nhots].arg = arg; nhots++; }
}

/* ------------------------------------------------------------------ */
/* window helpers                                                     */
/* ------------------------------------------------------------------ */
static void focus_win(int wi) {
    int pos = -1;
    for (int i = 0; i < nz; i++) if (zord[i] == wi) pos = i;
    if (pos < 0) return;
    for (int i = pos; i < nz - 1; i++) zord[i] = zord[i + 1];
    zord[nz - 1] = wi;
    active = wi;
}
static int win_for_app(int app) {
    for (int i = 0; i < MAXWIN; i++) if (wins[i].used && wins[i].app == app) return i;
    return -1;
}
static void open_app(int app) {
    int ex = win_for_app(app);
    if (ex >= 0) { focus_win(ex); menu_open = 0; return; }
    int slot = -1;
    for (int i = 0; i < MAXWIN; i++) if (!wins[i].used) { slot = i; break; }
    if (slot < 0) return;
    int w = SW - 120, h = SH - 150;
    if (w > 880) w = 880;
    if (h > 560) h = 560;
    if (app == APPID_TERM) { w = SW - 140; if (w > 820) w = 820; h = SH - 160; if (h > 500) h = 500; }
    if (app == APPID_FILES) { w = 760; h = 500; }
    if (app == APPID_SETTINGS) { w = 820; h = 520; }
    if (w < 320) w = 320;
    if (h < 220) h = 220;
    if (w > SW - 20) w = SW - 20;
    if (h > SH - PANEL_H - 20) h = SH - PANEL_H - 20;
    int off = (nz % 5) * 26;
    Win *wn = &wins[slot];
    memset(wn, 0, sizeof(*wn));
    wn->used = 1; wn->app = app;
    wn->w = w; wn->h = h;
    wn->x = (SW - w) / 2 + off - 52;
    wn->y = PANEL_H + (SH - PANEL_H - h) / 2 + off - 52;
    if (wn->x < 10) wn->x = 10;
    if (wn->y < PANEL_H + 8) wn->y = PANEL_H + 8;
    if (wn->x + wn->w > SW - 10) wn->x = SW - 10 - wn->w;
    if (wn->y + wn->h > SH - 10) wn->y = SH - 10 - wn->h;
    wn->st = app_defs[app]->create();
    zord[nz++] = slot;
    active = slot;
    menu_open = 0;
}
static void close_win(int wi) {
    if (wi < 0 || !wins[wi].used) return;
    app_defs[wins[wi].app]->destroy(wins[wi].st);
    wins[wi].used = 0; wins[wi].st = NULL;
    int pos = -1;
    for (int i = 0; i < nz; i++) { if (zord[i] == wi) { pos = i; break; } }
    if (pos >= 0) { for (int i = pos; i < nz - 1; i++) zord[i] = zord[i + 1]; nz--; }
    if (active == wi) active = nz > 0 ? zord[nz - 1] : -1;
    if (drag_win == wi) drag_win = -1;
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
    for (int i = 0; i < NAPPS; i++) {
        int x = 26, y = PANEL_H + 18 + i * 110;
        int hov = hit(mouse_x, mouse_y, x, y, 76, 96);
        if (hov) rrect(SC, (float)x, (float)y, 76, 96, 16, rgba(255, 255, 255, 16));
        rrect(SC, (float)x + 6, (float)y + 4, 64, 64, 16, rgba(255, 255, 255, 14));
        rrect_line(SC, x + 6.5f, y + 4.5f, 63, 63, 16, 1, rgba(255, 255, 255, 20));
        if (ICO[app_icos[i]]) blit(SC, ICO[app_icos[i]], x + 14, y + 12, 48, 48, 1.0f);
        text_center(SC, F_SANS, 12, x + 38, y + 74, hov ? C_TEXT : rgba(243, 241, 246, 220), app_titles[i]);
        add_hot(x, y, 76, 96, A_LAUNCH, i);
    }
    /* watermark bottom-left */
    text(SC, F_SANS, 11, 26, SH - 26, rgba(243, 241, 246, 90), "Airlink OS " AIRLINK_VERSION "  \"" AIRLINK_CODENAME "\"");
}

static void draw_window(int wi) {
    Win *wn = &wins[wi];
    if (!wn->used) return;
    int x = wn->x, y = wn->y, w = wn->w, h = wn->h;
    int focused = wi == active;
    int r = 14;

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

    shadow(SC, (float)x, (float)y + 6, (float)w, (float)h, (float)r, 34, rgba(0, 0, 0, 255), focused ? 0.55f : 0.38f);
    rrect(SC, (float)x, (float)y, (float)w, (float)h, (float)r, rgba(24, 24, 32, 252));
    rrect_line(SC, x + 0.5f, y + 0.5f, w - 1, h - 1, (float)r, 1, focused ? rgba(123, 108, 255, 150) : rgba(255, 255, 255, 22));

    /* title bar background (square middle part, corners come from the rounded body) */
    rect(SC, x + 1, y + r, w - 2, TITLE_H - r, rgba(24, 24, 32, 252));
    rect(SC, x + 1, y + TITLE_H - 1, w - 2, 1, rgba(255, 255, 255, 14));

    if (ICO[app_icos[wn->app]]) blit(SC, ICO[app_icos[wn->app]], x + 14, y + 10, 22, 22, 1.0f);
    text(SC, F_BOLD, 13, x + 44, y + 12, focused ? C_TEXT : C_MUTED, app_titles[wn->app]);

    /* close button */
    int cr = 11, ccx = x + w - 26, ccy = y + TITLE_H / 2;
    int chov = hit(mouse_x, mouse_y, ccx - 15, ccy - 15, 30, 30) && !menu_open;
    circle(SC, (float)ccx, (float)ccy, (float)cr, chov ? C_DANGER : rgba(255, 255, 255, 18));
    ic_close(SC, (float)ccx, (float)ccy, 7.5f, chov ? C_WHITE : rgba(243, 241, 246, 190));

    /* app content */
    app_defs[wn->app]->draw(wn->st, SC, x + 1, y + TITLE_H, w - 2, h - TITLE_H - 1, focused);

    /* restore rounded bottom corners with soft mask */
    for (int yy = 0; yy < csz; yy++) {
        int py = y + h - csz + yy;
        if (py < 0 || py >= SH) continue;
        for (int xx = 0; xx < csz; xx++) {
            /* bottom-left corner: local (xx, yy) inside square of size csz at (x, y+h-csz) */
            float lx = (float)xx + 0.5f, ly = (float)yy + 0.5f; /* 0..csz */
            float dd = (csz - lx) * (csz - lx) + (csz - ly) * (csz - ly);
            float dist = sqrtf(dd) - (float)r;             /* >0 outside the rounded corner */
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
            lx = (float)(csz - 1 - xx) + 0.5f;
            dd = (csz - lx) * (csz - lx) + (csz - ly) * (csz - ly);
            dist = sqrtf(dd) - (float)r;
            cov = 0.5f - dist; if (cov < 0) cov = 0; if (cov > 1) cov = 1;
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

    /* click regions */
    add_hot(x, y, w - 44, TITLE_H, A_TITLE, wi);
    add_hot(ccx - 15, y, 40, TITLE_H, A_CLOSE, wi);
    add_hot(x + 1, y + TITLE_H, w - 2, h - TITLE_H - 1, A_APP, wi);
}

static void draw_power_menu(void) {
    int mw = 196, mh = 3 * 40 + 12;
    int mx = SW - mw - 10, my = PANEL_H + 6;
    shadow(SC, (float)mx, (float)my, (float)mw, (float)mh, 12, 24, rgba(0, 0, 0, 255), 0.55f);
    rrect(SC, (float)mx, (float)my, (float)mw, (float)mh, 12, rgba(27, 27, 36, 252));
    rrect_line(SC, mx + 0.5f, my + 0.5f, mw - 1, mh - 1, 12, 1, rgba(255, 255, 255, 24));
    add_hot(0, 0, SW, SH, A_MENU_BLOCK, 0);
    const char *labels[3] = { "Log out", "Restart", "Power off" };
    int actions[3] = { A_MENU_LOGOUT, A_MENU_REBOOT, A_MENU_POWEROFF };
    for (int i = 0; i < 3; i++) {
        int iy = my + 6 + i * 40;
        int hov = hit(mouse_x, mouse_y, mx + 6, iy, mw - 12, 38);
        if (hov) rrect(SC, (float)mx + 6, (float)iy, (float)mw - 12, 38, 8, rgba(255, 255, 255, 14));
        uint32_t col = hov ? (i == 2 ? C_DANGER : C_TEXT) : C_TEXT;
        if (i == 0) {
            /* logout icon: arrow leaving a door */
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
    rect(SC, 0, 0, SW, PANEL_H, rgba(13, 13, 18, 236));
    rect(SC, 0, PANEL_H - 1, SW, 1, rgba(255, 255, 255, 14));
    /* brand */
    if (logo) {
        int lh = 20, lw = lh * logo->w / logo->h;
        blit(SC, logo, 14, (PANEL_H - lh) / 2, lw, lh, 1.0f);
    }
    text(SC, F_BOLD, 13, 64, (PANEL_H - 16) / 2, C_TEXT, "Airlink OS");
    /* launcher buttons */
    int lx0 = 176;
    for (int i = 0; i < NAPPS; i++) {
        int bx = lx0 + i * 40, by = 4, bs = 32;
        int hov = hit(mouse_x, mouse_y, bx, by, bs, bs);
        int wi = win_for_app(i);
        int is_open = wi >= 0;
        if (hov || (is_open && wi == active)) rrect(SC, (float)bx, (float)by, (float)bs, (float)bs, 9, rgba(255, 255, 255, hov ? 22 : 12));
        if (ICO[app_icos[i]]) blit(SC, ICO[app_icos[i]], bx + 5, by + 5, 22, 22, 1.0f);
        if (is_open) rrect(SC, (float)(bx + 12), (float)(PANEL_H - 5), 8, 3, 1.5f, wi == active ? C_ACCENT_HI : C_DIM);
        add_hot(bx, by, bs, bs, A_LAUNCH, i);
    }
    /* active window title in the center */
    if (active >= 0 && wins[active].used) {
        char title[96];
        snprintf(title, sizeof(title), "%s", app_titles[wins[active].app]);
        text_center(SC, F_SANS, 12, SW / 2, (PANEL_H - 15) / 2, rgba(243, 241, 246, 170), title);
    }

    /* right side, from the right edge */
    int rx = SW - 8;
    /* power button */
    int pbs = 30, pbx = rx - pbs, pby = 5;
    int phov = hit(mouse_x, mouse_y, pbx, pby, pbs, pbs) || menu_open;
    if (phov) rrect(SC, (float)pbx, (float)pby, (float)pbs, (float)pbs, 8, rgba(255, 255, 255, 22));
    ic_power(SC, (float)pbx + 15, (float)pby + 15, 8.0f, phov ? C_TEXT : rgba(243, 241, 246, 210));
    add_hot(pbx, pby, pbs, pbs, A_PANEL_POWER, 0);
    rx = pbx - 6;

    /* clock + date */
    time_t tt = time(NULL);
    struct tm tmv; localtime_r(&tt, &tmv);
    char clk[16], dte[32];
    strftime(clk, sizeof(clk), "%H:%M", &tmv);
    strftime(dte, sizeof(dte), "%a %d %b", &tmv);
    int cw = text_w(F_BOLD, 14, clk);
    text(SC, F_BOLD, 14, rx - cw, (PANEL_H - 18) / 2, C_TEXT, clk);
    rx -= cw + 12;
    int dw = text_w(F_SANS, 12, dte);
    text(SC, F_SANS, 12, rx - dw, (PANEL_H - 15) / 2, C_MUTED, dte);
    rx -= dw + 18;

    /* volume */
    int vol = audio_has_ctl ? audio_volume_get() : -1;
    char vtxt[16];
    if (vol >= 0) snprintf(vtxt, sizeof(vtxt), "%d%%", vol); else snprintf(vtxt, sizeof(vtxt), "--");
    int vw = text_w(F_SANS, 12, vtxt);
    text(SC, F_SANS, 12, rx - vw, (PANEL_H - 15) / 2, vol >= 0 ? C_TEXT : C_DIM, vtxt);
    rx -= vw + 22;
    ic_volume(SC, (float)(rx + 2), (float)(PANEL_H / 2), 8.0f, vol >= 0 && !audio_muted ? C_TEXT : C_DIM, !(vol > 0));
    rx -= 16;

    /* network */
    char nn[32]; int has_ip = 0;
    get_net(nn, sizeof(nn), &has_ip);
    const char *nt = nn[0] ? (has_ip ? nn : "offline") : "no net";
    int nw = text_w(F_SANS, 12, nt);
    text(SC, F_SANS, 12, rx - nw, (PANEL_H - 15) / 2, has_ip ? C_TEXT : C_DIM, nt);
    rx -= nw + 26;
    ic_bars(SC, (float)(rx + 12), (float)(PANEL_H / 2 + 1), 8.5f, has_ip ? C_GREEN : C_DIM);
}

static void render(void) {
    if (wall) blit_cover(SC, wall, 1.0f);
    else fill(SC, C_BG);
    nhots = 0;
    add_hot(0, 0, SW, SH, A_DESK, 0);
    draw_desktop_icons();
    for (int i = 0; i < nz; i++) draw_window(zord[i]);
    draw_panel();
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
    case A_TITLE: {
        int wi = h->arg;
        focus_win(wi);
        drag_win = wi;
        drag_dx = mouse_x - wins[wi].x;
        drag_dy = mouse_y - wins[wi].y;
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
    for (int i = nhots - 1; i >= 0; i--) {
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
        if (wn->x + wn->w > SW) wn->x = SW - wn->w - 10;
        if (wn->y + wn->h > SH) wn->y = SH - wn->h - 10;
        if (wn->x < 0) wn->x = 0;
        if (wn->y < PANEL_H) wn->y = PANEL_H;
        if (wn->w > SW - 20) wn->w = SW - 20;
        if (wn->h > SH - PANEL_H - 10) wn->h = SH - PANEL_H - 10;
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
    static const char *ico_names[ICO_COUNT] = { "terminal.png", "files.png", "settings.png", "network.png", "audio.png", "display.png", "gpu.png", "logo-small.png" };
    for (int i = 0; i < ICO_COUNT; i++) {
        char p[256]; snprintf(p, sizeof(p), "%s/%s", AIRLINK_ICONS, ico_names[i]);
        ICO[i] = img_load(p);
    }
    input_init();
    input_set_screen(SW, SH);
    mouse_x = SW / 2; mouse_y = SH / 2;
    /* audio_init() already ran in the kernel; just read the state */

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
            if (active >= 0 && wins[active].used) app_defs[wins[active].app]->key(wins[active].st, e, ctrl_down, shift_down);
        }
        if (drag_win >= 0) {
            Win *wn = &wins[drag_win];
            if (mouse_down && wn->used) {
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
            app_defs[wn->app]->drag(wn->st, mouse_x, mouse_y, mouse_down);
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
