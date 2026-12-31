/* Airlink OS - airlink-dm: boot splash + graphical login manager.
 * Verifies the password against /etc/airlink/users (salted SHA-256), then starts the session as the user.
 */
#include "gfx.h"
#include "input.h"
#include "util.h"
#include "widgets.h"
#include "airlink.h"
#include "airlink_posix.h"
#include "apps/airlink_apps.h"
#include "kernel.h"

static Disp disp;
static Cv cv;
static Img *wall = NULL, *logo = NULL;
static User users[MAX_USERS];
static int nusers = 0, sel = 0;
static char pass[80];
static int passlen = 0;
static char errmsg[96] = "";
static long long err_at = 0, shake_start = 0, shake_until = 0;
static int menu_open = 0; /* power menu */
static int busy = 0;

static void finish_session(void) {
    char pw[32];
    if (power_take_request(pw, sizeof(pw))) {
        if (!strcmp(pw, "reboot")) { sync_all(); cpu_reboot(); }
        if (!strcmp(pw, "poweroff")) { sync_all(); cpu_poweroff(); }
        /* "logout": return to the login screen */
    }
    pass[0] = 0; passlen = 0; errmsg[0] = 0; menu_open = 0; busy = 0;
}

static void launch_session(User *u) {
    busy = 1;
    /* small fade to black */
    long long t0 = now_ms();
    while (now_ms() - t0 < 180) {
        float k = (now_ms() - t0) / 180.0f;
        rect(&cv, 0, 0, cv.w, cv.h, rgba(0, 0, 0, (uint8_t)(k * 255)));
        disp_present(&disp, &cv);
        usleep(15000);
    }
    klog("airlink-dm: starting session for %s (uid %d)\n", u->name, u->uid);
    session_run(u->name, u->uid, u->gid, u->home);
    finish_session();
}

static void do_power(const char *what) {
    sync_all();
    if (!strcmp(what, "reboot")) cpu_reboot();
    else cpu_poweroff();
}

static void submit(void) {
    if (busy) return;
    if (nusers == 0) return;
    if (passlen == 0) {
        snprintf(errmsg, sizeof(errmsg), "Enter your password");
        err_at = now_ms();
        return;
    }
    User u;
    if (auth_check(users[sel].name, pass, &u)) {
        errmsg[0] = 0;
        launch_session(&u);
    } else {
        snprintf(errmsg, sizeof(errmsg), "Incorrect password. Try again.");
        err_at = now_ms();
        shake_start = now_ms(); shake_until = now_ms() + 420;
        pass[0] = 0; passlen = 0;
    }
}

/* ------------------------------------------------------------------ */
static void draw_gradient_bg(Cv *c) {
    fill(c, C_BG);
    if (wall) blit_cover(c, wall, 0.42f);
    /* soft vignette top and bottom */
    grad_rect(c, 0, 0, c->w, c->h / 3, rgba(5, 5, 10, 120), rgba(5, 5, 10, 0));
    grad_rect(c, 0, c->h * 2 / 3, c->w, c->h - c->h * 2 / 3, rgba(5, 5, 10, 0), rgba(5, 5, 10, 130));
}

static void draw_splash(int w, int h) {
    fill(&cv, C_BG);
    if (wall) blit_cover(&cv, wall, 0.30f);
    int lw = w < 900 ? 200 : 300;
    int lh = logo ? lw * logo->h / logo->w : 0;
    if (logo) blit(&cv, logo, (w - lw) / 2, h / 2 - lh - 10, lw, lh, 1.0f);
    text_center(&cv, F_BOLD, w < 900 ? 20 : 26, w / 2, h / 2 + 14, C_TEXT, "AIRLINK OS");
    text_center(&cv, F_SANS, 13, w / 2, h / 2 + 50, C_MUTED, "Starting up");
    /* spinner */
    long long t = now_ms();
    float base = (float)((t % 1100) / 1100.0) * 2 * (float)M_PI;
    for (int i = 0; i < 10; i++) {
        float a = base + i * 0.28f;
        uint8_t al = (uint8_t)(40 + i * 20);
        circle(&cv, w / 2 + cosf(a) * 10, h / 2 + 88 + sinf(a) * 10, 2.2f, with_alpha(C_ACCENT_HI, al));
    }
    disp_present(&disp, &cv);
}

