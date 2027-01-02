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

static void panels_prefs_populate_light_quality(struct panels_prefs *pr)
{
    ui_dropdown_clear(&pr->ui.general.light_quality);

    struct engine_gpu_profile prof = engine_gpu_profile();
    locus_cleanup(strbuf_free) struct strbuf auto_lbl = {0};
    if (prof.tier != engine_gpu_tier_nil && prof.tier < engine_gpu_tier_len) {
        struct str tier_s = engine_gpu_tier_str(prof.tier);
        if (prof.short_name.len > 0) {
            strbuf_setf(&auto_lbl, "Auto (%.*s \xe2\x80\x94 %.*s)",
                    str_fmt(tier_s), str_fmt(prof.short_name));
        }
        else {
            strbuf_setf(&auto_lbl, "Auto (%.*s)", str_fmt(tier_s));
        }
    }
    else {
        strbuf_set_cstr(&auto_lbl, "Auto");
    }

    ui_dropdown_add(&pr->ui.general.light_quality, (struct ui_dropdown_item) {
        .id = (uint64_t) map_light_quality_auto + 1U,
        .str = strbuf_str(&auto_lbl),
    });
    for (enum map_light_quality q = map_light_quality_high; q < map_light_quality_len; ++q) {
        ui_dropdown_add(&pr->ui.general.light_quality, (struct ui_dropdown_item) {
            .id = (uint64_t) q + 1U,
            .str = map_light_quality_label(q),
        });
    }

    enum map_light_quality cur = map_prefs_clamp_light_quality(pr->draft.prefs.light_quality);
    (void) ui_dropdown_select(&pr->ui.general.light_quality, (uint64_t) cur + 1U);
}

static void panels_prefs_sync_draft_ui(struct panels_prefs *pr)
{
    enum map_draft_mode dm = map_prefs_clamp_draft_mode(pr->draft.prefs.draft_mode);
    ui_button_set_checked(&pr->ui.general.draft.auto_btn, dm == map_draft_auto);
    ui_button_set_checked(&pr->ui.general.draft.on, dm == map_draft_on);
    ui_button_set_checked(&pr->ui.general.draft.off, dm == map_draft_off);
}

static void panels_prefs_sync_gpu_cache_ui(struct panels_prefs *pr)
{
    struct engine_gpu_profile prof = engine_gpu_profile();
    uint32_t auto_mb = map_prefs_clamp_gpu_mb(prof.auto_cache_mb);
    strbuf_setf(ui_set(&pr->ui.general.gpu_cache.auto_btn), "Auto (%u MiB)", auto_mb);

    bool is_auto = (pr->draft.prefs.gpu_cache_mb == map_prefs_gpu_cache_auto_mb);
    ui_button_set_checked(&pr->ui.general.gpu_cache.auto_btn, is_auto);
    uint32_t disp_mb = is_auto ? auto_mb : map_prefs_clamp_gpu_mb(pr->draft.prefs.gpu_cache_mb);
    ui_slider_set(&pr->ui.general.gpu_cache.slider, (double) disp_mb);
}

static uint64_t panels_prefs_autosave_id(uint32_t sec)
{
    uint32_t snapped = map_prefs_snap_autosave_sec(sec);
    for (size_t i = 0; i < array_len(panels_prefs_autosave_secs); ++i) {
        if (panels_prefs_autosave_secs[i] == snapped)
            return panels_prefs_autosave_items[i].id;
    }
    return 4;
}

static uint32_t panels_prefs_autosave_sec_from_id(uint64_t id)
{
    for (size_t i = 0; i < array_len(panels_prefs_autosave_items); ++i) {
        if (panels_prefs_autosave_items[i].id == id)
            return panels_prefs_autosave_secs[i];
    }
    return map_prefs_autosave_def_sec;
}

