/* hist.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// history push & post-commit plumbing
// -----------------------------------------------------------------------------

static bool session_pick_targets_valid(void)
{
    if (sess.assets.pick.kind == session_pick_nil ||
        sess.assets.pick.kind == session_pick_stamp_set)
        return true;
    if (sess.assets.pick.kind == session_pick_level_bg) {
        return map_level_c(sess.map, sess.assets.pick.level_id) != nullptr
            && sess.map->active_level == sess.assets.pick.level_id;
    }
    if (sess.map->active_level != sess.assets.pick.level_id) return false;
    if (sess.assets.pick.kind == session_pick_area_op ||
        sess.assets.pick.kind == session_pick_scatter_palette)
    {
        return session_entity_on_active_level(sess.assets.pick.op_id)
            && map_area_op_get_c(sess.map, sess.assets.pick.op_id, nullptr) != nullptr;
    }
    for (size_t i = 0; i < sess.assets.pick.entity_ids.len; ++i) {
        if (!session_entity_on_active_level(sess.assets.pick.entity_ids.v[i]))
            return false;
    }
    return true;
}

#ifndef __SANITIZE_ADDRESS__
static inline bool session_hist_coalesce_validate_fast(void) { return true; }
#else
static inline bool session_hist_coalesce_validate_fast(void) { return false; }
#endif

static bool session_validate_doc(bool coalesced)
{
    if (session_hist_coalesce_validate_fast() &&
        coalesced && !sess.val.overflow && sess.val.len > 0)
    {
        for (size_t i = 0; i < sess.val.len; ++i) {
            if (!map_validate_entity(sess.map, sess.val.ids[i])) {
                session_val_reset();
                return false;
            }
        }
        session_val_reset();
        return true;
    }
    (void) coalesced;
    session_val_reset();
    return map_validate(sess.map);
}

static void session_emit_post_hist(uint32_t topics)
{
    if (session_prune_selection_internal())
        topics |= session_topic_selection;

    if (!session_pick_targets_valid()) {
        session_pick_record_light_edit();
        session_pick_clear();
        session_restore_tool_assets_ctx();
        topics |= session_topic_pick | session_topic_assets;
    }
    session_emit(topics);
}

static void session_post_hist_ex(uint32_t topics, bool coalesced)
{
    assert(session_validate_doc(coalesced));
    session_emit_post_hist(topics);
}

static void session_post_hist(uint32_t topics)
{
    session_post_hist_ex(topics, false);
}

static size_t session_brush_mem_bytes(const struct map_brush *b)
{
    if (!b) return 0;
    return b->name.cap + b->asset.uri.cap
        + b->chunks.len * (sizeof(*b->chunks.v) + sizeof(*b->chunks.v[0]));
}

static void session_tx_begin(struct str label)
{
    if (!hist_in_tx(sess.hist))
        sess.delta.tx_mark = session_delta_capture();
    hist_tx_begin(sess.hist, label);
}

static void session_tx_abort(void)
{
    hist_tx_abort(sess.hist, sess.map);
    if (!hist_in_tx(sess.hist))
        session_delta_restore(&sess.delta.tx_mark);
    sess.delta.push_mark = (struct session_delta_snap) {0};
}

static hist_id session_tx_end(uint64_t coalesce_key)
{
    hist_id id = hist_tx_end(sess.hist, coalesce_key);
    if (!hist_in_tx(sess.hist)) {
        if (!id) session_delta_restore(&sess.delta.tx_mark);
        else sess.delta.tx_mark = (struct session_delta_snap) {0};
        sess.delta.push_mark = (struct session_delta_snap) {0};
    }
    return id;
}

static hist_id session_push_hist_ex(
        const struct hist_ops *ops,
        void *cmd,
        struct str label,
        uint64_t coalesce_key,
        size_t mem_bytes,
        uint32_t topics,
        bool emit_now,
        bool already_applied)
{
    hist_id prev_id = hist_current(sess.hist);
    bool in_tx = hist_in_tx(sess.hist);
    struct session_delta_snap entry_mark = sess.delta.push_mark.active
        ? sess.delta.push_mark : session_delta_capture();
    sess.delta.push_mark = (struct session_delta_snap) {0};

    hist_id id = hist_push(sess.hist, sess.map, ops, cmd, (struct hist_push_opts) {
        .label = label,
        .coalesce_key = coalesce_key,
        .mem_bytes = mem_bytes,
        .already_applied = already_applied,
    });
    if (!id) {
        session_val_reset();
        session_delta_restore(&entry_mark);
        return hist_id_nil;
    }
    bool coalesced = (coalesce_key != 0 && !in_tx && id == prev_id);
    if (emit_now) session_post_hist_ex(topics, coalesced);
    else assert(session_validate_doc(coalesced));
    return id;
}

static hist_id session_push_hist_applied(
        const struct hist_ops *ops,
        void *cmd,
        struct str label,
        uint64_t coalesce_key,
        size_t mem_bytes,
        uint32_t topics,
        bool emit_now)
{
    return session_push_hist_ex(
            ops, cmd, label, coalesce_key, mem_bytes, topics, emit_now, true);
}

static bool session_push_hist(
        const struct hist_ops *ops,
        void *cmd,
        struct str label,
        uint64_t coalesce_key,
        size_t mem_bytes,
        uint32_t topics,
        bool emit_now)
{
    return session_push_hist_ex(
            ops, cmd, label, coalesce_key, mem_bytes, topics, emit_now, false) != hist_id_nil;
}

static bool session_push_ent_hist(
        const struct hist_ops *ops, void *cmd, struct str label,
        uint64_t coalesce_key, size_t size_bytes, map_id ent_id)
{
    struct session_light_edit prev = {0};
    (void) session_capture_ent_light_edit(sess.map, ent_id, bbox_nil(), &prev);

    if (!session_push_hist(ops, cmd, label, coalesce_key, size_bytes, 0, false))
        return false;

    session_record_ent_light_merge(&prev, sess.map, ent_id);
    session_emit_post_hist(session_topic_entities | session_topic_history);
    return true;
}


// -----------------------------------------------------------------------------
// history navigation & bookmarks
// -----------------------------------------------------------------------------

static constexpr uint32_t session_hist_nav_topics =
    session_topic_map_meta
    | session_topic_levels
    | session_topic_layers
    | session_topic_entities
    | session_topic_lights
    | session_topic_history;

void session_undo(void)
{
    if (!sess.hist || !sess.map) return;
    session_brush_stroke_cancel_impl(true);
    if (!hist_undo(sess.hist, sess.map)) return;
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_id_nil,
        .domains = session_light_dom_global,
        .inf_height = true,
        .max_h = INFINITY,
        .box = bbox_nil(),
    });
    session_post_hist(session_hist_nav_topics);
}

void session_redo(void)
{
    if (!sess.hist || !sess.map) return;
    session_brush_stroke_cancel_impl(true);
    if (!hist_redo(sess.hist, sess.map)) return;
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_id_nil,
        .domains = session_light_dom_global,
        .inf_height = true,
        .max_h = INFINITY,
        .box = bbox_nil(),
    });
    session_post_hist(session_hist_nav_topics);
}

void session_jump_hist(hist_id target)
{
    if (!sess.hist || !sess.map) return;
    session_brush_stroke_cancel_impl(true);
    if (!hist_jump(sess.hist, sess.map, target)) return;
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_id_nil,
        .domains = session_light_dom_global,
        .inf_height = true,
        .max_h = INFINITY,
        .box = bbox_nil(),
    });
    session_post_hist(session_hist_nav_topics);
}

void session_add_bookmark_at(hist_id target, struct str name)
{
    if (!sess.hist || !target) return;
    if (!hist_bookmark_set(sess.hist, target, name)) return;
    session_emit(session_topic_history);
}

void session_add_bookmark(struct str name)
{
    if (!sess.hist) return;
    session_add_bookmark_at(hist_current(sess.hist), name);
}

void session_del_bookmark(struct str name)
{
    if (!sess.hist) return;
    if (!hist_bookmark_del(sess.hist, name)) return;
    session_emit(session_topic_history);
}

void session_coalesce_break(void)
{
    if (sess.hist) hist_coalesce_break(sess.hist);
}
