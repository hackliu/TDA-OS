#define _GNU_SOURCE
#include "config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "defaults.h"
#include "sha256.h"
#include "util.h"

static const char *const FIELD_KEYS[FLD_COUNT] = {
    "dept", "owner", "asset_no", "model", "classification", "serial", "note"
};

static const char *const FIELD_ZH[FLD_COUNT] = {
    "部门", "责任人", "固定资产编号", "设备型号", "设备密级", "设备序列号", "备注"
};

static const char *const FIELD_EN[FLD_COUNT] = {
    "Department", "Custodian", "Fixed Asset No.", "Device Model",
    "Classification", "Serial Number", "Remarks"
};

static const char *const DEFAULT_VALUES[FLD_COUNT] = {
    "信息管理部",
    "张伟",
    "TDA-2024-0001",
    "联想 ThinkCentre M90t",
    "内部",
    "SN-8F3A-2024-0917",
    "设备已停用，请勿擅自开机或移动。如需恢复使用，请联系信息管理部门。",
};

static const char *const DEFAULT_DECL =
    "该送检样机通过 GB 46864-2025《数据安全技术 电子产品信息清除技术要求》检测。";

#define COL_TEXT 0xFFF2F5FAu
#define COL_MUTED 0xFF93A0B6u
#define COL_WHITE_DIM 0xFFC9D2E2u

static char *trim_dup(const char *s, size_t n)
{
    while (n > 0 && (s[0] == ' ' || s[0] == '\t')) {
        s++;
        n--;
    }
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
        n--;
    }
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static int is_blank_utf8(const char *s)
{
    uint32_t cp;
    while (*s) {
        int k = utf8_decode(s, &cp);
        if (k <= 0) {
            return 0;
        }
        if (cp != ' ' && cp != '\t' && cp != 0x3000 && cp != '\r' && cp != '\n') {
            return 0;
        }
        s += k;
    }
    return 1;
}

static char *sanitize_value(const char *in, int max_chars)
{
    Str out;
    str_init(&out);
    int count = 0;
    const char *p = in;
    while (*p && count < max_chars) {
        uint32_t cp;
        int k = utf8_decode(p, &cp);
        if (k <= 0) {
            str_append(&out, "?", 1);
            p++;
            count++;
            continue;
        }
        if (cp < 0x20 || cp == 0x7F) {
            cp = ' ';
        }
        if (cp == 0x3000) {
            cp = ' ';
        }
        str_append_cp(&out, cp);
        p += k;
        count++;
    }
    return str_take(&out);
}

/* Copy one-line UI text into a fixed buffer.  Control characters become
   spaces; a literal backslash-n remains available as an explicit line break
   in the custom layout renderer. */
static void mode_text_set(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) {
        return;
    }
    size_t j = 0;
    const char *p = src ? src : "";
    while (*p) {
        uint32_t cp;
        int k = utf8_decode(p, &cp);
        if (k <= 0) {
            cp = '?';
            k = 1;
        }
        if (cp < 0x20 || cp == 0x7F || cp == 0x3000) {
            cp = ' ';
        }
        char b[4];
        int n = utf8_encode(cp, b);
        if (n <= 0 || j + (size_t)n >= cap) {
            break;
        }
        memcpy(dst + j, b, (size_t)n);
        j += (size_t)n;
        p += k;
    }
    dst[j] = '\0';
}

static void free_field_values(Config *cfg)
{
    for (int i = 0; i < FLD_COUNT; i++) {
        free(cfg->field[i]);
        cfg->field[i] = NULL;
    }
}

static void set_field(Config *cfg, int fld, const char *value)
{
    free(cfg->field[fld]);
    cfg->field[fld] = sanitize_value(value, config_field_maxlen(fld));
}

const char *config_warnmode_name_zh(int mode)
{
    static const char *const names[WARN_MODE_COUNT] = {
        "本机禁用模式", "合规声明模式", "用户自定义模式"
    };
    return (mode >= 0 && mode < WARN_MODE_COUNT) ? names[mode] : names[0];
}

const char *config_warnmode_name_en(int mode)
{
    static const char *const names[WARN_MODE_COUNT] = {
        "Device disabled", "Compliance declaration", "Custom layout"
    };
    return (mode >= 0 && mode < WARN_MODE_COUNT) ? names[mode] : names[0];
}

const char *config_warnmode_slug(int mode)
{
    static const char *const names[WARN_MODE_COUNT] = {
        "disabled", "compliance", "custom"
    };
    return (mode >= 0 && mode < WARN_MODE_COUNT) ? names[mode] : names[0];
}

const char *config_elem_type_name(int type)
{
    static const char *const names[WARN_ELEM_TYPE_COUNT] = {
        "logo", "title", "text", "declaration", "field", "shortcut", "sysname"
    };
    return (type >= 0 && type < WARN_ELEM_TYPE_COUNT) ? names[type] : names[2];
}

int config_elem_type_from_name(const char *name)
{
    if (!name) {
        return WARN_ELEM_TEXT;
    }
    for (int i = 0; i < WARN_ELEM_TYPE_COUNT; i++) {
        if (strcasecmp(name, config_elem_type_name(i)) == 0) {
            return i;
        }
    }
    if (strcasecmp(name, "subtitle") == 0) {
        return WARN_ELEM_TEXT;
    }
    if (strcasecmp(name, "system") == 0 || strcasecmp(name, "system_name") == 0) {
        return WARN_ELEM_SYSNAME;
    }
    return WARN_ELEM_TEXT;
}

int config_color_from_hex(const char *s, unsigned *out)
{
    if (!s || !*s) {
        return -1;
    }
    if (*s == '#') {
        s++;
    }
    size_t n = strlen(s);
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 16);
    if (!end || *end) {
        return -1;
    }
    if (n == 6) {
        v |= 0xFF000000u;
    } else if (n != 8) {
        return -1;
    }
    if (out) {
        *out = (unsigned)v;
    }
    return 0;
}

void config_color_to_hex(unsigned color, char *out, size_t n)
{
    snprintf(out, n, "%08x", color);
}

static void set_elem(WarnElem *e, int type, int x, int y, int w, int h, int px,
                     int align, unsigned color, int gap, int wrap,
                     int fld, const char *zh, const char *en)
{
    memset(e, 0, sizeof(*e));
    e->type = type;
    e->fld = fld;
    e->show = 1;
    e->x = x;
    e->y = y;
    e->w = w;
    e->h = h;
    e->px = px;
    e->align = align;
    e->color = color;
    e->gap = gap;
    e->wrap = wrap;
    mode_text_set(e->zh, sizeof(e->zh), zh ? zh : "");
    mode_text_set(e->en, sizeof(e->en), en ? en : "");
}

