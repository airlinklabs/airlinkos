/* Airlink OS - keyboard and mouse input through PS/2 */
#ifndef INPUT_H
#define INPUT_H

/* special keys start above 0x1000 */
#define ALK_UP     0x1001
#define ALK_DOWN   0x1002
#define ALK_LEFT   0x1003
#define ALK_RIGHT  0x1004
#define ALK_HOME   0x1005
#define ALK_END    0x1006
#define ALK_PGUP   0x1007
#define ALK_PGDN   0x1008
#define ALK_DELETE 0x1009
#define ALK_INSERT 0x100A
#define ALK_TAB    0x100B
#define ALK_ENTER  0x100C
#define ALK_BACKSPACE 0x100D
#define ALK_ESCAPE 0x100E
#define ALK_F1     0x100F

typedef struct { int key; int ch; int raw; } KeyEv;

extern int mouse_x, mouse_y, mouse_down, mouse_pressed, mouse_released, mouse_wheel;
extern int shift_down, ctrl_down, alt_down;

int input_init(void);
void input_set_screen(int w, int h);
int input_poll(int timeout_ms);
int input_key(KeyEv *e);

/* keyboard layouts */
int input_layout_count(void);
const char *input_layout_name(int id);
const char *input_layout_code(int id);
int input_layout_find(const char *code);
int input_layout_id(void);
void input_set_layout(int id);

/* auto-detect helpers: user presses the keys for the detect targets */
int input_detect_count(void);
int input_detect_char(int idx);
int input_detect_layout(const int *pressed, int n);

#endif
