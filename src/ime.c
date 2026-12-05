#define _GNU_SOURCE
#include "ime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

int ime_load(Ime *ime, const char *path)
{
    memset(ime, 0, sizeof(*ime));
    size_t len = 0;
    uint8_t *data = read_file(path, &len, 8 * 1024 * 1024);
    if (!data || len < 8 || memcmp(data, "PY01", 4) != 0) {
        free(data);
        return -1;
    }
    uint32_t count;
    memcpy(&count, data + 4, 4);
    if (count > 4000) {
        free(data);
        return -1;
    }
    size_t off = 8;
    PyEntry *entries = xcalloc(count, sizeof(PyEntry));
    int ok = 1;
    for (uint32_t i = 0; i < count && ok; i++) {
        if (off + 1 > len) {
            ok = 0;
            break;
        }
        uint8_t slen = data[off++];
        if (slen == 0 || slen > 16 || off + slen + 2 > len) {
            ok = 0;
            break;
        }
        memcpy(entries[i].syllable, data + off, slen);
        entries[i].syllable[slen] = '\0';
        off += slen;
        uint16_t n;
        memcpy(&n, data + off, 2);
        off += 2;
        if (off + (size_t)n * 4 > len) {
            ok = 0;
            break;
        }
        entries[i].count = n;
        entries[i].cps = xmalloc((size_t)n * sizeof(uint32_t));
        memcpy(entries[i].cps, data + off, (size_t)n * 4);
        off += (size_t)n * 4;
    }
    free(data);
    if (!ok) {
        for (uint32_t i = 0; i < count; i++) {
            free(entries[i].cps);
        }
        free(entries);
        return -1;
    }
    ime->table.entries = entries;
    ime->table.count = (int)count;
    ime->enabled = 0;
    return 0;
}

void ime_free(Ime *ime)
{
    for (int i = 0; i < ime->table.count; i++) {
        free(ime->table.entries[i].cps);
    }
    free(ime->table.entries);
    memset(ime, 0, sizeof(*ime));
}

void ime_toggle(Ime *ime)
{
    ime->enabled = !ime->enabled;
    ime_reset_composition(ime);
}

void ime_reset_composition(Ime *ime)
{
    ime->comp_len = 0;
    ime->comp[0] = '\0';
    ime->split_at = 0;
    ime->ncand = 0;
    ime->page = 0;
}

static PyEntry *find_entry(Ime *ime, const char *syl)
{
    int lo = 0, hi = ime->table.count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int cmp = strcmp(ime->table.entries[mid].syllable, syl);
        if (cmp == 0) {
            return &ime->table.entries[mid];
        }
        if (cmp < 0) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return NULL;
}

static void fill_candidates(Ime *ime, PyEntry *e)
{
    int n = e->count;
    if (n > (int)(sizeof(ime->cands) / sizeof(ime->cands[0]))) {
        n = (int)(sizeof(ime->cands) / sizeof(ime->cands[0]));
    }
    memcpy(ime->cands, e->cps, (size_t)n * sizeof(uint32_t));
    ime->ncand = n;
}

static void recompute(Ime *ime)
{
    ime->ncand = 0;
    ime->page = 0;
    ime->split_at = 0;
    if (ime->comp_len == 0) {
        return;
    }
    PyEntry *e = find_entry(ime, ime->comp);
    if (e) {
        fill_candidates(ime, e);
        return;
    }
    /* Progressive input: "xinxi" -> try the longest prefix that is a
     * complete syllable ("xin"), keeping "xi" as the next composition. */
    for (int cut = ime->comp_len - 1; cut >= 1; cut--) {
        char saved = ime->comp[cut];
        ime->comp[cut] = '\0';
        e = find_entry(ime, ime->comp);
        ime->comp[cut] = saved;
        if (e) {
            ime->split_at = cut;
            fill_candidates(ime, e);
            return;
        }
    }
}

void ime_input_letter(Ime *ime, char ch)
{
    if (ime->comp_len >= (int)sizeof(ime->comp) - 1) {
        return;
    }
    if (ch >= 'A' && ch <= 'Z') {
        ch = (char)(ch - 'A' + 'a');
    }
    if (ch < 'a' || ch > 'z') {
        return;
    }
    ime->comp[ime->comp_len++] = ch;
    ime->comp[ime->comp_len] = '\0';
    recompute(ime);
}

void ime_backspace(Ime *ime)
{
    if (ime->comp_len > 0) {
        ime->comp[--ime->comp_len] = '\0';
        recompute(ime);
    }
}

void ime_page(Ime *ime, int direction)
{
    int pages = (ime->ncand + IME_PAGE_SIZE - 1) / IME_PAGE_SIZE;
    if (pages <= 0) {
        return;
    }
    ime->page += direction;
    if (ime->page < 0) {
        ime->page = pages - 1;
    }
    if (ime->page >= pages) {
        ime->page = 0;
    }
}

uint32_t ime_pick(Ime *ime, int index)
{
    int idx = ime->page * IME_PAGE_SIZE + index;
    if (idx < 0 || idx >= ime->ncand) {
        return 0;
    }
    uint32_t cp = ime->cands[idx];
    if (ime->split_at > 0 && ime->split_at < ime->comp_len) {
        int rest = ime->comp_len - ime->split_at;
        memmove(ime->comp, ime->comp + ime->split_at, (size_t)rest + 1);
        ime->comp_len = rest;
        recompute(ime);
    } else {
        ime_reset_composition(ime);
    }
    return cp;
}

int ime_split_at(const Ime *ime)
{
    return ime->split_at;
}

int ime_visible(const Ime *ime)
{
    return ime->comp_len > 0;
}

const char *ime_composition(const Ime *ime)
{
    return ime->comp;
}

const char *ime_candidate(const Ime *ime, int index, char *buf, int buflen)
{
    int idx = ime->page * IME_PAGE_SIZE + index;
    if (idx < 0 || idx >= ime->ncand) {
        buf[0] = '\0';
        return buf;
    }
    uint32_t cp = ime->cands[idx];
    int n = utf8_encode(cp, buf);
    if (n <= 0) {
        buf[0] = '\0';
    } else {
        buf[n] = '\0';
    }
    (void)buflen;
    return buf;
}