static void draw_power_menu(Cv *c, int w, int h) {
    int mw = 176, mh = 84;
    int mx = w - mw - 18, my = h - 60 - mh;
    shadow(c, mx, my, mw, mh, 12, 22, rgba(0, 0, 0, 255), 0.55f);
    rrect(c, mx, my, mw, mh, 12, rgba(28, 28, 37, 250));
    rrect_line(c, mx + 0.5f, my + 0.5f, mw - 1, mh - 1, 12, 1, rgba(255, 255, 255, 22));
    int hov1 = hit(mouse_x, mouse_y, mx + 6, my + 6, mw - 12, 34);
    int hov2 = hit(mouse_x, mouse_y, mx + 6, my + 44, mw - 12, 34);
    if (hov1) rrect(c, mx + 6, my + 6, mw - 12, 34, 8, rgba(255, 255, 255, 14));
    if (hov2) rrect(c, mx + 6, my + 44, mw - 12, 34, 8, rgba(255, 255, 255, 14));
    ic_power(c, mx + 28, my + 23, 7, hov1 ? C_DANGER : C_TEXT);
    text(c, F_SANS, 14, mx + 46, my + 14, hov1 ? C_DANGER : C_TEXT, "Power off");
    /* restart icon: circular arrow */
    ic_arc(c, mx + 28, my + 61, 6.5f, -M_PI * 0.9f, M_PI * 0.7f, 2.0f, C_TEXT);
    circle(c, mx + 33.5f, my + 54.5f, 2.2f, C_TEXT);
    text(c, F_SANS, 14, mx + 46, my + 52, C_TEXT, "Restart");
}

