#define _GNU_SOURCE
#include "input.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "util.h"

#define MAX_DEVS 24
#define QUEUE_LEN 128

typedef struct {
    int fd;
    char path[64];
    char phys[64];
    int shift, ctrl, alt;
} InputDev;

struct Input {
    InputDev devs[MAX_DEVS];
    int ndev;
    int caps;
    uint64_t last_caps_ms;
    KeyEvent queue[QUEUE_LEN];
    int qhead, qtail;
    uint64_t next_scan;
};

static void queue_push(Input *in, KeyEvent ev)
{
    int next = (in->qtail + 1) % QUEUE_LEN;
    if (next == in->qhead) {
        return;
    }
    in->queue[in->qtail] = ev;
    in->qtail = next;
}

static int queue_pop(Input *in, KeyEvent *ev)
{
    if (in->qhead == in->qtail) {
        return 0;
    }
    *ev = in->queue[in->qhead];
    in->qhead = (in->qhead + 1) % QUEUE_LEN;
    return 1;
}

static int is_keyboard(int fd)
{
    unsigned long evbit[(EV_MAX / (8 * sizeof(unsigned long))) + 1] = {0};
    unsigned long keybit[(KEY_MAX / (8 * sizeof(unsigned long))) + 1] = {0};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(evbit)), evbit) < 0) {
        return 0;
    }
    if (!(evbit[EV_KEY / (8 * sizeof(unsigned long))] &
          (1UL << (EV_KEY % (8 * sizeof(unsigned long)))))) {
        return 0;
    }
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keybit)), keybit) < 0) {
        return 0;
    }
    int has_a = (keybit[KEY_A / (8 * sizeof(unsigned long))] &
                 (1UL << (KEY_A % (8 * sizeof(unsigned long))))) != 0;
    int has_space = (keybit[KEY_SPACE / (8 * sizeof(unsigned long))] &
                     (1UL << (KEY_SPACE % (8 * sizeof(unsigned long))))) != 0;
    int has_enter = (keybit[KEY_ENTER / (8 * sizeof(unsigned long))] &
                     (1UL << (KEY_ENTER % (8 * sizeof(unsigned long))))) != 0;
    return has_a && has_space && has_enter;
}

static int already_open(Input *in, const char *path)
{
    for (int i = 0; i < in->ndev; i++) {
        if (strcmp(in->devs[i].path, path) == 0) {
            return 1;
        }
    }
    return 0;
}

static void read_phys(int fd, char *out, size_t n)
{
    out[0] = '\0';
    char buf[64];
    memset(buf, 0, sizeof(buf));
    if (ioctl(fd, EVIOCGPHYS(sizeof(buf) - 1), buf) >= 0) {
        snprintf(out, n, "%s", buf);
    }
}

/* Some keyboards expose more than one evdev node with the same key bitmap.
 * Grabbing both would duplicate every key press (including Caps Lock). */
static int phys_already_open(Input *in, const char *phys)
{
    if (!phys[0]) {
        return 0;
    }
    for (int i = 0; i < in->ndev; i++) {
        if (in->devs[i].phys[0] && strcmp(in->devs[i].phys, phys) == 0) {
            return 1;
        }
    }
    return 0;
}

static void send_led(InputDev *dev, int code, int on)
{
    if (dev->fd < 0) {
        return;
    }
    struct input_event ie;
    memset(&ie, 0, sizeof(ie));
    ie.type = EV_LED;
    ie.code = (uint16_t)code;
    ie.value = on ? 1 : 0;
    if (write(dev->fd, &ie, sizeof(ie)) != (ssize_t)sizeof(ie)) {
        return;
    }
    memset(&ie, 0, sizeof(ie));
    ie.type = EV_SYN;
    ie.code = SYN_REPORT;
    ssize_t sent = write(dev->fd, &ie, sizeof(ie));
    (void)sent;
}

static void apply_caps_led(Input *in)
{
    for (int i = 0; i < in->ndev; i++) {
        send_led(&in->devs[i], LED_CAPSL, in->caps);
    }
}

static void modifier_state(Input *in, int *shift, int *ctrl, int *alt)
{
    *shift = *ctrl = *alt = 0;
    for (int i = 0; i < in->ndev; i++) {
        *shift |= in->devs[i].shift;
        *ctrl |= in->devs[i].ctrl;
        *alt |= in->devs[i].alt;
    }
}

int input_caps_lock(Input *in)
{
    return in && in->caps;
}

