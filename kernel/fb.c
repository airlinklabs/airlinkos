/* Airlink OS - framebuffer from the boot loader (firmware GOP / VBE mode). Works on every GPU. */
#include "kernel.h"

KFb kfb;

void fb_init(uint64_t addr, uint32_t pitch, uint32_t w, uint32_t h, uint8_t bpp, uint8_t type) {
    kfb.addr = (uint8_t *)addr;
    kfb.w = w; kfb.h = h; kfb.pitch = pitch; kfb.bpp = bpp;
    kfb.present = (addr != 0 && type == 1 && (bpp == 32 || bpp == 24 || bpp == 16));
    const char *kind = type == 1 ? "RGB linear" : type == 2 ? "text" : "unknown";
    snprintf(kfb.name, sizeof(kfb.name), "firmware-fb (%s %ux%u %ubpp)", kind, w, h, bpp);
}
