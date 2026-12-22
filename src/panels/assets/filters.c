/* filters.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void panels_assets_str_views(const strbuf_arr *src, str_arr *dst)
{
    arr_clear(dst);
    if (!src->len) return;
    arr_reserve(dst, src->len);
    for (size_t i = 0; i < src->len; ++i)
        arr_push(dst, strbuf_str(&src->v[i]));
}

static struct assets_query_opts panels_assets_base_query_opts(const struct panels_assets *ax)
{
    struct assets_query_opts opts = ax->query_opts;
    opts.text = strbuf_str(&ax->ui.search.input.buf);
    return opts;
}

static size_t panels_assets_filter_find_active(
        const struct panels_assets_filter_sec *sec, struct str key)
{
    return strbuf_arr_find(&sec->active, key, sec->ci);
}

static bool panels_assets_filter_has_item(
        const struct panels_assets_filter_sec *sec, struct str key)
{
    for (size_t i = 0; i < sec->items.len; ++i) {
        struct str cur = strbuf_str(&sec->items.v[i].key);
        if (sec->ci ? str_eq_ci(cur, key) : str_eq(cur, key)) return true;
    }
    return false;
}

static void panels_assets_filter_items_clear(struct panels_assets_filter_sec *sec)
{
    for (size_t i = 0; i < sec->items.len; ++i) {
        strbuf_free(&sec->items.v[i].key);
        strbuf_free(&sec->items.v[i].label);
    }
    arr_clear(&sec->items);
}

static void panels_assets_filter_free(struct panels_assets_filter_sec *sec)
{
    panels_assets_filter_items_clear(sec);
    arr_free(&sec->items);
    strbuf_arr_free(&sec->active);
    strbuf_arr_free(&sec->relevant);
    strbuf_free(&sec->search_last);
}

static struct str panels_assets_filter_key_at(
        const struct panels_assets_filter_sec *sec, uint64_t id)
{
    if (!id) return str_nil();
    size_t ix = (size_t) (id - 1U);
    return ix < sec->items.len ? strbuf_str(&sec->items.v[ix].key) : str_nil();
}

static bool panels_assets_filter_is_fav(
        const struct panels_assets_filter_sec *sec, struct str key)
{
    struct assets_db *db = session_assets_db();
    return sec->is_packs
        ? assets_db_is_favorite_pack(db, key)
        : assets_db_is_favorite_tag(db, key);
}

static bool panels_assets_filter_toggle_fav(
        struct panels_assets *ax, const struct panels_assets_filter_sec *sec, struct str key)
{
    struct assets_db *db = session_assets_db();
    bool fav = sec->is_packs
        ? assets_db_toggle_favorite_pack(db, key)
        : assets_db_toggle_favorite_tag(db, key);
    ax->last_gen = assets_db_gen(db);
    return fav;
}

static void panels_assets_filter_update_header(
        const struct panels_assets_filter_sec *sec, struct panels_assets_filter_ui *ui)
{
    bool has_active = sec->active.len > 0;
    if (!has_active)
        strbuf_set(ui_set(&ui->sec), sec->title);
    else
        strbuf_setf(ui_set(&ui->sec), "%.*s (%zu)", str_fmt(sec->title), sec->active.len);
    ui_section_set_active(&ui->sec, has_active);
    ui_widget_disabled(&ui->clear, !has_active);
}

static void panels_assets_filter_sync_icons(
        const struct panels_assets_filter_sec *sec, struct panels_assets_filter_ui *ui)
{
    for (size_t i = 0; i < ui->list.entries.len; ++i) {
        uint64_t user = ui->list.entries.v[i].user;
        struct str key = panels_assets_filter_key_at(sec, user);
        bool active = key.len && panels_assets_filter_find_active(sec, key) != SIZE_MAX;
        ui_list_set_icon(&ui->list, user, active ? icon_check : icon_nil);
    }
}

static bool panels_assets_filter_matches_search(
        const struct panels_assets_filter_item *item, struct str needle, bool ci)
{
    if (str_contains_ci(strbuf_str(&item->label), needle)) return true;
    return !ci && str_contains_ci(strbuf_str(&item->key), needle);
}

static void panels_assets_filter_add_row(
        const struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui,
        size_t i,
        bool active)
{
    const struct panels_assets_filter_item *it = &sec->items.v[i];
    bool fav = panels_assets_filter_is_fav(sec, strbuf_str(&it->key));
    if (sec->only.fav && !fav) return;

    struct strbuf *dst = ui_list_add_opts(
            &ui->list, (uint64_t) (i + 1U),
            (struct ui_list_add_opts) {
                .icon = active ? icon_check : icon_nil,
                .icon_right = fav ? icon_star : icon_nil,
                .icon_right_accent = fav,
            });
    strbuf_set(dst, strbuf_str(&it->label));
}

static bool panels_assets_filter_row_visible(
        const struct panels_assets_filter_sec *sec,
        const struct panels_assets_filter_item *it,
        struct str needle,
        bool active,
        size_t pass)
{
    if (sec->only.selected && !active) return false;
    if (sec->only.relevant) {
        if (pass == 0 && !active) return false;
        if (pass == 1 && (active
            || strbuf_arr_find(&sec->relevant, strbuf_str(&it->key), sec->ci) == SIZE_MAX))
            return false;
    }
    return !needle.len || panels_assets_filter_matches_search(it, needle, sec->ci);
}

static void panels_assets_filter_rebuild(
        const struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui)
{
    struct str needle = strbuf_str(&ui->search.buf);
    ui_list_rebuild(&ui->list, 0, true) {
        // When relevant_only is active, pin checked items at the top so an active
        // filter never silently vanishes when the main search or kind changes.
        size_t passes = sec->only.relevant ? 2U : 1U;
        for (size_t pass = 0; pass < passes; ++pass) {
            for (size_t i = 0; i < sec->items.len; ++i) {
                const struct panels_assets_filter_item *it = &sec->items.v[i];
                bool active = panels_assets_filter_find_active(sec, strbuf_str(&it->key)) != SIZE_MAX;
                if (!panels_assets_filter_row_visible(sec, it, needle, active, pass)) continue;
                panels_assets_filter_add_row(sec, ui, i, active);
            }
        }
    }
}

static void panels_assets_filter_apply_list_filter(
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui)
{
    bool now_filtered = !strbuf_empty(&ui->search.buf)
        || sec->only.fav || sec->only.selected || sec->only.relevant;
    if (!sec->list.filtered && now_filtered) {
        sec->scroll_saved = ui->list.scroll.y.off;
        sec->list.filtered = true;
    }

    panels_assets_filter_rebuild(sec, ui);
    if (now_filtered) {
        ui_scroll_to(&ui->list.scroll, 0, 0);
    }
    else {
        sec->list.filtered = false;
        ui_scroll_to(&ui->list.scroll, 0, sec->scroll_saved);
    }
}

static void panels_assets_filter_prune_active(
        struct panels_assets *ax, struct panels_assets_filter_sec *sec)
{
    struct assets_db *db = session_assets_db();
    if (!assets_db_pack_count(db)
     || assets_db_progress(db).state == assets_scan_running)
        return;

    for (size_t i = sec->active.len; i > 0; --i) {
        if (panels_assets_filter_has_item(sec, strbuf_str(&sec->active.v[i - 1U])))
            continue;
        strbuf_arr_erase(&sec->active, i - 1U);
        ax->dirty.query = true;
        ax->dirty.ui_cfg = true;
    }
}

static void panels_assets_filter_clear_active(
        struct panels_assets *ax,
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui,
        bool reset_selected_only)
{
    if (!sec->active.len) return;
    strbuf_arr_clear(&sec->active);
    if (sec->only.selected) {
        if (reset_selected_only) {
            sec->only.selected = false;
            ui_button_set_checked(&ui->selected, false);
            panels_assets_filter_apply_list_filter(sec, ui);
        }
        else {
            panels_assets_filter_rebuild(sec, ui);
        }
    }
    else {
        panels_assets_filter_sync_icons(sec, ui);
    }
    panels_assets_filter_update_header(sec, ui);
    ax->dirty.query = true;
    ax->dirty.ui_cfg = true;
}


// -----------------------------------------------------------------------------
// relevant facets & db sync
// -----------------------------------------------------------------------------

static void panels_assets_refresh_relevant_sec(
        struct panels_assets *ax, struct panels_assets_filter_sec *sec)
{
    const struct panels_assets_filter_sec *other = sec->is_packs ? &ax->filter.tags : &ax->filter.packs;
    locus_cleanup(arr_cleanup) str_arr views = {0};
    panels_assets_str_views(&other->active, &views);

    struct assets_db *db = session_assets_db();
    struct assets_query_opts opts = panels_assets_base_query_opts(ax);
    if (sec->is_packs) {
        opts.tags = views.v;
        opts.tags_len = views.len;
        assets_db_matching_packs(db, opts, &sec->relevant);
    }
    else {
        opts.packs = views.v;
        opts.packs_len = views.len;
        assets_db_matching_tags(db, opts, &sec->relevant);
    }
}

static void panels_assets_refresh_relevant(struct panels_assets *ax)
{
    if (ax->filter.packs.only.relevant) {
        panels_assets_refresh_relevant_sec(ax, &ax->filter.packs);
        panels_assets_filter_rebuild(&ax->filter.packs, &ax->ui.filter.packs);
    }
    if (ax->filter.tags.only.relevant) {
        panels_assets_refresh_relevant_sec(ax, &ax->filter.tags);
        panels_assets_filter_rebuild(&ax->filter.tags, &ax->ui.filter.tags);
    }
}

struct panels_assets_pack_opt
{
    struct str pack_id;
    struct str label;
};

static int panels_assets_pack_cmp(const void *a_raw, const void *b_raw)
{
    const struct panels_assets_pack_opt *a = a_raw;
    const struct panels_assets_pack_opt *b = b_raw;
    int c = str_cmp_ci(a->label, b->label);
    if (c != 0) return c;
    return str_cmp_ci(a->pack_id, b->pack_id);
}

static int panels_assets_tag_cmp(const void *a_raw, const void *b_raw)
{
    return str_cmp_ci_tie(*(const struct str *) a_raw, *(const struct str *) b_raw);
}

static int panels_assets_tag_eq_cmp(const void *a_raw, const void *b_raw)
{
    return str_cmp_ci(*(const struct str *) a_raw, *(const struct str *) b_raw);
}

static void panels_assets_sync_packs(struct panels_assets *ax)
{
    panels_assets_filter_items_clear(&ax->filter.packs);

    struct assets_db *db = session_assets_db();
    locus_cleanup(arr_cleanup) arr(struct panels_assets_pack_opt) list = {0};
    size_t n_packs = assets_db_pack_count(db);
    for (size_t i = 0; i < n_packs; ++i) {
        struct assets_pack_info p = {0};
        if (!assets_db_pack_at(db, i, &p) || p.disabled) continue;
        struct str label = p.name.len ? p.name : p.pack_id;
        arr_push(&list, (struct panels_assets_pack_opt) { .pack_id = p.pack_id, .label = label });
    }
    arr_sort(&list, panels_assets_pack_cmp);

    locus_cleanup(arr_cleanup) str_arr seen = {0};
    for (size_t i = 0; i < list.len; ++i) {
        if (!str_arr_push_unique(&seen, list.v[i].pack_id, false)) continue;
        arr_push(&ax->filter.packs.items, (struct panels_assets_filter_item) {
            .key = strbuf_from(list.v[i].pack_id),
            .label = strbuf_from(list.v[i].label),
        });
    }

    panels_assets_filter_prune_active(ax, &ax->filter.packs);
    panels_assets_filter_rebuild(&ax->filter.packs, &ax->ui.filter.packs);
    panels_assets_filter_update_header(&ax->filter.packs, &ax->ui.filter.packs);
}

static void panels_assets_sync_tags(struct panels_assets *ax)
{
    panels_assets_filter_items_clear(&ax->filter.tags);

    struct assets_db *db = session_assets_db();
    locus_cleanup(arr_cleanup) str_arr raw = {0};
    size_t n_tags = assets_db_tag_count(db);
    for (size_t i = 0; i < n_tags; ++i) {
        struct str t = assets_db_tag_at(db, i);
        if (t.len) arr_push(&raw, t);
    }

    const struct assets_cfg *cfg = assets_db_cfg(db);
    for (size_t i = 0; i < cfg->user_tags.list.len; ++i) {
        const struct assets_user_tag_cfg *u = &cfg->user_tags.list.v[i];
        for (size_t k = 0; k < u->tags.len; ++k) {
            struct str t = strbuf_str(&u->tags.v[k]);
            if (t.len) arr_push(&raw, t);
        }
    }
    arr_sort(&raw, panels_assets_tag_cmp);
    arr_unique(&raw, panels_assets_tag_eq_cmp);

    for (size_t i = 0; i < raw.len; ++i) {
        arr_push(&ax->filter.tags.items, (struct panels_assets_filter_item) {
            .key = strbuf_from(raw.v[i]),
            .label = strbuf_from(raw.v[i]),
        });
    }

    panels_assets_filter_prune_active(ax, &ax->filter.tags);
    panels_assets_filter_rebuild(&ax->filter.tags, &ax->ui.filter.tags);
    panels_assets_filter_update_header(&ax->filter.tags, &ax->ui.filter.tags);
}


// -----------------------------------------------------------------------------
// splitters, events, & reset
// -----------------------------------------------------------------------------

static void panels_assets_filter_set_h(
        struct panels_assets *ax, struct panels_assets_filter_sec *sec, unit h)
{
    sec->list.h = h;
    ui_node_set_h(&ax->ui.panel->layout, sec->node.list, ui_px(h));
}

static bool panels_assets_filter_sync_open(
        struct panels_assets *ax,
        struct panels_assets_filter_sec *sec,
        const struct panels_assets_filter_ui *ui)
{
    bool open = ui_section_open(&ui->sec);
    if (open != sec->last_open) {
        sec->last_open = open;
        ax->dirty.ui_cfg = true;
    }
    ui_node_visible(&ax->ui.panel->layout, sec->node.split, open);
    return open;
}

static void panels_assets_filter_budget(
        const struct panels_assets *ax, unit content_h, unit open_n, unit *budget_out, unit *min_h_out)
{
    unit pick_res = ax->pick.active ? panels_assets_pick_banner_reserve : 0;
    unit budget = locus_max(
            content_h - panels_assets_filter_base_reserve - pick_res
            - open_n * panels_assets_filter_sec_chrome,
            (unit) 0);
    *budget_out = budget;
    *min_h_out = locus_min(panels_assets_filter_list_min_h, budget / open_n);
}

static void panels_assets_filter_clamp_one(
        struct panels_assets *ax,
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui,
        unit min_h,
        unit max_h)
{
    ui->split.min = min_h;
    ui->split.max = max_h;

    unit clamped = locus_bound(sec->list.h, min_h, max_h);
    if (clamped != sec->list.h)
        panels_assets_filter_set_h(ax, sec, clamped);
}

static void panels_assets_event_one_split(
        struct panels_assets *ax,
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui,
        unit min_h,
        unit max_h)
{
    panels_assets_filter_clamp_one(ax, sec, ui, min_h, max_h);

    if (ui_splitter_event(&ui->split)) {
        panels_assets_filter_set_h(ax, sec, sec->list.h);
        panels_assets_bump_vgen(ax);
        ax->dirty.ui_cfg = true;
    }
}

static unit panels_assets_filter_max_one(unit budget, unit min_h)
{
    return locus_min(panels_assets_filter_list_max_h, locus_max(budget - min_h, (unit) 0));
}

static void panels_assets_rebalance_dual(struct panels_assets *ax, unit budget, unit min_h)
{
    unit sum = ax->filter.tags.list.h + ax->filter.packs.list.h;
    if (sum <= budget) return;

    unit max_one = panels_assets_filter_max_one(budget, min_h);
    unit t_h = (sum > 0)
        ? (unit) (((int64_t) ax->filter.tags.list.h * budget) / sum)
        : (budget / 2);
    t_h = locus_bound(t_h, min_h, max_one);
    unit p_h = locus_bound(budget - t_h, min_h, max_one);
    panels_assets_filter_set_h(ax, &ax->filter.tags, t_h);
    panels_assets_filter_set_h(ax, &ax->filter.packs, p_h);
}

static void panels_assets_event_dual_splits(struct panels_assets *ax, unit budget, unit min_h)
{
    bool packs_drag = ui_capture_is(&ax->ui.filter.packs.split.w);
    bool tags_drag = ui_capture_is(&ax->ui.filter.tags.split.w);
    if (!packs_drag && !tags_drag)
        panels_assets_rebalance_dual(ax, budget, min_h);

    unit max_one = panels_assets_filter_max_one(budget, min_h);
    struct panels_assets_filter_sec *first_s = packs_drag ? &ax->filter.packs : &ax->filter.tags;
    struct panels_assets_filter_ui *first_u = packs_drag ? &ax->ui.filter.packs : &ax->ui.filter.tags;
    struct panels_assets_filter_sec *second_s = packs_drag ? &ax->filter.tags : &ax->filter.packs;
    struct panels_assets_filter_ui *second_u = packs_drag ? &ax->ui.filter.tags : &ax->ui.filter.packs;

    panels_assets_event_one_split(ax, first_s, first_u, min_h, max_one);
    if (first_s->list.h + second_s->list.h > budget)
        panels_assets_filter_set_h(ax, second_s, locus_max(budget - first_s->list.h, (unit) 0));

    panels_assets_event_one_split(ax, second_s, second_u, min_h, max_one);
    if (first_s->list.h + second_s->list.h > budget)
        panels_assets_filter_set_h(ax, first_s, locus_max(budget - second_s->list.h, (unit) 0));
}

static void panels_assets_apply_filter_splits(
        struct panels_assets *ax, unit content_h, bool poll_events)
{
    bool tags_open = poll_events
        ? panels_assets_filter_sync_open(ax, &ax->filter.tags, &ax->ui.filter.tags)
        : ui_section_open(&ax->ui.filter.tags.sec);
    bool packs_open = poll_events
        ? panels_assets_filter_sync_open(ax, &ax->filter.packs, &ax->ui.filter.packs)
        : ui_section_open(&ax->ui.filter.packs.sec);

    unit open_n = (tags_open ? 1 : 0) + (packs_open ? 1 : 0);
    if (!open_n || content_h <= 0) return;

    unit budget = 0, min_h = 0;
    panels_assets_filter_budget(ax, content_h, open_n, &budget, &min_h);

    if (tags_open && packs_open) {
        if (poll_events) {
            panels_assets_event_dual_splits(ax, budget, min_h);
            return;
        }
        panels_assets_rebalance_dual(ax, budget, min_h);
        unit max_one = panels_assets_filter_max_one(budget, min_h);
        panels_assets_filter_clamp_one(ax, &ax->filter.tags, &ax->ui.filter.tags, min_h, max_one);
        panels_assets_filter_clamp_one(ax, &ax->filter.packs, &ax->ui.filter.packs, min_h, max_one);
        return;
    }

    struct panels_assets_filter_sec *sec = tags_open ? &ax->filter.tags : &ax->filter.packs;
    struct panels_assets_filter_ui *ui = tags_open ? &ax->ui.filter.tags : &ax->ui.filter.packs;
    unit max_h = locus_bound(budget, min_h, panels_assets_filter_list_max_h);
    if (poll_events) panels_assets_event_one_split(ax, sec, ui, min_h, max_h);
    else panels_assets_filter_clamp_one(ax, sec, ui, min_h, max_h);
}

static void panels_assets_filter_event_toolbar(
        struct panels_assets *ax,
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui)
{
    bool filter_changed = false;
    (void) ui_input_poll(&ui->search);
    struct str cur = strbuf_str(&ui->search.buf);
    if (!str_eq(cur, strbuf_str(&sec->search_last))) {
        strbuf_set(&sec->search_last, cur);
        filter_changed = true;
        ax->dirty.ui_cfg = true;
    }
    if (ui_button_event(&ui->fav)) {
        sec->only.fav = ui_button_checked(&ui->fav);
        filter_changed = true;
        ax->dirty.ui_cfg = true;
    }
    if (ui_button_event(&ui->selected)) {
        sec->only.selected = ui_button_checked(&ui->selected);
        filter_changed = true;
        ax->dirty.ui_cfg = true;
    }
    if (ui_button_event(&ui->relevant)) {
        sec->only.relevant = ui_button_checked(&ui->relevant);
        if (sec->only.relevant) panels_assets_refresh_relevant_sec(ax, sec);
        filter_changed = true;
        ax->dirty.ui_cfg = true;
    }
    if (filter_changed)
        panels_assets_filter_apply_list_filter(sec, ui);

    if (ui_button_event(&ui->clear))
        panels_assets_filter_clear_active(ax, sec, ui, true);
}

static void panels_assets_filter_event(
        struct panels_assets *ax,
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui)
{
    if (!ui_section_open(&ui->sec)) return;

    panels_assets_filter_event_toolbar(ax, sec, ui);

    uint64_t hit = ui_list_event(&ui->list);
    uint64_t fav_hit = ui_list_icon_right_id(&ui->list);
    if (!fav_hit) fav_hit = ui_list_context_id(&ui->list);
    struct str fav_key = panels_assets_filter_key_at(sec, fav_hit);
    if (fav_key.len) {
        bool now_fav = panels_assets_filter_toggle_fav(ax, sec, fav_key);
        if (sec->only.fav)
            panels_assets_filter_rebuild(sec, ui);
        else
            ui_list_set_icon_right(&ui->list, fav_hit, now_fav ? icon_star : icon_nil, now_fav);
    }

    bool clicked = ui_list_clicked(&ui->list);
    bool activated = ui_list_activated(&ui->list);
    if (!clicked && !activated) return;

    struct str key = panels_assets_filter_key_at(sec, hit);
    if (!key.len) return;

    size_t found = panels_assets_filter_find_active(sec, key);
    bool now_active = (found == SIZE_MAX);
    if (now_active) arr_push(&sec->active, strbuf_from(key));
    else strbuf_arr_erase(&sec->active, found);

    if (sec->only.selected)
        panels_assets_filter_rebuild(sec, ui);
    else
        ui_list_set_icon(&ui->list, hit, now_active ? icon_check : icon_nil);
    if (clicked) ui_list_deselect(&ui->list);
    panels_assets_filter_update_header(sec, ui);
    ax->dirty.query = true;
    ax->dirty.ui_cfg = true;
}

static void panels_assets_event_filter_sections(struct panels_assets *ax)
{
    panels_assets_apply_filter_splits(ax, ax->ui.panel->content.h, true);
    panels_assets_filter_event(ax, &ax->filter.tags, &ax->ui.filter.tags);
    panels_assets_filter_event(ax, &ax->filter.packs, &ax->ui.filter.packs);
}

static void panels_assets_filter_reset(
        struct panels_assets *ax,
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui)
{
    strbuf_arr_clear(&sec->active);
    strbuf_arr_clear(&sec->relevant);
    strbuf_clear(&sec->search_last);
    ui_input_clear(&ui->search);
    sec->scroll_saved = 0;
    sec->list.filtered = false;
    sec->only = (typeof(sec->only)) {0};
    sec->last_open = false;
    ui_button_set_checked(&ui->fav, false);
    ui_button_set_checked(&ui->selected, false);
    ui_button_set_checked(&ui->relevant, false);
    panels_assets_filter_set_h(ax, sec, panels_assets_filter_list_h);
    ui_section_set_open(&ui->sec, false);
    ui_node_visible(&ax->ui.panel->layout, sec->node.split, false);
    ui_list_deselect(&ui->list);
    ui_scroll_to(&ui->list.scroll, 0, 0);
}

static void panels_assets_filter_restore(
        struct panels_assets *ax,
        struct panels_assets_filter_sec *sec,
        struct panels_assets_filter_ui *ui,
        const struct assets_filter_sec_cfg *cfg)
{
    panels_assets_filter_reset(ax, sec, ui);

    unit h = (cfg->list_h > 0)
        ? locus_bound(cfg->list_h, panels_assets_filter_list_min_h, panels_assets_filter_list_max_h)
        : panels_assets_filter_list_h;
    panels_assets_filter_set_h(ax, sec, h);

    sec->last_open = cfg->open;
    ui_section_set_open(&ui->sec, cfg->open);
    ui_node_visible(&ax->ui.panel->layout, sec->node.split, cfg->open);

    ui_input_set_end_str(&ui->search, strbuf_str(&cfg->search));
    strbuf_set(&sec->search_last, strbuf_str(&ui->search.buf));

    sec->only.fav = cfg->only.fav;
    sec->only.selected = cfg->only.selected;
    sec->only.relevant = cfg->only.relevant;
    sec->list.filtered = !strbuf_empty(&sec->search_last)
        || sec->only.fav || sec->only.selected || sec->only.relevant;
    ui_button_set_checked(&ui->fav, sec->only.fav);
    ui_button_set_checked(&ui->selected, sec->only.selected);
    ui_button_set_checked(&ui->relevant, sec->only.relevant);

    for (size_t i = 0; i < cfg->active.len; ++i) {
        struct str s = strbuf_str(&cfg->active.v[i]);
        if (!str_empty(s)) (void) strbuf_arr_push_unique(&sec->active, s, sec->ci);
    }
}

static void panels_assets_filter_capture(
        const struct panels_assets_filter_sec *sec,
        const struct panels_assets_filter_ui *ui,
        struct assets_filter_sec_cfg *out)
{
    *out = (struct assets_filter_sec_cfg) {
        .open = ui_section_open(&ui->sec),
        .list_h = (sec->list.h != panels_assets_filter_list_h) ? sec->list.h : 0,
        .only = {
            .fav = sec->only.fav,
            .selected = sec->only.selected,
            .relevant = sec->only.relevant,
        },
        .search = strbuf_clone(&ui->search.buf),
    };
    strbuf_arr_copy(&out->active, &sec->active);
}
