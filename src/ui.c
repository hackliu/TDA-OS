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
#include <time.h>
#include <unistd.h>

#include "config.h"
#include "font.h"
#include "gfx.h"
#include "image.h"
#include "ime.h"
#include "input.h"
#include "storage.h"
#include "util.h"

#ifndef TDA_VERSION
#define TDA_VERSION "1.1.2"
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
    MODAL_EXIT_DIRTY
} Modal;

#define SEC_ROWS 7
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
    int dirty;

    int sec_sel;
    int disp_sel;
    int about_sel;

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
    Image logo_active;
    int has_active;

    int input_count;
};

static const char *const TAB_ZH[TAB_COUNT] = {
    "设备信息", "安全设置", "显示与LOGO", "操作日志", "关于"
};
static const char *const TAB_EN[TAB_COUNT] = {
    "Device Info", "Security", "Display & Logo", "Logs", "About"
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

static void txt_shadow(Ui *u, int cx, int baseline, int px, uint32_t col, const char *s)
{
    int w = tw(u, px, s);
    int x = Sx(u, cx) - w / 2;
    int b = Sy(u, baseline);
    font_draw(&u->g, u->font, x + Ss(u, 2), b + Ss(u, 3), Ss(u, px), 0x99000000u, s);
    font_draw(&u->g, u->font, x, b, Ss(u, px), col, s);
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

static void close_modal(Ui *u)
{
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

static void reload_active_logo(Ui *u);

static void reload_config(Ui *u)
{
    char dir[512];
    int ram = u->cfg->ram_mode;
    snprintf(dir, sizeof(dir), "%s", u->cfg->data_dir);
    if (config_load(u->cfg, u->cfg->config_path) < 0) {
        config_defaults(u->cfg);
        config_set_datadir(u->cfg, dir, ram ? 0 : 1);
    }
    reload_active_logo(u);
    u->dirty = 0;
}

/* ------------------------------------------------------------------ */
/* Asset and data helpers                                             */
/* ------------------------------------------------------------------ */

static void reload_active_logo(Ui *u)
{
    if (u->logo_active.rgba) {
        image_free(&u->logo_active);
    }
    u->has_active = 0;
    if (u->cfg->logo[0]) {
        if (image_load(u->cfg->logo_path, &u->logo_active, 4096, 4 * 1024 * 1024) == 0) {
            u->has_active = 1;
        }
    }
    u->needs_render = 1;
}

static int warning_uses_gb(Ui *u)
{
    /* Selecting the built-in GB.png is the one and only trigger for the
       compliance-declaration layout.  Custom images in /tda/logo/ always use
       the full warning layout, even when a file happens to be named GB.png. */
    return !u->cfg->logo[0] && u->cfg->logo_builtin == 1 && u->has_gb;
}

static Image *warning_logo_image(Ui *u)
{
    if (u->cfg->logo[0]) {
        /* A configured custom logo wins; if it cannot be decoded, fall back
           to the default full warning mode instead of a stale built-in. */
        if (u->has_active) {
            return &u->logo_active;
        }
        return u->has_default ? &u->logo_default
                              : (u->has_gb ? &u->logo_gb
                                           : (u->has_login ? &u->logo_login : NULL));
    }
    if (u->cfg->logo_builtin == 1 && u->has_gb) {
        return &u->logo_gb;
    }
    if (u->cfg->logo_builtin == 2 && u->has_login) {
        return &u->logo_login;
    }
    return u->has_default ? &u->logo_default
                          : (u->has_gb ? &u->logo_gb
                                       : (u->has_login ? &u->logo_login : NULL));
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

static void edit_insert_raw(Ui *u, const char *text, int bytes)
{
    int add_chars = (int)utf8_strlen(text);
    int cur_chars = (int)utf8_strlen(u->edit ? u->edit : "");
    int maxlen = config_field_maxlen(u->sel);
    if (cur_chars + add_chars > maxlen) {
        toast(u, COL_AMBER, "已达到长度上限 %d 字符 / Length limit reached", maxlen);
        return;
    }
    if (u->edit_len + bytes > 4000) {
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

static void start_edit(Ui *u)
{
    if (u->tab != TAB_INFO || u->sel < 0 || u->sel >= FLD_COUNT) {
        return;
    }
    free(u->edit);
    u->edit = xstrdup(u->cfg->field[u->sel] ? u->cfg->field[u->sel] : "");
    u->edit_len = (int)strlen(u->edit);
    u->edit_cursor = u->edit_len;
    u->edit_scroll = 0;
    u->editing = 1;
    u->needs_render = 1;
}

static int edit_changed_value(Ui *u)
{
    const char *old = u->cfg->field[u->sel] ? u->cfg->field[u->sel] : "";
    return strcmp(old, u->edit ? u->edit : "") != 0;
}

static void commit_edit(Ui *u)
{
    if (!u->editing) {
        return;
    }
    if (edit_changed_value(u)) {
        free(u->cfg->field[u->sel]);
        u->cfg->field[u->sel] = xstrdup(u->edit ? u->edit : "");
        u->dirty = 1;
    }
    u->editing = 0;
    free(u->edit);
    u->edit = NULL;
    u->edit_len = u->edit_cursor = u->edit_scroll = 0;
    ime_reset_composition(&u->ime);
    u->needs_render = 1;
}

static void cancel_edit(Ui *u)
{
    u->editing = 0;
    free(u->edit);
    u->edit = NULL;
    u->edit_len = u->edit_cursor = u->edit_scroll = 0;
    ime_reset_composition(&u->ime);
    u->needs_render = 1;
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

static void draw_field_block(Ui *u, int x, int y, int w, int fld, int value_px,
                             int max_lines)
{
    char label[128];
    snprintf(label, sizeof(label), "%s / %s",
             config_field_label_zh(fld), config_field_label_en(fld));
    txt(u, x, y, 21, COL_MUTED, label);
    const char *v = u->cfg->field[fld];
    int baseline = y + 44;
    if (!v || !*v) {
        txt(u, x, baseline, value_px - 4, COL_DIM, "未填写 / Not provided");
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

static void draw_warning_logo(Ui *u)
{
    draw_logo_fit(u, warning_logo_image(u), 960, 28, 280, 220);
}

static void draw_login_logo(Ui *u)
{
    Image *img = u->has_login ? &u->logo_login
                              : (u->has_default ? &u->logo_default : NULL);
    draw_logo_fit(u, img, 960, 74, 300, 180);
}

static void draw_gb_declaration(Ui *u)
{
    if (!warning_uses_gb(u)) {
        return;
    }
    static const char *const decl =
        "该送检样机通过 GB 46864-2025《数据安全技术 电子产品信息清除技术要求》检测。";
    char **lines = NULL;
    int n = font_wrap(u->font, decl, Ss(u, 28), Ss(u, 1500), &lines, 2, "…");
    int step = (int)(28 * 1.55);
    for (int i = 0; i < n; i++) {
        txt_center(u, 960, 784 + i * step, 28, COL_TEXT, lines[i]);
        free(lines[i]);
    }
    free(lines);
}

static void draw_warning_shortcut_hint(Ui *u, int y, int px)
{
    char hint[96];
    snprintf(hint, sizeof(hint), "关机 %s / 重启 %s",
             u->cfg->poweroff_shortcut, u->cfg->reboot_shortcut);
    txt_right(u, 1866, y, px, COL_WHITE_DIM, hint);
}

static void render_warning(Ui *u)
{
    gfx_gradient(&u->g, 0, 0, u->g.w, u->g.h, COL_BG_TOP, COL_BG_BOTTOM);

    /* Compliance declaration mode: only GB.png, its declaration and the
       bottom-right shortcut hint.  No warning title, no device fields, no
       system name, no footer/status text.  The shortcuts themselves stay
       globally active and still require the confirmation dialog. */
    if (warning_uses_gb(u)) {
        draw_logo_fit(u, &u->logo_gb, 960, 156, 520, 470);
        draw_gb_declaration(u);
        draw_warning_shortcut_hint(u, 1042, 21);
        return;
    }

    gfx_fill(&u->g, 0, 0, u->g.w, Ss(u, 7), COL_ACCENT);

    draw_warning_logo(u);

    txt_shadow(u, 960, 374, 128, COL_TEXT, "本机已禁用");
    gfx_fill(&u->g, Sx(u, 860), Sy(u, 404), Ss(u, 200), Ss(u, 5), COL_ACCENT);
    txt_center(u, 960, 490, 54, COL_WHITE_DIM, "This device is disabled");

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
        draw_field_block(u, x, y, 650, fld, fld == FLD_NOTE ? 28 : 33,
                         fld == FLD_NOTE ? 3 : 2);
    }

    txt_center(u, 960, 1004, 22, COL_MUTED,
               "如需恢复使用，请联系信息管理部门 · Contact IT asset management to restore this device");

    if (!u->st->persistent) {
        txt_center(u, 960, 1038, 17, COL_AMBER,
                   "持久化存储未就绪：管理界面修改将在重启后丢失");
        txt_center(u, 960, 1058, 15, COL_AMBER,
                   "Persistence unavailable: changes will not survive reboot");
    }

    txt(u, 54, 1004, 17, COL_DIM, "受控设备 / MANAGED DEVICE");

    draw_warning_shortcut_hint(u, 1006, 18);
    txt_right(u, 1866, 1050, 20, COL_TEXT, "TDA-OS");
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

static int logo_item_is_active(Ui *u, int index)
{
    if (u->cfg->logo[0]) {
        if (u->has_active && index >= 3 && index < u->logo_count) {
            return strcmp(u->logo_names[index], u->cfg->logo) == 0;
        }
        /* A missing/corrupt custom image falls back to the default logo. */
        return !u->has_active && index == 0;
    }
    int active = u->cfg->logo_builtin;
    if ((active == 1 && !u->has_gb) || (active == 2 && !u->has_login)) {
        active = 0;
    }
    return index == active;
}

static void open_logo_picker(Ui *u)
{
    logo_files_scan(u);
    u->logo_sel = u->cfg->logo_builtin;
    if (u->logo_sel < 0 || u->logo_sel > 2) {
        u->logo_sel = 0;
    }
    if (u->cfg->logo[0]) {
        for (int i = 3; i < u->logo_count; i++) {
            if (strcmp(u->logo_names[i], u->cfg->logo) == 0) {
                u->logo_sel = i;
            }
        }
    }
    load_logo_preview(u, u->logo_sel);
    set_modal(u, MODAL_LOGO, "更换警示 LOGO / Replace warning logo",
              "选择内置 Logo.png、GB.png、Login.png，也可使用 /tda/logo/ 目录中的图像。");
}

static void apply_logo_choice(Ui *u)
{
    if (u->logo_sel >= 0 && u->logo_sel <= 2) {
        static const char *const names[3] = { "Logo.png", "GB.png", "Login.png" };
        u->cfg->logo[0] = '\0';
        u->cfg->logo_builtin = u->logo_sel;
        if (config_save(u->cfg) == 0) {
            storage_log(u->cfg, "警示LOGO已切换为内置 %s", names[u->logo_sel]);
            toast(u, COL_GREEN, "已使用 %s / Using %s",
                  names[u->logo_sel], names[u->logo_sel]);
        } else {
            toast(u, COL_ACCENT, "保存失败 / Save failed");
        }
        reload_active_logo(u);
        close_modal(u);
        return;
    }
    if (u->logo_sel >= u->logo_count || !u->logo_names[u->logo_sel][0]) {
        return;
    }
    char path[600];
    snprintf(path, sizeof(path), "%s/%s", u->cfg->logo_dir, u->logo_names[u->logo_sel]);
    size_t len = 0;
    char *data = read_file(path, &len, 4 * 1024 * 1024);
    if (!data || len == 0) {
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "无法读取图像 / Cannot read image");
        return;
    }
    Image probe;
    if (image_load(path, &probe, 4096, 4 * 1024 * 1024) < 0) {
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "图像格式无效，请使用 PNG/JPG/BMP / Invalid image");
        return;
    }
    image_free(&probe);
    if (write_file_atomic(u->cfg->logo_path, data, len) < 0) {
        free(data);
        snprintf(u->modal_err, sizeof(u->modal_err),
                 "写入LOGO失败，请检查存储 / Cannot write logo");
        return;
    }
    free(data);
    snprintf(u->cfg->logo, sizeof(u->cfg->logo), "logo.png");
    u->cfg->logo_builtin = 0;
    if (config_save(u->cfg) == 0) {
        storage_log(u->cfg, "警示LOGO已更换为 %s", u->logo_names[u->logo_sel]);
        toast(u, COL_GREEN, "LOGO已更新 / Logo updated");
    } else {
        toast(u, COL_ACCENT, "LOGO已复制但配置保存失败 / Config save failed");
    }
    reload_active_logo(u);
    close_modal(u);
}

static void render_display_tab(Ui *u)
{
    draw_content_header(u, "显示与LOGO", "Display & logo", "字段显示设置立即保存 / Saved immediately");
    int top = 246;
    for (int i = 0; i < FLD_COUNT; i++) {
        int y = top + i * 66;
        int selected = (u->disp_sel == i);
        gfx_fill_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1000), Ss(u, 56),
                       Ss(u, 8), selected ? COL_PANEL2 : 0xFF0A111Du);
        if (selected) {
            gfx_outline_round(&u->g, Sx(u, 392), Sy(u, y), Ss(u, 1000), Ss(u, 56),
                              Ss(u, 8), Ss(u, 2), COL_BLUE);
        }
        char label[128];
        snprintf(label, sizeof(label), "%s / %s",
                 config_field_label_zh(i), config_field_label_en(i));
        txt(u, 424, y + 36, 23, selected ? COL_TEXT : COL_WHITE_DIM, label);
        txt_right(u, 1064, y + 36, 21,
                  u->cfg->show[i] ? COL_GREEN : COL_DIM,
                  u->cfg->show[i] ? "● 显示 / Shown" : "○ 隐藏 / Hidden");
    }

    int ly = 720;
    int selected = (u->disp_sel == FLD_COUNT);
    gfx_fill_round(&u->g, Sx(u, 392), Sy(u, ly), Ss(u, 1000), Ss(u, 74),
                   Ss(u, 10), selected ? COL_PANEL2 : 0xFF0A111Du);
    if (selected) {
        gfx_outline_round(&u->g, Sx(u, 392), Sy(u, ly), Ss(u, 1000), Ss(u, 74),
                          Ss(u, 10), Ss(u, 2), COL_BLUE);
    }
    txt(u, 424, ly + 32, 26, COL_TEXT, "警示 LOGO");
    txt(u, 424, ly + 56, 15, COL_DIM, "Warning logo");
    const char *logo_desc;
    if (u->cfg->logo[0]) {
        logo_desc = u->cfg->logo;
    } else if (u->cfg->logo_builtin == 1) {
        logo_desc = "内置 GB.png / Built-in GB.png";
    } else if (u->cfg->logo_builtin == 2) {
        logo_desc = "内置 Login.png / Built-in Login.png";
    } else {
        logo_desc = "内置 Logo.png / Built-in Logo.png";
    }
    txt_right(u, 1360, ly + 44, 22, COL_WHITE_DIM, logo_desc);
    txt_right(u, 1360, ly + 68, 15, COL_DIM, "Enter 更换 / Change");

    gfx_fill_round(&u->g, Sx(u, 1470), Sy(u, 214), Ss(u, 340), Ss(u, 340),
                   Ss(u, 16), 0xFF0A111Du);
    gfx_outline_round(&u->g, Sx(u, 1470), Sy(u, 214), Ss(u, 340), Ss(u, 340),
                      Ss(u, 16), Ss(u, 2), COL_BORDER);
    Image *img = warning_logo_image(u);
    if (img) {
        int maxw = Ss(u, 280), maxh = Ss(u, 260);
        double k = (double)maxw / img->w;
        double ky = (double)maxh / img->h;
        if (ky < k) k = ky;
        int w = (int)lround(img->w * k);
        int h = (int)lround(img->h * k);
        gfx_image_rgba(&u->g, Sx(u, 1640) - w / 2, Sy(u, 384) - h / 2,
                       w, h, img->rgba, img->w, img->h);
    }
    txt_center(u, 1640, 602, 18, COL_MUTED, "LOGO 预览 / Preview");
    if (warning_uses_gb(u)) {
        txt(u, 1470, 638, 16, COL_AMBER,
            "警示页仅显示 GB.png、检测声明和快捷键提示");
        txt(u, 1470, 659, 15, COL_DIM,
            "Only the GB logo, declaration and shortcut hint are shown");
    } else if (!u->cfg->logo[0] && u->cfg->logo_builtin == 2) {
        txt(u, 1470, 638, 16, COL_MUTED,
            "警示页完整显示，LOGO 使用 Login.png");
        txt(u, 1470, 659, 15, COL_DIM,
            "Full warning page; login page always uses Login.png");
    } else {
        txt(u, 1470, 638, 16, COL_MUTED,
            "警示页完整显示；登录页固定 Login.png");
        txt(u, 1470, 659, 15, COL_DIM,
            "Full warning page; login page always uses Login.png");
    }

    txt(u, 1470, 690, 16, COL_MUTED, "Logo.png 1724×2048 · GB.png 1997×2048");
    txt(u, 1470, 714, 16, COL_MUTED, "Login.png 2048×1689 · RGBA 透明背景");
    txt(u, 1470, 740, 16, COL_MUTED, "自定义图像按最大宽高等比缩放。");
    txt(u, 1470, 764, 16, COL_DIM, "PNG/JPG/BMP ≤4MB · /tda/logo/");

    draw_footer_hints(u,
        "↑↓ 选择 · Space/Enter 切换显示 · Enter 更换LOGO · Tab 切换页面 · Esc 返回");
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
    if (u->modal == MODAL_LOGO) {
        gfx_fill_round(&u->g, Sx(u, 360), Sy(u, 150), Ss(u, 1200), Ss(u, 780),
                       Ss(u, 24), COL_PANEL);
        gfx_outline_round(&u->g, Sx(u, 360), Sy(u, 150), Ss(u, 1200), Ss(u, 780),
                          Ss(u, 24), Ss(u, 2), COL_BLUE);
        txt(u, 410, 224, 34, COL_TEXT, u->modal_title);
        txt(u, 410, 254, 18, COL_MUTED,
            "↑↓ 选择 · Enter 应用 · Esc 取消 / Select with arrows, Enter to apply");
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
        txt(u, 428, 888, 17, COL_DIM,
            "仅内置 GB.png 使用合规声明模式；自定义图像始终使用完整警示页。");
        txt(u, 428, 912, 17, COL_DIM,
            "Only built-in GB.png uses declaration mode; custom images keep the full layout.");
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

    /* Generic message / confirmation card */
    int w = 1000, h = 520;
    int x = 460, y = 280;
    gfx_fill_round(&u->g, Sx(u, x), Sy(u, y), Ss(u, w), Ss(u, h), Ss(u, 24), COL_PANEL);
    gfx_outline_round(&u->g, Sx(u, x), Sy(u, y), Ss(u, w), Ss(u, h), Ss(u, 24),
                      Ss(u, 2), u->modal == MODAL_MESSAGE ? COL_BLUE : COL_AMBER);
    txt_center(u, 960, y + 92, 36, COL_TEXT, u->modal_title);
    char **lines = NULL;
    int nl = font_wrap(u->font, u->modal_text, Ss(u, 23), Ss(u, w - 120), &lines, 4, "…");
    for (int i = 0; i < nl; i++) {
        txt_center(u, 960, y + 170 + i * 38, 23, COL_WHITE_DIM, lines[i]);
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
    case KE_ENTER:
        commit_edit(u);
        if (u->sel + 1 < info_row_count()) {
            u->sel++;
            start_edit(u);
        }
        break;
    case KE_TAB:
        commit_edit(u);
        if (u->sel + 1 < info_row_count()) {
            u->sel++;
        } else {
            u->sel = 0;
        }
        u->needs_render = 1;
        break;
    case KE_ESC:
        cancel_edit(u);
        break;
    case KE_CTRL_S:
        if (ime_visible(&u->ime)) {
            toast(u, COL_AMBER, "请先完成拼音输入 / Finish IME composition first");
            break;
        }
        commit_edit(u);
        request_save(u);
        break;
    default:
        break;
    }
    u->needs_render = 1;
}

static void handle_modal_key(Ui *u, KeyEvent *ev)
{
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
        } else if (u->tab == TAB_DISPLAY) {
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

    if (u->tab == TAB_DISPLAY) {
        int rows = FLD_COUNT + 1;
        if (ev->type == KE_UP) {
            u->disp_sel = (u->disp_sel + rows - 1) % rows;
            u->needs_render = 1;
        } else if (ev->type == KE_DOWN) {
            u->disp_sel = (u->disp_sel + 1) % rows;
            u->needs_render = 1;
        } else if (ev->type == KE_CHAR && ev->ch == ' ') {
            if (u->disp_sel < FLD_COUNT) {
                apply_display_toggle(u);
            } else {
                open_logo_picker(u);
            }
        } else if (ev->type == KE_ENTER) {
            if (u->disp_sel < FLD_COUNT) {
                apply_display_toggle(u);
            } else {
                open_logo_picker(u);
            }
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
    reload_active_logo(u);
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
    if (u->has_active) image_free(&u->logo_active);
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
