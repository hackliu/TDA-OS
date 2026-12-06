#define _GNU_SOURCE
#include "ui.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/reboot.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "font.h"
#include "gfx.h"
#include "image.h"
#include "ime.h"
#include "input.h"
#include "storage.h"
#include "usb.h"
#include "util.h"

#ifndef TDA_VERSION
#define TDA_VERSION "1.3.1"
#endif
#ifndef TDA_BUILD_DATE
#define TDA_BUILD_DATE __DATE__
#endif

#if TDA_DEV
static void ui_trace(const char *msg)
{
    int fd = open("/dev/ttyS0", O_WRONLY | O_NOCTTY | O_CLOEXEC);
    if (fd >= 0) {
        write(fd, "tda-ui: ", 9);
        write(fd, msg, strlen(msg));
        write(fd, "\r\n", 2);
        close(fd);
    }
}
#else
static void ui_trace(const char *msg) { (void)msg; }
#endif

#define COL_BG_TOP 0xFF060A12u
#define COL_BG_BOTTOM 0xFF0D1524u
#define COL_TEXT 0xFFF2F5FAu
#define COL_MUTED 0xFF93A0B6u
#define COL_DIM 0xFF65718Au
#define COL_ACCENT 0xFFE23B4Eu
#define COL_ACCENT_DARK 0xFF8E1E2Cu
#define COL_PANEL 0xFF101827u
#define COL_PANEL2 0xFF121C2Eu
#define COL_BORDER 0xFF26344Bu
#define COL_BLUE 0xFF4C8DFFu
#define COL_GREEN 0xFF35C08Au
#define COL_AMBER 0xFFF0B429u
#define COL_INPUT 0xFF0A111Eu
#define COL_WHITE_DIM 0xFFC9D2E2u

typedef enum {
    SCR_WARNING = 0,
    SCR_LOGIN,
    SCR_ADMIN
} Screen;

typedef enum {
    TAB_INFO = 0,
    TAB_SECURITY,
    TAB_MODES,
    TAB_DISPLAY,
    TAB_LOGS,
    TAB_ABOUT,
    TAB_COUNT
} Tab;

typedef enum {
    MODAL_NONE = 0,
    MODAL_MESSAGE,
    MODAL_CONFIRM_SAVE,
    MODAL_CONFIRM_REBOOT,
    MODAL_CONFIRM_POWEROFF,
    MODAL_WARN_POWEROFF,
    MODAL_WARN_REBOOT,
    MODAL_PASSWORD,
    MODAL_LOGO,
    MODAL_MODE,
    MODAL_CONFIRM_MODE,
    MODAL_CONFIRM_RESET_MODE,
    MODAL_LABELS,
    MODAL_TOGGLES,
    MODAL_ELEM,
    MODAL_COMPLIANCE_RISK,
    MODAL_USB,
    MODAL_EXIT_DIRTY
} Modal;

/* USB import wizard stages. */
enum {
    USB_STAGE_PARTITION = 0,
    USB_STAGE_BROWSE,
    USB_STAGE_CONFIRM
};

#define USB_IMPORT_MAX_BYTES (10u * 1024u * 1024u)
#define USB_LIST_ROWS 12
#define USB_PART_ROWS 8

#define SEC_ROWS 7
#define MODE_ROWS 17
#define ELEM_ROWS 14
#define LABEL_ROWS FLD_COUNT
#define TOGGLE_ROWS 5
#define ABOUT_ACTIONS 4
#define WARN_CONFIRM_SECONDS 30

typedef struct Ui Ui;

struct Ui {
    Gfx g;
    Font *font;
    Input *input;
    Ime ime;
    Config *cfg;
    Storage *st;
    const char *asset_dir;

    double scale;
    int ox, oy;

    Screen screen;
    Tab tab;
    int quit;
    int reboot;
    int poweroff;
    int install;
    int needs_render;

    uint64_t start_ms;
    uint64_t now_ms;
    uint64_t lock_deadline;
    uint64_t login_deadline;
    uint64_t lockout_until;
    uint64_t warn_deadline;
    uint64_t toast_until;
    char toast[256];
    uint32_t toast_color;

    int fails;
    char login_pw[96];
    int login_len;
    char login_err[256];

    int sel;
    int editing;
    char *edit;
    int edit_len;
    int edit_cursor;
    int edit_scroll;
    char *edit_dst;
    size_t edit_cap;
    int edit_maxchars;
    int edit_save_mode;
    char edit_label[160];
    int dirty;

    int sec_sel;
    int disp_sel;
    int about_sel;
    int mode_sel;
    int mode_choice;
    int pending_mode;
    int pending_row;
    int label_sel;
    int toggle_sel;
    int layout_edit;
    int layout_sel;
    int elem_row;

    int log_scroll;
    char **log_lines;
    int log_count;

    Modal modal;
    char modal_title[160];
    char modal_text[600];
    char modal_err[300];
    int modal_confirm;

    char pw_current[96], pw_new[96], pw_confirm[96];
    int pw_len[3];
    int pw_focus;

    char logo_names[64][160];
    int logo_count;
    int logo_sel;
    Image logo_preview;
    int has_preview;
    int preview_index;

    Image logo_default;
    int has_default;
    Image logo_gb;
    int has_gb;
    Image logo_login;
    int has_login;
    Image mode_logo;
    int has_mode_logo;
    char mode_logo_loaded[128];

    int usb_stage;
    UsbVolume usb_vols[USB_VOLUME_MAX];
    int usb_vol_count;
    int usb_vol_sel;
    int usb_vol_scroll;
    int usb_mounted;
    char usb_mount[256];
    char usb_dev[64];
    char usb_fs[16];
    char usb_fs_label[24];
    char usb_vol_label[64];
    char usb_model[96];
    char usb_speed[32];
    uint64_t usb_bytes;
    char usb_cwd[512];
    UsbEntry usb_entries[USB_ENTRY_MAX];
    int usb_entry_count;
    int usb_entry_sel;
    int usb_entry_scroll;
    uint64_t usb_next_scan;
    unsigned char *usb_data;
    size_t usb_data_len;
    char usb_file_name[256];
    char usb_file_rel[512];
    char usb_file_type[16];
    int usb_file_w;
    int usb_file_h;
    int usb_source_has_alpha;
    char usb_notice[320];
    char usb_sig[512];
    UsbDiag usb_diag_info;
    char usb_diag_text[400];

    int input_count;
};

static const char *const TAB_ZH[TAB_COUNT] = {
    "设备信息", "安全设置", "显示模式", "字段显示", "操作日志", "关于"
};
static const char *const TAB_EN[TAB_COUNT] = {
    "Device Info", "Security", "Display modes", "Field visibility", "Logs", "About"
};

static int Sx(Ui *u, double v) { return u->ox + (int)lround(v * u->scale); }
static int Sy(Ui *u, double v) { return u->oy + (int)lround(v * u->scale); }
static int Ss(Ui *u, double v)
{
    int n = (int)lround(v * u->scale);
    return n < 1 ? 1 : n;
}

static void txt(Ui *u, int x, int baseline, int px, uint32_t col, const char *s)
{
    font_draw(&u->g, u->font, Sx(u, x), Sy(u, baseline), Ss(u, px), col, s);
}

static int tw(Ui *u, int px, const char *s)
{
    return font_text_width(u->font, s, Ss(u, px));
}

static void txt_center(Ui *u, int cx, int baseline, int px, uint32_t col, const char *s)
{
    int w = tw(u, px, s);
    font_draw(&u->g, u->font, Sx(u, cx) - w / 2, Sy(u, baseline), Ss(u, px), col, s);
}

static void txt_right(Ui *u, int rx, int baseline, int px, uint32_t col, const char *s)
{
    int w = tw(u, px, s);
    font_draw(&u->g, u->font, Sx(u, rx) - w, Sy(u, baseline), Ss(u, px), col, s);
}

static void txt_px(Ui *u, int x, int baseline, int px, uint32_t col, const char *s)
{
    font_draw(&u->g, u->font, x, baseline, px, col, s);
}

static void txt_clip_px(Ui *u, int x, int baseline, int px, uint32_t col,
                        const char *s, int xmin, int xmax)
{
    uint32_t cp;
    while (*s) {
        int n = utf8_decode(s, &cp);
        if (n <= 0) {
            s++;
            continue;
        }
        int w = font_char_width(u->font, cp, px);
        if (x >= xmin && x + w <= xmax) {
            font_draw_char(&u->g, u->font, x, baseline, px, col, cp);
        }
        x += w;
        if (x > xmax + w) {
            break;
        }
        s += n;
    }
}


static void toast(Ui *u, uint32_t color, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(u->toast, sizeof(u->toast), fmt, ap);
    va_end(ap);
    u->toast_color = color;
    u->toast_until = u->now_ms + 3200;
    u->needs_render = 1;
}

static void set_modal(Ui *u, Modal m, const char *title, const char *text)
{
    u->modal = m;
    snprintf(u->modal_title, sizeof(u->modal_title), "%s", title ? title : "");
    snprintf(u->modal_text, sizeof(u->modal_text), "%s", text ? text : "");
    u->modal_err[0] = '\0';
    u->needs_render = 1;
}

static void usb_reset_file(Ui *u)
{
    free(u->usb_data);
    u->usb_data = NULL;
    u->usb_data_len = 0;
    u->usb_file_name[0] = '\0';
    u->usb_file_rel[0] = '\0';
    u->usb_file_type[0] = '\0';
    u->usb_file_w = u->usb_file_h = 0;
    u->usb_source_has_alpha = 0;
}

static void usb_release(Ui *u)
{
    if (u->usb_mounted && u->usb_mount[0]) {
        char err[256] = "";
        if (usb_umount(u->usb_mount, err, sizeof(err)) < 0) {
            storage_log(u->cfg, "USB 卸载失败：%s", err);
        } else {
            storage_log(u->cfg, "USB 已只读卸载，可以安全拔出");
        }
        u->usb_mounted = 0;
        u->usb_mount[0] = '\0';
    }
    usb_reset_file(u);
    u->usb_stage = USB_STAGE_PARTITION;
    u->usb_entry_count = 0;
    u->usb_entry_sel = u->usb_entry_scroll = 0;
    u->usb_cwd[0] = '\0';
}

static void close_modal(Ui *u)
{
    if (u->modal == MODAL_USB) {
        usb_release(u);
    }
    u->modal = MODAL_NONE;
    if (u->logo_preview.rgba) {
        image_free(&u->logo_preview);
    }
    u->has_preview = 0;
    u->needs_render = 1;
}

static void reset_lock_timer(Ui *u)
{
    u->lock_deadline = u->now_ms + (uint64_t)u->cfg->timeout_sec * 1000u;
}

static void back_to_warning(Ui *u, const char *msg)
{    u->screen = SCR_WARNING;
    u->editing = 0;
    free(u->edit);
    u->edit = NULL;
    u->edit_len = u->edit_cursor = u->edit_scroll = 0;
    if (u->modal != MODAL_NONE) {
        close_modal(u);
    }
    ime_reset_composition(&u->ime);
    if (msg && msg[0]) {
        toast(u, COL_AMBER, "%s", msg);
    }
    u->needs_render = 1;
}

static void reload_mode_logo(Ui *u);

static void reload_config(Ui *u)
{
    char dir[512];
    int ram = u->cfg->ram_mode;
    snprintf(dir, sizeof(dir), "%s", u->cfg->data_dir);
    if (config_load(u->cfg, u->cfg->config_path) < 0) {
        config_defaults(u->cfg);
        config_set_datadir(u->cfg, dir, ram ? 0 : 1);
    }
    reload_mode_logo(u);
    u->dirty = 0;
}

/* ------------------------------------------------------------------ */
/* Asset and data helpers                                             */
/* ------------------------------------------------------------------ */

static Image *builtin_logo_image(Ui *u, int idx)
{
    if (idx == 1 && u->has_gb) {
        return &u->logo_gb;
    }
    if (idx == 2 && u->has_login) {
        return &u->logo_login;
    }
    if (u->has_default) {
        return &u->logo_default;
    }
    if (u->has_gb) {
        return &u->logo_gb;
    }
    if (u->has_login) {
        return &u->logo_login;
    }
    return NULL;
}

static int mode_logo_path(const Config *cfg, int mode, char *out, size_t n)
{
    out[0] = '\0';
    if (mode < 0 || mode >= WARN_MODE_COUNT) {
        return 0;
    }
    const char *f = cfg->mode[mode].logo;
    if (!f[0]) {
        return 0;
    }
    snprintf(out, n, "%s/%s", cfg->data_dir, f);
    return 1;
}

static void reload_mode_logo(Ui *u)
{
    if (u->has_mode_logo) {
        image_free(&u->mode_logo);
        u->has_mode_logo = 0;
    }
    u->mode_logo_loaded[0] = '\0';
    char path[600];
    if (mode_logo_path(u->cfg, u->cfg->warning_mode, path, sizeof(path))) {
        if (image_load(path, &u->mode_logo, 4096, 8 * 1024 * 1024) == 0) {
            u->has_mode_logo = 1;
            snprintf(u->mode_logo_loaded, sizeof(u->mode_logo_loaded), "%s", path);
        }
    }
    u->needs_render = 1;
}

static Image *mode_logo_image(Ui *u, int mode)
{
    const WarnMode *m = &u->cfg->mode[mode];
    if (m->logo[0]) {
        if (mode == u->cfg->warning_mode && u->has_mode_logo) {
            return &u->mode_logo;
        }
        /* A missing or corrupt custom image falls back to the default
           built-in logo of that mode, not to another mode's page. */
        return builtin_logo_image(u, mode == WARN_MODE_COMPLIANCE ? 1 : 0);
    }
    return builtin_logo_image(u, m->logo_builtin);
}

static int logo_files_scan(Ui *u)
{
    u->logo_count = 0;
    snprintf(u->logo_names[u->logo_count++], sizeof(u->logo_names[0]), "%s", "Logo.png");
    snprintf(u->logo_names[u->logo_count++], sizeof(u->logo_names[0]), "%s", "GB.png");
    snprintf(u->logo_names[u->logo_count++], sizeof(u->logo_names[0]), "%s", "Login.png");
    DIR *d = opendir(u->cfg->logo_dir);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL && u->logo_count < 64) {
            if (de->d_name[0] == '.') {
                continue;
            }
            if (!has_suffix_nocase(de->d_name, ".png") &&
                !has_suffix_nocase(de->d_name, ".jpg") &&
                !has_suffix_nocase(de->d_name, ".jpeg") &&
                !has_suffix_nocase(de->d_name, ".ico") &&
                !has_suffix_nocase(de->d_name, ".bmp")) {
                continue;
            }
            snprintf(u->logo_names[u->logo_count++], sizeof(u->logo_names[0]),
                     "%s", de->d_name);
        }
        closedir(d);
    }
    return u->logo_count;
}

static void load_logo_preview(Ui *u, int index)
{
    if (u->has_preview) {
        image_free(&u->logo_preview);
        u->has_preview = 0;
    }
    u->preview_index = index;
    char path[600];
    if (index == 0) {
        snprintf(path, sizeof(path), "%s/Logo.png", u->asset_dir);
        if (image_load(path, &u->logo_preview, 4096, 8 * 1024 * 1024) == 0) {
            u->has_preview = 1;
        }
        return;
    }
    if (index == 1) {
        snprintf(path, sizeof(path), "%s/GB.png", u->asset_dir);
        if (image_load(path, &u->logo_preview, 4096, 8 * 1024 * 1024) == 0) {
            u->has_preview = 1;
        }
        return;
    }
    if (index == 2) {
        snprintf(path, sizeof(path), "%s/Login.png", u->asset_dir);
        if (image_load(path, &u->logo_preview, 4096, 8 * 1024 * 1024) == 0) {
            u->has_preview = 1;
        }
        return;
    }
    if (index < 0 || index >= u->logo_count || !u->logo_names[index][0]) {
        return;
    }
    snprintf(path, sizeof(path), "%s/%s", u->cfg->logo_dir, u->logo_names[index]);
    if (image_load(path, &u->logo_preview, 4096, 4 * 1024 * 1024) == 0) {
        u->has_preview = 1;
    }
}

static void load_logs(Ui *u)
{
    for (int i = 0; i < u->log_count; i++) {
        free(u->log_lines[i]);
    }
    free(u->log_lines);
    u->log_lines = NULL;
    u->log_count = 0;
    u->log_scroll = 0;
    size_t len = 0;
    char *data = read_file(u->cfg->log_path, &len, 512 * 1024);
    if (!data) {
        return;
    }
    char **lines = NULL;
    int cap = 0, n = 0;
    char *save = NULL;
    for (char *line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            lines = xrealloc(lines, (size_t)cap * sizeof(char *));
        }
        lines[n++] = xstrdup(line);
    }
    free(data);
    if (n > 400) {
        for (int i = 0; i < n - 400; i++) {
            free(lines[i]);
        }
        memmove(lines, lines + n - 400, 400 * sizeof(char *));
        n = 400;
    }
    u->log_lines = lines;
    u->log_count = n;
}

static int is_ascii_printable(uint32_t ch)
{
    return ch >= 32 && ch <= 126;
}

/* ------------------------------------------------------------------ */
/* Edit buffer                                                        */
/* ------------------------------------------------------------------ */

static int save_mode_change(Ui *u, const char *what);

static void edit_insert_raw(Ui *u, const char *text, int bytes)
{
    int add_chars = (int)utf8_strlen(text);
    int cur_chars = (int)utf8_strlen(u->edit ? u->edit : "");
    int maxlen = u->edit_maxchars > 0 ? u->edit_maxchars
                                      : config_field_maxlen(u->sel);
    if (cur_chars + add_chars > maxlen) {
        toast(u, COL_AMBER, "已达到长度上限 %d 字符 / Length limit reached", maxlen);
        return;
    }
    int cap = u->edit_cap ? (int)u->edit_cap : 4000;
    if (u->edit_len + bytes >= cap) {
        toast(u, COL_AMBER, "已达到长度上限 / Length limit reached");
        return;
    }
    memmove(u->edit + u->edit_cursor + bytes, u->edit + u->edit_cursor,
            (size_t)(u->edit_len - u->edit_cursor + 1));
    memcpy(u->edit + u->edit_cursor, text, (size_t)bytes);
    u->edit_len += bytes;
    u->edit_cursor += bytes;
    u->needs_render = 1;
}

static void edit_insert_cp(Ui *u, uint32_t cp)
{
    char buf[4];
    int n = utf8_encode(cp, buf);
    if (n > 0) {
        edit_insert_raw(u, buf, n);
    }
}

static int prev_cp_start(const char *s, int pos)
{
    if (pos <= 0) {
        return 0;
    }
    pos--;
    while (pos > 0 && ((unsigned char)s[pos] & 0xC0) == 0x80) {
        pos--;
    }
    return pos;
}

static int next_cp_end(const char *s, int len, int pos)
{
    if (pos >= len) {
        return len;
    }
    pos++;
    while (pos < len && ((unsigned char)s[pos] & 0xC0) == 0x80) {
        pos++;
    }
    return pos;
}

static char *edit_buffer_new(const char *src)
{
    char *buf = xcalloc(1, 4096);
    if (src) {
        size_t n = strlen(src);
        if (n > 4095) {
            n = 4095;
        }
        memcpy(buf, src, n);
        buf[n] = '\0';
    }
    return buf;
}

static void start_edit(Ui *u)
{
    if (u->tab != TAB_INFO || u->sel < 0 || u->sel >= FLD_COUNT) {
        return;
    }
    free(u->edit);
    u->edit = edit_buffer_new(u->cfg->field[u->sel] ? u->cfg->field[u->sel] : "");
    u->edit_len = (int)strlen(u->edit);
    u->edit_cursor = u->edit_len;
    u->edit_scroll = 0;
    u->edit_dst = NULL;
    u->edit_cap = 0;
    u->edit_maxchars = 0;
    u->edit_save_mode = 0;
    u->edit_label[0] = '\0';
    u->editing = 1;
    u->needs_render = 1;
}

static void start_text_edit(Ui *u, char *dst, size_t cap, int maxchars,
                            const char *label)
{
    if (!dst || cap < 2) {
        return;
    }
    free(u->edit);
    u->edit = edit_buffer_new(dst);
    u->edit_len = (int)strlen(u->edit);
    u->edit_cursor = u->edit_len;
    u->edit_scroll = 0;
    u->edit_dst = dst;
    u->edit_cap = cap;
    u->edit_maxchars = maxchars;
    u->edit_save_mode = 1;
    snprintf(u->edit_label, sizeof(u->edit_label), "%s", label ? label : "");
    u->editing = 1;
    u->needs_render = 1;
    ime_reset_composition(&u->ime);
}

static int edit_changed_value(Ui *u)
{
    const char *old = u->edit_dst ? u->edit_dst
                                 : (u->cfg->field[u->sel] ? u->cfg->field[u->sel] : "");
    return strcmp(old, u->edit ? u->edit : "") != 0;
}

static int text_is_blank(const char *s)
{
    uint32_t cp;
    if (!s) {
        return 1;
    }
    while (*s) {
        int n = utf8_decode(s, &cp);
        if (n <= 0) {
            return 0;
        }
        if (cp != ' ' && cp != '\t' && cp != '\r' && cp != '\n' && cp != 0x3000) {
            return 0;
        }
        s += n;
    }
    return 1;
}

static int edit_target_required(Ui *u, const char *dst)
{
    for (int m = 0; m < WARN_MODE_COUNT; m++) {
        WarnMode *wm = &u->cfg->mode[m];
        if (dst == wm->title_zh && m == WARN_MODE_DISABLED) {
            return 1;
        }
        if (dst == wm->decl_zh && m == WARN_MODE_COMPLIANCE) {
            return 1;
        }
        if (dst == wm->hint_zh) {
            return 1;
        }
        for (int f = 0; f < FLD_COUNT; f++) {
            if (dst == wm->label_zh[f] || dst == wm->label_en[f]) {
                return 1;
            }
        }
    }
    return 0;
}

static void clear_edit_state(Ui *u)
{
    u->editing = 0;
    free(u->edit);
    u->edit = NULL;
    u->edit_len = u->edit_cursor = u->edit_scroll = 0;
    u->edit_dst = NULL;
    u->edit_cap = 0;
    u->edit_maxchars = 0;
    u->edit_save_mode = 0;
    ime_reset_composition(&u->ime);
    u->needs_render = 1;
}

static void commit_edit(Ui *u)
{
    if (!u->editing) {
        return;
    }
    int changed = edit_changed_value(u);
    char what[240];
    snprintf(what, sizeof(what), "修改%s%s", u->edit_label[0] ? u->edit_label : "显示模式文字",
             u->edit_save_mode ? "" : "");
    int mode_edit = u->edit_save_mode;
    if (u->edit_dst) {
        if (changed && edit_target_required(u, u->edit_dst) &&
            text_is_blank(u->edit)) {
            toast(u, COL_AMBER, "此项为必填，不能为空 / This field is required");
            u->needs_render = 1;
            return;
        }
        if (changed) {
            size_t n = strlen(u->edit ? u->edit : "");
            if (n < u->edit_cap) {
                memcpy(u->edit_dst, u->edit ? u->edit : "", n + 1);
                u->dirty = 1;
            }
        }
    } else if (changed) {
        free(u->cfg->field[u->sel]);
        u->cfg->field[u->sel] = xstrdup(u->edit ? u->edit : "");
        u->dirty = 1;
    }
    clear_edit_state(u);
    if (mode_edit && changed) {
        save_mode_change(u, what);
    }
}

static void cancel_edit(Ui *u)
{
    clear_edit_state(u);
}

/* ------------------------------------------------------------------ */
/* Saving and logging                                                 */
/* ------------------------------------------------------------------ */

static void log_field_values(Ui *u)
{
    Str s;
    str_init(&s);
    for (int i = 0; i < FLD_COUNT; i++) {
        char val[128];
        const char *v = u->cfg->field[i] ? u->cfg->field[i] : "";
        size_t bytes = utf8_prefix_bytes(v, 32);
        snprintf(val, sizeof(val), "%.*s", (int)bytes, v);
        str_append_cstr(&s, config_field_key(i));
        str_append_cstr(&s, "=");
        str_append_cstr(&s, val);
        if (i + 1 < FLD_COUNT) {
            str_append_cstr(&s, "; ");
        }
    }
    storage_log(u->cfg, "保存设备信息: %s", s.s);
    str_free(&s);
}

static int perform_save(Ui *u, int log_fields)
{
    int bad = -1;
    char err[300] = "";
    if (config_validate(u->cfg, &bad, err, sizeof(err)) < 0) {
        if (bad >= 0) {
            u->tab = TAB_INFO;
            u->sel = bad;
        }
        toast(u, COL_ACCENT, "%s", err);
        storage_log(u->cfg, "保存被拒绝: %s", err);
        return -1;
    }
    if (config_save(u->cfg) < 0) {
        toast(u, COL_ACCENT, "保存失败，请检查持久化存储 / Save failed");
        storage_log(u->cfg, "保存配置失败: %s", strerror(errno));
        return -1;
    }
    u->dirty = 0;
    if (log_fields) {
        log_field_values(u);
    }
    if (u->cfg->ram_mode) {
        toast(u, COL_AMBER,
              "已保存到内存；重启后丢失 / Saved in RAM only (not persistent)");
    } else {
        toast(u, COL_GREEN, "已保存 / Changes saved");
    }
    return 0;
}

static void request_save(Ui *u)
{
    if (u->editing) {
        if (ime_visible(&u->ime)) {
            toast(u, COL_AMBER, "请先完成拼音输入 / Finish IME composition first");
            return;
        }
        commit_edit(u);
    }
    int bad = -1;
    char err[300] = "";
    if (config_validate(u->cfg, &bad, err, sizeof(err)) < 0) {
        if (bad >= 0) {
            u->tab = TAB_INFO;
            u->sel = bad;
        }
        toast(u, COL_ACCENT, "%s", err);
        return;
    }
    set_modal(u, MODAL_CONFIRM_SAVE, "确认保存 / Confirm save",
              "将保存设备归属信息与显示设置。保存后立即写入持久化存储。\n"
              "Save device information and display settings to persistent storage?");
}

static void request_reboot(Ui *u)
{
    set_modal(u, MODAL_CONFIRM_REBOOT, "重启设备 / Reboot device",
              "确认重启本机？重启后将自动返回警示页。\n"
              "Reboot this device? The warning page will be shown again after reboot.");
}

static void do_reboot(Ui *u)
{
    storage_log(u->cfg, "管理员请求重启设备");
    if (u->cfg->ram_mode) {
        /* nothing to flush */
    }
    sync();
    u->reboot = 1;
    u->quit = 1;
}

static void request_poweroff(Ui *u)
{
    set_modal(u, MODAL_CONFIRM_POWEROFF, "关机 / Power off",
              "确认关闭本机？关闭前会先保存当前配置，然后安全切断电源。\n"
              "Power off this device? Configuration is saved before shutdown.\n"
              "30 秒内未确认将自动取消 / Cancels automatically after 30 seconds");
    u->warn_deadline = u->now_ms + (uint64_t)WARN_CONFIRM_SECONDS * 1000u;
}

