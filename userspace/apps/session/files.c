/* Airlink OS - Files app: Finder-style file browser with sidebar, create and delete */
#define _GNU_SOURCE
#include "session.h"
#include "util.h"
#include "widgets.h"
#include "kernel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>

#define MAXENT 300
#define SIDEBAR_W 164
#define NPLACES 7
typedef struct {
    char name[256];
    int isdir;
    unsigned long long size;
} FEnt;

typedef struct {
    char cwd[768];
    FEnt ents[MAXENT];
    int nents;
    int sel;
    int scroll;
    int view;           /* 1 = text viewer */
    char vname[256];
    char *vdata;
    int vlen;
    int vscroll;
    /* feedback message */
    char msg[160];
    long long msg_at;
    /* hit boxes, absolute screen coordinates, recorded during draw */
    int up_x, up_y, up_w, up_h;
    int back_x, back_y, back_w, back_h;
    int places[NPLACES][4];
    int btn_folder[4], btn_file[4], btn_delete[4];
    int list_x, list_y, list_w, row_h, vis_rows;
    long long last_click;
    int last_click_idx;
} Files;

static const char *place_names[NPLACES] = { "Home", "Documents", "Downloads", "Pictures", "Desktop", "Root", "Temporary" };
static int place_dir(const char *home, int i, char *out, size_t n) {
    if (i == 0) snprintf(out, n, "%s", home);
    else if (i == 1) snprintf(out, n, "%s/Documents", home);
    else if (i == 2) snprintf(out, n, "%s/Downloads", home);
    else if (i == 3) snprintf(out, n, "%s/Pictures", home);
    else if (i == 4) snprintf(out, n, "%s/Desktop", home);
    else if (i == 5) snprintf(out, n, "/");
    else snprintf(out, n, "/tmp");
    return 0;
}
static const char *home_dir(void) {
    const char *h = getenv("HOME");
    return h ? h : "/home/airlink";
}
static void files_msg(Files *f, const char *m) {
    snprintf(f->msg, sizeof(f->msg), "%s", m);
    f->msg_at = now_ms();
}

static int fcmp(const void *a, const void *b) {
    const FEnt *x = a, *y = b;
    if (x->isdir != y->isdir) return y->isdir - x->isdir;
    return strcasecmp(x->name, y->name);
}

static void files_load(Files *f) {
    f->nents = 0; f->scroll = 0;
    f->sel = 0;
    DIR *d = opendir(f->cwd);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) && f->nents < MAXENT) {
        if (de->d_name[0] == '.') continue;
        FEnt *e = &f->ents[f->nents];
        snprintf(e->name, sizeof(e->name), "%s", de->d_name);
        char p[1100]; snprintf(p, sizeof(p), "%s/%s", f->cwd, de->d_name);
        struct stat st;
        if (stat(p, &st) == 0) { e->isdir = S_ISDIR(st.st_mode); e->size = (unsigned long long)st.st_size; }
        else { e->isdir = 0; e->size = 0; }
        f->nents++;
    }
    closedir(d);
    if (f->nents > 1) qsort(f->ents, (size_t)f->nents, sizeof(FEnt), fcmp);
}

static void files_goto(Files *f, const char *path) {
    char norm[768];
    char comps[64][128]; int nc = 0;
    char base[1024]; snprintf(base, sizeof(base), "%s", path);
    char *save = NULL;
    for (char *c = strtok_r(base, "/", &save); c; c = strtok_r(NULL, "/", &save)) {
        if (!strcmp(c, ".") || !c[0]) continue;
        if (!strcmp(c, "..")) { if (nc > 0) nc--; continue; }
        if (nc < 64) snprintf(comps[nc++], 128, "%s", c);
    }
    norm[0] = 0;
    for (int i = 0; i < nc; i++) { strncat(norm, "/", sizeof(norm) - strlen(norm) - 1); strncat(norm, comps[i], sizeof(norm) - strlen(norm) - 1); }
    if (!norm[0]) snprintf(norm, sizeof(norm), "/");
    struct stat st;
    if (stat(norm, &st) != 0 || !S_ISDIR(st.st_mode)) { files_msg(f, "This folder does not exist."); return; }
    snprintf(f->cwd, sizeof(f->cwd), "%s", norm);
    f->view = 0;
    files_load(f);
}

