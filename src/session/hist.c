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

static void session_post_hist(uint32_t topics)
{
    assert(map_validate(sess.map));
    if (session_prune_selection_internal())
        topics |= session_topic_selection;

    if (!session_pick_targets_valid()) {
        session_pick_clear();
        session_restore_tool_assets_ctx();
        topics |= session_topic_pick | session_topic_assets;
    }
    session_emit(topics);
}

static size_t session_brush_mem_bytes(const struct map_brush *b)
{
    if (!b) return 0;
    return b->name.cap + b->asset.uri.cap
        + b->chunks.len * (sizeof(*b->chunks.v) + sizeof(*b->chunks.v[0]));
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
    hist_id id = hist_push(sess.hist, sess.map, ops, cmd, (struct hist_push_opts) {
        .label = label,
        .coalesce_key = coalesce_key,
        .mem_bytes = mem_bytes,
        .already_applied = already_applied,
    });
    if (!id) return hist_id_nil;
    if (emit_now) session_post_hist(topics);
    else assert(map_validate(sess.map));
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
    session_post_hist(session_hist_nav_topics);
}

void session_redo(void)
{
    if (!sess.hist || !sess.map) return;
    session_brush_stroke_cancel_impl(true);
    if (!hist_redo(sess.hist, sess.map)) return;
    session_post_hist(session_hist_nav_topics);
}

void session_jump_hist(hist_id target)
{
    if (!sess.hist || !sess.map) return;
    session_brush_stroke_cancel_impl(true);
    if (!hist_jump(sess.hist, sess.map, target)) return;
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