void config_warnmode_defaults(WarnMode *m, int mode)
{
    memset(m, 0, sizeof(*m));
    for (int i = 0; i < FLD_COUNT; i++) {
        mode_text_set(m->label_zh[i], sizeof(m->label_zh[i]), FIELD_ZH[i]);
        mode_text_set(m->label_en[i], sizeof(m->label_en[i]), FIELD_EN[i]);
    }
    mode_text_set(m->hint_zh, sizeof(m->hint_zh), "关机 %s / 重启 %s");
    mode_text_set(m->hint_en, sizeof(m->hint_en), "Power off %s / Restart %s");
    mode_text_set(m->sysname, sizeof(m->sysname), "TDA-OS");
    mode_text_set(m->empty_zh, sizeof(m->empty_zh), "未填写");
    mode_text_set(m->empty_en, sizeof(m->empty_en), "Not provided");
    m->show_hint = 1;

    if (mode == WARN_MODE_DISABLED) {
        m->logo_builtin = 0;
        mode_text_set(m->title_zh, sizeof(m->title_zh), "本机已禁用");
        mode_text_set(m->title_en, sizeof(m->title_en), "This device is disabled");
        mode_text_set(m->footer_zh, sizeof(m->footer_zh),
                      "如需恢复使用，请联系信息管理部门");
        mode_text_set(m->footer_en, sizeof(m->footer_en),
                      "Contact IT asset management to restore this device");
        m->show_title = 1;
        m->show_subtitle = 1;
        m->show_footer = 1;
        m->show_sysname = 1;
    } else if (mode == WARN_MODE_COMPLIANCE) {
        m->logo_builtin = 1;
        mode_text_set(m->decl_zh, sizeof(m->decl_zh), DEFAULT_DECL);
        m->show_title = 0;
        m->show_subtitle = 0;
        m->show_footer = 0;
        m->show_sysname = 0;
    } else {
        m->logo_builtin = 0;
        m->show_title = 1;
        m->show_subtitle = 1;
        m->show_footer = 0;
        m->show_sysname = 1;
        int n = 0;
        set_elem(&m->elems[n++], WARN_ELEM_LOGO, 780, 30, 360, 230, 32,
                 WARN_ALIGN_CENTER, COL_TEXT, 120, 0, 0, "", "");
        set_elem(&m->elems[n++], WARN_ELEM_TITLE, 300, 300, 1320, 170, 92,
                 WARN_ALIGN_CENTER, COL_TEXT, 110, 1, 0,
                 "本机已禁用", "This device is disabled");
        set_elem(&m->elems[n++], WARN_ELEM_TEXT, 360, 480, 1200, 80, 26,
                 WARN_ALIGN_CENTER, COL_MUTED, 130, 1, 0,
                 "本机处于受控状态，请联系信息管理部门。",
                 "This device is under control. Contact IT asset management.");
        set_elem(&m->elems[n++], WARN_ELEM_FIELD, 430, 590, 500, 90, 30,
                 WARN_ALIGN_LEFT, COL_TEXT, 120, 1, FLD_DEPT, "", "");
        set_elem(&m->elems[n++], WARN_ELEM_FIELD, 1030, 590, 500, 90, 30,
                 WARN_ALIGN_LEFT, COL_TEXT, 120, 1, FLD_OWNER, "", "");
        set_elem(&m->elems[n++], WARN_ELEM_FIELD, 430, 690, 500, 90, 30,
                 WARN_ALIGN_LEFT, COL_TEXT, 120, 1, FLD_ASSET, "", "");
        set_elem(&m->elems[n++], WARN_ELEM_FIELD, 1030, 690, 500, 90, 30,
                 WARN_ALIGN_LEFT, COL_TEXT, 120, 1, FLD_MODEL, "", "");
        set_elem(&m->elems[n++], WARN_ELEM_FIELD, 430, 790, 1100, 140, 26,
                 WARN_ALIGN_LEFT, COL_TEXT, 120, 1, FLD_NOTE, "", "");
        set_elem(&m->elems[n++], WARN_ELEM_SHORTCUT, 1260, 990, 600, 40, 22,
                 WARN_ALIGN_RIGHT, COL_WHITE_DIM, 120, 0, 0, "", "");
        set_elem(&m->elems[n++], WARN_ELEM_SYSNAME, 1500, 1035, 360, 40, 24,
                 WARN_ALIGN_RIGHT, COL_TEXT, 120, 0, 0, "", "");
        m->elem_count = n;
    }
}

static int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int elem_clamp(WarnElem *e)
{
    int changed = 0;
    int t = e->type;
    if (t < 0 || t >= WARN_ELEM_TYPE_COUNT) {
        t = WARN_ELEM_TEXT;
        changed = 1;
    }
    int f = e->fld;
    if (f < 0 || f >= FLD_COUNT) {
        f = 0;
        changed = 1;
    }
    int x = clamp_int(e->x, 0, 1919);
    int y = clamp_int(e->y, 0, 1079);
    int w = clamp_int(e->w, 50, 1920);
    int h = clamp_int(e->h, 30, 1080);
    if (x + w > 1920) {
        w = 1920 - x;
    }
    if (y + h > 1080) {
        h = 1080 - y;
    }
    int px = clamp_int(e->px, 8, 160);
    int align = clamp_int(e->align, 0, 2);
    int gap = clamp_int(e->gap, 80, 250);
    if (e->show) {
        e->show = 1;
    }
    if (e->wrap) {
        e->wrap = 1;
    }
    if (t != e->type || f != e->fld || x != e->x || y != e->y || w != e->w ||
        h != e->h || px != e->px || align != e->align || gap != e->gap) {
        changed = 1;
    }
    e->type = t;
    e->fld = f;
    e->x = x;
    e->y = y;
    e->w = w;
    e->h = h;
    e->px = px;
    e->align = align;
    e->gap = gap;
    return changed;
}