static void kbd_badge_text(char *buf, int n) {
    snprintf(buf, n, "Keyboard: %s", input_layout_name(input_layout_id()));
}
static void cycle_keyboard_layout(void) {
    int cnt = input_layout_count();
    if (cnt > 0) input_set_layout((input_layout_id() + 1) % cnt);
}
static void draw_login(int w, int h, long long now) {
    draw_gradient_bg(&cv);
    int cw = w < 520 ? w - 24 : 440;
    int ch = 472;
    int cx = (w - cw) / 2;
    int cy = (h - ch) / 2 - 12;
    /* shake animation on wrong password */
    if (now < shake_until) {
        float t = 1.0f - (float)(now - shake_start) / (float)(shake_until - shake_start);
        cx += (int)(sinf((float)(now - shake_start) * 0.055f) * 10.0f * t);
    }
    int y = cy;

    shadow(&cv, (float)cx, (float)cy, (float)cw, (float)ch, 24, 46, rgba(0, 0, 0, 255), 0.62f);
    rrect(&cv, (float)cx, (float)cy, (float)cw, (float)ch, 24, rgba(19, 19, 26, 242));
    rrect_line(&cv, cx + 0.5f, cy + 0.5f, cw - 1, ch - 1, 24, 1, rgba(255, 255, 255, 26));

    /* accent glow line at the top of the card */
    rrect(&cv, cx + cw / 2 - 40, cy, 80, 3, 1.5f, C_ACCENT);

    /* logo */
    if (logo) {
        int lw = 128, lh = lw * logo->h / logo->w;
        blit(&cv, logo, cx + (cw - lw) / 2, y + 30, lw, lh, 1.0f);
    }
    text_center(&cv, F_SANS, 13, cx + cw / 2, y + 122, C_MUTED, "Sign in to continue");

    /* user chips */
    int n = nusers > 0 ? nusers : 1;
    if (n > 3) n = 3;
    int gap = 10, pad = 24;
    int chipw = (cw - 2 * pad - gap * (n - 1)) / n, chiph = 46;
    for (int i = 0; i < n; i++) {
        int x = cx + pad + i * (chipw + gap), yy = y + 152;
        int selected = i == sel;
        int hov = hit(mouse_x, mouse_y, x, yy, chipw, chiph) || selected;
        rrect(&cv, (float)x, (float)yy, (float)chipw, (float)chiph, 12, selected ? rgba(10, 132, 255, 40) : (hov ? C_SURFACE3 : C_SURFACE2));
        if (selected) rrect_line(&cv, x + 0.5f, yy + 0.5f, chipw - 1, chiph - 1, 12, 1.5f, C_ACCENT);
        float avx = (float)x + 25, avy = (float)yy + 23;
        circle(&cv, avx, avy, 14, selected ? C_ACCENT : C_SURFACE3);
        char init[2] = { nusers ? (char)(users[i].name[0] >= 'a' && users[i].name[0] <= 'z' ? users[i].name[0] - 32 : users[i].name[0]) : '?', 0 };
        int tw = text_w(F_BOLD, 14, init);
        text(&cv, F_BOLD, 14, (int)avx - tw / 2, (int)avy - 9, C_TEXT, init);
        text_ell(&cv, F_SANS, 14, x + 46, yy + 14, selected ? C_TEXT : C_MUTED, nusers ? users[i].name : "user", chipw - 52);
    }

    /* password field */
    int fx = cx + pad, fy = y + 216, fw = cw - 2 * pad, fh = 50;
    rrect(&cv, (float)fx, (float)fy, (float)fw, (float)fh, 12, rgba(10, 10, 15, 230));
    rrect_line(&cv, fx + 0.5f, fy + 0.5f, fw - 1, fh - 1, 12, 1.5f, errmsg[0] ? C_DANGER : C_ACCENT);
    int ty = fy + (fh - 19) / 2;
    if (passlen == 0) {
        text(&cv, F_SANS, 15, fx + 16, ty, C_DIM, "Password");
    } else {
        /* draw dots */
        int dots_w = passlen * 11;
        for (int i = 0; i < passlen; i++) circle(&cv, (float)(fx + 20 + i * 11), (float)(fy + fh / 2), 4.0f, C_TEXT);
        if (now % 1000 < 550) rect(&cv, fx + 20 + dots_w, fy + 13, 2, fh - 26, C_ACCENT_HI);
    }
    if (errmsg[0]) {
        /* key icon (lock) at the right of the field */
        circle_line(&cv, (float)(fx + fw - 24), (float)(fy + 21), 5.0f, 2.0f, C_DANGER);
        text_right(&cv, F_SANS, 12, fx + fw - 38, fy + fh + 36, C_DANGER, errmsg);
    } else {
        text_right(&cv, F_SANS, 12, fx + fw, fy + fh + 8, C_DIM, "");
    }

    /* sign in button */
    int bx = cx + pad, by = y + 286, bw = fw, bh = 46;
    int hov = hit(mouse_x, mouse_y, bx, by, bw, bh);
    rrect(&cv, (float)bx, (float)by, (float)bw, (float)bh, 12, hov ? C_ACCENT_HI : C_ACCENT);
    text_center(&cv, F_BOLD, 15, bx + bw / 2, by + 13, C_WHITE, "Sign in");

    text_center(&cv, F_SANS, 12, cx + cw / 2, y + 356, C_DIM, "Enter  sign in    Tab  user    F2  keyboard layout");

    /* thin divider + hint */
    rect(&cv, cx + pad, y + 392, fw, 1, rgba(255, 255, 255, 14));
    text_center(&cv, F_SANS, 12, cx + cw / 2, y + 410, C_MUTED, "Default password for airlink and root: airlink");
    text_center(&cv, F_SANS, 11, cx + cw / 2, y + 432, C_DIM, "Airlink OS runs entirely from the live image");

    /* keyboard layout badge (click or press F2 to cycle) */
    {
        char kb[80]; kbd_badge_text(kb, sizeof(kb));
        int bw = text_w(F_SANS, 12, kb) + 22;
        int bx = 24, by = h - 64;
        int khov = hit(mouse_x, mouse_y, bx, by, bw, 26);
        rrect(&cv, (float)bx, (float)by, (float)bw, 26, 8, khov ? rgba(255, 255, 255, 28) : rgba(255, 255, 255, 12));
        text(&cv, F_SANS, 12, bx + 11, by + 6, rgba(243, 241, 246, 210), kb);
    }

    /* footer */
    char ver[96];
    snprintf(ver, sizeof(ver), "Airlink OS %s  \"%s\"", AIRLINK_VERSION, AIRLINK_CODENAME);
    text(&cv, F_SANS, 12, 24, h - 30, rgba(243, 241, 246, 170), ver);

    time_t tt = time(NULL);
    struct tm tmv;
    localtime_r(&tt, &tmv);
    char clock[64];
    strftime(clock, sizeof(clock), "%H:%M", &tmv);
    text_right(&cv, F_BOLD, 13, w - 66, h - 31, rgba(243, 241, 246, 200), clock);

    /* power button bottom-right */
    int pxc = w - 36, pyc = h - 30;
    int phov = hit(mouse_x, mouse_y, pxc - 18, pyc - 18, 36, 36) || menu_open;
    circle(&cv, (float)pxc, (float)pyc, 17, phov ? rgba(255, 255, 255, 26) : rgba(255, 255, 255, 12));
    ic_power(&cv, (float)pxc, (float)pyc, 8.5f, phov ? C_TEXT : rgba(243, 241, 246, 200));

    if (menu_open) draw_power_menu(&cv, w, h);
    cursor_draw(&cv, mouse_x, mouse_y);
    disp_present(&disp, &cv);
}

