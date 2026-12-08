/* ui_progress.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// progress
// -----------------------------------------------------------------------------

struct ui_progress_opts
{
    float value;
    bool indeterminate;
    const struct ui_progress_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_progress
{
    struct ui_widget w;
    const struct ui_progress_style *s;
    float value;
    bool indeterminate;
};

static_assert(offsetof(struct ui_progress, w) == 0);

[[nodiscard]] struct ui_progress ui_progress_new(struct ui_progress_opts);
#define ui_progress(...) ui_progress_new((struct ui_progress_opts) { __VA_ARGS__ })

void ui_progress_free(struct ui_progress *);
void ui_progress_set(struct ui_progress *, float value);
void ui_progress_set_indeterminate(struct ui_progress *, bool indeterminate);

void ui_progress_render(struct ui_progress *);
