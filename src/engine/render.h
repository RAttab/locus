/* render.h
   Remi Attab (remi.attab@gmail.com), 05 Oct 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

void render_clear(void);
void render_draw(void);

typedef uint16_t render_layer;
render_layer render_layer_push(render_layer n);
render_layer render_layer_push_max(void);
void render_layer_pop(void);

void render_clip_push(struct rect clip);
void render_clip_pop(void);


// -----------------------------------------------------------------------------
// primitives
// -----------------------------------------------------------------------------

struct line { struct pos a, b; };
void render_line(
        render_layer, struct rgba, struct line);
void render_line_a(
        render_layer, struct rgba, struct line, struct rect);

void render_line_gradient(
        render_layer,
        struct rgba, struct pos,
        struct rgba, struct pos);
void render_line_gradient_a(
        render_layer,
        struct rgba, struct pos,
        struct rgba, struct pos,
        struct rect);

struct triangle { struct pos a, b, c; };
void render_triangle(
        render_layer, struct rgba, struct triangle);
void render_triangle_a(
        render_layer, struct rgba, struct triangle, struct rect);

void render_rect_line(
        render_layer, struct rgba, struct rect);
void render_rect_line_a(
        render_layer, struct rgba, struct rect, struct rect);

void render_rect_fill(
        render_layer, struct rgba, struct rect);
void render_rect_fill_a(
        render_layer, struct rgba, struct rect, struct rect);

void render_circle_line(
        render_layer, struct rgba, struct pos, unit radius, size_t arcs);
void render_circle_line_a(
        render_layer, struct rgba, struct pos, unit radius, size_t arcs, struct rect);

void render_circle_fill(
        render_layer,
        struct rgba center, struct rgba edge,
        struct pos, unit radius, size_t arcs);
void render_circle_fill_a(
        render_layer,
        struct rgba center, struct rgba edge,
        struct pos, unit radius, size_t arcs,
        struct rect);

void render_tex(
        render_layer, uint32_t tex, struct rgba tint, struct rect dst, struct uv);
void render_tex_a(
        render_layer, uint32_t tex, struct rgba tint, struct rect dst, struct uv, struct rect area);


// -----------------------------------------------------------------------------
// textures
// -----------------------------------------------------------------------------

enum render_wrap : uint8_t
{
    render_wrap_clamp = 0,
    render_wrap_repeat,
    render_wrap_mirror,
};

enum render_filter : uint8_t
{
    render_filter_linear = 0,
    render_filter_nearest,
};

struct render_tex_alloc_opts
{
    enum render_wrap wrap;
    enum render_filter filter;
    bool linear_color; // false -> GL_SRGB8_ALPHA8 (default); true -> GL_RGBA8
    bool no_mipmaps;
};

[[nodiscard]] uint32_t render_tex_alloc(
        const struct image *, struct render_tex_alloc_opts);
void render_tex_free(uint32_t tex);


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

void render_text(
        render_layer, struct font_spec,
        struct rgba fg, struct pos, struct str);
void render_text_a(
        render_layer, struct font_spec,
        struct rgba fg, struct pos, struct rect area, struct str);
void render_text_halo_a(
        render_layer, struct font_spec,
        struct rgba fg, struct rgba halo, float halo_px,
        struct pos, struct rect area, struct str);


// -----------------------------------------------------------------------------
// target
// -----------------------------------------------------------------------------

struct render_target;

struct render_target_opts
{
    struct dim viewport;       // Physical pixel dimensions (> 0)
    struct rect area;          // Logical coordinate space; {0} -> {0, 0, viewport}
    struct engine_scale scale; // {0} -> {1.0f, 1.0f}
    uint8_t samples;           // 0 = no MSAA; >0 = MSAA (e.g. 4)
};

void render_target_free(struct render_target *);
locus_alloc(render_target_free)
struct render_target *render_target_alloc(struct render_target_opts opts);
void render_target_resize(struct render_target *, struct dim viewport, struct rect area);

struct dim render_target_viewport(const struct render_target *);
struct rect render_target_area(const struct render_target *);
uint32_t render_target_tex(const struct render_target *); // GLuint resolve texture

void render_target_begin(struct render_target *, struct rgba clear);
void render_target_end(void);
[[nodiscard]] struct image render_target_read(const struct render_target *);
void render_target_draw(
        render_layer, const struct render_target *, struct rgba tint, struct rect dst);
