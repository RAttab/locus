/* ui_scroll.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// scroll
// -----------------------------------------------------------------------------

enum ui_scroll_axis : uint8_t
{
    ui_scroll_none = 0,
    ui_scroll_vert = 1U << 0,
    ui_scroll_hori = 1U << 1,
    ui_scroll_both = ui_scroll_vert | ui_scroll_hori,
};

struct ui_scroll_state
{
    unit off;     // Current pixel scroll offset [0, max_off]
    unit content; // Total content size in DIPs
    unit view;    // Visible viewport size in DIPs
    double rem;   // Sub-pixel wheel accumulator
    bool show;
};

struct ui_scroll
{
    struct ui_widget w;
    const struct ui_scroll_style *s;

    enum ui_scroll_axis axes;
    unit step;
    struct ui_scroll_state x, y;
    struct rect viewport;

    struct
    {
        enum ui_scroll_axis axis;
        unit start_mouse;
        unit start_off;
    } drag;
};

static_assert(offsetof(struct ui_scroll, w) == 0);

struct ui_scroll ui_scroll_new(enum ui_scroll_axis axes);
struct ui_scroll ui_scroll_new_s(const struct ui_scroll_style *, enum ui_scroll_axis axes);
void ui_scroll_free(struct ui_scroll *);

void ui_scroll_set_content(struct ui_scroll *, struct dim content);
void ui_scroll_set_area(struct ui_scroll *, struct rect area, struct dim content);

void ui_scroll_by(struct ui_scroll *, unit dx, unit dy);
void ui_scroll_to(struct ui_scroll *, unit x, unit y);
void ui_scroll_ensure_visible(struct ui_scroll *, unit pos, unit len, bool vertical);
void ui_scroll_page_up(struct ui_scroll *);
void ui_scroll_page_down(struct ui_scroll *);

struct ui_scroll_drag_hit
{
    bool ok;
    size_t row;
    unit in_row;
};

struct ui_scroll_drag_hit ui_scroll_drag_row(
        struct ui_scroll *, struct rect vp, struct pos mp,
        unit row_h, size_t count);

static inline struct rect ui_scroll_viewport(const struct ui_scroll *s)
{
    return s->viewport;
}

static inline unit ui_scroll_track_w(const struct ui_scroll *s)
{
    return s->s->width + s->s->pad * 2;
}

static inline struct pos ui_scroll_offset(const struct ui_scroll *s)
{
    return make_pos(s->x.off, s->y.off);
}

static inline unit ui_scroll_max_x(const struct ui_scroll *s)
{
    return locus_max(s->x.content - s->x.view, (unit) 0);
}

static inline unit ui_scroll_max_y(const struct ui_scroll *s)
{
    return locus_max(s->y.content - s->y.view, (unit) 0);
}

bool ui_scroll_event(struct ui_scroll *);
void ui_scroll_render(struct ui_scroll *);
