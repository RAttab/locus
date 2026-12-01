/* ui_tabs.h
   Rémi Attab (remi.attab@gmail.com), 04 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tabs
// -----------------------------------------------------------------------------

struct ui_tabs_style
{
    unit margin;
    struct dim pad;
    struct font_spec font, bold;
    struct rgba fg, line, hover, pressed;
};

void ui_tabs_style_default(struct ui_style *);

struct ui_tab
{
    uint64_t user;
    struct rgba fg;
    struct strbuf str;

    bool hidden;
    unit x, w;
};

struct ui_tabs
{
    struct ui_widget w;
    struct ui_tabs_style s;

    size_t chars;
    struct { unit x, w; } last;

    bool update;
    struct { bool show; unit x, w; } left, right;
    struct { bool update; uint64_t user; } select;
    struct { bool show; uint64_t user; } close;

    size_t len, cap, first;
    struct ui_tab *list;
};

static_assert(offsetof(struct ui_tabs, w) == 0);

struct ui_tabs ui_tabs_new(size_t chars, bool close);
void ui_tabs_free(struct ui_tabs *);

void ui_tabs_deselect(struct ui_tabs *);
void ui_tabs_select(struct ui_tabs *, uint64_t user);
uint64_t ui_tabs_selected(struct ui_tabs *);
uint64_t ui_tabs_closed(struct ui_tabs *);

void ui_tabs_clear(struct ui_tabs *);
struct strbuf *ui_tabs_add(struct ui_tabs *, uint64_t user);
struct strbuf *ui_tabs_add_s(struct ui_tabs *, uint64_t user, struct rgba fg);

enum ui_tabs_ev : uint8_t { ui_tabs_ev_nil = 0, ui_tabs_ev_close, ui_tabs_ev_select };
enum ui_tabs_ev ui_tabs_event(struct ui_tabs *);
void ui_tabs_render(struct ui_tabs *, struct ui_layout *);
