/* ui_modal.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// modal
// -----------------------------------------------------------------------------

enum ui_modal_res : uint8_t
{
    ui_modal_none = 0,
    ui_modal_ok,
    ui_modal_cancel,
};

struct ui_modal_opts
{
    const char *title;
    const char *message;
    struct dim size;
    const char *ok_text;
    const char *cancel_text;
    enum ui_btn_variant ok_variant;
    bool closable;
    bool show_cancel;
    bool custom_body;
    const char *id;
    void (*on_event)(void *user);
    void *user;
};

struct ui_modal
{
    const struct ui_modal_style *s;
    struct ui_panel *panel;
    struct ui_label msg;
    struct ui_button ok, cancel;

    bool open;
    bool closable;
    bool show_cancel;
    bool custom_body;
    enum ui_modal_res result;
    struct dim size;

    void (*on_event)(void *user);
    void *user;

    struct ui_panel *prev_panel;
    struct ui_widget *prev_elem;
    struct ui_modal *built_self;
};

[[nodiscard]] struct ui_modal ui_modal_new(struct ui_modal_opts);
#define ui_modal(...) ui_modal_new((struct ui_modal_opts) { __VA_ARGS__ })

[[nodiscard]] struct ui_modal ui_modal_confirm(
        const char *title, const char *message, const char *ok_text);
[[nodiscard]] struct ui_modal ui_modal_alert(
        const char *title, const char *message);

void ui_modal_free(struct ui_modal *);
void ui_modal_set_event(struct ui_modal *, void (*on_event)(void *user), void *user);

void ui_modal_open(struct ui_modal *);
void ui_modal_close(struct ui_modal *);
bool ui_modal_is_open(const struct ui_modal *);

enum ui_modal_res ui_modal_event(struct ui_modal *);

struct ui_panel *ui_modal_panel(struct ui_modal *);
struct ui_layout_tree *ui_modal_layout(struct ui_modal *);
struct rect ui_modal_rect(const struct ui_modal *);
