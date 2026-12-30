/* Airlink OS - Files app: browse the filesystem, view text files */
#define _GNU_SOURCE
#include "session.h"
#include "util.h"
#include "widgets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>

#define MAXENT 300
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
    /* hit boxes, content relative, recorded during draw */
    int up_x, up_y, up_w, up_h;
    int back_x, back_y, back_w, back_h;
    int list_y, row_h, vis_rows;
} Files;

static int fcmp(const void *a, const void *b) {
    const FEnt *x = a, *y = b;
    if (x->isdir != y->isdir) return y->isdir - x->isdir;
    return strcasecmp(x->name, y->name);
}

static void files_load(Files *f) {
    f->nents = 0; f->sel = 0; f->scroll = 0;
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
    qsort(f->ents, (size_t)f->nents, sizeof(FEnt), fcmp);
}

static void files_goto(Files *f, const char *path) {
    char norm[768];
    /* normalize simple relative/.. paths */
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
    if (stat(norm, &st) != 0 || !S_ISDIR(st.st_mode)) return;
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
    if (fd < 0) return;
    if (e->size > 512 * 1024) {
        f->vdata = strdup("(File is larger than 512 KB and cannot be shown.)");
        f->vlen = (int)strlen(f->vdata);
    } else {
        f->vdata = (char *)malloc((size_t)e->size + 1);
        ssize_t total = 0, r;
        while ((size_t)total < e->size && (r = read(fd, f->vdata + total, (size_t)e->size - (size_t)total)) > 0) total += r;
        f->vdata[total] = 0;
        f->vlen = (int)total;
        /* binary sniff */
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

static void *files_create(void) {
    Files *f = (Files *)calloc(1, sizeof(Files));
    const char *home = getenv("HOME");
    snprintf(f->cwd, sizeof(f->cwd), "%s", home ? home : "/");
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
    rrect_line(c, x + 7.5f, y + 6, 9, 0, 0, 1.6f, rgba(12, 12, 18, 220));
    rrect_line(c, x + 6.5f, y + 10, 11, 0, 0, 1.6f, rgba(12, 12, 18, 220));
}

static void files_draw(void *st, Cv *c, int x, int y, int w, int h, int focused) {
    Files *f = (Files *)st;
    (void)focused;
    rect(c, x, y, w, h, C_SURFACE);
    int barh = 48;
    rect(c, x, y, w, barh, rgba(255, 255, 255, 6));
    rect(c, x, y + barh - 1, w, 1, rgba(255, 255, 255, 14));

    if (!f->view) {
        /* Up button */
        int bw = 62, bh = 30, bx = x + 14, by = y + 9;
        f->up_x = bx; f->up_y = by; f->up_w = bw; f->up_h = bh;
        int hov = hit(mouse_x, mouse_y, bx, by, bw, bh);
        rrect(c, (float)bx, (float)by, (float)bw, (float)bh, 8, hov ? C_SURFACE3 : C_SURFACE2);
        /* up arrow */
        ic_arc(c, (float)bx + 18, (float)by + 16, 6.0f, -M_PI * 0.95f, -M_PI * 0.05f, 2.2f, C_TEXT);
        poly(c, (const float[]){ (float)bx + 10.5f, (float)by + 14, (float)bx + 18, (float)by + 7.5f, (float)bx + 25.5f, (float)by + 14 }, 3, C_TEXT);
        text(c, F_SANS, 13, bx + 34, by + 7, C_TEXT, "Up");
        /* path */
        int px = x + 90;
        text_ell(c, F_SANS, 14, px, y + 15, C_TEXT, f->cwd, w - 90 - 20);
        /* list */
        int ly = y + barh + 6;
        int rowh = 34;
        int vis = (h - barh - 12) / rowh;
        if (vis < 1) vis = 1;
        f->list_y = ly; f->row_h = rowh; f->vis_rows = vis;
        if (f->sel < f->scroll) f->scroll = f->sel;
        if (f->sel >= f->scroll + vis) f->scroll = f->sel - vis + 1;
        if (f->scroll < 0) f->scroll = 0;
        for (int r = 0; r < vis; r++) {
            int idx = f->scroll + r;
            if (idx >= f->nents) break;
            FEnt *e = &f->ents[idx];
            int ry = ly + r * rowh;
            int hover = hit(mouse_x, mouse_y, x + 8, ry, w - 16, rowh - 2);
            if (idx == f->sel) rrect(c, (float)(x + 8), (float)ry, (float)(w - 16), (float)(rowh - 2), 8, rgba(123, 108, 255, 46));
            else if (hover) rrect(c, (float)(x + 8), (float)ry, (float)(w - 16), (float)(rowh - 2), 8, rgba(255, 255, 255, 10));
            if (e->isdir) draw_folder(c, (float)(x + 20), (float)(ry + 7), 0xFFB9AFFF);
            else draw_file(c, (float)(x + 20), (float)(ry + 5), 0xFF9B99A8);
            text_ell(c, F_SANS, 14, x + 50, ry + 9, e->isdir ? C_TEXT : 0xFFD6D4E2, e->name, w - 50 - 110);
            if (!e->isdir) {
                char sz[32]; human_size(sz, sizeof(sz), e->size);
                text_right(c, F_SANS, 12, x + w - 22, ry + 11, C_DIM, sz);
            } else {
                text_right(c, F_SANS, 12, x + w - 22, ry + 11, C_DIM, "folder");
            }
        }
        if (f->nents == 0) text_center(c, F_SANS, 14, x + w / 2, y + h / 2 - 10, C_DIM, "This folder is empty");
        /* scrollbar */
        if (f->nents > vis) {
            int track = h - barh - 20;
            int th = track * vis / f->nents; if (th < 24) th = 24;
            int ty2 = y + barh + 10 + (track - th) * f->scroll / (f->nents - vis > 0 ? f->nents - vis : 1);
            rrect(c, (float)(x + w - 7), (float)ty2, 3, (float)th, 1.5f, rgba(255, 255, 255, 40));
        }
    } else {
        /* viewer */
        int bw = 74, bh = 30, bx = x + 14, by = y + 9;
        f->back_x = bx; f->back_y = by; f->back_w = bw; f->back_h = bh;
        int hov = hit(mouse_x, mouse_y, bx, by, bw, bh);
        rrect(c, (float)bx, (float)by, (float)bw, (float)bh, 8, hov ? C_SURFACE3 : C_SURFACE2);
        text(c, F_SANS, 13, bx + 14, by + 7, C_TEXT, "Back");
        text_ell(c, F_BOLD, 14, x + 102, y + 15, C_TEXT, f->vname, w - 102 - 20);
        int cw = text_w(F_MONO, 13, "M"); if (cw <= 0) cw = 8;
        int lh = 18;
        int cols = (w - 32) / cw;
        int rows = (h - barh - 16) / lh;
        if (rows < 1) rows = 1;
        /* count lines */
        int total = 1;
        for (int i = 0; i < f->vlen; i++) if (f->vdata[i] == '\n') total++;
        int maxs = total - rows; if (maxs < 0) maxs = 0;
        if (f->vscroll > maxs) f->vscroll = maxs;
        if (f->vscroll < 0) f->vscroll = 0;
        int line_no = 0, li = 0, start = 0;
        /* find char offset of first visible line */
        for (int i = 0; i < f->vlen && line_no < f->vscroll; i++) if (f->vdata[i] == '\n') { line_no++; start = i + 1; }
        int pos = start;
        for (int r = 0; r < rows && pos < f->vlen; r++) {
            int eol = pos;
            while (eol < f->vlen && f->vdata[eol] != '\n') eol++;
            int n = eol - pos; if (n > cols) n = cols;
            char tmp[512];
            if (n > (int)sizeof(tmp) - 1) n = sizeof(tmp) - 1;
            for (int k = 0; k < n; k++) { char ch = f->vdata[pos + k]; tmp[k] = (ch == '\t') ? ' ' : ((ch >= 32 || ch == '\n') ? ch : ' '); }
            tmp[n] = 0;
            text(c, F_MONO, 13, x + 16, y + barh + 8 + r * lh, 0xFFD6D4E2, tmp);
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
    if (!f->view) {
        if (hit(mx, my, f->up_x, f->up_y, f->up_w, f->up_h)) {
            char up[800]; snprintf(up, sizeof(up), "%s/..", f->cwd);
            files_goto(f, up);
            return;
        }
        if (mx >= 0 && my >= f->list_y) {
            int r = (my - f->list_y) / f->row_h;
            if (r >= 0 && r < f->vis_rows) {
                int idx = f->scroll + r;
                if (idx < f->nents) { f->sel = idx; files_open(f, idx); }
            }
        }
    } else {
        if (hit(mx, my, f->back_x, f->back_y, f->back_w, f->back_h)) { f->view = 0; f->vscroll = 0; }
    }
}

static void files_scroll(void *st, int delta) {
    Files *f = (Files *)st;
    if (!f->view) { f->sel -= delta * 3; if (f->sel < 0) f->sel = 0; if (f->sel >= f->nents) f->sel = f->nents ? f->nents - 1 : 0; }
    else { f->vscroll -= delta * 3; if (f->vscroll < 0) f->vscroll = 0; }
}

static void files_key(void *st, KeyEv e, int ctrl, int shift) {
    (void)ctrl; (void)shift;
    Files *f = (Files *)st;
    if (f->view) {
        if (e.key == ALK_ESCAPE || e.key == ALK_BACKSPACE) { f->view = 0; f->vscroll = 0; }
        else if (e.key == ALK_UP) f->vscroll -= 1;
        else if (e.key == ALK_DOWN) f->vscroll += 1;
        else if (e.key == ALK_PGUP) f->vscroll -= 12;
        else if (e.key == ALK_PGDN) f->vscroll += 12;
        return;
    }
    if (e.key == ALK_UP) { if (f->sel > 0) f->sel--; }
    else if (e.key == ALK_DOWN) { if (f->sel < f->nents - 1) f->sel++; }
    else if (e.key == ALK_ENTER) files_open(f, f->sel);
    else if (e.key == ALK_BACKSPACE || e.key == ALK_ESCAPE) { char up[800]; snprintf(up, sizeof(up), "%s/..", f->cwd); files_goto(f, up); }
}

static void files_drag(void *st, int mx, int my, int down) { (void)st; (void)mx; (void)my; (void)down; }
static int files_wants_exit(void *st) { (void)st; return 0; }

const AppDef app_files = { files_create, files_destroy, files_draw, files_key, files_click, files_scroll, files_drag, files_wants_exit };
