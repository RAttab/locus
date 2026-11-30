/* color.h
   Rémi Attab (remi.attab@gmail.com), 22 Oct 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// rgba
// -----------------------------------------------------------------------------

struct rgba { uint8_t r, g, b, a; };
static inline struct rgba make_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return (struct rgba) { .r = r, .g = g, .b = b, .a = a };
}

static inline struct rgba rgba_nil(void)       { return make_rgba(0x00, 0x00, 0x00, 0x00); }
static inline struct rgba rgba_gray_a(uint8_t v, uint8_t a) { return make_rgba(v, v, v, a); }
static inline struct rgba rgba_gray(uint8_t v) { return rgba_gray_a(v, 0xFF); }
static inline struct rgba rgba_white(void )    { return rgba_gray(0xFF); }
static inline struct rgba rgba_black(void )    { return rgba_gray(0x00); }

static inline struct rgba rgba_red(void)       { return make_rgba(0xCC, 0x00, 0x00, 0xFF); }
static inline struct rgba rgba_green(void)     { return make_rgba(0x00, 0xCC, 0x00, 0xFF); }
static inline struct rgba rgba_blue(void)      { return make_rgba(0x00, 0x00, 0xCC, 0xFF); }
static inline struct rgba rgba_yellow(void)    { return make_rgba(0xCC, 0xCC, 0x00, 0xFF); }

static inline bool rgba_is_nil(struct rgba c)
{
    return !c.r && !c.g && !c.b && !c.a;
}

// -----------------------------------------------------------------------------
// hsv
// -----------------------------------------------------------------------------

struct hsv { float h, s, v; };

struct hsv hsv_from_rgb(struct rgba);
struct rgba hsv_to_rgb(struct hsv);