static void do_poweroff(Ui *u)
{
    storage_log(u->cfg, "管理员请求关闭设备");
    sync();
    /* Running as root in the initial PID namespace: ask the kernel to power
       the machine off directly so a failure can still be reported. */
    if (reboot(RB_POWER_OFF) < 0) {
        int e = errno;
        storage_log(u->cfg, "关机失败: %s", strerror(e));
        set_modal(u, MODAL_MESSAGE, "关机失败 / Power-off failed",
                  "系统无法关闭电源，可能是固件未提供 ACPI 关机支持。\n"
                  "请长按电源键关机，或检查 BIOS/UEFI 电源管理设置。\n"
                  "Unable to power off. Check ACPI/firmware power management.");
        toast(u, COL_ACCENT, "关机失败 / Power-off failed");
        return;
    }
    u->poweroff = 1;
    u->quit = 1;
}

static void request_warning_action(Ui *u, int poweroff)
{
    if (u->modal != MODAL_NONE) {
        return;
    }
    if (poweroff) {
        set_modal(u, MODAL_WARN_POWEROFF, "确认关机 / Confirm power-off",
                  "警示页关机快捷键已触发。");
    } else {
        set_modal(u, MODAL_WARN_REBOOT, "确认重启 / Confirm restart",
                  "警示页重启快捷键已触发。");
    }
    u->warn_deadline = u->now_ms + (uint64_t)WARN_CONFIRM_SECONDS * 1000u;
    storage_log(u->cfg, "警示页快捷键请求%s，等待确认",
                poweroff ? "关机" : "重启");
}

static void confirm_warning_action(Ui *u, int poweroff)
{
    if (poweroff) {
        storage_log(u->cfg, "警示页确认关机");
        sync();
        if (reboot(RB_POWER_OFF) < 0) {
            int e = errno;
            storage_log(u->cfg, "警示页关机失败: %s", strerror(e));
            set_modal(u, MODAL_MESSAGE, "关机失败 / Power-off failed",
                      "系统无法关闭电源，可能是固件未提供 ACPI 关机支持。\n"
                      "请长按电源键关机，或检查 BIOS/UEFI 电源管理设置。\n"
                      "Unable to power off. Check ACPI/firmware power management.");
            return;
        }
        u->poweroff = 1;
        u->quit = 1;
    } else {
        do_reboot(u);
        u->screen = SCR_WARNING;
        /* do_reboot exits the UI loop; PID 1 performs the actual reboot. */
    }
}

static void do_install(Ui *u)
{
    storage_log(u->cfg, "管理员请求安装系统到硬盘");
    sync();
    u->install = 1;
    u->quit = 1;
}

static void security_changed(Ui *u, const char *what)
{
    if (config_save(u->cfg) == 0) {
        u->dirty = 0;
        storage_log(u->cfg, "%s", what);
        toast(u, COL_GREEN, "设置已保存 / Setting saved");
    } else {
        u->dirty = 1;
        storage_log(u->cfg, "保存设置失败: %s", what);
        toast(u, COL_ACCENT, "保存失败 / Save failed");
    }
}

static int save_mode_change(Ui *u, const char *what)
{
    if (config_save(u->cfg) == 0) {
        u->dirty = 0;
        storage_log(u->cfg, "%s", what);
        toast(u, COL_GREEN, "显示模式设置已保存 / Display mode saved");
        return 0;
    }
    u->dirty = 1;
    storage_log(u->cfg, "保存显示模式设置失败: %s", what);
    toast(u, COL_ACCENT, "保存失败，请检查持久化存储 / Save failed");
    return -1;
}

/* ------------------------------------------------------------------ */
/* Password flows                                                     */
/* ------------------------------------------------------------------ */

static int password_strength_ok(const char *pw, char *err, size_t errn)
{
    size_t n = strlen(pw);
    if (n < TDA_MIN_PASSWORD) {
        snprintf(err, errn, "新密码至少 8 位 / At least 8 characters");
        return 0;
    }
    if (n > TDA_MAX_PASSWORD) {
        snprintf(err, errn, "新密码最多 64 位 / At most 64 characters");
        return 0;
    }
    int lower = 0, upper = 0, digit = 0, other = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)pw[i];
        if (c == ' ' || c < 0x21 || c > 0x7E) {
            snprintf(err, errn, "密码仅支持可见 ASCII 字符 / Visible ASCII only");
            return 0;
        }
        if (c >= 'a' && c <= 'z') lower = 1;
        else if (c >= 'A' && c <= 'Z') upper = 1;
        else if (c >= '0' && c <= '9') digit = 1;
        else other = 1;
    }
    int classes = lower + upper + digit + other;
    if (classes < 2) {
        snprintf(err, errn, "密码需包含字母和数字等至少两类字符 / Use at least two character classes");
        return 0;
    }
    return 1;
}

static void submit_password_change(Ui *u)
{
    char err[300] = "";
    if (!config_password_verify(u->cfg, u->pw_current)) {
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "当前密码不正确 / Current password is incorrect");
        u->pw_focus = 0;
        return;
    }
    if (!password_strength_ok(u->pw_new, err, sizeof(err))) {
        snprintf(u->modal_err, sizeof(u->modal_err), "%s", err);
        u->pw_focus = 1;
        return;
    }
    if (strcmp(u->pw_new, u->pw_confirm) != 0) {
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "两次输入的新密码不一致 / New passwords do not match");
        u->pw_focus = 2;
        return;
    }
    if (strcmp(u->pw_new, u->pw_current) == 0) {
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "新密码不能与当前密码相同 / New password must differ");
        u->pw_focus = 1;
        return;
    }
    config_password_set(u->cfg, u->pw_new);
    if (config_save(u->cfg) == 0) {
        u->dirty = 0;
        storage_log(u->cfg, "管理密码已修改");
        toast(u, COL_GREEN, "管理密码已修改 / Password changed");
    } else {
        u->dirty = 1;
        storage_log(u->cfg, "管理密码已修改但保存失败");
        toast(u, COL_ACCENT, "密码已修改但写入失败 / Password changed but not saved");
    }
    u->pw_current[0] = u->pw_new[0] = u->pw_confirm[0] = '\0';
    u->pw_len[0] = u->pw_len[1] = u->pw_len[2] = 0;
    close_modal(u);
}

/* ------------------------------------------------------------------ */
/* Warning screen                                                     */
/* ------------------------------------------------------------------ */

static void decode_breaks(const char *src, char *dst, size_t cap)
{
    size_t j = 0;
    const char *p = src ? src : "";
    while (*p && j + 1 < cap) {
        if (p[0] == '\\' && p[1] == 'n') {
            dst[j++] = '\n';
            p += 2;
            continue;
        }
        dst[j++] = *p++;
    }
    dst[j] = '\0';
}

static void format_shortcut_hint(const char *tmpl, const char *poweroff,
                                 const char *reboot, char *out, size_t n)
{
    const char *t = tmpl ? tmpl : "";
    size_t j = 0;
    int used = 0;
    while (*t && j + 1 < n) {
        if (t[0] == '%' && t[1] == 's' && used < 2) {
            const char *v = used == 0 ? poweroff : reboot;
            used++;
            size_t l = strlen(v);
            if (j + l >= n) {
                break;
            }
            memcpy(out + j, v, l);
            j += l;
            t += 2;
            continue;
        }
        out[j++] = *t++;
    }
    out[j] = '\0';
}

static void draw_logo_fit(Ui *u, Image *img, int cx, int top,
                          double max_w, double max_h)
{
    if (!img || img->w <= 0 || img->h <= 0) {
        return;
    }
    double k = (double)Ss(u, max_w) / img->w;
    double ky = (double)Ss(u, max_h) / img->h;
    if (ky < k) {
        k = ky;
    }
    int w = (int)lround(img->w * k);
    int h = (int)lround(img->h * k);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    int x = Sx(u, cx) - w / 2;
    int y = Sy(u, top);
    gfx_image_rgba(&u->g, x, y, w, h, img->rgba, img->w, img->h);
}

static void draw_logo_box(Ui *u, Image *img, int x, int y, int w, int h, int align)
{
    if (!img || img->w <= 0 || img->h <= 0) {
        return;
    }
    int boxw = Ss(u, w);
    int boxh = Ss(u, h);
    double k = (double)boxw / img->w;
    double ky = (double)boxh / img->h;
    if (ky < k) {
        k = ky;
    }
    int dw = (int)lround(img->w * k);
    int dh = (int)lround(img->h * k);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    int dx = Sx(u, x);
    if (align == WARN_ALIGN_CENTER) {
        dx += (boxw - dw) / 2;
    } else if (align == WARN_ALIGN_RIGHT) {
        dx += boxw - dw;
    }
    gfx_image_rgba(&u->g, dx, Sy(u, y), dw, dh, img->rgba, img->w, img->h);
}

static void draw_login_logo(Ui *u)
{
    Image *img = u->has_login ? &u->logo_login
                              : (u->has_default ? &u->logo_default : NULL);
    draw_logo_fit(u, img, 960, 74, 300, 180);
}

static void draw_line_text(Ui *u, int x, int y, int w, int px, int align,
                           unsigned color, const char *text)
{
    if (!text || !*text) {
        return;
    }
    char decoded[1024];
    decode_breaks(text, decoded, sizeof(decoded));
    char **lines = NULL;
    int n = font_wrap(u->font, decoded, Ss(u, px), Ss(u, w), &lines, 1, "…");
    if (n <= 0) {
        free(lines);
        return;
    }
    int left = Sx(u, x);
    int boxw = Ss(u, w);
    int lw = font_text_width(u->font, lines[0], Ss(u, px));
    if (align == WARN_ALIGN_CENTER) {
        left += (boxw - lw) / 2;
    } else if (align == WARN_ALIGN_RIGHT) {
        left += boxw - lw;
    }
    font_draw(&u->g, u->font, left, Sy(u, y + px), Ss(u, px), color, lines[0]);
    free(lines[0]);
    free(lines);
}

static void draw_text_box(Ui *u, int x, int y, int w, int h, int px, int align,
                          unsigned color, int gap, int wrap,
                          const char *zh, const char *en);

static int estimate_wrapped_lines(Ui *u, const char *text, int px, int w)
{
    int lines = 1;
    int cur = 0;
    int maxw = Ss(u, w);
    uint32_t cp;
    while (*text) {
        int n = utf8_decode(text, &cp);
        if (n <= 0) {
            text++;
            continue;
        }
        text += n;
        if (cp == '\n') {
            lines++;
            cur = 0;
            continue;
        }
        int cw = font_char_width(u->font, cp, Ss(u, px));
        if (cur > 0 && cur + cw > maxw) {
            lines++;
            cur = 0;
        }
        cur += cw;
    }
    return lines;
}

static void draw_text_fit(Ui *u, int x, int y, int w, int h, int maxpx,
                         int align, unsigned color, const char *text)
{
    char decoded[1024];
    decode_breaks(text, decoded, sizeof(decoded));
    int chosen = 48;
    for (int px = maxpx; px >= 48; px -= 4) {
        int step = px * 110 / 100;
        if (step < px) {
            step = px;
        }
        int lines = estimate_wrapped_lines(u, decoded, px, w);
        if (lines * step <= h) {
            chosen = px;
            break;
        }
    }
    draw_text_box(u, x, y, w, h, chosen, align, color, 110, 1, decoded, "");
}

static void draw_text_box(Ui *u, int x, int y, int w, int h, int px, int align,
                          unsigned color, int gap, int wrap,
                          const char *zh, const char *en)
{
    char z[1024], e[1024];
    decode_breaks(zh, z, sizeof(z));
    decode_breaks(en, e, sizeof(e));
    int step = px * (gap > 0 ? gap : 120) / 100;
    if (step < px) {
        step = px;
    }
    int maxz = h / step;
    if (maxz < 1) {
        maxz = 1;
    }
    if (!wrap) {
        maxz = 1;
    }
    int used = 0;
    if (z[0]) {
        char **lines = NULL;
        int n = font_wrap(u->font, z, Ss(u, px), Ss(u, w), &lines, maxz, "…");
        for (int i = 0; i < n; i++) {
            draw_line_text(u, x, y + i * step, w, px, align, color, lines[i]);
            free(lines[i]);
        }
        used = n;
        free(lines);
    }
    if (e[0]) {
        int epx = z[0] ? px * 62 / 100 : px;
        if (epx < 9) {
            epx = 9;
        }
        int estep = epx * (gap > 0 ? gap : 120) / 100;
        if (estep < epx) {
            estep = epx;
        }
        int rem = h - used * step;
        int maxe = rem / estep;
        if (maxe < 1) {
            maxe = 1;
        }
        if (!wrap) {
            maxe = 1;
        }
        char **lines = NULL;
        int n = font_wrap(u->font, e, Ss(u, epx), Ss(u, w), &lines, maxe, "…");
        for (int i = 0; i < n; i++) {
            draw_line_text(u, x, y + used * step + i * estep, w, epx, align,
                           color, lines[i]);
            free(lines[i]);
        }
        free(lines);
    }
}

static void join_bilingual(char *out, size_t n, const char *zh, const char *en)
{
    int hz = zh && *zh;
    int he = en && *en;
    if (hz && he) {
        snprintf(out, n, "%s / %s", zh, en);
    } else if (hz) {
        snprintf(out, n, "%s", zh);
    } else if (he) {
        snprintf(out, n, "%s", en);
    } else {
        out[0] = '\0';
    }
}

static void draw_field_block(Ui *u, WarnMode *m, int x, int y, int w, int fld,
                             int value_px, int max_lines)
{
    char label[160];
    join_bilingual(label, sizeof(label), m->label_zh[fld], m->label_en[fld]);
    txt(u, x, y, 21, COL_MUTED, label);
    const char *v = u->cfg->field[fld];
    int baseline = y + 44;
    if (!v || !*v) {
        char empty[160];
        join_bilingual(empty, sizeof(empty), m->empty_zh, m->empty_en);
        txt(u, x, baseline, value_px - 4, COL_DIM, empty);
        return;
    }
    char **lines = NULL;
    int n = font_wrap(u->font, v, Ss(u, value_px), Ss(u, w), &lines,
                      max_lines, "…");
    int step = (int)(value_px * 1.22);
    for (int i = 0; i < n; i++) {
        txt(u, x, baseline + i * step, value_px, COL_TEXT, lines[i]);
        free(lines[i]);
    }
    free(lines);
}

static void draw_custom_field(Ui *u, WarnMode *m, WarnElem *e)
{
    int fld = e->fld;
    if (fld < 0 || fld >= FLD_COUNT) {
        fld = 0;
    }
    const char *lzh = e->zh[0] ? e->zh : m->label_zh[fld];
    const char *len = e->en[0] ? e->en : m->label_en[fld];
    int lpx = e->px * 55 / 100;
    if (lpx < 9) {
        lpx = 9;
    }
    char label[2048];
    join_bilingual(label, sizeof(label), lzh, len);
    draw_line_text(u, e->x, e->y, e->w, lpx, e->align, e->color, label);
    int lstep = lpx * (e->gap > 0 ? e->gap : 120) / 100;
    if (lstep < lpx) {
        lstep = lpx;
    }
    const char *v = u->cfg->field[fld];
    char empty[256];
    const char *text = v;
    unsigned color = e->color;
    if (!v || !*v) {
        join_bilingual(empty, sizeof(empty), m->empty_zh, m->empty_en);
        text = empty;
        color = COL_DIM;
    }
    draw_text_box(u, e->x, e->y + lstep, e->w,
                  e->h - lstep > 20 ? e->h - lstep : 20,
                  e->px, e->align, color, e->gap, e->wrap, text, "");
}

static void draw_custom_element(Ui *u, WarnMode *m, WarnElem *e)
{
    if (!e->show) {
        return;
    }
    switch (e->type) {
    case WARN_ELEM_LOGO:
        draw_logo_box(u, mode_logo_image(u, WARN_MODE_CUSTOM), e->x, e->y,
                      e->w, e->h, e->align);
        break;
    case WARN_ELEM_TITLE: {
        const char *zh = e->zh[0] ? e->zh : m->title_zh;
        const char *en = e->en[0] ? e->en : m->title_en;
        draw_text_box(u, e->x, e->y, e->w, e->h, e->px, e->align, e->color,
                      e->gap, e->wrap, zh, en);
        break;
    }
    case WARN_ELEM_DECLARATION: {
        const char *zh = e->zh[0] ? e->zh : m->decl_zh;
        const char *en = e->en[0] ? e->en : m->decl_en;
        draw_text_box(u, e->x, e->y, e->w, e->h, e->px, e->align, e->color,
                      e->gap, e->wrap, zh, en);
        break;
    }
    case WARN_ELEM_TEXT:
        draw_text_box(u, e->x, e->y, e->w, e->h, e->px, e->align, e->color,
                      e->gap, e->wrap, e->zh, e->en);
        break;
    case WARN_ELEM_FIELD:
        draw_custom_field(u, m, e);
        break;
    case WARN_ELEM_SHORTCUT: {
        char zh[256], en[256];
        format_shortcut_hint(m->hint_zh, u->cfg->poweroff_shortcut,
                             u->cfg->reboot_shortcut, zh, sizeof(zh));
        format_shortcut_hint(m->hint_en, u->cfg->poweroff_shortcut,
                             u->cfg->reboot_shortcut, en, sizeof(en));
        draw_text_box(u, e->x, e->y, e->w, e->h, e->px, e->align, e->color,
                      e->gap, e->wrap, zh, en);
        break;
    }
    case WARN_ELEM_SYSNAME:
        draw_text_box(u, e->x, e->y, e->w, e->h, e->px, e->align, e->color,
                      e->gap, e->wrap, m->sysname, "");
        break;
    default:
        break;
    }
}

static void render_warning_disabled(Ui *u)
{
    WarnMode *m = &u->cfg->mode[WARN_MODE_DISABLED];
    gfx_fill(&u->g, 0, 0, u->g.w, Ss(u, 7), COL_ACCENT);
    draw_logo_fit(u, mode_logo_image(u, WARN_MODE_DISABLED), 960, 28, 280, 220);

    if (m->show_title && m->title_zh[0]) {
        draw_text_fit(u, 300, 254, 1320, 146, 120, WARN_ALIGN_CENTER, COL_TEXT,
                      m->title_zh);
        gfx_fill(&u->g, Sx(u, 860), Sy(u, 404), Ss(u, 200), Ss(u, 5), COL_ACCENT);
    }
    if (m->show_subtitle && m->title_en[0]) {
        draw_text_fit(u, 300, 436, 1320, 80, 54, WARN_ALIGN_CENTER, COL_WHITE_DIM,
                      m->title_en);
    }

    gfx_fill_round(&u->g, Sx(u, 210), Sy(u, 540), Ss(u, 1500), Ss(u, 450),
                   Ss(u, 26), COL_PANEL);
    gfx_outline_round(&u->g, Sx(u, 210), Sy(u, 540), Ss(u, 1500), Ss(u, 450),
                      Ss(u, 26), Ss(u, 2), COL_BORDER);

    int vis[FLD_COUNT];
    int nvis = 0;
    for (int i = 0; i < FLD_COUNT; i++) {
        if (u->cfg->show[i]) {
            vis[nvis++] = i;
        }
    }
    for (int k = 0; k < nvis; k++) {
        int col = k < 4 ? 0 : 1;
        int row = k < 4 ? k : k - 4;
        int x = col == 0 ? 266 : 1000;
        int y = 600 + row * 88;
        int fld = vis[k];
        draw_field_block(u, m, x, y, 650, fld, fld == FLD_NOTE ? 28 : 33,
                         fld == FLD_NOTE ? 3 : 2);
    }

    if (m->show_footer) {
        draw_line_text(u, 300, 1000, 1320, 18, WARN_ALIGN_CENTER, COL_MUTED,
                       m->footer_zh);
        draw_line_text(u, 510, 1024, 900, 13, WARN_ALIGN_CENTER, COL_MUTED,
                       m->footer_en);
    }

    if (!u->st->persistent) {
        txt(u, 54, 34, 17, COL_AMBER,
            "持久化存储未就绪：修改将在重启后丢失");
        txt(u, 54, 54, 14, COL_AMBER,
            "Persistence unavailable: changes will not survive reboot");
    }

    if (m->show_hint) {
        char hint[256];
        format_shortcut_hint(m->hint_zh, u->cfg->poweroff_shortcut,
                             u->cfg->reboot_shortcut, hint, sizeof(hint));
        txt_right(u, 1866, 1018, 18, COL_WHITE_DIM, hint);
    }
    if (m->show_sysname) {
        txt_right(u, 1866, 1052, 20, COL_TEXT, m->sysname);
    }
}

static void render_warning_compliance(Ui *u)
{
    WarnMode *m = &u->cfg->mode[WARN_MODE_COMPLIANCE];
    draw_logo_fit(u, mode_logo_image(u, WARN_MODE_COMPLIANCE), 960, 156, 520, 470);
    draw_text_box(u, 300, 758, 1320, 130, 28, WARN_ALIGN_CENTER, COL_TEXT,
                  155, 1, m->decl_zh, m->decl_en);
    if (m->show_hint) {
        char hint[256];
        format_shortcut_hint(m->hint_zh, u->cfg->poweroff_shortcut,
                             u->cfg->reboot_shortcut, hint, sizeof(hint));
        draw_line_text(u, 1200, 1002, 666, 21, WARN_ALIGN_RIGHT,
                       COL_WHITE_DIM, hint);
    }
}

static void render_warning_custom(Ui *u)
{
    WarnMode *m = &u->cfg->mode[WARN_MODE_CUSTOM];
    for (int i = 0; i < m->elem_count; i++) {
        draw_custom_element(u, m, &m->elems[i]);
    }
}

static void render_warning(Ui *u)
{
    gfx_gradient(&u->g, 0, 0, u->g.w, u->g.h, COL_BG_TOP, COL_BG_BOTTOM);
    if (u->cfg->warning_mode == WARN_MODE_COMPLIANCE) {
        render_warning_compliance(u);
    } else if (u->cfg->warning_mode == WARN_MODE_CUSTOM) {
        render_warning_custom(u);
    } else {
        render_warning_disabled(u);
    }
}

/* ------------------------------------------------------------------ */
/* Login screen                                                       */
/* ------------------------------------------------------------------ */

static void render_login(Ui *u)
{
    gfx_gradient(&u->g, 0, 0, u->g.w, u->g.h, COL_BG_TOP, COL_BG_BOTTOM);
    draw_login_logo(u);

    gfx_fill_round(&u->g, Sx(u, 560), Sy(u, 268), Ss(u, 800), Ss(u, 552),
                   Ss(u, 28), COL_PANEL);
    gfx_outline_round(&u->g, Sx(u, 560), Sy(u, 268), Ss(u, 800), Ss(u, 552),
                      Ss(u, 28), Ss(u, 2), COL_BORDER);

    txt_center(u, 960, 366, 42, COL_TEXT, "管理登录");
    txt_center(u, 960, 408, 24, COL_MUTED, "Administrator Login");

    uint64_t locked = u->now_ms < u->lockout_until
                      ? (u->lockout_until - u->now_ms + 999) / 1000 : 0;
    if (locked > 0) {
        char b[128];
        snprintf(b, sizeof(b), "登录已锁定，请等待 %llu 秒",
                 (unsigned long long)locked);
        txt_center(u, 960, 500, 30, COL_AMBER, b);
        txt_center(u, 960, 540, 22, COL_AMBER, "Too many failed attempts. Please wait.");
        txt_center(u, 960, 700, 20, COL_DIM, "Esc 返回警示页 / Esc to return");
        return;
    }

    txt(u, 620, 462, 20, COL_MUTED, "请输入管理密码 / Enter administrator password");
    gfx_fill_round(&u->g, Sx(u, 620), Sy(u, 480), Ss(u, 680), Ss(u, 86),
                   Ss(u, 14), COL_INPUT);
    gfx_outline_round(&u->g, Sx(u, 620), Sy(u, 480), Ss(u, 680), Ss(u, 86),
                      Ss(u, 14), Ss(u, 2), COL_BLUE);

    int x = Sx(u, 650);
    int base = Sy(u, 537);
    for (int i = 0; i < u->login_len; i++) {
        font_draw_char(&u->g, u->font, x, base, Ss(u, 30), COL_TEXT, 0x2022);
        x += Ss(u, 18);
    }
    if (((u->now_ms / 500) & 1) == 0) {
        gfx_fill(&u->g, x, Sy(u, 500), Ss(u, 2), Ss(u, 40), COL_TEXT);
    }

    if (input_caps_lock(u->input)) {
        txt_center(u, 960, 590, 17, COL_AMBER,
                   "Caps Lock 已开启：密码区分大小写 / Caps Lock is ON; passwords are case-sensitive");
    }
    if (u->login_err[0]) {
        txt_center(u, 960, 622, 22, COL_ACCENT, u->login_err);
    }
    if (u->fails > 0) {
        char b[128];
        snprintf(b, sizeof(b), "连续失败 %d / %d 次", u->fails, u->cfg->max_fails);
        txt_center(u, 960, 658, 19, COL_AMBER, b);
    }
    txt_center(u, 960, 704, 20, COL_DIM,
               "Enter 登录 · Esc 返回警示页 / Enter to sign in · Esc to return");
    txt_center(u, 960, 750, 17, COL_DIM,
               "连续输错将临时锁定登录 / Repeated failures trigger a temporary lockout");
}

/* ------------------------------------------------------------------ */
/* Admin: shared chrome                                               */
/* ------------------------------------------------------------------ */

static void draw_toast(Ui *u)
{
    /* Keep the warning/login pages free of transient admin overlays. */
    if (u->screen == SCR_WARNING) {
        return;
    }
    if (!u->toast[0] || u->now_ms >= u->toast_until) {
        return;
    }
    int px = Ss(u, 21);
    int w = font_text_width(u->font, u->toast, px);
    int bw = w + Ss(u, 64);
    int maxw = Ss(u, 1500);
    if (bw > maxw) {
        bw = maxw;
    }
    int x, y;
    if (u->screen == SCR_ADMIN) {
        x = Sx(u, 1866) - bw;
        y = Sy(u, 104);
    } else if (u->screen == SCR_WARNING) {
        x = (u->g.w - bw) / 2;
        y = Sy(u, 1002);
    } else {
        x = (u->g.w - bw) / 2;
        y = Sy(u, 980);
    }
    int h = Ss(u, 56);
    gfx_fill_round(&u->g, x, y, bw, h, Ss(u, 12), 0xEE1B2638u);
    gfx_outline_round(&u->g, x, y, bw, h, Ss(u, 12), Ss(u, 1), u->toast_color);
    txt_clip_px(u, x + Ss(u, 32), y + Ss(u, 36), px, u->toast_color,
                u->toast, x + Ss(u, 20), x + bw - Ss(u, 20));
}

