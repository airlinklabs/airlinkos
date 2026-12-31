/* Airlink OS - TextEdit: simple macOS-style text editor */
#include "session.h"
#include "util.h"
#include "widgets.h"
#include "kernel.h"

#define ED_MAX (128 * 1024)
#define ED_LH 20
#define ED_PAD 14

typedef struct {
    char path[512];
    char *buf;
    int len;
    int cursor;
    int scroll_line;
    int editing_path;
    int status;          /* 0 none, 1 saved, 2 error */
    long long status_at;
    int btn_new[4], btn_open[4], btn_save[4], path_box[4];
    int area_x, area_y, area_w, area_h;
    int cw, lh, rows;
} Editor;

static int ed_line_start(Editor *e, int pos) {
    if (pos > e->len) pos = e->len;
    while (pos > 0 && e->buf[pos - 1] != '\n') pos--;
    return pos;
}
static int ed_line_end(Editor *e, int pos) {
    if (pos > e->len) pos = e->len;
    while (pos < e->len && e->buf[pos] != '\n') pos++;
    return pos;
}
static int ed_line_no(Editor *e, int pos) {
    int n = 0;
    for (int i = 0; i < pos && i < e->len; i++) if (e->buf[i] == '\n') n++;
    return n;
}
static int ed_line_offset(Editor *e, int line) {
    int n = 0, pos = 0;
    while (pos < e->len && n < line) { if (e->buf[pos] == '\n') n++; pos++; }
    return pos < e->len ? pos : e->len;
}
static void ed_set_status(Editor *e, int st) { e->status = st; e->status_at = now_ms(); }

static void ed_load(Editor *e, const char *path) {
    snprintf(e->path, sizeof(e->path), "%s", path);
    int isdir = 0; uint32_t sz = 0;
    if (kfs_stat(e->path, &isdir, &sz) == 0 && !isdir) {
        if (sz >= ED_MAX) sz = ED_MAX - 1;
        int n = kfs_read(e->path, e->buf, sz);
        if (n < 0) n = 0;
        e->len = n;
        ed_set_status(e, 0);
    } else {
        e->len = 0;
        ed_set_status(e, 0);
    }
    e->buf[e->len] = 0;
    e->cursor = e->len;
    e->scroll_line = 0;
    e->editing_path = 0;
}

static void ed_save(Editor *e) {
    if (!e->path[0]) { ed_set_status(e, 2); return; }
    if (kfs_write(e->path, e->buf, (uint32_t)e->len) == 0) ed_set_status(e, 1);
    else ed_set_status(e, 2);
}

static void ed_insert(Editor *e, char ch) {
    if (e->len >= ED_MAX - 1) { ed_set_status(e, 2); return; }
    memmove(e->buf + e->cursor + 1, e->buf + e->cursor, (size_t)(e->len - e->cursor));
    e->buf[e->cursor++] = ch;
    e->len++;
    e->buf[e->len] = 0;
    ed_set_status(e, 0);
}
static void ed_backspace(Editor *e) {
    if (e->cursor <= 0) return;
    memmove(e->buf + e->cursor - 1, e->buf + e->cursor, (size_t)(e->len - e->cursor));
    e->cursor--;
    e->len--;
    e->buf[e->len] = 0;
    ed_set_status(e, 0);
}
static void ed_delete(Editor *e) {
    if (e->cursor >= e->len) return;
    memmove(e->buf + e->cursor, e->buf + e->cursor + 1, (size_t)(e->len - e->cursor - 1));
    e->len--;
    e->buf[e->len] = 0;
    ed_set_status(e, 0);
}

static void *editor_create(void) {
    Editor *e = (Editor *)calloc(1, sizeof(Editor));
    e->buf = (char *)malloc(ED_MAX);
    if (!e->buf) { free(e); return NULL; }
    const char *home = getenv("HOME");
    char def[512];
    snprintf(def, sizeof(def), "%s/Documents/notes.txt", home ? home : "/home/airlink");
    ed_load(e, def);
    return e;
}
static void editor_destroy(void *st) {
    Editor *e = (Editor *)st;
    if (!e) return;
    free(e->buf);
    free(e);
}

static void ed_button(Cv *c, int *box, int x, int y, const char *label, int primary) {
    int bw = 74, bh = 28;
    box[0] = x; box[1] = y; box[2] = bw; box[3] = bh;
    int hov = hit(mouse_x, mouse_y, x, y, bw, bh);
    uint32_t bg = primary ? (hov ? C_ACCENT_HI : C_ACCENT) : (hov ? C_SURFACE3 : C_SURFACE2);
    rrect(c, (float)x, (float)y, (float)bw, (float)bh, 7, bg);
    if (!primary) rrect_line(c, x + 0.5f, y + 0.5f, bw - 1, bh - 1, 7, 1, rgba(255, 255, 255, 22));
    text_center(c, primary ? F_BOLD : F_SANS, 12, x + bw / 2, y + 8, C_TEXT, label);
}

