/* fonts.h
   Remi Attab (remi.attab@gmail.com), 30 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// fonts
// -----------------------------------------------------------------------------

enum font_face : uint8_t
{
    font_face_nil = 0,
    font_face_ui,
    font_face_ui_bold,
    font_face_ui_italic,
    font_face_mono,
    font_face_mono_bold,
    font_face_mono_italic,
    font_face_len,
};

enum font_mode : uint8_t
{
    font_mode_raster = 0, // Hinted FreeType bitmap snapped to physical pixels
    font_mode_sdf,        // FreeType FT_RENDER_MODE_SDF for scaled/rotated map text
};

struct font_spec
{
    enum font_face face;
    enum font_mode mode;
    uint16_t px; // Logical DIP height (draw scale for SDF)
};

static inline struct font_spec make_font(enum font_face face, uint16_t px)
{
    return (struct font_spec) { .face = face, .mode = font_mode_raster, .px = px };
}

static inline struct font_spec make_font_sdf(enum font_face face, uint16_t px)
{
    return (struct font_spec) { .face = face, .mode = font_mode_sdf, .px = px };
}

static inline bool font_spec_eq(struct font_spec a, struct font_spec b)
{
    return a.face == b.face && a.mode == b.mode && a.px == b.px;
}

struct font_metrics
{
    unit line_h;
    unit ascent;
    unit descent;
    unit space_w;
    unit mono_w;
};

struct font_metrics font_metrics(struct font_spec);
struct dim font_measure(struct font_spec, struct str);
unit font_cursor_x(struct font_spec, struct str, size_t byte_off);
size_t font_hit_test(struct font_spec, struct str, unit x);

// Headless / unit test hooks
void font_test_set_metrics(struct font_metrics);
void font_test_set_advance(uint32_t codepoint, unit advance);
void font_test_set_kerning(uint32_t left, uint32_t right, unit kern);
void font_test_clear_overrides(void);
