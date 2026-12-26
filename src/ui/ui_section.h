/* ui_section.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// section
// -----------------------------------------------------------------------------

struct ui_section_opts
{
    const char *text;
    struct ui_str str;
    bool open;
    const struct ui_section_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_section
{
    struct ui_widget w;
    const struct ui_section_style *s;
    struct ui_str str;
    bool open;
    bool def_open;
    bool active;
    ui_node content;
};

static_assert(offsetof(struct ui_section, w) == 0);

[[nodiscard]] struct ui_section ui_section_new(struct ui_section_opts);
#define ui_section_w(...) ui_section_new((struct ui_section_opts) { __VA_ARGS__ })

void ui_section_free(struct ui_section *);
bool ui_section_open(const struct ui_section *);
bool ui_section_default_open(const struct ui_section *);
void ui_section_set_open(struct ui_section *, bool open);
void ui_section_set_active(struct ui_section *, bool active);
struct ui_section *ui_section_from_widget(struct ui_widget *);

bool ui_section_event(struct ui_section *);
void ui_section_render(struct ui_section *);
