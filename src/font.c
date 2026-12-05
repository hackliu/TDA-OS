#define _GNU_SOURCE
#include "font.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

#define CACHE_BUCKETS 16384
#define CACHE_MAX_GLYPHS 60000

typedef struct {
    uint32_t cp;
    int px;
    uint8_t *bm;
    int bw, bh, left, top, advance;
} Glyph;

struct Font {
    FT_Library lib;
    FT_Face face;
    Glyph *glyphs;
    int nglyphs, cap;
    int32_t *buckets;
};

static uint32_t glyph_hash(uint32_t cp, int px)
{
    return (cp * 2654435761u) ^ ((uint32_t)px * 40503u);
}

static Glyph *cache_find(Font *f, uint32_t cp, int px)
{
    uint32_t h = glyph_hash(cp, px) & (CACHE_BUCKETS - 1);
    for (int i = 0; i < CACHE_BUCKETS; i++) {
        int32_t idx = f->buckets[(h + (uint32_t)i) & (CACHE_BUCKETS - 1)];
        if (idx == 0) {
            return NULL;
        }
        Glyph *gl = &f->glyphs[idx - 1];
        if (gl->cp == cp && gl->px == px) {
            return gl;
        }
    }
    return NULL;
}

static void cache_reset(Font *f)
{
    for (int i = 0; i < f->nglyphs; i++) {
        free(f->glyphs[i].bm);
    }
    f->nglyphs = 0;
    memset(f->buckets, 0, CACHE_BUCKETS * sizeof(int32_t));
}

static Glyph *cache_add(Font *f, uint32_t cp, int px)
{
    if (f->nglyphs >= CACHE_MAX_GLYPHS) {
        cache_reset(f);
    }
    if (f->nglyphs == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 1024;
        f->glyphs = xrealloc(f->glyphs, (size_t)f->cap * sizeof(Glyph));
    }
    int idx = f->nglyphs++;
    Glyph *gl = &f->glyphs[idx];
    memset(gl, 0, sizeof(*gl));
    gl->cp = cp;
    gl->px = px;

    FT_Set_Pixel_Sizes(f->face, 0, (FT_UInt)px);
    FT_UInt gi = FT_Get_Char_Index(f->face, cp);
    if (gi == 0 && cp != '?') {
        gi = FT_Get_Char_Index(f->face, '?');
    }
    if (FT_Load_Glyph(f->face, gi, FT_LOAD_DEFAULT) == 0 &&
        FT_Render_Glyph(f->face->glyph, FT_RENDER_MODE_NORMAL) == 0) {
        FT_GlyphSlot slot = f->face->glyph;
        gl->advance = (int)(slot->advance.x >> 6);
        gl->left = slot->bitmap_left;
        gl->top = slot->bitmap_top;
        gl->bw = (int)slot->bitmap.width;
        gl->bh = (int)slot->bitmap.rows;
        if (gl->bw > 0 && gl->bh > 0) {
            size_t sz = (size_t)gl->bw * (size_t)gl->bh;
            gl->bm = xmalloc(sz);
            int pitch = slot->bitmap.pitch;
            for (int y = 0; y < gl->bh; y++) {
                const uint8_t *src = slot->bitmap.buffer + (size_t)y * pitch;
                memcpy(gl->bm + (size_t)y * gl->bw, src, (size_t)gl->bw);
            }
        }
    } else {
        gl->advance = px / 2;
    }
    uint32_t h = glyph_hash(cp, px) & (CACHE_BUCKETS - 1);
    for (int i = 0; i < CACHE_BUCKETS; i++) {
        uint32_t slot = (h + (uint32_t)i) & (CACHE_BUCKETS - 1);
        if (f->buckets[slot] == 0) {
            f->buckets[slot] = idx + 1;
            break;
        }
    }
    return gl;
}

static Glyph *get_glyph(Font *f, uint32_t cp, int px)
{
    Glyph *gl = cache_find(f, cp, px);
    if (gl) {
        return gl;
    }
    return cache_add(f, cp, px);
}

int font_init(Font **out, const char *path)
{
    Font *f = xcalloc(1, sizeof(*f));
    if (FT_Init_FreeType(&f->lib) != 0) {
        free(f);
        return -1;
    }
    if (FT_New_Face(f->lib, path, 0, &f->face) != 0) {
        FT_Done_FreeType(f->lib);
        free(f);
        return -1;
    }
    FT_Select_Charmap(f->face, FT_ENCODING_UNICODE);
    f->buckets = xcalloc(CACHE_BUCKETS, sizeof(int32_t));
    *out = f;
    return 0;
}

void font_shutdown(Font *f)
{
    if (!f) {
        return;
    }
    cache_reset(f);
    free(f->glyphs);
    free(f->buckets);
    FT_Done_Face(f->face);
    FT_Done_FreeType(f->lib);
    free(f);
}

int font_line_height(Font *f, int px)
{
    FT_Set_Pixel_Sizes(f->face, 0, (FT_UInt)px);
    int h = (int)(f->face->size->metrics.height >> 6);
    if (h <= 0) {
        h = (int)(px * 1.35f);
    }
    return h;
}

int font_ascent(Font *f, int px)
{
    FT_Set_Pixel_Sizes(f->face, 0, (FT_UInt)px);
    return (int)(f->face->size->metrics.ascender >> 6);
}

int font_char_width(Font *f, uint32_t cp, int px)
{
    return get_glyph(f, cp, px)->advance;
}

int font_text_width(Font *f, const char *text, int px)
{
    int w = 0;
    uint32_t cp;
    while (*text) {
        int n = utf8_decode(text, &cp);
        if (n <= 0) {
            text++;
            continue;
        }
        w += get_glyph(f, cp, px)->advance;
        text += n;
    }
    return w;
}

