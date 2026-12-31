/* Airlink OS - Settings app: Display, Sound, Network, Graphics, About (data from our own kernel). */
#include "session.h"
#include "util.h"
#include "widgets.h"
#include "kernel.h"

typedef struct {
    int tab;
    int tab_x, tab_y, tab_w, tab_h, tab_n;
    int slider_x, slider_y, slider_w, slider_h;
    int dragging;
    int mute_x, mute_y, mute_w, mute_h;
    int test_x, test_y, test_w, test_h;
    int renew_x, renew_y, renew_w, renew_h;
    int sound_inited;
    /* users tab */
    int focus_field;            /* 0 none, 1 current, 2 new, 3 confirm */
    char f_cur[64], f_new[64], f_cfm[64];
    int flen[3];
    int fld[3][4];
    int btn_pw[4];
    char pw_msg[128];
    long long pw_msg_at;
    int pw_ok;
    /* keyboard tab */
    int kb_test, kb_step, kb_detected;
    int kb_press[8];
    int kb_btn[8][4];
    int kb_auto[4];
} Settings;

#define NTABS 7
static const char *tab_names[NTABS] = { "Display", "Sound", "Network", "Graphics", "Users", "Keyboard", "About" };
static Img *tab_icons[NTABS];

static void *settings_create(void) {
    Settings *s = (Settings *)calloc(1, sizeof(Settings));
    tab_icons[0] = ICO[ICO_DISPLAY]; tab_icons[1] = ICO[ICO_AUDIO]; tab_icons[2] = ICO[ICO_NET];
    tab_icons[3] = ICO[ICO_GPU]; tab_icons[4] = NULL; tab_icons[5] = NULL; tab_icons[6] = NULL;
    s->kb_detected = -1;
    return s;
}
static void settings_destroy(void *st) { free(st); }

static void row(Cv *c, int x, int y, int w, const char *label, const char *value) {
    text(c, F_SANS, 12, x, y, C_DIM, label);
    text_ell(c, F_SANS, 14, x, y + 18, C_TEXT, value, w);
    rect(c, x, y + 46, w, 1, rgba(255, 255, 255, 9));
}

static void draw_display(Cv *c, int x, int y, int w, int h) {
    (void)h;
    text(c, F_BOLD, 20, x, y, C_TEXT, "Display");
    text(c, F_SANS, 13, x, y + 30, C_MUTED, "Video output uses the firmware framebuffer (UEFI GOP / VESA).");
    int yy = y + 66;
    char val[256];
    snprintf(val, sizeof(val), "%u x %u pixels", kfb.w, kfb.h);
    row(c, x, yy, w, "RESOLUTION (set by the boot loader / firmware)", val); yy += 58;
    snprintf(val, sizeof(val), "%u bits per pixel, pitch %u bytes", kfb.bpp, kfb.pitch);
    row(c, x, yy, w, "PIXEL FORMAT", val); yy += 58;
    row(c, x, yy, w, "FRAMEBUFFER DEVICE", kfb.name); yy += 58;
    row(c, x, yy, w, "DRIVER", "Airlink kernel firmware-framebuffer driver (own code)"); yy += 58;
    text(c, F_SANS, 12, x, yy + 4, C_DIM, "The screen mode is chosen once at boot. Video out works on every GPU");
    text(c, F_SANS, 12, x, yy + 22, C_DIM, "(NVIDIA, AMD, Intel) because the firmware sets up the display for us.");
}

