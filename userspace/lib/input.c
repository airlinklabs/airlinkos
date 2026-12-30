/* Airlink OS - input library: PS/2 keyboard/mouse events translated into the UI input state. */
#include "input.h"
#include "airlink_posix.h"
#include <string.h>

int mouse_x = 0, mouse_y = 0, mouse_down = 0, mouse_pressed = 0, mouse_released = 0, mouse_wheel = 0;
int shift_down = 0, ctrl_down = 0, alt_down = 0;

#define MAXKEYS 128
typedef struct { int key, ch; } KeyItem;
static KeyItem keyq[MAXKEYS];
static int kq_head = 0, kq_tail = 0;
static int screen_w = 1024, screen_h = 768;
static int pending_pressed = 0, pending_released = 0, pending_wheel = 0, pending_events = 0;

static void push_key(int key, int ch) {
    int next = (kq_tail + 1) % MAXKEYS;
    if (next == kq_head) return;
    keyq[kq_tail].key = key; keyq[kq_tail].ch = ch;
    kq_tail = next;
    pending_events++;
}
int input_key(KeyEv *e) {
    if (kq_head == kq_tail) return 0;
    e->key = keyq[kq_head].key; e->ch = keyq[kq_head].ch;
    kq_head = (kq_head + 1) % MAXKEYS;
    return 1;
}

/* US layout, scancode set 1 */
static const char sc_normal[128] = {
    0, 27, '1','2','3','4','5','6','7','8','9','0','-','=','\b','\t',
    'q','w','e','r','t','y','u','i','o','p','[',']','\n',0,'a','s',
    'd','f','g','h','j','k','l',';','\'','`',0,'\\','z','x','c','v',
    'b','n','m',',','.','/',0,'*',0,' ',0,0,0,0,0,0,
    0,0,0,0,0,0,0,'7','8','9','-','4','5','6','+','1',
    '2','3','0','.',0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};
static const char sc_shift[128] = {
    0, 27, '!','@','#','$','%','^','&','*','(',')','_','+','\b','\t',
    'Q','W','E','R','T','Y','U','I','O','P','{','}','\n',0,'A','S',
    'D','F','G','H','J','K','L',':','"','~',0,'|','Z','X','C','V',
    'B','N','M','<','>','?',0,'*',0,' ',0,0,0,0,0,0,
    0,0,0,0,0,0,0,'7','8','9','-','4','5','6','+','1',
    '2','3','0','.',0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};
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
        case 0x48: push_key(ALK_UP, 0); break;
        case 0x50: push_key(ALK_DOWN, 0); break;
        case 0x4B: push_key(ALK_LEFT, 0); break;
        case 0x4D: push_key(ALK_RIGHT, 0); break;
        case 0x47: push_key(ALK_HOME, 0); break;
        case 0x4F: push_key(ALK_END, 0); break;
        case 0x49: push_key(ALK_PGUP, 0); break;
        case 0x51: push_key(ALK_PGDN, 0); break;
        case 0x53: push_key(ALK_DELETE, 0); break;
        case 0x1C: push_key(ALK_ENTER, 0); break;
        case 0x35: push_key(0, '/'); break;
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
    if (code >= 0x3B && code <= 0x44) { push_key(ALK_F1 + (code - 0x3B), 0); return; }
    if (code == 0x57) { push_key(ALK_F1 + 10, 0); return; }
    if (code == 0x58) { push_key(ALK_F1 + 11, 0); return; }
    char c = shift_down ? sc_shift[code] : sc_normal[code];
    if (!c) return;
    if (caps_lock && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) c = shift_down ? (char)tolower((int)c) : (char)toupper((int)c);
    int key = 0;
    switch (c) {
    case '\n': key = ALK_ENTER; c = 0; break;
    case '\b': key = ALK_BACKSPACE; c = 0; break;
    case '\t': key = ALK_TAB; c = 0; break;
    case 27: key = ALK_ESCAPE; c = 0; break;
    default: break;
    }
    push_key(key, (int)(unsigned char)c);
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

int input_init(void) { return 0; }
void input_set_screen(int w, int h) { screen_w = w; screen_h = h; }

int input_poll(int timeout_ms) {
    if (timeout_ms > 0) ktime_sleep_ms((uint32_t)timeout_ms);
    mouse_pressed = pending_pressed; pending_pressed = 0;
    mouse_released = pending_released; pending_released = 0;
    mouse_wheel = pending_wheel; pending_wheel = 0;
    int ev = pending_events; pending_events = 0;
    return ev;
}
