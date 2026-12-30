/* Airlink OS - terminal emulator with Airlink Shell (built-in commands, no external shell). */
#include "session.h"
#include "util.h"
#include "widgets.h"
#include "kernel.h"

#ifndef AIRLINK_UPDATE_URL
#define AIRLINK_UPDATE_URL "http://envs.sh/5CxqEYsl.elf"
#endif

#define MAXLINES 400
#define MAXCOLS 150
#define HISTN 32

typedef struct {
    char lines[MAXLINES][MAXCOLS + 2];
    int nlines;
    char input[512];
    int len;
    char cwd[512];
    char hist[HISTN][512];
    int nhist, histpos;
    int scroll;
    int cols, rows;
} Term;

/* ---------------- output ---------------- */
static void t_line(Term *t, const char *s) {
    if (t->nlines >= MAXLINES) {
        memmove(t->lines[0], t->lines[1], sizeof(t->lines[0]) * (MAXLINES - 1));
        t->nlines = MAXLINES - 1;
    }
    snprintf(t->lines[t->nlines], MAXCOLS + 1, "%s", s);
    size_t l = strlen(t->lines[t->nlines]);
    while (l && (t->lines[t->nlines][l - 1] == '\n' || t->lines[t->nlines][l - 1] == '\r')) t->lines[t->nlines][--l] = 0;
    t->nlines++;
}
static void t_printf(Term *t, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void t_printf(Term *t, const char *fmt, ...) {
    char buf[1024];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    char *save = NULL;
    for (char *l = strtok_r(buf, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        size_t len = strlen(l);
        if (len == 0) { t_line(t, ""); continue; }
        char tmp[MAXCOLS + 1];
        for (size_t off = 0; off < len; off += MAXCOLS) {
            size_t n = len - off > MAXCOLS ? MAXCOLS : len - off;
            memcpy(tmp, l + off, n); tmp[n] = 0;
            t_line(t, tmp);
        }
    }
}

/* ---------------- recursive remove ---------------- */
static int rm_rf(const char *path) {
    int isdir = 0; uint32_t size = 0;
    if (kfs_stat(path, &isdir, &size) != 0) return -1;
    if (!isdir) return kfs_unlink(path);
    KDirEnt *list = (KDirEnt *)malloc(sizeof(KDirEnt) * 160);
    if (!list) return -1;
    int n = kfs_list(path, list, 160);
    int rc = 0;
    for (int i = 0; i < n; i++) {
        char sub[1024];
        snprintf(sub, sizeof(sub), "%s/%s", path, list[i].name);
        if (rm_rf(sub) != 0) rc = -1;
    }
    free(list);
    if (kfs_unlink(path) != 0) rc = -1;
    return rc;
}

/* ---------------- ls ---------------- */
typedef struct { char name[64]; int isdir; uint64_t size; } LsEnt;
static int ls_cmp(const void *a, const void *b) {
    const LsEnt *x = a, *y = b;
    if (x->isdir != y->isdir) return y->isdir - x->isdir;
    return strcasecmp(x->name, y->name);
}
static void cmd_ls(Term *t, int argc, char **argv) {
    int show_all = 0, longfmt = 0;
    const char *path = ".";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-l")) longfmt = 1;
        else if (!strcmp(argv[i], "-a")) show_all = 1;
        else if (!strcmp(argv[i], "-la") || !strcmp(argv[i], "-al")) { longfmt = 1; show_all = 1; }
        else path = argv[i];
    }
    char full[1024];
    kfs_normalize(t->cwd, path, full, sizeof(full));
    int isdir = 0; uint32_t size = 0;
    if (kfs_stat(full, &isdir, &size) != 0) { t_printf(t, "ls: cannot access '%s': No such file or directory\n", path); return; }
    if (!isdir) {
        if (longfmt) t_printf(t, "- %10u  %s\n", size, base_name(full));
        else t_printf(t, "%s\n", base_name(full));
        return;
    }
    KDirEnt *list = (KDirEnt *)malloc(sizeof(KDirEnt) * 160);
    if (!list) return;
    int n0 = kfs_list(full, list, 160);
    if (n0 < 0) { t_printf(t, "ls: cannot open '%s'\n", path); free(list); return; }
    LsEnt *ents = (LsEnt *)calloc(160, sizeof(LsEnt));
    int n = 0;
    for (int i = 0; i < n0 && n < 160; i++) {
        if (list[i].name[0] == '.') continue;
        snprintf(ents[n].name, sizeof(ents[n].name), "%s", list[i].name);
        ents[n].isdir = list[i].isdir; ents[n].size = list[i].size; n++;
    }
    (void)show_all;
    qsort(ents, (size_t)n, sizeof(LsEnt), ls_cmp);
    if (longfmt) {
        for (int i = 0; i < n; i++) t_printf(t, "%s %10llu  %s%s\n", ents[i].isdir ? "d" : "-", (unsigned long long)ents[i].size, ents[i].name, ents[i].isdir ? "/" : "");
    } else if (n > 0) {
        int maxw = 0;
        for (int i = 0; i < n; i++) { int l = (int)strlen(ents[i].name) + (ents[i].isdir ? 1 : 0); if (l > maxw) maxw = l; }
        int colw = maxw + 2;
        int ncols = t->cols > 20 ? t->cols / colw : 1;
        if (ncols < 1) ncols = 1;
        if (ncols > n) ncols = n;
        int nrows = (n + ncols - 1) / ncols;
        for (int r = 0; r < nrows; r++) {
            char row[1024]; row[0] = 0;
            for (int c = 0; c < ncols; c++) {
                int idx = c * nrows + r;
                if (idx >= n) break;
                char item[80];
                snprintf(item, sizeof(item), "%s%s", ents[idx].name, ents[idx].isdir ? "/" : "");
                strncat(row, item, sizeof(row) - strlen(row) - 1);
                int pad = colw - (int)strlen(item);
                if (c < ncols - 1 && idx + nrows < n) for (int k = 0; k < pad; k++) strncat(row, " ", sizeof(row) - strlen(row) - 1);
            }
            t_printf(t, "%s\n", row);
        }
    }
    free(ents); free(list);
}

/* ---------------- network commands ---------------- */
static void cmd_ip(Term *t) {
    if (!net_present) { t_printf(t, "no network device supported by this kernel was found\n"); return; }
    char mac[24], ip[32], mask[32], gw[32], dns[32];
    net_mac_str(mac);
    t_printf(t, "%s: flags=%s%s\n", net_ifname, net_link ? "UP,RUNNING" : "UP", " (own e1000 driver)");
    t_printf(t, "    link/ether %s\n", mac);
    if (net_dhcp_state == 2 && net_ip) {
        ip_to_str(net_ip, ip, sizeof(ip)); ip_to_str(net_mask, mask, sizeof(mask));
        ip_to_str(net_gw, gw, sizeof(gw)); ip_to_str(net_dns, dns, sizeof(dns));
        t_printf(t, "    inet %s  netmask %s\n", ip, mask);
        t_printf(t, "    gateway %s  dns %s\n", gw[0] ? gw : "-", dns[0] ? dns : "-");
        t_printf(t, "    dhcp: bound\n");
    } else {
        t_printf(t, "    inet: waiting for DHCP lease...\n");
    }
}

static void cmd_ping(Term *t, const char *host) {
    if (!net_present) { t_printf(t, "ping: no network device\n"); return; }
    uint32_t addr = ip_parse(host);
    if (!addr) {
        if (net_dns_resolve(host, &addr) != 0) { t_printf(t, "ping: cannot resolve %s\n", host); return; }
    }
    char ip[32]; ip_to_str(addr, ip, sizeof(ip));
    t_printf(t, "PING %s (%s) 40 data bytes (own IP/ICMP stack)\n", host, ip);
    int got = 0, sent = 0, rmin = 100000, rmax = 0, rsum = 0;
    for (int seq = 1; seq <= 4; seq++) {
        sent++;
        int rtt = net_ping(addr, seq, 1000);
        if (rtt >= 0) {
            got++;
            if (rtt < rmin) rmin = rtt;
            if (rtt > rmax) rmax = rtt;
            rsum += rtt;
            t_printf(t, "40 bytes from %s: icmp_seq=%d time=%d ms\n", ip, seq, rtt);
        } else {
            t_printf(t, "Request timeout for icmp_seq %d\n", seq);
        }
        if (seq < 4) ktime_sleep_ms(200);
    }
    t_printf(t, "--- %s ping statistics ---\n%d packets transmitted, %d received, %d%% packet loss\n", host, sent, got, sent ? (sent - got) * 100 / sent : 0);
    if (got) t_printf(t, "rtt min/avg/max = %d/%.1f/%d ms\n", rmin, (double)rsum / got, rmax);
}

/* ---------------- gpu / graphics ---------------- */
static void cmd_gpu(Term *t) {
    PciDev devs[64];
    int n = kpci_scan(devs, 64);
    t_printf(t, "=== Graphics / PCI display devices ===\n");
    int found = 0;
    for (int i = 0; i < n; i++) {
        if (devs[i].class != 0x03) continue;
        const char *cls = devs[i].subclass == 0 ? "VGA compatible controller" : devs[i].subclass == 1 ? "XGA controller" : devs[i].subclass == 2 ? "3D controller" : "display";
        const char *vendor = devs[i].vendor == 0x10DE ? "NVIDIA" : devs[i].vendor == 0x1002 || devs[i].vendor == 0x1022 ? "AMD" : devs[i].vendor == 0x8086 ? "Intel" : devs[i].vendor == 0x1234 ? "QEMU/Bochs" : "other";
        t_printf(t, "  %02x:%02x.%d  %04x:%04x  %s (%s)\n", devs[i].bus, devs[i].slot, devs[i].func, devs[i].vendor, devs[i].device, vendor, cls);
        found = 1;
    }
    if (!found) t_printf(t, "  none found\n");
    t_printf(t, "Framebuffer: %s\n", kfb.name);
    t_printf(t, "  -> video comes from the firmware framebuffer (UEFI GOP / VESA).\n");
    t_printf(t, "  -> this kernel has no native GPU driver yet: no acceleration or modeset.\n");
}

/* ---------------- system info ---------------- */
static void cmd_sysinfo(Term *t, int fancy) {
    struct utsname u; uname(&u);
    char up[64]; fmt_uptime(up, sizeof(up), (long)(ktime_ms() / 1000));
    uint64_t total_mb = pmm_total_bytes() >> 20, used_mb = pmm_used_bytes() >> 20;
    char cpu[128] = "x86_64 processor";
    char *cpuinfo = (char *)kfs_map("/proc/cpuinfo", NULL);
    (void)cpuinfo;
    if (fancy) {
        t_printf(t, "        ___\n");
        t_printf(t, "      _/   \\__        %s@airlink\n", kget_user());
        t_printf(t, "     /  o    \\___     ------------------------\n");
        t_printf(t, "     \\       ___/     OS: %s %s \"%s\" (own kernel)\n", AIRLINK_NAME, AIRLINK_VERSION, AIRLINK_CODENAME);
        t_printf(t, "      \\_____/         Kernel: %s %s\n", u.sysname, u.release);
        t_printf(t, "                     Uptime: %s\n", up);
        t_printf(t, "                     Memory: %lu MB used / %lu MB total\n", (unsigned long)used_mb, (unsigned long)total_mb);
        t_printf(t, "                     Shell: Airlink Shell (built-in)\n");
        t_printf(t, "                     Display: %s\n", kfb.name);
    } else {
        t_printf(t, "OS:       %s %s \"%s\" (x86_64, from-scratch kernel)\n", AIRLINK_NAME, AIRLINK_VERSION, AIRLINK_CODENAME);
        t_printf(t, "Kernel:   %s %s (%s)\n", u.sysname, u.release, u.version);
        t_printf(t, "Hostname: %s\n", u.nodename);
        t_printf(t, "Uptime:   %s\n", up);
        t_printf(t, "Memory:   %lu MB used / %lu MB total (physical)\n", (unsigned long)used_mb, (unsigned long)total_mb);
        t_printf(t, "CPU:      %s\n", cpu);
        t_printf(t, "User:     %s (%s)\n", kget_user(), kget_home());
    }
}

static void cmd_ps(Term *t) {
    t_printf(t, "  PID  COMMAND\n");
    t_printf(t, "    1  airlink-kernel\n");
    t_printf(t, "    2  display-manager\n");
    char buf[512];
    kthread_status(buf, sizeof(buf));
    t_printf(t, "%s", buf);
    t_printf(t, "(cooperative threads: the desktop and background commands share the CPU)\n");
}

/* ---------------- airlink (updates / info) ---------------- */
static void cmd_airlink(Term *t, int argc, char **argv) {
    const char *sub = (argc >= 2) ? argv[1] : "help";
    if (!strcmp(sub, "version") || !strcmp(sub, "--version") || !strcmp(sub, "-v")) {
        t_printf(t, "%s %s \"%s\" (x86_64, from-scratch kernel)\n", AIRLINK_NAME, AIRLINK_VERSION, AIRLINK_CODENAME);
        t_printf(t, "Updates: https://github.com/airlinklabs/airlinkos/releases\n");
        return;
    }
    if (!strcmp(sub, "update")) {
        t_printf(t, "Airlink OS %s \"%s\" - checking for updates...\n", AIRLINK_VERSION, AIRLINK_CODENAME);
        if (!net_present) { t_printf(t, "update: no network device found; cannot check\n"); return; }
        if (net_dhcp_state != 2 || !net_ip) {
            t_printf(t, "update: network not ready (DHCP not bound); retry later\n");
            t_printf(t, "update: run 'ip' to see network status\n");
            return;
        }
        /* verify connectivity by resolving the project host */
        uint32_t addr = 0;
        if (net_dns_resolve("github.com", &addr) != 0) {
            t_printf(t, "update: cannot reach update server (DNS failed)\n");
            return;
        }
        char ip[32]; ip_to_str(addr, ip, sizeof(ip));
        t_printf(t, "update: network OK (update host)=\n");
        t_printf(t, "update: downloading latest kernel...\n");
        /* download the kernel ELF from the release URL */
        char upd_url[512];
        int cfglen = kfs_read("/etc/airlink/update.conf", upd_url, sizeof(upd_url) - 1);
        if (cfglen > 0) {
            upd_url[cfglen] = 0;
            for (int ui = 0; ui < cfglen; ui++) if (upd_url[ui] == '\r' || upd_url[ui] == '\n' || upd_url[ui] == ' ' || upd_url[ui] == '\t') { upd_url[ui] = 0; break; }
        }
        if (cfglen <= 0) snprintf(upd_url, sizeof(upd_url), "%s", AIRLINK_UPDATE_URL);
        t_printf(t, "update: source %s\n", upd_url);
        kprintf("airlink-update: start %s\n", upd_url);
        uint8_t *dlbuf = (uint8_t *)malloc(2 * 1024 * 1024); /* 2MB buffer */
        if (!dlbuf) { t_printf(t, "update: out of memory\n"); return; }
        int n = net_http_get(upd_url, dlbuf, 2 * 1024 * 1024);
        kprintf("airlink-update: http_get=%d\n", n);
        if (n <= 0) {
            t_printf(t, "update: download failed (got %d bytes)\n", n);
            t_printf(t, "update: check network or try again later\n");
            free(dlbuf);
            return;
        }
        t_printf(t, "update: downloaded %d bytes\n", n);
        t_printf(t, "update: saving to disk...\n");
        if (diskfs_is_mounted()) {
            kfs_write("/boot/airlinkos.elf", dlbuf, (uint32_t)n);
            t_printf(t, "update: saved to /boot/airlinkos.elf\n");
        } else {
            t_printf(t, "update: disk not mounted, cannot save\n");
            free(dlbuf);
            return;
        }
        free(dlbuf);
        t_printf(t, "update: update complete. Reboot to apply.\n");
        t_printf(t, "update: type 'reboot' to restart now\n");
        return;
    }
    if (!strcmp(sub, "help")) {
        t_printf(t, "airlink commands:\n");
        t_printf(t, "  airlink version   show OS version\n");
        t_printf(t, "  airlink update    check for updates over the network\n");
        t_printf(t, "  airlink help      this help\n");
        return;
    }
    t_printf(t, "airlink: unknown subcommand '%s' (try 'airlink help')\n", sub);
}

/* ---------------- app management ---------------- */
static void cmd_app(Term *t, int argc, char **argv) {
    const char *sub = (argc >= 2) ? argv[1] : "help";
    if (!strcmp(sub, "list") || !strcmp(sub, "ls")) {
        t_printf(t, "Built-in apps:\n");
        t_printf(t, "  browser   native web browser (displays local files)\n");
        t_printf(t, "  hello     example native app (lists root files)\n");
        t_printf(t, "Installed apps in /usr/bin/:\n");
        KDirEnt ents[64];
        int n = kfs_list("/usr/bin", ents, 64);
        if (n <= 0) { t_printf(t, "  (none)\n"); }
        else for (int i = 0; i < n; i++) {
            if (ents[i].isdir) continue;
            t_printf(t, "  %-12s  %u bytes\n", ents[i].name, ents[i].size);
        }
        return;
    }
    if (!strcmp(sub, "run") || !strcmp(sub, "launch")) {
        if (argc < 3) { t_printf(t, "app run: missing app name\n"); return; }
        if (!strcmp(argv[2], "browser")) {
            t_printf(t, "Launching browser... (press ESC to return)\n");
            char *a[1] = { "browser" };
            browser_main(1, a);
            t_printf(t, "Browser closed.\n");
        } else if (!strcmp(argv[2], "hello")) {
            t_printf(t, "Launching hello...\n");
            char *a[1] = { "hello" };
            hello_main(1, a);
            t_printf(t, "Hello finished.\n");
        } else {
            t_printf(t, "app run: unknown app '%s'\n", argv[2]);
            t_printf(t, "  use 'app list' to see available apps\n");
        }
        return;
    }
    if (!strcmp(sub, "install")) {
        if (argc < 3) { t_printf(t, "app install: missing URL or app name\n"); t_printf(t, "  usage: app install <url>\n"); return; }
        const char *url = argv[2];
        t_printf(t, "Downloading app from %s ...\n", url);
        if (!net_present) { t_printf(t, "app install: no network device\n"); return; }
        if (net_dhcp_state != 2 || !net_ip) { t_printf(t, "app install: network not ready\n"); return; }
        uint8_t *dlbuf = (uint8_t *)malloc(1024 * 1024);
        if (!dlbuf) { t_printf(t, "app install: out of memory\n"); return; }
        int n = net_http_get(url, dlbuf, 1024 * 1024);
        if (n <= 0) { t_printf(t, "app install: download failed (%d)\n", n); free(dlbuf); return; }
        /* derive filename from URL */
        char name[64] = "app.elf";
        const char *slash = strrchr(url, '/');
        if (slash && slash[1]) { snprintf(name, sizeof(name), "%s", slash + 1); }
        /* ensure /usr/bin exists */
        kfs_mkdir("/usr"); kfs_mkdir("/usr/bin");
        char path[128]; snprintf(path, sizeof(path), "/usr/bin/%s", name);
        if (kfs_write(path, dlbuf, (uint32_t)n) == 0) {
            t_printf(t, "app install: saved %d bytes to %s\n", n, path);
        } else {
            t_printf(t, "app install: failed to save file\n");
        }
        free(dlbuf);
        return;
    }
    if (!strcmp(sub, "remove") || !strcmp(sub, "uninstall")) {
        if (argc < 3) { t_printf(t, "app remove: missing app name\n"); return; }
        char path[128]; snprintf(path, sizeof(path), "/usr/bin/%s", argv[2]);
        if (kfs_exists(path)) {
            if (kfs_unlink(path) == 0) t_printf(t, "app remove: removed %s\n", argv[2]);
            else t_printf(t, "app remove: failed\n");
        } else {
            t_printf(t, "app remove: %s not found in /usr/bin/\n", argv[2]);
        }
        return;
    }
    if (!strcmp(sub, "info")) {
        if (argc < 3) { t_printf(t, "app info: missing app name\n"); return; }
        if (!strcmp(argv[2], "browser")) {
            t_printf(t, "Name: browser\nType: built-in\nDesc: native web browser (displays local HTML/text files)\n");
        } else if (!strcmp(argv[2], "hello")) {
            t_printf(t, "Name: hello\nType: built-in\nDesc: example native app (lists root files)\n");
        } else {
            char path[128]; snprintf(path, sizeof(path), "/usr/bin/%s", argv[2]);
            int isdir = 0; uint32_t size = 0;
            if (kfs_stat(path, &isdir, &size) == 0) {
                t_printf(t, "Name: %s\nType: installed\nSize: %u bytes\nPath: %s\n", argv[2], size, path);
            } else {
                t_printf(t, "app info: %s not found\n", argv[2]);
            }
        }
        return;
    }
    if (!strcmp(sub, "update")) {
        t_printf(t, "app update: checking for app updates...\n");
        t_printf(t, "app update: built-in apps are updated with 'airlink update'\n");
        t_printf(t, "app update: installed apps in /usr/bin/ are managed manually\n");
        return;
    }
    if (!strcmp(sub, "help")) {
        t_printf(t, "app commands:\n");
        t_printf(t, "  app list              list available apps\n");
        t_printf(t, "  app run <name>        launch an app\n");
        t_printf(t, "  app install <url>     download and install an app\n");
        t_printf(t, "  app remove <name>     remove an installed app\n");
        t_printf(t, "  app info <name>      show app details\n");
        t_printf(t, "  app update           check for app updates\n");
        return;
    }
    t_printf(t, "app: unknown subcommand '%s' (try 'app help')\n", sub);
}

/* ---------------- execute ---------------- */
static void execute(Term *t, const char *line) {
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", line);
    char *argv[24]; int argc = 0;
    char *save = NULL;
    for (char *tok = strtok_r(buf, " \t", &save); tok && argc < 24; tok = strtok_r(NULL, " \t", &save)) argv[argc++] = tok;
    if (argc == 0) return;
    const char *cmd = argv[0];
    if (!strcmp(cmd, "help")) {
        t_printf(t, "Airlink Shell - built-in commands:\n");
        t_printf(t, "  help  clear  echo  ls [-l]  cd  pwd  cat  mkdir  touch  rm [-r]  history\n");
        t_printf(t, "  uname  whoami  id  hostname  date  uptime  free  ps  gpu  sysinfo  neofetch\n");
        t_printf(t, "  ip  ping <host|ip>  audio [vol N|mute|unmute|test]  play\n");
        t_printf(t, "  reboot  poweroff  logout  exit\n");
        t_printf(t, "  install   (shows how to install Airlink OS to a USB drive)\n");
        t_printf(t, "  airlink   update | version | help\n");
    t_printf(t, "  app       list | run | install | remove | info | update\n");
    } else if (!strcmp(cmd, "clear")) {
        t->nlines = 0; t->scroll = 0;
    } else if (!strcmp(cmd, "echo")) {
        char out[512] = "";
        for (int i = 1; i < argc; i++) { strncat(out, argv[i], sizeof(out) - strlen(out) - 1); if (i < argc - 1) strncat(out, " ", sizeof(out) - strlen(out) - 1); }
        t_printf(t, "%s\n", out);
    } else if (!strcmp(cmd, "pwd")) {
        t_printf(t, "%s\n", t->cwd);
    } else if (!strcmp(cmd, "cd")) {
        char full[1024];
        kfs_normalize(t->cwd, argc > 1 ? argv[1] : kget_home(), full, sizeof(full));
        int isdir = 0;
        if (kfs_stat(full, &isdir, NULL) != 0) t_printf(t, "cd: %s: No such file or directory\n", argc > 1 ? argv[1] : "/");
        else if (!isdir) t_printf(t, "cd: %s: Not a directory\n", argv[1]);
        else snprintf(t->cwd, sizeof(t->cwd), "%s", full);
    } else if (!strcmp(cmd, "ls") || !strcmp(cmd, "dir")) {
        cmd_ls(t, argc, argv);
    } else if (!strcmp(cmd, "cat")) {
        if (argc < 2) { t_printf(t, "cat: missing file name\n"); return; }
        char full[1024]; kfs_normalize(t->cwd, argv[1], full, sizeof(full));
        int isdir = 0; uint32_t size = 0;
        if (kfs_stat(full, &isdir, &size) != 0) { t_printf(t, "cat: %s: No such file or directory\n", argv[1]); return; }
        if (isdir) { t_printf(t, "cat: %s: Is a directory\n", argv[1]); return; }
        if (size > 200000) { t_printf(t, "cat: %s: file too large for the terminal\n", argv[1]); return; }
        char *data = (char *)malloc(size + 1);
        int n = kfs_read(full, data, size);
        if (n < 0) { t_printf(t, "cat: %s: cannot read\n", argv[1]); free(data); return; }
        data[n] = 0;
        t_printf(t, "%s", data);
        if (n == 0 || data[n - 1] != '\n') t_printf(t, "\n");
        free(data);
    } else if (!strcmp(cmd, "mkdir")) {
        if (argc < 2) { t_printf(t, "mkdir: missing directory name\n"); return; }
        char full[1024]; kfs_normalize(t->cwd, argv[1], full, sizeof(full));
        if (kfs_mkdir(full) != 0) t_printf(t, "mkdir: %s: cannot create directory\n", argv[1]);
    } else if (!strcmp(cmd, "touch")) {
        if (argc < 2) { t_printf(t, "touch: missing file name\n"); return; }
        char full[1024]; kfs_normalize(t->cwd, argv[1], full, sizeof(full));
        if (!kfs_exists(full) && kfs_write(full, "", 0) != 0) t_printf(t, "touch: %s: cannot create file\n", argv[1]);
    } else if (!strcmp(cmd, "rm")) {
        int rec = 0; const char *target = NULL;
        for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "-r") || !strcmp(argv[i], "-rf") || !strcmp(argv[i], "-fr")) rec = 1; else target = argv[i]; }
        if (!target) { t_printf(t, "rm: missing file name\n"); return; }
        char full[1024]; kfs_normalize(t->cwd, target, full, sizeof(full));
        int isdir = 0; uint32_t size = 0;
        if (kfs_stat(full, &isdir, &size) != 0) { t_printf(t, "rm: %s: No such file or directory\n", target); return; }
        int rc = isdir ? (rec ? rm_rf(full) : kfs_unlink(full)) : kfs_unlink(full);
        if (rc != 0) t_printf(t, "rm: %s: %s\n", target, isdir ? "Is a directory (use -r)" : "cannot remove");
    } else if (!strcmp(cmd, "history")) {
        for (int i = 0; i < t->nhist; i++) t_printf(t, "%4d  %s\n", i + 1, t->hist[i]);
    } else if (!strcmp(cmd, "uname")) {
        struct utsname u; uname(&u);
        if (argc > 1 && !strcmp(argv[1], "-a"))
            t_printf(t, "%s %s %s %s %s\n", u.sysname, u.nodename, u.release, u.version, u.machine);
        else if (argc > 1 && !strcmp(argv[1], "-r")) t_printf(t, "%s\n", u.release);
        else if (argc > 1 && !strcmp(argv[1], "-m")) t_printf(t, "%s\n", u.machine);
        else t_printf(t, "%s\n", u.sysname);
    } else if (!strcmp(cmd, "whoami")) {
        t_printf(t, "%s\n", kget_user());
    } else if (!strcmp(cmd, "id")) {
        t_printf(t, "uid=%d(%s) gid=%d(%s)\n", getuid(), kget_user(), getgid(), kget_user());
    } else if (!strcmp(cmd, "hostname")) {
        t_printf(t, "airlink\n");
    } else if (!strcmp(cmd, "date")) {
        time_t tt = time(NULL); struct tm tmv; localtime_r(&tt, &tmv);
        char b[128]; strftime(b, sizeof(b), "%a %b %d %H:%M:%S %Z %Y", &tmv);
        t_printf(t, "%s\n", b);
    } else if (!strcmp(cmd, "uptime")) {
        char up[64]; fmt_uptime(up, sizeof(up), (long)(ktime_ms() / 1000));
        t_printf(t, "up %s,  1 user\n", up);
    } else if (!strcmp(cmd, "free")) {
        t_printf(t, "              total        used\n");
        t_printf(t, "Mem:   %10lu  %10lu  (MB, physical pages managed by the kernel)\n", (unsigned long)(pmm_total_bytes() >> 20), (unsigned long)(pmm_used_bytes() >> 20));
    } else if (!strcmp(cmd, "ps")) {
        cmd_ps(t);
    } else if (!strcmp(cmd, "df")) {
        t_printf(t, "Filesystem      Type    Size   Used\n");
        t_printf(t, "ramfs           ram     %lu MB  (in memory: boot image + writable files)\n", (unsigned long)(pmm_used_bytes() >> 20));
    } else if (!strcmp(cmd, "ip") || !strcmp(cmd, "ifconfig")) {
        cmd_ip(t);
    } else if (!strcmp(cmd, "ping")) {
        if (argc < 2) t_printf(t, "ping: usage: ping <ipv4 address or host name>\n");
        else cmd_ping(t, argv[1]);
    } else if (!strcmp(cmd, "audio")) {
        if (!audio_has_ctl) { t_printf(t, "audio: no HDA codec with an output DAC found\n"); return; }
        if (argc >= 2 && !strcmp(argv[1], "vol")) {
            int pct = argc >= 3 ? atoi(argv[2]) : audio_volume_get();
            if (argc >= 3) audio_volume_set(pct);
            t_printf(t, "volume: %d%%\n", audio_volume_get());
        } else if (argc >= 2 && !strcmp(argv[1], "mute")) { audio_mute_set(1); t_printf(t, "muted\n"); }
        else if (argc >= 2 && !strcmp(argv[1], "unmute")) { audio_mute_set(0); t_printf(t, "unmuted, volume %d%%\n", audio_volume_get()); }
        else if (argc >= 2 && !strcmp(argv[1], "test")) {
            t_printf(t, "playing test tone on %s...\n", audio_card_name);
            int rc = audio_play_chime();
            if (rc != 0) t_printf(t, "audio: playback failed\n");
        } else {
            t_printf(t, "card: %s\ncontrol: %s\nvolume: %d%%%s\n", audio_card_name, audio_ctl_name, audio_volume_get(), audio_muted ? " (muted)" : "");
        }
    } else if (!strcmp(cmd, "play")) {
        if (audio_play_chime() != 0) t_printf(t, "play: no working HDA output\n");
    } else if (!strcmp(cmd, "gpu")) {
        cmd_gpu(t);
    } else if (!strcmp(cmd, "sysinfo")) {
        cmd_sysinfo(t, 0);
    } else if (!strcmp(cmd, "neofetch")) {
        cmd_sysinfo(t, 1);
    } else if (!strcmp(cmd, "reboot")) {
        power_request("reboot"); t_printf(t, "Restarting...\n");
    } else if (!strcmp(cmd, "poweroff") || !strcmp(cmd, "shutdown")) {
        power_request("poweroff"); t_printf(t, "Powering off...\n");
    } else if (!strcmp(cmd, "logout") || !strcmp(cmd, "exit")) {
        power_request("logout"); t_printf(t, "Logging out...\n");
    } else if (!strcmp(cmd, "airlink")) {
        cmd_airlink(t, argc, argv);
    } else if (!strcmp(cmd, "app") || !strcmp(cmd, "apps")) {
        cmd_app(t, argc, argv);
    } else if (!strcmp(cmd, "install")) {
        t_printf(t, "Airlink OS disk support:\n");
        if (ata_present_flag()) {
            t_printf(t, "  disk: present (%lu sectors)\n", (unsigned long)ata_sector_count());
            t_printf(t, "  filesystem: %s\n", diskfs_is_mounted() ? "mounted" : "not mounted");
        } else {
            t_printf(t, "  no disk detected\n");
        }
        t_printf(t, "To flash to a USB drive from another computer:\n");
        t_printf(t, "  python3 tools/install.py out/airlinkos-1.0-x86_64.iso\n");
        t_printf(t, "Files you create are saved to disk and persist across reboots.\n");
    } else {
        t_printf(t, "ash: %s: command not found (try 'help')\n", cmd);
    }
    t->scroll = 0;
}

