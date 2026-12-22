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
static inline struct rgba rgba_alpha(struct rgba c, uint8_t a) { return make_rgba(c.r, c.g, c.b, a); }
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

static inline bool rgba_eq(struct rgba a, struct rgba b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static inline uint32_t rgba_pack(struct rgba c)
{
    return ((uint32_t) c.a << 24)
        | ((uint32_t) c.b << 16)
        | ((uint32_t) c.g << 8)
        | (uint32_t) c.r;
}

static inline struct rgba rgba_mul(struct rgba a, struct rgba b)
{
    return make_rgba(
            (uint8_t) (((uint32_t) a.r * b.r + 127U) / 255U),
            (uint8_t) (((uint32_t) a.g * b.g + 127U) / 255U),
            (uint8_t) (((uint32_t) a.b * b.b + 127U) / 255U),
            (uint8_t) (((uint32_t) a.a * b.a + 127U) / 255U));
}

void rgba_fmt_hex(struct rgba c, struct strbuf *out);
[[nodiscard]] bool rgba_parse_hex(struct str s, struct rgba *out);


// -----------------------------------------------------------------------------
// srgb
// -----------------------------------------------------------------------------

float srgb_u8_to_linear(uint8_t v);
uint8_t linear_to_srgb_u8(float v);

void rgba_to_linear_premul(struct rgba c, float out[4]);
struct rgba rgba_unpremul_srgb(const float linear_premul[4]);
struct rgba rgba_unpremul_srgb_u8(struct rgba srgb_premul);

// -----------------------------------------------------------------------------
// hsv
// -----------------------------------------------------------------------------

struct hsv { float h, s, v; };

struct hsv hsv_from_rgb(struct rgba);
struct rgba hsv_to_rgb(struct hsv);