void config_warnmode_normalize(WarnMode *m, int mode)
{
    WarnMode def;
    config_warnmode_defaults(&def, mode);

    if (m->logo_builtin < 0 || m->logo_builtin > 2) {
        m->logo_builtin = def.logo_builtin;
    }
    if (strchr(m->logo, '/') || strchr(m->logo, '\\')) {
        m->logo[0] = '\0';
    }
    m->logo[sizeof(m->logo) - 1] = '\0';

    /* A missing or blank required text falls back to that mode's default,
       independently of the other modes. */
    if (mode == WARN_MODE_DISABLED) {
        if (is_blank_utf8(m->title_zh)) {
            mode_text_set(m->title_zh, sizeof(m->title_zh), def.title_zh);
        }
    }
    if (mode == WARN_MODE_COMPLIANCE && is_blank_utf8(m->decl_zh)) {
        mode_text_set(m->decl_zh, sizeof(m->decl_zh), DEFAULT_DECL);
    }
    if (is_blank_utf8(m->hint_zh)) {
        mode_text_set(m->hint_zh, sizeof(m->hint_zh), def.hint_zh);
    }
    for (int i = 0; i < FLD_COUNT; i++) {
        if (is_blank_utf8(m->label_zh[i])) {
            mode_text_set(m->label_zh[i], sizeof(m->label_zh[i]), def.label_zh[i]);
        }
        if (is_blank_utf8(m->label_en[i])) {
            mode_text_set(m->label_en[i], sizeof(m->label_en[i]), def.label_en[i]);
        }
    }
    m->show_title = m->show_title ? 1 : 0;
    m->show_subtitle = m->show_subtitle ? 1 : 0;
    m->show_footer = m->show_footer ? 1 : 0;
    m->show_hint = m->show_hint ? 1 : 0;
    m->show_sysname = m->show_sysname ? 1 : 0;
    if (m->elem_count < 0) {
        m->elem_count = 0;
    }
    if (m->elem_count > TDA_WARN_ELEM_MAX) {
        m->elem_count = TDA_WARN_ELEM_MAX;
    }
    for (int i = 0; i < m->elem_count; i++) {
        elem_clamp(&m->elems[i]);
    }
}

void config_defaults(Config *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    for (int i = 0; i < FLD_COUNT; i++) {
        cfg->field[i] = sanitize_value(DEFAULT_VALUES[i], config_field_maxlen(i));
        cfg->show[i] = 1;
    }
    strcpy(cfg->shortcut, "F2");
    strcpy(cfg->poweroff_shortcut, "F8");
    strcpy(cfg->reboot_shortcut, "F6");
    cfg->timeout_sec = 120;
    cfg->max_fails = 5;
    cfg->lock_sec = 60;
    snprintf(cfg->pw_salt, sizeof(cfg->pw_salt), "%s", TDA_DEFAULT_PW_SALT);
    snprintf(cfg->pw_hash, sizeof(cfg->pw_hash), "%s", TDA_DEFAULT_PW_HASH);
    cfg->pw_iter = TDA_DEFAULT_PW_ITER;
    cfg->warning_mode = WARN_MODE_DISABLED;
    for (int m = 0; m < WARN_MODE_COUNT; m++) {
        config_warnmode_defaults(&cfg->mode[m], m);
    }
}

void config_free(Config *cfg)
{
    free_field_values(cfg);
    memset(cfg, 0, sizeof(*cfg));
}

void config_set_datadir(Config *cfg, const char *dir, int persistent)
{
    snprintf(cfg->data_dir, sizeof(cfg->data_dir), "%s", dir);
    snprintf(cfg->config_path, sizeof(cfg->config_path), "%s/config.ini", dir);
    snprintf(cfg->log_path, sizeof(cfg->log_path), "%s/admin.log", dir);
    snprintf(cfg->logo_path, sizeof(cfg->logo_path), "%s/logo.png", dir);
    snprintf(cfg->logo_dir, sizeof(cfg->logo_dir), "%s/logo", dir);
    cfg->ram_mode = !persistent;
}

static int parse_bool(const char *v)
{
    return strcmp(v, "1") == 0 || strcasecmp(v, "true") == 0 ||
           strcasecmp(v, "yes") == 0 || strcasecmp(v, "on") == 0;
}

static void apply_mode_key(WarnMode *m, const char *key, const char *value)
{
    if (strcmp(key, "logo") == 0) {
        if (!strchr(value, '/') && !strchr(value, '\\')) {
            snprintf(m->logo, sizeof(m->logo), "%s", value);
            m->logo[sizeof(m->logo) - 1] = '\0';
        }
    } else if (strcmp(key, "logo_builtin") == 0) {
        if (strcasecmp(value, "gb") == 0 || strcmp(value, "GB.png") == 0 ||
            strcmp(value, "1") == 0) {
            m->logo_builtin = 1;
        } else if (strcasecmp(value, "login") == 0 ||
                   strcmp(value, "Login.png") == 0 || strcmp(value, "2") == 0) {
            m->logo_builtin = 2;
        } else {
            m->logo_builtin = 0;
        }
    } else if (strcmp(key, "title_zh") == 0) {
        mode_text_set(m->title_zh, sizeof(m->title_zh), value);
    } else if (strcmp(key, "title_en") == 0) {
        mode_text_set(m->title_en, sizeof(m->title_en), value);
    } else if (strcmp(key, "footer_zh") == 0) {
        mode_text_set(m->footer_zh, sizeof(m->footer_zh), value);
    } else if (strcmp(key, "footer_en") == 0) {
        mode_text_set(m->footer_en, sizeof(m->footer_en), value);
    } else if (strcmp(key, "hint_zh") == 0 || strcmp(key, "shortcut_hint_zh") == 0) {
        mode_text_set(m->hint_zh, sizeof(m->hint_zh), value);
    } else if (strcmp(key, "hint_en") == 0 || strcmp(key, "shortcut_hint_en") == 0) {
        mode_text_set(m->hint_en, sizeof(m->hint_en), value);
    } else if (strcmp(key, "sysname") == 0 || strcmp(key, "system_name") == 0) {
        mode_text_set(m->sysname, sizeof(m->sysname), value);
    } else if (strcmp(key, "decl_zh") == 0 || strcmp(key, "declaration_zh") == 0) {
        mode_text_set(m->decl_zh, sizeof(m->decl_zh), value);
    } else if (strcmp(key, "decl_en") == 0 || strcmp(key, "declaration_en") == 0) {
        mode_text_set(m->decl_en, sizeof(m->decl_en), value);
    } else if (strcmp(key, "empty_zh") == 0) {
        mode_text_set(m->empty_zh, sizeof(m->empty_zh), value);
    } else if (strcmp(key, "empty_en") == 0) {
        mode_text_set(m->empty_en, sizeof(m->empty_en), value);
    } else if (strcmp(key, "show_title") == 0) {
        m->show_title = parse_bool(value);
    } else if (strcmp(key, "show_subtitle") == 0) {
        m->show_subtitle = parse_bool(value);
    } else if (strcmp(key, "show_footer") == 0) {
        m->show_footer = parse_bool(value);
    } else if (strcmp(key, "show_hint") == 0) {
        m->show_hint = parse_bool(value);
    } else if (strcmp(key, "show_sysname") == 0) {
        m->show_sysname = parse_bool(value);
    } else {
        for (int f = 0; f < FLD_COUNT; f++) {
            char kzh[64], ken[64];
            snprintf(kzh, sizeof(kzh), "label_%s_zh", FIELD_KEYS[f]);
            snprintf(ken, sizeof(ken), "label_%s_en", FIELD_KEYS[f]);
            if (strcmp(key, kzh) == 0) {
                mode_text_set(m->label_zh[f], sizeof(m->label_zh[f]), value);
                return;
            }
            if (strcmp(key, ken) == 0) {
                mode_text_set(m->label_en[f], sizeof(m->label_en[f]), value);
                return;
            }
        }
    }
}