static void files_open(Files *f, int idx) {
    if (idx < 0 || idx >= f->nents) return;
    FEnt *e = &f->ents[idx];
    char p[1100]; snprintf(p, sizeof(p), "%s/%s", f->cwd, e->name);
    if (e->isdir) { files_goto(f, p); return; }
    free(f->vdata); f->vdata = NULL; f->vlen = 0; f->vscroll = 0;
    snprintf(f->vname, sizeof(f->vname), "%s", e->name);
    int fd = open(p, O_RDONLY);
    if (fd < 0) { files_msg(f, "Cannot open this file."); return; }
    if (e->size > 512 * 1024) {
        f->vdata = strdup("(File is larger than 512 KB and cannot be shown.)");
        f->vlen = (int)strlen(f->vdata);
    } else {
        f->vdata = (char *)malloc((size_t)e->size + 1);
        ssize_t total = 0, r;
        while ((size_t)total < e->size && (r = read(fd, f->vdata + total, (size_t)e->size - (size_t)total)) > 0) total += r;
        f->vdata[total] = 0;
        f->vlen = (int)total;
        int bin = 0;
        for (int i = 0; i < f->vlen && i < 512; i++) if ((unsigned char)f->vdata[i] == 0) { bin = 1; break; }
        if (bin) {
            free(f->vdata);
            char msg[160];
            snprintf(msg, sizeof(msg), "(Binary file, %d bytes. It cannot be shown as text.)", f->vlen);
            f->vdata = strdup(msg); f->vlen = (int)strlen(f->vdata);
        }
    }
    close(fd);
    f->view = 1;
}

static int files_exists(const char *path) {
    int isdir = 0;
    return kfs_stat(path, &isdir, NULL) == 0;
}

static void files_new_folder(Files *f) {
    char name[256], full[1024];
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(name, sizeof(name), "New Folder");
        else snprintf(name, sizeof(name), "New Folder %d", i);
        snprintf(full, sizeof(full), "%s/%s", f->cwd, name);
        if (!files_exists(full)) break;
    }
    if (kfs_mkdir(full) != 0) { files_msg(f, "Cannot create folder here."); return; }
    files_load(f);
    for (int i = 0; i < f->nents; i++) if (!strcmp(f->ents[i].name, name)) { f->sel = i; break; }
    files_msg(f, "New folder created.");
}

static void files_new_file(Files *f) {
    char name[256], full[1024];
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(name, sizeof(name), "untitled.txt");
        else snprintf(name, sizeof(name), "untitled-%d.txt", i);
        snprintf(full, sizeof(full), "%s/%s", f->cwd, name);
        if (!files_exists(full)) break;
    }
    if (kfs_write(full, "", 0) != 0) { files_msg(f, "Cannot create file here."); return; }
    files_load(f);
    for (int i = 0; i < f->nents; i++) if (!strcmp(f->ents[i].name, name)) { f->sel = i; break; }
    files_msg(f, "New file created.");
}

static void files_delete(Files *f) {
    if (f->nents == 0 || f->sel < 0 || f->sel >= f->nents) { files_msg(f, "Select an item first."); return; }
    char name[256]; snprintf(name, sizeof(name), "%s", f->ents[f->sel].name);
    char full[1024]; snprintf(full, sizeof(full), "%s/%s", f->cwd, name);
    if (kfs_unlink(full) != 0) { files_msg(f, "Cannot delete this item. A folder may not be empty."); return; }
    int oldsel = f->sel;
    files_load(f);
    if (f->nents == 0) f->sel = 0;
    else if (oldsel >= f->nents) f->sel = f->nents - 1;
    else f->sel = oldsel;
    files_msg(f, "Item deleted.");
}

static void *files_create(void) {
    Files *f = (Files *)calloc(1, sizeof(Files));
    snprintf(f->cwd, sizeof(f->cwd), "%s", home_dir());
    files_load(f);
    return f;
}
static void files_destroy(void *st) { Files *f = (Files *)st; free(f->vdata); free(f); }

static void draw_folder(Cv *c, float x, float y, uint32_t col) {
    rrect(c, x, y, 20, 6, 2, col);
    rrect(c, x, y + 4, 20, 13, 3, col);
}
static void draw_file(Cv *c, float x, float y, uint32_t col) {
    rrect(c, x + 3, y + 1, 14, 18, 3, col);
    rrect(c, x + 6.5f, y + 6, 7, 1.6f, 0.8f, rgba(28, 28, 30, 220));
    rrect(c, x + 6.5f, y + 10, 7, 1.6f, 0.8f, rgba(28, 28, 30, 220));
}
static void tool_btn(Cv *c, int *box, int x, int y, int w, const char *label, int danger) {
    int bh = 28;
    box[0] = x; box[1] = y; box[2] = w; box[3] = bh;
    int hov = hit(mouse_x, mouse_y, x, y, w, bh);
    uint32_t bg = hov ? (danger ? rgba(255, 69, 58, 90) : C_SURFACE3) : C_SURFACE2;
    rrect(c, (float)x, (float)y, (float)w, (float)bh, 7, bg);
    rrect_line(c, x + 0.5f, y + 0.5f, (float)w - 1, (float)bh - 1, 7, 1, rgba(255, 255, 255, 20));
    text_center(c, F_SANS, 12, x + w / 2, y + 7, danger && hov ? C_TEXT : C_TEXT, label);
}

