/* prefs.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit panels_prefs_w        = 720;
constexpr unit panels_prefs_h        = 520;
constexpr unit panels_prefs_min_w    = 600;
constexpr unit panels_prefs_min_h    = 460;
constexpr unit panels_prefs_lbl_w    = 104;
constexpr unit panels_prefs_list_w   = 230;
constexpr uint64_t panels_prefs_builtin_base = 1000U;

static const struct ui_dropdown_item panels_prefs_slot_items[map_layer_slots + 1U] = {
    { .id = 1,  .text = "None" },
    { .id = 2,  .text = "1"    },
    { .id = 3,  .text = "2"    },
    { .id = 4,  .text = "3"    },
    { .id = 5,  .text = "4"    },
    { .id = 6,  .text = "5"    },
    { .id = 7,  .text = "6"    },
    { .id = 8,  .text = "7"    },
    { .id = 9,  .text = "8"    },
    { .id = 10, .text = "9"    },
    { .id = 11, .text = "0"    },
};

struct panels_prefs
{
    struct ui_modal modal;
    struct ux_grid_form form;

    struct map_preset_cfg draft_presets;
    bool sel_preset_is_user;
    size_t sel_preset_ix;
    enum map_preset_id sel_builtin_id;
    bool def_preset_is_user;
    size_t def_preset_user_ix;
    enum map_preset_id def_preset_builtin_id;

    map_layer_def_arr draft_layers;
    size_t sel_ix;
    bool valid;

    ui_node node_general;
    ui_node node_presets;
    ui_node node_layers;

    struct
    {
        struct ui_tabs tabs;

        struct ui_button units_imp, units_met;

        struct ui_button p_add, p_dup, p_del, p_def;
        struct ui_list presets;
        struct ui_label p_summary;
        struct ui_input preset_name;

        struct ui_button add, del, up, down, reset;
        struct ui_list layers;
        struct ui_input layer_name, layer_h;
        struct ui_checkbox layer_inf, layer_print;
        struct ui_dropdown layer_slot;

        struct ui_label error;
        struct ui_button cancel, apply;
    } ui;
};

static void panels_prefs_modal_event(struct ui_modal *);

static void panels_prefs_build_presets_tab(struct panels_prefs *, struct ui_panel *);
static void panels_prefs_open_presets(struct panels_prefs *);
static void panels_prefs_on_units_changed(struct panels_prefs *);
static void panels_prefs_event_presets(struct panels_prefs *);
static const char *panels_prefs_validate_presets(struct panels_prefs *);
static void panels_prefs_sync_default_name(struct panels_prefs *);

static void panels_prefs_build_layers_tab(struct panels_prefs *);
static void panels_prefs_open_layers(struct panels_prefs *);
static void panels_prefs_event_layers(struct panels_prefs *);
static const char *panels_prefs_validate_layers(struct panels_prefs *);

static const struct ui_modal_ops panels_prefs_modal_ops = {
    .event = panels_prefs_modal_event,
};


// -----------------------------------------------------------------------------
// shared modal helpers & general tab
// -----------------------------------------------------------------------------

static void panels_prefs_sync_units_ui(struct panels_prefs *pr)
{
    ui_button_set_checked(&pr->ui.units_imp, pr->draft_presets.units == map_units_imperial);
    ui_button_set_checked(&pr->ui.units_met, pr->draft_presets.units == map_units_metric);
}

static void panels_prefs_sync_tabs(struct panels_prefs *pr)
{
    uint64_t tab = ui_tabs_selected(&pr->ui.tabs);
    struct ui_layout_tree *tree = ui_modal_layout(&pr->modal);
    ui_node_visible(tree, pr->node_general, tab == ux_prefs_tab_general);
    ui_node_visible(tree, pr->node_presets, tab == ux_prefs_tab_presets);
    ui_node_visible(tree, pr->node_layers, tab == ux_prefs_tab_layers);
}

static void panels_prefs_validate(struct panels_prefs *pr)
{
    const char *err = panels_prefs_validate_presets(pr);
    if (!err) err = panels_prefs_validate_layers(pr);

    pr->valid = (err == nullptr);
    strbuf_set_cstr(ui_set(&pr->ui.error), err ? err : "");
    ui_widget_disabled(&pr->ui.apply, !pr->valid);
}

static void panels_prefs_event_general(struct panels_prefs *pr)
{
    bool u_changed = false;
    if (ui_button_event(&pr->ui.units_imp)) {
        pr->draft_presets.units = map_units_imperial;
        u_changed = true;
    }
    if (ui_button_event(&pr->ui.units_met)) {
        pr->draft_presets.units = map_units_metric;
        u_changed = true;
    }
    if (u_changed) {
        panels_prefs_sync_units_ui(pr);
        panels_prefs_on_units_changed(pr);
    }
}

static void panels_prefs_apply(struct panels_prefs *pr)
{
    panels_prefs_validate(pr);
    if (!pr->valid) return;

    for (size_t i = 0; i < pr->draft_presets.user.len; ++i) {
        struct str trimmed = str_trim(strbuf_str(&pr->draft_presets.user.v[i].name));
        strbuf_set(&pr->draft_presets.user.v[i].name, trimmed);
    }
    panels_prefs_sync_default_name(pr);

    (void) session_apply_prefs(&pr->draft_presets, &pr->draft_layers);
    ux_hide(ux_view_prefs);
}

static void panels_prefs_modal_event(struct ui_modal *m)
{
    struct panels_prefs *pr = ux_state(ux_view_prefs);
    assert(pr && &pr->modal == m);

    if (ui_button_event(&pr->ui.cancel)) { ux_hide(ux_view_prefs); return; }
    if (ui_button_event(&pr->ui.apply))  { panels_prefs_apply(pr); return; }

    if (ui_tabs_event(&pr->ui.tabs) == ui_tabs_ev_select)
        panels_prefs_sync_tabs(pr);

    uint64_t cur_tab = ui_tabs_selected(&pr->ui.tabs);
    if (cur_tab == ux_prefs_tab_general)      panels_prefs_event_general(pr);
    else if (cur_tab == ux_prefs_tab_presets) panels_prefs_event_presets(pr);
    else                                      panels_prefs_event_layers(pr);

    panels_prefs_validate(pr);
}


// -----------------------------------------------------------------------------
// layout & lifecycle
// -----------------------------------------------------------------------------

static void panels_prefs_build_layout(struct panels_prefs *pr)
{
    struct ui_panel *panel = ui_modal_panel(&pr->modal);
    ui_layout_build(panel) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md, .id_prefix = "prefs_") {
            ui_item(&pr->ui.tabs, .w = ui_grow(1));

            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md,
                   .handle = &pr->node_general) {
                ui_form(panels_prefs_lbl_w) {
                    ui_text("Unit System", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&pr->ui.units_imp, .w = ui_grow(1));
                        ui_item(&pr->ui.units_met, .w = ui_grow(1));
                    }
                }
                ui_text("Print sizes use in/mm; drawing tools use grid cells; resolution stays in PPI.",
                        .variant = ui_label_muted);
                ui_spacer();
            }

            panels_prefs_build_presets_tab(pr, panel);
            panels_prefs_build_layers_tab(pr);

            ui_rule();
            ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&pr->ui.error);
                ui_spacer();
                ui_item(&pr->ui.cancel);
                ui_item(&pr->ui.apply);
            }
        }
    }
}

static void panels_prefs_free(void *state)
{
    struct panels_prefs *pr = state;
    ux_grid_form_free(&pr->form);
    ui_modal_free(&pr->modal);
    map_preset_cfg_free(&pr->draft_presets);
    map_layer_def_arr_free(&pr->draft_layers);
    mem_free(pr);
}

static void panels_prefs_show_arg(void *state, uint64_t tab_id)
{
    struct panels_prefs *pr = state;

    map_preset_cfg_copy(&pr->draft_presets, session_presets());
    panels_prefs_sync_units_ui(pr);
    panels_prefs_open_presets(pr);

    map_layer_def_arr_copy(&pr->draft_layers, session_default_layers());
    panels_prefs_open_layers(pr);

    if (tab_id < ux_prefs_tab_general || tab_id > ux_prefs_tab_layers)
        tab_id = ux_prefs_tab_general;
    ui_tabs_select(&pr->ui.tabs, tab_id);
    panels_prefs_sync_tabs(pr);
    panels_prefs_validate(pr);
}

static struct rect panels_prefs_elem(void *state, struct str elem)
{
    const struct panels_prefs *pr = state;
    if (str_eq(elem, str_lit("prefs_tab_general")))
        return ui_tabs_tab_rect(&pr->ui.tabs, ux_prefs_tab_general);
    if (str_eq(elem, str_lit("prefs_tab_presets")))
        return ui_tabs_tab_rect(&pr->ui.tabs, ux_prefs_tab_presets);
    if (str_eq(elem, str_lit("prefs_tab_layers")))
        return ui_tabs_tab_rect(&pr->ui.tabs, ux_prefs_tab_layers);
    return rect_nil();
}

static void panels_prefs_elem_list(void *state, ui_id_arr *out)
{
    const struct panels_prefs *pr = state;
    static const struct
    {
        const char *id;
        enum ux_prefs_tab tab;
    } tabs[] = {
        { "prefs_tab_general", ux_prefs_tab_general },
        { "prefs_tab_presets", ux_prefs_tab_presets },
        { "prefs_tab_layers",  ux_prefs_tab_layers  },
    };
    for (size_t i = 0; i < array_len(tabs); ++i) {
        struct rect r = ui_tabs_tab_rect(&pr->ui.tabs, tabs[i].tab);
        if (r.w > 0 && r.h > 0) arr_push(out, tabs[i].id);
    }
}

static void panels_prefs_init(struct ux_view_state *state)
{
    struct panels_prefs *pr = mem_alloc_t(pr);
    *pr = (struct panels_prefs) {
        .sel_builtin_id = map_preset_default_id,
        .node_general = ui_node_nil,
        .node_presets = ui_node_nil,
        .node_layers = ui_node_nil,
        .modal = ui_modal(
                .title = "Preferences & Presets", .id = "prefs",
                .size = make_dim(panels_prefs_w, panels_prefs_h),
                .min_size = make_dim(panels_prefs_min_w, panels_prefs_min_h),
                .closable = true, .resizable = true, .ops = &panels_prefs_modal_ops),
        .ui = {
            .tabs           = ui_tabs(.id = "tabs"),
            .units_imp      = ui_button(.text = "Imperial (in, ft)", .toggle = true, .id = "units_imperial"),
            .units_met      = ui_button(.text = "Metric (mm, m)",    .toggle = true, .id = "units_metric"),
            .p_add          = ui_button(.text = "New", .icon = icon_plus, .id = "preset_add", .tooltip = "Create new user preset"),
            .p_dup          = ui_button(.text = "Duplicate", .icon = icon_copy, .id = "preset_dup", .tooltip = "Duplicate selected preset"),
            .p_del          = ui_button(.text = "Delete", .icon = icon_trash, .id = "preset_del", .tooltip = "Delete selected user preset"),
            .p_def          = ui_button(.text = "Set Default", .icon = icon_star, .id = "preset_default", .tooltip = "Use selected preset as New Map default"),
            .presets        = ui_list(.id = "presets_list"),
            .preset_name    = ui_input(.max_len = map_name_max, .id = "preset_name"),
            .p_summary      = ui_label(.str = ui_str_buf_new(96), .variant = ui_label_mono_sm, .id = "preset_summary"),

            .add            = ui_button(.text = "Add", .icon = icon_plus, .id = "layer_add", .tooltip = "Add default layer"),
            .del            = ui_button(.text = "Remove", .icon = icon_trash, .id = "layer_del", .tooltip = "Remove selected layer"),
            .up             = ui_button(.icon = icon_chevron_up, .id = "layer_up", .tooltip = "Move layer up"),
            .down           = ui_button(.icon = icon_chevron_down, .id = "layer_down", .tooltip = "Move layer down"),
            .reset          = ui_button(.text = "Reset Defaults", .icon = icon_refresh, .id = "layer_reset", .tooltip = "Reset to built-in default layers"),
            .layers         = ui_list(.id = "layers_list"),
            .layer_name     = ui_input(.max_len = map_name_max, .id = "layer_name"),
            .layer_h        = ui_input(.mono = true, .max_len = 24, .id = "layer_height"),
            .layer_inf      = ui_checkbox(.text = "\xe2\x88\x9e (Infinite)", .id = "layer_inf"),
            .layer_slot     = ui_dropdown(.items = panels_prefs_slot_items, .len = array_len(panels_prefs_slot_items), .id = "layer_slot"),
            .layer_print    = ui_checkbox(.text = "Printable", .id = "layer_printable"),
            .error          = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_error, .id = "error"),
            .cancel         = ui_button(.text = "Cancel", .id = "cancel"),
            .apply          = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "apply"),
        },
    };

    ux_grid_form_init(&pr->form, (struct ux_grid_form_opts) {
        .has_sizing = true,
        .live_edit = false,
        .unit_w = 88,
    });

    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, ux_prefs_tab_general), "General");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, ux_prefs_tab_presets), "Map Presets");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, ux_prefs_tab_layers), "Default Layers");
    ui_tabs_select(&pr->ui.tabs, ux_prefs_tab_general);

    panels_prefs_build_layout(pr);

    *state = (struct ux_view_state) {
        .state = pr,
        .view = ux_view_prefs,
        .modal = &pr->modal,
        .fn = {
            .free = panels_prefs_free,
            .show_arg = panels_prefs_show_arg,
            .elem = panels_prefs_elem,
            .elem_list = panels_prefs_elem_list,
        },
    };
}
