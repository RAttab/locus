/* ui_dropdown.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// dropdown
// -----------------------------------------------------------------------------

struct ui_dropdown_item
{
    uint64_t id;
    const char *text;
    enum icon_id icon;
    bool disabled;
    struct str str;
};

struct ui_dropdown_dyn
{
    uint64_t id;
    struct strbuf text;
    enum icon_id icon;
    bool disabled;
};

struct ui_dropdown_opts
{
    const struct ui_dropdown_item *items;
    size_t len;
    uint64_t selected;
    const char *placeholder;
    bool searchable;
    const struct ui_dropdown_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_dropdown
{
    struct ui_widget w;
    const struct ui_dropdown_style *s;

    struct
    {
        const struct ui_dropdown_item *v;
        size_t len;
    } items;
    arr(struct ui_dropdown_dyn) dyn;

    uint64_t selected;
    const char *placeholder;
    bool searchable;
};

static_assert(offsetof(struct ui_dropdown, w) == 0);

[[nodiscard]] struct ui_dropdown ui_dropdown_new(struct ui_dropdown_opts);
#define ui_dropdown(...) ui_dropdown_new((struct ui_dropdown_opts) { __VA_ARGS__ })

void ui_dropdown_free(struct ui_dropdown *);
void ui_dropdown_clear(struct ui_dropdown *);
void ui_dropdown_add(struct ui_dropdown *, struct ui_dropdown_item);

uint64_t ui_dropdown_selected(const struct ui_dropdown *);
bool ui_dropdown_select(struct ui_dropdown *, uint64_t id);

bool ui_dropdown_event(struct ui_dropdown *);
void ui_dropdown_render(struct ui_dropdown *);