static void draw_sound(Cv *c, Settings *s, int x, int y, int w, int h) {
    (void)h;
    text(c, F_BOLD, 20, x, y, C_TEXT, "Sound");
    text(c, F_SANS, 13, x, y + 30, C_MUTED, "Intel HDA driver written for Airlink OS. Volume is the DAC output amplifier.");
    int yy = y + 74;
    if (!audio_has_card) {
        rrect(c, (float)x, (float)yy, (float)w, 74, 12, C_SURFACE2);
        text(c, F_SANS, 14, x + 16, yy + 16, C_TEXT, "No Intel HDA sound controller found");
        text(c, F_SANS, 12, x + 16, yy + 40, C_MUTED, "Supported: Intel HDA (analog output). USB audio is not supported yet.");
        return;
    }
    if (audio_has_ctl) {
        int vol = audio_volume_get(); if (vol < 0) vol = 0;
        text(c, F_SANS, 12, x, yy, C_DIM, "OUTPUT DEVICE");
        text_ell(c, F_SANS, 14, x, yy + 18, C_TEXT, audio_card_name, w);
        yy += 62;
        text(c, F_SANS, 12, x, yy, C_DIM, "MASTER VOLUME");
        char pct[16]; snprintf(pct, sizeof(pct), "%d%%", vol);
        text_right(c, F_BOLD, 16, x + w, yy - 6, C_TEXT, pct);
        yy += 28;
        int sx = x, sw = w, sy = yy + 8, sh = 6;
        s->slider_x = sx; s->slider_y = sy - 12; s->slider_w = sw; s->slider_h = 30;
        rrect(c, (float)sx, (float)sy, (float)sw, (float)sh, 3, C_SURFACE3);
        float frac = audio_muted ? 0 : vol / 100.0f;
        if (frac > 0) rrect(c, (float)sx, (float)sy, sw * frac < 4 ? 4 : sw * frac, (float)sh, 3, C_ACCENT);
        float kx = sx + sw * frac;
        int khov = s->dragging || hit(mouse_x, mouse_y, (int)kx - 12, sy - 12, 24, 30);
        circle(c, kx < sx + 6 ? sx + 6 : (kx > sx + sw - 6 ? sx + sw - 6 : kx), (float)sy + 3, khov ? 11.0f : 9.5f, C_TEXT);
        yy += 50;
        int bw = 104, bh = 36;
        s->mute_x = x; s->mute_y = yy; s->mute_w = bw; s->mute_h = bh;
        int hov = hit(mouse_x, mouse_y, x, yy, bw, bh);
        rrect(c, (float)x, (float)yy, (float)bw, (float)bh, 10, audio_muted ? rgba(240, 102, 107, 60) : (hov ? C_SURFACE3 : C_SURFACE2));
        if (audio_muted) rrect_line(c, x + 0.5f, yy + 0.5f, bw - 1, bh - 1, 10, 1.5f, C_DANGER);
        ic_volume(c, (float)x + 24, (float)yy + 18, 7.5f, audio_muted ? C_DANGER : C_TEXT, audio_muted);
        text(c, F_SANS, 13, x + 42, yy + 10, audio_muted ? C_DANGER : C_TEXT, audio_muted ? "Muted" : "Mute");
        int tx = x + bw + 12;
        s->test_x = tx; s->test_y = yy; s->test_w = 132; s->test_h = bh;
        hov = hit(mouse_x, mouse_y, tx, yy, 132, bh);
        rrect(c, (float)tx, (float)yy, 132, (float)bh, 10, hov ? C_ACCENT_HI : C_ACCENT);
        text_center(c, F_BOLD, 13, tx + 66, yy + 10, C_WHITE, "Play test sound");
        yy += 60;
        char ctl[128];
        snprintf(ctl, sizeof(ctl), "Routing: %s", audio_ctl_name);
        text(c, F_SANS, 12, x, yy, C_DIM, ctl);
    } else {
        text(c, F_SANS, 14, x, yy, C_YELLOW, "HDA controller found, but no codec output path was usable.");
    }
}

