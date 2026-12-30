/* Airlink OS - Native App SDK (experimental)
 *
 * Native apps are ELF binaries that run on Airlink OS. They are linked against
 * the Airlink runtime (userspace/lib/) and use the kernel's system calls.
 *
 * Build a native app:
 *   gcc -I userspace/include -L userspace/lib app.c -lairlink -o app.elf
 *
 * Place the .elf in /usr/bin/ or /home/airlink/ and run it from the terminal.
 *
 * Available APIs:
 *   gfx.h     - framebuffer, drawing primitives, fonts
 *   input.h   - keyboard, mouse, touch
 *   kfs.h     - file system (read/write/list files)
 *   net.h     - networking (if available)
 *   util.h    - string, memory, time helpers
 *
 * Example: see userspace/apps/session/term.c for a full terminal app.
 */
#ifndef AIRLINK_APP_H
#define AIRLINK_APP_H

#include "gfx.h"
#include "input.h"
#include "kfs.h"
#include "util.h"

/* App lifecycle */
int app_main(int argc, char **argv);   /* entry point */
void app_exit(int code);               /* terminate the app */

/* Window management (via display manager) */
typedef struct { int x, y, w, h; } AppWindow;
AppWindow *app_window_create(const char *title, int w, int h);
void app_window_destroy(AppWindow *w);
void app_window_present(AppWindow *w, const uint8_t *pixels);

/* Event loop */
typedef struct { int type, key, mx, my, button; } AppEvent;
int app_poll_event(AppEvent *e);  /* returns 1 if event available */

#endif /* AIRLINK_APP_H */