static void handle_login_input(int w, int h) {
    KeyEv e;
    while (input_key(&e)) {
        if (e.ch) {
            if (passlen < (int)sizeof(pass) - 1) { pass[passlen++] = (char)e.ch; pass[passlen] = 0; errmsg[0] = 0; }
        } else if (e.key == ALK_BACKSPACE) {
            if (passlen > 0) pass[--passlen] = 0;
        } else if (e.key == ALK_ENTER) {
            submit();
        } else if (e.key == ALK_TAB) {
            if (nusers > 0) sel = (sel + 1) % nusers;
            pass[0] = 0; passlen = 0; errmsg[0] = 0;
        } else if (e.key == ALK_F1 + 1) {
            cycle_keyboard_layout();
        } else if (e.key == ALK_ESCAPE) {
            pass[0] = 0; passlen = 0; errmsg[0] = 0; menu_open = 0;
        }
    }
    if (mouse_pressed == 2) { /* right click: clear */
        pass[0] = 0; passlen = 0; errmsg[0] = 0;
    }
    if (mouse_pressed == 1) {
        int cw = w < 520 ? w - 24 : 440, ch = 472;
        int cx = (w - cw) / 2, cy = (h - ch) / 2 - 12;
        int n = nusers > 0 ? nusers : 1; if (n > 3) n = 3;
        /* power menu open: handle its items first */
        if (menu_open) {
            int mw = 176, mh = 84, mx = w - mw - 18, my = h - 60 - mh;
            if (hit(mouse_x, mouse_y, mx + 6, my + 6, mw - 12, 34)) { do_power("poweroff"); return; }
            if (hit(mouse_x, mouse_y, mx + 6, my + 44, mw - 12, 34)) { do_power("reboot"); return; }
            if (!hit(mouse_x, mouse_y, mx, my, mw, mh)) menu_open = 0;
        }
        if (hit(mouse_x, mouse_y, w - 54, h - 48, 36, 36)) { menu_open = !menu_open; return; }
        int gap = 10, pad = 24;
        int chipw = (cw - 2 * pad - gap * (n - 1)) / n;
        for (int i = 0; i < n; i++) {
            int x = cx + pad + i * (chipw + gap), yy = cy + 152;
            if (hit(mouse_x, mouse_y, x, yy, chipw, 46)) {
                sel = i; pass[0] = 0; passlen = 0; errmsg[0] = 0; menu_open = 0;
                return;
            }
        }
        if (hit(mouse_x, mouse_y, cx + pad, cy + 286, cw - 2 * pad, 46)) { submit(); }
        char kb[80]; kbd_badge_text(kb, sizeof(kb));
        int bw = text_w(F_SANS, 12, kb) + 22;
        if (hit(mouse_x, mouse_y, 24, h - 64, bw, 26)) { cycle_keyboard_layout(); return; }
    }
}