static void draw_admin_header(Ui *u)
{
    gfx_fill(&u->g, 0, Sy(u, 0), u->g.w, Ss(u, 96), 0xFF0C1320u);
    gfx_hline(&u->g, 0, Sy(u, 95), u->g.w, COL_BORDER);
    txt(u, 54, 61, 36, COL_TEXT, "设备信息管理");
    txt(u, 54, 85, 17, COL_MUTED, "Device Administration");

    char clock[32];
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(clock, sizeof(clock), "%H:%M:%S", &tm);
    txt_right(u, 1866, 56, 26, COL_TEXT, clock);

    int64_t remain = (int64_t)(u->lock_deadline - u->now_ms);
    remain = remain < 0 ? 0 : remain / 1000;
    char lock[96];
    snprintf(lock, sizeof(lock), "自动锁定 %02lld:%02lld",
             (long long)(remain / 60), (long long)(remain % 60));
    txt_right(u, 1866, 84, 17, COL_MUTED, lock);
}

static void draw_sidebar(Ui *u)
{
    gfx_fill(&u->g, 0, Sy(u, 96), Ss(u, 340), u->g.h - Sy(u, 96), 0xFF0A111Du);
    gfx_vline(&u->g, Sx(u, 339), Sy(u, 96), u->g.h - Sy(u, 96), COL_BORDER);
    for (int i = 0; i < TAB_COUNT; i++) {
        int y = 150 + i * 78;
        int selected = ((int)u->tab == i);
        if (selected) {
            gfx_fill(&u->g, Sx(u, 0), Sy(u, y - 8), Ss(u, 340), Ss(u, 66), 0xFF162134u);
            gfx_fill(&u->g, Sx(u, 0), Sy(u, y - 8), Ss(u, 5), Ss(u, 66), COL_ACCENT);
        }
        txt(u, 54, y + 18, 25, selected ? COL_TEXT : COL_MUTED, TAB_ZH[i]);
        txt(u, 54, y + 42, 15, selected ? COL_WHITE_DIM : COL_DIM, TAB_EN[i]);
    }
    char store[256];
    if (u->st->persistent) {
        snprintf(store, sizeof(store), "存储已连接 / Storage ready");
    } else {
        snprintf(store, sizeof(store), "内存模式 / RAM only");
    }
    txt(u, 30, 1010, 16, u->st->persistent ? COL_GREEN : COL_AMBER, store);
    char dev[128];
    snprintf(dev, sizeof(dev), "%s", u->st->device[0] ? u->st->device : u->cfg->data_dir);
    txt(u, 30, 1034, 14, COL_DIM, dev);
}

static void draw_content_header(Ui *u, const char *zh, const char *en, const char *sub)
{
    txt(u, 392, 176, 34, COL_TEXT, zh);
    txt(u, 392, 204, 17, COL_MUTED, en);
    if (sub) {
        txt_right(u, 1866, 178, 18, COL_DIM, sub);
    }
}

static void draw_footer_hints(Ui *u, const char *hint)
{
    gfx_hline(&u->g, Sx(u, 392), Sy(u, 992), Ss(u, 1474), COL_BORDER);
    txt(u, 392, 1022, 18, COL_DIM, hint);
    txt_right(u, 1866, 1022, 17, COL_DIM,
              u->dirty ? "有未保存修改 / Unsaved changes" : "");
}

/* ------------------------------------------------------------------ */
/* Admin: information tab                                             */
/* ------------------------------------------------------------------ */

static void draw_ime_bar(Ui *u)
{
    if (!ime_visible(&u->ime)) {
        return;
    }
    int x = Sx(u, 392), y = Sy(u, 900), w = Ss(u, 1474), h = Ss(u, 78);
    gfx_fill_round(&u->g, x, y, w, h, Ss(u, 12), 0xEE0D1728u);
    gfx_outline_round(&u->g, x, y, w, h, Ss(u, 12), Ss(u, 1), COL_BLUE);
    char comp[64];
    int split = ime_split_at(&u->ime);
    if (split > 0) {
        snprintf(comp, sizeof(comp), "拼音: %.*s|%s", split,
                 ime_composition(&u->ime), ime_composition(&u->ime) + split);
    } else {
        snprintf(comp, sizeof(comp), "拼音: %s", ime_composition(&u->ime));
    }
    txt_px(u, x + Ss(u, 20), y + Ss(u, 32), Ss(u, 20), COL_MUTED, comp);
    int cx = x + Ss(u, 150);
    int pages = (u->ime.ncand + IME_PAGE_SIZE - 1) / IME_PAGE_SIZE;
    if (u->ime.ncand == 0) {
        txt_px(u, cx, y + Ss(u, 32), Ss(u, 20), COL_DIM, "无候选 / No candidates");
    }
    for (int i = 0; i < IME_PAGE_SIZE; i++) {
        int idx = u->ime.page * IME_PAGE_SIZE + i;
        if (idx >= u->ime.ncand) {
            break;
        }
        char cand[8];
        if (!ime_candidate(&u->ime, i, cand, sizeof(cand))) {
            break;
        }
        char item[32];
        snprintf(item, sizeof(item), "%d.%s", i + 1, cand);
        txt_px(u, cx, y + Ss(u, 32), Ss(u, 26), i == 0 ? COL_TEXT : COL_WHITE_DIM, item);
        cx += font_text_width(u->font, item, Ss(u, 26)) + Ss(u, 18);
    }
    char pg[96];
    snprintf(pg, sizeof(pg), "第 %d/%d 页 · - = 翻页 · 空格/数字选字 · Ctrl+Space 中英切换",
             u->ime.page + 1, pages ? pages : 1);
    txt_px(u, x + Ss(u, 20), y + Ss(u, 64), Ss(u, 15), COL_DIM, pg);
}

static void render_info_tab(Ui *u)
{
    draw_content_header(u, "设备信息", "Device information",
                        "必填项标 * / * = required");
    int top = 238;
    int h = 84;
    int gap = 10;
    for (int i = 0; i < FLD_COUNT; i++) {
        int y = top + i * (h + gap);
        int selected = (u->sel == i);
        uint32_t bg = selected ? COL_PANEL2 : (i % 2 ? 0xFF0C1422u : 0xFF0A111Du);
        gfx_fill_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1474), Ss(u, h),
                       Ss(u, 10), bg);
        if (selected) {
            gfx_outline_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1474), Ss(u, h),
                              Ss(u, 10), Ss(u, 2), COL_BLUE);
            gfx_fill(&u->g, Sx(u, 392), Sy(u, y + 10), Ss(u, 4), Ss(u, h - 20), COL_BLUE);
        }
        char label[96];
        snprintf(label, sizeof(label), "%s%s", config_field_label_zh(i),
                 config_field_required(i) ? " *" : "");
        txt(u, 430, y + 36, 26, selected ? COL_TEXT : COL_WHITE_DIM, label);
        txt(u, 430, y + 62, 15, COL_DIM, config_field_label_en(i));

        int vx = Sx(u, 830);
        int vmax = Sx(u, 1790);
        int base = Sy(u, y + 52);
        if (u->editing && u->sel == i) {
            char prefix[4096];
            int pre = u->edit_cursor < 4000 ? u->edit_cursor : 4000;
            memcpy(prefix, u->edit ? u->edit : "", (size_t)pre);
            prefix[pre] = '\0';
            int cursor_px = font_text_width(u->font, prefix, Ss(u, 30));
            int avail = vmax - vx;
            if (cursor_px - u->edit_scroll > avail - Ss(u, 30)) {
                u->edit_scroll = cursor_px - avail + Ss(u, 30);
            }
            if (cursor_px < u->edit_scroll) {
                u->edit_scroll = cursor_px;
            }
            if (u->edit_scroll < 0) {
                u->edit_scroll = 0;
            }
            txt_clip_px(u, vx - u->edit_scroll, base, Ss(u, 30), COL_TEXT,
                        u->edit ? u->edit : "", vx, vmax);
            if (((u->now_ms / 500) & 1) == 0) {
                gfx_fill(&u->g, vx + cursor_px - u->edit_scroll, Sy(u, y + 22),
                         Ss(u, 2), Ss(u, 42), COL_TEXT);
            }
            char counter[64];
            snprintf(counter, sizeof(counter), "%d/%d",
                     (int)utf8_strlen(u->edit ? u->edit : ""),
                     config_field_maxlen(i));
            txt_right(u, 1842, y + 52, 16, COL_DIM, counter);
        } else {
            const char *v = u->cfg->field[i];
            if (!v || !*v) {
                txt_px(u, vx, base, Ss(u, 30), COL_DIM, "未填写 / Not provided");
            } else {
                char **lines = NULL;
                int nl = font_wrap(u->font, v, Ss(u, 30), vmax - vx, &lines, 1, "…");
                if (nl > 0) {
                    txt_clip_px(u, vx, base, Ss(u, 30), COL_TEXT, lines[0], vx, vmax);
                    free(lines[0]);
                }
                free(lines);
            }
        }
    }

    if (u->editing) {
        txt_right(u, 1866, 206, 17,
                  u->ime.enabled ? COL_GREEN : COL_DIM,
                  u->ime.enabled ? "输入法：中文 (Ctrl+Space 切换)"
                                 : "输入法：English (Ctrl+Space 切换)");
    }
    draw_ime_bar(u);
    draw_footer_hints(u,
        "↑↓ 选择 · Enter 编辑 · Ctrl+S 保存 · Tab 切换页面 · Esc 返回");
}

/* ------------------------------------------------------------------ */
/* Admin: security tab                                                */
/* ------------------------------------------------------------------ */

static void sec_adjust_shortcut(Ui *u, int role, int dir)
{
    const char *cur = role == TDA_SHORTCUT_POWEROFF ? u->cfg->poweroff_shortcut
                    : role == TDA_SHORTCUT_REBOOT ? u->cfg->reboot_shortcut
                                                  : u->cfg->shortcut;
    int idx = config_shortcut_from_name(cur);
    if (idx < 1) {
        idx = role == TDA_SHORTCUT_POWEROFF ? 8
            : role == TDA_SHORTCUT_REBOOT ? 6 : 2;
    }
    for (int tries = 0; tries < 12; tries++) {
        idx += dir;
        if (idx < 1) idx = 12;
        if (idx > 12) idx = 1;
        if (!config_shortcut_conflict(u->cfg, role, idx)) {
            break;
        }
    }
    const char *name = config_shortcut_name(idx);
    if (role == TDA_SHORTCUT_POWEROFF) {
        snprintf(u->cfg->poweroff_shortcut, sizeof(u->cfg->poweroff_shortcut), "%s", name);
    } else if (role == TDA_SHORTCUT_REBOOT) {
        snprintf(u->cfg->reboot_shortcut, sizeof(u->cfg->reboot_shortcut), "%s", name);
    } else {
        snprintf(u->cfg->shortcut, sizeof(u->cfg->shortcut), "%s", name);
    }
    char msg[128];
    snprintf(msg, sizeof(msg), "%s快捷键设置为 %s",
             role == TDA_SHORTCUT_POWEROFF ? "警示页关机" :
             role == TDA_SHORTCUT_REBOOT ? "警示页重启" : "进入管理", name);
    security_changed(u, msg);
}

static void reset_shortcuts(Ui *u)
{
    snprintf(u->cfg->shortcut, sizeof(u->cfg->shortcut), "%s", "F2");
    snprintf(u->cfg->poweroff_shortcut, sizeof(u->cfg->poweroff_shortcut), "%s", "F8");
    snprintf(u->cfg->reboot_shortcut, sizeof(u->cfg->reboot_shortcut), "%s", "F6");
    config_shortcuts_sanitize(u->cfg);
    security_changed(u, "快捷键已恢复默认值 F2 / F8 / F6");
    toast(u, COL_GREEN, "已恢复默认快捷键 F2 / F8 / F6");
}

static void sec_adjust(Ui *u, int dir)
{
    char msg[128];
    if (u->sec_sel == 1) {
        sec_adjust_shortcut(u, TDA_SHORTCUT_ADMIN, dir);
    } else if (u->sec_sel == 2) {
        sec_adjust_shortcut(u, TDA_SHORTCUT_POWEROFF, dir);
    } else if (u->sec_sel == 3) {
        sec_adjust_shortcut(u, TDA_SHORTCUT_REBOOT, dir);
    } else if (u->sec_sel == 4) {
        u->cfg->timeout_sec += dir * 30;
        if (u->cfg->timeout_sec < 30) u->cfg->timeout_sec = 30;
        if (u->cfg->timeout_sec > 1800) u->cfg->timeout_sec = 1800;
        reset_lock_timer(u);
        snprintf(msg, sizeof(msg), "自动锁定时间设置为 %d 秒", u->cfg->timeout_sec);
        security_changed(u, msg);
    } else if (u->sec_sel == 5) {
        u->cfg->max_fails += dir;
        if (u->cfg->max_fails < 3) u->cfg->max_fails = 3;
        if (u->cfg->max_fails > 10) u->cfg->max_fails = 10;
        snprintf(msg, sizeof(msg), "失败锁定次数设置为 %d", u->cfg->max_fails);
        security_changed(u, msg);
    } else if (u->sec_sel == 6) {
        u->cfg->lock_sec += dir * 10;
        if (u->cfg->lock_sec < 10) u->cfg->lock_sec = 10;
        if (u->cfg->lock_sec > 600) u->cfg->lock_sec = 600;
        snprintf(msg, sizeof(msg), "失败锁定时长设置为 %d 秒", u->cfg->lock_sec);
        security_changed(u, msg);
    }
}

static void render_security_tab(Ui *u)
{
    draw_content_header(u, "安全设置", "Security settings", "修改后立即保存 / Saved immediately");
    int top = 246;
    int h = 72;
    int gap = 8;
    static const char *const zh[SEC_ROWS] = {
        "管理密码", "进入管理快捷键", "警示页关机快捷键", "警示页重启快捷键",
        "自动锁定时间", "登录失败次数", "失败锁定时长"
    };
    static const char *const en[SEC_ROWS] = {
        "Administrator password", "Admin shortcut", "Warning power-off shortcut",
        "Warning restart shortcut", "Auto-lock timeout", "Failed login attempts",
        "Lockout duration"
    };
    for (int i = 0; i < SEC_ROWS; i++) {
        int y = top + i * (h + gap);
        int selected = (u->sec_sel == i);
        gfx_fill_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1474), Ss(u, h),
                       Ss(u, 10), selected ? COL_PANEL2 : 0xFF0A111Du);
        if (selected) {
            gfx_outline_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1474),
                              Ss(u, h), Ss(u, 10), Ss(u, 2), COL_BLUE);
            gfx_fill(&u->g, Sx(u, 392), Sy(u, y + 8), Ss(u, 4), Ss(u, h - 16), COL_BLUE);
        }
        txt(u, 430, y + 32, 24, selected ? COL_TEXT : COL_WHITE_DIM, zh[i]);
        txt(u, 430, y + 56, 14, COL_DIM, en[i]);

        char val[128];
        if (i == 0) {
            snprintf(val, sizeof(val), "••••••••   Enter 修改 / Change");
        } else if (i == 1) {
            snprintf(val, sizeof(val), "←  %s  →", u->cfg->shortcut);
        } else if (i == 2) {
            snprintf(val, sizeof(val), "←  %s  →", u->cfg->poweroff_shortcut);
        } else if (i == 3) {
            snprintf(val, sizeof(val), "←  %s  →", u->cfg->reboot_shortcut);
        } else if (i == 4) {
            snprintf(val, sizeof(val), "←  %d 秒  →", u->cfg->timeout_sec);
        } else if (i == 5) {
            snprintf(val, sizeof(val), "←  %d 次  →", u->cfg->max_fails);
        } else {
            snprintf(val, sizeof(val), "←  %d 秒  →", u->cfg->lock_sec);
        }
        txt_right(u, 1800, y + 44, 25, COL_TEXT, val);
    }

    int y = top + SEC_ROWS * (h + gap) + 18;
    txt(u, 392, y, 18, COL_MUTED,
        "三个快捷键必须互不相同；警示页关机/重启均需二次确认。默认 F2 / F8 / F6。");
    txt(u, 392, y + 24, 17, COL_MUTED,
        "Caps Lock 在登录密码、管理编辑框和确认输入中均区分大小写。");
    if (config_is_default_password(u->cfg)) {
        txt(u, 392, y + 54, 20, COL_AMBER,
            "! 当前仍使用默认密码，请立即修改 / Default password is still in use");
    }
    if (u->cfg->ram_mode) {
        txt(u, 392, y + 82, 17, COL_AMBER,
            "未连接持久化存储：密码修改仅在本机本次运行有效 / No persistent storage");
    }
    draw_footer_hints(u,
        "↑↓ 选择 · ←→ 调整 · R 恢复默认快捷键 · Enter 修改密码 · Tab 切换");
}

/* ------------------------------------------------------------------ */
/* Admin: display tab                                                 */
/* ------------------------------------------------------------------ */

static void apply_display_toggle(Ui *u)
{
    int fld = u->disp_sel;
    if (fld < 0 || fld >= FLD_COUNT) {
        return;
    }
    u->cfg->show[fld] = !u->cfg->show[fld];
    char msg[160];
    snprintf(msg, sizeof(msg), "字段显示设置: %s=%s", config_field_key(fld),
             u->cfg->show[fld] ? "显示" : "隐藏");
    if (config_save(u->cfg) == 0) {
        storage_log(u->cfg, "%s", msg);
        toast(u, COL_GREEN, "%s", u->cfg->show[fld] ? "字段已显示 / Field shown"
                                                    : "字段已隐藏 / Field hidden");
    } else {
        u->dirty = 1;
        toast(u, COL_ACCENT, "保存失败 / Save failed");
    }
}

static WarnMode *current_mode(Ui *u)
{
    int m = u->cfg->warning_mode;
    if (m < 0 || m >= WARN_MODE_COUNT) {
        m = WARN_MODE_DISABLED;
    }
    return &u->cfg->mode[m];
}

static int logo_item_is_active(Ui *u, int index)
{
    WarnMode *m = current_mode(u);
    if (m->logo[0]) {
        /* A custom per-mode image is active; built-ins are only fallbacks. */
        return 0;
    }
    int active = m->logo_builtin;
    if ((active == 1 && !u->has_gb) || (active == 2 && !u->has_login)) {
        active = 0;
    }
    return index == active;
}

static void usb_begin_import(Ui *u);
static void restore_mode_logo_default(Ui *u);

static void open_logo_picker(Ui *u)
{
    logo_files_scan(u);
    WarnMode *m = current_mode(u);
    u->logo_sel = m->logo_builtin;
    if (u->logo_sel < 0 || u->logo_sel > 2) {
        u->logo_sel = 0;
    }
    load_logo_preview(u, u->logo_sel);
    char title[160];
    snprintf(title, sizeof(title), "%s LOGO / %s logo",
             config_warnmode_name_zh(u->cfg->warning_mode),
             config_warnmode_name_en(u->cfg->warning_mode));
    set_modal(u, MODAL_LOGO, title,
              "选择内置 Logo 或本机图像，也可按 U 从 USB 导入。");
}

static void apply_logo_choice(Ui *u)
{
    WarnMode *m = current_mode(u);
    int mode = u->cfg->warning_mode;
    if (u->logo_sel >= 0 && u->logo_sel <= 2) {
        static const char *const names[3] = { "Logo.png", "GB.png", "Login.png" };
        m->logo[0] = '\0';
        m->logo_builtin = u->logo_sel;
        char what[200];
        snprintf(what, sizeof(what), "%s LOGO 切换为内置 %s",
                 config_warnmode_name_zh(mode), names[u->logo_sel]);
        save_mode_change(u, what);
        reload_mode_logo(u);
        close_modal(u);
        return;
    }
    if (u->logo_sel >= u->logo_count || !u->logo_names[u->logo_sel][0]) {
        return;
    }
    char src[600];
    snprintf(src, sizeof(src), "%s/%s", u->cfg->logo_dir, u->logo_names[u->logo_sel]);
    size_t len = 0;
    char *data = read_file(src, &len, 4 * 1024 * 1024);
    if (!data || len == 0) {
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "无法读取图像 / Cannot read image");
        return;
    }
    Image probe;
    if (image_load(src, &probe, 4096, 4 * 1024 * 1024) < 0) {
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "图像格式无效，请使用 PNG/JPG/ICO/BMP / Invalid image");
        return;
    }
    image_free(&probe);
    const char *dot = strrchr(u->logo_names[u->logo_sel], '.');
    const char *ext = dot ? dot + 1 : "png";
    if (strcasecmp(ext, "jpeg") == 0) {
        ext = "jpg";
    }
    char file[64];
    snprintf(file, sizeof(file), "mode-%s.%s", config_warnmode_slug(mode), ext);
    char dst[600];
    snprintf(dst, sizeof(dst), "%s/%s", u->cfg->data_dir, file);
    if (write_file_atomic(dst, data, len) < 0) {
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "写入LOGO失败，请检查存储 / Cannot write logo");
        return;
    }
    free(data);
    snprintf(m->logo, sizeof(m->logo), "%s", file);
    m->logo_builtin = 0;
    char what[240];
    snprintf(what, sizeof(what), "%s LOGO 更换为 %s",
             config_warnmode_name_zh(mode), u->logo_names[u->logo_sel]);
    save_mode_change(u, what);
    reload_mode_logo(u);
    close_modal(u);
}


/* ------------------------------------------------------------------ */
/* USB logo import                                                    */
/* ------------------------------------------------------------------ */

static int usb_ext_format(const char *name)
{
    if (has_suffix_nocase(name, ".png")) return IMG_FMT_PNG;
    if (has_suffix_nocase(name, ".jpg") || has_suffix_nocase(name, ".jpeg")) {
        return IMG_FMT_JPEG;
    }
    if (has_suffix_nocase(name, ".ico")) return IMG_FMT_ICO;
    if (has_suffix_nocase(name, ".bmp")) return IMG_FMT_BMP;
    return IMG_FMT_UNKNOWN;
}

static void human_size(uint64_t bytes, char *out, size_t n)
{
    if (bytes >= (uint64_t)1024 * 1024) {
        snprintf(out, n, "%.2f MB", (double)bytes / (1024.0 * 1024.0));
    } else if (bytes >= 1024) {
        snprintf(out, n, "%.1f KB", (double)bytes / 1024.0);
    } else {
        snprintf(out, n, "%llu B", (unsigned long long)bytes);
    }
}

static void log_clean(char *dst, size_t n, const char *src)
{
    size_t j = 0;
    for (const unsigned char *p = (const unsigned char *)(src ? src : "");
         *p && j + 1 < n; p++) {
        if (*p < 0x20 || *p == 0x7F) {
            dst[j++] = '?';
        } else {
            dst[j++] = (char)*p;
        }
    }
    dst[j] = '\0';
}

static void list_scroll_fix(int sel, int count, int visible, int *scroll)
{
    if (sel < *scroll) {
        *scroll = sel;
    }
    if (visible > 0 && sel >= *scroll + visible) {
        *scroll = sel - visible + 1;
    }
    if (*scroll < 0) {
        *scroll = 0;
    }
    if (count <= 0) {
        *scroll = 0;
    }
}

static void usb_sig_build(const UsbVolume *v, int n, char *out, size_t outn)
{
    size_t used = 0;
    out[0] = '\0';
    for (int i = 0; i < n && used + 1 < outn; i++) {
        int w = snprintf(out + used, outn - used, "%s|%s|%llu;",
                         v[i].dev, v[i].fs,
                         (unsigned long long)v[i].bytes);
        if (w < 0) {
            break;
        }
        used += (size_t)w;
    }
}

/* Rescan the USB block devices.  auto_refresh is used by the hot-plug timer:
 * it only touches the UI when the device list actually changed and never
 * clears a mount error shown to the administrator. */
static void usb_rescan_mode(Ui *u, int auto_refresh)
{
    char prev_diag[sizeof(u->usb_diag_text)];
    snprintf(prev_diag, sizeof(prev_diag), "%s", u->usb_diag_text);
    UsbDiag diag;
    usb_diag(&diag);
    u->usb_diag_info = diag;
    usb_diag_summary(&diag, u->usb_diag_text, sizeof(u->usb_diag_text));
    int diag_changed = strcmp(prev_diag, u->usb_diag_text) != 0;

    UsbVolume vols[USB_VOLUME_MAX];
    char err[256] = "";
    int n = usb_scan(vols, USB_VOLUME_MAX, u->st->device, err, sizeof(err));
    char sig[512];
    usb_sig_build(vols, n, sig, sizeof(sig));
    int changed = strcmp(sig, u->usb_sig) != 0;
    if (auto_refresh && !changed && !diag_changed) {
        u->usb_next_scan = u->now_ms + 2000;
        return;
    }
    char prev_dev[64] = "";
    if (u->usb_vol_sel >= 0 && u->usb_vol_sel < u->usb_vol_count) {
        snprintf(prev_dev, sizeof(prev_dev), "%s",
                 u->usb_vols[u->usb_vol_sel].dev);
    }
    if (n > 0) {
        memcpy(u->usb_vols, vols, (size_t)n * sizeof(vols[0]));
    }
    u->usb_vol_count = n;
    snprintf(u->usb_sig, sizeof(u->usb_sig), "%s", sig);
    if (n > 0) {
        int sel = 0;
        for (int i = 0; i < n; i++) {
            if (prev_dev[0] && strcmp(prev_dev, u->usb_vols[i].dev) == 0) {
                sel = i;
                break;
            }
        }
        u->usb_vol_sel = sel;
        if (auto_refresh && changed) {
            snprintf(u->usb_notice, sizeof(u->usb_notice),
                     "已检测到 %d 个 USB 分区，设备列表已更新 / USB list updated",
                     n);
        } else {
            u->usb_notice[0] = '\0';
        }
    } else {
        u->usb_vol_sel = 0;
        snprintf(u->usb_notice, sizeof(u->usb_notice), "%s",
                 err[0] ? err : "未检测到 USB 分区 / No USB partition found");
    }
    list_scroll_fix(u->usb_vol_sel, u->usb_vol_count, USB_PART_ROWS,
                    &u->usb_vol_scroll);
    u->usb_next_scan = u->now_ms + 2000;
    if (!auto_refresh) {
        u->modal_err[0] = '\0';
    }
    u->needs_render = 1;
    if (changed) {
        storage_log(u->cfg, "USB 扫描：%s；%s", u->usb_diag_text,
                    n > 0 ? "找到受支持的分区" : u->usb_notice);
    }
}

static void usb_rescan(Ui *u)
{
    usb_rescan_mode(u, 0);
}

