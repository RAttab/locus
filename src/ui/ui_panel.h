/* ui_panel.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// panel
// -----------------------------------------------------------------------------

enum ui_panel_kind : uint8_t
{
    ui_panel_menu = 0,
    ui_panel_title,
    ui_panel_framed,
};

enum ui_panel_edge : uint8_t
{
    ui_panel_edge_none   = 0,
    ui_panel_edge_left   = 1U << 0,
    ui_panel_edge_right  = 1U << 1,
    ui_panel_edge_top    = 1U << 2,
    ui_panel_edge_bottom = 1U << 3,
    ui_panel_edge_all    = ui_panel_edge_left | ui_panel_edge_right |
                           ui_panel_edge_top  | ui_panel_edge_bottom,
};

enum ui_panel_drag : uint8_t
{
    ui_panel_drag_none = 0,
    ui_panel_drag_close,
    ui_panel_drag_move,
    ui_panel_drag_resize,
};

struct ui_panel_resize_opts
{
    enum ui_panel_edge edges;
    struct dim min; // minimum size (0 = default min)
    struct dim max; // maximum size (0 = unbounded)
};

struct ui_panel
{
    struct ui_widget w;
    const struct ui_panel_style *s;
    enum ui_panel_kind kind;
    ui_scope_t scope;
    bool visible;
    bool closable;
    bool movable;

    struct ui_str title;
    struct rect close;
    struct
    {
        enum ui_panel_drag mode;
        struct pos start_mouse;
        struct rect start_rect;
    } drag;
    struct
    {
        enum ui_panel_edge edges, active;
        struct dim min, max;
    } resize;
    struct ui_layout_tree layout;

    struct ui_widget *focus;
    struct { struct ui_panel *prev, *next; } link;

    struct rect content;
};

static_assert(offsetof(struct ui_panel, w) == 0);

void ui_panel_free(struct ui_panel *);
locus_alloc(ui_panel_free) struct ui_panel *ui_panel_alloc_menu(struct dim);
locus_alloc(ui_panel_free) struct ui_panel *ui_panel_alloc_title(struct dim, const char *title);
locus_alloc(ui_panel_free) struct ui_panel *ui_panel_alloc_framed(struct dim, const char *title);

void ui_panel_resize(struct ui_panel *, struct dim);
void ui_panel_set_resizable(struct ui_panel *, struct ui_panel_resize_opts);
void ui_panel_set_title(struct ui_panel *, struct ui_str);
void ui_panel_set_scope(struct ui_panel *, ui_scope_t);
void ui_panel_focus(struct ui_panel *);
void ui_panel_show(struct ui_panel *);
void ui_panel_hide(struct ui_panel *);

struct ui_layout_tree *ui_panel_layout(struct ui_panel *);
struct rect ui_panel_content_rect(const struct ui_panel *, struct rect area);
struct rect ui_panel_close_rect(const struct ui_panel *);
struct rect ui_panel_elem(const struct ui_panel *, struct str id);
void ui_panel_list_ids(const struct ui_panel *, ui_id_arr *out);

void ui_panel_event_push(struct ui_panel *);
void ui_panel_event_pop(struct ui_panel *);

enum ui_panel_ev : uint8_t { ui_panel_ev_nil = 0, ui_panel_ev_skip, ui_panel_ev_close };
enum ui_panel_ev ui_panel_event(struct ui_panel *);
void ui_panel_event_consume(struct ui_panel *);

void ui_panel_solve(struct ui_panel *, struct rect area);
void ui_panel_render(struct ui_panel *, struct rect area);