void font_draw_char(Gfx *g, Font *f, int x, int baseline, int px, uint32_t color,
                    uint32_t cp)
{
    Glyph *gl = get_glyph(f, cp, px);
    if (gl->bw > 0 && gl->bh > 0) {
        gfx_blit_mask(g, x + gl->left, baseline - gl->top, gl->bw, gl->bh,
                      gl->bm, gl->bw, color);
    }
}

void font_draw(Gfx *g, Font *f, int x, int baseline, int px, uint32_t color,
               const char *text)
{
    uint32_t cp;
    while (*text) {
        int n = utf8_decode(text, &cp);
        if (n <= 0) {
            text++;
            continue;
        }
        Glyph *gl = get_glyph(f, cp, px);
        if (gl->bw > 0 && gl->bh > 0) {
            gfx_blit_mask(g, x + gl->left, baseline - gl->top, gl->bw, gl->bh,
                          gl->bm, gl->bw, color);
        }
        x += gl->advance;
        text += n;
    }
}

static const char *prev_cp(const char *s, const char *start)
{
    if (s <= start) {
        return s;
    }
    s--;
    while (s > start && ((unsigned char)*s & 0xC0) == 0x80) {
        s--;
    }
    return s;
}

static int no_line_start(uint32_t cp)
{
    switch (cp) {
    case 0x3001: case 0x3002: case 0x3009: case 0x300B: case 0x300D:
    case 0x300F: case 0x3011: case 0x3015: case 0x3017: case 0x3019:
    case 0x301B: case 0xFF01: case 0xFF09: case 0xFF0C: case 0xFF0E:
    case 0xFF1A: case 0xFF1B: case 0xFF1F: case 0xFF3D: case 0xFF5D:
    case 0x2026: case 0x00B7:
        return 1;
    default:
        return cp == ',' || cp == '.' || cp == '!' || cp == '?' ||
               cp == ';' || cp == ':' || cp == ')' || cp == ']' ||
               cp == '}' || cp == '%';
    }
}

static int no_line_end(uint32_t cp)
{
    switch (cp) {
    case 0x3008: case 0x300A: case 0x300C: case 0x300E: case 0x3010:
    case 0x3014: case 0x3016: case 0x3018: case 0x301A: case 0xFF08:
    case 0xFF3B: case 0xFF5B:
        return 1;
    default:
        return cp == '(' || cp == '[' || cp == '{';
    }
}

int font_wrap(Font *f, const char *text, int px, int max_width,
              char ***lines_out, int max_lines, const char *ellipsis)
{
    *lines_out = NULL;
    if (max_lines <= 0) {
        return 0;
    }
    char **lines = xcalloc((size_t)max_lines, sizeof(char *));
    int nlines = 0;
    const char *p = text;
    size_t total = strlen(text);
    const char *end = text + total;
    const char *ell = ellipsis ? ellipsis : "…";
    int ell_w = font_text_width(f, ell, px);

    while (p < end && nlines < max_lines) {
        while (*p == ' ' || *p == '\n') {
            p++;
        }
        if (p >= end) {
            break;
        }
        const char *line_start = p;
        const char *last_space = NULL;
        int width = 0;
        const char *q = p;
        int truncated = 0;
        while (q < end) {
            uint32_t cp;
            int n = utf8_decode(q, &cp);
            if (n <= 0) {
                n = 1;
                cp = '?';
            }
            if (cp == '\n') {
                break;
            }
            int w = get_glyph(f, cp, px)->advance;
            int limit = max_width;
            int last = (nlines == max_lines - 1);
            if (last) {
                limit = max_width - ell_w;
            }
            if (width + w > limit) {
                if (last) {
                    truncated = 1;
                }
                break;
            }
            width += w;
            if (cp == ' ') {
                last_space = q;
            }
            q += n;
        }
        int last = (nlines == max_lines - 1);
        if (q < end && !last) {
            if (last_space && last_space > line_start) {
                q = last_space;
                while (q < end && *q == ' ') {
                    q++;
                }
            }
        } else if (q < end && last) {
            truncated = 1;
            if (last_space && last_space > line_start) {
                q = last_space;
            }
        }
        /* Simple CJK line-breaking rules: do not start a line with closing
         * punctuation and do not end a line with an opening bracket. */
        if (q < end && !truncated) {
            uint32_t cp = 0;
            if (utf8_decode(q, &cp) > 0 && no_line_start(cp)) {
                const char *prev = prev_cp(q, line_start);
                if (prev > line_start) {
                    q = prev;
                }
            }
            const char *prev = prev_cp(q, line_start);
            if (prev > line_start && prev < q &&
                utf8_decode(prev, &cp) > 0 && no_line_end(cp)) {
                q = prev;
            }
        }
        if (q == line_start) {
            uint32_t cp = 0;
            int n = utf8_decode(q, &cp);
            q += n > 0 ? n : 1;
        }
        size_t len = (size_t)(q - line_start);
        while (len > 0 && (line_start[len - 1] == ' ' || line_start[len - 1] == '\n')) {
            len--;
        }
        Str line;
        str_init(&line);
        str_append(&line, line_start, len);
        if (truncated) {
            str_append_cstr(&line, ell);
        }
        lines[nlines++] = str_take(&line);
        p = q;
        if (truncated) {
            break;
        }
        if (p < end && *p == '\n') {
            p++;
        }
    }
    if (nlines == 0) {
        lines[0] = xstrdup("");
        nlines = 1;
    }
    *lines_out = lines;
    return nlines;
}
