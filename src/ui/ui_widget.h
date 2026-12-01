/* ui_widget.h
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// widget
// -----------------------------------------------------------------------------

constexpr uint32_t ui_widget_magic = 0x55495747U;

struct ui_widget
{
    uint32_t magic;
    bool visible;
    bool disabled;

    struct dim size; // Requested size (axes may be ui_layout_inf)
    union
    {
        struct rect r;
        struct { struct pos pos; struct dim dim; };
        struct { unit x, y, w, h; };
    };

    struct ui_panel *panel;
    struct { struct ui_widget *prev, *next; bool registered; } focus;
};

static_assert(offsetof(struct ui_widget, magic) == 0);

static inline struct ui_widget make_ui_widget(struct dim d)
{
    return (struct ui_widget) {
        .magic = ui_widget_magic,
        .visible = true,
        .size = d,
        .r = make_rect(0, 0, d.w, d.h),
    };
}

static inline bool ui_widget_valid(const struct ui_widget *w)
{
    return w && w->magic == ui_widget_magic;
}

static inline void ui_widget_init(struct ui_widget *w, struct dim d)
{
    assert(w);
    *w = make_ui_widget(d);
}

static inline void ui_widget_set_dim(void *elem, struct dim d)
{
    struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    w->size = d;
    w->dim = d;
}

static inline bool ui_widget_active(const void *elem)
{
    const struct ui_widget *w = elem;
    assert(ui_widget_valid(w));
    return w->visible && !w->disabled;
}

static inline bool ui_widget_hover(const void *elem)
{
    const struct ui_widget *w = elem;
    return ui_widget_active(w) && ev_mouse_in(w->r);
}

void ui_widget_visible(void *elem, bool visible);
void ui_widget_visible_n(void *const *elems, size_t len, bool visible);
static inline void ui_widget_show(void *elem) { ui_widget_visible(elem, true); }
static inline void ui_widget_hide(void *elem) { ui_widget_visible(elem, false); }

void ui_widget_disabled(void *elem, bool disabled);
void ui_widget_disabled_n(void *const *elems, size_t len, bool disabled);
static inline void ui_widget_enable(void *elem) { ui_widget_disabled(elem, false); }
static inline void ui_widget_disable(void *elem) { ui_widget_disabled(elem, true); }

void ui_widget_render_focus(render_layer layer, const void *elem);
