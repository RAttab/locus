/* ui_tabs.h
   Rémi Attab (remi.attab@gmail.com), 04 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tabs
// -----------------------------------------------------------------------------

struct ui_tab
{
    uint64_t user;
    struct rgba fg;
    struct strbuf str;

    bool hidden;
    unit x, w;
};

struct ui_tabs_opts
{
    bool closable;
    const struct ui_tabs_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_tabs
{
    struct ui_widget w;
    const struct ui_tabs_style *s;

    struct { unit x, w; } last;
    bool update;
    struct { bool show; unit x, w; } left, right;
    struct { bool update; uint64_t user; } select;
    struct { bool show; uint64_t user; } close;

    size_t first;
    arr(struct ui_tab) list;
};

static_assert(offsetof(struct ui_tabs, w) == 0);

[[nodiscard]] struct ui_tabs ui_tabs_new(struct ui_tabs_opts);
#define ui_tabs(...) ui_tabs_new((struct ui_tabs_opts) { __VA_ARGS__ })

void ui_tabs_free(struct ui_tabs *);

void ui_tabs_deselect(struct ui_tabs *);
void ui_tabs_select(struct ui_tabs *, uint64_t user);
uint64_t ui_tabs_selected(const struct ui_tabs *);
uint64_t ui_tabs_closed(struct ui_tabs *);
struct rect ui_tabs_tab_rect(const struct ui_tabs *, uint64_t user);

void ui_tabs_clear(struct ui_tabs *);
struct strbuf *ui_tabs_add(struct ui_tabs *, uint64_t user);
struct strbuf *ui_tabs_add_s(struct ui_tabs *, uint64_t user, struct rgba fg);

enum ui_tabs_ev : uint8_t { ui_tabs_ev_nil = 0, ui_tabs_ev_close, ui_tabs_ev_select };
enum ui_tabs_ev ui_tabs_event(struct ui_tabs *);
void ui_tabs_render(struct ui_tabs *);
