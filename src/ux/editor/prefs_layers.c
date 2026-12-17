/* prefs_layers.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// layer list & fields sync
// -----------------------------------------------------------------------------

static void ux_prefs_sync_layer_btns(struct ux_prefs *pr)
{
    size_t n = pr->draft_layers.len;
    ui_widget_disabled(&pr->ui.add, n >= map_max_layers);
    ui_widget_disabled(&pr->ui.del, n <= 1U);
    ui_widget_disabled(&pr->ui.up, pr->sel_ix + 1U >= n);
    ui_widget_disabled(&pr->ui.down, pr->sel_ix == 0);
}

static void ux_prefs_rebuild_list(struct ux_prefs *pr)
{
    unit prev_off = pr->ui.layers.scroll.y.off;
    ui_list_clear(&pr->ui.layers);

    for (size_t vis = 0; vis < pr->draft_layers.len; ++vis) {
        size_t ix = pr->draft_layers.len - 1U - vis;
        const struct map_layer_def *d = &pr->draft_layers.v[ix];
        struct strbuf *sb = ui_list_add(&pr->ui.layers, (uint64_t) (ix + 1U));

        if (d->slot > 0)
            strbuf_fmt(sb, "[%u] ", d->slot == 10 ? 0U : d->slot);
        else
            strbuf_append(sb, str_lit("[-] "));
        strbuf_append(sb, strbuf_str(&d->name));

        if (isinf(d->shadow_h))
            strbuf_append(sb, str_lit(" (\xe2\x88\x9e)"));
        else
            strbuf_fmt(sb, " (%.2g)", d->shadow_h);

        if (!d->printable) strbuf_append(sb, str_lit(" [no print]"));
    }

    if (pr->sel_ix >= pr->draft_layers.len)
        pr->sel_ix = pr->draft_layers.len ? (pr->draft_layers.len - 1U) : 0;
    if (pr->draft_layers.len)
        (void) ui_list_select(&pr->ui.layers, (uint64_t) (pr->sel_ix + 1U));
    ui_scroll_to(&pr->ui.layers.scroll, 0, prev_off);
    ux_prefs_sync_layer_btns(pr);
}

static void ux_prefs_load_layer_fields(struct ux_prefs *pr)
{
    if (pr->sel_ix >= pr->draft_layers.len) return;
    const struct map_layer_def *d = &pr->draft_layers.v[pr->sel_ix];

    ui_input_set_end_str(&pr->ui.layer_name, strbuf_str(&d->name));
    bool inf = isinf(d->shadow_h);
    ui_checkbox_set_checked(&pr->ui.layer_inf, inf);
    ui_widget_disabled(&pr->ui.layer_h, inf);

    if (inf) ui_input_set_end(&pr->ui.layer_h, "");
    else ui_input_setf(&pr->ui.layer_h, "%.9g", d->shadow_h);

    (void) ui_dropdown_select(&pr->ui.layer_slot, (uint64_t) d->slot + 1U);
    ui_checkbox_set_checked(&pr->ui.layer_print, d->printable);
    ux_prefs_sync_layer_btns(pr);
}


// -----------------------------------------------------------------------------
// layer actions, events & validation
// -----------------------------------------------------------------------------

static void ux_prefs_add_layer(struct ux_prefs *pr)
{
    if (pr->draft_layers.len >= map_max_layers) return;
    size_t ins = pr->draft_layers.len ? (pr->sel_ix + 1U) : 0;

    struct map_layer_def added = {
        .name = strbuf_from(str_lit("New Layer")),
        .shadow_h = 0.0,
        .slot = 0,
        .visible = true,
        .locked = false,
        .printable = true,
    };
    arr_insert(&pr->draft_layers, ins, added);
    pr->sel_ix = ins;
    ux_prefs_rebuild_list(pr);
    ui_list_sync_scroll(&pr->ui.layers);
    ux_prefs_load_layer_fields(pr);
}

static void ux_prefs_del_layer(struct ux_prefs *pr)
{
    if (pr->draft_layers.len <= 1U || pr->sel_ix >= pr->draft_layers.len) return;
    map_layer_def_free(&pr->draft_layers.v[pr->sel_ix]);
    arr_erase(&pr->draft_layers, pr->sel_ix);
    if (pr->sel_ix >= pr->draft_layers.len) pr->sel_ix = pr->draft_layers.len - 1U;
    ux_prefs_rebuild_list(pr);
    ux_prefs_load_layer_fields(pr);
}

static void ux_prefs_move_layer(struct ux_prefs *pr, int dir)
{
    size_t n = pr->draft_layers.len;
    if (dir > 0 && pr->sel_ix + 1U < n) {
        arr_move(&pr->draft_layers, pr->sel_ix, pr->sel_ix + 1U);
        pr->sel_ix++;
    }
    else if (dir < 0 && pr->sel_ix > 0) {
        arr_move(&pr->draft_layers, pr->sel_ix, pr->sel_ix - 1U);
        pr->sel_ix--;
    }
    ux_prefs_rebuild_list(pr);
    ui_list_sync_scroll(&pr->ui.layers);
    ux_prefs_load_layer_fields(pr);
}

static void ux_prefs_event_layer_fields(struct ux_prefs *pr)
{
    if (pr->sel_ix >= pr->draft_layers.len) return;
    struct map_layer_def *d = &pr->draft_layers.v[pr->sel_ix];
    bool list_dirty = false;

    (void) ui_input_event(&pr->ui.layer_name);
    struct str nstr = ui_input_str(&pr->ui.layer_name);
    if (!str_eq(strbuf_str(&d->name), nstr)) {
        strbuf_set(&d->name, str_utf8_trunc(nstr, map_name_max));
        list_dirty = true;
    }

    if (ui_checkbox_event(&pr->ui.layer_inf)) {
        bool inf = ui_checkbox_checked(&pr->ui.layer_inf);
        ui_widget_disabled(&pr->ui.layer_h, inf);
        if (inf) {
            d->shadow_h = INFINITY;
        }
        else {
            double v = 0.0;
            bool ok = ui_input_get_f64(&pr->ui.layer_h, &v) && isfinite(v) && v >= 0.0;
            d->shadow_h = ok ? (v == 0.0 ? 0.0 : v) : 1.0;
            if (!ok) ui_input_set_end(&pr->ui.layer_h, "1");
        }
        list_dirty = true;
    }

    if (!ui_checkbox_checked(&pr->ui.layer_inf)) {
        (void) ui_input_event(&pr->ui.layer_h);
        double v = 0.0;
        if (ui_input_get_f64(&pr->ui.layer_h, &v) && isfinite(v) && v >= 0.0) {
            double norm = (v == 0.0) ? 0.0 : v;
            if (d->shadow_h != norm) {
                d->shadow_h = norm;
                list_dirty = true;
            }
        }
    }

    if (ui_dropdown_event(&pr->ui.layer_slot)) {
        uint64_t sid = ui_dropdown_selected(&pr->ui.layer_slot);
        uint8_t slot = (sid > 0 && sid <= map_layer_slots + 1U) ? (uint8_t) (sid - 1U) : 0;
        if (slot > 0) {
            for (size_t i = 0; i < pr->draft_layers.len; ++i)
                if (i != pr->sel_ix && pr->draft_layers.v[i].slot == slot)
                    pr->draft_layers.v[i].slot = 0;
        }
        d->slot = slot;
        list_dirty = true;
    }

    if (ui_checkbox_event(&pr->ui.layer_print)) {
        d->printable = ui_checkbox_checked(&pr->ui.layer_print);
        list_dirty = true;
    }

    if (list_dirty) ux_prefs_rebuild_list(pr);
}

static void ux_prefs_event_layers(struct ux_prefs *pr)
{
    if (ui_button_event(&pr->ui.add)) ux_prefs_add_layer(pr);
    if (ui_button_event(&pr->ui.del)) ux_prefs_del_layer(pr);
    if (ui_button_event(&pr->ui.up)) ux_prefs_move_layer(pr, 1);
    if (ui_button_event(&pr->ui.down)) ux_prefs_move_layer(pr, -1);
    if (ui_button_event(&pr->ui.reset)) {
        map_layer_cfg_default(&pr->draft_layers);
        pr->sel_ix = pr->draft_layers.len ? (pr->draft_layers.len - 1U) : 0;
        ux_prefs_rebuild_list(pr);
        ux_prefs_load_layer_fields(pr);
    }

    uint64_t sel = ui_list_event(&pr->ui.layers);
    if (sel > 0 && sel <= pr->draft_layers.len) {
        pr->sel_ix = (size_t) (sel - 1U);
        ux_prefs_load_layer_fields(pr);
    }
    ux_prefs_event_layer_fields(pr);
}

static const char *ux_prefs_validate_layers(struct ux_prefs *pr)
{
    if (!pr->draft_layers.len)
        return "At least one default layer is required";

    for (size_t i = 0; i < pr->draft_layers.len; ++i) {
        const struct map_layer_def *d = &pr->draft_layers.v[i];
        struct str nm = str_trim(strbuf_str(&d->name));
        if (!map_valid_name(nm)) return "Layer name required (1..128)";
        if (isnan(d->shadow_h) || d->shadow_h < 0.0)
            return "Layer height must be >= 0 or infinite";
    }

    if (pr->sel_ix < pr->draft_layers.len && !ui_checkbox_checked(&pr->ui.layer_inf)) {
        double lh = 0.0;
        if (!ui_input_get_f64(&pr->ui.layer_h, &lh) || !isfinite(lh) || lh < 0.0)
            return "Layer height must be >= 0";
    }
    return nullptr;
}

static void ux_prefs_open_layers(struct ux_prefs *pr)
{
    pr->sel_ix = pr->draft_layers.len ? (pr->draft_layers.len - 1U) : 0;
    ux_prefs_rebuild_list(pr);
    ux_prefs_load_layer_fields(pr);
}

static void ux_prefs_build_layers_tab(struct ux_prefs *pr)
{
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node_layers) {
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&pr->ui.add);
            ui_item(&pr->ui.del);
            ui_item(&pr->ui.up);
            ui_item(&pr->ui.down);
            ui_spacer();
            ui_item(&pr->ui.reset);
        }
        ui_item(&pr->ui.layers, .w = ui_grow(1), .h = ui_grow(1));
        ui_grid(2, .w = ui_grow(1), .gap = ui_gap_sm, .gap_y = ui_gap_sm,
                .align = ui_align_center,
                .cols = { ui_px(ux_prefs_lbl_w), ui_grow(1) }) {
            ui_item(&pr->ui.lbl_lname);
            ui_item(&pr->ui.layer_name, .w = ui_grow(1));
            ui_item(&pr->ui.lbl_lh);
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&pr->ui.layer_h, .w = ui_grow(1));
                ui_item(&pr->ui.layer_inf);
            }
            ui_item(&pr->ui.lbl_lslot);
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&pr->ui.layer_slot, .w = ui_px(96));
                ui_item(&pr->ui.layer_print);
            }
        }
    }
}
