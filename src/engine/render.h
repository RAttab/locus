/* render.h
   Remi Attab (remi.attab@gmail.com), 05 Oct 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

enum render_blend : uint8_t
{
    render_blend_over = 0,
    render_blend_add,
    render_blend_mul,
    render_blend_erase,
    render_blend_copy,
    render_blend_len,
};

void render_clear(void);
void render_draw(void);

typedef uint16_t render_layer;
render_layer render_layer_push(render_layer n);
render_layer render_layer_push_max(void);
void render_layer_pop(void);

void render_clip_push(struct rect clip);
void render_clip_pop(void);

void render_proj_push(struct render_proj);
void render_proj_pop(void);


// -----------------------------------------------------------------------------
// primitives
// -----------------------------------------------------------------------------

enum render_cap : uint8_t
{
    render_cap_round = 0,
    render_cap_butt,
    render_cap_square,
};

struct line { struct pos a, b; };

struct render_dash
{
    float len, gap, phase; // [area units] len > 0 && gap > 0 enables dashing
};

struct render_rect_opts
{
    struct rgba fill, stroke;
    float stroke_width, radius, angle;
    struct render_dash dash;
    enum render_blend blend;
    struct render_proj area;
};

struct render_checker_opts
{
    struct rgba a, b, stroke;
    float cell, radius, stroke_width;
    enum render_blend blend;
    struct render_proj area;
};

enum render_grid_style : uint8_t
{
    render_grid_solid = 0,
    render_grid_dashed,
    render_grid_dots,
    render_grid_crosshair,
};

struct render_grid_opts
{
    struct rgba color;
    struct pt origin; // [area units] position of grid (0, 0)
    double step;      // [area units] cell spacing (> 0)
    float width;      // [area units] line width or dot size (default 1.0)
    float mark;       // [area units] crosshair arm half-length or dashed duty [0..1] (default 2.0 crosshair / 0.6 dashed)
    enum render_grid_style style;
    enum render_blend blend;
    struct render_proj area;
};

struct render_line_opts
{
    struct rgba a_fg, b_fg;
    float width;
    struct render_dash dash;
    enum render_cap cap;
    enum render_blend blend;
    struct render_proj area;
};

struct render_circle_opts
{
    struct rgba center, edge, stroke;
    float stroke_width, inner_radius, angle, spread;
    struct render_dash dash;
    enum render_blend blend;
    struct render_proj area;
};

struct render_tex_recolor
{
    struct rgba color;     // a == 0 disables red-channel replacement
    bool has_override;     // false -> Dungeondraft defaults (0.10, 0.04, 0.00)
    float min_redness;     // [0..1]
    float red_tolerance;   // [0..1]
    float min_saturation;  // [0..1]
};

struct render_tex_opts
{
    struct rgba tint;
    struct render_tex_recolor recolor;
    struct uv uv;
    float angle;
    struct pos pivot;
    bool has_pivot, flip_x, flip_y, alpha_mask;
    enum render_blend blend;
    struct render_proj area;
};

struct render_mesh_opts
{
    struct rgba color;     // Multiplied with vert.color (nil vert.color defaults to white; nil opts.color with tex != 0 defaults to white)
    uint32_t tex;
    bool edge_aa;          // OR'd with mesh->edge_aa
    bool alpha_mask;       // Tint * tex.a wash (ignores tex.rgb when tex != 0)
    enum render_blend blend;
    struct render_proj area;
};

struct render_ellipse_opts
{
    struct rgba fill, edge, stroke; // nil edge -> solid fill
    double inner_rx, inner_ry;
    float stroke_width, angle;
    enum render_blend blend;
    struct render_proj area;
};

struct render_poly_opts
{
    struct rgba color; // nil color with tex != 0 defaults to rgba_white()
    uint32_t tex;
    struct mesh_tile uv;
    enum render_blend blend;
    struct render_proj area;
};

struct render_path_opts
{
    struct rgba color;
    uint32_t tex;
    double width, miter_limit, tol, tile_len;
    enum path_join join;
    enum path_cap cap;
    enum path_align align;
    bool alpha_mask;
    enum render_blend blend;
    struct render_proj area;
};

struct render_masked_opts
{
    uint32_t mask_tex;       // GL_R8 texture (binding = 1)
    struct rect mask_rect;   // [texels] inner rect inside mask_tex
    struct pt uv_center;     // [uv] floor texture UV at dst center
    struct pt uv_half_dx;    // [uv] floor UV delta across +half_w
    struct pt uv_half_dy;    // [uv] floor UV delta across +half_h
    struct rgba tint;        // {0} -> rgba_white()
    bool alpha_mask;         // tint * (tex.a * mask) for Highlight wash
    enum render_blend blend;
    struct render_proj area;
};

void render_rect(render_layer, struct rect dst, struct render_rect_opts);
void render_checker(render_layer, struct rect dst, struct render_checker_opts);
void render_grid(render_layer, struct rect dst, struct render_grid_opts);
void render_line(render_layer, struct line, struct render_line_opts);
void render_circle(render_layer, struct pos center, double radius, struct render_circle_opts);
void render_ellipse(
        render_layer, struct pt center, double rx, double ry, struct render_ellipse_opts);
void render_tex(render_layer, uint32_t tex, struct rect dst, struct render_tex_opts);
void render_masked(
        render_layer, uint32_t tex, struct rect dst, struct render_masked_opts);
void render_mesh(render_layer, const struct mesh *, struct render_mesh_opts);
void render_poly(render_layer, const struct poly *, struct render_poly_opts);
void render_path(render_layer, const struct path *, struct render_path_opts);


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
    enum render_wrap wrap_x, wrap_y; // Default {0} -> (clamp, clamp); paths use .wrap_x = repeat
    enum render_filter filter;
    bool linear_color; // false -> GL_SRGB8_ALPHA8 (default); true -> GL_RGBA8
    bool no_mipmaps;
    enum engine_vram_cat vram_cat;
};

[[nodiscard]] uint32_t render_tex_alloc(
        const struct image *, struct render_tex_alloc_opts);
[[nodiscard]] uint32_t render_tex_r8_alloc(uint32_t w, uint32_t h);
void render_tex_r8_update(
        uint32_t tex, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
        const uint8_t *px);
void render_tex_free(uint32_t tex);


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

struct render_text_opts
{
    struct rgba fg, halo;
    float halo_width, angle;
    enum font_align align;
    bool centered;
    enum render_blend blend;
    struct render_proj area;
};

void render_text(
        render_layer, struct font_spec, struct pos, struct str, struct render_text_opts);


// -----------------------------------------------------------------------------
// icons
// -----------------------------------------------------------------------------

struct render_icon_opts
{
    enum icon_style style; // Default {0} -> icon_style_outline; icon_style_filled for selected tools
    struct rgba tint;      // {0} -> rgba_white()
    float angle;
    bool flip_x, flip_y;
    enum render_blend blend;
    struct render_proj area;
};

void render_icon(render_layer, enum icon_id, struct rect dst, struct render_icon_opts);


// -----------------------------------------------------------------------------
// target
// -----------------------------------------------------------------------------

enum render_target_fmt : uint8_t
{
    render_target_fmt_srgb8 = 0,
    render_target_fmt_rgba8,
    render_target_fmt_rgba16f,
    render_target_fmt_r8,
};

struct render_target;

struct render_target_opts
{
    struct dim viewport;       // Physical pixel dimensions (> 0)
    struct rect area;          // Logical coordinate space; {0} -> {0, 0, viewport}
    struct engine_scale scale; // {0} -> {1.0f, 1.0f}
    enum render_target_fmt fmt;
    uint8_t samples;           // 0 = no MSAA; >0 = MSAA (e.g. 4)
    bool stencil;
    enum engine_vram_cat vram_cat;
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
        render_layer, const struct render_target *, struct rect dst, struct render_tex_opts);

// Two-pass separable Gaussian blur: reads resolved `src`, uses `scratch` for the
// horizontal pass, and writes into `dst` (`src == dst` allowed; `scratch` must
// alias neither `src` nor `dst`; `dst` & `scratch` must be non-MSAA with equal
// viewports; none may be active in an open pass).
void render_target_blur(
        struct render_target *dst,
        const struct render_target *src,
        struct render_target *scratch,
        float radius_px);
