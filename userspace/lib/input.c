/* Airlink OS - input library: PS/2 keyboard/mouse events translated into the UI input state.
 * Includes selectable keyboard layouts and an auto-detect helper.
 */
#include "input.h"
#include "airlink_posix.h"
#include "util.h"
#include <string.h>

int mouse_x = 0, mouse_y = 0, mouse_down = 0, mouse_pressed = 0, mouse_released = 0, mouse_wheel = 0;
int shift_down = 0, ctrl_down = 0, alt_down = 0;

#define MAXKEYS 128
typedef struct { int key, ch, raw; } KeyItem;
static KeyItem keyq[MAXKEYS];
static int kq_head = 0, kq_tail = 0;
static int screen_w = 1024, screen_h = 768;
static int pending_pressed = 0, pending_released = 0, pending_wheel = 0, pending_events = 0;

static void push_key(int key, int ch, int raw) {
    int next = (kq_tail + 1) % MAXKEYS;
    if (next == kq_head) return;
    keyq[kq_tail].key = key; keyq[kq_tail].ch = ch; keyq[kq_tail].raw = raw;
    kq_tail = next;
    pending_events++;
}
int input_key(KeyEv *e) {
    if (kq_head == kq_tail) return 0;
    e->key = keyq[kq_head].key; e->ch = keyq[kq_head].ch; e->raw = keyq[kq_head].raw;
    kq_head = (kq_head + 1) % MAXKEYS;
    return 1;
}

/* US layout base, scancode set 1 (uint16_t codepoints so other layouts can use Latin-1) */
static const uint16_t us_normal[128] = {
    0, 27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t',
    'q','w','e','r','t','y','u','i','o','p','[',']','\n',0,'a','s',
    'd','f','g','h','j','k','l',';','\'','`',0,'\\','z','x','c','v',
    'b','n','m',',','.','/',0,'*',0,' ',0,0,0,0,0,0,
    0,0,0,0,0,0,0,'7','8','9','-','4','5','6','+','1',
    '2','3','0','.',0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};
static const uint16_t us_shift[128] = {
    0, 27, '!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
    'Q','W','E','R','T','Y','U','I','O','P','{','}','\n',0,'A','S',
    'D','F','G','H','J','K','L',':','"','~',0,'|','Z','X','C','V',
    'B','N','M','<','>','?',0,'*',0,' ',0,0,0,0,0,0,
    0,0,0,0,0,0,0,'7','8','9','-','4','5','6','+','1',
    '2','3','0','.',0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};

typedef struct { uint8_t code; uint16_t normal, shift; } KbdOv;
typedef struct { const char *name; const char *code; const KbdOv *ov; int nov; } KbdLayout;

