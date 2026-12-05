#ifndef TDA_INPUT_H
#define TDA_INPUT_H

#include <stdint.h>

enum {
    KE_NONE = 0,
    KE_CHAR,
    KE_ENTER,
    KE_ESC,
    KE_TAB,
    KE_BACKSPACE,
    KE_DELETE,
    KE_UP,
    KE_DOWN,
    KE_LEFT,
    KE_RIGHT,
    KE_HOME,
    KE_END,
    KE_PGUP,
    KE_PGDN,
    KE_IME_TOGGLE,
    KE_CTRL_S,
    KE_F1,
    KE_F2,
    KE_F3,
    KE_F4,
    KE_F5,
    KE_F6,
    KE_F7,
    KE_F8,
    KE_F9,
    KE_F10,
    KE_F11,
    KE_F12
};

typedef struct {
    int type;
    uint32_t ch;
} KeyEvent;

typedef struct Input Input;

int input_init(Input **out);
void input_shutdown(Input *in);
int input_poll(Input *in, KeyEvent *ev, int timeout_ms);
void input_rescan(Input *in);
int input_device_count(Input *in);
/* Current Caps Lock state, shared by every attached keyboard. */
int input_caps_lock(Input *in);

#endif
