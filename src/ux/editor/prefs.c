/* prefs.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tables
// -----------------------------------------------------------------------------

constexpr unit ux_prefs_w        = 720;
constexpr unit ux_prefs_h        = 520;
constexpr unit ux_prefs_min_w    = 600;
constexpr unit ux_prefs_min_h    = 460;
constexpr unit ux_prefs_lbl_w    = 104;
constexpr unit ux_prefs_list_w   = 230;
constexpr uint64_t ux_prefs_builtin_base = 1000U;

enum ux_prefs_tab : uint64_t
{
    ux_prefs_tab_general = 1,
    ux_prefs_tab_presets = 2,
    ux_prefs_tab_layers  = 3,
};

static const struct ux_grid_form_ids ux_prefs_form_ids = {
    .mode_grid    = "prefs_mode_grid",
    .mode_print   = "prefs_mode_print",
    .w            = "prefs_w",
    .h            = "prefs_h",
    .swap         = "prefs_swap",
    .paper        = "prefs_paper",
    .paper_unit   = "prefs_paper_unit",
    .paper_w      = "prefs_paper_w",
    .paper_h      = "prefs_paper_h",
    .paper_swap   = "prefs_paper_swap",
    .margin       = "prefs_margin",
    .kind         = "prefs_kind",
    .cell_scale   = "prefs_cell_scale",
    .unit         = "prefs_unit",
    .cell_in_1    = "prefs_cell_in_1",
    .cell_in_half = "prefs_cell_in_half",
    .cell_in      = "prefs_cell_in",
    .ppi_70       = "prefs_ppi_70",
    .ppi_100      = "prefs_ppi_100",
    .ppi_140      = "prefs_ppi_140",
    .ppi_150      = "prefs_ppi_150",
    .ppi_300      = "prefs_ppi_300",
    .ppi          = "prefs_ppi",
};

static const struct ui_dropdown_item ux_prefs_slot_items[map_layer_slots + 1U] = {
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

struct ux_prefs
{
    struct ux_editor *ed;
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

        struct ui_label lbl_units, lbl_units_note;
        struct ui_button units_imp, units_met;

        struct ui_button p_add, p_dup, p_del, p_def;
        struct ui_list presets;
        struct ui_label lbl_pname, p_summary;
        struct ui_input preset_name;

        struct ui_button add, del, up, down, reset;
        struct ui_list layers;
        struct ui_label lbl_lname, lbl_lh, lbl_lslot;
        struct ui_input layer_name, layer_h;
        struct ui_checkbox layer_inf, layer_print;
        struct ui_dropdown layer_slot;

        struct ui_sep sep;
        struct ui_label error;
        struct ui_button cancel, apply;
    } ui;
};

static void ux_prefs_modal_event(struct ui_modal *);
static void ux_prefs_modal_dismiss(struct ui_modal *);

static void ux_prefs_build_presets_tab(struct ux_prefs *, struct ui_panel *);
static void ux_prefs_open_presets(struct ux_prefs *);
static void ux_prefs_on_units_changed(struct ux_prefs *);
static void ux_prefs_event_presets(struct ux_prefs *);
static const char *ux_prefs_validate_presets(struct ux_prefs *);
static void ux_prefs_sync_default_name(struct ux_prefs *);

static void ux_prefs_build_layers_tab(struct ux_prefs *);
static void ux_prefs_open_layers(struct ux_prefs *);
static void ux_prefs_event_layers(struct ux_prefs *);
static const char *ux_prefs_validate_layers(struct ux_prefs *);

static const struct ui_modal_ops ux_prefs_modal_ops = {
    .event = ux_prefs_modal_event,
    .dismiss = ux_prefs_modal_dismiss,
};


// -----------------------------------------------------------------------------
// shared modal helpers & general tab
// -----------------------------------------------------------------------------

static bool ux_prefs_owns_menu(const struct ux_prefs *pr)
{
    return ux_grid_form_owns_menu(&pr->form)
        || ui_menu_is_open(&pr->ui.layer_slot);
}

static void ux_prefs_sync_units_ui(struct ux_prefs *pr)
{
    ui_button_set_checked(&pr->ui.units_imp, pr->draft_presets.units == map_units_imperial);
    ui_button_set_checked(&pr->ui.units_met, pr->draft_presets.units == map_units_metric);
}

static void ux_prefs_sync_tabs(struct ux_prefs *pr)
{
    uint64_t tab = ui_tabs_selected(&pr->ui.tabs);
    struct ui_layout_tree *tree = ui_modal_layout(&pr->modal);
    ui_node_visible(tree, pr->node_general, tab == ux_prefs_tab_general);
    ui_node_visible(tree, pr->node_presets, tab == ux_prefs_tab_presets);
    ui_node_visible(tree, pr->node_layers, tab == ux_prefs_tab_layers);
}

static void ux_prefs_validate(struct ux_prefs *pr)
{
    const char *err = ux_prefs_validate_presets(pr);
    if (!err) err = ux_prefs_validate_layers(pr);

    pr->valid = (err == nullptr);
    strbuf_set_cstr(ui_set(&pr->ui.error), err ? err : "");
    ui_widget_disabled(&pr->ui.apply, !pr->valid);
}

static void ux_prefs_event_general(struct ux_prefs *pr)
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
        ux_prefs_sync_units_ui(pr);
        ux_prefs_on_units_changed(pr);
    }
}

static void ux_prefs_apply(struct ux_prefs *pr)
{
    ux_prefs_validate(pr);
    if (!pr->valid) return;

    for (size_t i = 0; i < pr->draft_presets.user.len; ++i) {
        struct str trimmed = str_trim(strbuf_str(&pr->draft_presets.user.v[i].name));
        strbuf_set(&pr->draft_presets.user.v[i].name, trimmed);
    }
    ux_prefs_sync_default_name(pr);

    map_preset_cfg_copy(&pr->ed->presets, &pr->draft_presets);
    map_layer_def_arr_copy(&pr->ed->default_layers, &pr->draft_layers);
    if (pr->ed->map)
        map_layer_def_arr_copy(&pr->ed->map->default_layers, &pr->ed->default_layers);

    (void) ux_editor_save_cfg(pr->ed);
    ui_modal_close(&pr->modal);
    ux_editor_bump_view(pr->ed);
}

static void ux_prefs_modal_dismiss(struct ui_modal *m)
{
    struct ux_prefs *pr = ux_editor()->prefs;
    if (pr && &pr->modal == m && ux_prefs_owns_menu(pr))
        ui_menu_close_popup();
}

static void ux_prefs_modal_event(struct ui_modal *m)
{
    struct ux_editor *ed = ux_editor();
    struct ux_prefs *pr = ed->prefs;
    assert(pr && &pr->modal == m);

    if (ui_button_event(&pr->ui.cancel)) { ui_modal_close(&pr->modal); return; }
    if (ui_button_event(&pr->ui.apply))  { ux_prefs_apply(pr); return; }

    if (ui_tabs_event(&pr->ui.tabs) == ui_tabs_ev_select)
        ux_prefs_sync_tabs(pr);

    uint64_t cur_tab = ui_tabs_selected(&pr->ui.tabs);
    if (cur_tab == ux_prefs_tab_general)      ux_prefs_event_general(pr);
    else if (cur_tab == ux_prefs_tab_presets) ux_prefs_event_presets(pr);
    else                                      ux_prefs_event_layers(pr);

    ux_prefs_validate(pr);
}


// -----------------------------------------------------------------------------
// layout & lifecycle
// -----------------------------------------------------------------------------

static void ux_prefs_build_layout(struct ux_prefs *pr)
{
    struct ui_panel *panel = ui_modal_panel(&pr->modal);
    ui_layout_build(panel) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_item(&pr->ui.tabs, .w = ui_grow(1));

            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md,
                   .handle = &pr->node_general) {
                ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                        .align = ui_align_center,
                        .cols = { ui_px(ux_prefs_lbl_w), ui_grow(1) }) {
                    ui_item(&pr->ui.lbl_units);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&pr->ui.units_imp, .w = ui_grow(1));
                        ui_item(&pr->ui.units_met, .w = ui_grow(1));
                    }
                }
                ui_item(&pr->ui.lbl_units_note, .w = ui_grow(1));
                ui_spacer();
            }

            ux_prefs_build_presets_tab(pr, panel);
            ux_prefs_build_layers_tab(pr);

            ui_item(&pr->ui.sep, .w = ui_grow(1));
            ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&pr->ui.error);
                ui_spacer();
                ui_item(&pr->ui.cancel);
                ui_item(&pr->ui.apply);
            }
        }
    }
}

static struct ux_prefs *ux_prefs_alloc(struct ux_editor *ed)
{
    struct ux_prefs *pr = mem_alloc_t(pr);
    *pr = (struct ux_prefs) {
        .ed = ed,
        .sel_builtin_id = map_preset_default_id,
        .node_general = ui_node_nil,
        .node_presets = ui_node_nil,
        .node_layers = ui_node_nil,
        .modal = ui_modal(
                .title = "Preferences & Presets", .id = "prefs",
                .size = make_dim(ux_prefs_w, ux_prefs_h),
                .min_size = make_dim(ux_prefs_min_w, ux_prefs_min_h),
                .closable = true, .resizable = true, .ops = &ux_prefs_modal_ops),
        .ui = {
            .tabs           = ui_tabs(.id = "prefs_tabs"),
            .lbl_units      = ui_label(.text = "Unit System", .variant = ui_label_small),
            .lbl_units_note = ui_label(.text = "Print sizes use in/mm; drawing tools use grid cells; resolution stays in PPI.", .variant = ui_label_muted),
            .units_imp      = ui_button(.text = "Imperial (in, ft)", .toggle = true, .id = "prefs_units_imperial"),
            .units_met      = ui_button(.text = "Metric (mm, m)",    .toggle = true, .id = "prefs_units_metric"),
            .p_add          = ui_button(.text = "New", .icon = icon_plus, .id = "prefs_preset_add", .tooltip = "Create new user preset"),
            .p_dup          = ui_button(.text = "Duplicate", .icon = icon_copy, .id = "prefs_preset_dup", .tooltip = "Duplicate selected preset"),
            .p_del          = ui_button(.text = "Delete", .icon = icon_trash, .id = "prefs_preset_del", .tooltip = "Delete selected user preset"),
            .p_def          = ui_button(.text = "Set Default", .icon = icon_star, .id = "prefs_preset_default", .tooltip = "Use selected preset as New Map default"),
            .presets        = ui_list(.id = "prefs_presets_list"),
            .lbl_pname      = ui_label(.text = "Preset Name", .variant = ui_label_small),
            .preset_name    = ui_input(.max_len = map_name_max, .id = "prefs_preset_name"),
            .p_summary      = ui_label(.str = ui_str_buf_new(96), .variant = ui_label_mono_sm, .id = "prefs_preset_summary"),

            .add            = ui_button(.text = "Add", .icon = icon_plus, .id = "prefs_layer_add", .tooltip = "Add default layer"),
            .del            = ui_button(.text = "Remove", .icon = icon_trash, .id = "prefs_layer_del", .tooltip = "Remove selected layer"),
            .up             = ui_button(.icon = icon_chevron_up, .id = "prefs_layer_up", .tooltip = "Move layer up"),
            .down           = ui_button(.icon = icon_chevron_down, .id = "prefs_layer_down", .tooltip = "Move layer down"),
            .reset          = ui_button(.text = "Reset Defaults", .icon = icon_refresh, .id = "prefs_layer_reset", .tooltip = "Reset to built-in default layers"),
            .layers         = ui_list(.id = "prefs_layers_list"),
            .lbl_lname      = ui_label(.text = "Layer Name",    .variant = ui_label_small),
            .lbl_lh         = ui_label(.text = "Shadow Height", .variant = ui_label_small),
            .lbl_lslot      = ui_label(.text = "Shortcut Slot", .variant = ui_label_small),
            .layer_name     = ui_input(.max_len = map_name_max, .id = "prefs_layer_name"),
            .layer_h        = ui_input(.mono = true, .max_len = 24, .id = "prefs_layer_height"),
            .layer_inf      = ui_checkbox(.text = "\xe2\x88\x9e (Infinite)", .id = "prefs_layer_inf"),
            .layer_slot     = ui_dropdown(.items = ux_prefs_slot_items, .len = array_len(ux_prefs_slot_items), .id = "prefs_layer_slot"),
            .layer_print    = ui_checkbox(.text = "Printable", .id = "prefs_layer_printable"),
            .sep            = ui_sep(),
            .error          = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_error, .id = "prefs_error"),
            .cancel         = ui_button(.text = "Cancel", .id = "prefs_cancel"),
            .apply          = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "prefs_apply"),
        },
    };

    ux_grid_form_init(&pr->form, &ux_prefs_form_ids, (struct ux_grid_form_opts) {
        .has_sizing = true,
        .live_edit = false,
        .unit_w = 88,
    });

    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, ux_prefs_tab_general), "General");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, ux_prefs_tab_presets), "Map Presets");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, ux_prefs_tab_layers), "Default Layers");
    ui_tabs_select(&pr->ui.tabs, ux_prefs_tab_general);

    ux_prefs_build_layout(pr);
    return pr;
}


// -----------------------------------------------------------------------------
// editor hooks
// -----------------------------------------------------------------------------

static void ux_prefs_free(struct ux_editor *ed)
{
    if (!ed || !ed->prefs) return;
    if (ux_prefs_owns_menu(ed->prefs)) ui_menu_close_popup();
    ux_grid_form_free(&ed->prefs->form);
    ui_modal_free(&ed->prefs->modal);
    map_preset_cfg_free(&ed->prefs->draft_presets);
    map_layer_def_arr_free(&ed->prefs->draft_layers);
    mem_free(ed->prefs);
    ed->prefs = nullptr;
}

static void ux_prefs_close(struct ux_editor *ed)
{
    if (!ed || !ed->prefs) return;
    if (ux_prefs_owns_menu(ed->prefs)) ui_menu_close_popup();
    ui_modal_close(&ed->prefs->modal);
}

static void ux_prefs_open(struct ux_editor *ed, uint64_t tab_id)
{
    if (!ed->prefs) ed->prefs = ux_prefs_alloc(ed);
    struct ux_prefs *pr = ed->prefs;
    if (ui_modal_is_open(&pr->modal)) return;

    ui_menu_close_popup();
    ui_color_close_popup();

    map_preset_cfg_copy(&pr->draft_presets, &ed->presets);
    ux_prefs_sync_units_ui(pr);
    ux_prefs_open_presets(pr);

    map_layer_def_arr_copy(&pr->draft_layers, &ed->default_layers);
    ux_prefs_open_layers(pr);

    if (tab_id < ux_prefs_tab_general || tab_id > ux_prefs_tab_layers)
        tab_id = ux_prefs_tab_general;
    ui_tabs_select(&pr->ui.tabs, tab_id);
    ux_prefs_sync_tabs(pr);
    ux_prefs_validate(pr);
    (void) ui_modal_open(&pr->modal);
}

static struct rect ux_prefs_elem(const struct ux_editor *ed, struct str elem)
{
    const struct ux_prefs *pr = ed ? ed->prefs : nullptr;
    if (!pr || !ui_modal_is_open(&pr->modal)) return rect_nil();
    if (str_eq(elem, str_lit("menu")) && ux_prefs_owns_menu(pr))
        return ui_menu_rect(0);
    if (str_eq(elem, str_lit("prefs_tab_general")))
        return ui_tabs_tab_rect(&pr->ui.tabs, ux_prefs_tab_general);
    if (str_eq(elem, str_lit("prefs_tab_presets")))
        return ui_tabs_tab_rect(&pr->ui.tabs, ux_prefs_tab_presets);
    if (str_eq(elem, str_lit("prefs_tab_layers")))
        return ui_tabs_tab_rect(&pr->ui.tabs, ux_prefs_tab_layers);
    return ui_modal_elem(&pr->modal, elem);
}

static void ux_prefs_elem_list(const struct ux_editor *ed, ui_id_arr *out)
{
    const struct ux_prefs *pr = ed ? ed->prefs : nullptr;
    if (!pr || !ui_modal_is_open(&pr->modal)) return;
    ui_modal_list_ids(&pr->modal, out);

    static const char *const extras[] = {
        "menu", "prefs_tab_general", "prefs_tab_presets", "prefs_tab_layers",
    };
    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = ux_prefs_elem(ed, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
}