static void apply_layout_key(Config *cfg, const char *key, const char *value)
{
    WarnMode *m = &cfg->mode[WARN_MODE_CUSTOM];
    if (strcmp(key, "count") == 0 || strcmp(key, "layout_count") == 0) {
        m->elem_count = clamp_int(atoi(value), 0, TDA_WARN_ELEM_MAX);
        return;
    }
    int idx = -1;
    const char *prop = NULL;
    if (strncmp(key, "elem.", 5) == 0) {
        prop = strchr(key + 5, '.');
        if (prop) {
            idx = atoi(key + 5);
            prop++;
        }
    } else if (strncmp(key, "layout.", 7) == 0) {
        prop = strchr(key + 7, '.');
        if (prop) {
            idx = atoi(key + 7);
            prop++;
        }
    }
    if (idx < 0 || idx >= TDA_WARN_ELEM_MAX || !prop) {
        return;
    }
    if (idx >= m->elem_count) {
        m->elem_count = idx + 1;
    }
    WarnElem *e = &m->elems[idx];
    if (strcmp(prop, "type") == 0) {
        e->type = config_elem_type_from_name(value);
    } else if (strcmp(prop, "field") == 0 || strcmp(prop, "fld") == 0) {
        int f = config_field_from_key(value);
        if (f >= 0) {
            e->fld = f;
        }
    } else if (strcmp(prop, "show") == 0) {
        e->show = parse_bool(value);
    } else if (strcmp(prop, "x") == 0) {
        e->x = atoi(value);
    } else if (strcmp(prop, "y") == 0) {
        e->y = atoi(value);
    } else if (strcmp(prop, "w") == 0) {
        e->w = atoi(value);
    } else if (strcmp(prop, "h") == 0) {
        e->h = atoi(value);
    } else if (strcmp(prop, "px") == 0 || strcmp(prop, "size") == 0) {
        e->px = atoi(value);
    } else if (strcmp(prop, "align") == 0) {
        if (strcasecmp(value, "center") == 0 || strcmp(value, "1") == 0) {
            e->align = WARN_ALIGN_CENTER;
        } else if (strcasecmp(value, "right") == 0 || strcmp(value, "2") == 0) {
            e->align = WARN_ALIGN_RIGHT;
        } else {
            e->align = WARN_ALIGN_LEFT;
        }
    } else if (strcmp(prop, "color") == 0) {
        unsigned c;
        if (config_color_from_hex(value, &c) == 0) {
            e->color = c;
        }
    } else if (strcmp(prop, "gap") == 0 || strcmp(prop, "spacing") == 0) {
        e->gap = atoi(value);
    } else if (strcmp(prop, "wrap") == 0) {
        e->wrap = parse_bool(value);
    } else if (strcmp(prop, "zh") == 0 || strcmp(prop, "text_zh") == 0) {
        mode_text_set(e->zh, sizeof(e->zh), value);
    } else if (strcmp(prop, "en") == 0 || strcmp(prop, "text_en") == 0) {
        mode_text_set(e->en, sizeof(e->en), value);
    }
    elem_clamp(e);
}

