/* fonts.h
   Remi Attab (remi.attab@gmail.com), 30 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// face
// -----------------------------------------------------------------------------

enum font_face : uint16_t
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

enum font_face font_load_mem(const uint8_t *data, size_t len);
enum font_face font_load_file(const char *path);


// -----------------------------------------------------------------------------
// spec
// -----------------------------------------------------------------------------

enum font_mode : uint8_t
{
    font_mode_raster = 0, // Hinted FreeType bitmap snapped to physical pixels
    font_mode_sdf,        // FreeType FT_RENDER_MODE_SDF for scaled/rotated map text
};

enum font_align : uint8_t
{
    font_align_left = 0,
    font_align_center,
    font_align_right,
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


// -----------------------------------------------------------------------------
// metrics
// -----------------------------------------------------------------------------

struct font_metrics
{
    unit line_h;
    unit ascent;
    unit descent;
    unit space_w; // Natural word-spacing unit (' ') for typographic gaps
    unit mono_w;  // Tabular digit / 1ch width ('0') for fixed-capacity inputs, readouts, & scroll steps
};

struct font_metrics font_metrics(struct font_spec);
struct dim font_measure(struct font_spec, struct str);
struct pos font_cursor(struct font_spec, struct str, size_t byte_off);
struct pos font_cursor_aligned(
        struct font_spec, struct str, size_t byte_off, enum font_align);
size_t font_hit_test(struct font_spec, struct str, struct pos);
size_t font_hit_test_aligned(
        struct font_spec, struct str, struct pos, enum font_align);


// -----------------------------------------------------------------------------
// system fonts
// -----------------------------------------------------------------------------

struct font_family_info
{
    struct str name; // Valid until font_sys_set_dirs() or engine/fonts teardown
    size_t style_count;
    bool embedded;
};

struct font_style_info
{
    struct str name; // Valid until font_sys_set_dirs() or engine/fonts teardown
    struct str path; // Empty for embedded faces
    enum font_face face; // font_face_nil until lazily resolved via font_sys_resolve()
    bool bold, italic, embedded;
};

// Replaces font discovery directories and resets scanned state; dirs == nullptr
// restores defaults (~/.local/share/fonts, ~/.fonts, /usr/local/share/fonts,
// /usr/share/fonts).
void font_sys_set_dirs(const struct str *dirs, size_t len);
void font_sys_ensure(void);
size_t font_sys_family_count(void);
bool font_sys_family_at(size_t ix, struct font_family_info *out);
bool font_sys_style_at(
        size_t family_ix, size_t style_ix, struct font_style_info *out);
size_t font_sys_pick_style_ix(
        size_t family_ix, struct str style, bool prefer_bold);
enum font_face font_sys_resolve(
        struct str family, struct str style, bool *opt_found);