static void draw_network(Cv *c, Settings *s, int x, int y, int w, int h) {
    (void)h;
    text(c, F_BOLD, 20, x, y, C_TEXT, "Network");
    text(c, F_SANS, 13, x, y + 30, C_MUTED, "Own Intel e1000 driver + own ARP / IPv4 / ICMP / UDP / DHCP / DNS stack.");
    int yy = y + 70;
    if (!net_present) {
        rrect(c, (float)x, (float)yy, (float)w, 74, 12, C_SURFACE2);
        text(c, F_SANS, 14, x + 16, yy + 16, C_TEXT, "No supported network card found");
        text(c, F_SANS, 12, x + 16, yy + 40, C_MUTED, "Supported: Intel e1000 (82540EM family, PCI). Other NICs are not supported yet.");
        return;
    }
    int cardh = 150;
    rrect(c, (float)x, (float)yy, (float)w, (float)cardh, 12, C_SURFACE2);
    rrect_line(c, x + 0.5f, yy + 0.5f, w - 1, cardh - 1, 12, 1, rgba(255, 255, 255, 14));
    int connected = (net_dhcp_state == 2 && net_ip != 0);
    rrect(c, (float)x + 14, (float)yy + 16, 40, 40, 10, connected ? rgba(10, 132, 255, 60) : C_SURFACE3);
    rrect_line(c, (float)x + 24, (float)yy + 25, 20, 14, 3, 2.0f, connected ? C_TEXT : C_DIM);
    rrect(c, (float)x + 31, (float)yy + 40, 6, 6, 2, connected ? C_TEXT : C_DIM);
    rrect(c, (float)x + 27, (float)yy + 45, 14, 2.5f, 1.2f, connected ? C_TEXT : C_DIM);
    text(c, F_BOLD, 15, x + 68, yy + 12, C_TEXT, net_ifname);
    text(c, F_SANS, 12, x + 68, yy + 36, C_MUTED, net_driver);
    const char *st = connected ? "Connected" : (net_link ? (net_dhcp_state == 1 ? "Requesting address" : "Link up") : "No link");
    uint32_t sc = connected ? C_GREEN : (net_link ? C_YELLOW : C_DIM);
    int sw = text_w(F_SANS, 11, st) + 20;
    rrect(c, (float)(x + w - sw - 14), (float)yy + 12, (float)sw, 22, 11, with_alpha(sc, 34));
    text(c, F_SANS, 11, x + w - sw - 4, yy + 16, sc, st);
    char mac[24], tmp[96];
    net_mac_str(mac);
    snprintf(tmp, sizeof(tmp), "MAC    %s", mac);
    text(c, F_SANS, 12, x + 68, yy + 60, C_DIM, tmp);
    if (connected) {
        char b1[32], b2[32], b3[32], b4[32];
        ip_to_str(net_ip, b1, sizeof(b1)); ip_to_str(net_mask, b2, sizeof(b2));
        ip_to_str(net_gw, b3, sizeof(b3)); ip_to_str(net_dns, b4, sizeof(b4));
        snprintf(tmp, sizeof(tmp), "IPv4    %s / %s", b1, b2);
        text(c, F_SANS, 12, x + 68, yy + 80, C_TEXT, tmp);
        snprintf(tmp, sizeof(tmp), "Gateway %s    DNS %s", b3[0] ? b3 : "-", b4[0] ? b4 : "-");
        text(c, F_SANS, 12, x + 68, yy + 100, C_TEXT, tmp);
    } else {
        text(c, F_SANS, 12, x + 68, yy + 80, C_DIM, "IPv4    not assigned yet");
        text(c, F_SANS, 12, x + 68, yy + 100, C_DIM, net_link ? "DHCP request is running, please wait..." : "Connect a cable to get a DHCP lease");
    }
    yy += cardh + 12;
    int bw = 138, bh = 36;
    s->renew_x = x; s->renew_y = yy; s->renew_w = bw; s->renew_h = bh;
    int hov = hit(mouse_x, mouse_y, x, yy, bw, bh);
    rrect(c, (float)x, (float)yy, (float)bw, (float)bh, 10, hov ? C_ACCENT_HI : C_ACCENT);
    text_center(c, F_BOLD, 13, x + bw / 2, yy + 10, C_WHITE, "Renew DHCP");
    yy += 52;
    text(c, F_SANS, 12, x, yy, C_DIM, "Wi-Fi, IPv6 and other NIC vendors are not supported by this kernel yet.");
    text(c, F_SANS, 12, x, yy + 18, C_DIM, "Test in terminal: ping 10.0.2.2   /   ip");
}

static void draw_graphics(Cv *c, int x, int y, int w, int h) {
    (void)h;
    text(c, F_BOLD, 20, x, y, C_TEXT, "Graphics");
    text(c, F_SANS, 13, x, y + 30, C_MUTED, "Display devices found on the PCI bus. Video out comes from the firmware framebuffer.");
    int yy = y + 70;
    PciDev devs[64];
    int n = kpci_scan(devs, 64);
    int any = 0;
    for (int i = 0; i < n; i++) {
        if (devs[i].class != 0x03) continue;
        if (yy + 84 > y + h - 40) break;
        const char *vendor = devs[i].vendor == 0x10DE ? "NVIDIA" : (devs[i].vendor == 0x1002 || devs[i].vendor == 0x1022) ? "AMD" : devs[i].vendor == 0x8086 ? "Intel" : devs[i].vendor == 0x1234 ? "QEMU/Bochs" : "Other";
        any = 1;
        rrect(c, (float)x, (float)yy, (float)w, 76, 12, C_SURFACE2);
        rrect(c, (float)x + 14, (float)yy + 16, 40, 40, 10, rgba(10, 132, 255, 60));
        if (ICO[ICO_GPU]) blit(c, ICO[ICO_GPU], x + 20, yy + 22, 28, 28, 1.0f);
        char title[96], info[160];
        snprintf(title, sizeof(title), "%s  %04x:%04x  (PCI %02x:%02x.%d)", vendor, devs[i].vendor, devs[i].device, devs[i].bus, devs[i].slot, devs[i].func);
        text_ell(c, F_BOLD, 14, x + 68, yy + 14, C_TEXT, title, w - 84);
        snprintf(info, sizeof(info), "Class 03%02x  -  %s", devs[i].subclass, devs[i].subclass == 2 ? "3D controller" : "display controller");
        text(c, F_SANS, 12, x + 68, yy + 40, C_MUTED, info);
        text(c, F_SANS, 12, x + 68, yy + 58, C_DIM, "No native GPU driver: using firmware framebuffer (video out only)");
        yy += 86;
    }
    if (!any) {
        text(c, F_SANS, 14, x, yy, C_MUTED, "No PCI display device found (maybe a virtual display).");
        yy += 26;
    }
    if (yy + 64 > y + h) return;
    rrect(c, (float)x, (float)yy, (float)w, 58, 12, C_SURFACE2);
    text(c, F_SANS, 12, x + 16, yy + 10, C_DIM, "FRAMEBUFFER IN USE");
    text(c, F_BOLD, 14, x + 16, yy + 28, C_TEXT, kfb.name);
    yy += 68;
    if (yy + 20 < y + h)
        text(c, F_SANS, 12, x, yy, C_MUTED, "Video out works on NVIDIA (incl. RTX 40), AMD and Intel GPUs via UEFI GOP / VESA.");
}