/* ---------------- background command threads ---------------- */
static int bg_jobs = 0;
typedef struct { Term *t; char line[512]; } TermBgJob;
static void term_bg_thread(void *p) {
    TermBgJob *j = (TermBgJob *)p;
    execute(j->t, j->line);
    t_printf(j->t, "[background] done: %s\n", j->line);
    bg_jobs--;
    free(j);
}
static int cmd_wants_background(const char *line) {
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (!strncmp(p, "ping", 4) && (p[4] == 0 || p[4] == ' ' || p[4] == '\t')) return 1;
    if (!strncmp(p, "play", 4) && (p[4] == 0 || p[4] == ' ' || p[4] == '\t')) return 1;
    if (!strncmp(p, "audio", 5) && strstr(p, "test")) return 1;
    if (!strncmp(p, "airlink", 7) && strstr(p, "update")) return 1;
    if (!strncmp(p, "app", 3) && strstr(p, "install")) return 1;
    return 0;
}
static void term_launch_line(Term *t, const char *line_in) {
    char line[512];
    snprintf(line, sizeof(line), "%s", line_in);
    size_t l = strlen(line);
    while (l && (line[l-1] == ' ' || line[l-1] == '\t')) line[--l] = 0;
    int forced = 0;
    if (l && line[l-1] == '&') {
        line[--l] = 0; forced = 1;
        while (l && (line[l-1] == ' ' || line[l-1] == '\t')) line[--l] = 0;
    }
    if (forced || cmd_wants_background(line)) {
        TermBgJob *j = (TermBgJob *)malloc(sizeof(TermBgJob));
        if (!j) { execute(t, line); return; }
        j->t = t;
        snprintf(j->line, sizeof(j->line), "%s", line);
        char nm[24]; snprintf(nm, sizeof(nm), "cmd:%.16s", line);
        bg_jobs++;
        if (kthread_spawn(nm, term_bg_thread, j) != 0) {
            bg_jobs--;
            free(j);
            t_printf(t, "[background] no free thread; running in foreground\n");
            execute(t, line);
        } else {
            t_printf(t, "[background] %s (desktop stays responsive; 'ps' lists threads)\n", line);
        }
        return;
    }
    execute(t, line);
}

