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
// test hooks
// -----------------------------------------------------------------------------

enum render_type : unsigned
{
    render_type_nil = 0,
    render_type_prim_line,
    render_type_prim_tri,
    render_type_font,
    render_type_len,
};

render_layer render_test_layer_top(void);
size_t render_test_layer_depth(void);
bool render_test_clip(struct rect *out);
size_t render_test_clip_depth(void);
size_t render_test_vtx_len(render_layer, enum render_type);
size_t render_test_idx_len(render_layer, enum render_type);
bool render_test_prim_vtx(
        render_layer, enum render_type, size_t idx,
        float pos[4], float fg[4]);
bool render_test_font_vtx(
        render_layer, size_t idx,
        float pos[4], float uv[2], float fg[4], float halo[4], float sdf[2]);