void desktop_start(void) {
    /* wait for the framebuffer (kernel drivers may still be probing) */
    for (int i = 0; i < 150; i++) {
        if (disp_open(&disp) == 0) break;
        usleep(100 * 1000);
    }
    if (disp.fd < 0) {
        klog("airlink-dm: no framebuffer device /dev/fb0\n");
        return;
    }
    klog("airlink-dm: fb %dx%d bpp=%d name=%s\n", disp.w, disp.h, disp.bpp, disp.name);
    int gi = gfx_init();
    klog("airlink-dm: gfx_init=%d\n", gi);
    cv_init(&cv, disp.w, disp.h);
    wall = img_load(AIRLINK_WALLPAPER);
    logo = img_load(AIRLINK_LOGO);
    klog("airlink-dm: assets wall=%p logo=%p\n", (void *)wall, (void *)logo);
    int ii = input_init();
    klog("airlink-dm: input_init=%d\n", ii);
    input_set_screen(disp.w, disp.h);
    /* center pointer */
    mouse_x = disp.w / 2; mouse_y = disp.h / 2;
    nusers = users_load(users, MAX_USERS);
    for (int i = 0; i < nusers; i++) if (users[i].uid >= 1000) { sel = i; break; }

    /* ---- splash: let GPU/DRM drivers settle ---- */
    long long t0 = now_ms();
    long long spinner_last = 0;
    int settled_at = 0;
    for (;;) {
        long long now = now_ms();
        input_poll(0);
        draw_splash(cv.w, cv.h);
        if (disp_check(&disp)) {
            cv_free(&cv); cv_init(&cv, disp.w, disp.h);
            input_set_screen(disp.w, disp.h);
            mouse_x = disp.w / 2; mouse_y = disp.h / 2;
        }
        long long el = now - t0;
        int is_simple = starts_with(disp.name, "simpledrm") || disp.name[0] == 0;
        if (el >= 1600 && (!is_simple || el >= 4200)) { settled_at = 1; break; }
        if (el > 20000) { settled_at = 1; break; }
        /* wait in small steps so the spinner animates */
        long long next = now + 40;
        while (now_ms() < next) { input_poll(10); }
        spinner_last = now;
        while (input_key(&(KeyEv){0})) {}
    }
    (void)settled_at; (void)spinner_last;

    /* ---- first-boot installer ---- */
    if (!kfs_exists("/.installed")) {
        klog("airlink-dm: no installed OS detected, launching installer\n");
        /* installer state */
        char in_user[64] = "airlink";
        char in_pass[64] = "airlink";
        int in_userlen = 7, in_passlen = 7;
        int field = 0; /* 0 = user, 1 = pass */
        int choice = 0; /* 0 = editing, 1 = install, 2 = skip */
        while (choice == 0) {
            input_poll(25);
            net_poll();
            KeyEv ke;
            while (input_key(&ke)) {
                if (ke.key == ALK_ESCAPE) { choice = 2; break; }
                if (ke.key == ALK_TAB) { field = 1 - field; continue; }
                if (ke.key == ALK_ENTER) { choice = 1; break; }
                if (ke.key == ALK_BACKSPACE) {
                    if (field == 0 && in_userlen > 0) in_user[--in_userlen] = 0;
                    if (field == 1 && in_passlen > 0) in_pass[--in_passlen] = 0;
                    continue;
                }
                if (ke.ch >= 32 && ke.ch < 127) {
                    if (field == 0 && in_userlen < 62) { in_user[in_userlen++] = (char)ke.ch; in_user[in_userlen] = 0; }
                    if (field == 1 && in_passlen < 62) { in_pass[in_passlen++] = (char)ke.ch; in_pass[in_passlen] = 0; }
                }
            }
            if (choice != 0) break;
            /* draw installer screen */
            fill(&cv, rgba(0x1a, 0x14, 0x24, 255));
            /* title bar */
            rrect(&cv, cv.w/2 - 260, cv.h/2 - 180, 520, 360, 12, rgba(0x2a, 0x22, 0x38, 250));
            rrect_line(&cv, cv.w/2 - 260, cv.h/2 - 180, 520, 360, 12, 1, rgba(0xff,0xff,0xff, 30));
            text(&cv, F_SANS, 24, cv.w/2 - 120, cv.h/2 - 150, rgba(0xff,0xff,0xff,255), "Airlink OS Installer");
            text(&cv, F_SANS, 12, cv.w/2 - 240, cv.h/2 - 110, rgba(0xcc,0xcc,0xcc,255), "No installed system detected. Create your account and install.");
            /* username field */
            text(&cv, F_SANS, 13, cv.w/2 - 240, cv.h/2 - 70, rgba(0xcc,0xcc,0xcc,255), "Username:");
            rrect(&cv, cv.w/2 - 240, cv.h/2 - 50, 480, 30, 6, field == 0 ? rgba(0x40,0x30,0x60,255) : rgba(0x30,0x28,0x40,255));
            text(&cv, F_MONO, 14, cv.w/2 - 230, cv.h/2 - 44, rgba(0xff,0xff,0xff,255), in_user);
            /* password field */
            text(&cv, F_SANS, 13, cv.w/2 - 240, cv.h/2 - 10, rgba(0xcc,0xcc,0xcc,255), "Password:");
            rrect(&cv, cv.w/2 - 240, cv.h/2 + 10, 480, 30, 6, field == 1 ? rgba(0x40,0x30,0x60,255) : rgba(0x30,0x28,0x40,255));
            char masked[64]; int mi = 0;
            for (int i = 0; i < in_passlen; i++) masked[mi++] = '*';
            masked[mi] = 0;
            text(&cv, F_MONO, 14, cv.w/2 - 230, cv.h/2 + 16, rgba(0xff,0xff,0xff,255), masked);
            /* disk info */
            if (ata_present_flag()) {
                char buf[128];
                snprintf(buf, sizeof(buf), "Disk: present (%lu sectors, %lu MB)", (unsigned long)ata_sector_count(), (unsigned long)(ata_sector_count() / 2048));
                text(&cv, F_SANS, 12, cv.w/2 - 240, cv.h/2 + 60, rgba(0x88,0x88,0x88,255), buf);
            } else {
                text(&cv, F_SANS, 12, cv.w/2 - 240, cv.h/2 + 60, rgba(0xff,0x44,0x44,255), "No disk detected - cannot install.");
            }
            text(&cv, F_SANS, 11, cv.w/2 - 240, cv.h/2 + 90, rgba(0x88,0x88,0x88,255), "TAB: switch field   ENTER: install   ESC: run live");
            disp_present(&disp, &cv);
        }
        if (choice == 1 && ata_present_flag()) {
            /* format disk */
            text(&cv, F_SANS, 14, cv.w/2 - 220, cv.h/2 + 70, rgba(0xcc,0xcc,0xcc,255), "Formatting disk...");
            disp_present(&disp, &cv);
            /* read default users file from ramfs */
            char ubuf[8192]; int usz = kfs_read("/etc/airlink/users", ubuf, sizeof(ubuf) - 1);
            if (usz < 0) usz = 0; ubuf[usz] = 0;
            diskfs_format();
            diskfs_mount();
            /* recreate directory structure */
            kfs_mkdir("/home");
            char homepath[128]; snprintf(homepath, sizeof(homepath), "/home/%s", in_user);
            kfs_mkdir(homepath);
            kfs_mkdir("/etc"); kfs_mkdir("/etc/airlink");
            /* write installed marker */
            kfs_write("/.installed", AIRLINK_VERSION, sizeof(AIRLINK_VERSION) - 1);
            /* restore users file */
            if (usz > 0) kfs_write("/etc/airlink/users", ubuf, usz);
            text(&cv, F_SANS, 14, cv.w/2 - 220, cv.h/2 + 100, rgba(0x00,0xff,0x00,255), "Install complete. Rebooting...");
            disp_present(&disp, &cv);
            sync_all();
            usleep(2000000);
            cpu_reboot();
        }
        /* skip: fall through to login */
    }

    /* ---- login loop ---- */
    klog("airlink-dm: login screen ready (fb=%s)\n", disp.name);
    long long last_blink = -1, last_sec = -1;
    for (;;) {
        long long now = now_ms();
        int ev = input_poll(25);
        net_poll();
        handle_login_input(cv.w, cv.h);
        int blink = (int)((now % 1000) < 550);
        long long sec = now / 1000;
        int cache = (int)(now / 500);
        (void)last_blink; (void)last_sec;
        if (ev || cache != last_blink || sec != last_sec || now < shake_until) {
            draw_login(cv.w, cv.h, now);
            last_blink = cache; last_sec = sec;
            if (disp_check(&disp)) {
                cv_free(&cv); cv_init(&cv, disp.w, disp.h);
                input_set_screen(disp.w, disp.h);
            }
        }
    }
    for (;;) __asm__ volatile("hlt");
}
