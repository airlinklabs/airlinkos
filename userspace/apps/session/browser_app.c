/* Airlink OS - Browser: windowed macOS-style web browser.
 * Loads local files and http:// pages (own TCP/HTTP client in the kernel).
 * HTML is shown as clean text with word wrap and scrolling.
 */
#include "session.h"
#include "util.h"
#include "widgets.h"
#include "kernel.h"

#define BR_MAX (512 * 1024)
#define BR_HIST 16
#define BR_MAXLINKS 96
#define BR_MAXHOT 128

typedef struct { int start, end; char href[256]; } Link;
typedef struct { int x, y, w, h, link; } BrHot;

typedef struct {
    char url[512];
    char input[512];
    int len;
    int editing;
    int select_all;
    char *text;
    int textlen;
    int scroll;
    int loading;
    long long load_start;
    char status[192];
    int status_err;
    int btn_back[4], btn_fwd[4], btn_reload[4], btn_home[4], urlbox[4];
    int page_x, page_y, page_w, page_h;
    int vis_rows;
    char hist[BR_HIST][512];
    int nhist, hpos;
    Link links[BR_MAXLINKS];
    int nlinks;
    int focus_link;
    BrHot hotlinks[BR_MAXHOT];
    int hot_n;
} Browser;

/* background fetch state (one browser window exists at a time) */
static char *g_buf = NULL;
static volatile int g_state = 0;   /* 0 idle, 1 loading, 2 done, 3 error */
static volatile int g_len = 0;
static char g_url[512];

static const char *HOME_PAGE =
    "<html><head><title>Airlink Browser</title></head><body>"
    "<h1>Airlink Browser</h1>"
    "<p>Type an address in the bar above and press Enter.</p>"
    "<h2>Web pages</h2>"
    "<p>Use an http:// address. Example: <a href=\"http://example.com\">http://example.com</a></p>"
    "<p>HTTPS is not supported by this kernel yet.</p>"
    "<h2>Local files</h2>"
    "<p><a href=\"/home/airlink/Documents/welcome.txt\">welcome.txt</a></p>"
    "<p><a href=\"/etc/airlink/users\">/etc/airlink/users</a></p>"
    "<h2>Tips</h2>"
    "<ul><li>Ctrl+L selects the address bar.</li>"
    "<li>Tab selects a link. Enter opens it.</li>"
    "<li>Up and Down arrows scroll the page.</li>"
    "<li>Reload loads the page again.</li></ul>"
    "</body></html>";