int config_load(Config *cfg, const char *path)
{
    size_t len = 0;
    char *data = read_file(path, &len, 256 * 1024);
    if (!data) {
        return -1;
    }
    char keep_dir[512], keep_config[600], keep_log[600], keep_logo[600], keep_logodir[600];
    int keep_ram = cfg->ram_mode;
    snprintf(keep_dir, sizeof(keep_dir), "%s", cfg->data_dir);
    snprintf(keep_config, sizeof(keep_config), "%s", cfg->config_path);
    snprintf(keep_log, sizeof(keep_log), "%s", cfg->log_path);
    snprintf(keep_logo, sizeof(keep_logo), "%s", cfg->logo_path);
    snprintf(keep_logodir, sizeof(keep_logodir), "%s", cfg->logo_dir);
    config_defaults(cfg);
    snprintf(cfg->data_dir, sizeof(cfg->data_dir), "%s", keep_dir);
    snprintf(cfg->config_path, sizeof(cfg->config_path), "%s", keep_config);
    snprintf(cfg->log_path, sizeof(cfg->log_path), "%s", keep_log);
    snprintf(cfg->logo_path, sizeof(cfg->logo_path), "%s", keep_logo);
    snprintf(cfg->logo_dir, sizeof(cfg->logo_dir), "%s", keep_logodir);
    cfg->ram_mode = keep_ram;

    enum {
        SEC_NONE, SEC_DEVICE, SEC_DISPLAY, SEC_SECURITY, SEC_APPEAR,
        SEC_WARNING, SEC_MODE_DISABLED, SEC_MODE_COMPLIANCE, SEC_MODE_CUSTOM,
        SEC_LAYOUT
    } sec = SEC_NONE;
    int bad = 0;
    int saw_warning_mode = 0;
    int legacy_gb = 0;
    char *save = NULL;
    for (char *line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == ' ' || line[l - 1] == '\t')) {
            line[--l] = '\0';
        }
        char *p = line;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0' || *p == '#' || *p == ';') {
            continue;
        }
        if (*p == '[') {
            char *end = strchr(p, ']');
            if (end) {
                *end = '\0';
                if (strcmp(p + 1, "device") == 0) sec = SEC_DEVICE;
                else if (strcmp(p + 1, "display") == 0) sec = SEC_DISPLAY;
                else if (strcmp(p + 1, "security") == 0) sec = SEC_SECURITY;
                else if (strcmp(p + 1, "appearance") == 0) sec = SEC_APPEAR;
                else if (strcmp(p + 1, "warning") == 0) sec = SEC_WARNING;
                else if (strcmp(p + 1, "mode_disabled") == 0) sec = SEC_MODE_DISABLED;
                else if (strcmp(p + 1, "mode_compliance") == 0) sec = SEC_MODE_COMPLIANCE;
                else if (strcmp(p + 1, "mode_custom") == 0) sec = SEC_MODE_CUSTOM;
                else if (strcmp(p + 1, "layout") == 0) sec = SEC_LAYOUT;
                else sec = SEC_NONE;
            }
            continue;
        }
        char *eq = strchr(p, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        char *key = xstrdup(p);
        char *k = key + strlen(key);
        while (k > key && (k[-1] == ' ' || k[-1] == '\t')) {
            *--k = '\0';
        }
        char *value = trim_dup(eq + 1, strlen(eq + 1));
        int fld = config_field_from_key(key);
        if (fld >= 0 && (sec == SEC_DEVICE || sec == SEC_NONE)) {
            set_field(cfg, fld, value);
        } else if (fld >= 0 && sec == SEC_DISPLAY) {
            cfg->show[fld] = parse_bool(value);
        } else if (sec == SEC_SECURITY && strcmp(key, "shortcut") == 0) {
            if (config_shortcut_from_name(value) > 0) {
                snprintf(cfg->shortcut, sizeof(cfg->shortcut), "%s", value);
            } else {
                bad = 1;
            }
        } else if (sec == SEC_SECURITY && strcmp(key, "poweroff_shortcut") == 0) {
            if (config_shortcut_from_name(value) > 0) {
                snprintf(cfg->poweroff_shortcut, sizeof(cfg->poweroff_shortcut),
                         "%s", value);
            } else {
                bad = 1;
            }
        } else if (sec == SEC_SECURITY && strcmp(key, "reboot_shortcut") == 0) {
            if (config_shortcut_from_name(value) > 0) {
                snprintf(cfg->reboot_shortcut, sizeof(cfg->reboot_shortcut),
                         "%s", value);
            } else {
                bad = 1;
            }
        } else if (sec == SEC_SECURITY && strcmp(key, "timeout") == 0) {
            int v = atoi(value);
            cfg->timeout_sec = v < 30 ? 30 : (v > 3600 ? 3600 : v);
        } else if (sec == SEC_SECURITY && strcmp(key, "max_fails") == 0) {
            int v = atoi(value);
            cfg->max_fails = v < 3 ? 3 : (v > 10 ? 10 : v);
        } else if (sec == SEC_SECURITY && strcmp(key, "lock_seconds") == 0) {
            int v = atoi(value);
            cfg->lock_sec = v < 10 ? 10 : (v > 600 ? 600 : v);
        } else if (sec == SEC_SECURITY && strcmp(key, "pw_salt") == 0) {
            if (strlen(value) == 32 && utf8_valid(value)) {
                snprintf(cfg->pw_salt, sizeof(cfg->pw_salt), "%s", value);
            } else {
                bad = 1;
            }
        } else if (sec == SEC_SECURITY && strcmp(key, "pw_hash") == 0) {
            if (strlen(value) == 64 && utf8_valid(value)) {
                snprintf(cfg->pw_hash, sizeof(cfg->pw_hash), "%s", value);
            } else {
                bad = 1;
            }
        } else if (sec == SEC_SECURITY && strcmp(key, "pw_iter") == 0) {
            int v = atoi(value);
            if (v >= 10000 && v <= 1000000) {
                cfg->pw_iter = v;
            } else {
                bad = 1;
            }
        } else if (sec == SEC_WARNING && strcmp(key, "mode") == 0) {
            saw_warning_mode = 1;
            if (strcasecmp(value, "compliance") == 0 || strcmp(value, "gb") == 0 ||
                strcmp(value, "1") == 0) {
                cfg->warning_mode = WARN_MODE_COMPLIANCE;
            } else if (strcasecmp(value, "custom") == 0 || strcmp(value, "2") == 0) {
                cfg->warning_mode = WARN_MODE_CUSTOM;
            } else if (strcasecmp(value, "disabled") == 0 ||
                       strcasecmp(value, "logo") == 0 || strcmp(value, "0") == 0) {
                cfg->warning_mode = WARN_MODE_DISABLED;
            } else {
                cfg->warning_mode = WARN_MODE_DISABLED;
                bad = 1;
            }
        } else if (sec == SEC_APPEAR && strcmp(key, "logo") == 0) {
            if (strchr(value, '/') || strchr(value, '\\')) {
                bad = 1;
            } else {
                snprintf(cfg->mode[0].logo, sizeof(cfg->mode[0].logo), "%s", value);
            }
        } else if (sec == SEC_APPEAR && strcmp(key, "logo_builtin") == 0) {
            if (strcasecmp(value, "gb") == 0 || strcmp(value, "GB.png") == 0 ||
                strcmp(value, "1") == 0) {
                cfg->mode[0].logo_builtin = 1;
                legacy_gb = 1;
            } else if (strcasecmp(value, "login") == 0 ||
                       strcmp(value, "Login.png") == 0 || strcmp(value, "2") == 0) {
                cfg->mode[0].logo_builtin = 2;
            } else if (strcasecmp(value, "logo") == 0 ||
                       strcmp(value, "Logo.png") == 0 || strcmp(value, "0") == 0 ||
                       value[0] == '\0') {
                cfg->mode[0].logo_builtin = 0;
            } else {
                bad = 1;
            }
        } else if (sec == SEC_MODE_DISABLED) {
            apply_mode_key(&cfg->mode[WARN_MODE_DISABLED], key, value);
        } else if (sec == SEC_MODE_COMPLIANCE) {
            apply_mode_key(&cfg->mode[WARN_MODE_COMPLIANCE], key, value);
        } else if (sec == SEC_MODE_CUSTOM) {
            apply_mode_key(&cfg->mode[WARN_MODE_CUSTOM], key, value);
        } else if (sec == SEC_LAYOUT) {
            apply_layout_key(cfg, key, value);
        } else if (strcmp(key, "version") != 0) {
            /* Unknown keys remain forward compatible. */
        }
        free(key);
        free(value);
    }
    free(data);
    if (bad) {
        return -1;
    }
    if (!saw_warning_mode && legacy_gb) {
        cfg->warning_mode = WARN_MODE_COMPLIANCE;
    }
    if (cfg->warning_mode < 0 || cfg->warning_mode >= WARN_MODE_COUNT) {
        cfg->warning_mode = WARN_MODE_DISABLED;
    }
    for (int m = 0; m < WARN_MODE_COUNT; m++) {
        config_warnmode_normalize(&cfg->mode[m], m);
    }
    /* Older configs predate the warning-page shortcuts.  Keep a value chosen
       by the administrator for the admin key and move the new actions to the
       first free function key instead of rejecting the whole config. */
    config_shortcuts_sanitize(cfg);
    uint8_t salt[16], hash[32];
    if (hex_decode(cfg->pw_salt, salt, 16) < 0 ||
        hex_decode(cfg->pw_hash, hash, 32) < 0) {
        return -1;
    }
    return 0;
}

