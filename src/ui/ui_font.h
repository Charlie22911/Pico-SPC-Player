#ifndef UI_FONT_H
#define UI_FONT_H

#include <stdint.h>

/* Project-original 5x7 uppercase bitmap glyphs. */
const uint8_t *ui_font_glyph(char character);
/* Read one display character and advance over any UTF-8 continuation bytes. */
char ui_font_next(const char **text);

#endif