static void usb_load_dir(Ui *u)
{
    UsbEntry tmp[USB_ENTRY_MAX];
    int truncated = 0;
    char err[256] = "";
    int n = usb_list(u->usb_mount, u->usb_cwd, tmp, USB_ENTRY_MAX - 1,
                     &truncated, err, sizeof(err));
    if (n < 0) {
        snprintf(u->modal_err, sizeof(u->modal_err), "%s", err);
        u->usb_entry_count = 0;
        u->usb_entry_sel = u->usb_entry_scroll = 0;
        return;
    }
    int pos = 0;
    if (u->usb_cwd[0]) {
        snprintf(u->usb_entries[pos].name, sizeof(u->usb_entries[pos].name),
                 "%s", "..");
        u->usb_entries[pos].is_dir = 1;
        u->usb_entries[pos].size = 0;
        pos++;
    }
    if (n > 0) {
        memcpy(u->usb_entries + pos, tmp, (size_t)n * sizeof(tmp[0]));
    }
    u->usb_entry_count = pos + n;
    u->usb_entry_sel = 0;
    u->usb_entry_scroll = 0;
    u->modal_err[0] = '\0';
    if (truncated) {
        snprintf(u->usb_notice, sizeof(u->usb_notice),
                 "目录文件过多，仅显示前 %d 个 / Listing truncated", n);
    } else {
        u->usb_notice[0] = '\0';
    }
    u->needs_render = 1;
}

static void usb_go_parent(Ui *u)
{
    if (!u->usb_cwd[0]) {
        return;
    }
    char *slash = strrchr(u->usb_cwd, '/');
    if (slash) {
        *slash = '\0';
    } else {
        u->usb_cwd[0] = '\0';
    }
    usb_load_dir(u);
}

static int usb_enter_entry(Ui *u);

static void usb_select_file(Ui *u)
{
    if (u->usb_entry_sel < 0 || u->usb_entry_sel >= u->usb_entry_count) {
        return;
    }
    UsbEntry *e = &u->usb_entries[u->usb_entry_sel];
    if (e->is_dir || strcmp(e->name, "..") == 0) {
        return;
    }
    char rel[512];
    int n = snprintf(rel, sizeof(rel), "%s%s%s", u->usb_cwd,
                     u->usb_cwd[0] ? "/" : "", e->name);
    if (n < 0 || (size_t)n >= sizeof(rel)) {
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "路径过长 / Path too long");
        return;
    }
    unsigned char *data = NULL;
    size_t len = 0;
    char err[256] = "";
    if (usb_read(u->usb_mount, rel, USB_IMPORT_MAX_BYTES,
                 &data, &len, err, sizeof(err)) < 0) {
        snprintf(u->modal_err, sizeof(u->modal_err), "%s", err);
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 分区=%s(%s) 文件=\"%s\" 结果=失败（%s）",
                    config_warnmode_name_zh(u->cfg->warning_mode),
                    u->usb_dev, u->usb_fs, e->name, err);
        u->needs_render = 1;
        return;
    }
    int ext_fmt = usb_ext_format(e->name);
    int actual = image_sniff(data, len);
    if (ext_fmt == IMG_FMT_UNKNOWN || actual == IMG_FMT_UNKNOWN ||
        ext_fmt != actual) {
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "文件扩展名与实际内容不一致 / Extension does not match content");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 分区=%s(%s) 文件=\"%s\" 结果=失败（扩展名与内容不一致）",
                    config_warnmode_name_zh(u->cfg->warning_mode),
                    u->usb_dev, u->usb_fs, e->name);
        u->needs_render = 1;
        return;
    }
    Image img;
    if (image_load_mem(data, len, &img, 4096, 16u * 1024u * 1024u) < 0) {
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "图像损坏或尺寸超出限制 / Corrupt image or unsupported dimensions");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 分区=%s(%s) 文件=\"%s\" 结果=失败（图像损坏或尺寸超限）",
                    config_warnmode_name_zh(u->cfg->warning_mode),
                    u->usb_dev, u->usb_fs, e->name);
        u->needs_render = 1;
        return;
    }
    if (img.w < 16 || img.h < 16) {
        image_free(&img);
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "图像尺寸过小（至少 16×16） / Image is too small");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 分区=%s(%s) 文件=\"%s\" 结果=失败（尺寸过小）",
                    config_warnmode_name_zh(u->cfg->warning_mode),
                    u->usb_dev, u->usb_fs, e->name);
        u->needs_render = 1;
        return;
    }
    int has_alpha = 0;
    if (actual == IMG_FMT_PNG || actual == IMG_FMT_ICO) {
        size_t px = (size_t)img.w * (size_t)img.h;
        for (size_t i = 0; i < px; i++) {
            if (img.rgba[i * 4 + 3] != 255) {
                has_alpha = 1;
                break;
            }
        }
        if (!has_alpha && actual == IMG_FMT_ICO) {
            for (size_t i = 0; i < px; i++) {
                if (img.rgba[i * 4 + 3] == 0) {
                    has_alpha = 1;
                    break;
                }
            }
        }
    }
    if (u->has_preview) {
        image_free(&u->logo_preview);
    }
    u->logo_preview = img;
    u->has_preview = 1;
    u->preview_index = -1;
    free(u->usb_data);
    u->usb_data = data;
    u->usb_data_len = len;
    snprintf(u->usb_file_name, sizeof(u->usb_file_name), "%s", e->name);
    snprintf(u->usb_file_rel, sizeof(u->usb_file_rel), "%s", rel);
    snprintf(u->usb_file_type, sizeof(u->usb_file_type), "%s",
             image_format_name(actual));
    u->usb_file_w = img.w;
    u->usb_file_h = img.h;
    u->usb_source_has_alpha = has_alpha;
    u->usb_stage = USB_STAGE_CONFIRM;
    u->usb_notice[0] = '\0';
    u->modal_err[0] = '\0';
    u->needs_render = 1;
}

static int usb_enter_entry(Ui *u)
{
    if (u->usb_entry_sel < 0 || u->usb_entry_sel >= u->usb_entry_count) {
        return 0;
    }
    UsbEntry *e = &u->usb_entries[u->usb_entry_sel];
    if (!e->is_dir) {
        usb_select_file(u);
        return 0;
    }
    if (strcmp(e->name, "..") == 0) {
        usb_go_parent(u);
        return 0;
    }
    char next[512];
    int n = snprintf(next, sizeof(next), "%s%s%s", u->usb_cwd,
                     u->usb_cwd[0] ? "/" : "", e->name);
    if (n < 0 || (size_t)n >= sizeof(next)) {
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "路径过长 / Path too long");
        u->needs_render = 1;
        return 0;
    }
    snprintf(u->usb_cwd, sizeof(u->usb_cwd), "%s", next);
    usb_load_dir(u);
    return 0;
}

static void usb_begin_import(Ui *u)
{
    if (!u->st->persistent) {
        set_modal(u, MODAL_MESSAGE, "无法导入 / Import unavailable",
                  "未检测到 TDA-DATA 持久化分区，导入的 LOGO 无法长期保存。\n"
                  "No persistent TDA-DATA partition; the imported logo cannot be stored.");
        return;
    }
    usb_release(u);
    u->usb_vol_count = 0;
    u->usb_vol_sel = u->usb_vol_scroll = 0;
    u->usb_stage = USB_STAGE_PARTITION;
    u->usb_notice[0] = '\0';
    u->modal_err[0] = '\0';
    char title[160];
    snprintf(title, sizeof(title), "从 USB 导入 LOGO / Import logo from USB");
    set_modal(u, MODAL_USB, title,
              "USB 仅以只读方式挂载；导入后文件复制到 TDA-DATA。");
    usb_rescan(u);
    storage_log(u->cfg, "打开 USB 导入：%s", u->usb_diag_text);
}

static void usb_mount_selected(Ui *u)
{
    if (u->usb_vol_sel < 0 || u->usb_vol_sel >= u->usb_vol_count) {
        return;
    }
    if (u->usb_mounted) {
        usb_release(u);
    }
    UsbVolume *v = &u->usb_vols[u->usb_vol_sel];
    char mnt[256] = "";
    char err[256] = "";
    if (usb_mount(v, mnt, sizeof(mnt), err, sizeof(err)) < 0) {
        snprintf(u->modal_err, sizeof(u->modal_err), "%s", err);
        u->usb_stage = USB_STAGE_PARTITION;
        u->usb_mounted = 0;
        storage_log(u->cfg, "USB LOGO 导入失败：分区=%s(%s) 结果=失败（%s）",
                    v->dev, v->fs_label, err);
        u->needs_render = 1;
        return;
    }
    u->usb_mounted = 1;
    snprintf(u->usb_mount, sizeof(u->usb_mount), "%s", mnt);
    snprintf(u->usb_dev, sizeof(u->usb_dev), "%s", v->dev);
    snprintf(u->usb_fs, sizeof(u->usb_fs), "%s", v->fs_label);
    snprintf(u->usb_fs_label, sizeof(u->usb_fs_label), "%s", v->fs_label);
    snprintf(u->usb_vol_label, sizeof(u->usb_vol_label), "%s", v->label);
    snprintf(u->usb_model, sizeof(u->usb_model), "%s", v->model);
    snprintf(u->usb_speed, sizeof(u->usb_speed), "%s", v->speed);
    u->usb_bytes = v->bytes;
    u->usb_cwd[0] = '\0';
    u->usb_notice[0] = '\0';
    u->usb_stage = USB_STAGE_BROWSE;
    u->modal_err[0] = '\0';
    usb_load_dir(u);
    storage_log(u->cfg, "USB LOGO 导入：挂载 %s（%s，只读）",
                v->dev, v->fs_label);
}

static void restore_mode_logo_default(Ui *u)
{
    int mode = u->cfg->warning_mode;
    WarnMode *m = current_mode(u);
    char old_logo[sizeof(m->logo)];
    snprintf(old_logo, sizeof(old_logo), "%s", m->logo);
    int old_builtin = m->logo_builtin;
    m->logo[0] = '\0';
    m->logo_builtin = (mode == WARN_MODE_COMPLIANCE) ? 1 : 0;
    char what[200];
    snprintf(what, sizeof(what), "%s LOGO 恢复默认",
             config_warnmode_name_zh(mode));
    if (save_mode_change(u, what) < 0) {
        snprintf(m->logo, sizeof(m->logo), "%s", old_logo);
        m->logo_builtin = old_builtin;
        u->needs_render = 1;
        return;
    }
    reload_mode_logo(u);
    close_modal(u);
    toast(u, COL_GREEN, "LOGO 已恢复默认 / Default logo restored");
}

static void usb_import_confirm(Ui *u)
{
    if (!u->has_preview || !u->usb_data || u->usb_data_len == 0) {
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "没有可导入的图像 / No image selected");
        return;
    }
    int mode = u->cfg->warning_mode;
    WarnMode *m = current_mode(u);
    /* The file was read when it was selected.  Re-read it before replacing
       the stored logo so unplugging or modifying the USB drive aborts the
       import instead of using stale data. */
    unsigned char *verify = NULL;
    size_t verify_len = 0;
    char verr[256] = "";
    if (!u->usb_mounted ||
        usb_read(u->usb_mount, u->usb_file_rel, USB_IMPORT_MAX_BYTES,
                 &verify, &verify_len, verr, sizeof(verr)) < 0) {
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "USB 读取失败，导入已中止：%s", verr[0] ? verr : "USB 已拔出");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 文件=\"%s\" 结果=失败（USB 读取失败：%s）",
                    config_warnmode_name_zh(mode), u->usb_file_name,
                    verr[0] ? verr : "USB removed");
        u->needs_render = 1;
        return;
    }
    if (verify_len != u->usb_data_len ||
        memcmp(verify, u->usb_data, verify_len) != 0) {
        free(verify);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "USB 文件已变化，导入已中止 / File changed on USB");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 文件=\"%s\" 结果=失败（USB 文件已变化）",
                    config_warnmode_name_zh(mode), u->usb_file_name);
        u->needs_render = 1;
        return;
    }
    free(verify);
    unsigned char *png = NULL;
    size_t png_len = 0;
    if (image_encode_png(&u->logo_preview, &png, &png_len) < 0 || !png) {
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "无法生成标准 PNG / Cannot encode PNG");
        return;
    }
    struct statvfs sv;
    if (statvfs(u->cfg->data_dir, &sv) < 0) {
        free(png);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "无法读取存储空间 / Cannot read free space");
        return;
    }
    uint64_t free_bytes = (uint64_t)sv.f_bavail * (uint64_t)sv.f_frsize;
    if (free_bytes < (uint64_t)png_len + 512u * 1024u) {
        free(png);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "存储空间不足：需要至少 %llu KiB / Not enough storage",
                 (unsigned long long)((png_len + 512u * 1024u) / 1024u));
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 文件=\"%s\" 结果=失败（存储空间不足）",
                    config_warnmode_name_zh(mode), u->usb_file_name);
        return;
    }

    char old_logo[sizeof(m->logo)];
    snprintf(old_logo, sizeof(old_logo), "%s", m->logo);
    int old_builtin = m->logo_builtin;
    char old_path[700] = "";
    unsigned char *old_data = NULL;
    size_t old_len = 0;
    if (old_logo[0]) {
        snprintf(old_path, sizeof(old_path), "%s/%s", u->cfg->data_dir, old_logo);
        old_data = read_file(old_path, &old_len, 16u * 1024u * 1024u);
    }
    if (old_data && old_len > 0) {
        char backup[700];
        snprintf(backup, sizeof(backup), "%s/mode-%s.bak",
                 u->cfg->data_dir, config_warnmode_slug(mode));
        if (write_file_atomic(backup, old_data, old_len) < 0) {
            free(old_data);
            free(png);
            snprintf(u->modal_err, sizeof(u->modal_err),
                     "无法备份原 LOGO，已取消导入 / Cannot back up the old logo");
            storage_log(u->cfg,
                        "USB LOGO 导入失败：模式=%s 文件=\"%s\" 结果=失败（备份失败）",
                        config_warnmode_name_zh(mode), u->usb_file_name);
            return;
        }
    }

    char final_name[64];
    snprintf(final_name, sizeof(final_name), "mode-%s.png",
             config_warnmode_slug(mode));
    char final_path[700];
    snprintf(final_path, sizeof(final_path), "%s/%s", u->cfg->data_dir, final_name);
    char tmp_path[700];
    snprintf(tmp_path, sizeof(tmp_path), "%s/.%s.import.%ld",
             u->cfg->data_dir, final_name, (long)getpid());
    if (write_file_atomic(tmp_path, png, png_len) < 0) {
        free(old_data);
        free(png);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "写入临时文件失败，原 LOGO 未更改 / Cannot write temporary file");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 文件=\"%s\" 结果=失败（写入失败）",
                    config_warnmode_name_zh(mode), u->usb_file_name);
        return;
    }
    Image check;
    int ok = image_load(tmp_path, &check, 4096, 64u * 1024u * 1024u) == 0 &&
             check.w == u->logo_preview.w && check.h == u->logo_preview.h;
    if (ok) {
        image_free(&check);
    }
    if (!ok) {
        unlink(tmp_path);
        free(old_data);
        free(png);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "写入校验失败，原 LOGO 未更改 / Verification failed");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 文件=\"%s\" 结果=失败（校验失败）",
                    config_warnmode_name_zh(mode), u->usb_file_name);
        return;
    }
    if (rename(tmp_path, final_path) < 0) {
        unlink(tmp_path);
        free(old_data);
        free(png);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "替换 LOGO 失败，原 LOGO 未更改 / Cannot replace logo");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 文件=\"%s\" 结果=失败（替换失败）",
                    config_warnmode_name_zh(mode), u->usb_file_name);
        return;
    }
    int dfd = open(u->cfg->data_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        fsync(dfd);
        close(dfd);
    }
    snprintf(m->logo, sizeof(m->logo), "%s", final_name);
    m->logo_builtin = 0;
    char what[220];
    snprintf(what, sizeof(what), "%s LOGO 从 USB 导入（%s）",
             config_warnmode_name_zh(mode), u->usb_file_name);
    if (save_mode_change(u, what) < 0) {
        snprintf(m->logo, sizeof(m->logo), "%s", old_logo);
        m->logo_builtin = old_builtin;
        if (old_data && old_len > 0 && strcmp(old_path, final_path) == 0) {
            write_file_atomic(final_path, old_data, old_len);
        } else if (strcmp(old_path, final_path) != 0) {
            unlink(final_path);
        }
        free(old_data);
        free(png);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "配置保存失败，已回滚原 LOGO / Save failed; old logo restored");
        storage_log(u->cfg,
                    "USB LOGO 导入失败：模式=%s 分区=%s(%s) 文件=\"%s\" 结果=失败（配置保存失败）",
                    config_warnmode_name_zh(mode), u->usb_dev, u->usb_fs,
                    u->usb_file_name);
        reload_mode_logo(u);
        return;
    }
    if (old_path[0] && strcmp(old_path, final_path) != 0) {
        const char *base = base_name(old_path);
        char prefix[64];
        snprintf(prefix, sizeof(prefix), "mode-%s.", config_warnmode_slug(mode));
        if (strncmp(base, prefix, strlen(prefix)) == 0) {
            unlink(old_path);
        }
    }
    free(old_data);
    free(png);
    reload_mode_logo(u);
    char log_name[256];
    log_clean(log_name, sizeof(log_name), u->usb_file_name);
    storage_log(u->cfg,
                "USB LOGO 导入成功：模式=%s 分区=%s(%s) 文件=\"%s\" 类型=%s 尺寸=%dx%d 结果=成功",
                config_warnmode_name_zh(mode), u->usb_dev, u->usb_fs,
                log_name, u->usb_file_type, u->usb_file_w, u->usb_file_h);
    char msg[520];
    snprintf(msg, sizeof(msg),
             "已为“%s”导入 LOGO：%s（%dx%d）。\n"
             "USB 已只读卸载，可以安全拔出；其他显示模式不受影响。\n"
             "Imported for %s; USB safely unmounted, other modes unchanged.",
             config_warnmode_name_zh(mode), u->usb_file_name,
             u->usb_file_w, u->usb_file_h,
             config_warnmode_name_en(mode));
    usb_release(u);
    close_modal(u);
    set_modal(u, MODAL_MESSAGE, "LOGO 导入成功 / Logo imported", msg);
    toast(u, COL_GREEN, "LOGO 已导入并立即生效 / Logo imported");
}

static void render_display_tab(Ui *u)
{
    draw_content_header(u, "字段显示", "Field visibility",
                        "仅本机禁用模式 / Disabled mode only");
    int top = 250;
    for (int i = 0; i < FLD_COUNT; i++) {
        int y = top + i * 74;
        int selected = (u->disp_sel == i);
        gfx_fill_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1120), Ss(u, 62),
                       Ss(u, 10), selected ? COL_PANEL2 : 0xFF0A111Du);
        if (selected) {
            gfx_outline_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1120), Ss(u, 62),
                              Ss(u, 10), Ss(u, 2), COL_BLUE);
            gfx_fill(&u->g, Sx(u, 392), Sy(u, y + 8), Ss(u, 4), Ss(u, 46), COL_BLUE);
        }
        char label[180];
        snprintf(label, sizeof(label), "%s / %s",
                 current_mode(u)->label_zh[i], current_mode(u)->label_en[i]);
        txt(u, 424, y + 40, 24, selected ? COL_TEXT : COL_WHITE_DIM, label);
        txt_right(u, 1468, y + 40, 21,
                  u->cfg->show[i] ? COL_GREEN : COL_DIM,
                  u->cfg->show[i] ? "● 显示 / Shown" : "○ 隐藏 / Hidden");
    }

    gfx_fill_round(&u->g, Sx(u, 1540), Sy(u, 250), Ss(u, 326), Ss(u, 360),
                   Ss(u, 16), 0xFF0A111Du);
    gfx_outline_round(&u->g, Sx(u, 1540), Sy(u, 250), Ss(u, 326), Ss(u, 360),
                      Ss(u, 16), Ss(u, 1), COL_BORDER);
    txt(u, 1568, 292, 20, COL_TEXT, "说明 / Notes");
    txt(u, 1568, 330, 15, COL_WHITE_DIM, "仅影响本机禁用模式。");
    txt(u, 1568, 354, 14, COL_DIM, "Disabled mode only.");
    txt(u, 1568, 392, 15, COL_WHITE_DIM, "自定义模式由布局元素的");
    txt(u, 1568, 414, 14, COL_DIM, "显示开关独立控制。");
    txt(u, 1568, 444, 14, COL_DIM, "Custom mode is controlled");
    txt(u, 1568, 464, 14, COL_DIM, "per layout element.");
    txt(u, 1568, 506, 15, COL_WHITE_DIM, "合规声明模式不显示字段。");
    txt(u, 1568, 528, 14, COL_DIM, "Compliance mode hides them.");

    draw_footer_hints(u,
        "↑↓ 选择 · Space/Enter 切换显示 · Tab 切换页面 · Esc 返回");
}

static void mode_row_label(int row, char *out, size_t n)
{
    static const char *const labels[MODE_ROWS] = {
        "当前显示模式 / Mode",
        "本模式 LOGO / Mode logo",
        "警示标题（中文）/ Title ZH",
        "警示标题（英文）/ Title EN",
        "声明文案（中文）/ Declaration ZH",
        "声明文案（英文）/ Declaration EN",
        "快捷键提示（中文）/ Shortcut hint ZH",
        "快捷键提示（英文）/ Shortcut hint EN",
        "系统名称 / System name",
        "底部说明（中文）/ Footer ZH",
        "底部说明（英文）/ Footer EN",
        "空值占位（中文）/ Empty value ZH",
        "空值占位（英文）/ Empty value EN",
        "字段标签 / Field labels",
        "元素显示开关 / Visibility",
        "自定义布局编辑器 / Layout editor",
        "恢复本模式默认 / Restore defaults"
    };
    snprintf(out, n, "%s", (row >= 0 && row < MODE_ROWS) ? labels[row] : "");
}

static void mode_row_value(Ui *u, int row, char *out, size_t n)
{
    WarnMode *m = current_mode(u);
    switch (row) {
    case 0:
        snprintf(out, n, "%s / %s", config_warnmode_name_zh(u->cfg->warning_mode),
                 config_warnmode_name_en(u->cfg->warning_mode));
        break;
    case 1:
        if (m->logo[0]) {
            snprintf(out, n, "自定义 / Custom: %s", m->logo);
        } else if (m->logo_builtin == 1) {
            snprintf(out, n, "内置 GB.png");
        } else if (m->logo_builtin == 2) {
            snprintf(out, n, "内置 Login.png");
        } else {
            snprintf(out, n, "内置 Logo.png");
        }
        break;
    case 2: snprintf(out, n, "%s", m->title_zh); break;
    case 3: snprintf(out, n, "%s", m->title_en); break;
    case 4: snprintf(out, n, "%s", m->decl_zh); break;
    case 5: snprintf(out, n, "%s", m->decl_en); break;
    case 6: snprintf(out, n, "%s", m->hint_zh); break;
    case 7: snprintf(out, n, "%s", m->hint_en); break;
    case 8: snprintf(out, n, "%s", m->sysname); break;
    case 9: snprintf(out, n, "%s", m->footer_zh); break;
    case 10: snprintf(out, n, "%s", m->footer_en); break;
    case 11: snprintf(out, n, "%s", m->empty_zh); break;
    case 12: snprintf(out, n, "%s", m->empty_en); break;
    case 13: snprintf(out, n, "7 个字段标签 / 7 field labels"); break;
    case 14:
        snprintf(out, n, "标题 %s · 英文 %s · 底部 %s · 快捷键 %s · 系统名 %s",
                 m->show_title ? "开" : "关", m->show_subtitle ? "开" : "关",
                 m->show_footer ? "开" : "关", m->show_hint ? "开" : "关",
                 m->show_sysname ? "开" : "关");
        break;
    case 15:
        if (u->cfg->warning_mode == WARN_MODE_CUSTOM) {
            snprintf(out, n, "%d 个元素 · Enter 打开 / %d elements",
                     m->elem_count, m->elem_count);
        } else {
            snprintf(out, n, "仅用户自定义模式 / Custom mode only");
        }
        break;
    default:
        snprintf(out, n, "Enter 恢复 / Restore");
        break;
    }
}

static int mode_row_text(Ui *u, int row, char **dst, size_t *cap, int *maxchars,
                         const char **label)
{
    WarnMode *m = current_mode(u);
    switch (row) {
    case 2:
        *dst = m->title_zh; *cap = sizeof(m->title_zh); *maxchars = 50;
        *label = "警示标题中文"; return 1;
    case 3:
        *dst = m->title_en; *cap = sizeof(m->title_en); *maxchars = 50;
        *label = "警示标题英文"; return 1;
    case 4:
        *dst = m->decl_zh; *cap = sizeof(m->decl_zh); *maxchars = 160;
        *label = "声明文案中文"; return 1;
    case 5:
        *dst = m->decl_en; *cap = sizeof(m->decl_en); *maxchars = 160;
        *label = "声明文案英文"; return 1;
    case 6:
        *dst = m->hint_zh; *cap = sizeof(m->hint_zh); *maxchars = 40;
        *label = "快捷键提示中文"; return 1;
    case 7:
        *dst = m->hint_en; *cap = sizeof(m->hint_en); *maxchars = 40;
        *label = "快捷键提示英文"; return 1;
    case 8:
        *dst = m->sysname; *cap = sizeof(m->sysname); *maxchars = 20;
        *label = "系统名称"; return 1;
    case 9:
        *dst = m->footer_zh; *cap = sizeof(m->footer_zh); *maxchars = 80;
        *label = "底部说明中文"; return 1;
    case 10:
        *dst = m->footer_en; *cap = sizeof(m->footer_en); *maxchars = 80;
        *label = "底部说明英文"; return 1;
    case 11:
        *dst = m->empty_zh; *cap = sizeof(m->empty_zh); *maxchars = 20;
        *label = "空值占位中文"; return 1;
    case 12:
        *dst = m->empty_en; *cap = sizeof(m->empty_en); *maxchars = 20;
        *label = "空值占位英文"; return 1;
    default:
        return 0;
    }
}

static void begin_mode_row_edit(Ui *u, int row)
{
    char *dst = NULL;
    size_t cap = 0;
    int maxchars = 0;
    const char *label = "";
    if (mode_row_text(u, row, &dst, &cap, &maxchars, &label)) {
        start_text_edit(u, dst, cap, maxchars, label);
    }
}

static void request_mode_row_edit(Ui *u, int row)
{
    if (u->cfg->warning_mode == WARN_MODE_COMPLIANCE && (row == 4 || row == 5)) {
        u->pending_row = row;
        set_modal(u, MODAL_COMPLIANCE_RISK, "合规风险提示 / Compliance warning",
                  "合规声明文案属于检测结论的一部分。修改后可能与检测报告不一致，"
                  "并影响合规效力。请确认已获得授权并保留原始措辞。\n"
                  "Editing the compliance declaration may make it inconsistent with "
                  "the test report. Confirm that you are authorized to change it.");
        return;
    }
    begin_mode_row_edit(u, row);
}