static void append_kv(Str *out, const char *key, const char *value)
{
    str_append_cstr(out, key);
    str_append_cstr(out, "=");
    str_append_cstr(out, value ? value : "");
    str_append_cstr(out, "\n");
}

static void append_kvi(Str *out, const char *key, int value)
{
    char b[64];
    snprintf(b, sizeof(b), "%d", value);
    append_kv(out, key, b);
}

static void append_mode_body(Str *out, const WarnMode *m)
{
    append_kv(out, "logo", m->logo);
    append_kv(out, "logo_builtin",
              m->logo_builtin == 1 ? "gb" : (m->logo_builtin == 2 ? "login" : "logo"));
    append_kv(out, "title_zh", m->title_zh);
    append_kv(out, "title_en", m->title_en);
    append_kv(out, "footer_zh", m->footer_zh);
    append_kv(out, "footer_en", m->footer_en);
    append_kv(out, "hint_zh", m->hint_zh);
    append_kv(out, "hint_en", m->hint_en);
    append_kv(out, "sysname", m->sysname);
    append_kv(out, "decl_zh", m->decl_zh);
    append_kv(out, "decl_en", m->decl_en);
    append_kv(out, "empty_zh", m->empty_zh);
    append_kv(out, "empty_en", m->empty_en);
    append_kvi(out, "show_title", m->show_title ? 1 : 0);
    append_kvi(out, "show_subtitle", m->show_subtitle ? 1 : 0);
    append_kvi(out, "show_footer", m->show_footer ? 1 : 0);
    append_kvi(out, "show_hint", m->show_hint ? 1 : 0);
    append_kvi(out, "show_sysname", m->show_sysname ? 1 : 0);
    for (int f = 0; f < FLD_COUNT; f++) {
        char key[64];
        snprintf(key, sizeof(key), "label_%s_zh", FIELD_KEYS[f]);
        append_kv(out, key, m->label_zh[f]);
        snprintf(key, sizeof(key), "label_%s_en", FIELD_KEYS[f]);
        append_kv(out, key, m->label_en[f]);
    }
}

static void append_layout_body(Str *out, const Config *cfg)
{
    const WarnMode *m = &cfg->mode[WARN_MODE_CUSTOM];
    append_kvi(out, "count", m->elem_count);
    for (int i = 0; i < m->elem_count; i++) {
        const WarnElem *e = &m->elems[i];
        char color[16];
        char key[64];
        config_color_to_hex(e->color, color, sizeof(color));
        snprintf(key, sizeof(key), "elem.%d.type", i);
        append_kv(out, key, config_elem_type_name(e->type));
        snprintf(key, sizeof(key), "elem.%d.field", i);
        append_kv(out, key, config_field_key(e->fld));
        snprintf(key, sizeof(key), "elem.%d.show", i);
        append_kvi(out, key, e->show ? 1 : 0);
        snprintf(key, sizeof(key), "elem.%d.x", i);
        append_kvi(out, key, e->x);
        snprintf(key, sizeof(key), "elem.%d.y", i);
        append_kvi(out, key, e->y);
        snprintf(key, sizeof(key), "elem.%d.w", i);
        append_kvi(out, key, e->w);
        snprintf(key, sizeof(key), "elem.%d.h", i);
        append_kvi(out, key, e->h);
        snprintf(key, sizeof(key), "elem.%d.px", i);
        append_kvi(out, key, e->px);
        snprintf(key, sizeof(key), "elem.%d.align", i);
        append_kv(out, key, e->align == WARN_ALIGN_CENTER ? "center"
                          : (e->align == WARN_ALIGN_RIGHT ? "right" : "left"));
        snprintf(key, sizeof(key), "elem.%d.color", i);
        append_kv(out, key, color);
        snprintf(key, sizeof(key), "elem.%d.gap", i);
        append_kvi(out, key, e->gap);
        snprintf(key, sizeof(key), "elem.%d.wrap", i);
        append_kvi(out, key, e->wrap ? 1 : 0);
        snprintf(key, sizeof(key), "elem.%d.zh", i);
        append_kv(out, key, e->zh);
        snprintf(key, sizeof(key), "elem.%d.en", i);
        append_kv(out, key, e->en);
    }
}