static void draw_users(Cv *c, Settings *s, int x, int y, int w, int h) {
    (void)h;
    text(c, F_BOLD, 20, x, y, C_TEXT, "Users");
    text(c, F_SANS, 13, x, y + 30, C_MUTED, "Your account and password. Passwords are stored as salted SHA-256 hashes.");
    int yy = y + 66;
    rrect(c, (float)x, (float)yy, (float)w, 64, 12, C_SURFACE2);
    rrect(c, (float)x + 14, (float)yy + 12, 40, 40, 20, rgba(10, 132, 255, 70));
    text_center(c, F_BOLD, 17, x + 34, yy + 21, C_TEXT, "A");
    text(c, F_BOLD, 15, x + 68, yy + 12, C_TEXT, kget_user());
    char sub[160];
    snprintf(sub, sizeof(sub), "Home %s    Shell /bin/sh", kget_home());
    text_ell(c, F_SANS, 12, x + 68, yy + 34, C_MUTED, sub, w - 84);
    yy += 86;
    text(c, F_BOLD, 15, x, yy, C_TEXT, "Change Password");
    yy += 28;
    static const char *labels[3] = { "Current password", "New password", "Confirm new password" };
    for (int i = 0; i < 3; i++) {
        text(c, F_SANS, 12, x, yy, C_DIM, labels[i]);
        int bx = x, by = yy + 18, bw = w > 300 ? 280 : w, bh = 32;
        s->fld[i][0] = bx; s->fld[i][1] = by; s->fld[i][2] = bw; s->fld[i][3] = bh;
        int foc = s->focus_field == i + 1;
        rrect(c, (float)bx, (float)by, (float)bw, (float)bh, 8, rgba(0, 0, 0, 80));
        rrect_line(c, bx + 0.5f, by + 0.5f, (float)bw - 1, (float)bh - 1, 8, foc ? 1.5f : 1.0f, foc ? C_ACCENT : rgba(255, 255, 255, 26));
        int l = s->flen[i];
        char shown[70];
        int n = l > 32 ? 32 : l;
        for (int k = 0; k < n; k++) shown[k] = '*';
        shown[n] = 0;
        text(c, F_SANS, 14, bx + 10, by + 8, C_TEXT, shown);
        if (foc && (now_ms() % 1000) < 550) rect(c, bx + 10 + n * 9, by + 7, 2, bh - 14, C_ACCENT_HI);
        yy += 62;
    }
    int bh = 32, bw = 150;
    s->btn_pw[0] = x; s->btn_pw[1] = yy; s->btn_pw[2] = bw; s->btn_pw[3] = bh;
    int hov = hit(mouse_x, mouse_y, x, yy, bw, bh);
    rrect(c, (float)x, (float)yy, (float)bw, (float)bh, 8, hov ? C_ACCENT_HI : C_ACCENT);
    text_center(c, F_BOLD, 13, x + bw / 2, yy + 8, C_WHITE, "Update Password");
    if (s->pw_msg[0] && now_ms() - s->pw_msg_at < 5000) {
        text_ell(c, F_SANS, 12, x + bw + 14, yy + 9, s->pw_ok ? C_GREEN : C_DANGER, s->pw_msg, w - bw - 14);
    }
}