static void apply_mode_switch(Ui *u)
{
    int old = u->cfg->warning_mode;
    int m = u->pending_mode;
    if (m < 0 || m >= WARN_MODE_COUNT || m == old) {
        close_modal(u);
        return;
    }
    u->cfg->warning_mode = m;
    if (config_save(u->cfg) == 0) {
        u->dirty = 0;
        char what[200];
        snprintf(what, sizeof(what), "显示模式切换为 %s", config_warnmode_name_zh(m));
        storage_log(u->cfg, "%s", what);
        toast(u, COL_GREEN, "已切换为%s / Mode switched", config_warnmode_name_zh(m));
        reload_mode_logo(u);
    } else {
        u->cfg->warning_mode = old;
        u->dirty = 1;
        storage_log(u->cfg, "显示模式切换保存失败，已回退");
        toast(u, COL_ACCENT, "切换失败，已回退原模式 / Switch failed");
    }
    close_modal(u);
}

static void reset_current_mode(Ui *u)
{
    int m = u->cfg->warning_mode;
    config_warnmode_defaults(&u->cfg->mode[m], m);
    if (m == WARN_MODE_DISABLED) {
        for (int i = 0; i < FLD_COUNT; i++) {
            u->cfg->show[i] = 1;
        }
    }
    char what[200];
    snprintf(what, sizeof(what), "%s 已恢复默认配置", config_warnmode_name_zh(m));
    save_mode_change(u, what);
    reload_mode_logo(u);
}

static void mode_export_custom(Ui *u)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/custom-layout.ini", u->cfg->data_dir);
    if (config_export_custom(u->cfg, path) == 0) {
        storage_log(u->cfg, "自定义布局已导出到 %s", path);
        toast(u, u->cfg->ram_mode ? COL_AMBER : COL_GREEN,
              "已导出到 %s%s", path,
              u->cfg->ram_mode ? "（内存模式，重启丢失）" : "");
    } else {
        storage_log(u->cfg, "自定义布局导出失败: %s", path);
        toast(u, COL_ACCENT, "导出失败 / Export failed");
    }
}

static void mode_import_custom(Ui *u)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/custom-layout.ini", u->cfg->data_dir);
    if (config_import_custom(u->cfg, path) == 0) {
        save_mode_change(u, "已导入自定义布局");
        reload_mode_logo(u);
        if (u->layout_sel >= u->cfg->mode[WARN_MODE_CUSTOM].elem_count) {
            u->layout_sel = u->cfg->mode[WARN_MODE_CUSTOM].elem_count > 0
                            ? u->cfg->mode[WARN_MODE_CUSTOM].elem_count - 1 : 0;
        }
        toast(u, COL_GREEN, "自定义布局已导入 / Layout imported");
    } else {
        storage_log(u->cfg, "自定义布局导入失败: %s", path);
        toast(u, COL_ACCENT, "导入失败，请检查 %s / Import failed", path);
    }
}

static void layout_add_element(Ui *u)
{
    WarnMode *m = &u->cfg->mode[WARN_MODE_CUSTOM];
    if (m->elem_count >= TDA_WARN_ELEM_MAX) {
        toast(u, COL_AMBER, "元素数量已达上限 %d / Element limit reached",
              TDA_WARN_ELEM_MAX);
        return;
    }
    int y = 120;
    for (int i = 0; i < m->elem_count; i++) {
        int bottom = m->elems[i].y + m->elems[i].h;
        if (bottom > y) {
            y = bottom;
        }
    }
    y += 20;
    if (y > 960) {
        y = 900;
    }
    WarnElem *e = &m->elems[m->elem_count++];
    memset(e, 0, sizeof(*e));
    e->type = WARN_ELEM_TEXT;
    e->show = 1;
    e->x = 300;
    e->y = y;
    e->w = 900;
    e->h = 60;
    e->px = 30;
    e->align = WARN_ALIGN_LEFT;
    e->color = COL_TEXT;
    e->gap = 120;
    e->wrap = 1;
    snprintf(e->zh, sizeof(e->zh), "自定义文本");
    snprintf(e->en, sizeof(e->en), "Custom text");
    u->layout_sel = m->elem_count - 1;
    save_mode_change(u, "自定义布局新增元素");
}

static void layout_delete_element(Ui *u)
{
    WarnMode *m = &u->cfg->mode[WARN_MODE_CUSTOM];
    if (u->layout_sel < 0 || u->layout_sel >= m->elem_count) {
        return;
    }
    int idx = u->layout_sel;
    for (int i = idx; i + 1 < m->elem_count; i++) {
        m->elems[i] = m->elems[i + 1];
    }
    m->elem_count--;
    if (u->layout_sel >= m->elem_count) {
        u->layout_sel = m->elem_count > 0 ? m->elem_count - 1 : 0;
    }
    save_mode_change(u, "自定义布局删除元素");
}

static const unsigned ELEM_COLORS[] = {
    0xFFF2F5FAu, 0xFF93A0B6u, 0xFFC9D2E2u, 0xFFE23B4Eu,
    0xFFF0B429u, 0xFF35C08Au, 0xFF4C8DFFu, 0xFF101827u
};
#define ELEM_COLOR_COUNT ((int)(sizeof(ELEM_COLORS) / sizeof(ELEM_COLORS[0])))

static void draw_logo_card(Ui *u, int x, int y, int w, int h, int mode)
{
    gfx_fill_round(&u->g, Sx(u, x), Sy(u, y), Ss(u, w), Ss(u, h),
                   Ss(u, 14), 0xFF0A111Du);
    gfx_outline_round(&u->g, Sx(u, x), Sy(u, y), Ss(u, w), Ss(u, h),
                      Ss(u, 14), Ss(u, 1), COL_BORDER);
    Image *img = mode_logo_image(u, mode);
    if (!img) {
        txt_center(u, x + w / 2, y + h / 2, 18, COL_DIM, "无 LOGO / No logo");
        return;
    }
    int maxw = Ss(u, w - 30), maxh = Ss(u, h - 30);
    double k = (double)maxw / img->w;
    double ky = (double)maxh / img->h;
    if (ky < k) {
        k = ky;
    }
    int dw = (int)lround(img->w * k);
    int dh = (int)lround(img->h * k);
    gfx_image_rgba(&u->g, Sx(u, x + w / 2) - dw / 2, Sy(u, y + h / 2) - dh / 2,
                   dw, dh, img->rgba, img->w, img->h);
}

static int layout_overlap_count(WarnMode *m)
{
    int count = 0;
    for (int i = 0; i < m->elem_count; i++) {
        WarnElem *a = &m->elems[i];
        if (!a->show) {
            continue;
        }
        for (int j = i + 1; j < m->elem_count; j++) {
            WarnElem *b = &m->elems[j];
            if (!b->show) {
                continue;
            }
            if (a->x < b->x + b->w && b->x < a->x + a->w &&
                a->y < b->y + b->h && b->y < a->y + a->h) {
                count++;
            }
        }
    }
    return count;
}

static void draw_layout_preview(Ui *u, int panel_x, int panel_y, int panel_w,
                                int panel_h, int highlight)
{
    int px = Sx(u, panel_x), py = Sy(u, panel_y);
    int pw = Ss(u, panel_w), ph = Ss(u, panel_h);
    gfx_fill_round(&u->g, px, py, pw, ph, Ss(u, 14), 0xFF0A111Du);
    double k = (double)pw / 1920.0;
    double ky = (double)ph / 1080.0;
    if (ky < k) {
        k = ky;
    }
    int cw = (int)lround(1920.0 * k);
    int ch = (int)lround(1080.0 * k);
    int cx = px + (pw - cw) / 2;
    int cy = py + (ph - ch) / 2;
    Ui pv = *u;
    pv.scale = u->scale * k;
    pv.ox = cx;
    pv.oy = cy;
    gfx_gradient(&u->g, cx, cy, cw, ch, COL_BG_TOP, COL_BG_BOTTOM);
    WarnMode *m = &u->cfg->mode[WARN_MODE_CUSTOM];
    for (int i = 0; i < m->elem_count; i++) {
        draw_custom_element(&pv, m, &m->elems[i]);
    }
    if (highlight >= 0 && highlight < m->elem_count) {
        WarnElem *e = &m->elems[highlight];
        int rx = cx + (int)lround(e->x * pv.scale);
        int ry = cy + (int)lround(e->y * pv.scale);
        int rw = (int)lround(e->w * pv.scale);
        int rh = (int)lround(e->h * pv.scale);
        gfx_outline_round(&u->g, rx, ry, rw, rh, Ss(u, 4), Ss(u, 2), COL_ACCENT);
    }
    gfx_outline_round(&u->g, px, py, pw, ph, Ss(u, 14), Ss(u, 1), COL_BORDER);
}

static void render_layout_editor(Ui *u)
{
    WarnMode *m = &u->cfg->mode[WARN_MODE_CUSTOM];
    draw_content_header(u, "自定义布局编辑器", "Custom layout editor",
                        "实时预览 · 修改立即保存 / Live preview, saved immediately");
    gfx_fill_round(&u->g, Sx(u, 392), Sy(u, 236), Ss(u, 560), Ss(u, 720),
                   Ss(u, 14), 0xFF0A111Du);
    gfx_outline_round(&u->g, Sx(u, 392), Sy(u, 236), Ss(u, 560), Ss(u, 720),
                      Ss(u, 14), Ss(u, 1), COL_BORDER);
    txt(u, 420, 272, 20, COL_TEXT, "元素列表 / Elements");
    int visible = 12;
    int start = u->layout_sel - visible + 1;
    if (start < 0) {
        start = 0;
    }
    if (start > m->elem_count - visible) {
        start = m->elem_count - visible;
    }
    if (start < 0) {
        start = 0;
    }
    if (m->elem_count == 0) {
        txt(u, 420, 330, 18, COL_DIM, "无元素，按 N 添加 / No elements, press N");
    }
    for (int i = start; i < m->elem_count && i < start + visible; i++) {
        WarnElem *e = &m->elems[i];
        int y = 294 + (i - start) * 52;
        int sel = (u->layout_sel == i);
        if (sel) {
            gfx_fill_round(&u->g, Sx(u, 412), Sy(u, y), Ss(u, 518), Ss(u, 44),
                           Ss(u, 8), COL_PANEL2);
            gfx_outline_round(&u->g, Sx(u, 412), Sy(u, y), Ss(u, 518), Ss(u, 44),
                              Ss(u, 8), Ss(u, 2), COL_BLUE);
        }
        char line[160];
        snprintf(line, sizeof(line), "%d. %s", i + 1, config_elem_type_name(e->type));
        txt(u, 432, y + 29, 19, sel ? COL_TEXT : COL_WHITE_DIM, line);
        if (e->type == WARN_ELEM_FIELD) {
            txt(u, 690, y + 29, 14, COL_DIM, config_field_key(e->fld));
        }
        txt_right(u, 910, y + 29, 15, e->show ? COL_GREEN : COL_DIM,
                  e->show ? "显示 / shown" : "隐藏 / hidden");
    }

    draw_layout_preview(u, 986, 236, 880, 495, u->layout_sel);
    WarnElem *e = (u->layout_sel >= 0 && u->layout_sel < m->elem_count)
                  ? &m->elems[u->layout_sel] : NULL;
    int y = 766;
    if (e) {
        char color[16];
        config_color_to_hex(e->color, color, sizeof(color));
        char line[256];
        snprintf(line, sizeof(line), "类型 %s · 字段 %s · 显示 %s · 对齐 %s",
                 config_elem_type_name(e->type), config_field_key(e->fld),
                 e->show ? "是" : "否",
                 e->align == WARN_ALIGN_CENTER ? "居中" :
                 (e->align == WARN_ALIGN_RIGHT ? "右" : "左"));
        txt(u, 986, y, 18, COL_WHITE_DIM, line);
        snprintf(line, sizeof(line), "位置 (%d,%d) · 尺寸 %d×%d · 字号 %d px",
                 e->x, e->y, e->w, e->h, e->px);
        txt(u, 986, y + 28, 18, COL_WHITE_DIM, line);
        snprintf(line, sizeof(line), "颜色 #%s · 间距 %d%% · 换行 %s",
                 color, e->gap, e->wrap ? "开" : "关");
        txt(u, 986, y + 56, 18, COL_WHITE_DIM, line);
    } else {
        txt(u, 986, y, 18, COL_DIM, "选择元素查看属性 / Select an element");
    }
    int overlaps = layout_overlap_count(m);
    if (overlaps == 0) {
        txt(u, 986, y + 100, 17, COL_GREEN,
            "布局检查：无元素重叠 / No overlapping elements");
    } else {
        char line[160];
        snprintf(line, sizeof(line),
                 "布局检查：检测到 %d 处重叠，请调整位置 / %d overlaps", overlaps, overlaps);
        txt(u, 986, y + 100, 17, COL_AMBER, line);
    }
    txt(u, 986, y + 132, 16, COL_DIM,
        "管理快捷键、密码验证、关机/重启二次确认不受布局影响。");
    txt(u, 986, y + 154, 15, COL_DIM,
        "Admin shortcut, password and power confirmations always remain active.");

    draw_footer_hints(u,
        "↑↓ 选择 · Enter 属性 · Space 显示/隐藏 · N 添加 · X 删除 · R 恢复默认 · E 导出 · I 导入 · Esc 返回");
}

static void render_modes_tab(Ui *u)
{
    if (u->layout_edit) {
        render_layout_editor(u);
        return;
    }
    WarnMode *m = current_mode(u);
    draw_content_header(u, "显示模式配置", "Display modes",
                        "切换需二次确认 · 修改立即保存 / Confirm before switching");
    int top = 238;
    for (int i = 0; i < MODE_ROWS; i++) {
        int y = top + i * 42;
        int sel = (u->mode_sel == i);
        gfx_fill_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1120), Ss(u, 36),
                       Ss(u, 7), sel ? COL_PANEL2 : 0xFF0A111Du);
        if (sel) {
            gfx_outline_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1120), Ss(u, 36),
                              Ss(u, 7), Ss(u, 2), COL_BLUE);
            gfx_fill(&u->g, Sx(u, 392), Sy(u, y + 5), Ss(u, 4), Ss(u, 26), COL_BLUE);
        }
        char lab[160];
        mode_row_label(i, lab, sizeof(lab));
        txt(u, 420, y + 25, 18, sel ? COL_TEXT : COL_WHITE_DIM, lab);

        char **dst = NULL;
        size_t cap = 0;
        int maxchars = 0;
        const char *edit_label = NULL;
        char *text_dst = NULL;
        if (mode_row_text(u, i, &text_dst, &cap, &maxchars, &edit_label)) {
            dst = &text_dst;
        }
        if (u->editing && u->edit_dst && dst && u->edit_dst == *dst) {
            int vx = Sx(u, 820);
            int vmax = Sx(u, 1480);
            int prefix = u->edit_cursor < 4000 ? u->edit_cursor : 4000;
            char pre[4096];
            memcpy(pre, u->edit ? u->edit : "", (size_t)prefix);
            pre[prefix] = '\0';
            int cursor_px = font_text_width(u->font, pre, Ss(u, 17));
            int avail = vmax - vx;
            if (cursor_px - u->edit_scroll > avail - Ss(u, 20)) {
                u->edit_scroll = cursor_px - avail + Ss(u, 20);
            }
            if (cursor_px < u->edit_scroll) {
                u->edit_scroll = cursor_px;
            }
            if (u->edit_scroll < 0) {
                u->edit_scroll = 0;
            }
            txt_clip_px(u, vx - u->edit_scroll, y + 25, Ss(u, 17), COL_TEXT,
                        u->edit ? u->edit : "", vx, vmax);
            if (((u->now_ms / 500) & 1) == 0) {
                gfx_fill(&u->g, vx + cursor_px - u->edit_scroll, Sy(u, y + 10),
                         Ss(u, 2), Ss(u, 20), COL_TEXT);
            }
        } else {
            char val[1024];
            mode_row_value(u, i, val, sizeof(val));
            txt_clip_px(u, Sx(u, 820), Sy(u, y + 25), Ss(u, 17),
                        sel ? COL_TEXT : COL_MUTED, val, Sx(u, 820), Sx(u, 1480));
        }
    }

    gfx_fill_round(&u->g, Sx(u, 1540), Sy(u, 238), Ss(u, 326), Ss(u, 250),
                   Ss(u, 14), 0xFF0A111Du);
    gfx_outline_round(&u->g, Sx(u, 1540), Sy(u, 238), Ss(u, 326), Ss(u, 250),
                      Ss(u, 14), Ss(u, 1), COL_BORDER);
    draw_logo_card(u, 1560, 258, 286, 210, u->cfg->warning_mode);
    txt_center(u, 1703, 522, 17, COL_MUTED, "当前模式 LOGO / Mode logo");

    int y = 560;
    txt(u, 1540, y, 22, COL_TEXT, config_warnmode_name_zh(u->cfg->warning_mode));
    txt(u, 1540, y + 24, 15, COL_DIM,
        config_warnmode_name_en(u->cfg->warning_mode));
    if (u->cfg->warning_mode == WARN_MODE_COMPLIANCE) {
        txt(u, 1540, y + 62, 15, COL_WHITE_DIM, "仅显示 LOGO、合规声明和");
        txt(u, 1540, y + 82, 15, COL_WHITE_DIM, "右下角快捷键提示。");
    } else if (u->cfg->warning_mode == WARN_MODE_CUSTOM) {
        char b[96];
        snprintf(b, sizeof(b), "自定义布局：%d 个元素。", m->elem_count);
        txt(u, 1540, y + 62, 15, COL_WHITE_DIM, b);
        txt(u, 1540, y + 82, 15, COL_WHITE_DIM, "在布局编辑器中实时预览。");
    } else {
        txt(u, 1540, y + 62, 15, COL_WHITE_DIM, "完整警示页：标题、设备字段、");
        txt(u, 1540, y + 82, 15, COL_WHITE_DIM, "底部说明、快捷键提示和系统名。");
    }
    txt(u, 1540, y + 130, 14, COL_DIM, "三种模式独立保存 LOGO、文字和布局。");
    txt(u, 1540, y + 152, 14, COL_DIM, "管理入口与关机/重启确认始终有效。");
    txt(u, 1540, y + 186, 14, COL_AMBER, "切换模式时需二次确认。");

    draw_footer_hints(u,
        "↑↓ 选择 · Enter 编辑/执行 · R 恢复声明默认 · E 导出 · I 导入 · Tab 切换");
}

/* ------------------------------------------------------------------ */
/* Admin: logs and about                                              */
/* ------------------------------------------------------------------ */

static void render_logs_tab(Ui *u)
{
    draw_content_header(u, "操作日志", "Operation log",
                        u->cfg->ram_mode ? "内存模式 / RAM only" : "TDA-DATA /tda/admin.log");
    if (u->log_count == 0) {
        txt(u, 392, 280, 24, COL_DIM, "暂无日志 / No log entries yet");
    } else {
        int visible = 22;
        int start = u->log_count - visible - u->log_scroll;
        if (start < 0) start = 0;
        int count = 0;
        for (int i = start; i < u->log_count && count < visible; i++, count++) {
            int y = 258 + count * 32;
            txt_clip_px(u, Sx(u, 392), Sy(u, y), Ss(u, 18),
                        i == u->log_count - 1 ? COL_TEXT : COL_MUTED,
                        u->log_lines[i], Sx(u, 392), Sx(u, 1850));
        }
        char b[96];
        snprintf(b, sizeof(b), "共 %d 条记录 · ↑↓ 滚动 · PgUp/PgDn 快速滚动",
                 u->log_count);
        txt(u, 392, 986, 16, COL_DIM, b);
    }
    draw_footer_hints(u, "↑↓ 滚动 · Tab 切换页面 · Esc 返回警示页");
}

static void render_about_tab(Ui *u)
{
    draw_content_header(u, "关于", "About", "TDA-OS");
    int y = 260;
    char line[512];
    txt(u, 392, y, 19, COL_DIM, "软件版本 / Version");
    txt(u, 900, y, 22, COL_TEXT, TDA_VERSION);
    y += 52;
    txt(u, 392, y, 19, COL_DIM, "构建日期 / Build date");
    txt(u, 900, y, 22, COL_TEXT, TDA_BUILD_DATE);
    y += 52;
    size_t len = 0;
    char *rel = read_file("/proc/sys/kernel/osrelease", &len, 4096);
    char kernel[128] = "unknown";
    if (rel) {
        snprintf(kernel, sizeof(kernel), "%.*s", (int)strcspn(rel, "\n"), rel);
        free(rel);
    }
    txt(u, 392, y, 19, COL_DIM, "内核 / Kernel");
    txt(u, 900, y, 22, COL_TEXT, kernel);
    y += 52;
    snprintf(line, sizeof(line), "%d × %d", u->g.w, u->g.h);
    txt(u, 392, y, 19, COL_DIM, "显示分辨率 / Resolution");
    txt(u, 900, y, 22, COL_TEXT, line);
    y += 52;
    txt(u, 392, y, 19, COL_DIM, "持久化存储 / Storage");
    if (u->st->persistent) {
        snprintf(line, sizeof(line), "已连接 %s (%s)", u->st->device, u->cfg->data_dir);
    } else {
        snprintf(line, sizeof(line), "未连接：%s", u->st->error);
    }
    txt_clip_px(u, Sx(u, 900), Sy(u, y), Ss(u, 21),
                u->st->persistent ? COL_GREEN : COL_AMBER, line,
                Sx(u, 900), Sx(u, 1840));
    y += 52;
    snprintf(line, sizeof(line), "%d 个", u->input_count);
    txt(u, 392, y, 19, COL_DIM, "已连接键盘 / Keyboards");
    txt(u, 900, y, 22, COL_TEXT, line);
    y += 52;
    uint64_t up = (u->now_ms - u->start_ms) / 1000;
    snprintf(line, sizeof(line), "%llu 秒", (unsigned long long)up);
    txt(u, 392, y, 19, COL_DIM, "本次运行 / Uptime");
    txt(u, 900, y, 22, COL_TEXT, line);
    y += 52;
    txt(u, 392, y, 19, COL_DIM, "管理快捷键 / Shortcut");
    txt(u, 900, y, 22, COL_TEXT, u->cfg->shortcut);

    y += 56;
    txt(u, 392, y, 19, COL_DIM, "佐证信息 / Evidence");
    gfx_fill_round(&u->g, Sx(u, 878), Sy(u, y - 32), Ss(u, 952), Ss(u, 46),
                   Ss(u, 8), 0xFF0A111Du);
    gfx_outline_round(&u->g, Sx(u, 878), Sy(u, y - 32), Ss(u, 952), Ss(u, 46),
                      Ss(u, 8), Ss(u, 1), COL_BORDER);
    txt(u, 900, y, 24, COL_TEXT, "刘大硕 BI1IHA");
    txt_right(u, 1804, y, 16, COL_DIM, "只读 / Read-only");

    int ay = 744;
    static const char *const actions[ABOUT_ACTIONS] = {
        "重启设备 / Reboot device",
        "关机 / Power off",
        "安装到硬盘 / Install to disk",
        "返回警示页 / Return to warning page"
    };
    for (int i = 0; i < ABOUT_ACTIONS; i++) {
        int selected = (u->about_sel == i);
        int danger = (i == 1);
        int ry = ay + i * 58;
        gfx_fill_round(&u->g, Sx(u, 392), Sy(u, ry), Ss(u, 780), Ss(u, 52),
                       Ss(u, 10), danger ? 0xFF2A1218u
                                         : (selected ? COL_PANEL2 : 0xFF0A111Du));
        gfx_outline_round(&u->g, Sx(u, 392), Sy(u, ry), Ss(u, 780), Ss(u, 52),
                          Ss(u, 10), Ss(u, selected ? 2 : 1),
                          selected ? COL_BLUE
                                   : (danger ? COL_ACCENT_DARK : COL_BORDER));
        txt(u, 424, ry + 34, 22, danger ? 0xFFFF8A96u
                                        : (selected ? COL_TEXT : COL_WHITE_DIM),
            actions[i]);
        if (danger) {
            txt_right(u, 1140, ry + 34, 15, COL_ACCENT,
                      "高风险 · 先保存配置 / Caution");
        }
    }
    draw_footer_hints(u, "↑↓ 选择 · Enter 执行 · Tab 切换页面 · Esc 返回");
}

static void draw_inline_edit(Ui *u, int x, int y, int w, int px, const char *text)
{
    int vx = Sx(u, x);
    int vmax = Sx(u, x + w);
    int prefix = u->edit_cursor < 4000 ? u->edit_cursor : 4000;
    char pre[4096];
    memcpy(pre, text ? text : "", (size_t)prefix);
    pre[prefix] = '\0';
    int cursor_px = font_text_width(u->font, pre, Ss(u, px));
    int avail = vmax - vx;
    if (cursor_px - u->edit_scroll > avail - Ss(u, 20)) {
        u->edit_scroll = cursor_px - avail + Ss(u, 20);
    }
    if (cursor_px < u->edit_scroll) {
        u->edit_scroll = cursor_px;
    }
    if (u->edit_scroll < 0) {
        u->edit_scroll = 0;
    }
    txt_clip_px(u, vx - u->edit_scroll, Sy(u, y), Ss(u, px), COL_TEXT,
                text ? text : "", vx, vmax);
    if (((u->now_ms / 500) & 1) == 0) {
        gfx_fill(&u->g, vx + cursor_px - u->edit_scroll, Sy(u, y - 18),
                 Ss(u, 2), Ss(u, 22), COL_TEXT);
    }
}

/* ------------------------------------------------------------------ */
/* Modals                                                             */
/* ------------------------------------------------------------------ */

