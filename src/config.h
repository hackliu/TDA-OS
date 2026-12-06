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

/* Warning-page display modes.  The selected mode and each mode's logo, text
   and (for the custom mode) element layout are stored independently. */
enum {
    WARN_MODE_DISABLED = 0,
    WARN_MODE_COMPLIANCE,
    WARN_MODE_CUSTOM,
    WARN_MODE_COUNT
};

#define TDA_WARN_ELEM_MAX 16
#define TDA_WARN_TEXT_MAX 512
#define TDA_WARN_TITLE_MAX 160
#define TDA_WARN_LABEL_MAX 64

enum {
    WARN_ELEM_LOGO = 0,
    WARN_ELEM_TITLE,
    WARN_ELEM_TEXT,
    WARN_ELEM_DECLARATION,
    WARN_ELEM_FIELD,
    WARN_ELEM_SHORTCUT,
    WARN_ELEM_SYSNAME,
    WARN_ELEM_TYPE_COUNT
};

enum {
    WARN_ALIGN_LEFT = 0,
    WARN_ALIGN_CENTER,
    WARN_ALIGN_RIGHT
};

typedef struct {
    int type;    /* WARN_ELEM_* */
    int fld;     /* FLD_* for WARN_ELEM_FIELD */
    int show;
    int x, y;    /* 1920x1080 design coordinates, top-left */
    int w, h;    /* element box */
    int px;      /* text size in design pixels */
    int align;   /* WARN_ALIGN_* */
    unsigned color; /* ARGB */
    int gap;     /* line spacing percentage, 100 = single line */
    int wrap;    /* wrap long text inside w */
    char zh[TDA_WARN_TEXT_MAX];
    char en[TDA_WARN_TEXT_MAX];
} WarnElem;

typedef struct {
    char logo[64];      /* custom logo file name under TDA-DATA, empty = built-in */
    int logo_builtin;   /* 0 = Logo.png, 1 = GB.png, 2 = Login.png */
    char title_zh[TDA_WARN_TITLE_MAX];
    char title_en[TDA_WARN_TITLE_MAX];
    char footer_zh[256];
    char footer_en[256];
    char hint_zh[128];
    char hint_en[128];
    char sysname[64];
    char decl_zh[TDA_WARN_TEXT_MAX];
    char decl_en[TDA_WARN_TEXT_MAX];
    char empty_zh[64];
    char empty_en[64];
    int show_title;
    int show_subtitle;
    int show_footer;
    int show_hint;
    int show_sysname;
    char label_zh[FLD_COUNT][TDA_WARN_LABEL_MAX];
    char label_en[FLD_COUNT][TDA_WARN_LABEL_MAX];
    WarnElem elems[TDA_WARN_ELEM_MAX];
    int elem_count;
} WarnMode;

typedef struct {
    char *field[FLD_COUNT];
    int show[FLD_COUNT];          /* field visibility of the disabled mode */
    char shortcut[8];
    char poweroff_shortcut[8];
    char reboot_shortcut[8];
    int timeout_sec;
    int max_fails;
    int lock_sec;
    char pw_salt[33];
    char pw_hash[65];
    int pw_iter;
    int warning_mode;             /* WARN_MODE_* */
    WarnMode mode[WARN_MODE_COUNT];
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

const char *config_warnmode_name_zh(int mode);
const char *config_warnmode_name_en(int mode);
const char *config_warnmode_slug(int mode);
void config_warnmode_defaults(WarnMode *m, int mode);
void config_warnmode_normalize(WarnMode *m, int mode);
int config_export_custom(const Config *cfg, const char *path);
int config_import_custom(Config *cfg, const char *path);

const char *config_elem_type_name(int type);
int config_elem_type_from_name(const char *name);
int config_color_from_hex(const char *s, unsigned *out);
void config_color_to_hex(unsigned color, char *out, size_t n);

#endif