static void settings_change_pw(Settings *s) {
    s->focus_field = 0;
    s->pw_ok = 0;
    s->pw_msg_at = now_ms();
    s->f_cur[s->flen[0]] = 0; s->f_new[s->flen[1]] = 0; s->f_cfm[s->flen[2]] = 0;
    if (s->flen[0] == 0 || s->flen[1] == 0) { snprintf(s->pw_msg, sizeof(s->pw_msg), "Fill in all fields."); return; }
    if (s->flen[1] < 3) { snprintf(s->pw_msg, sizeof(s->pw_msg), "New password must have 3 or more characters."); return; }
    if (strcmp(s->f_new, s->f_cfm) != 0) { snprintf(s->pw_msg, sizeof(s->pw_msg), "New passwords do not match."); return; }
    User u;
    if (!auth_check(kget_user(), s->f_cur, &u)) { snprintf(s->pw_msg, sizeof(s->pw_msg), "Current password is wrong."); return; }
    static char oldf[4096], out[4096];
    int n = read_file("/etc/airlink/users", oldf, sizeof(oldf) - 1);
    if (n <= 0) { snprintf(s->pw_msg, sizeof(s->pw_msg), "Cannot read user database."); return; }
    oldf[n] = 0;
    char salt[24];
    unsigned long long seed = ((unsigned long long)now_ms() * 2654435761ULL) ^ (unsigned long long)ktime_ms();
    snprintf(salt, sizeof(salt), "%016llx", seed);
    char inp[160], hash[65];
    int il = snprintf(inp, sizeof(inp), "%s:%s", salt, s->f_new);
    sha256_hex(inp, (size_t)il, hash);
    const char *me = kget_user();
    int ml = (int)strlen(me);
    int o = 0;
    char *p = oldf;
    while (*p && o < (int)sizeof(out) - 200) {
        char *nl = strchr(p, '\n');
        int ll = nl ? (int)(nl - p) : (int)strlen(p);
        if (ll > 0 && p[0] != '#' && !strncmp(p, me, (size_t)ml) && p[ml] == ':') {
            /* keep the first five fields */
            int colons = 0, cut = ll;
            for (int i = 0; i < ll; i++) {
                if (p[i] == ':') { colons++; if (colons == 5) { cut = i; break; } }
            }
            int cp = cut;
            if (cp > (int)sizeof(out) - o - 100) cp = (int)sizeof(out) - o - 100;
            if (cp < 0) cp = 0;
            memcpy(out + o, p, (size_t)cp);
            o += cp;
            o += snprintf(out + o, sizeof(out) - (size_t)o, ":%s:%s", salt, hash);
        } else {
            memcpy(out + o, p, (size_t)ll); o += ll;
        }
        if (nl) out[o++] = '\n';
        p = nl ? nl + 1 : p + ll;
    }
    out[o] = 0;
    if (write_file("/etc/airlink/users", out) != 0) { snprintf(s->pw_msg, sizeof(s->pw_msg), "Cannot save the new password."); return; }
    s->pw_ok = 1;
    snprintf(s->pw_msg, sizeof(s->pw_msg), "Password updated.");
    s->flen[0] = s->flen[1] = s->flen[2] = 0;
    s->f_cur[0] = s->f_new[0] = s->f_cfm[0] = 0;
}

