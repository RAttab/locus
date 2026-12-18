/* history.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void panels_history_free(void *);
static void panels_history_show_arg(void *, uint64_t arg);
static void panels_history_hide(void *);
static void panels_history_sync(void *, uint32_t dirty);
static void panels_history_event(void *);
static void panels_history_render(void *, struct rect area);
static struct rect panels_history_elem(void *, struct str elem);
static void panels_history_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// sync & bookmark helpers
// -----------------------------------------------------------------------------

static void panels_history_sync_bookmarks(struct panels_history *hi, const struct hist_tree *h)
{
    size_t count = h ? hist_bookmark_count(h) : 0;
    ui_node_visible(&hi->ui.panel->layout, hi->bm_wrap, count > 0);
    if (!count) {
        ui_list_clear(&hi->ui.bookmarks);
        ui_list_deselect(&hi->ui.bookmarks);
        ui_scroll_to(&hi->ui.bookmarks.scroll, 0, 0);
        return;
    }

    hist_id cur = hist_current(h);
    uint64_t sel_id = 0;
    for (size_t i = 0; i < count; ++i) {
        struct hist_bookmark bm = {0};
        if (hist_bookmark_at(h, i, &bm) && bm.node_id == cur) {
            sel_id = (uint64_t) (i + 1U);
            break;
        }
    }

    ui_list_rebuild(&hi->ui.bookmarks, sel_id, true) {
        for (size_t i = 0; i < count; ++i) {
            struct hist_bookmark bm = {0};
            if (!hist_bookmark_at(h, i, &bm)) continue;

            uint64_t uid = (uint64_t) (i + 1U);
            struct strbuf *sb = ui_list_add_opts(&hi->ui.bookmarks, uid, (struct ui_list_add_opts) {
                .icon = icon_bookmark,
                .icon_right = icon_trash,
            });
            strbuf_set(sb, bm.name);
        }
    }

    size_t rows = locus_min(count, (size_t) 4);
    unit list_h = (unit) rows * ui_row_h + ui_pad_well.h * 2;
    ui_node_set_h(&hi->ui.panel->layout, hi->bm_list_node, ui_px(list_h));
}

static void panels_history_sync_state(struct panels_history *hi)
{
    const struct hist_tree *h = session_hist();
    ui_widget_disabled(&hi->ui.undo, !h || !hist_can_undo(h));
    ui_widget_disabled(&hi->ui.redo, !h || !hist_can_redo(h));

    panels_history_sync_bookmarks(hi, h);
    panels_hist_graph_rebuild(hi, h);

    hi->bm_target = hist_id_nil;
}

static void panels_history_focus_bookmark(struct panels_history *hi)
{
    hi->bm_target = hist_id_nil;
    ui_input_focus(&hi->ui.bm_input);
    ui_input_select_all(&hi->ui.bm_input);
}

static bool panels_history_commit_bookmark(struct panels_history *hi)
{
    struct hist_tree *h = session_hist();
    if (!h) return false;

    struct str name = ui_input_str(&hi->ui.bm_input);
    if (!name.len) {
        ui_input_focus(&hi->ui.bm_input);
        return false;
    }

    hist_id target = hi->bm_target ? hi->bm_target : hist_current(h);
    session_add_bookmark_at(target, name);
    hi->bm_target = hist_id_nil;
    ui_input_clear(&hi->ui.bm_input);
    return true;
}

static void panels_history_del_node_bookmarks(hist_id node_id)
{
    const struct hist_tree *h = session_hist();
    if (!h || !node_id) return;

    locus_cleanup(strbuf_arr_free) strbuf_arr names = {0};
    size_t n = hist_bookmark_count(h);
    for (size_t i = 0; i < n; ++i) {
        struct hist_bookmark bm = {0};
        if (hist_bookmark_at(h, i, &bm) && bm.node_id == node_id)
            (void) arr_push(&names, strbuf_from(bm.name));
    }
    for (size_t i = 0; i < names.len; ++i)
        session_del_bookmark(strbuf_str(&names.v[i]));
}

static bool panels_history_poll_menu(struct panels_history *hi)
{
    uint64_t picked = ui_menu_poll(hi);
    if (!picked) return false;

    switch ((enum panels_hist_menu_id) picked)
    {
    case panels_hist_menu_jump: {
        session_jump_hist(hi->ctx_node);
        return true;
    }
    case panels_hist_menu_bm_add: {
        hi->bm_target = hi->ctx_node;
        ui_input_focus(&hi->ui.bm_input);
        ui_input_select_all(&hi->ui.bm_input);
        return false;
    }
    case panels_hist_menu_bm_del: {
        panels_history_del_node_bookmarks(hi->ctx_node);
        return true;
    }
    default: { return false; }
    }
}


// -----------------------------------------------------------------------------
// lifecycle, events & render
// -----------------------------------------------------------------------------

static void panels_history_init(struct chrome_view_state *state)
{
    struct ui_panel *panel = chrome_drawer_alloc(
            "History", ui_panel_edge_right,
            panels_hist_default_w, panels_hist_min_w, panels_hist_max_w);

    struct panels_history *hi = mem_alloc_t(hi);
    panels_history_init_widgets(hi, panel);
    panels_history_build_layout(hi);
    panels_history_sync_state(hi);

    *state = (struct chrome_view_state) {
        .state = hi,
        .view = chrome_view_history,
        .slots = chrome_slot_left,
        .topics = session_topic_history,
        .panel = panel,
        .fn = {
            .free = panels_history_free,
            .show_arg = panels_history_show_arg,
            .hide = panels_history_hide,
            .sync = panels_history_sync,
            .event = panels_history_event,
            .render = panels_history_render,
            .elem = panels_history_elem,
            .elem_list = panels_history_elem_list,
        },
    };
}

static void panels_history_free(void *state)
{
    struct panels_history *hi = state;
    panels_hist_graph_free(&hi->graph);
    ui_panel_free(hi->ui.panel);
    mem_free(hi);
}

static void panels_history_show_arg(void *state, uint64_t arg)
{
    struct panels_history *hi = state;
    panels_history_sync_state(hi);
    if (arg == 1) panels_history_focus_bookmark(hi);
}

static void panels_history_hide(void *state)
{
    struct panels_history *hi = state;
    ui_widget_deactivate(&hi->graph.scroll.w);
    hi->bm_target = hist_id_nil;
}

static void panels_history_sync(void *state, uint32_t dirty)
{
    if (dirty & session_topic_history)
        panels_history_sync_state(state);
}

static void panels_history_event(void *state)
{
    struct panels_history *hi = state;

    if (ui_cmd_poll(chrome_cmd_history_bookmark))
        panels_history_focus_bookmark(hi);

    bool bm_stale = panels_history_poll_menu(hi);

    if (ui_button_event(&hi->ui.undo)) { session_undo(); bm_stale = true; }
    if (ui_button_event(&hi->ui.redo)) { session_redo(); bm_stale = true; }

    bool sub_bm = ui_input_event(&hi->ui.bm_input);
    bool add_bm = ui_button_event(&hi->ui.bm_add);
    if ((sub_bm || add_bm) && panels_history_commit_bookmark(hi))
        bm_stale = true;

    uint64_t sel_bm = ui_list_event(&hi->ui.bookmarks);
    uint64_t del_bm = ui_list_icon_right_id(&hi->ui.bookmarks);
    const struct hist_tree *h = session_hist();
    if (!bm_stale && h && del_bm > 0) {
        struct hist_bookmark bm = {0};
        if (hist_bookmark_at(h, (size_t) (del_bm - 1U), &bm))
            session_del_bookmark(bm.name);
    }
    else if (!bm_stale && h && sel_bm > 0) {
        struct hist_bookmark bm = {0};
        if (hist_bookmark_at(h, (size_t) (sel_bm - 1U), &bm))
            session_jump_hist(bm.node_id);
    }

    panels_hist_graph_event(hi);
}

static void panels_history_render(void *state, struct rect)
{
    panels_hist_graph_render(state);
}

static struct rect panels_history_elem(void *state, struct str elem)
{
    return panels_hist_graph_elem(state, elem);
}

static void panels_history_elem_list(void *state, ui_id_arr *out)
{
    panels_hist_graph_elem_list(state, out);
}
