/* curve_target.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// target abstraction (standalone path/wall vs. area ring)
// -----------------------------------------------------------------------------

const struct map_curve *editor_curve_target_get(const struct editor_curve_edit *ce)
{
    const struct map *m = session_map();
    if (!ce || !m || !ce->entity_id) return nullptr;
    if (map_entity_level_id(m, ce->entity_id) != m->active_level) return nullptr;

    if (ce->ring_id > 0) {
        const struct map_area *area = map_area_get_c(m, ce->entity_id);
        const struct map_area_ring *ring = map_area_ring_find_c(area, ce->ring_id);
        return ring ? &ring->curve : nullptr;
    }
    return map_entity_curve_c(m, ce->entity_id);
}

bool editor_curve_target_unlocked(const struct map *m, const struct editor_curve_edit *ce)
{
    if (!m || !ce || !ce->entity_id) return false;
    if (ce->ring_id > 0) {
        const struct map_area *area = map_area_get_c(m, ce->entity_id);
        if (!map_area_ring_find_c(area, ce->ring_id)) return false;
        return editor_entity_unlocked(m, ce->entity_id);
    }
    return editor_layer_unlocked_visible(m, map_entity_layer_id(m, ce->entity_id), true);
}

size_t editor_curve_target_min_pts(const struct editor_curve_edit *ce)
{
    return (ce && ce->ring_id > 0) ? 3U : 2U;
}

bool editor_curve_target_commit(
        struct editor_curve_edit *ce,
        const struct map_curve *curve,
        struct str label,
        uint64_t coalesce_key)
{
    if (!ce || !curve || !ce->entity_id) return false;
    if (ce->ring_id > 0) {
        return session_set_area_ring_curve(
                ce->entity_id, ce->ring_id, curve, label, coalesce_key);
    }
    return session_set_entity_curve(ce->entity_id, curve, label, coalesce_key);
}

bool editor_curve_target_insert(
        struct editor_curve_edit *ce,
        uint32_t seg_ix,
        double seg_t,
        size_t *out_vert_ix)
{
    if (!ce || !ce->entity_id) return false;
    if (ce->ring_id > 0) {
        return session_area_ring_insert_vert(
                ce->entity_id, ce->ring_id, seg_ix, seg_t, out_vert_ix);
    }
    return session_curve_insert_vert(ce->entity_id, seg_ix, seg_t, out_vert_ix);
}

bool editor_curve_target_del(struct editor_curve_edit *ce, size_t vert_ix)
{
    if (!ce || !ce->entity_id) return false;
    if (ce->draft.pts.len <= editor_curve_target_min_pts(ce)) return false;
    if (ce->ring_id > 0)
        return session_area_ring_del_vert(ce->entity_id, ce->ring_id, vert_ix);
    return session_curve_del_vert(ce->entity_id, vert_ix);
}

bool editor_curve_bind_area_ring(
        struct editor_curve_edit *ce, map_id area_id, uint32_t ring_id)
{
    assert(ce);
    if (!area_id || ring_id == map_area_ring_nil) return false;
    const struct map *m = session_map();
    const struct map_area *area = m ? map_area_get_c(m, area_id) : nullptr;
    const struct map_area_ring *ring = map_area_ring_find_c(area, ring_id);
    if (!ring || !ring->curve.closed || ring->curve.pts.len < 3) return false;

    editor_curve_clear(ce);
    ce->mode = editor_curve_edit;
    ce->entity_id = area_id;
    ce->ring_id = ring_id;
    ce->draft = map_curve_clone(&ring->curve);
    ce->last_hist = session_hist() ? hist_current(session_hist()) : hist_id_nil;
    editor_curve_reflatten(ce);
    editor_set_curve_edit_target(area_id, ring_id);
    return true;
}