void input_rescan(Input *in)
{
    for (int i = 0; i < 64 && in->ndev < MAX_DEVS; i++) {
        char path[64];
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        if (already_open(in, path)) {
            continue;
        }
        int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        if (!is_keyboard(fd)) {
            close(fd);
            continue;
        }
        char phys[64];
        read_phys(fd, phys, sizeof(phys));
        if (phys_already_open(in, phys)) {
            close(fd);
            continue;
        }
        if (in->ndev == 0) {
            unsigned char leds = 0;
            if (ioctl(fd, EVIOCGLED(sizeof(leds)), &leds) >= 1) {
                in->caps = (leds & LED_CAPSL) != 0;
            }
        }
        /* Keep the keyboard exclusively for the kiosk UI. */
        ioctl(fd, EVIOCGRAB, 1);
        InputDev *d = &in->devs[in->ndev];
        memset(d, 0, sizeof(*d));
        d->fd = fd;
        snprintf(d->path, sizeof(d->path), "%s", path);
        snprintf(d->phys, sizeof(d->phys), "%s", phys);
        in->ndev++;
        /* Hot-plugged keyboards must reflect the current Caps Lock state. */
        send_led(d, LED_CAPSL, in->caps);
    }
    in->next_scan = mono_ms() + 3000;
}

int input_init(Input **out)
{
    Input *in = xcalloc(1, sizeof(*in));
    for (int i = 0; i < MAX_DEVS; i++) {
        in->devs[i].fd = -1;
    }
    input_rescan(in);
    *out = in;
    return 0;
}

static void remove_dev(Input *in, int idx)
{
    if (idx < 0 || idx >= in->ndev) {
        return;
    }
    ioctl(in->devs[idx].fd, EVIOCGRAB, 0);
    close(in->devs[idx].fd);
    for (int i = idx; i + 1 < in->ndev; i++) {
        in->devs[i] = in->devs[i + 1];
    }
    in->ndev--;
    if (in->ndev < MAX_DEVS) {
        in->devs[in->ndev].fd = -1;
        in->devs[in->ndev].path[0] = '\0';
    }
}

void input_shutdown(Input *in)
{
    if (!in) {
        return;
    }
    for (int i = 0; i < in->ndev; i++) {
        if (in->devs[i].fd >= 0) {
            ioctl(in->devs[i].fd, EVIOCGRAB, 0);
            close(in->devs[i].fd);
        }
    }
    free(in);
}

int input_device_count(Input *in)
{
    return in->ndev;
}

static int letter_for_code(int code)
{
    switch (code) {
    case KEY_Q: return 'q';
    case KEY_W: return 'w';
    case KEY_E: return 'e';
    case KEY_R: return 'r';
    case KEY_T: return 't';
    case KEY_Y: return 'y';
    case KEY_U: return 'u';
    case KEY_I: return 'i';
    case KEY_O: return 'o';
    case KEY_P: return 'p';
    case KEY_A: return 'a';
    case KEY_S: return 's';
    case KEY_D: return 'd';
    case KEY_F: return 'f';
    case KEY_G: return 'g';
    case KEY_H: return 'h';
    case KEY_J: return 'j';
    case KEY_K: return 'k';
    case KEY_L: return 'l';
    case KEY_Z: return 'z';
    case KEY_X: return 'x';
    case KEY_C: return 'c';
    case KEY_V: return 'v';
    case KEY_B: return 'b';
    case KEY_N: return 'n';
    case KEY_M: return 'm';
    default: return 0;
    }
}

static int punct_for_code(int code, int shifted)
{
    static const char *const base = "1234567890-=";
    static const char *const shift = "!@#$%^&*()_+";
    if (code >= KEY_1 && code <= KEY_EQUAL) {
        int idx = code - KEY_1;
        return (unsigned char)(shifted ? shift[idx] : base[idx]);
    }
    switch (code) {
    case KEY_LEFTBRACE: return shifted ? '{' : '[';
    case KEY_RIGHTBRACE: return shifted ? '}' : ']';
    case KEY_SEMICOLON: return shifted ? ':' : ';';
    case KEY_APOSTROPHE: return shifted ? '"' : '\'';
    case KEY_GRAVE: return shifted ? '~' : '`';
    case KEY_BACKSLASH: return shifted ? '|' : '\\';
    case KEY_COMMA: return shifted ? '<' : ',';
    case KEY_DOT: return shifted ? '>' : '.';
    case KEY_SLASH: return shifted ? '?' : '/';
    case KEY_SPACE: return ' ';
    case KEY_KP1: return '1';
    case KEY_KP2: return '2';
    case KEY_KP3: return '3';
    case KEY_KP4: return '4';
    case KEY_KP5: return '5';
    case KEY_KP6: return '6';
    case KEY_KP7: return '7';
    case KEY_KP8: return '8';
    case KEY_KP9: return '9';
    case KEY_KP0: return '0';
    default: return 0;
    }
}

static int function_key(int code)
{
    if (code >= KEY_F1 && code <= KEY_F10) {
        return KE_F1 + (code - KEY_F1);
    }
    if (code == KEY_F11) {
        return KE_F11;
    }
    if (code == KEY_F12) {
        return KE_F12;
    }
    return KE_NONE;
}

