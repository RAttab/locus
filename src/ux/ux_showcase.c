/* ux_showcase.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_showcase_free(void *);
static void ux_showcase_show(void *);
static void ux_showcase_hide(void *);
static void ux_showcase_event(void *);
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
    ui_block body_widgets;
    ui_block body_info;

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
    strbuf_set_cstr(
            ui_tree_add_opts(tree, ui_tree_node_nil, next_id++,
                (struct ui_tree_add_opts) { .icon = icon_layers }),
            "Map");

    uint64_t select_id = 0;
    uint64_t expand_ids[array_len(groups)] = {0};

    for (size_t g = 0; g < array_len(groups); ++g) {
        ui_tree_node grp = ui_tree_index(tree);
        strbuf_set_cstr(
                ui_tree_add_opts(tree, root, next_id++,
                    (struct ui_tree_add_opts) { .icon = icon_folder }),
                groups[g].name);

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
            "Showcase");

    struct ux_showcase *sc = mem_alloc_t(sc);
    *sc = (struct ux_showcase) {
        .panel = panel,
        .body_widgets = ui_block_nil,
        .body_info = ui_block_nil,
        .tabs = ui_tabs(.id = "tabs"),
        .label = ui_label(.text = "Controls", .variant = ui_label_bold, .id = "label"),
        .count = ui_label(.str = ui_str_v(ux_showcase_count_width), .variant = ui_label_mono, .id = "count"),
        .button = ui_button(
                .text = "Apply", .variant = ui_btn_primary,
                .id = "button", .tooltip = "Apply changes and increment counter"),
        .disabled = ui_button(.text = "Disabled", .id = "disabled"),
        .link = ui_link(.text = "Reset", .id = "link", .tooltip = "Reset counter to zero"),
        .input = ui_input(.placeholder = "Map name", .value = "Dungeon Level 1", .id = "input"),
        .list_hdr = ui_label(.text = "Palette", .variant = ui_label_bold),
        .list = ui_list(.id = "list"),
        .tree_hdr = ui_label(.text = "Layers", .variant = ui_label_bold),
        .tree = ui_tree(.id = "tree"),
        .info = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_small, .id = "info"),
        .clicks = 42,
    };

    ui_widget_disable(&sc->disabled);

    strbuf_set_cstr(ui_tabs_add(&sc->tabs, ux_showcase_tab_widgets), "Widgets");
    strbuf_set_cstr(ui_tabs_add(&sc->tabs, ux_showcase_tab_info), "Info");
    ui_tabs_select(&sc->tabs, ux_showcase_tab_widgets);

    ux_showcase_populate_list(&sc->list);
    ux_showcase_populate_tree(&sc->tree);

    ui_layout_build(panel) {
        ui_item(&sc->tabs);

        ui_col(.gap = ui_st.gap.md, .h = ui_grow(1), .handle = &sc->body_widgets) {
            ui_row(.gap = ui_st.gap.sm, .align = ui_align_center) {
                ui_item(&sc->label);
                ui_spacer();
                ui_item(&sc->count);
                ui_item(&sc->link);
            }
            ui_grid(2, .gap = ui_st.gap.sm, .cols = { ui_grow(1), ui_grow(1) }) {
                ui_item(&sc->button);
                ui_item(&sc->disabled);
            }
            ui_item(&sc->input, .w = ui_grow(1));
            ui_item(&sc->list_hdr);
            ui_item(&sc->list, .w = ui_grow(1), .h = ui_grow(1));
            ui_item(&sc->tree_hdr);
            ui_item(&sc->tree, .w = ui_grow(1), .h = ui_grow(1));
        }

        ui_col(.gap = ui_st.gap.md, .h = ui_grow(1), .hidden = true, .handle = &sc->body_info) {
            ui_item(&sc->info, .w = ui_grow(1));
        }
    }

    ux_showcase_update(sc);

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
            .elem = ux_showcase_elem,
        },
    };
}

static void ux_showcase_free(void *state)
{
    struct ux_showcase *sc = state;
    ui_panel_free(sc->panel);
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
    ui_block_visible(&sc->panel->layout, sc->body_widgets, widgets);
    ui_block_visible(&sc->panel->layout, sc->body_info, !widgets);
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
}


// -----------------------------------------------------------------------------
// elem
// -----------------------------------------------------------------------------

static struct rect ux_showcase_elem(void *state, struct str elem)
{
    struct ux_showcase *sc = state;
    if (str_eq(elem, str_lit("tab_widgets")))
        return ui_tabs_tab_rect(&sc->tabs, ux_showcase_tab_widgets);
    if (str_eq(elem, str_lit("tab_info")))
        return ui_tabs_tab_rect(&sc->tabs, ux_showcase_tab_info);
    return rect_nil();
}