static void files_draw(void *st, Cv *c, int x, int y, int w, int h, int focused) {
    Files *f = (Files *)st;
    (void)focused;
    rect(c, x, y, w, h, C_SURFACE);
    int sw = SIDEBAR_W;
    if (w < 500) sw = 132;
    rect(c, x, y, sw, h, rgba(255, 255, 255, 9));
    rect(c, x + sw, y, 1, h, rgba(255, 255, 255, 18));

    /* sidebar places */
    int pi = 0;
    text(c, F_BOLD, 11, x + 16, y + 14, C_DIM, "FAVORITES");
    int py = y + 36;
    char home[512]; snprintf(home, sizeof(home), "%s", home_dir());
    for (int i = 0; i < NPLACES; i++) {
        char path[768];
        place_dir(home, i, path, sizeof(path));
        int active = !strcmp(f->cwd, path);
        int hov = hit(mouse_x, mouse_y, x + 8, py, sw - 16, 32);
        if (active) rrect(c, (float)(x + 8), (float)py, (float)(sw - 16), 32, 8, rgba(10, 132, 255, 70));
        else if (hov) rrect(c, (float)(x + 8), (float)py, (float)(sw - 16), 32, 8, rgba(255, 255, 255, 12));
        uint32_t col = active ? C_TEXT : rgba(245, 245, 247, 215);
        /* small icon */
        if (i == 5) {
            circle(c, (float)(x + 25), (float)(py + 16), 6.0f, rgba(255, 255, 255, 90));
        } else if (i == 6) {
            rrect_line(c, (float)(x + 19), (float)(py + 11), 12, 10, 2, 1.6f, rgba(255, 255, 255, 150));
        } else {
            draw_folder(c, (float)(x + 16), (float)(py + 8), i == 0 ? 0xFF5AC8FA : 0xFF8AB4F8);
        }
        text_ell(c, F_SANS, 13, x + 38, py + 8, col, place_names[i], sw - 48);
        f->places[pi][0] = x + 8; f->places[pi][1] = py; f->places[pi][2] = sw - 16; f->places[pi][3] = 32;
        pi++;
        py += 35;
    }

    int cx = x + sw + 1, cw = w - sw - 1;
    int barh = 44;
    rect(c, cx, y, cw, barh, rgba(255, 255, 255, 6));
    rect(c, cx, y + barh - 1, cw, 1, rgba(255, 255, 255, 14));

    if (!f->view) {
        int by = y + 8;
        int bx = cx + 10;
        tool_btn(c, f->btn_folder, bx, by, 92, "New Folder", 0); bx += 100;
        tool_btn(c, f->btn_file, bx, by, 80, "New File", 0); bx += 88;
        tool_btn(c, f->btn_delete, bx, by, 62, "Delete", 1); bx += 74;
        int pathw = cx + cw - bx - 12;
        if (pathw > 40) {
            /* Up chevron */
            int ub = 24;
            f->up_x = bx; f->up_y = by; f->up_w = ub; f->up_h = 28;
            int uh = hit(mouse_x, mouse_y, bx, by, ub, 28);
            if (uh) rrect(c, (float)bx, (float)by, (float)ub, 28, 7, rgba(255, 255, 255, 16));
            poly(c, (const float[]){ (float)bx + 14, (float)by + 7, (float)bx + 21, (float)by + 14, (float)bx + 14, (float)by + 21 }, 3, rgba(245, 245, 247, 190));
            text_ell(c, F_SANS, 13, bx + 28, by + 7, C_MUTED, f->cwd, pathw - 28);
        } else {
            f->up_x = f->up_y = f->up_w = f->up_h = 0;
        }

        int ly = y + barh + 6;
        int rowh = 32;
        int status_h = 24;
        int vis = (h - barh - 6 - status_h) / rowh;
        if (vis < 1) vis = 1;
        int lx = cx + 8;
        int lw = cw - 16;
        f->list_x = lx; f->list_y = ly; f->list_w = lw; f->row_h = rowh; f->vis_rows = vis;
        if (f->sel < f->scroll) f->scroll = f->sel;
        if (f->sel >= f->scroll + vis) f->scroll = f->sel - vis + 1;
        if (f->scroll < 0) f->scroll = 0;
        if (f->nents == 0) f->scroll = 0;

        for (int r = 0; r < vis; r++) {
            int idx = f->scroll + r;
            if (idx >= f->nents) break;
            FEnt *e = &f->ents[idx];
            int ry = ly + r * rowh;
            int hover = hit(mouse_x, mouse_y, lx, ry, lw, rowh - 2);
            if (idx == f->sel) rrect(c, (float)lx, (float)ry, (float)lw, (float)(rowh - 2), 8, rgba(10, 132, 255, 70));
            else if (hover) rrect(c, (float)lx, (float)ry, (float)lw, (float)(rowh - 2), 8, rgba(255, 255, 255, 10));
            if (e->isdir) draw_folder(c, (float)(lx + 12), (float)(ry + 6), 0xFF5AC8FA);
            else draw_file(c, (float)(lx + 12), (float)(ry + 4), 0xFFB8B8C0);
            text_ell(c, F_SANS, 14, lx + 42, ry + 8, e->isdir ? C_TEXT : rgba(245, 245, 247, 225), e->name, lw - 42 - 90);
            if (!e->isdir) {
                char sz[32]; human_size(sz, sizeof(sz), e->size);
                text_right(c, F_SANS, 12, lx + lw - 12, ry + 10, C_DIM, sz);
            } else {
                text_right(c, F_SANS, 12, lx + lw - 12, ry + 10, C_DIM, "folder");
            }
        }
        if (f->nents == 0) text_center(c, F_SANS, 14, cx + cw / 2, y + h / 2 - 10, C_DIM, "This folder is empty");
        if (f->nents > vis) {
            int track = h - barh - 10;
            int th = track * vis / f->nents; if (th < 24) th = 24;
            int ty2 = y + barh + 5 + (track - th) * f->scroll / (f->nents - vis > 0 ? f->nents - vis : 1);
            rrect(c, (float)(x + w - 7), (float)ty2, 3, (float)th, 1.5f, rgba(255, 255, 255, 40));
        }
        /* status bar */
        int sy = y + h - status_h;
        rect(c, cx, sy, cw, status_h, rgba(255, 255, 255, 5));
        rect(c, cx, sy, cw, 1, rgba(255, 255, 255, 12));
        if (f->msg[0] && now_ms() - f->msg_at < 3500) {
            text_ell(c, F_SANS, 11, lx + 4, sy + 6, C_ACCENT_HI, f->msg, lw - 8);
        } else {
            char st[128];
            snprintf(st, sizeof(st), "%d items    Double-click to open, or select and press Enter", f->nents);
            text_ell(c, F_SANS, 11, lx + 4, sy + 6, C_DIM, st, lw - 8);
        }
    } else {
        /* viewer */
        int bw = 62, bh = 28, bx = cx + 12, byy = y + 8;
        f->back_x = bx; f->back_y = byy; f->back_w = bw; f->back_h = bh;
        int hov = hit(mouse_x, mouse_y, bx, byy, bw, bh);
        rrect(c, (float)bx, (float)byy, (float)bw, (float)bh, 7, hov ? C_SURFACE3 : C_SURFACE2);
        text_center(c, F_SANS, 12, bx + bw / 2, byy + 7, C_TEXT, "Back");
        text_ell(c, F_BOLD, 14, bx + bw + 14, byy + 5, C_TEXT, f->vname, cw - bw - 36);
        int chw = text_w(F_MONO, 13, "M"); if (chw <= 0) chw = 8;
        int lh = 18;
        int cols = (cw - 24) / chw;
        int rows = (h - barh - 16) / lh;
        if (rows < 1) rows = 1;
        int total = 1;
        for (int i = 0; i < f->vlen; i++) if (f->vdata[i] == '\n') total++;
        int maxs = total - rows; if (maxs < 0) maxs = 0;
        if (f->vscroll > maxs) f->vscroll = maxs;
        if (f->vscroll < 0) f->vscroll = 0;
        int line_no = 0, start = 0;
        for (int i = 0; i < f->vlen && line_no < f->vscroll; i++) if (f->vdata[i] == '\n') { line_no++; start = i + 1; }
        int pos = start;
        rect(c, cx, y + barh, cw, h - barh, 0xFF18181A);
        for (int r = 0; r < rows && pos < f->vlen; r++) {
            int eol = pos;
            while (eol < f->vlen && f->vdata[eol] != '\n') eol++;
            int n = eol - pos; if (n > cols) n = cols;
            char tmp[512];
            if (n > (int)sizeof(tmp) - 1) n = (int)sizeof(tmp) - 1;
            for (int k = 0; k < n; k++) { char ch = f->vdata[pos + k]; tmp[k] = (ch == '\t') ? ' ' : ((ch >= 32) ? ch : ' '); }
            tmp[n] = 0;
            text(c, F_MONO, 13, cx + 14, y + barh + 8 + r * lh, 0xFFE5E5EA, tmp);
            pos = eol + 1;
        }
        if (total > rows) {
            char sb[64]; snprintf(sb, sizeof(sb), "%d%%", (int)((long)f->vscroll * 100 / (total - rows)));
            text_right(c, F_SANS, 12, x + w - 16, y + barh + 8, C_DIM, sb);
        }
    }
}

