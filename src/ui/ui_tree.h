/* ui_tree.h
   Rémi Attab (remi.attab@gmail.com), 23 Oct 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tree
// -----------------------------------------------------------------------------

typedef uint32_t ui_tree_node;
constexpr ui_tree_node ui_tree_node_nil = UINT32_MAX;

struct ui_tree_thumb
{
    uint32_t tex;     // 0 -> render node->icon fallback
    struct uv uv;
    uint32_t src_w, src_h;
    bool checker;
};

struct ui_tree_node
{
    bool open, leaf;
    bool selected;
    uint8_t depth;
    struct
    {
        struct
        {
            enum icon_id id;
            bool clickable;
            bool muted;
        } left;
        enum icon_id right;
    } icon;
    struct
    {
        enum icon_id id;
        struct rgba tint;
    } badge;
    struct ui_tree_thumb thumb;
    struct strbuf str;
    struct strbuf meta;
    uint64_t user;
    ui_tree_node parent;
};

struct ui_tree_add_opts
{
    enum icon_id icon;
    enum icon_id icon_right;
    enum icon_id badge;
    struct rgba badge_tint;
    bool icon_clickable;
    bool icon_muted;
    bool selected;
    struct ui_tree_thumb thumb;
    const char *meta;
};

enum ui_tree_drop_pos : uint8_t
{
    ui_tree_drop_none = 0,
    ui_tree_drop_before,
    ui_tree_drop_into,
    ui_tree_drop_after,
};

struct ui_tree_drop
{
    uint64_t src_user;
    uint64_t dst_user;
    enum ui_tree_drop_pos pos;
};

struct ui_tree_opts
{
    const struct ui_tree_style *style;
    unit row_h;
    bool multi_select;
    bool draggable;
    bool measure_width;
    const char *id;
    const char *tooltip;
};

struct ui_tree
{
    struct ui_widget w;
    const struct ui_tree_style *s;
    unit row_h;
    bool measure_width;

    struct ui_scroll scroll;
    arr(struct ui_tree_node) nodes;

    uint64_t selected;
    struct { uint64_t user; enum ev_mods mods; } click;
    uint64_t icon_id;
    bool activated;
    struct hset *open, *path;
    struct { bool enabled; struct hset *set; } multi;

    struct
    {
        bool enabled, pending, active;
        uint64_t src_user;
        struct pos start;
        ui_tree_node dst_node;
        enum ui_tree_drop_pos pos;
        struct ui_tree_drop dropped;
    } drag;
};

static_assert(offsetof(struct ui_tree, w) == 0);

[[nodiscard]] struct ui_tree ui_tree_new(struct ui_tree_opts);
#define ui_tree(...) ui_tree_new((struct ui_tree_opts) { __VA_ARGS__ })

void ui_tree_free(struct ui_tree *);

struct ui_tree_node *ui_tree_at(struct ui_tree *, ui_tree_node);
ui_tree_node ui_tree_user(struct ui_tree *, uint64_t user);

void ui_tree_deselect(struct ui_tree *);
ui_tree_node ui_tree_select(struct ui_tree *, uint64_t user);
void ui_tree_set_multi(struct ui_tree *, const uint64_t *ids, size_t len);
uint64_t ui_tree_selected(const struct ui_tree *);
uint64_t ui_tree_clicked(const struct ui_tree *);
enum ev_mods ui_tree_click_mods(const struct ui_tree *);
uint64_t ui_tree_icon_id(const struct ui_tree *);
bool ui_tree_activated(const struct ui_tree *);
bool ui_tree_dropped(const struct ui_tree *, struct ui_tree_drop *out);
size_t ui_tree_collect_range(
        const struct ui_tree *, uint64_t a_user, uint64_t b_user,
        uint64_t *out, size_t cap);

void ui_tree_clear(struct ui_tree *);
ui_tree_node ui_tree_index(struct ui_tree *);
struct strbuf *ui_tree_add(struct ui_tree *, ui_tree_node parent, uint64_t user);
struct strbuf *ui_tree_add_opts(
        struct ui_tree *, ui_tree_node parent, uint64_t user, struct ui_tree_add_opts);

struct ui_tree_rebuild_guard
{
    struct ui_tree *tree;
    uint64_t sel_id;
    unit scroll_y;
    bool keep_scroll;
    bool done;
};

struct ui_tree_rebuild_guard ui_tree_rebuild_begin(
        struct ui_tree *, uint64_t sel_id, bool keep_scroll);
void ui_tree_rebuild_end(struct ui_tree_rebuild_guard *);

#define ui_tree_rebuild_impl(tree_, sel_id_, keep_scroll_, ug)               \
    for (locus_cleanup(ui_tree_rebuild_end) struct ui_tree_rebuild_guard ug = \
             ui_tree_rebuild_begin((tree_), (sel_id_), (keep_scroll_));      \
         !ug.done; ug.done = true)

#define ui_tree_rebuild(tree, sel_id, keep_scroll) \
    ui_tree_rebuild_impl((tree), (sel_id), (keep_scroll), locus_unique(ui_tree_rb))

uint64_t ui_tree_event(struct ui_tree *);
void ui_tree_render(struct ui_tree *);
