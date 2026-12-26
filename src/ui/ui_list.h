/* ui_list.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// list
// -----------------------------------------------------------------------------

struct ui_list_entry
{
    struct strbuf str;
    uint64_t user;
    struct
    {
        enum icon_id left;
        struct { enum icon_id id; bool accent; } right;
    } icon;
    bool disabled;
};

struct ui_list_add_opts
{
    enum icon_id icon;
    enum icon_id icon_right;
    bool icon_right_accent;
    bool disabled;
};

enum ui_list_drop_pos : uint8_t
{
    ui_list_drop_nil = 0,
    ui_list_drop_before,
    ui_list_drop_after,
};

struct ui_list_drop
{
    uint64_t src_user;
    uint64_t dst_user;
    enum ui_list_drop_pos pos;
};

struct ui_list_opts
{
    const struct ui_list_style *style;
    unit row_h;
    enum icon_id hover_icon_right;
    bool draggable;
    const char *id;
    const char *tooltip;
};

struct ui_list
{
    struct ui_widget w;
    const struct ui_list_style *s;
    unit row_h;
    enum icon_id hover_icon_right;

    struct ui_scroll scroll;
    arr(struct ui_list_entry) entries;

    uint64_t selected;
    uint64_t icon_right_id;
    uint64_t context_id;
    bool activated;
    bool clicked;

    struct
    {
        bool enabled;
        bool pending;
        bool active;
        struct pos start;
        uint64_t src_user;
        size_t dst_row;
        enum ui_list_drop_pos pos;
        struct ui_list_drop dropped;
    } drag;
};

static_assert(offsetof(struct ui_list, w) == 0);

[[nodiscard]] struct ui_list ui_list_new(struct ui_list_opts);
#define ui_list(...) ui_list_new((struct ui_list_opts) { __VA_ARGS__ })

void ui_list_free(struct ui_list *);

void ui_list_deselect(struct ui_list *);
bool ui_list_select(struct ui_list *, uint64_t user);
uint64_t ui_list_selected(const struct ui_list *);
bool ui_list_activated(const struct ui_list *);
bool ui_list_clicked(const struct ui_list *);
uint64_t ui_list_icon_right_id(const struct ui_list *);
uint64_t ui_list_context_id(const struct ui_list *);
bool ui_list_dropped(const struct ui_list *, struct ui_list_drop *out);
void ui_list_set_icon(struct ui_list *, uint64_t user, enum icon_id icon);
void ui_list_set_icon_right(struct ui_list *, uint64_t user, enum icon_id icon, bool accent);

void ui_list_clear(struct ui_list *);
void ui_list_sync_scroll(struct ui_list *);
struct strbuf *ui_list_add(struct ui_list *, uint64_t user);
struct strbuf *ui_list_add_opts(struct ui_list *, uint64_t user, struct ui_list_add_opts);

struct ui_list_rebuild_guard
{
    struct ui_list *list;
    uint64_t sel_id;
    unit scroll_y;
    bool keep_scroll;
    bool done;
};

struct ui_list_rebuild_guard ui_list_rebuild_begin(
        struct ui_list *, uint64_t sel_id, bool keep_scroll);
void ui_list_rebuild_end(struct ui_list_rebuild_guard *);

#define ui_list_rebuild_impl(list_, sel_id_, keep_scroll_, ug)               \
    for (locus_cleanup(ui_list_rebuild_end) struct ui_list_rebuild_guard ug = \
             ui_list_rebuild_begin((list_), (sel_id_), (keep_scroll_));      \
         !ug.done; ug.done = true)

#define ui_list_rebuild(list, sel_id, keep_scroll) \
    ui_list_rebuild_impl((list), (sel_id), (keep_scroll), locus_unique(ui_list_rb))

uint64_t ui_list_event(struct ui_list *);
void ui_list_render(struct ui_list *);