static void files_click(void *st, int mx, int my) {
    Files *f = (Files *)st;
    if (f->view) {
        if (hit(mx, my, f->back_x, f->back_y, f->back_w, f->back_h)) { f->view = 0; f->vscroll = 0; }
        return;
    }
    char home[512]; snprintf(home, sizeof(home), "%s", home_dir());
    for (int i = 0; i < NPLACES; i++) {
        if (hit(mx, my, f->places[i][0], f->places[i][1], f->places[i][2], f->places[i][3])) {
            char path[768];
            place_dir(home, i, path, sizeof(path));
            files_goto(f, path);
            return;
        }
    }
    if (hit(mx, my, f->btn_folder[0], f->btn_folder[1], f->btn_folder[2], f->btn_folder[3])) { files_new_folder(f); return; }
    if (hit(mx, my, f->btn_file[0], f->btn_file[1], f->btn_file[2], f->btn_file[3])) { files_new_file(f); return; }
    if (hit(mx, my, f->btn_delete[0], f->btn_delete[1], f->btn_delete[2], f->btn_delete[3])) { files_delete(f); return; }
    if (f->up_w > 0 && hit(mx, my, f->up_x, f->up_y, f->up_w, f->up_h)) {
        char up[800]; snprintf(up, sizeof(up), "%s/..", f->cwd);
        files_goto(f, up);
        return;
    }
    if (mx >= f->list_x && mx < f->list_x + f->list_w && my >= f->list_y) {
        int r = (my - f->list_y) / f->row_h;
        if (r >= 0 && r < f->vis_rows) {
            int idx = f->scroll + r;
            if (idx < f->nents) {
                long long t = now_ms();
                if (idx == f->last_click_idx && t - f->last_click < 450) {
                    f->last_click = 0;
                    f->last_click_idx = -1;
                    files_open(f, idx);
                } else {
                    f->sel = idx;
                    f->last_click = t;
                    f->last_click_idx = idx;
                }
            }
        }
    }
}