static void panels_prefs_sync_tabs(struct panels_prefs *pr)
{
    uint64_t tab = ui_tabs_selected(&pr->ui.tabs);
    struct ui_layout_tree *tree = ui_modal_layout(&pr->modal);
    ui_node_visible(tree, pr->node.general, tab == chrome_prefs_tab_general);
    ui_node_visible(tree, pr->node.presets, tab == chrome_prefs_tab_presets);
    ui_node_visible(tree, pr->node.layers, tab == chrome_prefs_tab_layers);
    ui_node_visible(tree, pr->node.lights, tab == chrome_prefs_tab_light_presets);
    ui_node_visible(tree, pr->node.exp, tab == chrome_prefs_tab_export);
    ui_node_visible(tree, pr->node.pal, tab == chrome_prefs_tab_palettes);
    if (tab == chrome_prefs_tab_presets)
        panels_prefs_sync_preset_export_dd(pr);
}

static void panels_prefs_validate(struct panels_prefs *pr)
{
    const char *err = panels_prefs_validate_presets(pr);
    if (!err) err = panels_prefs_validate_layers(pr);
    if (!err) err = panels_prefs_validate_lights(pr);
    if (!err) err = panels_prefs_validate_export(pr);
    if (!err) err = panels_prefs_validate_palettes(pr);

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
        panels_print_form_set_units(&pr->exp.form, pr->draft.presets.units);
    }

    if (ui_dropdown_event(&pr->ui.general.light_quality)) {
        pr->save_err = nullptr;
        uint64_t id = ui_dropdown_selected(&pr->ui.general.light_quality);
        if (id >= 1U && id <= (uint64_t) map_light_quality_len)
            pr->draft.prefs.light_quality = (enum map_light_quality) (id - 1U);
    }

    bool dm_changed = false;
    if (ui_button_event(&pr->ui.general.draft.auto_btn)) {
        pr->draft.prefs.draft_mode = map_draft_auto;
        dm_changed = true;
    }
    if (ui_button_event(&pr->ui.general.draft.on)) {
        pr->draft.prefs.draft_mode = map_draft_on;
        dm_changed = true;
    }
    if (ui_button_event(&pr->ui.general.draft.off)) {
        pr->draft.prefs.draft_mode = map_draft_off;
        dm_changed = true;
    }
    if (dm_changed) {
        pr->save_err = nullptr;
        panels_prefs_sync_draft_ui(pr);
    }

    if (ui_color_event(&pr->ui.general.hi_tint)) {
        pr->save_err = nullptr;
        pr->draft.prefs.highlight_tint = ui_color_value(&pr->ui.general.hi_tint);
    }
    if (ui_button_event(&pr->ui.general.gpu_cache.auto_btn)) {
        pr->save_err = nullptr;
        pr->draft.prefs.gpu_cache_mb = map_prefs_gpu_cache_auto_mb;
        panels_prefs_sync_gpu_cache_ui(pr);
    }
    if (ui_slider_event(&pr->ui.general.gpu_cache.slider)) {
        pr->save_err = nullptr;
        pr->draft.prefs.gpu_cache_mb =
            map_prefs_clamp_gpu_mb(ui_slider_u32(&pr->ui.general.gpu_cache.slider));
        ui_button_set_checked(&pr->ui.general.gpu_cache.auto_btn, false);
    }
    if (ui_dropdown_event(&pr->ui.general.autosave)) {
        pr->save_err = nullptr;
        pr->draft.prefs.autosave_sec = panels_prefs_autosave_sec_from_id(
                ui_dropdown_selected(&pr->ui.general.autosave));
    }
    if (ui_checkbox_event(&pr->ui.general.backup)) {
        pr->save_err = nullptr;
        pr->draft.prefs.backup_on_save = ui_checkbox_checked(&pr->ui.general.backup);
    }
    if (ui_checkbox_event(&pr->ui.general.nonprint_outline)) {
        pr->save_err = nullptr;
        pr->draft.prefs.nonprint_outline = ui_checkbox_checked(&pr->ui.general.nonprint_outline);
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
        struct str ep = str_trim(strbuf_str(&pr->draft.presets.user.v[i].export_preset));
        strbuf_set(&pr->draft.presets.user.v[i].export_preset, ep);
    }
    panels_prefs_sync_default_name(pr);

    for (size_t i = 0; i < pr->draft.light_presets.user.len; ++i) {
        struct str trimmed = str_trim(strbuf_str(&pr->draft.light_presets.user.v[i].name));
        strbuf_set(&pr->draft.light_presets.user.v[i].name, trimmed);
    }
    panels_prefs_sync_light_default_name(pr);

    for (size_t i = 0; i < pr->draft.export_presets.user.len; ++i) {
        struct str trimmed = str_trim(strbuf_str(&pr->draft.export_presets.user.v[i].name));
        strbuf_set(&pr->draft.export_presets.user.v[i].name, trimmed);
    }
    panels_prefs_sync_exp_default_name(pr);

    for (size_t i = 0; i < pr->draft.palettes.user.len; ++i) {
        struct str trimmed = str_trim(strbuf_str(&pr->draft.palettes.user.v[i].name));
        strbuf_set(&pr->draft.palettes.user.v[i].name, trimmed);
    }
    panels_prefs_sync_pal_default_name(pr);

    if (!session_apply_prefs((struct session_prefs_update) {
            .presets = &pr->draft.presets,
            .default_layers = &pr->draft.layers,
            .prefs = &pr->draft.prefs,
            .light_presets = &pr->draft.light_presets,
            .export_presets = &pr->draft.export_presets,
            .palettes = &pr->draft.palettes,
        }))
    {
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
        ui_color_close_for_panel(ui_modal_panel(&pr->modal));
        panels_prefs_sync_tabs(pr);
    }

    uint64_t cur_tab = ui_tabs_selected(&pr->ui.tabs);
    if (cur_tab == chrome_prefs_tab_general)            panels_prefs_event_general(pr);
    else if (cur_tab == chrome_prefs_tab_presets)       panels_prefs_event_presets(pr);
    else if (cur_tab == chrome_prefs_tab_layers)        panels_prefs_event_layers(pr);
    else if (cur_tab == chrome_prefs_tab_light_presets) panels_prefs_event_lights(pr);
    else if (cur_tab == chrome_prefs_tab_export)        panels_prefs_event_export(pr);
    else if (cur_tab == chrome_prefs_tab_palettes)      panels_prefs_event_palettes(pr);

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
                ui_form(panels_st.prefs.gen_lbl_w) {
                    ui_text("Unit System", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&pr->ui.general.units.imp, .w = ui_grow(1));
                        ui_item(&pr->ui.general.units.met, .w = ui_grow(1));
                        ui_help("Display units for print paper sizes, margins, and cell scale (in vs mm). Drawing tools work in grid cells and resolution stays in PPI.");
                    }
                    ui_field("Highlight Tint", &pr->ui.general.hi_tint,
                            .help = "Wash color applied to selected items or the active layer when Highlight Selection / Active Layer (Shift+H) is enabled.");
                    ui_text("Texture Cache", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&pr->ui.general.gpu_cache.auto_btn);
                        ui_item(&pr->ui.general.gpu_cache.slider, .w = ui_grow(1));
                        ui_help("GPU VRAM budget (in MiB) for canvas textures. Auto sizes the cache for your GPU; raise this on large maps with many assets if textures reload while panning.");
                    }
                    ui_field("Lighting Quality", &pr->ui.general.light_quality,
                            .help = "Live viewport lighting resolution and shadow fidelity. Auto chooses High, Medium, or Low for your GPU; image and print exports always render at High (1.0x).");
                    ui_text("Draft While Editing", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&pr->ui.general.draft.auto_btn, .w = ui_grow(1));
                        ui_item(&pr->ui.general.draft.on, .w = ui_grow(1));
                        ui_item(&pr->ui.general.draft.off, .w = ui_grow(1));
                        ui_help("Temporarily step down live lighting detail during active camera or tool drags, then settle back cleanly when idle. Auto engages only when frames exceed 16.6 ms; Low stays unchanged.");
                    }
                    ui_field("Autosave", &pr->ui.general.autosave,
                            .help = "Maximum interval between crash-recovery snapshots while a map has unsaved changes (also saves sooner after an idle pause). Set to Off to disable.");
                    ui_text("Map Backups", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&pr->ui.general.backup);
                        ui_spacer();
                        ui_help("Keep a .bak copy of the previous file before overwriting .locus maps or .dungeondraft_map exports.");
                    }
                    ui_text("Non-Print Frame", .variant = ui_label_small);
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&pr->ui.general.nonprint_outline);
                        ui_spacer();
                        ui_help("Draw a dashed outline around text on non-printable layers (such as GM Notes) on the canvas.");
                    }
                }
                ui_spacer();
            }

            panels_prefs_build_presets_tab(pr, panel);
            panels_prefs_build_layers_tab(pr);
            panels_prefs_build_lights_tab(pr);
            panels_prefs_build_export_tab(pr, panel);
            panels_prefs_build_palettes_tab(pr);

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
    map_light_preset_cfg_free(&pr->draft.light_presets);
    io_export_preset_cfg_free(&pr->draft.export_presets);
    map_palette_cfg_free(&pr->draft.palettes);
    map_layer_def_arr_free(&pr->draft.layers);
    strbuf_free(&pr->exp.link_src);
    mem_free(pr);
}