static void render_modal(Ui *u)
{
    gfx_fill(&u->g, 0, 0, u->g.w, u->g.h, 0xA6000000u);
    if (u->modal == MODAL_WARN_POWEROFF || u->modal == MODAL_WARN_REBOOT) {
        int poweroff = (u->modal == MODAL_WARN_POWEROFF);
        uint32_t danger = poweroff ? COL_ACCENT : COL_AMBER;
        int x = 540, y = 292, w = 840, h = 496;
        gfx_fill_round(&u->g, Sx(u, x), Sy(u, y), Ss(u, w), Ss(u, h),
                       Ss(u, 26), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, x), Sy(u, y), Ss(u, w), Ss(u, h),
                          Ss(u, 26), Ss(u, 3), danger);
        txt_center(u, 960, y + 84, 38, COL_TEXT, u->modal_title);
        txt_center(u, 960, y + 148, 24, COL_WHITE_DIM,
                   poweroff ? "操作类型：关机 / Action: Power off"
                            : "操作类型：重启 / Action: Restart");
        uint64_t left = u->warn_deadline > u->now_ms
                        ? (u->warn_deadline - u->now_ms + 999) / 1000 : 0;
        char sec[32];
        snprintf(sec, sizeof(sec), "%llu", (unsigned long long)left);
        txt_center(u, 960, y + 282, 92, danger, sec);
        txt_center(u, 960, y + 322, 20, COL_MUTED,
                   "秒后自动取消 / seconds until automatic cancel");
        txt_center(u, 960, y + 390, 22, COL_TEXT,
                   poweroff ? "[Enter / Y] 立即关机    [Esc / N] 取消"
                            : "[Enter / Y] 立即重启    [Esc / N] 取消");
        txt_center(u, 960, y + 432, 17, COL_DIM,
                   "倒计时结束或取消均不会执行操作 / Timeout or cancel performs no action");
        return;
    }
    if (u->modal == MODAL_USB) {
        gfx_fill_round(&u->g, Sx(u, 300), Sy(u, 90), Ss(u, 1320), Ss(u, 900),
                       Ss(u, 24), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, 300), Sy(u, 90), Ss(u, 1320), Ss(u, 900),
                          Ss(u, 24), Ss(u, 2), COL_BLUE);
        if (u->usb_stage == USB_STAGE_PARTITION) {
            txt(u, 350, 164, 32, COL_TEXT, "从 USB 导入 LOGO / Import logo from USB");
            txt(u, 350, 194, 18, COL_MUTED,
                "USB 分区仅以只读方式挂载；导入前请确认设备。 / USB is mounted read-only.");
            if (u->usb_vol_count == 0) {
                char **lines = NULL;
                int nl = font_wrap(u->font, u->usb_notice[0] ? u->usb_notice
                                      : "请插入 U 盘 / Insert a USB drive",
                                      Ss(u, 22), Ss(u, 1100), &lines, 3, "…");
                for (int i = 0; i < nl; i++) {
                    txt_center(u, 960, 320 + i * 38, 22, COL_AMBER, lines[i]);
                    free(lines[i]);
                }
                free(lines);
                txt(u, 360, 470, 17, COL_MUTED, "诊断 / Diagnostics");
                char **dl = NULL;
                int nd = font_wrap(u->font,
                                   u->usb_diag_text[0] ? u->usb_diag_text
                                                       : "正在检测 USB 状态…",
                                   Ss(u, 17), Ss(u, 1180), &dl, 3, "…");
                for (int i = 0; i < nd; i++) {
                    txt(u, 360, 502 + i * 26, 17, COL_WHITE_DIM, dl[i]);
                    free(dl[i]);
                }
                free(dl);
                txt_center(u, 960, 620, 18, COL_DIM,
                           "支持 FAT12/16/32、exFAT、NTFS；PNG、JPG/JPEG、ICO、BMP，单文件不超过 10 MB。");
                txt_center(u, 960, 658, 17, COL_MUTED,
                           "实体机：更换 USB 2.0/3.0 端口，检查 BIOS 的 XHCI Hand-off 和供电。");
                txt_center(u, 960, 690, 17, COL_MUTED,
                           "VMware：启动宿主 USB 仲裁服务，并在“虚拟机 → 可移除设备”中连接 U 盘。");
                txt_center(u, 960, 742, 17, COL_DIM,
                           "插入或拔出后自动重新扫描；也可以按 R 手动刷新。");
            } else {
                txt(u, 380, 248, 15, COL_DIM, "设备 / Device");
                txt(u, 800, 248, 15, COL_DIM, "文件系统 / FS");
                txt_right(u, 1120, 248, 15, COL_DIM, "容量 / Size");
                txt(u, 1150, 248, 15, COL_DIM, "卷标 / Label");
                txt(u, 1400, 248, 15, COL_DIM, "状态 / Status");
                for (int row = 0; row < USB_PART_ROWS; row++) {
                    int idx = u->usb_vol_scroll + row;
                    if (idx >= u->usb_vol_count) {
                        break;
                    }
                    int y = 262 + row * 74;
                    int sel = (idx == u->usb_vol_sel);
                    gfx_fill_round(&u->g, Sx(u, 370), Sy(u, y), Ss(u, 1190), Ss(u, 66),
                                   Ss(u, 8), sel ? COL_PANEL2 : 0xFF0A111Du);
                    if (sel) {
                        gfx_outline_round(&u->g, Sx(u, 370), Sy(u, y), Ss(u, 1190), Ss(u, 66),
                                          Ss(u, 8), Ss(u, 2), COL_BLUE);
                    }
                    UsbVolume *v = &u->usb_vols[idx];
                    char sz[32];
                    if (v->bytes >= (uint64_t)1024 * 1024 * 1024) {
                        snprintf(sz, sizeof(sz), "%.1f GiB",
                                 (double)v->bytes / (1024.0 * 1024.0 * 1024.0));
                    } else {
                        snprintf(sz, sizeof(sz), "%.0f MiB",
                                 (double)v->bytes / (1024.0 * 1024.0));
                    }
                    txt(u, 400, y + 28, 19, sel ? COL_TEXT : COL_WHITE_DIM, v->dev);
                    char meta[160];
                    if (v->model[0] && v->speed[0]) {
                        snprintf(meta, sizeof(meta), "%s · %s", v->model, v->speed);
                    } else {
                        snprintf(meta, sizeof(meta), "%s", v->model[0] ? v->model
                                                                     : v->speed);
                    }
                    if (meta[0]) {
                        txt_clip_px(u, Sx(u, 400), Sy(u, y + 52), Ss(u, 14), COL_DIM,
                                    meta, Sx(u, 400), Sx(u, 785));
                    }
                    txt(u, 800, y + 40, 18, sel ? COL_TEXT : COL_MUTED, v->fs_label);
                    txt_right(u, 1120, y + 40, 18, COL_MUTED, sz);
                    txt_clip_px(u, Sx(u, 1150), Sy(u, y + 40), Ss(u, 16), COL_DIM,
                                v->label[0] ? v->label : "—",
                                Sx(u, 1150), Sx(u, 1380));
                    txt(u, 1400, y + 40, 16, COL_MUTED, "未挂载");
                }
            }
            if (u->modal_err[0]) {
                txt_center(u, 960, 908, 19, COL_ACCENT, u->modal_err);
            }
            txt_center(u, 960, 950, 18, COL_DIM,
                       "↑↓ 选择 · Enter 只读挂载 · R 刷新 · Esc 取消 / Arrows, Enter, R, Esc");
            return;
        }
        if (u->usb_stage == USB_STAGE_BROWSE) {
            txt(u, 350, 160, 31, COL_TEXT, "浏览 USB 文件 / Browse USB files");
            char path[700];
            snprintf(path, sizeof(path), "%s / %s%s",
                     u->usb_vol_label[0] ? u->usb_vol_label : u->usb_dev,
                     u->usb_cwd[0] ? u->usb_cwd : "根目录 / root",
                     u->usb_cwd[0] ? "" : "");
            txt_clip_px(u, Sx(u, 350), Sy(u, 194), Ss(u, 17), COL_MUTED, path,
                        Sx(u, 350), Sx(u, 1480));
            char info[160];
            snprintf(info, sizeof(info), "%s · 只读 / read-only", u->usb_fs);
            txt_right(u, 1510, 194, 16, COL_GREEN, info);
            for (int row = 0; row < USB_LIST_ROWS; row++) {
                int idx = u->usb_entry_scroll + row;
                if (idx >= u->usb_entry_count) {
                    break;
                }
                int y = 230 + row * 52;
                int sel = (idx == u->usb_entry_sel);
                gfx_fill_round(&u->g, Sx(u, 340), Sy(u, y), Ss(u, 830), Ss(u, 44),
                               Ss(u, 7), sel ? COL_PANEL2 : 0xFF0A111Du);
                if (sel) {
                    gfx_outline_round(&u->g, Sx(u, 340), Sy(u, y), Ss(u, 830), Ss(u, 44),
                                      Ss(u, 7), Ss(u, 2), COL_BLUE);
                }
                UsbEntry *e = &u->usb_entries[idx];
                char label[300];
                if (strcmp(e->name, "..") == 0) {
                    snprintf(label, sizeof(label), "‹ 上级目录 / Parent");
                } else if (e->is_dir) {
                    snprintf(label, sizeof(label), "▸ %s/", e->name);
                } else {
                    snprintf(label, sizeof(label), "%s", e->name);
                }
                txt_clip_px(u, Sx(u, 370), Sy(u, y + 29), Ss(u, 19),
                            e->is_dir ? (sel ? COL_TEXT : COL_BLUE)
                                      : (sel ? COL_TEXT : COL_WHITE_DIM),
                            label, Sx(u, 370), Sx(u, 990));
                if (!e->is_dir) {
                    char sz[32];
                    if (e->size >= 1024 * 1024) {
                        snprintf(sz, sizeof(sz), "%.1f MiB",
                                 (double)e->size / (1024.0 * 1024.0));
                    } else {
                        snprintf(sz, sizeof(sz), "%.0f KiB",
                                 (double)e->size / 1024.0);
                    }
                    txt_right(u, 1140, y + 29, 16, COL_DIM, sz);
                }
            }
            gfx_fill_round(&u->g, Sx(u, 1200), Sy(u, 230), Ss(u, 370), Ss(u, 520),
                           Ss(u, 14), 0xFF0A111Du);
            gfx_outline_round(&u->g, Sx(u, 1200), Sy(u, 230), Ss(u, 370), Ss(u, 520),
                              Ss(u, 14), Ss(u, 1), COL_BORDER);
            txt(u, 1230, 270, 20, COL_TEXT, "USB 信息 / USB");
            txt(u, 1230, 300, 16, COL_WHITE_DIM, u->usb_dev);
            txt_clip_px(u, Sx(u, 1230), Sy(u, 324), Ss(u, 15), COL_MUTED,
                        u->usb_model[0] ? u->usb_model : "—",
                        Sx(u, 1230), Sx(u, 1560));
            txt(u, 1230, 348, 15, COL_MUTED,
                u->usb_speed[0] ? u->usb_speed : "USB 速度未知");
            txt(u, 1230, 372, 15, COL_MUTED, u->usb_fs);
            char sz[32];
            if (u->usb_bytes >= (uint64_t)1024 * 1024 * 1024) {
                snprintf(sz, sizeof(sz), "%.1f GiB",
                         (double)u->usb_bytes / (1024.0 * 1024.0 * 1024.0));
            } else {
                snprintf(sz, sizeof(sz), "%.0f MiB",
                         (double)u->usb_bytes / (1024.0 * 1024.0));
            }
            txt(u, 1230, 396, 15, COL_MUTED, sz);
            txt(u, 1230, 424, 15, COL_GREEN, "只读挂载 / Read-only");
            txt(u, 1230, 466, 18, COL_TEXT, "允许格式 / Formats");
            txt(u, 1230, 496, 16, COL_WHITE_DIM, "PNG（保留透明）");
            txt(u, 1230, 522, 16, COL_WHITE_DIM, "JPG/JPEG（不透明）");
            txt(u, 1230, 548, 16, COL_WHITE_DIM, "ICO（自动选尺寸）");
            txt(u, 1230, 574, 16, COL_WHITE_DIM, "BMP");
            txt(u, 1230, 612, 16, COL_AMBER, "单文件 ≤ 10 MB");
            txt(u, 1230, 638, 16, COL_AMBER, "最大 4096×4096");
            txt(u, 1230, 676, 15, COL_DIM, "仅显示支持的图像文件；");
            txt(u, 1230, 698, 15, COL_DIM, "符号链接和特殊文件被忽略。");
            if (u->modal_err[0]) {
                txt_center(u, 960, 910, 19, COL_ACCENT, u->modal_err);
            }
            if (u->usb_notice[0]) {
                txt_center(u, 960, 910, 17, COL_AMBER, u->usb_notice);
            }
            txt_center(u, 960, 950, 18, COL_DIM,
                       "↑↓ 选择 · Enter 打开/选择 · Backspace 上级 · R 刷新 · U 安全弹出 · Esc 返回");
            return;
        }
        /* Confirmation */
        txt(u, 350, 160, 31, COL_TEXT, "确认替换 LOGO / Confirm logo replacement");
        char sub[300];
        snprintf(sub, sizeof(sub), "目标模式：%s / %s",
                 config_warnmode_name_zh(u->cfg->warning_mode),
                 config_warnmode_name_en(u->cfg->warning_mode));
        txt(u, 350, 194, 18, COL_AMBER, sub);
        /* Checkerboard makes PNG transparency visible. */
        for (int yy = 0; yy < 520; yy += 26) {
            for (int xx = 0; xx < 620; xx += 26) {
                uint32_t c = (((xx / 26) + (yy / 26)) & 1)
                    ? 0xFF172234u : 0xFF0B111Cu;
                gfx_fill(&u->g, Sx(u, 350 + xx), Sy(u, 226 + yy),
                         Ss(u, 26), Ss(u, 26), c);
            }
        }
        gfx_outline_round(&u->g, Sx(u, 350), Sy(u, 226), Ss(u, 620), Ss(u, 520),
                          Ss(u, 10), Ss(u, 1), COL_BORDER);
        if (u->has_preview) {
            int maxw = Ss(u, 560), maxh = Ss(u, 460);
            int w = maxw, h = (int)((double)maxw * u->logo_preview.h / u->logo_preview.w);
            if (h > maxh) {
                h = maxh;
                w = (int)((double)maxh * u->logo_preview.w / u->logo_preview.h);
            }
            gfx_image_rgba(&u->g, Sx(u, 660) - w / 2, Sy(u, 486) - h / 2,
                           w, h, u->logo_preview.rgba,
                           u->logo_preview.w, u->logo_preview.h);
        }
        txt_center(u, 660, 780, 16, COL_DIM,
                   "预览：透明区域显示棋盘格 / Checkerboard shows transparency");
        txt(u, 1010, 250, 19, COL_DIM, "文件 / File");
        txt_clip_px(u, Sx(u, 1010), Sy(u, 278), Ss(u, 20), COL_TEXT,
                    u->usb_file_name, Sx(u, 1010), Sx(u, 1530));
        char meta[220];
        char sizebuf[32];
        human_size(u->usb_data_len, sizebuf, sizeof(sizebuf));
        snprintf(meta, sizeof(meta), "%s · %dx%d · %s",
                 u->usb_file_type, u->usb_file_w, u->usb_file_h, sizebuf);
        txt(u, 1010, 314, 17, COL_WHITE_DIM, meta);
        txt(u, 1010, 344, 16, COL_MUTED,
            u->usb_source_has_alpha ? "含透明通道 / Transparency preserved"
                                    : "不透明图像 / Opaque image");
        if (!u->usb_source_has_alpha) {
            txt(u, 1010, 368, 15, COL_AMBER,
                "无透明通道，按原图背景显示 / Opaque image");
        }
        txt(u, 1010, 414, 18, COL_TEXT, "导入后 / After import");
        txt(u, 1010, 444, 16, COL_WHITE_DIM,
            "• 当前模式立即刷新，其他模式不变。");
        txt(u, 1010, 470, 16, COL_WHITE_DIM,
            "• 原 LOGO 备份为 mode-<模式>.bak。");
        txt(u, 1010, 496, 16, COL_WHITE_DIM,
            "• 文件复制到 TDA-DATA，不保存 USB 路径。");
        txt(u, 1010, 522, 16, COL_WHITE_DIM,
            "• 导入后 USB 只读卸载，可安全拔出。");
        txt(u, 1010, 566, 15, COL_DIM,
            "写入采用临时文件、回读校验和原子替换；");
        txt(u, 1010, 588, 15, COL_DIM,
            "失败时保留原 LOGO。");
        if (u->modal_err[0]) {
            txt_center(u, 960, 850, 19, COL_ACCENT, u->modal_err);
        }
        txt_center(u, 960, 912, 20, COL_TEXT,
                   "[Enter / Y] 确认导入    [Esc / N] 返回    [U] 安全弹出");
        txt_center(u, 960, 946, 16, COL_DIM,
                   "仅替换当前显示模式的 LOGO / Current display mode only");
        return;
    }

    if (u->modal == MODAL_LOGO) {
        gfx_fill_round(&u->g, Sx(u, 360), Sy(u, 150), Ss(u, 1200), Ss(u, 780),
                       Ss(u, 24), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, 360), Sy(u, 150), Ss(u, 1200), Ss(u, 780),
                          Ss(u, 24), Ss(u, 2), COL_BLUE);
        txt(u, 410, 224, 34, COL_TEXT, u->modal_title);
        txt(u, 410, 254, 18, COL_MUTED,
            "↑↓ 选择 · Enter 应用 · Esc 取消 / Select with arrows, Enter to apply");
        txt(u, 410, 278, 17, COL_AMBER,
            "U 从 USB 导入 LOGO · D 恢复默认 LOGO / U import from USB, D restore default");
        int visible = 8;
        for (int i = 0; i < u->logo_count && i < visible; i++) {
            int y = 296 + i * 72;
            int selected = (u->logo_sel == i);
            if (selected) {
                gfx_fill_round(&u->g, Sx(u, 408), Sy(u, y), Ss(u, 660), Ss(u, 60),
                               Ss(u, 8), COL_PANEL2);
                gfx_outline_round(&u->g, Sx(u, 408), Sy(u, y), Ss(u, 660), Ss(u, 60),
                                  Ss(u, 8), Ss(u, 2), COL_BLUE);
            }
            const char *name = i == 0
                ? "内置 Logo.png · 完整警示 / Logo.png"
                : i == 1
                  ? "内置 GB.png · 合规声明 / GB.png"
                  : i == 2
                    ? "内置 Login.png · 完整警示 / Login.png"
                    : u->logo_names[i];
            int active = logo_item_is_active(u, i);
            txt_clip_px(u, Sx(u, 428), Sy(u, y + 39), Ss(u, 20),
                        selected ? COL_TEXT : COL_WHITE_DIM, name,
                        Sx(u, 428), Sx(u, active ? 930 : 1048));
            if (active) {
                txt_right(u, 1048, y + 38, 14, COL_GREEN, "● 当前 / Active");
            }
        }
        WarnMode *lm = current_mode(u);
        if (lm->logo[0]) {
            char custom[240];
            snprintf(custom, sizeof(custom), "当前自定义 / Current custom: %s", lm->logo);
            txt(u, 428, 860, 16, COL_AMBER, custom);
        }
        txt(u, 428, 888, 17, COL_DIM,
            "LOGO 仅影响当前显示模式；登录页始终固定使用 Login.png。");
        txt(u, 428, 912, 17, COL_DIM,
            "Applies to the current mode only; the login page always uses Login.png.");
        gfx_fill_round(&u->g, Sx(u, 1100), Sy(u, 290), Ss(u, 420), Ss(u, 420),
                       Ss(u, 14), 0xFF0A111Du);
        gfx_outline_round(&u->g, Sx(u, 1100), Sy(u, 290), Ss(u, 420), Ss(u, 420),
                          Ss(u, 14), Ss(u, 1), COL_BORDER);
        if (u->has_preview) {
            int h = Ss(u, 330);
            int w = (int)((double)h * u->logo_preview.w / u->logo_preview.h);
            if (w > Ss(u, 360)) {
                w = Ss(u, 360);
                h = (int)((double)w * u->logo_preview.h / u->logo_preview.w);
            }
            gfx_image_rgba(&u->g, Sx(u, 1310) - w / 2, Sy(u, 500) - h / 2,
                           w, h, u->logo_preview.rgba, u->logo_preview.w, u->logo_preview.h);
        } else {
            txt_center(u, 1310, 510, 20, COL_DIM,
                       u->logo_sel <= 2 ? "内置 LOGO / Built-in" : "无法预览 / No preview");
        }
        txt_center(u, 1310, 752, 15, COL_DIM,
                   "预览选中项 / Preview of selected item");
        if (u->modal_err[0]) {
            txt_center(u, 960, 880, 20, COL_ACCENT, u->modal_err);
        }
        return;
    }

    if (u->modal == MODAL_PASSWORD) {
        gfx_fill_round(&u->g, Sx(u, 560), Sy(u, 190), Ss(u, 800), Ss(u, 700),
                       Ss(u, 24), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, 560), Sy(u, 190), Ss(u, 800), Ss(u, 700),
                          Ss(u, 24), Ss(u, 2), COL_BLUE);
        txt_center(u, 960, 272, 34, COL_TEXT, "修改管理密码");
        txt_center(u, 960, 302, 18, COL_MUTED, "Change administrator password");
        static const char *const labels[3] = {
            "当前密码 / Current password",
            "新密码 / New password",
            "确认新密码 / Confirm new password"
        };
        char *bufs[3] = {u->pw_current, u->pw_new, u->pw_confirm};
        (void)bufs;
        int *lens[3] = {&u->pw_len[0], &u->pw_len[1], &u->pw_len[2]};
        for (int i = 0; i < 3; i++) {
            int y = 350 + i * 108;
            txt(u, 620, y, 18, COL_MUTED, labels[i]);
            int selected = (u->pw_focus == i);
            gfx_fill_round(&u->g, Sx(u, 620), Sy(u, y + 14), Ss(u, 680), Ss(u, 70),
                           Ss(u, 12), COL_INPUT);
            gfx_outline_round(&u->g, Sx(u, 620), Sy(u, y + 14), Ss(u, 680), Ss(u, 70),
                              Ss(u, 12), Ss(u, selected ? 2 : 1),
                              selected ? COL_BLUE : COL_BORDER);
            int x = Sx(u, 648);
            int base = Sy(u, y + 60);
            for (int k = 0; k < *lens[i]; k++) {
                font_draw_char(&u->g, u->font, x, base, Ss(u, 28), COL_TEXT, 0x2022);
                x += Ss(u, 16);
            }
            if (selected && ((u->now_ms / 500) & 1) == 0) {
                gfx_fill(&u->g, x, Sy(u, y + 30), Ss(u, 2), Ss(u, 34), COL_TEXT);
            }
        }
        if (u->modal_err[0]) {
            txt_center(u, 960, 704, 20, COL_ACCENT, u->modal_err);
        }
        if (input_caps_lock(u->input)) {
            txt_center(u, 960, 676, 17, COL_AMBER,
                       "Caps Lock 已开启：密码区分大小写 / Caps Lock is ON; case-sensitive");
        }
        txt_center(u, 960, 750, 17, COL_DIM,
                   "至少 8 位，包含字母和数字等两类字符 / At least 8 chars, two character classes");
        txt_center(u, 960, 812, 18, COL_DIM,
                   "Tab 切换 · Enter 确认 · Esc 取消 / Tab to move, Enter to confirm");
        return;
    }

    if (u->modal == MODAL_MODE) {
        gfx_fill_round(&u->g, Sx(u, 460), Sy(u, 190), Ss(u, 1000), Ss(u, 700),
                       Ss(u, 24), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, 460), Sy(u, 190), Ss(u, 1000), Ss(u, 700),
                          Ss(u, 24), Ss(u, 2), COL_BLUE);
        txt_center(u, 960, 262, 34, COL_TEXT, "选择显示模式 / Select display mode");
        txt_center(u, 960, 294, 18, COL_MUTED,
                   "切换前会显示影响说明并二次确认 / A confirmation follows");
        for (int i = 0; i < WARN_MODE_COUNT; i++) {
            int y = 330 + i * 126;
            int sel = (u->mode_choice == i);
            if (sel) {
                gfx_fill_round(&u->g, Sx(u, 510), Sy(u, y), Ss(u, 900), Ss(u, 108),
                               Ss(u, 12), COL_PANEL2);
                gfx_outline_round(&u->g, Sx(u, 510), Sy(u, y), Ss(u, 900), Ss(u, 108),
                                  Ss(u, 12), Ss(u, 2), COL_BLUE);
            } else {
                gfx_fill_round(&u->g, Sx(u, 510), Sy(u, y), Ss(u, 900), Ss(u, 108),
                               Ss(u, 12), 0xFF0A111Du);
            }
            txt(u, 540, y + 38, 25, sel ? COL_TEXT : COL_WHITE_DIM,
                config_warnmode_name_zh(i));
            txt(u, 540, y + 64, 16, COL_DIM, config_warnmode_name_en(i));
            const char *desc = i == WARN_MODE_DISABLED
                ? "完整警示页：标题、设备字段、底部说明、快捷键和系统名称"
                : i == WARN_MODE_COMPLIANCE
                  ? "仅 LOGO、GB 46864-2025 声明和右下角快捷键提示"
                  : "由可视化布局元素组成的自定义页面";
            txt(u, 540, y + 90, 16, COL_MUTED, desc);
            if (i == u->cfg->warning_mode) {
                txt_right(u, 1380, y + 40, 15, COL_GREEN, "● 当前 / Active");
            }
        }
        txt_center(u, 960, 840, 17, COL_DIM,
                   "↑↓ 选择 · Enter 继续 · Esc 取消 / Arrows, Enter, Esc");
        return;
    }

    if (u->modal == MODAL_LABELS) {
        WarnMode *m = current_mode(u);
        gfx_fill_round(&u->g, Sx(u, 440), Sy(u, 160), Ss(u, 1040), Ss(u, 760),
                       Ss(u, 24), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, 440), Sy(u, 160), Ss(u, 1040), Ss(u, 760),
                          Ss(u, 24), Ss(u, 2), COL_BLUE);
        txt(u, 490, 226, 32, COL_TEXT, "字段标签 / Field labels");
        txt(u, 490, 254, 17, COL_MUTED,
            "Enter 编辑中文 · E 编辑英文 · Esc 返回 / Enter ZH, E EN");
        for (int i = 0; i < LABEL_ROWS; i++) {
            int y = 286 + i * 82;
            int sel = (u->label_sel == i);
            gfx_fill_round(&u->g, Sx(u, 490), Sy(u, y), Ss(u, 940), Ss(u, 70),
                           Ss(u, 9), sel ? COL_PANEL2 : 0xFF0A111Du);
            if (sel) {
                gfx_outline_round(&u->g, Sx(u, 490), Sy(u, y), Ss(u, 940), Ss(u, 70),
                                  Ss(u, 9), Ss(u, 2), COL_BLUE);
            }
            char name[128];
            snprintf(name, sizeof(name), "%s / %s", config_field_label_zh(i),
                     config_field_label_en(i));
            txt(u, 514, y + 30, 18, sel ? COL_TEXT : COL_WHITE_DIM, name);
            int active_zh = (u->editing && u->edit_dst == m->label_zh[i]);
            int active_en = (u->editing && u->edit_dst == m->label_en[i]);
            if (active_zh) {
                draw_inline_edit(u, 780, y + 30, 620, 18, u->edit ? u->edit : "");
            } else {
                txt_clip_px(u, Sx(u, 780), Sy(u, y + 30), Ss(u, 18), COL_WHITE_DIM,
                            m->label_zh[i], Sx(u, 780), Sx(u, 1400));
            }
            if (active_en) {
                draw_inline_edit(u, 780, y + 57, 620, 15, u->edit ? u->edit : "");
            } else {
                txt_clip_px(u, Sx(u, 780), Sy(u, y + 57), Ss(u, 15), COL_DIM,
                            m->label_en[i], Sx(u, 780), Sx(u, 1400));
            }
        }
        return;
    }

    if (u->modal == MODAL_TOGGLES) {
        WarnMode *m = current_mode(u);
        gfx_fill_round(&u->g, Sx(u, 540), Sy(u, 210), Ss(u, 840), Ss(u, 630),
                       Ss(u, 24), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, 540), Sy(u, 210), Ss(u, 840), Ss(u, 630),
                          Ss(u, 24), Ss(u, 2), COL_BLUE);
        txt_center(u, 960, 280, 32, COL_TEXT, "元素显示开关 / Element visibility");
        txt_center(u, 960, 310, 17, COL_MUTED,
                   "Space/Enter 切换，立即保存 / Toggle and save immediately");
        static const char *const labels[TOGGLE_ROWS] = {
            "警示标题 / Title", "英文标题 / English subtitle",
            "底部说明 / Footer", "快捷键提示 / Shortcut hint",
            "系统名称 / System name"
        };
        int *flags[TOGGLE_ROWS] = {
            &m->show_title, &m->show_subtitle, &m->show_footer,
            &m->show_hint, &m->show_sysname
        };
        for (int i = 0; i < TOGGLE_ROWS; i++) {
            int y = 360 + i * 80;
            int sel = (u->toggle_sel == i);
            if (sel) {
                gfx_fill_round(&u->g, Sx(u, 580), Sy(u, y), Ss(u, 760), Ss(u, 62),
                               Ss(u, 9), COL_PANEL2);
                gfx_outline_round(&u->g, Sx(u, 580), Sy(u, y), Ss(u, 760), Ss(u, 62),
                                  Ss(u, 9), Ss(u, 2), COL_BLUE);
            }
            txt(u, 610, y + 40, 22, sel ? COL_TEXT : COL_WHITE_DIM, labels[i]);
            txt_right(u, 1300, y + 40, 20, *flags[i] ? COL_GREEN : COL_DIM,
                      *flags[i] ? "● 显示 / On" : "○ 隐藏 / Off");
        }
        txt_center(u, 960, 800, 16, COL_DIM,
                   "本机禁用模式使用这些开关；自定义模式由元素自身控制。");
        return;
    }

    if (u->modal == MODAL_ELEM) {
        WarnMode *m = &u->cfg->mode[WARN_MODE_CUSTOM];
        WarnElem *e = (u->layout_sel >= 0 && u->layout_sel < m->elem_count)
                      ? &m->elems[u->layout_sel] : NULL;
        gfx_fill_round(&u->g, Sx(u, 470), Sy(u, 120), Ss(u, 980), Ss(u, 840),
                       Ss(u, 24), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, 470), Sy(u, 120), Ss(u, 980), Ss(u, 840),
                          Ss(u, 24), Ss(u, 2), COL_BLUE);
        txt(u, 510, 178, 30, COL_TEXT, "布局元素属性 / Layout element");
        txt(u, 510, 204, 16, COL_MUTED,
            "↑↓ 行 · ←→ 调整 · Enter 编辑文本 · Esc 关闭");
        static const char *const labels[ELEM_ROWS] = {
            "类型 / Type", "字段 / Field", "显示 / Visible",
            "X 位置 / X", "Y 位置 / Y", "宽度 / Width", "高度 / Height",
            "字号 / Font size", "对齐 / Align", "颜色 / Color",
            "行距 / Line spacing", "换行 / Wrap",
            "中文文本 / Text ZH", "英文文本 / Text EN"
        };
        for (int i = 0; i < ELEM_ROWS; i++) {
            int y = 226 + i * 50;
            int sel = (u->elem_row == i);
            if (sel) {
                gfx_fill_round(&u->g, Sx(u, 500), Sy(u, y), Ss(u, 920), Ss(u, 42),
                               Ss(u, 7), COL_PANEL2);
                gfx_outline_round(&u->g, Sx(u, 500), Sy(u, y), Ss(u, 920), Ss(u, 42),
                                  Ss(u, 7), Ss(u, 2), COL_BLUE);
            }
            txt(u, 520, y + 28, 16, sel ? COL_TEXT : COL_WHITE_DIM, labels[i]);
            if (!e) {
                continue;
            }
            char val[512];
            char color[16];
            switch (i) {
            case 0: snprintf(val, sizeof(val), "%s", config_elem_type_name(e->type)); break;
            case 1: snprintf(val, sizeof(val), "%s", config_field_key(e->fld)); break;
            case 2: snprintf(val, sizeof(val), "%s", e->show ? "开 / On" : "关 / Off"); break;
            case 3: snprintf(val, sizeof(val), "%d", e->x); break;
            case 4: snprintf(val, sizeof(val), "%d", e->y); break;
            case 5: snprintf(val, sizeof(val), "%d", e->w); break;
            case 6: snprintf(val, sizeof(val), "%d", e->h); break;
            case 7: snprintf(val, sizeof(val), "%d px", e->px); break;
            case 8:
                snprintf(val, sizeof(val), "%s",
                         e->align == WARN_ALIGN_CENTER ? "居中 / Center" :
                         (e->align == WARN_ALIGN_RIGHT ? "右 / Right" : "左 / Left"));
                break;
            case 9:
                config_color_to_hex(e->color, color, sizeof(color));
                snprintf(val, sizeof(val), "#%s", color);
                break;
            case 10: snprintf(val, sizeof(val), "%d%%", e->gap); break;
            case 11: snprintf(val, sizeof(val), "%s", e->wrap ? "开 / On" : "关 / Off"); break;
            case 12:
                if (u->editing && u->edit_dst == e->zh) {
                    draw_inline_edit(u, 780, y + 28, 600, 16, u->edit ? u->edit : "");
                    continue;
                }
                snprintf(val, sizeof(val), "%s", e->zh);
                break;
            default:
                if (u->editing && u->edit_dst == e->en) {
                    draw_inline_edit(u, 780, y + 28, 600, 16, u->edit ? u->edit : "");
                    continue;
                }
                snprintf(val, sizeof(val), "%s", e->en);
                break;
            }
            if (i == 9) {
                unsigned c = e->color;
                gfx_fill_round(&u->g, Sx(u, 780), Sy(u, y + 8), Ss(u, 24), Ss(u, 24),
                               Ss(u, 4), c);
                txt(u, 816, y + 28, 16, COL_WHITE_DIM, val);
            } else {
                txt_clip_px(u, Sx(u, 780), Sy(u, y + 28), Ss(u, 16),
                            COL_WHITE_DIM, val, Sx(u, 780), Sx(u, 1400));
            }
        }
        txt_center(u, 960, 934, 15, COL_DIM,
                   "位置和尺寸为 1920×1080 设计坐标 / Design coordinates");
        return;
    }

    /* Generic message / confirmation card */
    int w = 1000, h = 520;
    int x = 460, y = 280;
    gfx_fill_round(&u->g, Sx(u, x), Sy(u, y), Ss(u, w), Ss(u, h), Ss(u, 24), COL_PANEL);
    gfx_outline_round(&u->g, Sx(u, x), Sy(u, y), Ss(u, w), Ss(u, h), Ss(u, 24),
                      Ss(u, 2), u->modal == MODAL_MESSAGE ? COL_BLUE : COL_AMBER);
    txt_center(u, 960, y + 92, 36, COL_TEXT, u->modal_title);
    char **lines = NULL;
    int nl = font_wrap(u->font, u->modal_text, Ss(u, 21), Ss(u, w - 120), &lines, 6, "…");
    for (int i = 0; i < nl; i++) {
        txt_center(u, 960, y + 158 + i * 34, 21, COL_WHITE_DIM, lines[i]);
        free(lines[i]);
    }
    free(lines);
    if (u->modal == MODAL_CONFIRM_POWEROFF) {
        uint64_t left = u->warn_deadline > u->now_ms
                        ? (u->warn_deadline - u->now_ms + 999) / 1000 : 0;
        char b[64];
        snprintf(b, sizeof(b), "剩余 %llu 秒 / %llu seconds",
                 (unsigned long long)left, (unsigned long long)left);
        txt_center(u, 960, y + 330, 24, COL_AMBER, b);
    }
    if (u->modal == MODAL_MESSAGE) {
        txt_center(u, 960, y + h - 54, 20, COL_DIM, "按 Enter 继续 / Press Enter");
    } else if (u->modal == MODAL_EXIT_DIRTY) {
        txt_center(u, 960, y + h - 86, 21, COL_AMBER,
                   "Enter 保存并返回 · D 放弃修改并返回 · Esc 取消");
        txt_center(u, 960, y + h - 54, 17, COL_DIM,
                   "Enter save & exit · D discard & exit · Esc cancel");
    } else {
        txt_center(u, 960, y + h - 86, 21, COL_TEXT, "[Y] 确认 / Confirm");
        txt_center(u, 960, y + h - 54, 19, COL_DIM, "[N] 取消 / Cancel");
    }
}

