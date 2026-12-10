/* ui_splitter.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// splitter
// -----------------------------------------------------------------------------

struct ui_splitter_opts
{
    // ui_dir_row: vertical divider in a ui_row (drags horizontally)
    // ui_dir_col: horizontal divider in a ui_col (drags vertically)
    enum ui_dir dir;
    unit *target;
    unit min, max, reset_val;
    bool invert;
    const struct ui_splitter_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_splitter
{
    struct ui_widget w;
    const struct ui_splitter_style *s;

    enum ui_dir dir;
    unit *target;
    unit min, max, reset_val;
    bool invert;

    struct
    {
        unit start_mouse;
        unit start_val;
    } drag;
};

static_assert(offsetof(struct ui_splitter, w) == 0);

[[nodiscard]] struct ui_splitter ui_splitter_new(struct ui_splitter_opts);
#define ui_splitter(...) ui_splitter_new((struct ui_splitter_opts) { __VA_ARGS__ })

void ui_splitter_free(struct ui_splitter *);
bool ui_splitter_event(struct ui_splitter *);
void ui_splitter_render(struct ui_splitter *);