static void panels_prefs_show_arg(void *state, uint64_t tab_id)
{
    struct panels_prefs *pr = state;
    pr->save_err = nullptr;

    map_preset_cfg_copy(&pr->draft.presets, session_presets());
    panels_prefs_sync_units_ui(pr);

    io_export_preset_cfg_copy(&pr->draft.export_presets, session_export_presets());
    panels_prefs_open_export(pr);

    panels_prefs_open_presets(pr);
    ui_scroll_to(&pr->ui.presets.scroll, 0, 0);

    map_layer_def_arr_copy(&pr->draft.layers, session_default_layers());
    panels_prefs_open_layers(pr);

    map_light_preset_cfg_copy(&pr->draft.light_presets, session_light_presets());
    panels_prefs_open_lights(pr);

    map_palette_cfg_copy(&pr->draft.palettes, session_palettes());
    panels_prefs_open_palettes(pr);

    pr->draft.prefs = *session_prefs();
    pr->draft.prefs.light_quality = map_prefs_clamp_light_quality(pr->draft.prefs.light_quality);
    pr->draft.prefs.draft_mode = map_prefs_clamp_draft_mode(pr->draft.prefs.draft_mode);
    pr->draft.prefs.autosave_sec = map_prefs_snap_autosave_sec(pr->draft.prefs.autosave_sec);
    ui_color_set(&pr->ui.general.hi_tint, pr->draft.prefs.highlight_tint);
    panels_prefs_sync_gpu_cache_ui(pr);
    (void) ui_dropdown_select(&pr->ui.general.autosave, panels_prefs_autosave_id(pr->draft.prefs.autosave_sec));
    ui_checkbox_set_checked(&pr->ui.general.backup, pr->draft.prefs.backup_on_save);
    ui_checkbox_set_checked(&pr->ui.general.nonprint_outline, pr->draft.prefs.nonprint_outline);
    panels_prefs_populate_light_quality(pr);
    panels_prefs_sync_draft_ui(pr);

    if (tab_id < chrome_prefs_tab_general || tab_id > chrome_prefs_tab_palettes)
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
    if (str_eq(elem, str_lit("prefs_tab_lights")))
        return ui_tabs_tab_rect(&pr->ui.tabs, chrome_prefs_tab_light_presets);
    if (str_eq(elem, str_lit("prefs_tab_export")))
        return ui_tabs_tab_rect(&pr->ui.tabs, chrome_prefs_tab_export);
    if (str_eq(elem, str_lit("prefs_tab_palettes")))
        return ui_tabs_tab_rect(&pr->ui.tabs, chrome_prefs_tab_palettes);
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
        { "prefs_tab_general",  chrome_prefs_tab_general       },
        { "prefs_tab_presets",  chrome_prefs_tab_presets       },
        { "prefs_tab_layers",   chrome_prefs_tab_layers        },
        { "prefs_tab_lights",   chrome_prefs_tab_light_presets },
        { "prefs_tab_export",   chrome_prefs_tab_export        },
        { "prefs_tab_palettes", chrome_prefs_tab_palettes      },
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
        .light = { .sel = { .builtin_id = map_light_preset_default_id } },
        .exp = { .sel = { .builtin_id = io_export_preset_default_id } },
        .pal = { .sel = { .builtin_id = map_palette_preset_default_id } },
        .node = {
            .general = ui_node_nil,
            .presets = ui_node_nil,
            .layers = ui_node_nil,
            .lights = ui_node_nil,
            .exp = ui_node_nil,
            .pal = ui_node_nil,
        },
        .modal = ui_modal(
                .title = "Preferences & Presets", .id = "prefs",
                .size = panels_st.prefs.modal.size,
                .min_size = panels_st.prefs.modal.min,
                .closable = true, .resizable = true, .ops = &panels_prefs_modal_ops),
        .ui = {
            .tabs = ui_tabs(.id = "tabs"),
            .general = {
                .units = {
                    .imp = ui_button(.text = "Imperial (in, ft)", .toggle = true, .id = "units_imperial"),
                    .met = ui_button(.text = "Metric (mm, m)",    .toggle = true, .id = "units_metric"),
                },
                .light_quality = ui_dropdown(.id = "light_quality"),
                .draft = {
                    .auto_btn = ui_button(.text = "Auto", .toggle = true, .id = "draft_auto"),
                    .on       = ui_button(.text = "On",   .toggle = true, .id = "draft_on"),
                    .off      = ui_button(.text = "Off",  .toggle = true, .id = "draft_off"),
                },
                .hi_tint   = ui_color(.value = map_default_highlight_tint, .alpha = true, .show_hex = true, .palette = ui_color_palette_generic, .id = "hi_tint"),
                .gpu_cache = {
                    .auto_btn = ui_button(.str = ui_str_buf_new(32), .toggle = true, .id = "gpu_cache_auto"),
                    .slider = ui_slider(
                            .value = (double) map_prefs_gpu_cache_def_mb,
                            .min = (double) map_prefs_gpu_cache_min_mb,
                            .max = (double) map_prefs_gpu_cache_max_mb,
                            .step = 64.0, .precision = 0, .unit = " MiB", .id = "gpu_cache"),
                },
                .autosave = ui_dropdown(
                        .items = panels_prefs_autosave_items,
                        .len = array_len(panels_prefs_autosave_items),
                        .selected = 4U, .id = "autosave"),
                .backup = ui_checkbox(
                        .text = "Create .bak files before overwriting maps",
                        .checked = true, .id = "backup_on_save"),
                .nonprint_outline = ui_checkbox(
                        .text = "Show dashed outline on non-printable text",
                        .checked = true, .id = "nonprint_outline"),
            },
            .presets = {
                .add        = ui_button(.text = "New", .icon = icon_plus, .id = "preset_add", .tooltip = "Create new user preset"),
                .dup        = ui_button(.text = "Duplicate", .icon = icon_copy, .id = "preset_dup", .tooltip = "Duplicate selected preset"),
                .del        = ui_button(.text = "Delete", .icon = icon_trash, .id = "preset_del", .tooltip = "Delete selected user preset"),
                .def        = ui_button(.text = "Set Default", .icon = icon_star, .id = "preset_default", .tooltip = "Use selected preset as New Map default"),
                .list       = ui_list(.id = "presets_list"),
                .scroll     = ui_scroll_new(ui_scroll_vert),
                .name       = ui_input(.max_len = map_name_max, .id = "preset_name"),
                .exp_preset = ui_dropdown(.id = "preset_export"),
                .summary    = ui_label(.str = ui_str_buf_new(96), .variant = ui_label_mono_sm, .id = "preset_summary"),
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
            .lights = {
                .add    = ui_button(.text = "New", .icon = icon_plus, .id = "light_add", .tooltip = "Create new user lighting preset"),
                .dup    = ui_button(.text = "Duplicate", .icon = icon_copy, .id = "light_dup", .tooltip = "Duplicate selected lighting preset"),
                .del    = ui_button(.text = "Delete", .icon = icon_trash, .id = "light_del", .tooltip = "Delete selected user lighting preset"),
                .def    = ui_button(.text = "Set Default", .icon = icon_star, .id = "light_default", .tooltip = "Use selected preset for new levels"),
                .list   = ui_list(.id = "lights_list"),
                .scroll = ui_scroll_new(ui_scroll_vert),
                .name   = ui_input(.max_len = map_name_max, .id = "light_name"),
                .amb = {
                    .out = {
                        .on        = ui_checkbox(.text = "On", .id = "light_out_on"),
                        .color     = ui_color(.alpha = false, .show_hex = true, .palette = ui_color_palette_light, .id = "light_out_color"),
                        .intensity = ui_slider(.min = 0.0, .max = (double) map_light_max_intensity, .step = 0.05, .precision = 2, .id = "light_out_intensity"),
                    },
                    .in = {
                        .on        = ui_checkbox(.text = "On", .id = "light_in_on"),
                        .color     = ui_color(.alpha = false, .show_hex = true, .palette = ui_color_palette_light, .id = "light_in_color"),
                        .intensity = ui_slider(.min = 0.0, .max = (double) map_light_max_intensity, .step = 0.05, .precision = 2, .id = "light_in_intensity"),
                    },
                },
                .sun = {
                    .on        = ui_checkbox(.text = "On", .id = "light_sun_on"),
                    .color     = ui_color(.alpha = false, .show_hex = true, .palette = ui_color_palette_light, .id = "light_sun_color"),
                    .intensity = ui_slider(.min = 0.0, .max = (double) map_light_max_intensity, .step = 0.05, .precision = 2, .id = "light_sun_intensity"),
                    .indoor    = ui_slider(.value = 0.75, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_sun_indoor"),
                    .azimuth   = ui_slider(.min = 0.0, .max = 360.0, .step = 1.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_sun_azimuth"),
                    .elevation = ui_slider(.min = 5.0, .max = 89.0, .step = 1.0, .precision = 0, .unit = "\xc2\xb0", .id = "light_sun_elevation"),
                    .softness  = ui_slider(.min = 0.0, .max = 45.0, .step = 0.5, .precision = 1, .unit = "\xc2\xb0", .id = "light_sun_softness", .tooltip = "Angular size of the sun/moon (0\xc2\xb0 = crisp shadows, larger = softer outdoor shadows)"),
                },
                .shadows = {
                    .hard_walls  = ui_checkbox(.text = "Hard Walls", .id = "light_hard_walls"),
                    .obj_shadows = ui_checkbox(.text = "Object Shadows", .id = "light_obj_shadows"),
                    .smooth_objs = ui_checkbox(.text = "Smooth", .id = "light_smooth_objs"),
                    .soft_objs   = ui_checkbox(.text = "Soft Penumbra", .id = "light_soft_objs"),
                    .denoise     = ui_checkbox(.text = "Denoise", .id = "light_denoise"),
                },
                .ao = {
                    .on       = ui_checkbox(.text = "On", .id = "light_ao_on"),
                    .radius   = ui_slider(.min = 0.0, .max = 4.0, .step = 0.05, .precision = 2, .unit = "g", .id = "light_ao_radius"),
                    .strength = ui_slider(.min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_ao_strength"),
                },
                .grade = {
                    .exposure = ui_slider(.value = 1.0, .min = (double) map_light_min_exposure, .max = (double) map_light_max_exposure, .step = 0.05, .precision = 2, .id = "light_exposure"),
                    .knee     = ui_slider(.value = 0.8, .min = (double) map_light_min_knee, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_knee"),
                    .shadow   = {
                        .desat = ui_slider(.value = 0.0, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_shadow_desat"),
                        .floor = ui_slider(.value = 0.0, .min = 0.0, .max = (double) map_light_max_shadow_floor, .step = 0.01, .precision = 2, .id = "light_shadow_floor"),
                    },
                    .bands    = {
                        .count = ui_dropdown(.items = panels_prefs_band_items, .len = array_len(panels_prefs_band_items), .selected = 1U, .id = "light_style_bands"),
                        .scope = ui_dropdown(.items = panels_prefs_band_scope_items, .len = array_len(panels_prefs_band_scope_items), .selected = 1U, .id = "light_band_scope"),
                        .soft  = ui_slider(.value = (double) map_light_default_band_soft, .min = 0.0, .max = 1.0, .step = 0.05, .precision = 2, .id = "light_band_soft"),
                    },
                },
            },
            .exp = {
                .add    = ui_button(.text = "New", .icon = icon_plus, .id = "exp_add", .tooltip = "Create new user export preset"),
                .dup    = ui_button(.text = "Duplicate", .icon = icon_copy, .id = "exp_dup", .tooltip = "Duplicate selected export preset"),
                .del    = ui_button(.text = "Delete", .icon = icon_trash, .id = "exp_del", .tooltip = "Delete selected user export preset"),
                .def    = ui_button(.text = "Set Default", .icon = icon_star, .id = "exp_default", .tooltip = "Use selected preset as Export default"),
                .list   = ui_list(.id = "exp_list"),
                .scroll = ui_scroll_new(ui_scroll_vert),
                .name   = ui_input(.max_len = map_name_max, .id = "name"),
            },
            .pal = {
                .add       = ui_button(.text = "New", .icon = icon_plus, .id = "pal_add", .tooltip = "Create new user color palette"),
                .dup       = ui_button(.text = "Duplicate", .icon = icon_copy, .id = "pal_dup", .tooltip = "Duplicate selected palette"),
                .del       = ui_button(.text = "Delete", .icon = icon_trash, .id = "pal_del", .tooltip = "Delete selected user palette"),
                .def       = ui_button(.text = "Set Default", .icon = icon_star, .id = "pal_default", .tooltip = "Use selected palette for new maps"),
                .list      = ui_list(.id = "pal_list"),
                .name      = ui_input(.max_len = map_name_max, .id = "name"),
                .count     = ui_label(.str = ui_str_buf_new(32), .variant = ui_label_mono_sm, .id = "count"),
                .grid      = panels_palette_grid_new(24, "grid"),
                .color     = ui_color(.value = rgba_white(), .alpha = true, .show_hex = true, .palette = ui_color_palette_none, .id = "color"),
                .col = {
                    .add   = ui_button(.text = "Add Swatch", .icon = icon_plus, .id = "col_add", .tooltip = "Add selected color to palette"),
                    .del   = ui_button(.text = "Remove", .icon = icon_trash, .id = "col_del", .tooltip = "Remove selected swatch"),
                    .left  = ui_button(.icon = icon_chevron_left, .id = "col_left", .tooltip = "Move swatch left"),
                    .right = ui_button(.icon = icon_chevron_right, .id = "col_right", .tooltip = "Move swatch right"),
                },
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
    panels_print_form_init(&pr->exp.form, session_unit_system());

    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_general), "General");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_presets), "Map Presets");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_layers), "Default Layers");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_light_presets), "Lighting Presets");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_export), "Export Presets");
    strbuf_set_cstr(ui_tabs_add(&pr->ui.tabs, chrome_prefs_tab_palettes), "Color Palettes");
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
