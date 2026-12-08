/* ui_menu.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// menu
// -----------------------------------------------------------------------------

constexpr size_t ui_menu_depth_cap = 4;

struct ui_menu_item_opts
{
    const char *text;
    enum icon_id icon;
    struct ui_shortcut shortcut;
    const char *shortcut_text;
    bool disabled, checked, radio, danger;
};

void ui_menu_init(void);
void ui_menu_close(void);

void ui_context_menu_begin(const void *owner, struct pos pos);
void ui_menu_begin_anchored(const void *owner, struct rect anchor, unit min_w, bool below);

void ui_menu_add(uint64_t id, struct ui_menu_item_opts opts);
#define ui_menu_item(id, ...) ui_menu_add((id), (struct ui_menu_item_opts) { __VA_ARGS__ })
void ui_menu_sep(void);
bool ui_menu_sub_begin(const char *text, enum icon_id icon);
void ui_menu_sub_end(void);

void ui_context_menu_open(void);
void ui_menu_close_popup(void);
bool ui_menu_is_open(const void *owner);
uint64_t ui_context_menu_poll(const void *owner);
struct rect ui_menu_rect(size_t depth);
