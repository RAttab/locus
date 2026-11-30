/* ui_input.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// input
// -----------------------------------------------------------------------------


struct ui_input_style
{
    struct dim pad;
    enum render_font font;
    struct rgba fg, bg, border;
    struct { struct rgba fg; sys_ts blink; } carret;
};

void ui_input_style_default(struct ui_style *);


struct ui_input
{
    ui_widget w;
    struct ui_input_style s;
    struct ui_panel *panel;

    struct { size_t col, len; } view;
    struct strbuf buf;
    size_t carret;
};

[[nodiscard]] struct ui_input ui_input_new(struct ui_panel *, size_t len);
[[nodiscard]] struct ui_input ui_input_new_s(
        struct ui_panel *, const struct ui_input_style *, size_t len);
void ui_input_free(struct ui_input *);

void ui_input_focus(struct ui_input *);
bool ui_input_cycle(struct ui_input *const *inputs, size_t len);

void ui_input_clear(struct ui_input *);
void ui_input_set(struct ui_input *, const char *str);

size_t ui_input_get_str(struct ui_input *, const char **str);
bool ui_input_get_u64(struct ui_input *, uint64_t *ret);
bool ui_input_get_hex(struct ui_input *, uint64_t *ret);
bool ui_input_get_symbol(struct ui_input *, struct symbol *ret);

bool ui_input_event(struct ui_input *);
void ui_input_render(struct ui_input *, struct ui_layout *);