static const KbdOv uk_ov[] = {
    { 0x03, '2', '"' }, { 0x28, '\'', '@' }, { 0x29, '`', 0x00AC },
    { 0x2B, '#', '~' }, { 0x56, '\\', '|' }
};
static const KbdOv de_ov[] = {
    { 0x03, '2', '"' }, { 0x04, '3', 0x00A7 }, { 0x08, '7', '/' },
    { 0x0B, '0', '=' }, { 0x0C, 0x00DF, '?' }, { 0x0D, 0x00B4, '`' },
    { 0x15, 'z', 'Z' }, { 0x1A, 0x00FC, 0x00DC }, { 0x1B, '+', '*' },
    { 0x27, 0x00F6, 0x00D6 }, { 0x28, 0x00E4, 0x00C4 }, { 0x29, '^', 0x00B0 },
    { 0x2B, '#', '\'' }, { 0x2C, 'y', 'Y' }, { 0x33, ',', ';' },
    { 0x34, '.', ':' }, { 0x35, '-', '_' }, { 0x56, '<', '>' }
};
static const KbdOv fr_ov[] = {
    { 0x02, '&', '1' }, { 0x03, 0x00E9, '2' }, { 0x04, '"', '3' },
    { 0x05, '\'', '4' }, { 0x06, '(', '5' }, { 0x07, '-', '6' },
    { 0x08, 0x00E8, '7' }, { 0x09, '_', '8' }, { 0x0A, 0x00E7, '9' },
    { 0x0B, 0x00E0, '0' }, { 0x0C, ')', 0x00B0 }, { 0x0D, '=', '+' },
    { 0x10, 'a', 'A' }, { 0x11, 'z', 'Z' }, { 0x1A, '^', 0x00A8 },
    { 0x1B, '$', 0x00A3 }, { 0x1E, 'q', 'Q' }, { 0x27, 'm', 'M' },
    { 0x28, 0x00F9, '%' }, { 0x29, 0x00B2, '~' }, { 0x2B, '*', 0x00B5 },
    { 0x2C, 'w', 'W' }, { 0x2D, 'x', 'X' }, { 0x33, ',', '?' },
    { 0x34, ';', '.' }, { 0x35, ':', '/' }, { 0x56, '<', '>' }
};
static const KbdOv es_ov[] = {
    { 0x04, '3', 0x00B7 }, { 0x0C, '\'', '?' }, { 0x0D, 0x00A1, 0x00BF },
    { 0x1B, '+', '*' }, { 0x27, 0x00F1, 0x00D1 }, { 0x28, 0x00B4, 0x00A8 },
    { 0x29, 0x00BA, 0x00AA }, { 0x2B, 0x00E7, 0x00C7 }, { 0x33, ',', ';' },
    { 0x34, '.', ':' }, { 0x35, '-', '_' }, { 0x56, '<', '>' }
};
static const KbdOv dv_ov[] = {
    { 0x0C, '[', '{' }, { 0x0D, ']', '}' },
    { 0x10, '\'', '"' }, { 0x11, ',', '<' }, { 0x12, '.', '>' },
    { 0x13, 'p', 'P' }, { 0x14, 'y', 'Y' }, { 0x15, 'f', 'F' },
    { 0x16, 'g', 'G' }, { 0x17, 'c', 'C' }, { 0x18, 'r', 'R' },
    { 0x19, 'l', 'L' }, { 0x1A, '/', '?' }, { 0x1B, '=', '+' },
    { 0x1E, 'a', 'A' }, { 0x1F, 'o', 'O' }, { 0x20, 'e', 'E' },
    { 0x21, 'u', 'U' }, { 0x22, 'i', 'I' }, { 0x23, 'd', 'D' },
    { 0x24, 'h', 'H' }, { 0x25, 't', 'T' }, { 0x26, 'n', 'N' },
    { 0x27, 's', 'S' }, { 0x28, '-', '_' }, { 0x2B, '\\', '|' },
    { 0x2C, ';', ':' }, { 0x2D, 'q', 'Q' }, { 0x2E, 'j', 'J' },
    { 0x2F, 'k', 'K' }, { 0x30, 'x', 'X' }, { 0x31, 'b', 'B' },
    { 0x32, 'm', 'M' }, { 0x33, 'w', 'W' }, { 0x34, 'v', 'V' },
    { 0x35, 'z', 'Z' }
};

static const KbdLayout kbd_layouts[] = {
    { "English (US)", "us", NULL, 0 },
    { "English (UK)", "uk", uk_ov, (int)(sizeof(uk_ov) / sizeof(uk_ov[0])) },
    { "German (QWERTZ)", "de", de_ov, (int)(sizeof(de_ov) / sizeof(de_ov[0])) },
    { "French (AZERTY)", "fr", fr_ov, (int)(sizeof(fr_ov) / sizeof(fr_ov[0])) },
    { "Spanish", "es", es_ov, (int)(sizeof(es_ov) / sizeof(es_ov[0])) },
    { "Dvorak", "dv", dv_ov, (int)(sizeof(dv_ov) / sizeof(dv_ov[0])) },
};
#define KBD_COUNT ((int)(sizeof(kbd_layouts) / sizeof(kbd_layouts[0])))
static int layout_id = 0;