static void editor_draw(void *st, Cv *c, int x, int y, int w, int h, int focused) {
    Editor *e = (Editor *)st;
    if (!e) return;
    rect(c, x, y, w, h, C_SURFACE);
    /* toolbar */
    int barh = 44;
    rect(c, x, y, w, barh, rgba(255, 255, 255, 7));
    rect(c, x, y + barh - 1, w, 1, rgba(255, 255, 255, 14));
    ed_button(c, e->btn_new, x + 12, y + 8, "New", 0);
    ed_button(c, e->btn_open, x + 92, y + 8, "Open", 0);
    ed_button(c, e->btn_save, x + 172, y + 8, "Save", 1);
    int px = x + 258, pw = w - 258 - 14;
    e->path_box[0] = px; e->path_box[1] = y + 8; e->path_box[2] = pw; e->path_box[3] = 28;
    rrect(c, (float)px, (float)y + 8, (float)pw, 28, 7, rgba(0, 0, 0, 70));
    rrect_line(c, px + 0.5f, y + 8.5f, (float)pw - 1, 27, 7, 1, e->editing_path ? C_ACCENT : rgba(255, 255, 255, 22));
    text_ell(c, F_MONO, 12, px + 10, y + 15, C_TEXT, e->path, pw - 20);

    /* text area */
    int status_h = 24;
    int ax = x + 1, ay = y + barh, aw = w - 2, ah = h - barh - status_h;
    e->area_x = ax + ED_PAD; e->area_y = ay + 10; e->area_w = aw - ED_PAD * 2; e->area_h = ah - 14;
    int cw = text_w(F_MONO, 14, "M"); if (cw <= 0) cw = 9;
    e->cw = cw; e->lh = ED_LH;
    int rows = e->area_h / ED_LH; if (rows < 1) rows = 1;
    e->rows = rows;

    int cur_line = ed_line_no(e, e->cursor);
    if (cur_line < e->scroll_line) e->scroll_line = cur_line;
    if (cur_line >= e->scroll_line + rows) e->scroll_line = cur_line - rows + 1;
    if (e->scroll_line < 0) e->scroll_line = 0;
    int maxline = ed_line_no(e, e->len);
    if (e->scroll_line > maxline) e->scroll_line = maxline;

    int pos = ed_line_offset(e, e->scroll_line);
    int line = e->scroll_line;
    for (int r = 0; r < rows && pos <= e->len; r++, line++) {
        int eol = pos;
        while (eol < e->len && e->buf[eol] != '\n') eol++;
        int ly = e->area_y + r * ED_LH;
        /* line number */
        char ln[16]; snprintf(ln, sizeof(ln), "%4d", line + 1);
        text_right(c, F_MONO, 11, e->area_x - 8, ly + 2, C_DIM, ln);
        int ncols = e->area_w / cw;
        int n = eol - pos;
        if (n > ncols) n = ncols;
        char tmp[256];
        if (n > (int)sizeof(tmp) - 1) n = (int)sizeof(tmp) - 1;
        for (int k = 0; k < n; k++) {
            char ch = e->buf[pos + k];
            tmp[k] = (ch == '\t') ? ' ' : ((ch >= 32) ? ch : ' ');
        }
        tmp[n] = 0;
        text(c, F_MONO, 14, e->area_x, ly, 0xFFE5E5EA, tmp);
        if (focused && e->cursor >= pos && e->cursor <= eol && !e->editing_path) {
            int col = e->cursor - pos;
            if (col <= ncols) {
                int cx = e->area_x + col * cw;
                if ((now_ms() % 1000) < 550) rect(c, cx, ly + 1, 2, ED_LH - 4, C_ACCENT_HI);
            }
        }
        pos = eol + 1;
    }

    /* status bar */
    int sy = y + h - status_h;
    rect(c, x, sy, w, status_h, rgba(255, 255, 255, 6));
    rect(c, x, sy, w, 1, rgba(255, 255, 255, 12));
    char info[128];
    int col = e->cursor - ed_line_start(e, e->cursor);
    snprintf(info, sizeof(info), "Ln %d, Col %d    %d bytes", cur_line + 1, col + 1, e->len);
    text(c, F_SANS, 11, x + 14, sy + 6, C_MUTED, info);
    if (e->status == 1 && now_ms() - e->status_at < 3000)
        text_right(c, F_BOLD, 11, x + w - 14, sy + 6, C_GREEN, "Saved");
    else if (e->status == 2 && now_ms() - e->status_at < 4000)
        text_right(c, F_BOLD, 11, x + w - 14, sy + 6, C_DANGER, "Save failed");
    else if (e->editing_path)
        text_right(c, F_SANS, 11, x + w - 14, sy + 6, C_ACCENT_HI, "Editing path - Enter to open");
}

