/* ui_modal.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// modal
// -----------------------------------------------------------------------------

struct ui_modal;

struct ui_modal_ops
{
    void (*event)(struct ui_modal *);
    void (*dismiss)(struct ui_modal *);
};

struct ui_modal_opts
{
    const char *title;
    const char *id;
    struct dim size;
    struct dim min_size;
    bool closable;
    bool resizable;
    const struct ui_modal_ops *ops;
    const struct ui_modal_style *style;
};

struct ui_modal
{
    const struct ui_modal_style *s;
    const struct ui_modal_ops *ops;
    struct ui_panel *panel;
    bool open;
    struct ui_focus_saved prev_focus;
};

[[nodiscard]] struct ui_modal ui_modal_new(struct ui_modal_opts);
#define ui_modal(...) ui_modal_new((struct ui_modal_opts) { __VA_ARGS__ })
void ui_modal_free(struct ui_modal *);

bool ui_modal_open(struct ui_modal *);
void ui_modal_close(struct ui_modal *);
void ui_modal_recenter(struct ui_modal *);
bool ui_modal_is_open(const struct ui_modal *);

struct ui_panel *ui_modal_panel(struct ui_modal *);
struct ui_layout_tree *ui_modal_layout(struct ui_modal *);
struct rect ui_modal_rect(const struct ui_modal *);
struct rect ui_modal_elem(const struct ui_modal *, struct str id);
void ui_modal_list_ids(const struct ui_modal *, ui_id_arr *out);
