#ifndef TDA_CONFIG_H
#define TDA_CONFIG_H

#include <stddef.h>

enum {
    FLD_DEPT = 0,
    FLD_OWNER,
    FLD_ASSET,
    FLD_MODEL,
    FLD_CLASS,
    FLD_SERIAL,
    FLD_NOTE,
    FLD_COUNT
};

#define TDA_MAX_FIELD_CHARS 64
#define TDA_MAX_NOTE_CHARS 512
#define TDA_MAX_PASSWORD 64
#define TDA_MIN_PASSWORD 8

typedef struct {
    char *field[FLD_COUNT];
    int show[FLD_COUNT];
    char shortcut[8];
    char poweroff_shortcut[8];
    char reboot_shortcut[8];
    int timeout_sec;
    int max_fails;
    int lock_sec;
    char pw_salt[33];
    char pw_hash[65];
    int pw_iter;
    char logo[160];
    int logo_builtin; /* 0 = Logo.png, 1 = GB.png, 2 = Login.png */
    int ram_mode;
    char data_dir[512];
    char config_path[600];
    char log_path[600];
    char logo_path[600];
    char logo_dir[600];
} Config;

void config_defaults(Config *cfg);
void config_free(Config *cfg);
void config_set_datadir(Config *cfg, const char *dir, int persistent);
int config_load(Config *cfg, const char *path);
int config_save(Config *cfg);
int config_validate(const Config *cfg, int *bad_field, char *err, size_t errn);
int config_password_verify(const Config *cfg, const char *password);
void config_password_set(Config *cfg, const char *password);
int config_is_default_password(const Config *cfg);

const char *config_field_key(int fld);
const char *config_field_label_zh(int fld);
const char *config_field_label_en(int fld);
int config_field_required(int fld);
int config_field_maxlen(int fld);
int config_field_from_key(const char *key);
int config_shortcut_from_name(const char *name);
const char *config_shortcut_name(int index);

enum {
    TDA_SHORTCUT_ADMIN = 0,
    TDA_SHORTCUT_POWEROFF,
    TDA_SHORTCUT_REBOOT
};

/* 1 when index is already assigned to a shortcut other than `role`. */
int config_shortcut_conflict(const Config *cfg, int role, int index);
/* Keep admin/power-off/reboot shortcuts valid and mutually distinct. */
void config_shortcuts_sanitize(Config *cfg);

#endif
