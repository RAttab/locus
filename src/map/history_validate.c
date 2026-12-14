/* history_validate.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// inspection & validation
// -----------------------------------------------------------------------------

hist_id hist_root(const struct hist_tree *t)
{
    assert(t);
    return t->pool.v[t->root_slot].id;
}

hist_id hist_current(const struct hist_tree *t)
{
    assert(t);
    return t->pool.v[t->current_slot].id;
}

hist_id hist_saved(const struct hist_tree *t)
{
    assert(t);
    return t->saved_id;
}

size_t hist_count(const struct hist_tree *t)
{
    assert(t);
    return t->count;
}

size_t hist_total_bytes(const struct hist_tree *t)
{
    assert(t);
    return t->total_bytes;
}

bool hist_node_info(
        const struct hist_tree *t, hist_id id, struct hist_node_info *out)
{
    assert(t && out);
    uint32_t slot = hist_lookup(t, id);
    if (slot == hist_slot_nil) {
        *out = (struct hist_node_info) {0};
        return false;
    }

    const struct hist_node *n = &t->pool.v[slot];
    *out = (struct hist_node_info) {
        .id = n->id,
        .parent_id = n->parent ? t->pool.v[n->parent].id : hist_id_nil,
        .active_child_id = n->active_child ? t->pool.v[n->active_child].id : hist_id_nil,
        .label = strbuf_str(&n->label),
        .mem_bytes = n->mem_bytes,
        .depth = n->depth,
        .child_count = (uint32_t) n->children.len,
        .bookmark_refs = n->bookmark_refs,
        .timestamp_ns = n->timestamp_ns,
        .is_root = (slot == t->root_slot),
        .is_current = (slot == t->current_slot),
        .is_saved = (n->id == t->saved_id),
    };
    return true;
}

size_t hist_children(
        const struct hist_tree *t, hist_id id, hist_id *out, size_t cap)
{
    assert(t);
    uint32_t slot = hist_lookup(t, id);
    if (slot == hist_slot_nil) return 0;

    const struct hist_node *n = &t->pool.v[slot];
    if (out && cap > 0) {
        size_t copy_n = locus_min(n->children.len, cap);
        for (size_t i = 0; i < copy_n; ++i)
            out[i] = t->pool.v[n->children.v[i]].id;
    }
    return n->children.len;
}

static bool hist_validate_freelist(
        const struct hist_tree *t, struct bits *seen_free, size_t *out_free)
{
    uint32_t cur = t->free_head;
    size_t steps = 0;
    while (cur != hist_slot_nil) {
        if (cur >= t->pool.len || bits_has(seen_free, cur)) return false;
        if (++steps >= t->pool.len) return false;

        const struct hist_node *n = &t->pool.v[cur];
        if (n->id != hist_id_nil || n->cmds.len || n->children.len || n->mem_bytes)
            return false;

        bits_put(seen_free, cur);
        cur = n->next_free;
    }
    *out_free = steps;
    return true;
}

static bool hist_validate_node(
        const struct hist_tree *t, uint32_t slot, size_t *out_bytes)
{
    const struct hist_node *n = &t->pool.v[slot];
    if (n->id == hist_id_nil || n->id >= t->next_id) return false;
    if (n->label.len > hist_label_max) return false;

    struct htable_ret r = htable_get(&t->id_to_slot, n->id);
    if (!r.ok || r.value != slot) return false;

    size_t cmd_bytes = 0;
    for (size_t i = 0; i < n->cmds.len; ++i) {
        const struct hist_cmd *c = &n->cmds.v[i];
        if (!c->ops || !c->cmd) return false;
        cmd_bytes += c->mem_bytes;
    }
    if (cmd_bytes != n->mem_bytes) return false;
    *out_bytes += n->mem_bytes;

    if (slot == t->root_slot) {
        if (n->parent != hist_slot_nil || n->depth != 0 || n->cmds.len != 0)
            return false;
    }
    else {
        if (n->parent == hist_slot_nil || n->parent >= t->pool.len) return false;
        const struct hist_node *p = &t->pool.v[n->parent];
        if (p->id == hist_id_nil || p->depth + 1 != n->depth) return false;
    }

    if (n->children.len == 0) return n->active_child == hist_slot_nil;

    bool found_active = false;
    for (size_t i = 0; i < n->children.len; ++i) {
        uint32_t c = n->children.v[i];
        if (c == hist_slot_nil || c >= t->pool.len) return false;
        if (t->pool.v[c].id == hist_id_nil || t->pool.v[c].parent != slot)
            return false;
        if (c == n->active_child) found_active = true;
    }
    return found_active;
}

static bool hist_validate_reach(const struct hist_tree *t)
{
    locus_cleanup(bits_free) struct bits visited = {0};
    locus_cleanup(arr_cleanup) arr(uint32_t) stack = {0};
    bits_init(&visited);

    bits_put(&visited, t->root_slot);
    arr_push(&stack, t->root_slot);

    while (stack.len > 0) {
        uint32_t s = stack.v[--stack.len];
        const struct hist_node *n = &t->pool.v[s];
        for (size_t i = 0; i < n->children.len; ++i) {
            uint32_t c = n->children.v[i];
            if (bits_has(&visited, c)) return false;
            bits_put(&visited, c);
            arr_push(&stack, c);
        }
    }

    if (bits_count(&visited) != t->count) return false;
    if (!bits_has(&visited, t->current_slot)) return false;
    if (t->saved_id != hist_id_nil) {
        uint32_t saved_slot = hist_lookup(t, t->saved_id);
        if (saved_slot == hist_slot_nil || !bits_has(&visited, saved_slot))
            return false;
    }
    return true;
}

static bool hist_validate_bookmarks(const struct hist_tree *t)
{
    locus_cleanup(arr_cleanup) arr(uint32_t) refs = {0};
    arr_resize(&refs, t->pool.len);

    for (size_t i = 0; i < t->bookmarks.len; ++i) {
        struct str name = strbuf_str(&t->bookmarks.v[i].name);
        if (!name.len || str_has_char(name, '\0')) return false;
        if (hist_find_bookmark(t, name) != i) return false;

        uint32_t slot = hist_lookup(t, t->bookmarks.v[i].node_id);
        if (slot == hist_slot_nil) return false;
        refs.v[slot]++;
    }

    for (uint32_t s = 1; s < (uint32_t) t->pool.len; ++s) {
        if (t->pool.v[s].id == hist_id_nil) continue;
        if (t->pool.v[s].bookmark_refs != refs.v[s]) return false;
    }
    return true;
}

bool hist_validate(const struct hist_tree *t)
{
    if (!t || t->pool.len < 2 || t->pool.v[0].id != hist_id_nil) return false;
    if (t->root_slot == hist_slot_nil || t->root_slot >= t->pool.len) return false;
    if (t->current_slot == hist_slot_nil || t->current_slot >= t->pool.len)
        return false;
    if (t->next_id < 2 || t->max_bytes == 0) return false;

    locus_cleanup(bits_free) struct bits seen_free = {0};
    bits_init(&seen_free);
    size_t free_count = 0;
    if (!hist_validate_freelist(t, &seen_free, &free_count)) return false;

    size_t active_count = 0;
    size_t sum_bytes = 0;
    for (uint32_t s = 1; s < (uint32_t) t->pool.len; ++s) {
        bool is_free = bits_has(&seen_free, s);
        if (is_free != (t->pool.v[s].id == hist_id_nil)) return false;
        if (is_free) continue;
        if (!hist_validate_node(t, s, &sum_bytes)) return false;
        active_count++;
    }

    if (active_count != t->count || t->id_to_slot.len != t->count) return false;
    if (active_count + free_count + 1 != t->pool.len) return false;
    if (sum_bytes != t->total_bytes) return false;
    if (!hist_validate_reach(t)) return false;
    return hist_validate_bookmarks(t);
}
