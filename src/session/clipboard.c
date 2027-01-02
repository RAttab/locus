/* clipboard.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// universal clipboard & duplicate
// -----------------------------------------------------------------------------

bool session_clipboard_has_data(void)
{
    return sess.init && sess.clipboard.bundle.items.len > 0;
}

static void session_clipboard_filter_ids(
        const map_id *ids, size_t len, bool require_unlocked, map_id_arr *out)
{
    locus_cleanup(htable_free) struct htable seen = {0};
    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        enum map_kind kind = map_entity_kind(sess.map, id);
        if (kind == map_kind_nil || kind == map_kind_brush) continue;
        if (require_unlocked &&
            (!session_entity_on_active_level(id) || session_entity_locked(id)))
            continue;
        if (htable_put(&seen, id, 1).ok) arr_push(out, id);
    }
}

static bool session_clipboard_capture(
        const map_id *ids, size_t len, bool require_unlocked,
        struct map_bundle *out, map_id_arr *opt_out_ids)
{
    if (!sess.map || !ids || !len) return false;

    locus_cleanup(arr_cleanup) map_id_arr filtered = {0};
    session_clipboard_filter_ids(ids, len, require_unlocked, &filtered);
    if (!filtered.len) return false;
    if (!map_bundle_capture(sess.map, filtered.v, filtered.len, true, out))
        return false;

    if (opt_out_ids) {
        *opt_out_ids = filtered;
        filtered = (map_id_arr) {0};
    }
    return true;
}

bool session_clipboard_copy(const map_id *ids, size_t len)
{
    locus_cleanup(arr_cleanup) map_id_arr filtered = {0};
    locus_cleanup(map_bundle_free) struct map_bundle captured = {0};
    if (!session_clipboard_capture(ids, len, false, &captured, &filtered))
        return false;

    map_id lvl_id = map_entity_level_id(sess.map, filtered.v[0]);
    map_bundle_free(&sess.clipboard.bundle);
    sess.clipboard.bundle = captured;
    sess.clipboard.level_id = lvl_id;
    captured = (struct map_bundle) {0};
    return true;
}

bool session_clipboard_cut(const map_id *ids, size_t len)
{
    locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
    locus_cleanup(map_bundle_free) struct map_bundle captured = {0};
    if (!session_clipboard_capture(ids, len, true, &captured, &unlocked))
        return false;

    map_id lvl_id = sess.map->active_level;
    if (!session_del_entities(unlocked.v, unlocked.len)) return false;

    map_bundle_free(&sess.clipboard.bundle);
    sess.clipboard.bundle = captured;
    sess.clipboard.level_id = lvl_id;
    captured = (struct map_bundle) {0};
    return true;
}

static bool session_stamp_and_select(
        const struct map_bundle *bundle, struct map_bundle_stamp_opts opts,
        struct str label)
{
    locus_cleanup(arr_cleanup) map_id_arr top_ids = {0};
    bool has_lights = false;
    if (!session_push_stamp_bundle(bundle, opts, label, &top_ids, &has_lights))
        return false;

    arr_clear(&sess.sel);
    arr_append(&sess.sel, top_ids.v, top_ids.len);
    session_post_hist(
            session_topic_entities | session_topic_history | session_topic_selection |
            (has_lights ? session_topic_lights : 0));
    return true;
}

bool session_clipboard_paste(bool has_world_pos, struct pt world_pos)
{
    if (!sess.map || !session_clipboard_has_data()) return false;
    if (has_world_pos && !pt_finite(world_pos)) return false;

    struct pt target = has_world_pos
        ? world_pos
        : pt_add(sess.clipboard.bundle.origin, make_pt(0.5, 0.5));
    struct map_bundle_stamp_opts opts = {
        .pos = target,
        .scale = 1.0,
        .prefer_src_layer_id = (sess.map->active_level == sess.clipboard.level_id),
        .wrap_as_group = false,
    };
    return session_stamp_and_select(&sess.clipboard.bundle, opts, str_lit("Paste"));
}

bool session_clipboard_duplicate(const map_id *ids, size_t len)
{
    locus_cleanup(map_bundle_free) struct map_bundle captured = {0};
    if (!session_clipboard_capture(ids, len, false, &captured, nullptr))
        return false;

    struct map_bundle_stamp_opts opts = {
        .pos = pt_add(captured.origin, make_pt(0.5, 0.5)),
        .scale = 1.0,
        .prefer_src_layer_id = true,
        .wrap_as_group = false,
    };
    return session_stamp_and_select(&captured, opts, str_lit("Duplicate"));
}
