/* prefs.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared modal helpers & general tab
// -----------------------------------------------------------------------------

static void panels_prefs_sync_units_ui(struct panels_prefs *pr)
{
    ui_button_set_checked(&pr->ui.general.units.imp, pr->draft.presets.units == map_units_imperial);
    ui_button_set_checked(&pr->ui.general.units.met, pr->draft.presets.units == map_units_metric);
}

static void panels_prefs_sync_tabs(struct panels_prefs *pr)
{
    uint64_t tab = ui_tabs_selected(&pr->ui.tabs);
    struct ui_layout_tree *tree = ui_modal_layout(&pr->modal);
    ui_node_visible(tree, pr->node.general, tab == chrome_prefs_tab_general);
    ui_node_visible(tree, pr->node.presets, tab == chrome_prefs_tab_presets);
    ui_node_visible(tree, pr->node.layers, tab == chrome_prefs_tab_layers);
}

static void panels_prefs_validate(struct panels_prefs *pr)
{
    const char *err = panels_prefs_validate_presets(pr);
    if (!err) err = panels_prefs_validate_layers(pr);

    pr->valid = (err == nullptr);
    const char *shown = err ? err : pr->save_err;
    strbuf_set_cstr(ui_set(&pr->ui.error), shown ? shown : "");
    ui_widget_disabled(&pr->ui.apply, !pr->valid);
}

static void panels_prefs_event_general(struct panels_prefs *pr)
{
    bool u_changed = false;
    if (ui_button_event(&pr->ui.general.units.imp)) {
        pr->draft.presets.units = map_units_imperial;
        u_changed = true;
    }
    if (ui_button_event(&pr->ui.general.units.met)) {
        pr->draft.presets.units = map_units_metric;
        u_changed = true;
    }
    if (u_changed) {
        pr->save_err = nullptr;
        panels_prefs_sync_units_ui(pr);
        panels_prefs_on_units_changed(pr);
    }
    if (ui_color_event(&pr->ui.general.hi_tint)) {
        pr->save_err = nullptr;
        pr->draft.prefs.highlight_tint = ui_color_value(&pr->ui.general.hi_tint);
    }
    if (ui_slider_event(&pr->ui.general.gpu_cache)) {
        pr->save_err = nullptr;
        pr->draft.prefs.gpu_cache_mb = ui_slider_u32(&pr->ui.general.gpu_cache);
    }
}

static void panels_prefs_apply(struct panels_prefs *pr)
{
    pr->save_err = nullptr;
    panels_prefs_validate(pr);
    if (!pr->valid) return;

    for (size_t i = 0; i < pr->draft.presets.user.len; ++i) {
        struct str trimmed = str_trim(strbuf_str(&pr->draft.presets.user.v[i].name));
        strbuf_set(&pr->draft.presets.user.v[i].name, trimmed);
    }
    panels_prefs_sync_default_name(pr);

    if (!session_apply_prefs(&pr->draft.presets, &pr->draft.layers, &pr->draft.prefs)) {
        pr->save_err = "Failed to save preferences";
        panels_prefs_validate(pr);
        return;
    }
    chrome_hide(chrome_view_prefs);
}

static void panels_prefs_modal_event(struct ui_modal *m)
{
    struct panels_prefs *pr = chrome_state(chrome_view_prefs);
    assert(pr && &pr->modal == m);

    if (ui_button_event(&pr->ui.cancel)) { chrome_hide(chrome_view_prefs); return; }
    if (ui_button_event(&pr->ui.apply))  { panels_prefs_apply(pr); return; }

    if (ui_tabs_event(&pr->ui.tabs) == ui_tabs_ev_select) {
        pr->save_err = nullptr;
        panels_prefs_sync_tabs(pr);
    }

    uint64_t cur_tab = ui_tabs_selected(&pr->ui.tabs);
    if (cur_tab == chrome_prefs_tab_general)      panels_prefs_event_general(pr);
    else if (cur_tab == chrome_prefs_tab_presets) panels_prefs_event_presets(pr);
    else                                      panels_prefs_event_layers(pr);

    panels_prefs_validate(pr);
}

static const struct ui_modal_ops panels_prefs_modal_ops = {
    .event = panels_prefs_modal_event,
};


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
                   .handle = &pr->node.general) {
                ui_form(panels_prefs_lbl_w) {
                    ui_text("Unit System", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&pr->ui.general.units.imp, .w = ui_grow(1));
                        ui_item(&pr->ui.general.units.met, .w = ui_grow(1));
                    }
                    ui_text("Highlight Tint", .variant = ui_label_small);
                    ui_item(&pr->ui.general.hi_tint, .w = ui_grow(1));
                    ui_text("Texture Cache", .variant = ui_label_small);
                    ui_item(&pr->ui.general.gpu_cache, .w = ui_grow(1));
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
    ui_modal_free(&pr->modal);
    map_preset_cfg_free(&pr->draft.presets);
    map_layer_def_arr_free(&pr->draft.layers);
    mem_free(pr);
}

static void panels_prefs_show_arg(void *state, uint64_t tab_id)
{
    struct panels_prefs *pr = state;
    pr->save_err = nullptr;

    map_preset_cfg_copy(&pr->draft.presets, session_presets());
    panels_prefs_sync_units_ui(pr);
    panels_prefs_open_presets(pr);

    map_layer_def_arr_copy(&pr->draft.layers, session_default_layers());
    panels_prefs_open_layers(pr);

    pr->draft.prefs = *session_prefs();
    ui_color_set(&pr->ui.general.hi_tint, pr->draft.prefs.highlight_tint);
    ui_slider_set(&pr->ui.general.gpu_cache, (double) pr->draft.prefs.gpu_cache_mb);

    if (tab_id < chrome_prefs_tab_general || tab_id > chrome_prefs_tab_layers)
        tab_id = chrome_prefs_tab_general;
    ui_tabs_select(&pr->ui.tabs, tab_id);
    panels_prefs_sync_tabs(pr);
    panels_prefs_validate(pr);
}

static struct rect panels_prefs_elem(void *state, struct str elem)
{
    const struct panels_prefs *pr = state;
    if (str_eq(elem, str_lit("prefs_tab_general")))
        return ui_tabs_tab_rect(&pr->ui.tabs, chrome_prefs_tab_general);
    if (str_eq(elem, str_lit("prefs_tab_presets")))
        return ui_tabs_tab_rect(&pr->ui.tabs, chrome_prefs_tab_presets);
    if (str_eq(elem, str_lit("prefs_tab_layers")))
        return ui_tabs_tab_rect(&pr->ui.tabs, chrome_prefs_tab_layers);
    return rect_nil();
}

static void panels_prefs_elem_list(void *state, ui_id_arr *out)
{
    const struct panels_prefs *pr = state;
    static const struct
    {
        const char *id;
        enum chrome_prefs_tab tab;
    } tabs[] = {
        { "prefs_tab_general", chrome_prefs_tab_general },
        { "prefs_tab_presets", chrome_prefs_tab_presets },
        { "prefs_tab_layers",  chrome_prefs_tab_layers  },
    };
    for (size_t i = 0; i < array_len(tabs); ++i) {
        struct rect r = ui_tabs_tab_rect(&pr->ui.tabs, tabs[i].tab);
        if (r.w > 0 && r.h > 0) arr_push(out, tabs[i].id);
    }
}

static void panels_prefs_init(struct chrome_view_state *state)
{
    struct panels_prefs *pr = mem_alloc_t(pr);
    *pr = (struct panels_prefs) {
        .sel_preset = { .builtin_id = map_preset_default_id },
        .node = {
            .general = ui_node_nil,
            .presets = ui_node_nil,
            .layers = ui_node_nil,
        },
        .modal = ui_modal(
                .title = "Preferences & Presets", .id = "prefs",
                .size = make_dim(panels_prefs_w, panels_prefs_h),
                .min_size = make_dim(panels_prefs_min_w, panels_prefs_min_h),
                .closable = true, .resizable = true, .ops = &panels_prefs_modal_ops),
        .ui = {
            .tabs = ui_tabs(.id = "tabs"),
            .general = {
                .units = {
                    .imp = ui_button(.text = "Imperial (in, ft)", .toggle = true, .id = "units_imperial"),
                    .met = ui_button(.text = "Metric (mm, m)",    .toggle = true, .id = "units_metric"),
                },
                .hi_tint   = ui_color(.value = map_default_highlight_tint, .alpha = true, .show_hex = true, .id = "hi_tint"),
                .gpu_cache = ui_slider(
                        .value = (double) map_prefs_gpu_cache_def_mb,
                        .min = (double) map_prefs_gpu_cache_min_mb,
                        .max = (double) map_prefs_gpu_cache_max_mb,
                        .step = 64.0, .precision = 0, .unit = " MiB", .id = "gpu_cache"),
            },
            .presets = {
                .add     = ui_button(.text = "New", .icon = icon_plus, .id = "preset_add", .tooltip = "Create new user preset"),
                .dup     = ui_button(.text = "Duplicate", .icon = icon_copy, .id = "preset_dup", .tooltip = "Duplicate selected preset"),
                .del     = ui_button(.text = "Delete", .icon = icon_trash, .id = "preset_del", .tooltip = "Delete selected user preset"),
                .def     = ui_button(.text = "Set Default", .icon = icon_star, .id = "preset_default", .tooltip = "Use selected preset as New Map default"),
                .list    = ui_list(.id = "presets_list"),
                .name    = ui_input(.max_len = map_name_max, .id = "preset_name"),
                .summary = ui_label(.str = ui_str_buf_new(96), .variant = ui_label_mono_sm, .id = "preset_summary"),
            },
            .layers = {
                .add   = ui_button(.text = "Add", .icon = icon_plus, .id = "layer_add", .tooltip = "Add default layer"),
                .del   = ui_button(.text = "Remove", .icon = icon_trash, .id = "layer_del", .tooltip = "Remove selected layer"),
                .up    = ui_button(.icon = icon_chevron_up, .id = "layer_up", .tooltip = "Move layer up"),
                .down  = ui_button(.icon = icon_chevron_down, .id = "layer_down", .tooltip = "Move layer down"),
                .reset = ui_button(.text = "Reset Defaults", .icon = icon_refresh, .id = "layer_reset", .tooltip = "Reset to built-in default layers"),
                .list  = ui_list(.id = "layers_list"),
                .name  = ui_input(.max_len = map_name_max, .id = "layer_name"),
                .h     = ui_input(.mono = true, .max_len = 24, .id = "layer_height"),
                .inf   = ui_checkbox(.text = "\xe2\x88\x9e (Infinite)", .id = "layer_inf"),
                .slot  = ui_dropdown(.items = panels_prefs_slot_items, .len = array_len(panels_prefs_slot_items), .id = "layer_slot"),
                .print = ui_checkbox(.text = "Printable", .id = "layer_printable"),
            },
            .error  = ui_label(.str = ui_str_buf_new(64), .variant = ui_label_error, .id = "error"),
            .cancel = ui_button(.text = "Cancel", .id = "cancel"),
            .apply  = ui_button(.text = "Apply", .variant = ui_btn_primary, .id = "apply"),
        },
    };

    panels_grid_form_init(&pr->form, (struct panels_grid_form_opts) {
        .has_sizing = true,
        .live_edit = false,
        .unit_w = 88,
    });

    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_general), "General");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_presets), "Map Presets");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_layers), "Default Layers");
    ui_tabs_select(&pr->ui.tabs, chrome_prefs_tab_general);

    panels_prefs_build_layout(pr);

    *state = (struct chrome_view_state) {
        .state = pr,
        .view = chrome_view_prefs,
        .modal = &pr->modal,
        .fn = {
            .free = panels_prefs_free,
            .show_arg = panels_prefs_show_arg,
            .elem = panels_prefs_elem,
            .elem_list = panels_prefs_elem_list,
        },
    };
}
