/* Airlink OS - ramfs: read-only image from the boot module, plus writable nodes in RAM. */
#include "kernel.h"

typedef struct Node {
    char name[64];
    int isdir;
    uint8_t *data;        /* NULL for dirs */
    uint32_t size;
    int owned;            /* data allocated by kmalloc (writable) */
    struct Node *parent, *child, *sibling;
} Node;

static Node *root = NULL;

/* ---------------- image format ---------------- */
#define AIMG_MAGIC "AIRLINK1"
typedef struct __attribute__((packed)) {
    char magic[8];
    uint32_t version;
    uint32_t count;
} AImgHdr;
typedef struct __attribute__((packed)) {
    char path[96];
    uint32_t offset, size, isdir;
} AImgEnt;

static Node *node_new(const char *name, int isdir) {
    Node *n = (Node *)kzalloc(sizeof(Node));
    if (!n) panic("out of memory (fs)");
    snprintf(n->name, sizeof(n->name), "%s", name);
    n->isdir = isdir;
    return n;
}
static Node *node_find_child(Node *dir, const char *name) {
    for (Node *c = dir->child; c; c = c->sibling) if (!strcmp(c->name, name)) return c;
    return NULL;
}
static Node *node_add(Node *dir, const char *name, int isdir) {
    Node *n = node_new(name, isdir);
    n->parent = dir;
    if (!dir->child) dir->child = n;
    else { Node *c = dir->child; while (c->sibling) c = c->sibling; c->sibling = n; }
    return n;
}

static Node *find_path(const char *path) {
    if (!root) return NULL;
    Node *cur = root;
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    char *save = NULL;
    for (char *c = strtok_r(tmp, "/", &save); c && cur; c = strtok_r(NULL, "/", &save)) {
        if (!strcmp(c, ".")) continue;
        if (!strcmp(c, "..")) { if (cur->parent) cur = cur->parent; continue; }
        if (!cur->isdir) return NULL;
        cur = node_find_child(cur, c);
    }
    return cur;
}
/* create directories along a path; returns the final node (created as dir) */
static Node *mkpath(const char *path) {
    Node *cur = root;
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    char *save = NULL;
    for (char *c = strtok_r(tmp, "/", &save); c; c = strtok_r(NULL, "/", &save)) {
        if (!*c) continue;
        Node *n = node_find_child(cur, c);
        if (!n) n = node_add(cur, c, 1);
        cur = n;
    }
    return cur;
}

int kfs_init(const void *img, uint32_t size) {
    root = node_new("", 1);
    const uint8_t *p = (const uint8_t *)img;
    if (size < sizeof(AImgHdr) || memcmp(p, AIMG_MAGIC, 8)) {
        /* no valid image: create an empty base tree */
        mkpath("home/airlink/Documents"); mkpath("home/airlink/Downloads"); mkpath("etc/airlink");
        mkpath("usr/share/airlink/fonts"); mkpath("usr/share/airlink/icons"); mkpath("tmp");
        return -1;
    }
    AImgHdr h;
    memcpy(&h, p, sizeof(h));
    uint32_t off = sizeof(AImgHdr);
    uint32_t data_base = (uint32_t)sizeof(AImgHdr) + h.count * (uint32_t)sizeof(AImgEnt);
    for (uint32_t i = 0; i < h.count && off + sizeof(AImgEnt) <= size; i++) {
        AImgEnt e;
        memcpy(&e, p + off, sizeof(e));
        off += sizeof(AImgEnt);
        if (!e.path[0]) continue;
        /* split path into directory + leaf */
        char path[97];
        memcpy(path, e.path, 96); path[96] = 0;
        char *slash = strrchr(path, '/');
        Node *dir;
        const char *leaf;
        if (slash) { *slash = 0; leaf = slash + 1; dir = mkpath(path); }
        else { dir = root; leaf = path; }
        if (!*leaf) continue;
        Node *n = node_find_child(dir, leaf);
        if (e.isdir) {
            if (!n) n = node_add(dir, leaf, 1);
            else n->isdir = 1;
        } else {
            if (!n) n = node_add(dir, leaf, 0);
            n->isdir = 0;
            n->data = (uint8_t *)(p + data_base + e.offset);
            n->size = e.size;
            n->owned = 0;
        }
    }
    mkpath("home/airlink/Documents"); mkpath("home/airlink/Downloads"); mkpath("etc/airlink");
    mkpath("usr/share/airlink/fonts"); mkpath("usr/share/airlink/icons"); mkpath("tmp");
    return 0;
}

void kfs_normalize(const char *cwd, const char *arg, char *out, int n) {
    char base[512];
    if (arg[0] == '/') snprintf(base, sizeof(base), "%s", arg);
    else if (!arg[0]) snprintf(base, sizeof(base), "%s", cwd);
    else snprintf(base, sizeof(base), "%s/%s", cwd, arg);
    char comps[48][64]; int nc = 0;
    char *save = NULL;
    for (char *c = strtok_r(base, "/", &save); c; c = strtok_r(NULL, "/", &save)) {
        if (!strcmp(c, ".") || !c[0]) continue;
        if (!strcmp(c, "..")) { if (nc > 0) nc--; continue; }
        if (nc < 48) snprintf(comps[nc++], 64, "%s", c);
    }
    if (nc == 0) { snprintf(out, (size_t)n, "/"); return; }
    out[0] = 0;
    for (int i = 0; i < nc; i++) {
        strncat(out, "/", (size_t)n - strlen(out) - 1);
        strncat(out, comps[i], (size_t)n - strlen(out) - 1);
    }
}
void kfs_default_cwd(char *out, int n) {
    if (find_path("/home/airlink")) snprintf(out, (size_t)n, "/home/airlink");
    else snprintf(out, (size_t)n, "/");
}

