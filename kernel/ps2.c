/* Airlink OS - PS/2 keyboard and mouse driver (i8042 controller), written from scratch. */
#include "kernel.h"

#define PS2_DATA 0x60
#define PS2_CMD  0x64

static int ps2_wait_write(void) {
    for (int i = 0; i < 100000; i++) if (!(inb(PS2_CMD) & 2)) return 0;
    return -1;
}
static int ps2_wait_read(void) {
    for (int i = 0; i < 100000; i++) if (inb(PS2_CMD) & 1) return 0;
    return -1;
}
static void ps2_flush(void) { for (int i = 0; i < 64 && (inb(PS2_CMD) & 1); i++) (void)inb(PS2_DATA); }

static void kbd_write(uint8_t v) { ps2_wait_write(); outb(PS2_DATA, v); }
static int kbd_read(void) { if (ps2_wait_read() < 0) return -1; return inb(PS2_DATA); }

static int mouse_write(uint8_t v) {
    ps2_wait_write(); outb(PS2_CMD, 0xD4);
    ps2_wait_write(); outb(PS2_DATA, v);
    return kbd_read();
}

static int mouse_state = 0, mouse_index = 0;
static uint8_t mouse_pkt[4];
static int mouse_has_wheel = 0;

void ps2_kbd_irq(void) {
    /* read all pending bytes from the keyboard port */
    for (int i = 0; i < 16; i++) {
        uint8_t st = inb(PS2_CMD);
        if (!(st & 1)) break;
        if (st & 0x20) break; /* byte belongs to the mouse port */
        uint8_t sc = inb(PS2_DATA);
        input_handle_scancode(sc);
    }
}

void ps2_mouse_irq(void) {
    for (int i = 0; i < 16; i++) {
        uint8_t st = inb(PS2_CMD);
        if (!(st & 1) || !(st & 0x20)) break;
        uint8_t b = inb(PS2_DATA);
        if (mouse_index == 0 && !(b & 0x08)) { mouse_index = 0; continue; } /* resync on packet start bit */
        mouse_pkt[mouse_index++] = b;
        int need = mouse_has_wheel ? 4 : 3;
        if (mouse_index >= need) {
            mouse_index = 0;
            uint8_t flags = mouse_pkt[0];
            int dx = (int)mouse_pkt[1];
            int dy = (int)mouse_pkt[2];
            if (flags & 0x10) dx -= 256; /* X sign bit (9-bit signed delta) */
            if (flags & 0x20) dy -= 256; /* Y sign bit */
            if (flags & 0x40) dx = 0;    /* X overflow: ignore this sample */
            if (flags & 0x80) dy = 0;    /* Y overflow */
            int buttons = flags & 7;
            int wheel = 0;
            if (mouse_has_wheel) {
                uint8_t w = mouse_pkt[3] & 0x0F;
                if (w == 1 || w == 2) wheel = 1;
                else if (w == 0x0F || w == 0x0E) wheel = -1;
            }
            input_mouse_event(dx, -dy, buttons, wheel);
        }
    }
}

void ps2_init(void) {
    cli();
    /* 1. disable both ports, flush buffers */
    ps2_wait_write(); outb(PS2_CMD, 0xAD);
    ps2_wait_write(); outb(PS2_CMD, 0xA7);
    ps2_flush();
    /* 2. read controller configuration byte */
    ps2_wait_write(); outb(PS2_CMD, 0x20);
    int cfg = kbd_read();
    if (cfg < 0) cfg = 0x40;
    /* enable keyboard interrupt (bit0), mouse interrupt (bit1), scancode translation (bit6); clear mouse clock disable (bit5) */
    cfg |= 0x03 | 0x40;
    cfg &= ~(0x10 | 0x20);
    ps2_wait_write(); outb(PS2_CMD, 0x60);
    ps2_wait_write(); outb(PS2_DATA, (uint8_t)cfg);
    /* 3. enable ports */
    ps2_wait_write(); outb(PS2_CMD, 0xAE);
    ps2_wait_write(); outb(PS2_CMD, 0xA8);

    /* 4. keyboard: enable scanning */
    ps2_flush();
    kbd_write(0xF4);
    kbd_read();

    /* 5. mouse: reset, set defaults, try IntelliMouse wheel mode, enable streaming */
    mouse_write(0xFF); kbd_read(); (void)kbd_read(); (void)kbd_read();
    mouse_write(0xF6); kbd_read();
    /* IntelliMouse magic sample rate sequence */
    const uint8_t rates[3] = { 200, 100, 80 };
    for (int i = 0; i < 3; i++) { mouse_write(0xF3); kbd_read(); mouse_write(rates[i]); kbd_read(); }
    mouse_write(0xF2);
    int id = kbd_read();
    mouse_has_wheel = (id == 3 || id == 4);
    mouse_write(0xF4); kbd_read();
    mouse_state = 1;
    ps2_flush();
    sti();
}
