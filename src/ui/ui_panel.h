/* ui_panel.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// panel
// -----------------------------------------------------------------------------

struct ui_panel_style
{
    struct dim pad;
    unit bar_h;
    float radius;
    struct rgba bg, border;
    struct { struct font_spec font; struct rgba fg, bg, border; } head, focused;
};

void ui_panel_style_default(struct ui_style *);

enum ui_panel_kind : uint8_t
{
    ui_panel_menu = 0,
    ui_panel_title,
    ui_panel_framed,
};

struct ui_panel
{
    struct ui_widget w;
    const struct ui_panel_style *s;
    enum ui_panel_kind kind;
    bool closable;

    struct ui_str title;
    struct { struct rect r; bool pressed; } close;
    struct ui_layout_tree layout;

    struct ui_widget *focus;
    struct { struct ui_widget *head, *tail; } widgets;
    struct { struct ui_panel *prev, *next; } link;

    struct rect content;
};

static_assert(offsetof(struct ui_panel, w) == 0);

void ui_panel_free(struct ui_panel *);
locus_alloc(ui_panel_free) struct ui_panel *ui_panel_alloc_menu(struct dim);
locus_alloc(ui_panel_free) struct ui_panel *ui_panel_alloc_title(struct dim, const char *title);
locus_alloc(ui_panel_free) struct ui_panel *ui_panel_alloc_framed(struct dim, const char *title);

void ui_panel_resize(struct ui_panel *, struct dim);
void ui_panel_set_title(struct ui_panel *, struct ui_str);
void ui_panel_focus(struct ui_panel *);
void ui_panel_show(struct ui_panel *);
void ui_panel_hide(struct ui_panel *);

struct ui_layout_tree *ui_panel_layout(struct ui_panel *);
struct rect ui_panel_content_rect(const struct ui_panel *);
struct rect ui_panel_close_rect(const struct ui_panel *);

enum ui_panel_ev : uint8_t { ui_panel_ev_nil = 0, ui_panel_ev_skip, ui_panel_ev_close };
enum ui_panel_ev ui_panel_event(struct ui_panel *);
void ui_panel_event_consume(struct ui_panel *);

void ui_panel_solve(struct ui_panel *, struct rect area);
void ui_panel_render(struct ui_panel *, struct rect area);