int config_save(Config *cfg)
{
    if (!cfg->config_path[0]) {
        return -1;
    }
    Str out;
    str_init(&out);
    str_append_cstr(&out,
        "# TDA disabled-device configuration\n"
        "# UTF-8 text file. Edit through the administration UI.\n"
        "version=1\n\n[device]\n");
    for (int i = 0; i < FLD_COUNT; i++) {
        str_append_cstr(&out, config_field_key(i));
        str_append_cstr(&out, "=");
        str_append_cstr(&out, cfg->field[i] ? cfg->field[i] : "");
        str_append_cstr(&out, "\n");
    }
    str_append_cstr(&out, "\n[display]\n");
    for (int i = 0; i < FLD_COUNT; i++) {
        char b[64];
        snprintf(b, sizeof(b), "%s=%d\n", config_field_key(i), cfg->show[i] ? 1 : 0);
        str_append_cstr(&out, b);
    }
    char b[512];
    str_append_cstr(&out, "\n[security]\n");
    snprintf(b, sizeof(b), "shortcut=%s\npoweroff_shortcut=%s\nreboot_shortcut=%s\n"
             "timeout=%d\nmax_fails=%d\nlock_seconds=%d\n"
             "pw_salt=%s\npw_hash=%s\npw_iter=%d\n",
             cfg->shortcut, cfg->poweroff_shortcut, cfg->reboot_shortcut,
             cfg->timeout_sec, cfg->max_fails, cfg->lock_sec,
             cfg->pw_salt, cfg->pw_hash, cfg->pw_iter);
    str_append_cstr(&out, b);
    str_append_cstr(&out, "\n[warning]\nmode=");
    str_append_cstr(&out, config_warnmode_slug(cfg->warning_mode));
    str_append_cstr(&out, "\n\n[appearance]\nlogo=");
    str_append_cstr(&out, cfg->mode[WARN_MODE_DISABLED].logo);
    str_append_cstr(&out, "\nlogo_builtin=");
    int lb = cfg->mode[WARN_MODE_DISABLED].logo_builtin;
    str_append_cstr(&out, lb == 1 ? "gb" : (lb == 2 ? "login" : "logo"));
    str_append_cstr(&out, "\n");
    for (int m = 0; m < WARN_MODE_COUNT; m++) {
        char hdr[64];
        snprintf(hdr, sizeof(hdr), "\n[mode_%s]\n", config_warnmode_slug(m));
        str_append_cstr(&out, hdr);
        append_mode_body(&out, &cfg->mode[m]);
    }
    str_append_cstr(&out, "\n[layout]\n");
    append_layout_body(&out, cfg);
    int rc = write_file_atomic(cfg->config_path, out.s, out.len);
    if (rc == 0) {
        /* Read-back verification: a truncated or unreadable write is treated
           as a failed save so the UI can keep the dirty state and warn. */
        size_t n = 0;
        char *check = read_file(cfg->config_path, &n, 256 * 1024);
        if (!check || n != out.len || memcmp(check, out.s, n) != 0) {
            rc = -1;
        }
        free(check);
        if (rc == 0) {
            sync();
        }
    }
    str_free(&out);
    return rc;
}

int config_export_custom(const Config *cfg, const char *path)
{
    Str out;
    str_init(&out);
    str_append_cstr(&out,
        "# TDA-OS custom warning layout export\n"
        "# Import through Display modes -> custom layout editor.\n"
        "[mode_custom]\n");
    append_mode_body(&out, &cfg->mode[WARN_MODE_CUSTOM]);
    str_append_cstr(&out, "\n[layout]\n");
    append_layout_body(&out, cfg);
    int rc = write_file_atomic(path, out.s, out.len);
    str_free(&out);
    if (rc == 0) {
        sync();
    }
    return rc;
}

int config_import_custom(Config *cfg, const char *path)
{
    size_t len = 0;
    char *data = read_file(path, &len, 256 * 1024);
    if (!data) {
        return -1;
    }
    WarnMode imported;
    config_warnmode_defaults(&imported, WARN_MODE_CUSTOM);
    /* Start from the built-in custom layout, then apply only the exported
       custom-mode and layout sections. */
    WarnMode save_mode = cfg->mode[WARN_MODE_CUSTOM];
    cfg->mode[WARN_MODE_CUSTOM] = imported;

    enum { SEC_NONE, SEC_MODE, SEC_LAYOUT } sec = SEC_NONE;
    int used = 0;
    char *save = NULL;
    for (char *line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == ' ' || line[l - 1] == '\t')) {
            line[--l] = '\0';
        }
        char *p = line;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0' || *p == '#' || *p == ';') {
            continue;
        }
        if (*p == '[') {
            char *end = strchr(p, ']');
            if (end) {
                *end = '\0';
                if (strcmp(p + 1, "mode_custom") == 0) sec = SEC_MODE;
                else if (strcmp(p + 1, "layout") == 0) sec = SEC_LAYOUT;
                else sec = SEC_NONE;
            }
            continue;
        }
        char *eq = strchr(p, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        char *key = xstrdup(p);
        char *k = key + strlen(key);
        while (k > key && (k[-1] == ' ' || k[-1] == '\t')) {
            *--k = '\0';
        }
        char *value = trim_dup(eq + 1, strlen(eq + 1));
        if (sec == SEC_MODE) {
            apply_mode_key(&cfg->mode[WARN_MODE_CUSTOM], key, value);
            used = 1;
        } else if (sec == SEC_LAYOUT) {
            apply_layout_key(cfg, key, value);
            used = 1;
        }
        free(key);
        free(value);
    }
    free(data);
    if (!used) {
        cfg->mode[WARN_MODE_CUSTOM] = save_mode;
        return -1;
    }
    config_warnmode_normalize(&cfg->mode[WARN_MODE_CUSTOM], WARN_MODE_CUSTOM);
    return 0;
}