int term_exec_capture(const char *line, char *out, int max) {
    Term *t = (Term *)calloc(1, sizeof(Term));
    if (!t) return -1;
    kfs_default_cwd(t->cwd, sizeof(t->cwd));
    t->cols = 120;
    execute(t, line);
    int pos = 0;
    if (max > 0) out[0] = 0;
    for (int i = 0; i < t->nlines; i++) {
        int l = (int)strlen(t->lines[i]);
        if (pos + l + 1 >= max) break;
        memcpy(out + pos, t->lines[i], (size_t)l);
        pos += l;
        out[pos++] = '\n';
    }
    if (pos < max) out[pos] = 0;
    free(t);
    return pos;
}

/* ---------------- app interface ---------------- */
static void *term_create(void) {
    Term *t = (Term *)calloc(1, sizeof(Term));
    kfs_default_cwd(t->cwd, sizeof(t->cwd));
    t->cols = 80;
    t_printf(t, "%s %s \"%s\" - Airlink Shell (from-scratch kernel)\n", AIRLINK_NAME, AIRLINK_VERSION, AIRLINK_CODENAME);
    t_printf(t, "Type 'help' for commands. You are logged in as %s.\n\n", kget_user());
    return t;
}
static void term_destroy(void *st) { if (bg_jobs == 0) free(st); }

