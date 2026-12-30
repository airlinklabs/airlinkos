/* Airlink OS - native web browser (experimental)
 * Displays local HTML/text files. Network fetching not yet supported.
 */
#include "gfx.h"
#include "input.h"
#include "util.h"
#include "kernel.h"
#include "airlink_app.h"

static Disp disp;
static Cv cv;
static char url[256] = "/home/airlink/index.html";
static char content[65536];
static int content_len = 0;
static int scroll_y = 0;

static void load_url(void) {
    content_len = kfs_read(url, content, sizeof(content) - 1);
    if (content_len < 0) content_len = 0;
    content[content_len] = 0;
    scroll_y = 0;
}

int app_main(int argc, char **argv) {
    if (argc > 1) snprintf(url, sizeof(url), "%s", argv[1]);
    disp_open(&disp);
    gfx_init();
    cv_init(&cv, disp.w, disp.h);
    input_init();
    input_set_screen(disp.w, disp.h);
    load_url();
    for (;;) {
        input_poll(16);
        KeyEv ke;
        while (input_key(&ke)) {
            if (ke.key == ALK_ESCAPE) return 0;
            if (ke.key == ALK_DOWN) scroll_y += 20;
            if (ke.key == ALK_UP) { scroll_y -= 20; if (scroll_y < 0) scroll_y = 0; }
        }
        fill(&cv, rgba(0x1a, 0x14, 0x24, 255));
        text(&cv, F_SANS, 14, 10, 10, rgba(0xff,0xff,0xff,255), url);
        /* render content lines */
        int y = 30 - scroll_y;
        char *p = content;
        char line[256];
        while (*p && y < cv.h) {
            int li = 0;
            while (*p && *p != '\n' && li < 255) line[li++] = *p++;
            line[li] = 0;
            if (*p == '\n') p++;
            if (y >= 28) text(&cv, F_MONO, 11, 10, y, rgba(0xcc,0xcc,0xcc,255), line);
            y += 14;
        }
        text(&cv, F_SANS, 10, 10, cv.h - 16, rgba(0x88,0x88,0x88,255), "ESC: quit  UP/DOWN: scroll");
        disp_present(&disp, &cv);
    }
    return 0;
}