static int ci_starts(const char *s, int len, const char *lit) {
    int i = 0;
    for (; lit[i]; i++) {
        if (i >= len) return 0;
        char a = s[i], b = lit[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return 0;
    }
    return 1;
}

static void page_newline(char *out, int *o, int cap, int extra) {
    while (extra-- > 0) {
        if (*o > 0 && out[*o - 1] != '\n' && *o < cap) out[(*o)++] = '\n';
        else if (*o > 0 && out[*o - 1] == '\n' && *o >= 2 && out[*o - 2] != '\n' && *o < cap) out[(*o)++] = '\n';
    }
    if (*o > 0 && out[*o - 1] != '\n' && *o < cap) out[(*o)++] = '\n';
}

static void set_page(Browser *b, const char *src, int len) {
    char *out = b->text;
    int cap = BR_MAX - 2, o = 0;
    b->nlinks = 0;
    b->focus_link = -1;
    b->hot_n = 0;
    int ishtml = 0;
    for (int i = 0; i < len && i < 4096; i++) {
        if (src[i] == '<' && i + 1 < len && (isalpha((unsigned char)src[i + 1]) || src[i + 1] == '/' || src[i + 1] == '!')) { ishtml = 1; break; }
    }
    if (!ishtml) {
        for (int i = 0; i < len && o < cap; i++) {
            char ch = src[i];
            if (ch == '\r') continue;
            if (ch == '\t') ch = ' ';
            if (ch == 0) ch = ' ';
            out[o++] = ch;
        }
        out[o] = 0;
        b->textlen = o;
        return;
    }
    int i = 0;
    int link_start = -1;
    char pending_href[256] = "";
    while (i < len && o < cap) {
        char ch = src[i];
        if (ch == '<') {
            if (i + 3 < len && src[i + 1] == '!' && src[i + 2] == '-' && src[i + 3] == '-') {
                int j = i + 4;
                while (j + 2 < len && !(src[j] == '-' && src[j + 1] == '-' && src[j + 2] == '>')) j++;
                i = j + 3;
                continue;
            }
            int j = i + 1, tl = 0, closing = 0;
            char tag[24];
            if (j < len && src[j] == '/') { closing = 1; j++; }
            while (j < len && src[j] != '>' && src[j] != ' ' && src[j] != '\t' && src[j] != '\n' && src[j] != '\r' && tl < 23) {
                char c = src[j];
                if (c >= 'A' && c <= 'Z') c += 32;
                tag[tl++] = c;
                j++;
            }
            tag[tl] = 0;
            int astart = j;
            while (j < len && src[j] != '>') j++;
            int aend = j;
            i = j < len ? j + 1 : len;
            char href[256] = "";
            if (!closing && !strcmp(tag, "a")) {
                for (int k = astart; k + 4 < aend; k++) {
                    if (ci_starts(src + k, aend - k, "href")) {
                        int q = k + 4;
                        while (q < aend && (src[q] == ' ' || src[q] == '\t' || src[q] == '\r' || src[q] == '\n')) q++;
                        if (q < aend && src[q] == '=') {
                            q++;
                            while (q < aend && (src[q] == ' ' || src[q] == '\t')) q++;
                            int hl = 0;
                            if (q < aend && (src[q] == '"' || src[q] == '\'')) {
                                char quote = src[q++];
                                while (q < aend && src[q] != quote && hl < 255) href[hl++] = src[q++];
                            } else {
                                while (q < aend && src[q] != ' ' && src[q] != '\t' && src[q] != '\r' && src[q] != '\n' && hl < 255) href[hl++] = src[q++];
                            }
                            href[hl] = 0;
                            break;
                        }
                    }
                }
            }
            if (!strcmp(tag, "a")) {
                if (!closing) {
                    if (href[0]) {
                        link_start = o;
                        snprintf(pending_href, sizeof(pending_href), "%s", href);
                    } else {
                        link_start = -1;
                        pending_href[0] = 0;
                    }
                } else if (link_start >= 0) {
                    int le = o;
                    while (le > link_start && (out[le - 1] == ' ' || out[le - 1] == '\n')) le--;
                    if (le > link_start && b->nlinks < BR_MAXLINKS) {
                        Link *L = &b->links[b->nlinks++];
                        L->start = link_start;
                        L->end = le;
                        snprintf(L->href, sizeof(L->href), "%s", pending_href);
                    }
                    link_start = -1;
                    pending_href[0] = 0;
                }
                continue;
            }
            if (!closing && (!strcmp(tag, "script") || !strcmp(tag, "style") || !strcmp(tag, "title"))) {
                while (i < len) {
                    if (src[i] == '<' && i + 1 < len && src[i + 1] == '/') {
                        int k = i + 2, ti = 0;
                        while (k < len && src[k] != '>' && src[k] != ' ' && ti < 23) {
                            char c = src[k];
                            if (c >= 'A' && c <= 'Z') c += 32;
                            if (ti >= 23 || c != tag[ti]) break;
                            ti++; k++;
                        }
                        if (!tag[ti] && ti == (int)strlen(tag)) {
                            while (k < len && src[k] != '>') k++;
                            i = k < len ? k + 1 : len;
                            break;
                        }
                    }
                    i++;
                }
                continue;
            }
            if (!strcmp(tag, "br")) { if (o > 0 && out[o - 1] != '\n') out[o++] = '\n'; }
            else if (!strcmp(tag, "hr")) { page_newline(out, &o, cap, 1); if (o < cap) { memcpy(out + o, "-----", 5); o += 5; } page_newline(out, &o, cap, 1); }
            else if (!strcmp(tag, "p") || !strcmp(tag, "div") || !strcmp(tag, "tr") ||
                     !strcmp(tag, "h1") || !strcmp(tag, "h2") || !strcmp(tag, "h3") ||
                     !strcmp(tag, "h4") || !strcmp(tag, "h5") || !strcmp(tag, "h6") ||
                     !strcmp(tag, "ul") || !strcmp(tag, "ol") || !strcmp(tag, "table") ||
                     !strcmp(tag, "section") || !strcmp(tag, "article") || !strcmp(tag, "header") ||
                     !strcmp(tag, "footer") || !strcmp(tag, "blockquote") || !strcmp(tag, "pre")) {
                page_newline(out, &o, cap, closing && (!strcmp(tag, "p") || !strcmp(tag, "div") || tag[0] == 'h' || !strcmp(tag, "ul") || !strcmp(tag, "ol") || !strcmp(tag, "table")) ? 2 : 1);
            } else if (!strcmp(tag, "li")) {
                if (!closing) { page_newline(out, &o, cap, 1); if (o + 2 < cap) { out[o++] = '-'; out[o++] = ' '; } }
                else page_newline(out, &o, cap, 1);
            } else if (!strcmp(tag, "td") || !strcmp(tag, "th")) {
                if (o > 0 && out[o - 1] != ' ' && out[o - 1] != '\n' && o < cap) out[o++] = ' ';
            }
            continue;
        }
        if (ch == '\r') { i++; continue; }
        if (ch == '&') {
            int j = i + 1; char ent[16]; int el = 0;
            while (j < len && src[j] != ';' && el < 15 && src[j] != '<' && src[j] != ' ') ent[el++] = src[j++];
            if (j < len && src[j] == ';') {
                ent[el] = 0;
                char rep = 0;
                if (!strcmp(ent, "amp")) rep = '&';
                else if (!strcmp(ent, "lt")) rep = '<';
                else if (!strcmp(ent, "gt")) rep = '>';
                else if (!strcmp(ent, "quot")) rep = '"';
                else if (!strcmp(ent, "apos") || !strcmp(ent, "#39")) rep = '\'';
                else if (!strcmp(ent, "nbsp")) rep = ' ';
                else if (!strcmp(ent, "mdash") || !strcmp(ent, "ndash")) rep = '-';
                if (rep) { out[o++] = rep; i = j + 1; continue; }
            }
        }
        if (ch == '\n' || ch == '\t' || ch == '\f' || ch == '\v') ch = ' ';
        if (ch == ' ') {
            if (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '\n')) { i++; continue; }
        }
        if (ch >= 32 || ch == '\n') out[o++] = ch;
        else if (ch < 0) out[o++] = ch;
        i++;
    }
    if (link_start >= 0) {
        int le = o;
        while (le > link_start && (out[le - 1] == ' ' || out[le - 1] == '\n')) le--;
        if (le > link_start && b->nlinks < BR_MAXLINKS) {
            Link *L = &b->links[b->nlinks++];
            L->start = link_start;
            L->end = le;
            snprintf(L->href, sizeof(L->href), "%s", pending_href);
        }
    }
    while (o > 0 && out[o - 1] == '\n') o--;
    out[o] = 0;
    b->textlen = o;
}