static void draw_keyboard(Cv *c, Settings *s, int x, int y, int w, int h) {
    (void)h;
    int cur = input_layout_id();
    text(c, F_BOLD, 20, x, y, C_TEXT, "Keyboard");
    text(c, F_SANS, 13, x, y + 30, C_MUTED, "Choose your keyboard layout. The system saves it and uses it at sign-in.");
    char line[128];
    snprintf(line, sizeof(line), "Current layout: %s", input_layout_name(cur));
    text(c, F_SANS, 12, x, y + 52, C_ACCENT_HI, line);
    int yy = y + 80;

    /* auto-detect card */
    int cardh = 148;
    rrect(c, (float)x, (float)yy, (float)w, (float)cardh, 12, C_SURFACE2);
    rrect_line(c, x + 0.5f, yy + 0.5f, (float)w - 1, (float)cardh - 1, 12, 1, rgba(255, 255, 255, 14));
    text(c, F_BOLD, 15, x + 16, yy + 12, C_TEXT, "Auto keyboard setup");
    if (s->kb_test) {
        int n = input_detect_count();
        int cp = input_detect_char(s->kb_step);
        char prompt[128], prog[64];
        if (cp >= 'a' && cp <= 'z') snprintf(prompt, sizeof(prompt), "Press the key with the letter %c", cp - 32);
        else if (cp == ';') snprintf(prompt, sizeof(prompt), "Press the key with the ; symbol (semicolon)");
        else if (cp == '~') snprintf(prompt, sizeof(prompt), "Press the key with the ~ symbol (tilde)");
        else snprintf(prompt, sizeof(prompt), "Press the key with the %c symbol", cp);
        text(c, F_BOLD, 16, x + 16, yy + 42, C_TEXT, prompt);
        snprintf(prog, sizeof(prog), "Key %d of %d", s->kb_step + 1, n);
        text(c, F_SANS, 12, x + 16, yy + 72, C_MUTED, prog);
        text(c, F_SANS, 12, x + 16, yy + 96, C_DIM, "Press and release the key. Hold Shift if the symbol needs it.");
        text(c, F_SANS, 12, x + 16, yy + 118, C_DIM, "Backspace  undo     Esc  cancel");
        /* key cap preview */
        int kx = x + w - 78, ky = yy + 44;
        rrect(c, (float)kx, (float)ky, 60, 60, 12, rgba(0, 0, 0, 80));
        rrect_line(c, kx + 0.5f, ky + 0.5f, 59, 59, 12, 1.5f, C_ACCENT);
        char cap[8];
        if (cp >= 'a' && cp <= 'z') { cap[0] = (char)(cp - 32); cap[1] = 0; }
        else { cap[0] = (char)cp; cap[1] = 0; }
        int tw = text_w(F_BOLD, 26, cap);
        text(c, F_BOLD, 26, kx + (60 - tw) / 2, ky + 15, C_TEXT, cap);
    } else {
        text(c, F_SANS, 13, x + 16, yy + 40, C_TEXT, "Press 7 keys. The system finds your layout and selects it for you.");
        text(c, F_SANS, 12, x + 16, yy + 60, C_MUTED, "You can also pick a layout from the list below.");
        int bx = x + 16, by = yy + 90, bw = 190, bh = 38;
        s->kb_auto[0] = bx; s->kb_auto[1] = by; s->kb_auto[2] = bw; s->kb_auto[3] = bh;
        int hov = hit(mouse_x, mouse_y, bx, by, bw, bh);
        rrect(c, (float)bx, (float)by, (float)bw, (float)bh, 10, hov ? C_ACCENT_HI : C_ACCENT);
        text_center(c, F_BOLD, 13, bx + bw / 2, by + 10, C_WHITE, "Auto-detect layout");
        if (s->kb_detected >= 0) {
            char det[160];
            snprintf(det, sizeof(det), "Detected: %s", input_layout_name(s->kb_detected));
            text_ell(c, F_BOLD, 13, bx + bw + 14, by + 10, C_GREEN, det, w - bw - 46);
        }
    }
    yy += cardh + 18;

    /* layout list */
    text(c, F_BOLD, 14, x, yy, C_TEXT, "Available layouts  (Up / Down to change)");
    yy += 26;
    int cnt = input_layout_count();
    int colw = (w - 10) / 2;
    if (colw > 240) colw = 240;
    int btnh = 40;
    for (int i = 0; i < cnt && i < 8; i++) {
        int col = i % 2, rowi = i / 2;
        int bx = x + col * (colw + 10), by = yy + rowi * (btnh + 8);
        s->kb_btn[i][0] = bx; s->kb_btn[i][1] = by; s->kb_btn[i][2] = colw; s->kb_btn[i][3] = btnh;
        int sel = i == cur;
        int hov = hit(mouse_x, mouse_y, bx, by, colw, btnh);
        rrect(c, (float)bx, (float)by, (float)colw, (float)btnh, 10, sel ? rgba(10, 132, 255, 50) : (hov ? C_SURFACE3 : C_SURFACE2));
        if (sel) rrect_line(c, bx + 0.5f, by + 0.5f, (float)colw - 1, (float)btnh - 1, 10, 1.5f, C_ACCENT);
        text(c, sel ? F_BOLD : F_SANS, 13, bx + 12, by + 11, sel ? C_TEXT : C_MUTED, input_layout_name(i));
        if (sel) text_right(c, F_SANS, 11, bx + colw - 10, by + 13, C_ACCENT_HI, "In use");
    }
    int rows = (cnt + 1) / 2;
    int ty = yy + rows * (btnh + 8) + 12;
    if (ty + 20 < y + 520)
        text(c, F_SANS, 12, x, ty, C_DIM, "Tip: at the sign-in screen, press F2 or click the keyboard badge to change layout.");
}

static void draw_about(Cv *c, int x, int y, int w, int h) {
    (void)h;
    static Img *about_logo = NULL;
    static int tried = 0;
    if (!tried) { tried = 1; about_logo = img_load(AIRLINK_LOGO); }
    if (about_logo) {
        int lw = 110, lh = lw * about_logo->h / about_logo->w;
        blit(c, about_logo, x, y, lw, lh, 1.0f);
    }
    text(c, F_BOLD, 20, x + 128, y + 2, C_TEXT, "Airlink OS");
    char ver[96];
    snprintf(ver, sizeof(ver), "Version %s  \"%s\"  -  x86_64", AIRLINK_VERSION, AIRLINK_CODENAME);
    text(c, F_SANS, 13, x + 128, y + 32, C_MUTED, ver);
    text(c, F_SANS, 12, x + 128, y + 54, C_DIM, "A kernel and desktop written from scratch");
    int yy = y + 100;
    struct utsname u; uname(&u);
    char up[64]; fmt_uptime(up, sizeof(up), (long)(ktime_ms() / 1000));
    char val[256];
    row(c, x, yy, w, "KERNEL", "airlink-kernel 1.0 (own boot code, own drivers)"); yy += 58;
    snprintf(val, sizeof(val), "%s  (%s)", u.sysname, u.machine);
    row(c, x, yy, w, "PLATFORM", val); yy += 58;
    snprintf(val, sizeof(val), "%s, memory used %lu MB of %lu MB", up, (unsigned long)(pmm_used_bytes() >> 20), (unsigned long)(pmm_total_bytes() >> 20));
    row(c, x, yy, w, "UPTIME AND MEMORY", val); yy += 58;
    row(c, x, yy, w, "INPUT", "PS/2 keyboard + mouse driver (own code)"); yy += 58;
    row(c, x, yy, w, "AUDIO", audio_has_card ? "Intel HDA driver (own code)" : "no HDA device"); yy += 58;
    row(c, x, yy, w, "NETWORK", net_present ? "e1000 driver + own TCP/IP stack (ARP/IPv4/TCP/ICMP/UDP/DHCP/DNS)" : "no supported NIC"); yy += 58;
    snprintf(val, sizeof(val), "%s  (%s)", kget_user(), kget_home());
    row(c, x, yy, w, "USER", val); yy += 58;
    text(c, F_SANS, 12, x, yy, C_DIM, "Login manager, desktop, shell, file manager and settings are built into");
    text(c, F_SANS, 12, x, yy + 18, C_DIM, "the kernel image. External libraries: only DejaVu fonts for text glyphs.");
    (void)w;
}