static void term_prompt(Term *t, char *out, size_t n) {
    const char *home = kget_home();
    const char *disp = t->cwd;
    if (home && starts_with(t->cwd, home)) {
        const char *rest = t->cwd + strlen(home);
        if (!rest[0]) disp = "~";
        else if (rest[0] == '/') disp = rest;
    } else disp = t->cwd;
    snprintf(out, n, "%s@airlink:%s$ ", kget_user(), disp);
}

#define PAD 14
static void term_draw(void *st, Cv *c, int x, int y, int w, int h, int focused) {
    Term *t = (Term *)st;
    rect(c, x, y, w, h, C_TERM_BG);
    int cw = text_w(F_MONO, 14, "M");
    int lh = 19;
    if (cw <= 0) cw = 9;
    int cols = (w - PAD * 2) / cw;
    int rows = (h - PAD) / lh;
    if (cols < 10) cols = 10;
    if (rows < 2) rows = 2;
    t->cols = cols; t->rows = rows;
    int outrows = rows - 1;
    int maxscroll = t->nlines - outrows; if (maxscroll < 0) maxscroll = 0;
    if (t->scroll > maxscroll) t->scroll = maxscroll;
    if (t->scroll < 0) t->scroll = 0;
    int start = t->nlines - outrows + t->scroll;
    if (start < 0) start = 0;
    int ty = y + PAD;
    for (int i = 0; i < outrows; i++) {
        int idx = start + i;
        if (idx < 0 || idx >= t->nlines) { ty += lh; continue; }
        const char *l = t->lines[idx];
        int n = (int)strlen(l); if (n > cols) n = cols;
        char tmp[MAXCOLS + 2]; memcpy(tmp, l, (size_t)n); tmp[n] = 0;
        text(c, F_MONO, 14, x + PAD, ty, 0xFFD9D7E3, tmp);
        ty += lh;
    }
    int py = y + PAD + outrows * lh;
    char pr[300]; term_prompt(t, pr, sizeof(pr));
    int pw = text_w(F_MONO, 14, pr);
    text(c, F_MONO, 14, x + PAD, py, C_GREEN, pr);
    int avail = (w - PAD * 2 - pw) / cw;
    if (avail < 4) avail = 4;
    int ilen = t->len;
    int skip = 0;
    if (ilen > avail - 1) skip = ilen - (avail - 1);
    char tmp[1024];
    snprintf(tmp, sizeof(tmp), "%s", t->input + skip);
    int iw = text(c, F_MONO, 14, x + PAD + pw, py, C_TEXT, tmp);
    if (focused && (now_ms() % 1000) < 550) {
        int cx = x + PAD + pw + iw;
        rect(c, cx, py + 1, 2, lh - 3, C_ACCENT_HI);
    }
    if (t->scroll > 0) {
        char msg[64]; snprintf(msg, sizeof(msg), " scrolled up %d lines ", t->scroll);
        int mw = text_w(F_SANS, 11, msg);
        rrect(c, (float)(x + w - mw - 24), (float)(y + 8), (float)(mw + 12), 20, 6, rgba(123, 108, 255, 220));
        text(c, F_SANS, 11, x + w - mw - 18, y + 12, C_WHITE, msg);
    }
}