static void show_message(Browser *b, const char *msg) {
    set_page(b, msg, (int)strlen(msg));
    b->scroll = 0;
    b->focus_link = -1;
}

static void browser_fetch_thread(void *arg) {
    (void)arg;
    int n = net_http_get(g_url, g_buf, BR_MAX - 1);
    g_len = n;
    g_state = n > 0 ? 2 : 3;
}

static void browser_load(Browser *b, const char *url_in, int push_hist) {
    char url[512];
    snprintf(url, sizeof(url), "%s", url_in);
    size_t l = strlen(url);
    while (l && (url[l - 1] == ' ' || url[l - 1] == '\t' || url[l - 1] == '\r' || url[l - 1] == '\n')) url[--l] = 0;
    char *p = url;
    while (*p == ' ' || *p == '\t') p++;
    if (p != url) memmove(url, p, strlen(p) + 1);
    if (!url[0]) { snprintf(b->status, sizeof(b->status), "Type an address in the bar."); b->status_err = 1; return; }
    if (b->loading) { snprintf(b->status, sizeof(b->status), "Still loading. Please wait."); b->status_err = 0; return; }

    if (push_hist) {
        if (b->hpos + 1 < b->nhist) b->nhist = b->hpos + 1;
        if (b->nhist == BR_HIST) {
            memmove(b->hist[0], b->hist[1], sizeof(b->hist[0]) * (BR_HIST - 1));
            b->nhist--;
            b->hpos--;
        }
        snprintf(b->hist[b->nhist++], 512, "%s", url);
        b->hpos = b->nhist - 1;
    }
    snprintf(b->url, sizeof(b->url), "%s", url);
    snprintf(b->input, sizeof(b->input), "%s", url);
    b->len = (int)strlen(b->input);
    b->editing = 0;
    b->select_all = 0;
    b->scroll = 0;
    b->status_err = 0;
    b->focus_link = -1;

    if (starts_with(url, "airlink:home")) {
        set_page(b, HOME_PAGE, (int)strlen(HOME_PAGE));
        snprintf(b->status, sizeof(b->status), "Start page");
        return;
    }
    if (starts_with(url, "https://")) {
        snprintf(b->status, sizeof(b->status), "HTTPS is not supported. Use an http:// address.");
        b->status_err = 1;
        show_message(b, "This browser cannot open https:// addresses.\n\nThe kernel network stack supports HTTP only.\nTry an http:// address instead.");
        return;
    }
    if (starts_with(url, "http://")) {
        if (!net_present) {
            snprintf(b->status, sizeof(b->status), "No network card found.");
            b->status_err = 1;
            show_message(b, "No network card found.\n\nThis browser needs an Intel e1000 network card for http:// pages.");
            return;
        }
        if (net_dhcp_state != 2 || !net_ip) {
            snprintf(b->status, sizeof(b->status), "Network is not ready. Waiting for DHCP.");
            b->status_err = 1;
            show_message(b, "The network is not ready yet.\n\nWait a few seconds, then press Reload.");
            return;
        }
        if (!g_buf) g_buf = (char *)malloc(BR_MAX);
        if (!g_buf) { snprintf(b->status, sizeof(b->status), "Out of memory."); b->status_err = 1; return; }
        snprintf(g_url, sizeof(g_url), "%s", url);
        g_state = 1;
        b->loading = 1;
        b->load_start = now_ms();
        snprintf(b->status, sizeof(b->status), "Loading %s ...", url);
        if (kthread_spawn("browser-http", browser_fetch_thread, NULL) != 0) {
            g_state = 0;
            b->loading = 0;
            b->status_err = 1;
            snprintf(b->status, sizeof(b->status), "Cannot start the network request (no free thread).");
            show_message(b, "Cannot start the network request. Close an app and try again.");
        }
        return;
    }
    /* local file */
    char path[768];
    if (url[0] == '/') snprintf(path, sizeof(path), "%s", url);
    else {
        const char *home = getenv("HOME");
        snprintf(path, sizeof(path), "%s/%s", home ? home : "/home/airlink", url);
    }
    int isdir = 0; uint32_t size = 0;
    if (kfs_stat(path, &isdir, &size) != 0) {
        snprintf(b->status, sizeof(b->status), "File not found: %s", path);
        b->status_err = 1;
        char msg[768];
        snprintf(msg, sizeof(msg), "File not found.\n\n%s", path);
        show_message(b, msg);
        return;
    }
    if (isdir) {
        snprintf(b->status, sizeof(b->status), "%s is a folder.", path);
        b->status_err = 1;
        show_message(b, "This is a folder. Type a file name or an http:// address.");
        return;
    }
    if (size > BR_MAX - 2) size = BR_MAX - 2;
    char *tmp = (char *)malloc(size + 1);
    if (!tmp) { snprintf(b->status, sizeof(b->status), "Out of memory."); b->status_err = 1; return; }
    int n = kfs_read(path, tmp, size);
    if (n < 0) {
        free(tmp);
        snprintf(b->status, sizeof(b->status), "Cannot read %s", path);
        b->status_err = 1;
        show_message(b, "This file cannot be read.");
        return;
    }
    set_page(b, tmp, n);
    char st[192];
    snprintf(st, sizeof(st), "%s   (%d bytes)", path, n);
    snprintf(b->status, sizeof(b->status), "%s", st);
    free(tmp);
}

