/* ui_dialog.h
   Rémi Attab (remi.attab@gmail.com), 10 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// dialog
// -----------------------------------------------------------------------------

constexpr size_t ui_dialog_btn_cap = 3;

enum ui_dialog_res : uint8_t
{
    ui_dialog_none = 0,
    ui_dialog_ok,
    ui_dialog_cancel,
    ui_dialog_alt,
};

struct ui_dialog_btn
{
    const char *text;
    const char *id;
    enum ui_btn_variant variant;
    enum ui_dialog_res res;
    bool submit; // Activated on Return when no other button is focused
};

static inline struct ui_dialog_btn ui_dialog_btn_ok(const char *text)
{
    return (struct ui_dialog_btn) {
        .text = (text && text[0] != '\0') ? text : "OK",
        .id = "ok",
        .variant = ui_btn_primary,
        .res = ui_dialog_ok,
        .submit = true,
    };
}

static inline struct ui_dialog_btn ui_dialog_btn_cancel(const char *text)
{
    return (struct ui_dialog_btn) {
        .text = (text && text[0] != '\0') ? text : "Cancel",
        .id = "cancel",
        .res = ui_dialog_cancel,
    };
}

static inline struct ui_dialog_btn ui_dialog_btn_danger(const char *text)
{
    return (struct ui_dialog_btn) {
        .text = (text && text[0] != '\0') ? text : "Delete",
        .id = "ok",
        .variant = ui_btn_danger,
        .res = ui_dialog_ok,
        .submit = true,
    };
}

struct ui_dialog_opts
{
    const char *title;
    const char *message;
    struct dim size;
    struct ui_dialog_btn btns[ui_dialog_btn_cap]; // Null-text terminated; defaults to [OK]
    bool closable;
    const char *id;
    const struct ui_dialog_style *style;
};

struct ui_dialog
{
    struct ui_modal modal;
    const struct ui_dialog_style *s;

    struct ui_label msg;

    struct
    {
        struct
        {
            struct ui_button btn;
            enum ui_dialog_res res;
            bool submit;
        } v[ui_dialog_btn_cap];
        size_t len;
    } btns;

    enum ui_dialog_res result;
};

static_assert(offsetof(struct ui_dialog, modal) == 0);

void ui_dialog_free(struct ui_dialog *);

locus_alloc(ui_dialog_free) struct ui_dialog *ui_dialog_alloc_opts(struct ui_dialog_opts);
#define ui_dialog_alloc(...) ui_dialog_alloc_opts((struct ui_dialog_opts) { __VA_ARGS__ })

locus_alloc(ui_dialog_free) struct ui_dialog *ui_dialog_alloc_confirm(
        const char *title, const char *message, const char *ok_text);
locus_alloc(ui_dialog_free) struct ui_dialog *ui_dialog_alloc_danger(
        const char *title, const char *message, const char *ok_text);
locus_alloc(ui_dialog_free) struct ui_dialog *ui_dialog_alloc_alert(
        const char *title, const char *message);

void ui_dialog_open(struct ui_dialog *);
void ui_dialog_close(struct ui_dialog *);
bool ui_dialog_is_open(const struct ui_dialog *);

enum ui_dialog_res ui_dialog_event(struct ui_dialog *);

struct ui_panel *ui_dialog_panel(struct ui_dialog *);
struct ui_layout_tree *ui_dialog_layout(struct ui_dialog *);
struct rect ui_dialog_rect(const struct ui_dialog *);
struct rect ui_dialog_btn_rect(const struct ui_dialog *, enum ui_dialog_res);