static void files_scroll(void *st, int delta) {
    Files *f = (Files *)st;
    if (!f->view) { f->sel -= delta * 3; if (f->sel < 0) f->sel = 0; if (f->sel >= f->nents) f->sel = f->nents ? f->nents - 1 : 0; }
    else { f->vscroll -= delta * 3; if (f->vscroll < 0) f->vscroll = 0; }
}

static void files_key(void *st, KeyEv e, int ctrl, int shift) {
    (void)shift;
    Files *f = (Files *)st;
    if (f->view) {
        if (e.key == ALK_ESCAPE || e.key == ALK_BACKSPACE) { f->view = 0; f->vscroll = 0; }
        else if (e.key == ALK_UP) f->vscroll -= 1;
        else if (e.key == ALK_DOWN) f->vscroll += 1;
        else if (e.key == ALK_PGUP) f->vscroll -= 12;
        else if (e.key == ALK_PGDN) f->vscroll += 12;
        return;
    }
    if (ctrl && (e.ch == 'n' || e.ch == 'N')) { files_new_folder(f); return; }
    if (e.key == ALK_UP) { if (f->sel > 0) f->sel--; }
    else if (e.key == ALK_DOWN) { if (f->sel < f->nents - 1) f->sel++; }
    else if (e.key == ALK_ENTER) files_open(f, f->sel);
    else if (e.key == ALK_DELETE) files_delete(f);
    else if (e.key == ALK_BACKSPACE || e.key == ALK_ESCAPE) { char up[800]; snprintf(up, sizeof(up), "%s/..", f->cwd); files_goto(f, up); }
}

static void files_drag(void *st, int mx, int my, int down) { (void)st; (void)mx; (void)my; (void)down; }
static int files_wants_exit(void *st) { (void)st; return 0; }

const AppDef app_files = { files_create, files_destroy, files_draw, files_key, files_click, files_scroll, files_drag, files_wants_exit };
