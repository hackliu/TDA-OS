#ifndef TDA_IME_H
#define TDA_IME_H

#include <stdint.h>

#define IME_PAGE_SIZE 9

typedef struct {
    char syllable[18];
    uint32_t *cps;
    int count;
} PyEntry;

typedef struct {
    PyEntry *entries;
    int count;
} PinyinTable;

typedef struct {
    PinyinTable table;
    int enabled;
    char comp[24];
    int comp_len;
    int split_at;
    uint32_t cands[1024];
    int ncand;
    int page;
} Ime;

int ime_load(Ime *ime, const char *path);
void ime_free(Ime *ime);
void ime_toggle(Ime *ime);
void ime_reset_composition(Ime *ime);
void ime_input_letter(Ime *ime, char ch);
void ime_backspace(Ime *ime);
void ime_page(Ime *ime, int direction);
uint32_t ime_pick(Ime *ime, int index);
int ime_visible(const Ime *ime);
int ime_split_at(const Ime *ime);
const char *ime_composition(const Ime *ime);
const char *ime_candidate(const Ime *ime, int index, char *buf, int buflen);

#endif
