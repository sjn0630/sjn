#ifndef __BSP_FONT_H
#define __BSP_FONT_H

#include <stdint.h>

/* A glyph is stored row by row, top row first.
 * bytes_per_row bytes per row, MSB = leftmost pixel. */
typedef struct
{
    uint8_t        width;          /* glyph width in pixels  */
    uint8_t        height;         /* glyph height in pixels */
    uint8_t        bytes_per_row;  /* width / 8              */
    const char    *charset;        /* glyphs in table order  */
    const uint8_t *bitmap;         /* glyph data             */
} lcd_font_t;

extern const lcd_font_t font_8x16;
extern const lcd_font_t font_16x32;
extern const lcd_font_t font_24x40;

#endif /* __BSP_FONT_H */
