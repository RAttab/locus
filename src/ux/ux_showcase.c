/* ux_showcase.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_showcase_free(void *);
static void ux_showcase_show(void *);
static void ux_showcase_hide(void *);
static void ux_showcase_event(void *);
static void ux_showcase_render(void *, struct ui_layout *);
static struct rect ux_showcase_elem(void *, struct str elem);


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr unit ux_showcase_width = 340;
constexpr size_t ux_showcase_count_width = 5;

enum ux_showcase_tab : uint64_t
{
    ux_showcase_tab_widgets = 1,
    ux_showcase_tab_info    = 2,
};

struct ux_showcase
{
    struct ui_panel *panel;

    struct ui_tabs tabs;
    struct ui_label label, count;
    struct ui_button button, disabled;
    struct ui_link link;
    struct ui_input input;
    struct ui_label list_hdr, tree_hdr;
    struct ui_list list;
    struct ui_tree tree;
    struct ui_label info;

    uint64_t clicks;
};

static void ux_showcase_update(struct ux_showcase *);


// -----------------------------------------------------------------------------
// init / free
// -----------------------------------------------------------------------------

static void ux_showcase_populate_list(struct ui_list *list)
{
    static const char *const items[] = {
        "Stone Floor",
        "Brick Wall",
        "Cobblestone",
        "Marble Tile",
        "Wood Plank",
        "Dirt Path",
        "Grass Meadow",
        "Deep Water",
        "Shallow Stream",
        "Lava Flow",
        "Sand Dune",
        "Snow Drift",
        "Mossy Ruin",
        "Slate Roof",
        "Iron Gate",
        "Oak Door",
        "Torch Sconce",
        "Campfire",
        "Stone Pillar",
        "Spiral Stairs",
        "Trapdoor",
        "Secret Passage",
    };

    for (size_t i = 0; i < array_len(items); ++i)
        strbuf_set_cstr(ui_list_add(list, i + 1), items[i]);

    ui_list_select(list, 3);
}

static void ux_showcase_populate_tree(struct ui_tree *tree)
{
    static const struct
    {
        const char *name;
        const char *children[5];
        size_t len;
    } groups[] = {
        { "Terrain",  { "Grass", "Water", "Cliff", "Road", "Bridge" }, 5 },
        { "Walls",    { "Outer Keep", "Inner Hall", "Gatehouse", "Battlement" }, 4 },
        { "Props",    { "Altar", "Chest", "Table", "Bookshelf", "Barrel" }, 5 },
        { "Lighting", { "Torch 1", "Torch 2", "Brazier", "Lantern", "Moonbeam" }, 5 },
        { "Grid",     { "Major Lines", "Minor Lines" }, 2 },
    };

    uint64_t next_id = 1;
    ui_tree_node root = ui_tree_index(tree);
    strbuf_set_cstr(ui_tree_add(tree, ui_tree_node_nil, next_id++), "Map");

    uint64_t select_id = 0;
    uint64_t expand_ids[array_len(groups)] = {0};

    for (size_t g = 0; g < array_len(groups); ++g) {
        ui_tree_node grp = ui_tree_index(tree);
        strbuf_set_cstr(ui_tree_add(tree, root, next_id++), groups[g].name);

        for (size_t c = 0; c < groups[g].len; ++c) {
            uint64_t id = next_id++;
            strbuf_set_cstr(ui_tree_add(tree, grp, id), groups[g].children[c]);
            expand_ids[g] = id;
            if (g == 0 && c == 1) select_id = id;
        }
    }

    for (size_t g = 0; g < array_len(expand_ids); ++g)
        ui_tree_select(tree, expand_ids[g]);

    if (select_id) ui_tree_select(tree, select_id);
}

void ux_showcase_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(ux_showcase_width, ui_layout_inf),
            ui_str_c("showcase"));

    struct ux_showcase *sc = mem_alloc_t(sc);
    *sc = (struct ux_showcase) {
        .panel = panel,
        .tabs = ui_tabs_new(16, false),
        .label = ui_label_new_s(&ui_st.label.bold, ui_str_c("Controls")),
        .count = ui_label_new(ui_str_v(ux_showcase_count_width)),
        .button = ui_button_new(ui_str_c("Apply")),
        .disabled = ui_button_new(ui_str_c("Disabled")),
        .link = ui_link_new(ui_str_c("Reset")),
        .input = ui_input_new(panel, 28),
        .list_hdr = ui_label_new_s(&ui_st.label.bold, ui_str_c("Palette")),
        .list = ui_list_new(make_dim(ui_layout_inf, ui_layout_inf), 24),
        .tree_hdr = ui_label_new_s(&ui_st.label.bold, ui_str_c("Layers")),
        .tree = ui_tree_new(make_dim(ui_layout_inf, ui_layout_inf), 24),
        .info = ui_label_new(ui_str_v(64)),
        .clicks = 42,
    };

    ui_widget_set_dim(&sc->input, make_dim(ui_layout_inf, sc->input.w.size.h));
    ui_widget_disable(&sc->disabled);
    ui_input_set(&sc->input, "Dungeon Level 1");

    strbuf_set_cstr(ui_tabs_add(&sc->tabs, ux_showcase_tab_widgets), "widgets");
    strbuf_set_cstr(ui_tabs_add(&sc->tabs, ux_showcase_tab_info), "info");
    ui_tabs_select(&sc->tabs, ux_showcase_tab_widgets);

    ux_showcase_populate_list(&sc->list);
    ux_showcase_populate_tree(&sc->tree);
    ux_showcase_update(sc);

    void *focus[] = {
        &sc->tabs, &sc->button, &sc->disabled, &sc->link,
        &sc->input, &sc->list, &sc->tree,
    };
    ui_focus_register_n(panel, focus, array_len(focus));

    *state = (struct ux_view_state) {
        .state = sc,
        .view = ux_view_showcase,
        .slots = ux_slot_left,
        .panel = panel,
        .fn = {
            .free = ux_showcase_free,
            .show = ux_showcase_show,
            .hide = ux_showcase_hide,
            .event = ux_showcase_event,
            .render = ux_showcase_render,
            .elem = ux_showcase_elem,
        },
    };
}

static void ux_showcase_free(void *state)
{
    struct ux_showcase *sc = state;

    ui_panel_free(sc->panel);

    ui_tabs_free(&sc->tabs);
    ui_label_free(&sc->label);
    ui_label_free(&sc->count);
    ui_button_free(&sc->button);
    ui_button_free(&sc->disabled);
    ui_link_free(&sc->link);
    ui_input_free(&sc->input);
    ui_label_free(&sc->list_hdr);
    ui_list_free(&sc->list);
    ui_label_free(&sc->tree_hdr);
    ui_tree_free(&sc->tree);
    ui_label_free(&sc->info);

    mem_free(sc);
}


// -----------------------------------------------------------------------------
// show / hide
// -----------------------------------------------------------------------------

static void ux_showcase_show(void *state)
{
    struct ux_showcase *sc = state;
    ux_showcase_update(sc);
    ui_input_focus(&sc->input);
}

static void ux_showcase_hide(void *)
{
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// update
// -----------------------------------------------------------------------------

static void ux_showcase_update_visibility(struct ux_showcase *sc)
{
    bool widgets = ui_tabs_selected(&sc->tabs) == ux_showcase_tab_widgets;

    void *primary[] = {
        &sc->label, &sc->count, &sc->button, &sc->disabled,
        &sc->link, &sc->input, &sc->list_hdr, &sc->list,
        &sc->tree_hdr, &sc->tree,
    };
    ui_widget_visible_n(primary, array_len(primary), widgets);
    ui_widget_visible(&sc->info, !widgets);
}

static void ux_showcase_update(struct ux_showcase *sc)
{
    strbuf_utoa(
            strbuf_clear(ui_set(&sc->count)),
            sc->clicks,
            ux_showcase_count_width);

    strbuf_setf(
            ui_set(&sc->info),
            "Tab: info | Clicks: %lu | List: %lu | Tree: %lu",
            sc->clicks, sc->list.selected, sc->tree.selected);

    ux_showcase_update_visibility(sc);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static void ux_showcase_event(void *state)
{
    struct ux_showcase *sc = state;

    if (ui_tabs_event(&sc->tabs) == ui_tabs_ev_select)
        ux_showcase_update(sc);

    if (ui_button_event(&sc->button)) {
        sc->clicks++;
        ux_showcase_update(sc);
        ux_log(st_info, "showcase apply (%lu)", sc->clicks);
    }

    (void) ui_button_event(&sc->disabled);

    if (ui_link_event(&sc->link)) {
        sc->clicks = 0;
        ux_showcase_update(sc);
        ux_log(st_info, "showcase reset");
    }

    if (ui_input_event(&sc->input))
        ux_log(st_info, "showcase input: %s", strbuf_cstr(&sc->input.buf));

    bool list_ev = ui_list_event(&sc->list);
    bool tree_ev = ui_tree_event(&sc->tree);
    if (list_ev || tree_ev)
        ux_showcase_update(sc);

    if (ui_widget_hover(&sc->button))
        ui_tooltip_set(sc->button.w.r, ui_str_c("Apply changes and increment counter"));
    else if (ui_widget_hover(&sc->link))
        ui_tooltip_set(sc->link.w.r, ui_str_c("Reset counter to zero"));
    else if (ev_mouse_in(sc->panel->w.r))
        ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ux_showcase_render(void *state, struct ui_layout *layout)
{
    struct ux_showcase *sc = state;

    ui_tabs_render(&sc->tabs, layout);
    ui_layout_next_row(layout);
    ui_layout_sep_y(layout, 4);

    if (ui_tabs_selected(&sc->tabs) != ux_showcase_tab_widgets) {
        ui_label_render(&sc->info, layout);
        ui_layout_next_row(layout);
        return;
    }

    ui_label_render(&sc->label, layout);
    ui_layout_dir_hori(layout, ui_layout_right_left);
    ui_link_render(&sc->link, layout);
    ui_layout_sep_col(layout);
    ui_label_render(&sc->count, layout);
    ui_layout_dir_hori(layout, ui_layout_left_right);
    ui_layout_next_row(layout);
    ui_layout_sep_y(layout, 4);

    ui_button_render(&sc->button, layout);
    ui_layout_sep_col(layout);
    ui_button_render(&sc->disabled, layout);
    ui_layout_next_row(layout);
    ui_layout_sep_y(layout, 6);

    ui_input_render(&sc->input, layout);
    ui_layout_next_row(layout);
    ui_layout_sep_y(layout, 8);

    unit rem_h = ui_layout_remaining(layout).h;
    unit hdr_h = sc->list_hdr.w.size.h + sc->tree_hdr.w.size.h + 16;
    unit list_h = locus_max((rem_h - hdr_h) / 2, (unit) 0);
    ui_widget_set_dim(&sc->list, make_dim(ui_layout_inf, list_h));
    ui_widget_set_dim(&sc->tree, make_dim(ui_layout_inf, ui_layout_inf));

    ui_label_render(&sc->list_hdr, layout);
    ui_layout_next_row(layout);
    ui_layout_sep_y(layout, 2);
    ui_list_render(&sc->list, layout);
    ui_layout_next_row(layout);
    ui_layout_sep_y(layout, 8);

    ui_label_render(&sc->tree_hdr, layout);
    ui_layout_next_row(layout);
    ui_layout_sep_y(layout, 2);
    ui_tree_render(&sc->tree, layout);
    ui_layout_next_row(layout);
}


// -----------------------------------------------------------------------------
// elem
// -----------------------------------------------------------------------------

static struct rect ux_showcase_elem(void *state, struct str elem)
{
    struct ux_showcase *sc = state;
    if (str_eq(elem, str_lit("panel")))    return sc->panel->w.visible ? sc->panel->w.r : rect_nil();
    if (str_eq(elem, str_lit("tabs")))     return sc->tabs.w.visible ? sc->tabs.w.r : rect_nil();
    if (str_eq(elem, str_lit("label")))    return sc->label.w.visible ? sc->label.w.r : rect_nil();
    if (str_eq(elem, str_lit("count")))    return sc->count.w.visible ? sc->count.w.r : rect_nil();
    if (str_eq(elem, str_lit("button")))   return sc->button.w.visible ? sc->button.w.r : rect_nil();
    if (str_eq(elem, str_lit("disabled"))) return sc->disabled.w.visible ? sc->disabled.w.r : rect_nil();
    if (str_eq(elem, str_lit("link")))     return sc->link.w.visible ? sc->link.w.r : rect_nil();
    if (str_eq(elem, str_lit("input")))    return sc->input.w.visible ? sc->input.w.r : rect_nil();
    if (str_eq(elem, str_lit("list")))     return sc->list.w.visible ? sc->list.w.r : rect_nil();
    if (str_eq(elem, str_lit("tree")))     return sc->tree.w.visible ? sc->tree.w.r : rect_nil();
    if (str_eq(elem, str_lit("info")))     return sc->info.w.visible ? sc->info.w.r : rect_nil();
    if (str_eq(elem, str_lit("tab_widgets")) || str_eq(elem, str_lit("tab_info"))) {
        if (!sc->tabs.w.visible) return rect_nil();
        uint64_t id = str_eq(elem, str_lit("tab_widgets"))
            ? ux_showcase_tab_widgets : ux_showcase_tab_info;
        for (size_t i = 0; i < sc->tabs.list.len; ++i) {
            const struct ui_tab *tab = &sc->tabs.list.v[i];
            if (tab->user == id && !tab->hidden) {
                return make_rect(
                        tab->x, sc->tabs.w.y,
                        tab->w, locus_max(sc->tabs.w.h - sc->tabs.s.margin, (unit) 0));
            }
        }
        return rect_nil();
    }
    return rect_nil();
}