static void editor_click(void *st, int mx, int my) {
    Editor *e = (Editor *)st;
    if (!e) return;
    if (hit(mx, my, e->btn_new[0], e->btn_new[1], e->btn_new[2], e->btn_new[3])) {
        e->len = 0; e->buf[0] = 0; e->cursor = 0; e->scroll_line = 0; e->editing_path = 0; ed_set_status(e, 0); return;
    }
    if (hit(mx, my, e->btn_open[0], e->btn_open[1], e->btn_open[2], e->btn_open[3])) {
        char dir[512]; snprintf(dir, sizeof(dir), "%s", e->path); ed_load(e, dir); return;
    }
    if (hit(mx, my, e->btn_save[0], e->btn_save[1], e->btn_save[2], e->btn_save[3])) { ed_save(e); return; }
    if (hit(mx, my, e->path_box[0], e->path_box[1], e->path_box[2], e->path_box[3])) { e->editing_path = 1; return; }
    if (mx >= e->area_x && my >= e->area_y && mx < e->area_x + e->area_w && my < e->area_y + e->area_h) {
        e->editing_path = 0;
        int r = (my - e->area_y) / ED_LH;
        int line = e->scroll_line + r;
        int lstart = ed_line_offset(e, line);
        int lend = ed_line_end(e, lstart);
        int col = (mx - e->area_x) / (e->cw > 0 ? e->cw : 9);
        int pos = lstart + col;
        if (pos > lend) pos = lend;
        if (pos > e->len) pos = e->len;
        e->cursor = pos;
    }
}

static void editor_key(void *st, KeyEv ev, int ctrl, int shift) {
    (void)shift;
    Editor *e = (Editor *)st;
    if (!e) return;
    if (e->editing_path) {
        if (ev.ch >= 32 && ev.ch < 127) {
            int l = (int)strlen(e->path);
            if (l < (int)sizeof(e->path) - 1) { e->path[l] = (char)ev.ch; e->path[l + 1] = 0; }
        } else if (ev.key == ALK_BACKSPACE) {
            int l = (int)strlen(e->path);
            if (l > 0) e->path[l - 1] = 0;
        } else if (ev.key == ALK_ENTER) {
            char dir[512]; snprintf(dir, sizeof(dir), "%s", e->path); ed_load(e, dir);
        } else if (ev.key == ALK_ESCAPE) {
            e->editing_path = 0;
        }
        return;
    }
    if (ctrl && (ev.ch == 's' || ev.ch == 'S')) { ed_save(e); return; }
    if (ev.ch >= 32 && ev.ch < 127) { ed_insert(e, (char)ev.ch); return; }
    switch (ev.key) {
    case ALK_ENTER: ed_insert(e, '\n'); break;
    case ALK_TAB: for (int i = 0; i < 4; i++) ed_insert(e, ' '); break;
    case ALK_BACKSPACE: ed_backspace(e); break;
    case ALK_DELETE: ed_delete(e); break;
    case ALK_LEFT: if (e->cursor > 0) e->cursor--; break;
    case ALK_RIGHT: if (e->cursor < e->len) e->cursor++; break;
    case ALK_UP: {
        int col = e->cursor - ed_line_start(e, e->cursor);
        int ls = ed_line_start(e, e->cursor);
        if (ls > 0) {
            int prev_end = ls - 1;
            int prev_start = ed_line_start(e, prev_end);
            int len = prev_end - prev_start;
            e->cursor = prev_start + (col > len ? len : col);
        }
        break;
    }
    case ALK_DOWN: {
        int col = e->cursor - ed_line_start(e, e->cursor);
        int le = ed_line_end(e, e->cursor);
        if (le < e->len) {
            int next_start = le + 1;
            int next_end = ed_line_end(e, next_start);
            int len = next_end - next_start;
            e->cursor = next_start + (col > len ? len : col);
        }
        break;
    }
    case ALK_HOME: e->cursor = ed_line_start(e, e->cursor); break;
    case ALK_END: e->cursor = ed_line_end(e, e->cursor); break;
    case ALK_PGUP: e->scroll_line -= e->rows; if (e->scroll_line < 0) e->scroll_line = 0; break;
    case ALK_PGDN: e->scroll_line += e->rows; break;
    default: break;
    }
}

static void editor_scroll(void *st, int delta) {
    Editor *e = (Editor *)st;
    e->scroll_line -= delta * 3;
    if (e->scroll_line < 0) e->scroll_line = 0;
}
static void editor_drag(void *st, int mx, int my, int down) { (void)st; (void)mx; (void)my; (void)down; }
static int editor_wants_exit(void *st) { (void)st; return 0; }

const AppDef app_editor = { editor_create, editor_destroy, editor_draw, editor_key,
                            editor_click, editor_scroll, editor_drag, editor_wants_exit };