static void *browser_create(void) {
    Browser *b = (Browser *)calloc(1, sizeof(Browser));
    if (!b) return NULL;
    b->text = (char *)malloc(BR_MAX);
    if (!b->text) { free(b); return NULL; }
    set_page(b, HOME_PAGE, (int)strlen(HOME_PAGE));
    snprintf(b->url, sizeof(b->url), "airlink:home");
    snprintf(b->input, sizeof(b->input), "airlink:home");
    b->len = (int)strlen(b->input);
    snprintf(b->status, sizeof(b->status), "Start page");
    return b;
}
static void browser_destroy(void *st) {
    Browser *b = (Browser *)st;
    if (!b) return;
    free(b->text);
    free(b);
}

static int link_at(Browser *b, int pos) {
    for (int i = 0; i < b->nlinks; i++) {
        if (pos >= b->links[i].start && pos < b->links[i].end) return i;
    }
    return -1;
}

static void resolve_href(const char *base, const char *href, char *out, size_t outn) {
    out[0] = 0;
    if (!href || !href[0]) return;
    if (!strncmp(href, "http://", 7) || !strncmp(href, "https://", 8) || !strncmp(href, "airlink:", 8)) {
        snprintf(out, outn, "%s", href);
        return;
    }
    if (href[0] == '#') { snprintf(out, outn, "%s", base); return; }
    if (!strncmp(base, "http://", 7)) {
        const char *h = base + 7;
        const char *slash = strchr(h, '/');
        int hl = slash ? (int)(slash - h) : (int)strlen(h);
        if (hl > 255) hl = 255;
        char host[256];
        memcpy(host, h, (size_t)hl);
        host[hl] = 0;
        if (href[0] == '/') {
            snprintf(out, outn, "http://%s%s", host, href);
            return;
        }
        const char *last = strrchr(h, '/');
        if (slash && last && last >= slash) {
            int dl = (int)(last - base);
            if (dl > 400) dl = 400;
            char dir[512];
            memcpy(dir, base, (size_t)dl);
            dir[dl] = 0;
            snprintf(out, outn, "%s/%s", dir, href);
            return;
        }
        snprintf(out, outn, "http://%s/%s", host, href);
        return;
    }
    if (href[0] == '/') { snprintf(out, outn, "%s", href); return; }
    const char *home = getenv("HOME");
    if (!home) home = "/home/airlink";
    if (!strncmp(base, "airlink:", 8) || !strchr(base, '/')) {
        snprintf(out, outn, "%s/%s", home, href);
        return;
    }
    char basecopy[512];
    snprintf(basecopy, sizeof(basecopy), "%s", base);
    char *slash = strrchr(basecopy, '/');
    if (slash) {
        *slash = 0;
        snprintf(out, outn, "%s/%s", basecopy, href);
    } else {
        snprintf(out, outn, "%s/%s", home, href);
    }
}

