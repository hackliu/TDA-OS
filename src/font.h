#ifndef TDA_FONT_H
#define TDA_FONT_H

#include <stdint.h>

#include "gfx.h"

typedef struct Font Font;

int font_init(Font **out, const char *path);
void font_shutdown(Font *f);
int font_line_height(Font *f, int px);
int font_ascent(Font *f, int px);
int font_text_width(Font *f, const char *text, int px);
int font_char_width(Font *f, uint32_t cp, int px);
void font_draw(Gfx *g, Font *f, int x, int baseline, int px, uint32_t color,
               const char *text);
void font_draw_char(Gfx *g, Font *f, int x, int baseline, int px, uint32_t color,
                    uint32_t cp);

/* Split UTF-8 text into visual lines that fit max_width.  Returns the number
 * of lines allocated (<= max_lines).  Caller frees each line and the array. */
int font_wrap(Font *f, const char *text, int px, int max_width,
              char ***lines_out, int max_lines, const char *ellipsis);

#endif