static void settings_draw(void *st, Cv *c, int x, int y, int w, int h, int focused) {
    Settings *s = (Settings *)st;
    (void)focused;
    rect(c, x, y, w, h, C_SURFACE);
    int sw = 172;
    rect(c, x, y, sw, h, rgba(255, 255, 255, 4));
    rect(c, x + sw - 1, y, 1, h, rgba(255, 255, 255, 12));
    s->tab_x = x + 10; s->tab_y = y + 14; s->tab_w = sw - 20; s->tab_h = 38;
    for (int i = 0; i < NTABS; i++) {
        int ty = y + 14 + i * 46;
        int hover = hit(mouse_x, mouse_y, s->tab_x, ty, s->tab_w, s->tab_h);
        int act = i == s->tab;
        if (act) rrect(c, (float)s->tab_x, (float)ty, (float)s->tab_w, (float)s->tab_h, 10, rgba(10, 132, 255, 50));
        else if (hover) rrect(c, (float)s->tab_x, (float)ty, (float)s->tab_w, (float)s->tab_h, 10, rgba(255, 255, 255, 10));
        if (tab_icons[i]) blit(c, tab_icons[i], s->tab_x + 10, ty + 8, 22, 22, act ? 1.0f : 0.8f);
        else {
            uint32_t ic = act ? C_TEXT : C_MUTED;
            circle_line(c, (float)s->tab_x + 21, (float)ty + 19, 9.5f, 2.0f, ic);
            if (i == 4) {
                circle(c, (float)s->tab_x + 21, (float)ty + 15, 3.2f, ic);
                ic_arc(c, (float)s->tab_x + 21, (float)ty + 27, 6.5f, -M_PI, 0.0f, 2.0f, ic);
            } else {
                circle(c, (float)s->tab_x + 21, (float)ty + 12, 1.6f, ic);
                rrect(c, (float)s->tab_x + 20, (float)ty + 16, 2.2f, 8.0f, 1.1f, ic);
            }
        }
        text(c, act ? F_BOLD : F_SANS, 14, s->tab_x + 42, ty + 10, act ? C_TEXT : C_MUTED, tab_names[i]);
    }
    int cx = x + sw + 24, cy = y + 20, cw = w - sw - 48, ch = h - 30;
    switch (s->tab) {
    case 0: draw_display(c, cx, cy, cw, ch); break;
    case 1: draw_sound(c, s, cx, cy, cw, ch); break;
    case 2: draw_network(c, s, cx, cy, cw, ch); break;
    case 3: draw_graphics(c, cx, cy, cw, ch); break;
    case 4: draw_users(c, s, cx, cy, cw, ch); break;
    case 5: draw_keyboard(c, s, cx, cy, cw, ch); break;
    case 6: draw_about(c, cx, cy, cw, ch); break;
    }
}

