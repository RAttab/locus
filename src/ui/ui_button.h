/* ui_button.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// button
// -----------------------------------------------------------------------------

enum ui_btn_variant : uint8_t
{
    ui_btn_base = 0,
    ui_btn_primary,
    ui_btn_ghost,
    ui_btn_danger,
    ui_btn_toolbar,
    ui_btn_rail,
};

struct ui_button_opts
{
    const char *text;
    struct ui_str str;
    enum icon_id icon;
    enum icon_id icon_active;
    unit icon_px;
    enum ui_btn_variant variant;
    const struct ui_button_style *style;
    enum ui_align align;
    bool toggle;
    bool checked;
    bool badge_cmd;
    const char *id;
    const char *tooltip;
    ui_cmd_t cmd;
};

struct ui_button
{
    struct ui_widget w;
    const struct ui_button_style *s;
    struct ui_str str;

    struct
    {
        enum icon_id idle;
        enum icon_id active;
        unit px;
    } icon;
    enum ui_align align;
    bool toggle;
    bool checked;
    bool badge_cmd;
};

static_assert(offsetof(struct ui_button, w) == 0);

[[nodiscard]] struct ui_button ui_button_new(struct ui_button_opts);
#define ui_button(...) ui_button_new((struct ui_button_opts) { __VA_ARGS__ })

void ui_button_free(struct ui_button *);
void ui_button_set_checked(struct ui_button *, bool checked);
bool ui_button_checked(const struct ui_button *);

bool ui_button_event(struct ui_button *);
void ui_button_render(struct ui_button *);