/* ------------------------------------------------------------------ */
/* Render dispatch                                                    */
/* ------------------------------------------------------------------ */

static void render(Ui *u)
{
    if (u->screen == SCR_WARNING) {
        render_warning(u);
    } else if (u->screen == SCR_LOGIN) {
        render_login(u);
    } else {
        gfx_gradient(&u->g, 0, 0, u->g.w, u->g.h, COL_BG_TOP, COL_BG_BOTTOM);
        draw_admin_header(u);
        draw_sidebar(u);
        if (u->tab == TAB_INFO) {
            render_info_tab(u);
        } else if (u->tab == TAB_SECURITY) {
            render_security_tab(u);
        } else if (u->tab == TAB_MODES) {
            render_modes_tab(u);
        } else if (u->tab == TAB_DISPLAY) {
            render_display_tab(u);
        } else if (u->tab == TAB_LOGS) {
            render_logs_tab(u);
        } else {
            render_about_tab(u);
        }
    }
    if (u->modal != MODAL_NONE) {
        render_modal(u);
    }
    draw_toast(u);
    gfx_present(&u->g);
    u->needs_render = 0;
    u->now_ms = mono_ms();
}

/* ------------------------------------------------------------------ */
/* Key handling                                                       */
/* ------------------------------------------------------------------ */

static int named_shortcut_event(const char *name, int fallback)
{
    int n = config_shortcut_from_name(name);
    if (n < 1) {
        n = fallback;
    }
    return KE_F1 + (n - 1);
}

static int shortcut_event(Ui *u)
{
    return named_shortcut_event(u->cfg->shortcut, 2);
}

static int poweroff_event(Ui *u)
{
    return named_shortcut_event(u->cfg->poweroff_shortcut, 8);
}

static int reboot_event(Ui *u)
{
    return named_shortcut_event(u->cfg->reboot_shortcut, 6);
}

static void start_login(Ui *u)
{
    u->screen = SCR_LOGIN;
    u->login_len = 0;
    u->login_pw[0] = '\0';
    u->login_err[0] = '\0';
    u->fails = 0;
    u->login_deadline = u->now_ms + 60000;
    ime_reset_composition(&u->ime);
    u->needs_render = 1;
}

static void login_submit(Ui *u)
{
    if (u->now_ms < u->lockout_until) {
        return;
    }
    u->login_pw[u->login_len] = '\0';
    if (config_password_verify(u->cfg, u->login_pw)) {
        u->screen = SCR_ADMIN;
        u->tab = TAB_INFO;
        u->sel = 0;
        u->editing = 0;
        u->dirty = 0;
        u->needs_render = 1;
        reset_lock_timer(u);
        storage_log(u->cfg, "管理员登录成功");
        if (config_is_default_password(u->cfg)) {
            toast(u, COL_AMBER, "当前使用默认密码，请在安全设置中修改 / Default password in use");
        } else {
            toast(u, COL_GREEN, "登录成功 / Signed in");
        }
    } else {
        u->fails++;
        storage_log(u->cfg, "管理员登录失败（第 %d 次）", u->fails);
        u->login_len = 0;
        u->login_pw[0] = '\0';
        if (u->fails >= u->cfg->max_fails) {
            u->lockout_until = u->now_ms + (uint64_t)u->cfg->lock_sec * 1000u;
            snprintf(u->login_err, sizeof(u->login_err),
                     "失败次数过多，已锁定 %d 秒 / Locked for %d seconds",
                     u->cfg->lock_sec, u->cfg->lock_sec);
            storage_log(u->cfg, "登录失败次数超限，锁定 %d 秒", u->cfg->lock_sec);
        } else {
            snprintf(u->login_err, sizeof(u->login_err),
                     "密码错误 / Incorrect password");
        }
        u->needs_render = 1;
    }
}

static void handle_login_key(Ui *u, KeyEvent *ev)
{
    u->login_deadline = u->now_ms + 60000;
    if (ev->type == KE_ESC) {
        back_to_warning(u, NULL);
        return;
    }
    if (u->now_ms < u->lockout_until) {
        return;
    }
    if (ev->type == KE_CHAR && is_ascii_printable(ev->ch) && u->login_len < 80) {
        u->login_pw[u->login_len++] = (char)ev->ch;
        u->login_err[0] = '\0';
        u->needs_render = 1;
    } else if (ev->type == KE_BACKSPACE) {
        if (u->login_len > 0) {
            u->login_pw[--u->login_len] = '\0';
        }
        u->login_err[0] = '\0';
        u->needs_render = 1;
    } else if (ev->type == KE_ENTER) {
        login_submit(u);
    }
}

static void switch_tab(Ui *u, int dir)
{
    int t = (int)u->tab + dir;
    if (t < 0) t = TAB_COUNT - 1;
    if (t >= TAB_COUNT) t = 0;
    u->tab = (Tab)t;
    u->sel = 0;
    u->sec_sel = 0;
    u->disp_sel = 0;
    u->about_sel = 0;
    u->mode_sel = 0;
    u->layout_edit = 0;
    u->layout_sel = 0;
    if (u->tab == TAB_LOGS) {
        load_logs(u);
    }
    u->needs_render = 1;
}

static int info_row_count(void)
{
    return FLD_COUNT;
}

