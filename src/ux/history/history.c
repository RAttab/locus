/* history.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_history_free(void *);
static void ux_history_show(void *);
static void ux_history_hide(void *);
static void ux_history_event(void *);
static void ux_history_layout(void *, struct rect area);
static void ux_history_render(void *, struct rect area);
static struct rect ux_history_elem(void *, struct str elem);
static void ux_history_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// sync & bookmark helpers
// -----------------------------------------------------------------------------

static void ux_history_sync_bookmarks(struct ux_history *hi, const struct hist_tree *h)
{
    size_t count = h ? hist_bookmark_count(h) : 0;
    ui_node_visible(&hi->ui.panel->layout, hi->bm_wrap, count > 0);

    unit prev_off = hi->ui.bookmarks.scroll.y.off;
    ui_list_clear(&hi->ui.bookmarks);
    if (!count) return;

    hist_id cur = hist_current(h);
    uint64_t sel_id = 0;
    for (size_t i = 0; i < count; ++i) {
        struct hist_bookmark bm = {0};
        if (!hist_bookmark_at(h, i, &bm)) continue;

        uint64_t uid = (uint64_t) (i + 1U);
        struct strbuf *sb = ui_list_add_opts(&hi->ui.bookmarks, uid, (struct ui_list_add_opts) {
            .icon = icon_bookmark,
            .icon_right = icon_trash,
        });
        strbuf_set(sb, bm.name);
        if (bm.node_id == cur && !sel_id) sel_id = uid;
    }

    if (sel_id) (void) ui_list_select(&hi->ui.bookmarks, sel_id);
    else ui_list_deselect(&hi->ui.bookmarks);

    size_t rows = locus_min(count, (size_t) 4);
    unit list_h = (unit) rows * ui_row_h + ui_pad_well.h * 2;
    ui_node_set_h(&hi->ui.panel->layout, hi->bm_list_node, ui_px(list_h));
    ui_scroll_to(&hi->ui.bookmarks.scroll, 0, prev_off);
}

static void ux_history_sync(struct ux_history *hi)
{
    const struct hist_tree *h = ux_editor_hist();
    ui_widget_disabled(&hi->ui.undo, !h || !hist_can_undo(h));
    ui_widget_disabled(&hi->ui.redo, !h || !hist_can_redo(h));

    ux_history_sync_bookmarks(hi, h);
    ux_hist_graph_rebuild(hi, h);

    hi->bm_target = hist_id_nil;
    hi->last_hist_gen = ux_editor_hist_gen();
}

static void ux_history_commit_bookmark(struct ux_history *hi)
{
    struct hist_tree *h = ux_editor_hist();
    if (!h) return;

    const char *cs = nullptr;
    size_t len = ui_input_get_str(&hi->ui.bm_input, &cs);
    struct str name = str_trim(make_str(cs, len));
    if (!name.len) {
        ui_input_focus(&hi->ui.bm_input);
        return;
    }

    hist_id target = hi->bm_target ? hi->bm_target : hist_current(h);
    ux_editor_add_bookmark_at(target, name);
    hi->bm_target = hist_id_nil;
    ui_input_clear(&hi->ui.bm_input);
}

static void ux_history_del_node_bookmarks(hist_id node_id)
{
    const struct hist_tree *h = ux_editor_hist();
    if (!h || !node_id) return;

    locus_cleanup(strbuf_arr_free) strbuf_arr names = {0};
    size_t n = hist_bookmark_count(h);
    for (size_t i = 0; i < n; ++i) {
        struct hist_bookmark bm = {0};
        if (hist_bookmark_at(h, i, &bm) && bm.node_id == node_id)
            (void) arr_push(&names, strbuf_from(bm.name));
    }
    for (size_t i = 0; i < names.len; ++i)
        ux_editor_del_bookmark(strbuf_str(&names.v[i]));
}

static void ux_history_poll_menu(struct ux_history *hi)
{
    uint64_t picked = ui_menu_poll(hi);
    if (!picked) return;

    switch ((enum ux_hist_menu_id) picked)
    {
    case ux_hist_menu_jump: {
        ux_editor_jump_hist(hi->ctx_node);
        break;
    }
    case ux_hist_menu_bm_add: {
        hi->bm_target = hi->ctx_node;
        ui_input_focus(&hi->ui.bm_input);
        ui_input_select_all(&hi->ui.bm_input);
        break;
    }
    case ux_hist_menu_bm_del: {
        ux_history_del_node_bookmarks(hi->ctx_node);
        break;
    }
    default: { break; }
    }
}


// -----------------------------------------------------------------------------
// lifecycle, events & render
// -----------------------------------------------------------------------------

void ux_history_focus_bookmark(void)
{
    if (!ux_view_exists(ux_view_history)) return;
    struct ux_history *hi = ux_state(ux_view_history);
    if (!hi) return;
    hi->bm_target = hist_id_nil;
    hi->pending_bm_focus = true;
    ui_input_focus(&hi->ui.bm_input);
    ui_input_select_all(&hi->ui.bm_input);
}

void ux_history_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(ux_hist_default_w, 0), "History");
    ui_panel_set_resizable(panel, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_right,
        .min = make_dim(ux_hist_min_w, 0),
        .max = make_dim(ux_hist_max_w, 0),
    });

    struct ux_history *hi = mem_alloc_t(hi);
    ux_history_init_widgets(hi, panel);
    ux_history_build_layout(hi);
    ux_history_sync(hi);

    *state = (struct ux_view_state) {
        .state = hi,
        .view = ux_view_history,
        .slots = ux_slot_left,
        .panel = panel,
        .fn = {
            .free = ux_history_free,
            .show = ux_history_show,
            .hide = ux_history_hide,
            .event = ux_history_event,
            .layout = ux_history_layout,
            .render = ux_history_render,
            .elem = ux_history_elem,
            .elem_list = ux_history_elem_list,
        },
    };
}

static void ux_history_free(void *state)
{
    struct ux_history *hi = state;
    if (ui_menu_is_open(hi)) ui_menu_close_popup();
    ux_hist_graph_free(&hi->graph);
    ui_panel_free(hi->ui.panel);
    mem_free(hi);
}

static void ux_history_show(void *state)
{
    struct ux_history *hi = state;
    ux_history_sync(hi);
    if (hi->pending_bm_focus) {
        hi->pending_bm_focus = false;
        ui_input_focus(&hi->ui.bm_input);
        ui_input_select_all(&hi->ui.bm_input);
    }
}

static void ux_history_hide(void *state)
{
    struct ux_history *hi = state;
    if (ui_menu_is_open(hi)) ui_menu_close_popup();
    ui_widget_deactivate(&hi->graph.scroll.w);
    hi->bm_target = hist_id_nil;
    hi->pending_bm_focus = false;
}

static void ux_history_event(void *state)
{
    struct ux_history *hi = state;
    if (hi->last_hist_gen != ux_editor_hist_gen())
        ux_history_sync(hi);

    if (ui_cmd_poll(ux_cmd_history_bookmark)) {
        hi->bm_target = hist_id_nil;
        ui_input_focus(&hi->ui.bm_input);
        ui_input_select_all(&hi->ui.bm_input);
    }

    ux_history_poll_menu(hi);

    if (ui_button_event(&hi->ui.undo)) ux_editor_undo();
    if (ui_button_event(&hi->ui.redo)) ux_editor_redo();

    bool sub_bm = ui_input_event(&hi->ui.bm_input);
    if (sub_bm || ui_button_event(&hi->ui.bm_add))
        ux_history_commit_bookmark(hi);

    (void) ui_section_event(&hi->ui.bm_sec);

    uint64_t sel_bm = ui_list_event(&hi->ui.bookmarks);
    uint64_t del_bm = ui_list_icon_right_id(&hi->ui.bookmarks);
    const struct hist_tree *h = ux_editor_hist();
    if (h && del_bm > 0) {
        struct hist_bookmark bm = {0};
        if (hist_bookmark_at(h, (size_t) (del_bm - 1U), &bm))
            ux_editor_del_bookmark(bm.name);
    }
    else if (h && sel_bm > 0) {
        struct hist_bookmark bm = {0};
        if (hist_bookmark_at(h, (size_t) (sel_bm - 1U), &bm))
            ux_editor_jump_hist(bm.node_id);
    }

    ux_hist_graph_event(hi);

    if (hi->last_hist_gen != ux_editor_hist_gen())
        ux_history_sync(hi);
}

static void ux_history_layout(void *state, struct rect)
{
    struct ux_history *hi = state;
    if (hi->last_hist_gen != ux_editor_hist_gen())
        ux_history_sync(hi);
}

static void ux_history_render(void *state, struct rect)
{
    ux_hist_graph_render((struct ux_history *) state);
}

static struct rect ux_history_elem(void *state, struct str elem)
{
    const struct ux_history *hi = state;
    if (str_eq(elem, str_lit("menu")))
        return ui_menu_is_open(hi) ? ui_menu_rect(0) : rect_nil();
    return ux_hist_graph_elem(hi, elem);
}

static void ux_history_elem_list(void *state, ui_id_arr *out)
{
    const struct ux_history *hi = state;
    if (ui_menu_is_open(hi)) {
        struct rect mr = ui_menu_rect(0);
        if (mr.w > 0 && mr.h > 0) arr_push(out, "menu");
    }
    ux_hist_graph_elem_list(hi, out);
}
