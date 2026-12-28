/* layers.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// layer list & fields sync
// -----------------------------------------------------------------------------

static void panels_prefs_sync_layer_btns(struct panels_prefs *pr)
{
    size_t n = pr->draft.layers.len;
    ui_widget_disabled(&pr->ui.layers.add, n >= map_max_layers);
    ui_widget_disabled(&pr->ui.layers.del, n <= 1U);
    ui_widget_disabled(&pr->ui.layers.up, pr->layer_ix + 1U >= n);
    ui_widget_disabled(&pr->ui.layers.down, pr->layer_ix == 0);
}

static void panels_prefs_rebuild_list(struct panels_prefs *pr, bool keep_scroll)
{
    if (pr->layer_ix >= pr->draft.layers.len)
        pr->layer_ix = pr->draft.layers.len ? (pr->draft.layers.len - 1U) : 0;
    uint64_t sel_id = pr->draft.layers.len ? (uint64_t) (pr->layer_ix + 1U) : 0;

    ui_list_rebuild(&pr->ui.layers.list, sel_id, keep_scroll) {
        for (size_t vis = 0; vis < pr->draft.layers.len; ++vis) {
            size_t ix = pr->draft.layers.len - 1U - vis;
            const struct map_layer_def *d = &pr->draft.layers.v[ix];
            struct strbuf *sb = ui_list_add(&pr->ui.layers.list, (uint64_t) (ix + 1U));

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
    }
    panels_prefs_sync_layer_btns(pr);
}

static void panels_prefs_load_layer_fields(struct panels_prefs *pr)
{
    if (pr->layer_ix >= pr->draft.layers.len) return;
    const struct map_layer_def *d = &pr->draft.layers.v[pr->layer_ix];

    ui_input_set_end_str(&pr->ui.layers.name, strbuf_str(&d->name));
    bool inf = isinf(d->shadow_h);
    ui_checkbox_set_checked(&pr->ui.layers.inf, inf);
    ui_widget_disabled(&pr->ui.layers.h, inf);

    if (inf) ui_input_set_end(&pr->ui.layers.h, "");
    else ui_input_setf(&pr->ui.layers.h, "%.9g", d->shadow_h);

    (void) ui_dropdown_select(&pr->ui.layers.slot, (uint64_t) d->slot + 1U);
    ui_checkbox_set_checked(&pr->ui.layers.print, d->printable);
    panels_prefs_sync_layer_btns(pr);
}


// -----------------------------------------------------------------------------
// layer actions, events & validation
// -----------------------------------------------------------------------------

static void panels_prefs_add_layer(struct panels_prefs *pr)
{
    if (pr->draft.layers.len >= map_max_layers) return;
    size_t ins = pr->draft.layers.len ? (pr->layer_ix + 1U) : 0;

    struct map_layer_def added = {
        .name = strbuf_from(str_lit("New Layer")),
        .shadow_h = 0.0,
        .slot = 0,
        .visible = true,
        .locked = false,
        .printable = true,
    };
    arr_insert(&pr->draft.layers, ins, added);
    pr->layer_ix = ins;
    panels_prefs_rebuild_list(pr, false);
    panels_prefs_load_layer_fields(pr);
}

static void panels_prefs_del_layer(struct panels_prefs *pr)
{
    if (pr->draft.layers.len <= 1U || pr->layer_ix >= pr->draft.layers.len) return;
    map_layer_def_free(&pr->draft.layers.v[pr->layer_ix]);
    arr_erase(&pr->draft.layers, pr->layer_ix);
    if (pr->layer_ix >= pr->draft.layers.len) pr->layer_ix = pr->draft.layers.len - 1U;
    panels_prefs_rebuild_list(pr, false);
    panels_prefs_load_layer_fields(pr);
}

static void panels_prefs_move_layer(struct panels_prefs *pr, int dir)
{
    size_t n = pr->draft.layers.len;
    if (dir > 0 && pr->layer_ix + 1U < n) {
        arr_move(&pr->draft.layers, pr->layer_ix, pr->layer_ix + 1U);
        pr->layer_ix++;
    }
    else if (dir < 0 && pr->layer_ix > 0) {
        arr_move(&pr->draft.layers, pr->layer_ix, pr->layer_ix - 1U);
        pr->layer_ix--;
    }
    panels_prefs_rebuild_list(pr, false);
    panels_prefs_load_layer_fields(pr);
}

static void panels_prefs_event_layer_fields(struct panels_prefs *pr)
{
    if (pr->layer_ix >= pr->draft.layers.len) return;
    struct map_layer_def *d = &pr->draft.layers.v[pr->layer_ix];
    bool list_dirty = false;

    enum ui_input_ev nev = ui_input_poll(&pr->ui.layers.name);
    if (nev & ui_input_ev_changed) pr->save_err = nullptr;
    struct str nstr = ui_input_str(&pr->ui.layers.name);
    if (!str_eq(strbuf_str(&d->name), nstr)) {
        strbuf_set(&d->name, str_utf8_trunc(nstr, map_name_max));
        list_dirty = true;
    }

    if (ui_checkbox_event(&pr->ui.layers.inf)) {
        pr->save_err = nullptr;
        bool inf = ui_checkbox_checked(&pr->ui.layers.inf);
        ui_widget_disabled(&pr->ui.layers.h, inf);
        if (inf) {
            d->shadow_h = INFINITY;
        }
        else {
            double v = 0.0;
            bool ok = ui_input_get_f64(&pr->ui.layers.h, &v) && isfinite(v) && v >= 0.0;
            d->shadow_h = ok ? (v == 0.0 ? 0.0 : v) : 1.0;
            if (!ok) ui_input_set_end(&pr->ui.layers.h, "1");
        }
        list_dirty = true;
    }

    if (!ui_checkbox_checked(&pr->ui.layers.inf)) {
        enum ui_input_ev hev = ui_input_poll(&pr->ui.layers.h);
        if (hev & ui_input_ev_changed) pr->save_err = nullptr;
        double v = 0.0;
        if (ui_input_get_f64(&pr->ui.layers.h, &v) && isfinite(v) && v >= 0.0) {
            double norm = (v == 0.0) ? 0.0 : v;
            if (d->shadow_h != norm) {
                d->shadow_h = norm;
                list_dirty = true;
            }
        }
    }

    if (ui_dropdown_event(&pr->ui.layers.slot)) {
        pr->save_err = nullptr;
        uint64_t sid = ui_dropdown_selected(&pr->ui.layers.slot);
        uint8_t slot = (sid > 0 && sid <= map_layer_slots + 1U) ? (uint8_t) (sid - 1U) : 0;
        if (slot > 0) {
            for (size_t i = 0; i < pr->draft.layers.len; ++i)
                if (i != pr->layer_ix && pr->draft.layers.v[i].slot == slot)
                    pr->draft.layers.v[i].slot = 0;
        }
        d->slot = slot;
        list_dirty = true;
    }

    if (ui_checkbox_event(&pr->ui.layers.print)) {
        pr->save_err = nullptr;
        d->printable = ui_checkbox_checked(&pr->ui.layers.print);
        list_dirty = true;
    }

    if (list_dirty) panels_prefs_rebuild_list(pr, true);
}

static void panels_prefs_event_layers(struct panels_prefs *pr)
{
    if (ui_button_event(&pr->ui.layers.add))   { pr->save_err = nullptr; panels_prefs_add_layer(pr); }
    if (ui_button_event(&pr->ui.layers.del))   { pr->save_err = nullptr; panels_prefs_del_layer(pr); }
    if (ui_button_event(&pr->ui.layers.up))    { pr->save_err = nullptr; panels_prefs_move_layer(pr, 1); }
    if (ui_button_event(&pr->ui.layers.down))  { pr->save_err = nullptr; panels_prefs_move_layer(pr, -1); }
    if (ui_button_event(&pr->ui.layers.reset)) {
        pr->save_err = nullptr;
        map_layer_cfg_default(&pr->draft.layers);
        pr->layer_ix = pr->draft.layers.len ? (pr->draft.layers.len - 1U) : 0;
        panels_prefs_rebuild_list(pr, false);
        panels_prefs_load_layer_fields(pr);
    }

    uint64_t sel = ui_list_event(&pr->ui.layers.list);
    if (sel > 0 && sel <= pr->draft.layers.len) {
        pr->save_err = nullptr;
        pr->layer_ix = (size_t) (sel - 1U);
        panels_prefs_load_layer_fields(pr);
    }
    panels_prefs_event_layer_fields(pr);
}

static const char *panels_prefs_validate_layers(struct panels_prefs *pr)
{
    if (!pr->draft.layers.len)
        return "At least one default layer is required";

    for (size_t i = 0; i < pr->draft.layers.len; ++i) {
        const struct map_layer_def *d = &pr->draft.layers.v[i];
        struct str nm = str_trim(strbuf_str(&d->name));
        if (!map_valid_name(nm)) return "Layer name required (1..128)";
        if (isnan(d->shadow_h) || d->shadow_h < 0.0)
            return "Layer height must be >= 0 or infinite";
    }

    if (pr->layer_ix < pr->draft.layers.len && !ui_checkbox_checked(&pr->ui.layers.inf)) {
        double lh = 0.0;
        if (!ui_input_get_f64(&pr->ui.layers.h, &lh) || !isfinite(lh) || lh < 0.0)
            return "Layer height must be >= 0";
    }
    return nullptr;
}

static void panels_prefs_open_layers(struct panels_prefs *pr)
{
    pr->layer_ix = pr->draft.layers.len ? (pr->draft.layers.len - 1U) : 0;
    panels_prefs_rebuild_list(pr, false);
    panels_prefs_load_layer_fields(pr);
}

static void panels_prefs_build_layers_tab(struct panels_prefs *pr)
{
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
           .hidden = true, .handle = &pr->node.layers) {
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&pr->ui.layers.add);
            ui_item(&pr->ui.layers.del);
            ui_item(&pr->ui.layers.up);
            ui_item(&pr->ui.layers.down);
            ui_spacer();
            ui_item(&pr->ui.layers.reset);
        }
        ui_item(&pr->ui.layers.list, .w = ui_grow(1), .h = ui_grow(1));
        ui_form(panels_st.prefs.lbl_w) {
            ui_field("Layer Name", &pr->ui.layers.name);
            ui_text("Shadow Height", .variant = ui_label_small);
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&pr->ui.layers.h, .w = ui_grow(1));
                ui_item(&pr->ui.layers.inf);
            }
            ui_text("Shortcut Slot", .variant = ui_label_small);
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&pr->ui.layers.slot, .w = ui_px(96));
                ui_item(&pr->ui.layers.print);
            }
        }
    }
}