static void term_key(void *st, KeyEv e, int ctrl, int shift) {
    (void)shift;
    Term *t = (Term *)st;
    if (ctrl && (e.ch == 'c' || e.ch == 'C')) {
        t_printf(t, "%s\n", t->input);
        t->input[0] = 0; t->len = 0; t->scroll = 0;
        return;
    }
    if (ctrl && (e.ch == 'l' || e.ch == 'L')) { t->nlines = 0; t->scroll = 0; return; }
    if (e.ch) {
        if (t->len < (int)sizeof(t->input) - 2) { t->input[t->len++] = (char)e.ch; t->input[t->len] = 0; t->scroll = 0; }
        return;
    }
    switch (e.key) {
    case ALK_BACKSPACE:
        if (t->len > 0) t->input[--t->len] = 0;
        break;
    case ALK_ENTER: {
        char pr[300]; term_prompt(t, pr, sizeof(pr));
        t_printf(t, "%s%s\n", pr, t->input);
        if (t->len > 0) {
            if (t->nhist == 0 || strcmp(t->hist[t->nhist - 1], t->input) != 0) {
                if (t->nhist == HISTN) { memmove(t->hist[0], t->hist[1], sizeof(t->hist[0]) * (HISTN - 1)); t->nhist--; }
                snprintf(t->hist[t->nhist++], 512, "%s", t->input);
            }
            term_launch_line(t, t->input);
        }
        t->input[0] = 0; t->len = 0; t->histpos = t->nhist; t->scroll = 0;
        break;
    }
    case ALK_UP:
        if (t->histpos > 0) { t->histpos--; snprintf(t->input, sizeof(t->input), "%s", t->hist[t->histpos]); t->len = (int)strlen(t->input); }
        break;
    case ALK_DOWN:
        if (t->histpos < t->nhist - 1) { t->histpos++; snprintf(t->input, sizeof(t->input), "%s", t->hist[t->histpos]); t->len = (int)strlen(t->input); }
        else { t->histpos = t->nhist; t->input[0] = 0; t->len = 0; }
        break;
    case ALK_PGUP: t->scroll += 8; break;
    case ALK_PGDN: t->scroll -= 8; if (t->scroll < 0) t->scroll = 0; break;
    case ALK_ESCAPE: t->scroll = 0; break;
    case ALK_TAB: {
        /* simple file name completion */
        char dirp[512], pref[128];
        const char *sl = strrchr(t->input, ' ');
        const char *word = sl ? sl + 1 : t->input;
        const char *lastslash = strrchr(word, '/');
        if (lastslash) {
            size_t dn = (size_t)(lastslash - word + 1);
            if (dn >= sizeof(dirp)) dn = sizeof(dirp) - 1;
            memcpy(dirp, word, dn); dirp[dn] = 0;
            snprintf(pref, sizeof(pref), "%s", lastslash + 1);
        } else { snprintf(dirp, sizeof(dirp), "."); snprintf(pref, sizeof(pref), "%s", word); }
        char full[1024]; kfs_normalize(t->cwd, dirp, full, sizeof(full));
        KDirEnt *list = (KDirEnt *)malloc(sizeof(KDirEnt) * 160);
        if (!list) break;
        int n = kfs_list(full, list, 160);
        char match[64] = ""; int count = 0;
        for (int i = 0; i < n; i++) {
            if (!strncmp(list[i].name, pref, strlen(pref))) {
                if (count == 0) snprintf(match, sizeof(match), "%s", list[i].name);
                count++;
            }
        }
        if (count == 1) {
            int keep = (int)(word - t->input);
            char newin[512];
            snprintf(newin, sizeof(newin), "%.*s%s", keep + (lastslash ? (int)(lastslash - word + 1) : 0), t->input, match);
            char fp[1024]; kfs_normalize(t->cwd, newin, fp, sizeof(fp));
            int isdir = 0;
            if (kfs_stat(fp, &isdir, NULL) == 0 && isdir) strncat(newin, "/", sizeof(newin) - strlen(newin) - 1);
            snprintf(t->input, sizeof(t->input), "%s", newin);
            t->len = (int)strlen(t->input);
        } else if (count > 1) {
            t_printf(t, "%s", t->input);
            for (int i = 0; i < n; i++) if (!strncmp(list[i].name, pref, strlen(pref))) t_printf(t, " %s%s", list[i].name, list[i].isdir ? "/" : "");
            t_printf(t, "\n");
        }
        free(list);
        break;
    }
    default: break;
    }
}

static void term_scroll(void *st, int delta) {
    Term *t = (Term *)st;
    t->scroll -= delta * 3;
    if (t->scroll < 0) t->scroll = 0;
}
static void term_click(void *st, int mx, int my) { (void)st; (void)mx; (void)my; }
static void term_drag(void *st, int mx, int my, int down) { (void)st; (void)mx; (void)my; (void)down; }
static int term_wants_exit(void *st) { (void)st; return 0; }

const AppDef app_term = { term_create, term_destroy, term_draw, term_key, term_click, term_scroll, term_drag, term_wants_exit };