static uint16_t layout_char(int lay, int code, int shift) {
    if (lay < 0 || lay >= KBD_COUNT || code < 0 || code >= 128) return 0;
    const KbdLayout *L = &kbd_layouts[lay];
    for (int i = 0; i < L->nov; i++) {
        if (L->ov[i].code == code) return shift ? L->ov[i].shift : L->ov[i].normal;
    }
    return shift ? us_shift[code] : us_normal[code];
}

static uint16_t cp_upper(uint16_t c) {
    if (c >= 'a' && c <= 'z') return (uint16_t)(c - 32);
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return (uint16_t)(c - 32);
    return c;
}
static uint16_t cp_lower(uint16_t c) {
    if (c >= 'A' && c <= 'Z') return (uint16_t)(c + 32);
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return (uint16_t)(c + 32);
    return c;
}
static int cp_is_letter(uint16_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= 0xC0 && c <= 0xFF && c != 0xD7 && c != 0xF7);
}

int input_layout_count(void) { return KBD_COUNT; }
const char *input_layout_name(int id) {
    if (id < 0 || id >= KBD_COUNT) id = 0;
    return kbd_layouts[id].name;
}
const char *input_layout_code(int id) {
    if (id < 0 || id >= KBD_COUNT) id = 0;
    return kbd_layouts[id].code;
}
int input_layout_find(const char *code) {
    if (!code) return -1;
    for (int i = 0; i < KBD_COUNT; i++) {
        const char *a = kbd_layouts[i].code, *b = code;
        int ok = 1;
        while (*a || *b) {
            char ca = *a, cb = *b;
            if (ca >= 'A' && ca <= 'Z') ca += 32;
            if (cb >= 'A' && cb <= 'Z') cb += 32;
            if (ca != cb) { ok = 0; break; }
            if (!ca) break;
            a++; b++;
        }
        if (ok) return i;
    }
    return -1;
}
int input_layout_id(void) { return layout_id; }
void input_set_layout(int id) {
    if (id < 0 || id >= KBD_COUNT) return;
    layout_id = id;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s\n", kbd_layouts[id].code);
    write_file("/etc/airlink/keyboard.conf", buf);
}

/* auto-detect target characters */
static const uint16_t detect_chars[] = { 'q', 'w', 'z', 'y', 'm', ';', '~' };
#define DETECT_N ((int)(sizeof(detect_chars) / sizeof(detect_chars[0])))
int input_detect_count(void) { return DETECT_N; }
int input_detect_char(int idx) {
    if (idx < 0 || idx >= DETECT_N) return 0;
    return detect_chars[idx];
}
static int layout_scancode_for(int lay, uint16_t ch) {
    for (int code = 0; code < 128; code++) {
        uint16_t n = layout_char(lay, code, 0), s = layout_char(lay, code, 1);
        if (n == ch || cp_lower(n) == ch || s == ch || cp_lower(s) == ch) return code;
    }
    return -1;
}
int input_detect_layout(const int *pressed, int n) {
    int best = 0, best_num = -1, best_den = 1;
    for (int L = 0; L < KBD_COUNT; L++) {
        int matched = 0, defined = 0;
        for (int t = 0; t < DETECT_N && t < n; t++) {
            int exp = layout_scancode_for(L, detect_chars[t]);
            if (exp < 0) continue;
            defined++;
            if (pressed[t] == exp) matched++;
        }
        if (defined == 0) continue;
        if (best_num < 0 || matched * best_den > best_num * defined) {
            best = L; best_num = matched; best_den = defined;
        }
    }
    return best;
}

static void push_codepoint(uint16_t cp, int raw) {
    if (cp == '\n') { push_key(ALK_ENTER, 0, 0); return; }
    if (cp == '\b') { push_key(ALK_BACKSPACE, 0, 0); return; }
    if (cp == '\t') { push_key(ALK_TAB, 0, 0); return; }
    if (cp == 27) { push_key(ALK_ESCAPE, 0, 0); return; }
    if (cp < 0x80) {
        push_key(0, (int)cp, raw);
    } else if (cp < 0x800) {
        push_key(0, 0xC0 | (cp >> 6), raw);
        push_key(0, 0x80 | (cp & 0x3F), 0);
    }
}

static int e0_prefix = 0, caps_lock = 0;