static void settings_click(void *st, int mx, int my) {
    Settings *s = (Settings *)st;
    if (mx >= s->tab_x && mx < s->tab_x + s->tab_w && my >= s->tab_y) {
        int i = (my - s->tab_y) / 46;
        if (i >= 0 && i < NTABS && (my - s->tab_y) % 46 <= s->tab_h) {
            if (i != s->tab) { s->tab = i; s->dragging = 0; s->focus_field = 0; }
            return;
        }
    }
    if (s->tab == 5) {
        if (!s->kb_test && hit(mx, my, s->kb_auto[0], s->kb_auto[1], s->kb_auto[2], s->kb_auto[3])) {
            s->kb_test = 1; s->kb_step = 0; s->kb_detected = -1;
            return;
        }
        for (int i = 0; i < input_layout_count() && i < 8; i++) {
            if (hit(mx, my, s->kb_btn[i][0], s->kb_btn[i][1], s->kb_btn[i][2], s->kb_btn[i][3])) {
                input_set_layout(i); s->kb_detected = -1;
                return;
            }
        }
    }
    if (s->tab == 4) {
        for (int i = 0; i < 3; i++) {
            if (hit(mx, my, s->fld[i][0], s->fld[i][1], s->fld[i][2], s->fld[i][3])) { s->focus_field = i + 1; return; }
        }
        if (hit(mx, my, s->btn_pw[0], s->btn_pw[1], s->btn_pw[2], s->btn_pw[3])) { settings_change_pw(s); return; }
        s->focus_field = 0;
    }
    if (s->tab == 1 && audio_has_ctl) {
        if (hit(mx, my, s->mute_x, s->mute_y, s->mute_w, s->mute_h)) { audio_mute_set(!audio_muted); return; }
        if (hit(mx, my, s->test_x, s->test_y, s->test_w, s->test_h)) { audio_play_chime(); return; }
    }
    if (s->tab == 2 && net_present) {
        if (hit(mx, my, s->renew_x, s->renew_y, s->renew_w, s->renew_h)) { net_dhcp_start(); return; }
    }
}

static void settings_drag(void *st, int mx, int my, int down) {
    Settings *s = (Settings *)st;
    if (s->tab != 1 || !audio_has_ctl) { s->dragging = 0; return; }
    if (down) {
        if (!s->dragging && hit(mx, my, s->slider_x - 14, s->slider_y, s->slider_w + 28, s->slider_h)) s->dragging = 1;
        if (s->dragging) {
            int pct = (mx - s->slider_x) * 100 / (s->slider_w > 0 ? s->slider_w : 1);
            if (pct < 0) pct = 0; if (pct > 100) pct = 100;
            audio_volume_set(pct);
        }
    } else s->dragging = 0;
}

static void settings_scroll(void *st, int delta) { (void)st; (void)delta; }
static void settings_key(void *st, KeyEv e, int ctrl, int shift) {
    (void)ctrl; (void)shift;
    Settings *s = (Settings *)st;
    if (s->tab == 4 && s->focus_field >= 1 && s->focus_field <= 3) {
        int fi = s->focus_field - 1;
        char *fl[3] = { s->f_cur, s->f_new, s->f_cfm };
        if (e.ch >= 32 && e.ch < 127) {
            if (s->flen[fi] < 60) { fl[fi][s->flen[fi]++] = (char)e.ch; fl[fi][s->flen[fi]] = 0; }
            return;
        }
        if (e.key == ALK_BACKSPACE) { if (s->flen[fi] > 0) { s->flen[fi]--; fl[fi][s->flen[fi]] = 0; } return; }
        if (e.key == ALK_ENTER) { settings_change_pw(s); return; }
        if (e.key == ALK_TAB) { s->focus_field = (s->focus_field % 3) + 1; return; }
        if (e.key == ALK_ESCAPE) { s->focus_field = 0; return; }
        return;
    }
    if (s->tab == 5) {
        if (s->kb_test) {
            if (e.key == ALK_ESCAPE) { s->kb_test = 0; s->kb_step = 0; return; }
            if (e.key == ALK_BACKSPACE) { if (s->kb_step > 0) s->kb_step--; return; }
            if (e.raw > 0) {
                int n = input_detect_count();
                if (s->kb_step < n && s->kb_step < 8) s->kb_press[s->kb_step] = e.raw;
                s->kb_step++;
                if (s->kb_step >= n) {
                    int id = input_detect_layout(s->kb_press, n);
                    input_set_layout(id);
                    s->kb_detected = id; s->kb_test = 0; s->kb_step = 0;
                }
            }
            return;
        }
        if (e.key == ALK_ENTER) { s->kb_test = 1; s->kb_step = 0; s->kb_detected = -1; return; }
        if (e.key == ALK_UP) {
            int id = input_layout_id() - 1;
            if (id < 0) id = input_layout_count() - 1;
            input_set_layout(id); s->kb_detected = -1; return;
        }
        if (e.key == ALK_DOWN) {
            int id = input_layout_id() + 1;
            if (id >= input_layout_count()) id = 0;
            input_set_layout(id); s->kb_detected = -1; return;
        }
    }
    if (s->tab == 4 && e.key == ALK_TAB) { s->focus_field = 1; return; }
    if (s->tab == 4 && (e.key == ALK_ENTER)) { settings_change_pw(s); return; }
    if (e.key == ALK_LEFT) { if (s->tab > 0) s->tab--; }
    if (e.key == ALK_RIGHT) { if (s->tab < NTABS - 1) s->tab++; }
}
static int settings_wants_exit(void *st) { (void)st; return 0; }

const AppDef app_settings = { settings_create, settings_destroy, settings_draw, settings_key,
                              settings_click, settings_scroll, settings_drag, settings_wants_exit };