/* wrap and draw page text; returns total visual lines */
static int render_page(Browser *b, Cv *c, int px, int py, int maxw, int rows, int scroll, int draw) {
    int lh = 21;
    if (draw) b->hot_n = 0;
    int idx = 0, n = b->textlen;
    int i = 0;
    while (i < n) {
        int e = i;
        while (e < n && b->text[e] != '\n') e++;
        int s = i, ee = e;
        while (s < ee && (b->text[s] == ' ' || b->text[s] == '\t' || b->text[s] == '\r')) s++;
        while (ee > s && (b->text[ee - 1] == ' ' || b->text[ee - 1] == '\t' || b->text[ee - 1] == '\r')) ee--;
        if (s == ee) { idx++; i = e + 1; continue; }
        int p = s;
        while (p < ee) {
            while (p < ee && b->text[p] == ' ') p++;
            if (p >= ee) break;
            char line[1200];
            int srcmap[1200];
            int ll = 0;
            while (p < ee) {
                int ws = p;
                while (p < ee && b->text[p] != ' ') p++;
                int we = p;
                int wl = we - ws;
                char word[1024];
                if (wl > 1000) wl = 1000;
                memcpy(word, b->text + ws, (size_t)wl);
                word[wl] = 0;
                if (ll > 0 && text_w(F_SANS, 14, line) + text_w(F_SANS, 14, " ") + text_w(F_SANS, 14, word) > maxw) break;
                if (ll == 0) {
                    while (wl > 1 && text_w(F_SANS, 14, word) > maxw) word[--wl] = 0;
                }
                if (ll + (ll ? 1 : 0) + wl >= (int)sizeof(line) - 1) break;
                if (ll) { srcmap[ll] = ws; line[ll++] = ' '; }
                for (int k = 0; k < wl; k++) srcmap[ll + k] = ws + k;
                memcpy(line + ll, word, (size_t)wl);
                ll += wl;
                while (p < ee && b->text[p] == ' ') p++;
            }
            line[ll] = 0;
            if (draw && idx >= scroll && idx < scroll + rows) {
                int ly = py + (idx - scroll) * lh;
                int col = 0, xoff = 0;
                while (col < ll) {
                    int li = link_at(b, srcmap[col]);
                    int cstart = col;
                    while (col < ll && link_at(b, srcmap[col]) == li) col++;
                    int clen = col - cstart;
                    if (clen > 1150) clen = 1150;
                    char seg[1200];
                    memcpy(seg, line + cstart, (size_t)clen);
                    seg[clen] = 0;
                    uint32_t fg = li >= 0 ? 0xFF0A6FD8 : 0xFF1D1D1F;
                    int sw = text_w(F_SANS, 14, seg);
                    if (li >= 0 && li == b->focus_link)
                        rrect(c, (float)(px + xoff - 2), (float)(ly - 1), (float)(sw + 4), 21, 4, rgba(10, 132, 255, 40));
                    text(c, F_SANS, 14, px + xoff, ly, fg, seg);
                    if (li >= 0) {
                        rect(c, px + xoff, ly + 16, sw, 1, fg);
                        if (b->hot_n < BR_MAXHOT) {
                            BrHot *h = &b->hotlinks[b->hot_n++];
                            h->x = px + xoff; h->y = ly - 2; h->w = sw; h->h = lh; h->link = li;
                        }
                    }
                    xoff += sw;
                }
            }
            idx++;
        }
        i = e + 1;
    }
    return idx;
}

