/* select.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// selection
// -----------------------------------------------------------------------------

size_t session_select_count(void)
{
    return sess.sel.len;
}

const map_id *session_select_ids(void)
{
    return sess.sel.v;
}

bool session_is_selected(map_id id)
{
    if (!id) return false;
    for (size_t i = 0; i < sess.sel.len; ++i) {
        if (sess.sel.v[i] == id) return true;
    }
    return false;
}

enum map_kind session_select_common_kind(void)
{
    if (!sess.sel.len) return map_kind_nil;
    enum map_kind kind = map_id_kind(sess.sel.v[0]);
    for (size_t i = 1; i < sess.sel.len; ++i) {
        if (map_id_kind(sess.sel.v[i]) != kind) return map_kind_nil;
    }
    return kind;
}

void session_select_clear(void)
{
    assert(sess.init);
    if (!sess.sel.len) return;
    arr_clear(&sess.sel);
    session_emit(session_topic_selection);
}

void session_select_set(const map_id *ids, size_t len)
{
    assert(sess.init);
    if (len && !ids) return;

    locus_cleanup(htable_free) struct htable seen = {0};
    locus_cleanup(arr_cleanup) map_id_arr next = {0};
    for (size_t i = 0; i < len; ++i) {
        map_id id = ids[i];
        if (!session_entity_on_active_level(id)) continue;
        if (!htable_put(&seen, id, 1).ok) continue;
        arr_push(&next, id);
    }

    if (next.len == sess.sel.len &&
        (!next.len || memcmp(next.v, sess.sel.v, next.len * sizeof(map_id)) == 0))
    {
        return;
    }

    arr_free(&sess.sel);
    sess.sel = next;
    next = (map_id_arr) {0};
    session_emit(session_topic_selection);
}

void session_select_add(map_id id)
{
    assert(sess.init);
    if (!session_entity_on_active_level(id) || session_is_selected(id)) return;
    arr_push(&sess.sel, id);
    session_emit(session_topic_selection);
}

void session_select_toggle(map_id id)
{
    assert(sess.init);
    if (!id) return;
    for (size_t i = 0; i < sess.sel.len; ++i) {
        if (sess.sel.v[i] == id) {
            arr_erase(&sess.sel, i);
            session_emit(session_topic_selection);
            return;
        }
    }
    session_select_add(id);
}

void session_select_prune(void)
{
    assert(sess.init);
    if (session_prune_selection_internal())
        session_emit(session_topic_selection);
}
