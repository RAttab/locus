/* ui_widget.h
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// widget
// -----------------------------------------------------------------------------

constexpr uint32_t ui_widget_magic = 0x55495747U;
constexpr uint32_t ui_widget_no_node = UINT32_MAX;

struct ui_widget_ops
{
    struct dim (*measure)(const struct ui_widget *, struct dim avail);
    void (*render)(struct ui_widget *);
    void (*deactivate)(struct ui_widget *);
    void (*free)(struct ui_widget *);
};

struct ui_widget
{
    uint32_t magic;
    bool visible;
    bool disabled;
    bool tabbable;
    bool pressed;

    const struct ui_widget_ops *ops;
    const char *id;
    struct ui_str tooltip;

    struct dim size; // Intrinsic or explicit requested size (axes may be ui_layout_inf)
    union
    {
        struct rect r;
        struct { struct pos pos; struct dim dim; };
        struct { unit x, y, w, h; };
    };

    struct ui_panel *panel;
    struct ui_layout_tree *tree;
    uint32_t node_ix;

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
        .node_ix = ui_widget_no_node,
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

static inline struct rect ui_rect_inset(struct rect r, struct dim pad)
{
    return make_rect(
            r.x + pad.w,
            r.y + pad.h,
            locus_max(r.w - pad.w * 2, (unit) 0),
            locus_max(r.h - pad.h * 2, (unit) 0));
}

void ui_widget_free(void *elem);
void ui_widget_dirty(void *elem);
void ui_widget_set_dim(void *elem, struct dim d);
void ui_widget_set_tooltip(void *elem, struct ui_str tooltip);
void ui_widget_set_id(void *elem, const char *id);

bool ui_widget_active(const void *elem);
bool ui_widget_hover(const void *elem);
bool ui_widget_activate_event(void *elem);
struct rect ui_widget_visible_rect(const struct ui_widget *);
void ui_widget_sync_child(struct ui_widget *child, const struct ui_widget *parent);

void ui_widget_visible(void *elem, bool visible);
void ui_widget_visible_n(void *const *elems, size_t len, bool visible);
static inline void ui_widget_show(void *elem) { ui_widget_visible(elem, true); }
static inline void ui_widget_hide(void *elem) { ui_widget_visible(elem, false); }

void ui_widget_disabled(void *elem, bool disabled);
void ui_widget_disabled_n(void *const *elems, size_t len, bool disabled);
static inline void ui_widget_enable(void *elem) { ui_widget_disabled(elem, false); }
static inline void ui_widget_disable(void *elem) { ui_widget_disabled(elem, true); }

void ui_widget_render_focus(render_layer layer, const void *elem, float radius);
void ui_widget_render_icon(
        render_layer layer,
        enum icon_id icon,
        enum icon_style style,
        struct rect row,
        unit x,
        unit icon_px,
        struct rgba tint);
void ui_widget_render_text_clipped(
        render_layer layer,
        struct font_spec font,
        struct rect box,
        struct str s,
        struct rgba fg);


// -----------------------------------------------------------------------------
// capture
// -----------------------------------------------------------------------------

void ui_capture_init(void);
void ui_capture_close(void);

void ui_capture_set(void *elem, enum ev_button_code btn);
void ui_capture_release(void *elem);
void ui_capture_release_panel(const struct ui_panel *panel);
bool ui_capture_is(const void *elem);
bool ui_capture_any(void);
void *ui_capture_widget(void);
enum ev_button_code ui_capture_button(void);


// -----------------------------------------------------------------------------
// shortcut
// -----------------------------------------------------------------------------

bool ui_shortcut_match(struct ui_shortcut sc);
size_t ui_shortcut_fmt(struct ui_shortcut sc, char *dst, size_t cap);