void input_handle_scancode(uint8_t sc) {
    if (sc == 0xE0) { e0_prefix = 1; return; }
    if (sc == 0xE1) return;
    if (e0_prefix) {
        e0_prefix = 0;
        int release = sc & 0x80;
        uint8_t code = sc & 0x7F;
        if (code == 0x1D) { ctrl_down = !release; return; }
        if (code == 0x38) { alt_down = !release; return; }
        if (release) return;
        switch (code) {
        case 0x48: push_key(ALK_UP, 0, 0); break;
        case 0x50: push_key(ALK_DOWN, 0, 0); break;
        case 0x4B: push_key(ALK_LEFT, 0, 0); break;
        case 0x4D: push_key(ALK_RIGHT, 0, 0); break;
        case 0x47: push_key(ALK_HOME, 0, 0); break;
        case 0x4F: push_key(ALK_END, 0, 0); break;
        case 0x49: push_key(ALK_PGUP, 0, 0); break;
        case 0x51: push_key(ALK_PGDN, 0, 0); break;
        case 0x53: push_key(ALK_DELETE, 0, 0); break;
        case 0x1C: push_key(ALK_ENTER, 0, 0); break;
        case 0x35: push_key(0, '/', 0x35); break;
        default: break;
        }
        return;
    }
    int release = sc & 0x80;
    uint8_t code = sc & 0x7F;
    if (code == 0x2A || code == 0x36) { shift_down = !release; return; }
    if (code == 0x1D) { ctrl_down = !release; return; }
    if (code == 0x38) { alt_down = !release; return; }
    if (code == 0x3A) { if (!release) caps_lock = !caps_lock; return; }
    if (release) return;
    if (code >= 0x3B && code <= 0x44) { push_key(ALK_F1 + (code - 0x3B), 0, 0); return; }
    if (code == 0x57) { push_key(ALK_F1 + 10, 0, 0); return; }
    if (code == 0x58) { push_key(ALK_F1 + 11, 0, 0); return; }
    uint16_t c = layout_char(layout_id, code, shift_down);
    if (!c) return;
    if (caps_lock && cp_is_letter(c)) c = shift_down ? cp_lower(c) : cp_upper(c);
    push_codepoint(c, code);
}

void input_mouse_event(int dx, int dy, int buttons, int wheel) {
    mouse_x += dx; mouse_y += dy;
    if (mouse_x < 0) mouse_x = 0;
    if (mouse_y < 0) mouse_y = 0;
    if (mouse_x > screen_w - 1) mouse_x = screen_w - 1;
    if (mouse_y > screen_h - 1) mouse_y = screen_h - 1;
    int left = buttons & 1, right = buttons & 2;
    static int prev_left = 0, prev_right = 0;
    if (left && !prev_left) { pending_pressed = 1; pending_events++; }
    if (!left && prev_left) { pending_released = 1; pending_events++; }
    if (right && !prev_right) { pending_pressed = 2; pending_events++; }
    prev_left = left; prev_right = right;
    mouse_down = left;
    if (wheel) { pending_wheel += wheel; pending_events++; }
    if (dx || dy) pending_events++;
}

int input_init(void) {
    char buf[64];
    int n = read_file("/etc/airlink/keyboard.conf", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = 0;
        char *p = buf;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        int l = (int)strlen(p);
        while (l > 0 && (p[l - 1] == ' ' || p[l - 1] == '\t' || p[l - 1] == '\r' || p[l - 1] == '\n')) p[--l] = 0;
        int id = input_layout_find(p);
        if (id >= 0) layout_id = id;
    }
    return 0;
}
void input_set_screen(int w, int h) { screen_w = w; screen_h = h; }

int input_poll(int timeout_ms) {
    if (timeout_ms > 0) ktime_sleep_ms((uint32_t)timeout_ms);
    mouse_pressed = pending_pressed; pending_pressed = 0;
    mouse_released = pending_released; pending_released = 0;
    mouse_wheel = pending_wheel; pending_wheel = 0;
    int ev = pending_events; pending_events = 0;
    return ev;
}