int kfs_list(const char *path, KDirEnt *out, int max) {
    Node *d = find_path(path);
    if (!d || !d->isdir) return -1;
    int n = 0;
    for (Node *c = d->child; c && n < max; c = c->sibling) {
        /* skip hidden files (dotfiles) */
        if (c->name[0] == '.') continue;
        snprintf(out[n].name, sizeof(out[n].name), "%s", c->name);
        out[n].isdir = c->isdir;
        out[n].size = c->size;
        n++;
    }
    return n;
}

int kfs_read(const char *path, void *buf, uint32_t max) {
    Node *n = find_path(path);
    if (!n || n->isdir) return -1;
    uint32_t len = n->size < max ? n->size : max;
    if (n->data) memcpy(buf, n->data, len);
    return (int)len;
}

uint8_t *kfs_map(const char *path, uint32_t *size) {
    Node *n = find_path(path);
    if (!n || n->isdir) return NULL;
    if (size) *size = n->size;
    return n->data;
}

int kfs_write(const char *path, const void *data, uint32_t len) {
    char norm[512];
    kfs_normalize("/", path, norm, sizeof(norm));
    Node *n = find_path(norm);
    if (!n) {
        char tmp[512]; snprintf(tmp, sizeof(tmp), "%s", norm);
        char *slash = strrchr(tmp, '/');
        Node *dir = root; const char *leaf = tmp;
        if (slash) { *slash = 0; leaf = slash + 1; char pc[512]; snprintf(pc, sizeof(pc), "%s", tmp); mkpath(pc); dir = slash == tmp ? root : find_path(tmp); }
        if (!dir || !dir->isdir || !*leaf) return -1;
        n = node_add(dir, leaf, 0);
    }
    if (n->isdir) return -1;
    uint8_t *buf = (uint8_t *)kmalloc(len ? len : 1);
    if (!buf) return -1;
    memcpy(buf, data, len);
    if (n->owned) kfree(n->data);
    n->data = buf; n->size = len; n->owned = 1;
    if (diskfs_is_mounted()) diskfs_write_file(norm, data, len);
    return 0;
}

int kfs_mkdir(const char *path) {
    char norm[512];
    kfs_normalize("/", path, norm, sizeof(norm));
    Node *n = find_path(norm);
    if (n) return n->isdir ? 0 : -1;
    char tmp[512]; snprintf(tmp, sizeof(tmp), "%s", norm);
    char *slash = strrchr(tmp, '/');
    Node *dir = root; const char *leaf = tmp;
    if (slash) { *slash = 0; leaf = slash + 1; char pc[512]; snprintf(pc, sizeof(pc), "%s", tmp); mkpath(pc); dir = slash == tmp ? root : find_path(tmp); }
    if (!dir || !dir->isdir) return -1;
    node_add(dir, leaf, 1);
    /* persist directory by writing a hidden marker file */
    if (diskfs_is_mounted()) {
        char marker[512]; snprintf(marker, sizeof(marker), "%s/.dir", norm);
        kfs_write(marker, "", 0);
    }
    return 0;
}

int kfs_unlink(const char *path) {
    Node *n = find_path(path);
    if (!n || !n->parent) return -1;
    if (n->isdir && n->child) return -1;
    Node *p = n->parent;
    if (p->child == n) p->child = n->sibling;
    else {
        Node *c = p->child;
        while (c && c->sibling != n) c = c->sibling;
        if (c) c->sibling = n->sibling;
    }
    if (n->owned) kfree(n->data);
    if (diskfs_is_mounted()) {
        diskfs_delete_file(path);
        /* also delete directory marker if it's a dir */
        if (n->isdir) {
            char marker[512]; snprintf(marker, sizeof(marker), "%s/.dir", path);
            diskfs_delete_file(marker);
        }
    }
    kfree(n);
    return 0;
}

int kfs_stat(const char *path, int *isdir, uint32_t *size) {
    Node *n = find_path(path);
    if (!n) return -1;
    if (isdir) *isdir = n->isdir;
    if (size) *size = n->size;
    return 0;
}
int kfs_exists(const char *path) { return find_path(path) != NULL; }

static void _diskfs_load_cb(const char *name, uint32_t size) {
    /* read file data from disk */
    uint8_t *buf = (uint8_t *)kmalloc(size ? size : 1);
    if (!buf) return;
    uint32_t got = 0;
    if (diskfs_read_file(name, buf, size, &got) == 0) {
        kfs_write(name, buf, size);
    }
    kfree(buf);
}
void kfs_load_from_disk(void) {
    if (!diskfs_is_mounted()) return;
    diskfs_enumerate(_diskfs_load_cb);
}
