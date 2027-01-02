/* ui_widget.h
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// widget
// -----------------------------------------------------------------------------

constexpr uint32_t ui_widget_magic = 0x55495747U;

struct ui_widget_ops
{
    struct dim (*measure)(const struct ui_widget *, struct dim avail);
    void (*event)(struct ui_widget *);
    void (*render)(struct ui_widget *);
    void (*deactivate)(struct ui_widget *);
    void (*detach)(struct ui_widget *);
    void (*free)(struct ui_widget *);
};

struct ui_widget
{
    uint32_t magic;
    bool disabled;
    bool tabbable;
    bool text_input;
    bool nav_keys;
    bool page_keys;
    bool help_tooltip;

    const struct ui_widget_ops *ops;
    const char *id;
    struct ui_str tooltip;
    ui_cmd_t cmd;

    struct dim size; // Fallback/preferred dim (panel size or ops->measure == nullptr)
    union
    {
        struct rect r;
        struct { struct pos pos; struct dim dim; };
        struct { unit x, y, w, h; };
    };

    struct ui_panel *panel;
    struct ui_layout_tree *tree;
    ui_node node;
};

static_assert(offsetof(struct ui_widget, magic) == 0);

static inline struct ui_widget make_ui_widget(struct dim d)
{
    return (struct ui_widget) {
        .magic = ui_widget_magic,
        .size = d,
        .r = make_rect(0, 0, d.w, d.h),
        .node = ui_node_nil,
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

static inline struct dim ui_dim_inset(struct dim d, struct dim pad)
{
    return make_dim(
            locus_max(d.w - pad.w * 2, (unit) 0),
            locus_max(d.h - pad.h * 2, (unit) 0));
}

static inline struct rect ui_rect_inset(struct rect r, struct dim pad)
{
    struct dim d = ui_dim_inset(make_dim(r.w, r.h), pad);
    return make_rect(r.x + pad.w, r.y + pad.h, d.w, d.h);
}

unit ui_widget_row_icon_px(unit h);

static inline bool ui_widget_row_right_icon_x(
        struct rect row, unit pad_x, unit text_x, unit icon_px, unit *x_out)
{
    unit right_x = row.x + row.w - pad_x;
    if (icon_px <= 0 || right_x - icon_px <= text_x) return false;
    if (x_out) *x_out = right_x - icon_px;
    return true;
}

void ui_widget_free(void *elem);
void ui_widget_deactivate(void *elem);
void ui_widget_dirty(void *elem);
void ui_widget_set_tooltip(void *elem, struct ui_str tooltip);
void ui_widget_set_id(void *elem, const char *id);
void ui_widget_set_cmd(void *elem, ui_cmd_t cmd);

bool ui_widget_active(const void *elem);
bool ui_widget_hover(const void *elem);
bool ui_widget_activate_rect_event(void *elem, struct rect hit);
bool ui_widget_activate_event(void *elem);
void ui_widget_consume_space_text(void);
struct rect ui_widget_visible_rect(const struct ui_widget *);
void ui_widget_sync_child(struct ui_widget *child, const struct ui_widget *parent);

void ui_widget_visible(void *elem, bool visible);
bool ui_widget_is_visible(const void *elem);
static inline void ui_widget_show(void *elem) { ui_widget_visible(elem, true); }
static inline void ui_widget_hide(void *elem) { ui_widget_visible(elem, false); }

void ui_widget_disabled(void *elem, bool disabled);
static inline void ui_widget_enable(void *elem) { ui_widget_disabled(elem, false); }
static inline void ui_widget_disable(void *elem) { ui_widget_disabled(elem, true); }

void ui_widget_render_focus(render_layer layer, const void *elem, float radius);
void ui_widget_render_checker(
        render_layer layer, struct rect r, unit cell, struct rgba a, struct rgba b);
struct rect ui_rect_fit_center(struct rect box, uint32_t src_w, uint32_t src_h);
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

struct ui_icon_text_opts
{
    struct rect box;
    struct dim pad;
    enum ui_align align;
    struct
    {
        enum icon_id id;
        enum icon_style style;
        unit px;
        struct rgba tint;
    } icon;
    unit gap;
    struct font_spec font;
    struct str text;
    struct rgba fg;
};

void ui_widget_render_icon_text(render_layer layer, struct ui_icon_text_opts opts);

struct ui_row_style;
struct ui_row_states;
const struct ui_row_style *ui_widget_row_state(
        const struct ui_row_states *rows, bool selected, bool hover, bool disabled);

struct ui_row_render_opts
{
    struct rect row;
    float radius;
    struct font_spec font;
    struct rgba fg, bg;
    unit pad_x;
    unit text_x;
    struct
    {
        enum icon_id id;
        struct rgba tint;
    } icon, badge;
    struct
    {
        enum icon_id id;
        enum icon_style style;
        struct rgba tint;
        bool reserve;
    } icon_right;
    struct str text;
    struct
    {
        struct str str;
        struct font_spec font;
        struct rgba fg;
    } text_right;
};

void ui_widget_render_row(
        render_layer layer_bg, render_layer layer_fg, struct ui_row_render_opts opts);

struct ui_preview_render_opts
{
    struct rect box;
    uint32_t tex;
    struct uv uv;
    struct { uint32_t w, h; } src;
    struct
    {
        bool on;
        unit sz;
        struct rgba a, b;
    } checker;
    struct
    {
        enum icon_id icon;
        unit px;
        struct rgba fg;
    } placeholder;
};

void ui_widget_render_preview(
        render_layer layer_bg, render_layer layer_fg, struct ui_preview_render_opts opts);

struct ui_checkbox_style;
void ui_widget_render_checkbox(
        render_layer layer_bg, render_layer layer_fg,
        const struct ui_checkbox_style *cs, struct rect box,
        bool checked, bool hover, bool disabled);