static void br_btn(Cv *c, int *box, int x, int y, int w, const char *label, int enabled) {
    int bh = 28;
    box[0] = x; box[1] = y; box[2] = w; box[3] = bh;
    int hov = enabled && hit(mouse_x, mouse_y, x, y, w, bh);
    rrect(c, (float)x, (float)y, (float)w, (float)bh, 7, hov ? C_SURFACE3 : C_SURFACE2);
    rrect_line(c, x + 0.5f, y + 0.5f, (float)w - 1, (float)bh - 1, 7, 1, rgba(255, 255, 255, 20));
    text_center(c, F_SANS, 12, x + w / 2, y + 7, enabled ? C_TEXT : C_DIM, label);
}

static void browser_draw(void *st, Cv *c, int x, int y, int w, int h, int focused) {
    (void)focused;
    Browser *b = (Browser *)st;
    if (!b) return;
    if (b->loading) {
        if (g_state == 2) {
            set_page(b, g_buf, g_len);
            b->scroll = 0;
            char st2[192];
            snprintf(st2, sizeof(st2), "Loaded %d bytes from %s", g_len, b->url);
            snprintf(b->status, sizeof(b->status), "%s", st2);
            b->status_err = 0;
            b->loading = 0;
            g_state = 0;
        } else if (g_state == 3) {
            b->loading = 0;
            g_state = 0;
            snprintf(b->status, sizeof(b->status), "Cannot load %s (network or server error).", b->url);
            b->status_err = 1;
            show_message(b, "Cannot load this page.\n\nCheck these:\n- The address is correct.\n- The site uses http://, not https://.\n- The network works (run 'ping 192.168.1.1' in Terminal).\n- The server is online.\n\nThen press Reload.");
        }
    }

    rect(c, x, y, w, h, C_SURFACE);
    int barh = 46;
    rect(c, x, y, w, barh, rgba(255, 255, 255, 7));
    rect(c, x, y + barh - 1, w, 1, rgba(255, 255, 255, 14));
    int by = y + 9, bx = x + 10;
    br_btn(c, b->btn_back, bx, by, 54, "Back", b->hpos > 0); bx += 60;
    br_btn(c, b->btn_fwd, bx, by, 62, "Forward", b->hpos < b->nhist - 1); bx += 68;
    br_btn(c, b->btn_reload, bx, by, 64, "Reload", 1); bx += 70;
    br_btn(c, b->btn_home, bx, by, 56, "Home", 1); bx += 62;
    int uw = x + w - bx - 12;
    b->urlbox[0] = bx; b->urlbox[1] = by; b->urlbox[2] = uw; b->urlbox[3] = 28;
    rrect(c, (float)bx, (float)by, (float)uw, 28, 7, rgba(0, 0, 0, 80));
    rrect_line(c, bx + 0.5f, by + 0.5f, (float)uw - 1, 27, 7, b->editing ? 1.5f : 1.0f, b->editing ? C_ACCENT : rgba(255, 255, 255, 24));
    const char *shown = b->editing ? b->input : b->url;
    int tw = text_w(F_MONO, 13, shown);
    int tx = bx + 10;
    if (tw > uw - 20) tx = bx + uw - 10 - tw;
    /* clip by drawing within the box: use simple text if it fits, else tail */
    if (tw <= uw - 20) {
        text(c, F_MONO, 13, tx, by + 7, C_TEXT, shown);
    } else {
        const char *p = shown;
        while (*p && text_w(F_MONO, 13, p) > uw - 20) p++;
        text(c, F_MONO, 13, bx + 10, by + 7, C_TEXT, p);
    }
    if (b->editing && (now_ms() % 1000) < 550) {
        int cx = bx + 10 + text_w(F_MONO, 13, shown);
        if (cx > bx + uw - 12) cx = bx + uw - 12;
        rect(c, cx, by + 6, 2, 16, C_ACCENT_HI);
    }

    /* page area (white paper) */
    int status_h = 24;
    int px = x + 1, py = y + barh, pw = w - 2, ph = h - barh - status_h;
    b->page_x = px; b->page_y = py; b->page_w = pw; b->page_h = ph;
    rect(c, px, py, pw, ph, 0xFFFFFFFF);
    int inset = 26;
    int rows = (ph - 20) / 21;
    if (rows < 1) rows = 1;
    b->vis_rows = rows;
    int total = render_page(b, c, px + inset, py + 12, pw - inset * 2, rows, 0, 0);
    int maxs = total - rows; if (maxs < 0) maxs = 0;
    if (b->scroll > maxs) b->scroll = maxs;
    if (b->scroll < 0) b->scroll = 0;
    render_page(b, c, px + inset, py + 12, pw - inset * 2, rows, b->scroll, 1);
    if (total > rows) {
        int track = ph - 16;
        int th = track * rows / total; if (th < 24) th = 24;
        int ty2 = py + 8 + (track - th) * b->scroll / (maxs > 0 ? maxs : 1);
        rrect(c, (float)(x + w - 8), (float)ty2, 4, (float)th, 2, rgba(0, 0, 0, 70));
    }
    if (b->loading) {
        char dots[8] = "...";
        int nd = (int)((now_ms() - b->load_start) / 400) % 4;
        dots[nd] = 0;
        char ld[160];
        snprintf(ld, sizeof(ld), "Loading%s", dots);
        int lw = text_w(F_BOLD, 12, ld) + 20;
        rrect(c, (float)(px + pw - lw - 16), (float)(py + 12), (float)lw, 26, 8, rgba(10, 132, 255, 230));
        text_center(c, F_BOLD, 12, px + pw - lw / 2 - 16, py + 17, C_WHITE, ld);
    }

    /* status bar */
    int sy = y + h - status_h;
    rect(c, x, sy, w, status_h, rgba(255, 255, 255, 6));
    rect(c, x, sy, w, 1, rgba(255, 255, 255, 12));
    text_ell(c, F_SANS, 11, x + 14, sy + 6, b->status_err ? C_DANGER : C_MUTED, b->status, w - 130);
    char pg[32];
    snprintf(pg, sizeof(pg), "%d / %d", b->scroll + 1, total > rows ? total - rows + 1 : 1);
    text_right(c, F_SANS, 11, x + w - 14, sy + 6, C_DIM, pg);
}

