#ifndef TDA_UTIL_H
#define TDA_UTIL_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *s;
    size_t len;
    size_t cap;
} Str;

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t sz);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);

void str_init(Str *st);
void str_free(Str *st);
void str_clear(Str *st);
void str_append(Str *st, const char *s, size_t n);
void str_append_cstr(Str *st, const char *s);
void str_append_cp(Str *st, uint32_t cp);
char *str_take(Str *st);

/* Returns number of bytes consumed (1..4), or 0 on invalid sequence. */
int utf8_decode(const char *s, uint32_t *cp);
int utf8_encode(uint32_t cp, char out[4]);
size_t utf8_strlen(const char *s);
size_t utf8_prefix_bytes(const char *s, size_t max_chars);
int utf8_valid(const char *s);
int utf8_is_cjk(uint32_t cp);

void *read_file(const char *path, size_t *len_out, size_t max_len);
int write_file_atomic(const char *path, const void *data, size_t len);
int append_file(const char *path, const void *data, size_t len);
int ensure_dir(const char *path);
int path_exists(const char *path);
char *path_join(const char *a, const char *b);

uint64_t mono_ms(void);
void format_time_now(char *buf, size_t n);
void format_duration(char *buf, size_t n, uint64_t seconds);

void random_bytes(void *buf, size_t n);
int hex_decode(const char *hex, uint8_t *out, size_t out_len);
void hex_encode(const uint8_t *in, size_t in_len, char *out);

const char *base_name(const char *path);
int has_suffix_nocase(const char *s, const char *suffix);

#endif