static int is_letter(uint32_t ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

static void commit_raw_ime(Ui *u)
{
    char raw[24];
    snprintf(raw, sizeof(raw), "%s", ime_composition(&u->ime));
    ime_reset_composition(&u->ime);
    if (raw[0]) {
        edit_insert_raw(u, raw, (int)strlen(raw));
    }
}

static void handle_edit_key(Ui *u, KeyEvent *ev)
{
    if (ev->type == KE_IME_TOGGLE) {
        ime_toggle(&u->ime);
        u->needs_render = 1;
        return;
    }
    if (ime_visible(&u->ime)) {
        if (ev->type == KE_CHAR && is_letter(ev->ch)) {
            /* Caps Lock / Shift produce uppercase ASCII; bypass pinyin so
               mixed-case text can be typed without leaving Chinese mode. */
            if (ev->ch >= 'A' && ev->ch <= 'Z') {
                commit_raw_ime(u);
                char b[2] = {(char)ev->ch, 0};
                edit_insert_raw(u, b, 1);
            } else {
                ime_input_letter(&u->ime, (char)ev->ch);
            }
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_CHAR && ev->ch >= '1' && ev->ch <= '9') {
            if (u->ime.ncand > 0) {
                uint32_t cp = ime_pick(&u->ime, (int)(ev->ch - '1'));
                if (cp) {
                    edit_insert_cp(u, cp);
                }
            } else {
                commit_raw_ime(u);
                char b[2] = {(char)ev->ch, 0};
                edit_insert_raw(u, b, 1);
            }
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_CHAR && ev->ch == ' ') {
            if (u->ime.ncand > 0) {
                uint32_t cp = ime_pick(&u->ime, 0);
                if (cp) {
                    edit_insert_cp(u, cp);
                }
            } else {
                commit_raw_ime(u);
                edit_insert_raw(u, " ", 1);
            }
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_CHAR && (ev->ch == '-' || ev->ch == '=')) {
            if (u->ime.ncand > 0) {
                ime_page(&u->ime, ev->ch == '=' ? 1 : -1);
            } else {
                commit_raw_ime(u);
                char b[2] = {(char)ev->ch, 0};
                edit_insert_raw(u, b, 1);
            }
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_BACKSPACE) {
            ime_backspace(&u->ime);
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ESC) {
            ime_reset_composition(&u->ime);
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ENTER) {
            if (u->ime.ncand > 0) {
                uint32_t cp = ime_pick(&u->ime, 0);
                if (cp) {
                    edit_insert_cp(u, cp);
                }
            } else {
                commit_raw_ime(u);
            }
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_UP || ev->type == KE_DOWN) {
            if (u->ime.ncand > 0) {
                ime_page(&u->ime, ev->type == KE_DOWN ? 1 : -1);
            }
            u->needs_render = 1;
            return;
        }
        return;
    }

    switch (ev->type) {
    case KE_CHAR:
        if (u->ime.enabled && is_letter(ev->ch)) {
            if (ev->ch >= 'A' && ev->ch <= 'Z') {
                char b[2] = {(char)ev->ch, 0};
                edit_insert_raw(u, b, 1);
            } else {
                ime_input_letter(&u->ime, (char)ev->ch);
            }
        } else if (is_ascii_printable(ev->ch)) {
            char b[2] = {(char)ev->ch, 0};
            edit_insert_raw(u, b, 1);
        }
        break;
    case KE_BACKSPACE:
        if (u->edit_cursor > 0) {
            int prev = prev_cp_start(u->edit, u->edit_cursor);
            memmove(u->edit + prev, u->edit + u->edit_cursor,
                    (size_t)(u->edit_len - u->edit_cursor + 1));
            u->edit_len -= u->edit_cursor - prev;
            u->edit_cursor = prev;
        }
        break;
    case KE_DELETE:
        if (u->edit_cursor < u->edit_len) {
            int next = next_cp_end(u->edit, u->edit_len, u->edit_cursor);
            memmove(u->edit + u->edit_cursor, u->edit + next,
                    (size_t)(u->edit_len - next + 1));
            u->edit_len -= next - u->edit_cursor;
        }
        break;
    case KE_LEFT:
        u->edit_cursor = prev_cp_start(u->edit, u->edit_cursor);
        break;
    case KE_RIGHT:
        u->edit_cursor = next_cp_end(u->edit, u->edit_len, u->edit_cursor);
        break;
    case KE_HOME:
        u->edit_cursor = 0;
        break;
    case KE_END:
        u->edit_cursor = u->edit_len;
        break;
    case KE_ENTER: {
        int generic = u->edit_dst != NULL;
        commit_edit(u);
        if (!generic && u->sel + 1 < info_row_count()) {
            u->sel++;
            start_edit(u);
        }
        break;
    }
    case KE_TAB: {
        int generic = u->edit_dst != NULL;
        commit_edit(u);
        if (!generic) {
            if (u->sel + 1 < info_row_count()) {
                u->sel++;
            } else {
                u->sel = 0;
            }
        }
        u->needs_render = 1;
        break;
    }
    case KE_ESC:
        cancel_edit(u);
        break;
    case KE_CTRL_S: {
        if (ime_visible(&u->ime)) {
            toast(u, COL_AMBER, "请先完成拼音输入 / Finish IME composition first");
            break;
        }
        int generic = u->edit_dst != NULL;
        commit_edit(u);
        if (!generic) {
            request_save(u);
        }
        break;
    }
    default:
        break;
    }
    u->needs_render = 1;
}

static void usb_back_to_browse(Ui *u)
{
    usb_reset_file(u);
    if (u->has_preview) {
        image_free(&u->logo_preview);
        u->has_preview = 0;
    }
    u->usb_stage = USB_STAGE_BROWSE;
    u->modal_err[0] = '\0';
    u->needs_render = 1;
}

static void handle_usb_key(Ui *u, KeyEvent *ev)
{
    if (u->usb_stage == USB_STAGE_PARTITION) {
        if (ev->type == KE_ESC) {
            close_modal(u);
            toast(u, COL_GREEN, "已取消 USB 导入 / USB import cancelled");
            return;
        }
        if (ev->type == KE_CHAR && (ev->ch == 'r' || ev->ch == 'R')) {
            usb_rescan(u);
            return;
        }
        if (ev->type == KE_UP && u->usb_vol_count > 0) {
            u->usb_vol_sel = (u->usb_vol_sel + u->usb_vol_count - 1) %
                             u->usb_vol_count;
            list_scroll_fix(u->usb_vol_sel, u->usb_vol_count, USB_PART_ROWS,
                            &u->usb_vol_scroll);
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_DOWN && u->usb_vol_count > 0) {
            u->usb_vol_sel = (u->usb_vol_sel + 1) % u->usb_vol_count;
            list_scroll_fix(u->usb_vol_sel, u->usb_vol_count, USB_PART_ROWS,
                            &u->usb_vol_scroll);
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ENTER && u->usb_vol_count > 0) {
            usb_mount_selected(u);
        }
        return;
    }
    if (u->usb_stage == USB_STAGE_BROWSE) {
        if (ev->type == KE_ESC) {
            if (u->usb_cwd[0]) {
                usb_go_parent(u);
            } else {
                usb_release(u);
                u->usb_stage = USB_STAGE_PARTITION;
                usb_rescan(u);
                toast(u, COL_GREEN,
                      "USB 已只读卸载，可以安全拔出 / USB safely unmounted");
            }
            return;
        }
        if (ev->type == KE_CHAR && (ev->ch == 'u' || ev->ch == 'U')) {
            usb_release(u);
            u->usb_stage = USB_STAGE_PARTITION;
            usb_rescan(u);
            toast(u, COL_GREEN,
                  "USB 已只读卸载，可以安全拔出 / USB safely unmounted");
            return;
        }
        if (ev->type == KE_BACKSPACE) {
            usb_go_parent(u);
            return;
        }
        if (ev->type == KE_CHAR && (ev->ch == 'r' || ev->ch == 'R')) {
            usb_load_dir(u);
            return;
        }
        if (ev->type == KE_UP && u->usb_entry_count > 0) {
            u->usb_entry_sel = (u->usb_entry_sel + u->usb_entry_count - 1) %
                               u->usb_entry_count;
            list_scroll_fix(u->usb_entry_sel, u->usb_entry_count, USB_LIST_ROWS,
                            &u->usb_entry_scroll);
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_DOWN && u->usb_entry_count > 0) {
            u->usb_entry_sel = (u->usb_entry_sel + 1) % u->usb_entry_count;
            list_scroll_fix(u->usb_entry_sel, u->usb_entry_count, USB_LIST_ROWS,
                            &u->usb_entry_scroll);
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ENTER) {
            usb_enter_entry(u);
        }
        return;
    }
    if (u->usb_stage == USB_STAGE_CONFIRM) {
        if (ev->type == KE_ENTER ||
            (ev->type == KE_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) {
            usb_import_confirm(u);
            return;
        }
        if (ev->type == KE_ESC ||
            (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) {
            usb_back_to_browse(u);
            return;
        }
        if (ev->type == KE_CHAR && (ev->ch == 'u' || ev->ch == 'U')) {
            usb_release(u);
            u->usb_stage = USB_STAGE_PARTITION;
            usb_rescan(u);
            toast(u, COL_GREEN,
                  "USB 已只读卸载，可以安全拔出 / USB safely unmounted");
        }
        return;
    }
}

static void handle_modal_key(Ui *u, KeyEvent *ev)
{
    if (u->editing) {
        handle_edit_key(u, ev);
        return;
    }
    if (u->modal == MODAL_USB) {
        handle_usb_key(u, ev);
        return;
    }
    if (u->modal == MODAL_MESSAGE) {
        if (ev->type == KE_ENTER || ev->type == KE_ESC) {
            close_modal(u);
        }
        return;
    }
    if (u->modal == MODAL_CONFIRM_SAVE) {
        if (ev->type == KE_ENTER || (ev->type == KE_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) {
            close_modal(u);
            perform_save(u, 1);
        } else if (ev->type == KE_ESC || (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) {
            close_modal(u);
        }
        return;
    }
    if (u->modal == MODAL_CONFIRM_REBOOT) {
        if (ev->type == KE_ENTER || (ev->type == KE_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) {
            close_modal(u);
            do_reboot(u);
        } else if (ev->type == KE_ESC || (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) {
            close_modal(u);
        }
        return;
    }
    if (u->modal == MODAL_CONFIRM_POWEROFF) {
        if (ev->type == KE_ENTER || (ev->type == KE_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) {
            close_modal(u);
            /* Powering off must not lose unsaved administration changes. */
            if (perform_save(u, 1) == 0) {
                do_poweroff(u);
            } else {
                set_modal(u, MODAL_MESSAGE, "关机已取消 / Power-off cancelled",
                          "配置保存失败，未执行关机。请检查持久化存储后重试。\n"
                          "Configuration could not be saved; the device was not powered off.");
                storage_log(u->cfg, "关机已取消：配置保存失败");
            }
        } else if (ev->type == KE_ESC || (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) {
            close_modal(u);
            storage_log(u->cfg, "管理员取消关机");
        }
        return;
    }
    if (u->modal == MODAL_EXIT_DIRTY) {
        if (ev->type == KE_ENTER) {
            close_modal(u);
            if (perform_save(u, 1) == 0) {
                back_to_warning(u, NULL);
            }
        } else if (ev->type == KE_CHAR && (ev->ch == 'd' || ev->ch == 'D')) {
            close_modal(u);
            reload_config(u);
            back_to_warning(u, "已放弃未保存的修改 / Unsaved changes discarded");
        } else if (ev->type == KE_ESC) {
            close_modal(u);
        }
        return;
    }
    if (u->modal == MODAL_PASSWORD) {
        if (ev->type == KE_ESC) {
            close_modal(u);
            u->pw_current[0] = u->pw_new[0] = u->pw_confirm[0] = '\0';
            u->pw_len[0] = u->pw_len[1] = u->pw_len[2] = 0;
            return;
        }
        if (ev->type == KE_TAB || ev->type == KE_DOWN) {
            u->pw_focus = (u->pw_focus + 1) % 3;
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_UP) {
            u->pw_focus = (u->pw_focus + 2) % 3;
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_CHAR && is_ascii_printable(ev->ch)) {
            char *bufs[3] = {u->pw_current, u->pw_new, u->pw_confirm};
            int *len = &u->pw_len[u->pw_focus];
            if (*len < 64) {
                bufs[u->pw_focus][(*len)++] = (char)ev->ch;
                bufs[u->pw_focus][*len] = '\0';
            }
            u->modal_err[0] = '\0';
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_BACKSPACE) {
            char *bufs[3] = {u->pw_current, u->pw_new, u->pw_confirm};
            int *len = &u->pw_len[u->pw_focus];
            if (*len > 0) {
                bufs[u->pw_focus][--(*len)] = '\0';
            }
            u->modal_err[0] = '\0';
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ENTER) {
            submit_password_change(u);
        }
        return;
    }
    if (u->modal == MODAL_LOGO) {
        if (ev->type == KE_ESC) {
            close_modal(u);
            return;
        }
        if (ev->type == KE_CHAR && (ev->ch == 'u' || ev->ch == 'U')) {
            usb_begin_import(u);
            return;
        }
        if (ev->type == KE_CHAR && (ev->ch == 'd' || ev->ch == 'D')) {
            restore_mode_logo_default(u);
            return;
        }
        if (ev->type == KE_UP) {
            if (u->logo_sel > 0) {
                u->logo_sel--;
                load_logo_preview(u, u->logo_sel);
            }
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_DOWN) {
            if (u->logo_sel + 1 < u->logo_count) {
                u->logo_sel++;
                load_logo_preview(u, u->logo_sel);
            }
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ENTER) {
            apply_logo_choice(u);
        }
        return;
    }
    if (u->modal == MODAL_MODE) {
        if (ev->type == KE_ESC) {
            close_modal(u);
            return;
        }
        if (ev->type == KE_UP) {
            u->mode_choice = (u->mode_choice + WARN_MODE_COUNT - 1) % WARN_MODE_COUNT;
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_DOWN) {
            u->mode_choice = (u->mode_choice + 1) % WARN_MODE_COUNT;
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ENTER) {
            if (u->mode_choice == u->cfg->warning_mode) {
                close_modal(u);
                toast(u, COL_AMBER, "已是当前显示模式 / Already active");
                return;
            }
            u->pending_mode = u->mode_choice;
            char text[900];
            snprintf(text, sizeof(text),
                     "将警示页从「%s」切换为「%s」。\n"
                     "切换后警示页立即刷新，三种模式的 LOGO、文字和布局分别保存。\n"
                     "管理快捷键、密码验证、关机/重启二次确认始终保留。\n"
                     "Switch from %s to %s? The warning page refreshes immediately.",
                     config_warnmode_name_zh(u->cfg->warning_mode),
                     config_warnmode_name_zh(u->pending_mode),
                     config_warnmode_name_en(u->cfg->warning_mode),
                     config_warnmode_name_en(u->pending_mode));
            set_modal(u, MODAL_CONFIRM_MODE, "确认切换显示模式 / Confirm mode switch",
                      text);
        }
        return;
    }
    if (u->modal == MODAL_CONFIRM_MODE) {
        if (ev->type == KE_ENTER || (ev->type == KE_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) {
            apply_mode_switch(u);
        } else if (ev->type == KE_ESC || (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) {
            close_modal(u);
        }
        return;
    }
    if (u->modal == MODAL_CONFIRM_RESET_MODE) {
        if (ev->type == KE_ENTER || (ev->type == KE_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) {
            close_modal(u);
            reset_current_mode(u);
        } else if (ev->type == KE_ESC || (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) {
            close_modal(u);
        }
        return;
    }
    if (u->modal == MODAL_COMPLIANCE_RISK) {
        if (ev->type == KE_ENTER || (ev->type == KE_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) {
            close_modal(u);
            begin_mode_row_edit(u, u->pending_row);
        } else if (ev->type == KE_ESC || (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) {
            close_modal(u);
            toast(u, COL_AMBER, "已取消修改合规声明 / Declaration unchanged");
        }
        return;
    }
    if (u->modal == MODAL_LABELS) {
        if (ev->type == KE_ESC) {
            close_modal(u);
            return;
        }
        if (ev->type == KE_UP) {
            u->label_sel = (u->label_sel + LABEL_ROWS - 1) % LABEL_ROWS;
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_DOWN) {
            u->label_sel = (u->label_sel + 1) % LABEL_ROWS;
            u->needs_render = 1;
            return;
        }
        WarnMode *m = current_mode(u);
        if (ev->type == KE_ENTER) {
            start_text_edit(u, m->label_zh[u->label_sel],
                            sizeof(m->label_zh[u->label_sel]), 20, "字段标签中文");
            return;
        }
        if (ev->type == KE_CHAR && (ev->ch == 'e' || ev->ch == 'E')) {
            start_text_edit(u, m->label_en[u->label_sel],
                            sizeof(m->label_en[u->label_sel]), 20, "字段标签英文");
            return;
        }
        return;
    }
    if (u->modal == MODAL_TOGGLES) {
        if (ev->type == KE_ESC) {
            close_modal(u);
            return;
        }
        if (ev->type == KE_UP) {
            u->toggle_sel = (u->toggle_sel + TOGGLE_ROWS - 1) % TOGGLE_ROWS;
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_DOWN) {
            u->toggle_sel = (u->toggle_sel + 1) % TOGGLE_ROWS;
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ENTER ||
            (ev->type == KE_CHAR && ev->ch == ' ')) {
            WarnMode *m = current_mode(u);
            int *flags[TOGGLE_ROWS] = {
                &m->show_title, &m->show_subtitle, &m->show_footer,
                &m->show_hint, &m->show_sysname
            };
            *flags[u->toggle_sel] = !*flags[u->toggle_sel];
            char what[200];
            snprintf(what, sizeof(what), "显示模式元素开关 %d = %d",
                     u->toggle_sel, *flags[u->toggle_sel] ? 1 : 0);
            save_mode_change(u, what);
            u->needs_render = 1;
            return;
        }
        return;
    }
    if (u->modal == MODAL_ELEM) {
        WarnMode *m = &u->cfg->mode[WARN_MODE_CUSTOM];
        WarnElem *e = (u->layout_sel >= 0 && u->layout_sel < m->elem_count)
                      ? &m->elems[u->layout_sel] : NULL;
        if (ev->type == KE_ESC) {
            close_modal(u);
            return;
        }
        if (ev->type == KE_UP) {
            u->elem_row = (u->elem_row + ELEM_ROWS - 1) % ELEM_ROWS;
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_DOWN) {
            u->elem_row = (u->elem_row + 1) % ELEM_ROWS;
            u->needs_render = 1;
            return;
        }
        if (!e) {
            return;
        }
        int dir = ev->type == KE_RIGHT ? 1 : (ev->type == KE_LEFT ? -1 : 0);
        if (ev->type == KE_ENTER && u->elem_row == 12) {
            start_text_edit(u, e->zh, sizeof(e->zh), 160, "自定义布局中文");
            return;
        }
        if (ev->type == KE_ENTER && u->elem_row == 13) {
            start_text_edit(u, e->en, sizeof(e->en), 160, "自定义布局英文");
            return;
        }
        if (ev->type == KE_ENTER && u->elem_row == 2) {
            e->show = !e->show;
            save_mode_change(u, "自定义布局元素显示切换");
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_ENTER && u->elem_row == 11) {
            e->wrap = !e->wrap;
            save_mode_change(u, "自定义布局元素换行切换");
            u->needs_render = 1;
            return;
        }
        if (ev->type == KE_CHAR && ev->ch == ' ') {
            if (u->elem_row == 2) {
                e->show = !e->show;
            } else if (u->elem_row == 11) {
                e->wrap = !e->wrap;
            } else {
                return;
            }
            save_mode_change(u, "自定义布局元素开关切换");
            u->needs_render = 1;
            return;
        }
        if (dir == 0 && ev->type != KE_ENTER) {
            return;
        }
        int changed = 1;
        switch (u->elem_row) {
        case 0:
            e->type = (e->type + dir + WARN_ELEM_TYPE_COUNT) % WARN_ELEM_TYPE_COUNT;
            break;
        case 1:
            e->fld = (e->fld + dir + FLD_COUNT) % FLD_COUNT;
            break;
        case 2:
            e->show = !e->show;
            break;
        case 3:
            e->x += dir * 10;
            break;
        case 4:
            e->y += dir * 10;
            break;
        case 5:
            e->w += dir * 20;
            break;
        case 6:
            e->h += dir * 20;
            break;
        case 7:
            e->px += dir * 2;
            break;
        case 8:
            e->align = (e->align + dir + 3) % 3;
            break;
        case 9: {
            int ci = -1;
            for (int c = 0; c < ELEM_COLOR_COUNT; c++) {
                if (ELEM_COLORS[c] == e->color) {
                    ci = c;
                    break;
                }
            }
            ci = ci < 0 ? 0 : (ci + dir + ELEM_COLOR_COUNT) % ELEM_COLOR_COUNT;
            e->color = ELEM_COLORS[ci];
            break;
        }
        case 10:
            e->gap += dir * 10;
            break;
        case 11:
            e->wrap = !e->wrap;
            break;
        default:
            changed = 0;
            break;
        }
        if (changed) {
            if (e->x < 0) e->x = 0;
            if (e->x > 1870) e->x = 1870;
            if (e->y < 0) e->y = 0;
            if (e->y > 1050) e->y = 1050;
            if (e->w < 50) e->w = 50;
            if (e->w > 1920 - e->x) e->w = 1920 - e->x;
            if (e->h < 30) e->h = 30;
            if (e->h > 1080 - e->y) e->h = 1080 - e->y;
            if (e->px < 8) e->px = 8;
            if (e->px > 160) e->px = 160;
            if (e->gap < 80) e->gap = 80;
            if (e->gap > 250) e->gap = 250;
            save_mode_change(u, "自定义布局元素属性已调整");
        }
        u->needs_render = 1;
        return;
    }
}

static void handle_admin_key(Ui *u, KeyEvent *ev)
{
    reset_lock_timer(u);
    if (u->modal != MODAL_NONE) {
        handle_modal_key(u, ev);
        u->needs_render = 1;
        return;
    }

    if (u->editing) {
        handle_edit_key(u, ev);
        return;
    }

    if (ev->type == KE_ESC && u->layout_edit) {
        u->layout_edit = 0;
        u->needs_render = 1;
        return;
    }
    if (ev->type == KE_ESC) {
        if (u->dirty) {
            set_modal(u, MODAL_EXIT_DIRTY, "有未保存的修改 / Unsaved changes",
                      "当前有未保存的修改。保存后返回警示页，或放弃修改。\n"
                      "You have unsaved changes. Save before returning, or discard them.");
        } else {
            back_to_warning(u, NULL);
        }
        return;
    }
    if (ev->type == KE_TAB) {
        switch_tab(u, 1);
        return;
    }
    if (ev->type == KE_IME_TOGGLE) {
        ime_toggle(&u->ime);
        u->needs_render = 1;
        return;
    }
    if (ev->type == KE_CTRL_S) {
        if (u->tab == TAB_INFO) {
            request_save(u);
        } else if (u->tab == TAB_DISPLAY || u->tab == TAB_MODES) {
            if (config_validate(u->cfg, NULL, NULL, 0) == 0) {
                if (config_save(u->cfg) == 0) {
                    u->dirty = 0;
                    toast(u, COL_GREEN, "已保存 / Saved");
                    storage_log(u->cfg, "显示设置已保存");
                } else {
                    toast(u, COL_ACCENT, "保存失败 / Save failed");
                }
            }
        }
        return;
    }

    if (u->tab == TAB_INFO) {
        if (ev->type == KE_UP) {
            u->sel = (u->sel + info_row_count() - 1) % info_row_count();
            u->needs_render = 1;
        } else if (ev->type == KE_DOWN) {
            u->sel = (u->sel + 1) % info_row_count();
            u->needs_render = 1;
        } else if (ev->type == KE_ENTER) {
            start_edit(u);
        }
        return;
    }

    if (u->tab == TAB_SECURITY) {
        if (ev->type == KE_UP) {
            u->sec_sel = (u->sec_sel + SEC_ROWS - 1) % SEC_ROWS;
            u->needs_render = 1;
        } else if (ev->type == KE_DOWN) {
            u->sec_sel = (u->sec_sel + 1) % SEC_ROWS;
            u->needs_render = 1;
        } else if (ev->type == KE_CHAR && (ev->ch == 'r' || ev->ch == 'R')) {
            reset_shortcuts(u);
            u->needs_render = 1;
        } else if (ev->type == KE_LEFT) {
            sec_adjust(u, -1);
            u->needs_render = 1;
        } else if (ev->type == KE_RIGHT) {
            sec_adjust(u, +1);
            u->needs_render = 1;
        } else if (ev->type == KE_ENTER && u->sec_sel == 0) {
            u->pw_focus = 0;
            u->pw_current[0] = u->pw_new[0] = u->pw_confirm[0] = '\0';
            u->pw_len[0] = u->pw_len[1] = u->pw_len[2] = 0;
            set_modal(u, MODAL_PASSWORD, "修改管理密码 / Change password", NULL);
        }
        return;
    }

    if (u->tab == TAB_MODES) {
        if (u->layout_edit) {
            WarnMode *m = &u->cfg->mode[WARN_MODE_CUSTOM];
            if (ev->type == KE_UP) {
                if (m->elem_count > 0) {
                    u->layout_sel = (u->layout_sel + m->elem_count - 1) % m->elem_count;
                }
                u->needs_render = 1;
            } else if (ev->type == KE_DOWN) {
                if (m->elem_count > 0) {
                    u->layout_sel = (u->layout_sel + 1) % m->elem_count;
                }
                u->needs_render = 1;
            } else if (ev->type == KE_ENTER) {
                if (m->elem_count > 0) {
                    u->elem_row = 0;
                    set_modal(u, MODAL_ELEM, "布局元素属性 / Layout element",
                              "调整位置、尺寸、字号、颜色和文本。");
                }
            } else if (ev->type == KE_CHAR &&
                       (ev->ch == ' ' ) && m->elem_count > 0) {
                WarnElem *e = &m->elems[u->layout_sel];
                e->show = !e->show;
                char what[160];
                snprintf(what, sizeof(what), "自定义布局元素 %d 显示=%d",
                         u->layout_sel + 1, e->show ? 1 : 0);
                save_mode_change(u, what);
                u->needs_render = 1;
            } else if (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N')) {
                layout_add_element(u);
                u->needs_render = 1;
            } else if (ev->type == KE_CHAR && (ev->ch == 'x' || ev->ch == 'X')) {
                layout_delete_element(u);
                u->needs_render = 1;
            } else if (ev->type == KE_CHAR && (ev->ch == 'r' || ev->ch == 'R')) {
                set_modal(u, MODAL_CONFIRM_RESET_MODE,
                          "恢复自定义布局默认 / Restore custom layout",
                          "将删除当前全部自定义元素并恢复内置示例布局。\n"
                          "This removes the current elements and restores the built-in layout.");
            } else if (ev->type == KE_CHAR && (ev->ch == 'e' || ev->ch == 'E')) {
                mode_export_custom(u);
            } else if (ev->type == KE_CHAR && (ev->ch == 'i' || ev->ch == 'I')) {
                mode_import_custom(u);
            }
            return;
        }
        if (ev->type == KE_UP) {
            u->mode_sel = (u->mode_sel + MODE_ROWS - 1) % MODE_ROWS;
            u->needs_render = 1;
        } else if (ev->type == KE_DOWN) {
            u->mode_sel = (u->mode_sel + 1) % MODE_ROWS;
            u->needs_render = 1;
        } else if (ev->type == KE_CHAR && (ev->ch == 'r' || ev->ch == 'R')) {
            if (u->cfg->warning_mode == WARN_MODE_COMPLIANCE &&
                (u->mode_sel == 4 || u->mode_sel == 5)) {
                WarnMode def;
                config_warnmode_defaults(&def, WARN_MODE_COMPLIANCE);
                WarnMode *m = &u->cfg->mode[WARN_MODE_COMPLIANCE];
                snprintf(m->decl_zh, sizeof(m->decl_zh), "%s", def.decl_zh);
                snprintf(m->decl_en, sizeof(m->decl_en), "%s", def.decl_en);
                save_mode_change(u, "合规声明文案已恢复默认值");
                toast(u, COL_GREEN, "声明文案已恢复默认 / Declaration reset");
            } else {
                toast(u, COL_AMBER, "将光标置于合规声明行后按 R 恢复默认 / Select a declaration row");
            }
            u->needs_render = 1;
        } else if (ev->type == KE_CHAR && (ev->ch == 'e' || ev->ch == 'E')) {
            mode_export_custom(u);
            u->needs_render = 1;
        } else if (ev->type == KE_CHAR && (ev->ch == 'i' || ev->ch == 'I')) {
            mode_import_custom(u);
            u->needs_render = 1;
        } else if (ev->type == KE_ENTER) {
            if (u->mode_sel == 0) {
                u->mode_choice = u->cfg->warning_mode;
                set_modal(u, MODAL_MODE, "选择显示模式 / Select display mode", NULL);
            } else if (u->mode_sel == 1) {
                open_logo_picker(u);
            } else if (u->mode_sel >= 2 && u->mode_sel <= 12) {
                request_mode_row_edit(u, u->mode_sel);
            } else if (u->mode_sel == 13) {
                u->label_sel = 0;
                set_modal(u, MODAL_LABELS, "字段标签 / Field labels", NULL);
            } else if (u->mode_sel == 14) {
                u->toggle_sel = 0;
                set_modal(u, MODAL_TOGGLES, "元素显示开关 / Visibility", NULL);
            } else if (u->mode_sel == 15) {
                if (u->cfg->warning_mode == WARN_MODE_CUSTOM) {
                    u->layout_edit = 1;
                    u->layout_sel = 0;
                } else {
                    toast(u, COL_AMBER, "仅用户自定义模式可编辑布局 / Custom mode only");
                }
            } else if (u->mode_sel == 16) {
                set_modal(u, MODAL_CONFIRM_RESET_MODE,
                          "恢复本模式默认 / Restore mode defaults",
                          "将恢复当前模式的 LOGO、文字、字段标签和布局默认值。\n"
                          "Restore this mode's logo, text, labels and layout?");
            }
            u->needs_render = 1;
        }
        return;
    }

    if (u->tab == TAB_DISPLAY) {
        int rows = FLD_COUNT;
        if (ev->type == KE_UP) {
            u->disp_sel = (u->disp_sel + rows - 1) % rows;
            u->needs_render = 1;
        } else if (ev->type == KE_DOWN) {
            u->disp_sel = (u->disp_sel + 1) % rows;
            u->needs_render = 1;
        } else if ((ev->type == KE_CHAR && ev->ch == ' ') || ev->type == KE_ENTER) {
            apply_display_toggle(u);
        }
        return;
    }

    if (u->tab == TAB_LOGS) {
        int visible = 22;
        int maxscroll = u->log_count > visible ? u->log_count - visible : 0;
        if (ev->type == KE_UP) {
            u->log_scroll++;
            if (u->log_scroll > maxscroll) u->log_scroll = maxscroll;
            u->needs_render = 1;
        } else if (ev->type == KE_DOWN) {
            if (u->log_scroll > 0) u->log_scroll--;
            u->needs_render = 1;
        } else if (ev->type == KE_PGUP) {
            u->log_scroll += 10;
            if (u->log_scroll > maxscroll) u->log_scroll = maxscroll;
            u->needs_render = 1;
        } else if (ev->type == KE_PGDN) {
            u->log_scroll -= 10;
            if (u->log_scroll < 0) u->log_scroll = 0;
            u->needs_render = 1;
        }
        return;
    }

    if (u->tab == TAB_ABOUT) {
        if (ev->type == KE_UP) {
            u->about_sel = (u->about_sel + ABOUT_ACTIONS - 1) % ABOUT_ACTIONS;
            u->needs_render = 1;
        } else if (ev->type == KE_DOWN) {
            u->about_sel = (u->about_sel + 1) % ABOUT_ACTIONS;
            u->needs_render = 1;
        } else if (ev->type == KE_ENTER) {
            if (u->about_sel == 0) {
                request_reboot(u);
            } else if (u->about_sel == 1) {
                request_poweroff(u);
            } else if (u->about_sel == 2) {
                do_install(u);
            } else {
                back_to_warning(u, NULL);
            }
        }
        return;
    }
}

static void handle_warning_key(Ui *u, KeyEvent *ev)
{
    if (u->modal == MODAL_WARN_POWEROFF || u->modal == MODAL_WARN_REBOOT) {
        int poweroff = (u->modal == MODAL_WARN_POWEROFF);
        if (ev->type == KE_ENTER ||
            (ev->type == KE_CHAR && (ev->ch == 'y' || ev->ch == 'Y'))) {
            close_modal(u);
            confirm_warning_action(u, poweroff);
        } else if (ev->type == KE_ESC ||
                   (ev->type == KE_CHAR && (ev->ch == 'n' || ev->ch == 'N'))) {
            close_modal(u);
            storage_log(u->cfg, "用户取消警示页%s", poweroff ? "关机" : "重启");
        }
        return;
    }
    if (u->modal != MODAL_NONE) {
        return;
    }
    if (ev->type == shortcut_event(u)) {
        start_login(u);
    } else if (ev->type == poweroff_event(u)) {
        request_warning_action(u, 1);
    } else if (ev->type == reboot_event(u)) {
        request_warning_action(u, 0);
    }
}

static void handle_key(Ui *u, KeyEvent *ev)
{
    u->now_ms = mono_ms();
    if (u->screen == SCR_WARNING) {
        handle_warning_key(u, ev);
        return;
    }
    if (u->screen == SCR_LOGIN) {
        handle_login_key(u, ev);
        return;
    }
    handle_admin_key(u, ev);
}

/* ------------------------------------------------------------------ */
/* Init and main loop                                                 */
/* ------------------------------------------------------------------ */

static int load_assets(Ui *u)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/TdaSans.otf", u->asset_dir);
    if (font_init(&u->font, path) < 0) {
        fprintf(stderr, "cannot load font %s\n", path);
        return -1;
    }
    snprintf(path, sizeof(path), "%s/pinyin.bin", u->asset_dir);
    if (ime_load(&u->ime, path) < 0) {
        fprintf(stderr, "cannot load pinyin table %s\n", path);
        return -1;
    }
    snprintf(path, sizeof(path), "%s/Logo.png", u->asset_dir);
    if (image_load(path, &u->logo_default, 2048, 8 * 1024 * 1024) == 0) {
        u->has_default = 1;
    } else {
        snprintf(path, sizeof(path), "%s/logo.png", u->asset_dir);
        if (image_load(path, &u->logo_default, 2048, 8 * 1024 * 1024) == 0) {
            u->has_default = 1;
        }
    }
    snprintf(path, sizeof(path), "%s/GB.png", u->asset_dir);
    if (image_load(path, &u->logo_gb, 2048, 8 * 1024 * 1024) == 0) {
        u->has_gb = 1;
    }
    snprintf(path, sizeof(path), "%s/Login.png", u->asset_dir);
    if (image_load(path, &u->logo_login, 2048, 8 * 1024 * 1024) == 0) {
        u->has_login = 1;
    }
    reload_mode_logo(u);
    return 0;
}

int ui_run(Config *cfg, Storage *st, const char *asset_dir, const char *fbdev)
{
    Ui *u = xcalloc(1, sizeof(*u));
    u->cfg = cfg;
    u->st = st;
    u->asset_dir = asset_dir;
    u->screen = SCR_WARNING;
    u->tab = TAB_INFO;
    u->start_ms = mono_ms();
    u->now_ms = u->start_ms;
    u->needs_render = 1;

    if (gfx_open(&u->g, fbdev) < 0) {
        fprintf(stderr, "cannot open framebuffer %s: %s\n", fbdev, strerror(errno));
        free(u);
        return 1;
    }
    double sxr = (double)u->g.w / 1920.0;
    double syr = (double)u->g.h / 1080.0;
    u->scale = sxr < syr ? sxr : syr;
    u->ox = (int)((u->g.w - 1920.0 * u->scale) / 2.0);
    u->oy = (int)((u->g.h - 1080.0 * u->scale) / 2.0);

    if (load_assets(u) < 0) {
        gfx_close(&u->g);
        free(u);
        return 1;
    }
    if (input_init(&u->input) < 0) {
        gfx_close(&u->g);
        free(u);
        return 1;
    }
    u->input_count = input_device_count(u->input);
    reset_lock_timer(u);

    ui_trace("assets and input ready");
    storage_log(cfg, "界面启动：分辨率 %dx%d，存储 %s，键盘 %d 个",
                u->g.w, u->g.h,
                st->persistent ? st->device : "RAM",
                u->input_count);

    int traced = 0;
    while (!u->quit) {
        if (!traced) {
            ui_trace("loop started");
            traced = 1;
        }
        u->now_ms = mono_ms();
        if (u->screen == SCR_ADMIN && u->modal == MODAL_NONE &&
            u->now_ms >= u->lock_deadline) {
            ime_reset_composition(&u->ime);
            u->editing = 0;
            free(u->edit);
            u->edit = NULL;
            if (u->dirty) {
                reload_config(u);
                storage_log(cfg, "自动锁定：未保存修改已丢弃");
                back_to_warning(u, "已自动锁定，未保存的修改已丢弃 / Auto-locked; unsaved changes discarded");
            } else {
                storage_log(cfg, "超时自动锁定");
                back_to_warning(u, "已自动锁定 / Auto-locked");
            }
        }
        if (u->screen == SCR_LOGIN && u->now_ms >= u->login_deadline) {
            back_to_warning(u, NULL);
        }
        if (u->screen == SCR_WARNING &&
            (u->modal == MODAL_WARN_POWEROFF || u->modal == MODAL_WARN_REBOOT) &&
            u->now_ms >= u->warn_deadline) {
            int poweroff = (u->modal == MODAL_WARN_POWEROFF);
            close_modal(u);
            storage_log(cfg, "警示页%s确认超时，操作自动取消",
                        poweroff ? "关机" : "重启");
        }
        if (u->screen == SCR_ADMIN && u->modal == MODAL_CONFIRM_POWEROFF &&
            u->now_ms >= u->warn_deadline) {
            close_modal(u);
            storage_log(cfg, "管理员关机确认超时，操作自动取消");
            toast(u, COL_AMBER, "关机确认超时，已取消 / Power-off timed out");
        }
        int usb_event = usb_hotplug_pending();
        if (u->screen == SCR_ADMIN && u->modal == MODAL_USB &&
            u->usb_stage == USB_STAGE_PARTITION &&
            (usb_event || u->now_ms >= u->usb_next_scan)) {
            usb_rescan_mode(u, 1);
        }
        if ((int)(u->now_ms / 250) != (int)(u->start_ms / 250)) {
            /* ensure clock/cursor refresh */
        }
        KeyEvent ev;
        int rc = input_poll(u->input, &ev, 100);
        if (rc > 0) {
            handle_key(u, &ev);
        }
        u->input_count = input_device_count(u->input);
        uint64_t tick = u->now_ms / 200;
        static uint64_t last_tick;
        if (u->needs_render || tick != last_tick) {
            last_tick = tick;
            render(u);
            if (traced == 1) {
                char b[160];
                uint32_t fbp = 0;
                if (u->g.fbmem && u->g.stride >= 4 && u->g.h > 100) {
                    const uint32_t *row = (const uint32_t *)(u->g.fbmem +
                        (size_t)100 * u->g.stride);
                    fbp = row[100];
                }
                uint32_t bp = u->g.back[(size_t)100 * u->g.w + 100];
                snprintf(b, sizeof(b), "first frame rendered fb=%08x back=%08x",
                         fbp, bp);
                ui_trace(b);
                traced = 2;
            }
        }
    }

    usb_release(u);
    storage_log(cfg, "界面退出%s%s%s", u->reboot ? "（重启）" : "",
                u->poweroff ? "（关机）" : "",
                u->install ? "（进入安装程序）" : "");
    int reboot = u->reboot;
    int poweroff = u->poweroff;
    int install = u->install;
    input_shutdown(u->input);
    font_shutdown(u->font);
    ime_free(&u->ime);
    if (u->has_default) image_free(&u->logo_default);
    if (u->has_gb) image_free(&u->logo_gb);
    if (u->has_login) image_free(&u->logo_login);
    if (u->has_mode_logo) image_free(&u->mode_logo);
    if (u->has_preview) image_free(&u->logo_preview);
    for (int i = 0; i < u->log_count; i++) free(u->log_lines[i]);
    free(u->log_lines);
    gfx_close(&u->g);
    free(u);
    if (install) {
        return 43;
    }
    if (poweroff) {
        return 44;
    }
    return reboot ? 42 : 0;
}