static void browser_click(void *st, int mx, int my) {
    Browser *b = (Browser *)st;
    if (!b) return;
    if (hit(mx, my, b->btn_back[0], b->btn_back[1], b->btn_back[2], b->btn_back[3])) {
        if (b->hpos > 0 && !b->loading) { b->hpos--; char u[512]; snprintf(u, sizeof(u), "%s", b->hist[b->hpos]); browser_load(b, u, 0); }
        return;
    }
    if (hit(mx, my, b->btn_fwd[0], b->btn_fwd[1], b->btn_fwd[2], b->btn_fwd[3])) {
        if (b->hpos < b->nhist - 1 && !b->loading) { b->hpos++; char u[512]; snprintf(u, sizeof(u), "%s", b->hist[b->hpos]); browser_load(b, u, 0); }
        return;
    }
    if (hit(mx, my, b->btn_reload[0], b->btn_reload[1], b->btn_reload[2], b->btn_reload[3])) {
        browser_load(b, b->url, 0);
        return;
    }
    if (hit(mx, my, b->btn_home[0], b->btn_home[1], b->btn_home[2], b->btn_home[3])) {
        browser_load(b, "airlink:home", 1);
        return;
    }
    if (hit(mx, my, b->urlbox[0], b->urlbox[1], b->urlbox[2], b->urlbox[3])) {
        b->editing = 1;
        b->select_all = 1;
        snprintf(b->input, sizeof(b->input), "%s", b->url);
        b->len = (int)strlen(b->input);
        return;
    }
    for (int i = 0; i < b->hot_n; i++) {
        BrHot *h = &b->hotlinks[i];
        if (hit(mx, my, h->x, h->y, h->w, h->h)) {
            if (h->link >= 0 && h->link < b->nlinks) {
                char resolved[512];
                resolve_href(b->url, b->links[h->link].href, resolved, sizeof(resolved));
                if (resolved[0]) browser_load(b, resolved, 1);
            }
            return;
        }
    }
    b->editing = 0;
}