int config_validate(const Config *cfg, int *bad_field, char *err, size_t errn)
{
    int admin = config_shortcut_from_name(cfg->shortcut);
    int poweroff = config_shortcut_from_name(cfg->poweroff_shortcut);
    int reboot = config_shortcut_from_name(cfg->reboot_shortcut);
    if (admin < 1 || poweroff < 1 || reboot < 1) {
        if (err && errn) {
            snprintf(err, errn, "快捷键必须为 F1–F12 / Shortcuts must be F1–F12");
        }
        return -1;
    }
    if (admin == poweroff || admin == reboot || poweroff == reboot) {
        if (err && errn) {
            snprintf(err, errn,
                     "管理、关机、重启快捷键不能重复 / Shortcut keys must be distinct");
        }
        return -1;
    }
    for (int i = 0; i < FLD_COUNT; i++) {
        const char *v = cfg->field[i] ? cfg->field[i] : "";
        if (config_field_required(i) && is_blank_utf8(v)) {
            if (bad_field) {
                *bad_field = i;
            }
            if (err && errn) {
                snprintf(err, errn, "%s 为必填项 / %s is required",
                         config_field_label_zh(i), config_field_label_en(i));
            }
            return -1;
        }
        if (utf8_strlen(v) > (size_t)config_field_maxlen(i)) {
            if (bad_field) {
                *bad_field = i;
            }
            if (err && errn) {
                snprintf(err, errn, "%s 超过长度限制 / Length limit exceeded",
                         config_field_label_zh(i));
            }
            return -1;
        }
        if (!utf8_valid(v)) {
            if (bad_field) {
                *bad_field = i;
            }
            if (err && errn) {
                snprintf(err, errn, "%s 包含无效字符 / Invalid characters",
                         config_field_label_zh(i));
            }
            return -1;
        }
    }
    if (cfg->warning_mode < 0 || cfg->warning_mode >= WARN_MODE_COUNT) {
        if (err && errn) {
            snprintf(err, errn, "显示模式无效 / Invalid display mode");
        }
        return -1;
    }
    for (int m = 0; m < WARN_MODE_COUNT; m++) {
        const WarnMode *wm = &cfg->mode[m];
        const char *texts[] = {
            wm->logo, wm->title_zh, wm->title_en, wm->footer_zh, wm->footer_en,
            wm->hint_zh, wm->hint_en, wm->sysname, wm->decl_zh, wm->decl_en,
            wm->empty_zh, wm->empty_en
        };
        for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++) {
            if (!utf8_valid(texts[i])) {
                if (err && errn) {
                    snprintf(err, errn,
                             "%s 包含无效字符 / Invalid characters in mode text",
                             config_warnmode_name_zh(m));
                }
                return -1;
            }
        }
        for (int f = 0; f < FLD_COUNT; f++) {
            if (!utf8_valid(wm->label_zh[f]) || !utf8_valid(wm->label_en[f])) {
                if (err && errn) {
                    snprintf(err, errn, "%s 字段标签无效 / Invalid field label",
                             config_warnmode_name_zh(m));
                }
                return -1;
            }
        }
        if (wm->elem_count < 0 || wm->elem_count > TDA_WARN_ELEM_MAX) {
            if (err && errn) {
                snprintf(err, errn, "自定义布局元素数量无效 / Invalid element count");
            }
            return -1;
        }
    }
    return 0;
}

int config_password_verify(const Config *cfg, const char *password)
{
    uint8_t salt[16], want[32], got[32];
    if (hex_decode(cfg->pw_salt, salt, sizeof(salt)) < 0 ||
        hex_decode(cfg->pw_hash, want, sizeof(want)) < 0) {
        return 0;
    }
    pbkdf2_sha256(password, salt, sizeof(salt), cfg->pw_iter, got);
    uint8_t diff = 0;
    for (size_t i = 0; i < sizeof(want); i++) {
        diff |= (uint8_t)(want[i] ^ got[i]);
    }
    return diff == 0;
}

void config_password_set(Config *cfg, const char *password)
{
    uint8_t salt[16], hash[32];
    random_bytes(salt, sizeof(salt));
    pbkdf2_sha256(password, salt, sizeof(salt), cfg->pw_iter, hash);
    hex_encode(salt, sizeof(salt), cfg->pw_salt);
    hex_encode(hash, sizeof(hash), cfg->pw_hash);
}

int config_is_default_password(const Config *cfg)
{
    return config_password_verify(cfg, "cesi@1234");
}

int config_field_from_key(const char *key)
{
    for (int i = 0; i < FLD_COUNT; i++) {
        if (strcmp(key, FIELD_KEYS[i]) == 0) {
            return i;
        }
    }
    return -1;
}

const char *config_field_key(int fld)
{
    return (fld >= 0 && fld < FLD_COUNT) ? FIELD_KEYS[fld] : "";
}

const char *config_field_label_zh(int fld)
{
    return (fld >= 0 && fld < FLD_COUNT) ? FIELD_ZH[fld] : "";
}

const char *config_field_label_en(int fld)
{
    return (fld >= 0 && fld < FLD_COUNT) ? FIELD_EN[fld] : "";
}

int config_field_required(int fld)
{
    return fld >= 0 && fld <= FLD_CLASS;
}

int config_field_maxlen(int fld)
{
    return fld == FLD_NOTE ? TDA_MAX_NOTE_CHARS : TDA_MAX_FIELD_CHARS;
}

int config_shortcut_from_name(const char *name)
{
    if (!name || (name[0] != 'F' && name[0] != 'f')) {
        return -1;
    }
    char *end = NULL;
    long v = strtol(name + 1, &end, 10);
    if (!end || *end || v < 1 || v > 12) {
        return -1;
    }
    return (int)v;
}

const char *config_shortcut_name(int index)
{
    static const char *const names[13] = {
        "", "F1", "F2", "F3", "F4", "F5", "F6",
        "F7", "F8", "F9", "F10", "F11", "F12"
    };
    if (index < 1 || index > 12) {
        return "F2";
    }
    return names[index];
}

static const char *shortcut_for_role(const Config *cfg, int role)
{
    if (role == TDA_SHORTCUT_POWEROFF) {
        return cfg->poweroff_shortcut;
    }
    if (role == TDA_SHORTCUT_REBOOT) {
        return cfg->reboot_shortcut;
    }
    return cfg->shortcut;
}

int config_shortcut_conflict(const Config *cfg, int role, int index)
{
    for (int r = 0; r <= TDA_SHORTCUT_REBOOT; r++) {
        if (r == role) {
            continue;
        }
        if (config_shortcut_from_name(shortcut_for_role(cfg, r)) == index) {
            return 1;
        }
    }
    return 0;
}

void config_shortcuts_sanitize(Config *cfg)
{
    int admin = config_shortcut_from_name(cfg->shortcut);
    int poweroff = config_shortcut_from_name(cfg->poweroff_shortcut);
    int reboot = config_shortcut_from_name(cfg->reboot_shortcut);
    if (admin < 1) {
        admin = 2;
    }
    if (poweroff < 1) {
        poweroff = 8;
    }
    if (reboot < 1) {
        reboot = 6;
    }
    if (poweroff == admin) {
        poweroff = 0;
    }
    if (reboot == admin || reboot == poweroff) {
        reboot = 0;
    }
    if (poweroff == 0) {
        poweroff = 8;
        while (poweroff == admin || poweroff == reboot) {
            poweroff = poweroff % 12 + 1;
        }
    }
    if (reboot == 0) {
        reboot = 6;
        while (reboot == admin || reboot == poweroff) {
            reboot = reboot % 12 + 1;
        }
    }
    snprintf(cfg->shortcut, sizeof(cfg->shortcut), "%s",
             config_shortcut_name(admin));
    snprintf(cfg->poweroff_shortcut, sizeof(cfg->poweroff_shortcut), "%s",
             config_shortcut_name(poweroff));
    snprintf(cfg->reboot_shortcut, sizeof(cfg->reboot_shortcut), "%s",
             config_shortcut_name(reboot));
}
