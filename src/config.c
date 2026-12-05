#define _GNU_SOURCE
#include "config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
    strncpy(cfg->pw_salt, TDA_DEFAULT_PW_SALT, sizeof(cfg->pw_salt) - 1);
    strncpy(cfg->pw_hash, TDA_DEFAULT_PW_HASH, sizeof(cfg->pw_hash) - 1);
    cfg->pw_iter = TDA_DEFAULT_PW_ITER;
    cfg->logo[0] = '\0';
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
    enum { SEC_NONE, SEC_DEVICE, SEC_DISPLAY, SEC_SECURITY, SEC_APPEAR } sec = SEC_NONE;
    int bad = 0;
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
        int handled = 1;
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
        } else if (sec == SEC_APPEAR && strcmp(key, "logo") == 0) {
            if (strchr(value, '/')) {
                bad = 1;
            } else {
                snprintf(cfg->logo, sizeof(cfg->logo), "%s", value);
            }
        } else if (sec == SEC_APPEAR && strcmp(key, "logo_builtin") == 0) {
            if (strcmp(value, "gb") == 0 || strcmp(value, "GB.png") == 0 ||
                strcmp(value, "1") == 0) {
                cfg->logo_builtin = 1;
            } else if (strcmp(value, "login") == 0 ||
                       strcmp(value, "Login.png") == 0 ||
                       strcmp(value, "2") == 0) {
                cfg->logo_builtin = 2;
            } else if (strcmp(value, "logo") == 0 || strcmp(value, "Logo.png") == 0 ||
                       strcmp(value, "0") == 0 || value[0] == '\0') {
                cfg->logo_builtin = 0;
            } else {
                bad = 1;
            }
        } else if (strcmp(key, "version") != 0) {
            handled = 0;
        }
        (void)handled;
        free(key);
        free(value);
    }
    free(data);
    if (bad) {
        return -1;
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
    str_append_cstr(&out, "\n[appearance]\nlogo=");
    str_append_cstr(&out, cfg->logo);
    str_append_cstr(&out, "\nlogo_builtin=");
    str_append_cstr(&out, cfg->logo_builtin == 1 ? "gb"
                           : cfg->logo_builtin == 2 ? "login" : "logo");
    str_append_cstr(&out, "\n");
    int rc = write_file_atomic(cfg->config_path, out.s, out.len);
    str_free(&out);
    if (rc == 0) {
        sync();
    }
    return rc;
}

int config_validate(const Config *cfg, int *bad_field, char *err, size_t errn)
{
    int admin = config_shortcut_from_name(cfg->shortcut);
    int poweroff = config_shortcut_from_name(cfg->poweroff_shortcut);
    int reboot = config_shortcut_from_name(cfg->reboot_shortcut);
    if (admin < 1 || poweroff < 1 || reboot < 1) {
        snprintf(err, errn, "快捷键必须为 F1–F12 / Shortcuts must be F1–F12");
        return -1;
    }
    if (admin == poweroff || admin == reboot || poweroff == reboot) {
        snprintf(err, errn,
                 "管理、关机、重启快捷键不能重复 / Shortcut keys must be distinct");
        return -1;
    }
    for (int i = 0; i < FLD_COUNT; i++) {
        const char *v = cfg->field[i] ? cfg->field[i] : "";
        if (config_field_required(i) && is_blank_utf8(v)) {
            if (bad_field) {
                *bad_field = i;
            }
            snprintf(err, errn, "%s 为必填项 / %s is required",
                     config_field_label_zh(i), config_field_label_en(i));
            return -1;
        }
        if (utf8_strlen(v) > (size_t)config_field_maxlen(i)) {
            if (bad_field) {
                *bad_field = i;
            }
            snprintf(err, errn, "%s 超过长度限制 / Length limit exceeded",
                     config_field_label_zh(i));
            return -1;
        }
        if (!utf8_valid(v)) {
            if (bad_field) {
                *bad_field = i;
            }
            snprintf(err, errn, "%s 包含无效字符 / Invalid characters",
                     config_field_label_zh(i));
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