static void browser_key(void *st, KeyEv e, int ctrl, int shift) {
    (void)shift;
    Browser *b = (Browser *)st;
    if (!b) return;
    if (ctrl && (e.ch == 'l' || e.ch == 'L')) {
        b->editing = 1;
        b->select_all = 1;
        b->focus_link = -1;
        snprintf(b->input, sizeof(b->input), "%s", b->url);
        b->len = (int)strlen(b->input);
        return;
    }
    if (b->editing) {
        if (e.ch >= 32 && e.ch < 127) {
            if (b->select_all) { b->select_all = 0; b->len = 0; b->input[0] = 0; }
            if (b->len < (int)sizeof(b->input) - 2) { b->input[b->len++] = (char)e.ch; b->input[b->len] = 0; }
            return;
        }
        if (e.key == ALK_BACKSPACE) {
            if (b->select_all) { b->select_all = 0; b->len = 0; b->input[0] = 0; return; }
            if (b->len > 0) { b->len--; b->input[b->len] = 0; }
            return;
        }
        if (e.key == ALK_ENTER) { char u[512]; snprintf(u, sizeof(u), "%s", b->input); browser_load(b, u, 1); return; }
        if (e.key == ALK_ESCAPE) { b->editing = 0; b->select_all = 0; return; }
        return;
    }
    if (ctrl && (e.ch == 'r' || e.ch == 'R')) { browser_load(b, b->url, 0); return; }
    if (e.key == ALK_UP) { b->scroll -= 3; if (b->scroll < 0) b->scroll = 0; }
    else if (e.key == ALK_DOWN) b->scroll += 3;
    else if (e.key == ALK_PGUP) { b->scroll -= b->vis_rows; if (b->scroll < 0) b->scroll = 0; }
    else if (e.key == ALK_PGDN) b->scroll += b->vis_rows;
    else if (e.key == ALK_HOME) b->scroll = 0;
    else if (e.key == ALK_END) b->scroll += 1000000;
    else if (e.key == ALK_TAB && b->nlinks > 0) {
        if (shift) b->focus_link = (b->focus_link <= 0 ? b->nlinks : b->focus_link) - 1;
        else b->focus_link = (b->focus_link + 1) % b->nlinks;
        b->status_err = 0;
        snprintf(b->status, sizeof(b->status), "Link: %s  (Enter opens it)", b->links[b->focus_link].href);
        return;
    }
    else if (e.key == ALK_ESCAPE) {
        b->focus_link = -1;
        return;
    }
    else if (e.key == ALK_ENTER) {
        if (b->focus_link >= 0 && b->focus_link < b->nlinks) {
            char resolved[512];
            resolve_href(b->url, b->links[b->focus_link].href, resolved, sizeof(resolved));
            if (resolved[0]) browser_load(b, resolved, 1);
            return;
        }
        b->editing = 1;
        b->select_all = 1;
        snprintf(b->input, sizeof(b->input), "%s", b->url);
        b->len = (int)strlen(b->input);
    }
}

static void browser_scroll(void *st, int delta) {
    Browser *b = (Browser *)st;
    if (!b) return;
    b->scroll -= delta * 3;
    if (b->scroll < 0) b->scroll = 0;
}
static void browser_drag(void *st, int mx, int my, int down) { (void)st; (void)mx; (void)my; (void)down; }
static int browser_wants_exit(void *st) { (void)st; return 0; }

const AppDef app_browser = { browser_create, browser_destroy, browser_draw, browser_key,
                             browser_click, browser_scroll, browser_drag, browser_wants_exit };
