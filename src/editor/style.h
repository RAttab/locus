/* style.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// alpha tiers & stroke width scale
// -----------------------------------------------------------------------------

constexpr uint8_t editor_wash_subtle = 20;
constexpr uint8_t editor_wash_base   = 34;
constexpr uint8_t editor_wash_strong = 56;

constexpr uint8_t editor_alpha_dim    = 120;
constexpr uint8_t editor_alpha_mid    = 160;
constexpr uint8_t editor_alpha_strong = 190;
constexpr uint8_t editor_alpha_casing = 215;

constexpr float editor_stroke_hairline = 1.0f;
constexpr float editor_stroke_thin     = 1.2f;
constexpr float editor_stroke_base     = 1.5f;
constexpr float editor_stroke_em       = 1.8f;
constexpr float editor_stroke_active   = 2.2f;
constexpr float editor_stroke_heavy    = 2.8f;


// -----------------------------------------------------------------------------
// primitive style structs
// -----------------------------------------------------------------------------

struct editor_stroke_style
{
    struct rgba color;
    float width;
};

struct editor_dashed_stroke_style
{
    struct editor_stroke_style stroke;
    struct render_dash dash;
};

struct editor_pill_style
{
    struct font_spec font;
    struct dim pad;
    struct rgba bg, fg;
    struct editor_stroke_style border;
    float radius;
};

struct editor_dot_style
{
    double radius;
    float inner_r;
    struct rgba fill;
    struct editor_stroke_style stroke;
};

struct editor_box_style
{
    unit half;
    struct rgba fill;
    struct editor_stroke_style stroke;
    float radius;
};

struct editor_handle_state
{
    struct rgba arm;
    struct { double radius; struct rgba fill; } halo;
    struct editor_dot_style dot;
};

struct editor_fillet_state
{
    struct { double radius; float inner_r; struct rgba fill; } halo;
    struct editor_dot_style ring;
};

struct editor_vert_state
{
    struct { unit half; float radius; struct rgba fill; } halo;
    struct editor_box_style box;
};

struct editor_mid_state
{
    struct { unit half; struct rgba fill; } halo;
    struct editor_box_style box;
};


// -----------------------------------------------------------------------------
// editor style singleton
// -----------------------------------------------------------------------------

struct editor_style
{
    struct
    {
        struct rgba bg, well;
        struct { struct rgba idle, active, pick; float width; } frame;
        struct { float width; unit dot_sz; } grid;
        struct { float radius; struct rgba tint; } blur;
        unit pan_thresh;
    } canvas;

    struct
    {
        struct rgba path, wall, portal, floor, scatter, custom_color;
    } untex;

    struct
    {
        struct rgba fill;
        struct editor_stroke_style outline;
        struct editor_stroke_style hatch;
    } missing;

    struct
    {
        float radius;
        struct editor_stroke_style fallback, sel;
        struct
        {
            unit min_w, h;
            float radius;
            struct editor_stroke_style border;
            struct { struct rgba open, window, closed; } state;
        } badge;
    } portal;

    struct
    {
        struct editor_stroke_style centerline, outline;
        struct
        {
            struct rgba fill;
            struct editor_stroke_style border;
        } marquee;
        struct
        {
            double pad;
            struct editor_stroke_style frame;
        } group_edit;
        struct
        {
            double min_half;
            struct { struct editor_box_style idle, hover; } corner;
            struct
            {
                double stem;
                struct editor_dot_style idle, hover;
            } rot;
            struct
            {
                double min_r;
                struct editor_stroke_style ring;
                struct
                {
                    struct { double cardinal, diagonal, minor; } in;
                    struct { double idle, active; } out;
                } tick;
                struct editor_stroke_style active, cardinal, diagonal, minor;
            } snap;
        } gizmo;
    } select;

    struct
    {
        struct editor_stroke_style fallback;
        struct
        {
            uint8_t alpha;
            struct editor_stroke_style outline;
        } preview;
    } object;

    struct
    {
        struct
        {
            struct editor_stroke_style stroke;
            unit outset;
        } nonprint;
        struct editor_stroke_style edit_frame, caret;
        struct rgba select;
        sys_ts blink;
    } text;

    struct
    {
        double step_px, duty;
    } dash;

    struct
    {
        struct
        {
            struct editor_stroke_style casing, active, sibling, preview;
        } line;
        struct
        {
            struct editor_stroke_style warn, over;
        } limit;
        struct
        {
            struct editor_stroke_style casing, quad_tan;
            float arm_w;
            struct editor_handle_state idle, hover;
        } handle;
        struct
        {
            struct editor_stroke_style ghost;
            struct editor_fillet_state idle, hover;
        } fillet;
        struct
        {
            double hide_edge_px;
            struct editor_mid_state idle, focused, hover;
        } mid;
        struct
        {
            struct editor_vert_state idle, hover;
        } vert;
        struct
        {
            struct editor_dot_style vert, grid, close;
        } snap;
    } curve;

    struct
    {
        struct
        {
            struct { struct rgba wash; struct editor_stroke_style line; } idle, sel;
        } empty;
        struct
        {
            struct rgba add, sub, isect;
            uint8_t wash_alpha;
            float outline_w;
            struct { uint8_t alpha; double dot_r; } cursor;
            struct { uint8_t alpha; float width; } close;
        } preview;
        struct
        {
            struct
            {
                struct { struct rgba fill; struct editor_stroke_style edge; } inc, exc;
                struct editor_stroke_style hover;
            } island;
            struct
            {
                struct editor_stroke_style inc, exc, hover;
            } ring;
        } pick;
    } area;

    struct
    {
        struct
        {
            struct editor_stroke_style line;
            struct editor_dot_style end;
            struct editor_pill_style pill;
        } ruler;
        struct
        {
            unit arm;
            struct editor_stroke_style cross;
            struct editor_pill_style pill;
        } coords;
        struct
        {
            struct editor_pill_style pill;
        } highlight;
    } overlay;

    struct
    {
        struct ui_tabs_style tabs;
        struct
        {
            double dot_r;
            struct { double r; struct editor_stroke_style idle, sel; } ring;
            struct { double arm; struct editor_stroke_style line; } cross;
            uint8_t muted_alpha;
        } marker;
        struct
        {
            double z_px_per_cell;
            double tick_half_px;
            struct editor_stroke_style line, tick;
        } stem;
        struct
        {
            struct editor_dot_style idle, hover;
            struct editor_pill_style z_pill;
        } bulb;
        struct
        {
            struct editor_dashed_stroke_style radius, core;
            struct { struct rgba fill; struct editor_stroke_style outline; } cone;
            struct editor_dot_style idle, hover;
        } gizmo;
    } light;

    struct
    {
        struct editor_stroke_style paint, erase, smooth, locked;
        struct { double r; } center_dot;
        struct
        {
            uint8_t alpha;
            float width;
            struct render_dash dash;
        } inner;
    } brush;

    struct
    {
        struct { unit w, min_w, max_w; } drawer;
        struct { unit thumb_px, well_max_h; } palette;
        struct { struct dim size, min; unit lbl_w; } prefab;
        struct { unit layer, area, brush, path, wall, portal, object, text, light; } lbl_w;
        unit area_ops_max_h;
        unit brush_masks_max_h;
    } panel;
};

static struct editor_style editor_st;
static void editor_style_init(void);

static inline struct render_dash editor_dash_default(void)
{
    double step = editor_st.dash.step_px;
    double len = step * editor_st.dash.duty;
    return (struct render_dash) {
        .len = (float) len,
        .gap = (float) (step - len),
    };
}