static void handle_event(Input *in, int idx, const struct input_event *ie)
{
    int code = ie->code;
    int value = ie->value;
    InputDev *dev = &in->devs[idx];

    if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT) {
        dev->shift = value != 0;
        return;
    }
    if (code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL) {
        dev->ctrl = value != 0;
        return;
    }
    if (code == KEY_LEFTALT || code == KEY_RIGHTALT) {
        dev->alt = value != 0;
        return;
    }
    if (code == KEY_CAPSLOCK) {
        if (value == 1) {
            /* Debounce duplicate event nodes belonging to one keyboard. */
            uint64_t now = mono_ms();
            if (now - in->last_caps_ms > 40) {
                in->caps = !in->caps;
                apply_caps_led(in);
            }
            in->last_caps_ms = now;
        }
        return;
    }
    if (value != 1 && value != 2) {
        return;
    }

    int shift, ctrl, alt;
    modifier_state(in, &shift, &ctrl, &alt);
    int shifted = shift ^ in->caps;
    KeyEvent ev = {KE_NONE, 0};

    if (ctrl && code == KEY_SPACE) {
        ev.type = KE_IME_TOGGLE;
    } else if (ctrl && code == KEY_S) {
        ev.type = KE_CTRL_S;
    } else if (ctrl || alt) {
        return;
    } else {
        switch (code) {
        case KEY_ENTER:
        case KEY_KPENTER: ev.type = KE_ENTER; break;
        case KEY_ESC: ev.type = KE_ESC; break;
        case KEY_TAB: ev.type = KE_TAB; break;
        case KEY_BACKSPACE: ev.type = KE_BACKSPACE; break;
        case KEY_DELETE: ev.type = KE_DELETE; break;
        case KEY_UP: ev.type = KE_UP; break;
        case KEY_DOWN: ev.type = KE_DOWN; break;
        case KEY_LEFT: ev.type = KE_LEFT; break;
        case KEY_RIGHT: ev.type = KE_RIGHT; break;
        case KEY_HOME: ev.type = KE_HOME; break;
        case KEY_END: ev.type = KE_END; break;
        case KEY_PAGEUP: ev.type = KE_PGUP; break;
        case KEY_PAGEDOWN: ev.type = KE_PGDN; break;
        default:
            ev.type = function_key(code);
            if (ev.type == KE_NONE) {
                int lc = letter_for_code(code);
                int ch = lc ? (shifted ? lc - 'a' + 'A' : lc)
                            : punct_for_code(code, shifted);
                if (ch) {
                    ev.type = KE_CHAR;
                    ev.ch = (uint32_t)ch;
                }
            }
            break;
        }
    }

    if (ev.type == KE_NONE) {
        return;
    }
    if (value == 2) {
        switch (ev.type) {
        case KE_CHAR:
        case KE_BACKSPACE:
        case KE_DELETE:
        case KE_LEFT:
        case KE_RIGHT:
        case KE_UP:
        case KE_DOWN:
        case KE_PGUP:
        case KE_PGDN:
            break;
        default:
            return;
        }
    }
    queue_push(in, ev);
}

static void read_device(Input *in, int idx)
{
    struct input_event ie;
    int fd = in->devs[idx].fd;
    while (1) {
        ssize_t n = read(fd, &ie, sizeof(ie));
        if (n == (ssize_t)sizeof(ie)) {
            if (ie.type == EV_KEY) {
                handle_event(in, idx, &ie);
            } else if (ie.type == EV_LED && ie.code == LED_CAPSL) {
                /* Keep UI state aligned if the keyboard driver changes the
                   lamp itself. */
                in->caps = ie.value != 0;
            }
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
}

int input_poll(Input *in, KeyEvent *ev, int timeout_ms)
{
    if (queue_pop(in, ev)) {
        return 1;
    }
    if (mono_ms() >= in->next_scan) {
        input_rescan(in);
    }
    struct pollfd pfd[MAX_DEVS];
    int map[MAX_DEVS];
    int n = 0;
    for (int i = 0; i < in->ndev; i++) {
        if (in->devs[i].fd >= 0) {
            pfd[n].fd = in->devs[i].fd;
            pfd[n].events = POLLIN;
            pfd[n].revents = 0;
            map[n] = i;
            n++;
        }
    }
    int rc = poll(pfd, (nfds_t)n, timeout_ms);
    if (rc < 0 && errno != EINTR) {
        return -1;
    }
    int remove[MAX_DEVS];
    int nremove = 0;
    for (int i = 0; i < n; i++) {
        if (pfd[i].revents & POLLIN) {
            read_device(in, map[i]);
        }
        if (pfd[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            remove[nremove++] = map[i];
        }
    }
    for (int i = nremove - 1; i >= 0; i--) {
        remove_dev(in, remove[i]);
    }
    if (queue_pop(in, ev)) {
        return 1;
    }
    return 0;
}
