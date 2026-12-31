/* Airlink OS - session (desktop) internals */
#ifndef SESSION_H
#define SESSION_H

#include "gfx.h"
#include "input.h"
#include "audio.h"
#include "airlink.h"
#include "airlink_posix.h"
#include "apps/airlink_apps.h"

enum { ICO_TERM, ICO_FILES, ICO_SETTINGS, ICO_NET, ICO_AUDIO, ICO_DISPLAY, ICO_GPU, ICO_LOGO, ICO_EDITOR, ICO_CALC, ICO_BROWSER, ICO_COUNT };

extern Cv *SC;          /* screen canvas */
extern int SW, SH;      /* screen size */
extern Img *ICO[ICO_COUNT];

typedef struct {
    void *(*create)(void);
    void (*destroy)(void *st);
    void (*draw)(void *st, Cv *c, int x, int y, int w, int h, int focused);
    void (*key)(void *st, KeyEv e, int ctrl, int shift);
    void (*click)(void *st, int mx, int my);
    void (*scroll)(void *st, int delta);
    void (*drag)(void *st, int mx, int my, int down);
    int  (*wants_exit)(void *st); /* session should exit (logout) */
} AppDef;

extern const AppDef app_term, app_files, app_settings, app_editor, app_calc, app_browser;


#endif
