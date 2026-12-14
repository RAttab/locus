/* history_prune.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// soft byte-budget pruning
// -----------------------------------------------------------------------------

struct hist_prune_item
{
    hist_id id;
    uint32_t slot;
};
typedef arr(struct hist_prune_item) hist_prune_arr;

static void hist_heap_push(hist_prune_arr *heap, struct hist_prune_item it)
{
    arr_push(heap, it);
    size_t i = heap->len - 1;
    while (i > 0) {
        size_t p = (i - 1) / 2;
        if (heap->v[p].id <= heap->v[i].id) break;
        heap->v[i] = locus_xchg(&heap->v[p], heap->v[i]);
        i = p;
    }
}

static struct hist_prune_item hist_heap_pop(hist_prune_arr *heap)
{
    struct hist_prune_item top = heap->v[0];
    heap->v[0] = arr_pop(heap);

    size_t i = 0;
    for (;;) {
        size_t l = 2 * i + 1;
        size_t r = 2 * i + 2;
        size_t best = i;
        if (l < heap->len && heap->v[l].id < heap->v[best].id) best = l;
        if (r < heap->len && heap->v[r].id < heap->v[best].id) best = r;
        if (best == i) break;

        heap->v[best] = locus_xchg(&heap->v[i], heap->v[best]);
        i = best;
    }
    return top;
}

static void hist_protect_spine(
        const struct hist_tree *t, struct bits *prot, uint32_t slot)
{
    while (slot != hist_slot_nil && !bits_has(prot, slot)) {
        bits_put(prot, slot);
        slot = t->pool.v[slot].parent;
    }
}

static void hist_detach_child(struct hist_node *parent, uint32_t child_slot)
{
    for (size_t i = 0; i < parent->children.len; ++i) {
        if (parent->children.v[i] == child_slot) {
            arr_erase(&parent->children, i);
            break;
        }
    }
    if (parent->active_child == child_slot) {
        parent->active_child = parent->children.len
                ? parent->children.v[parent->children.len - 1]
                : hist_slot_nil;
    }
}

static void hist_prune(struct hist_tree *t)
{
    if (t->total_bytes <= t->max_bytes) return;

    locus_cleanup(bits_free) struct bits prot = {0};
    bits_init(&prot);

    hist_protect_spine(t, &prot, t->current_slot);
    hist_protect_spine(t, &prot, hist_lookup(t, t->saved_id));
    for (size_t i = 0; i < t->bookmarks.len; ++i)
        hist_protect_spine(t, &prot, hist_lookup(t, t->bookmarks.v[i].node_id));

    locus_cleanup(arr_cleanup) hist_prune_arr heap = {0};
    for (uint32_t s = 1; s < (uint32_t) t->pool.len; ++s) {
        const struct hist_node *n = &t->pool.v[s];
        if (n->id != hist_id_nil && n->children.len == 0 && !bits_has(&prot, s))
            hist_heap_push(&heap, (struct hist_prune_item) { n->id, s });
    }

    while (t->total_bytes > t->max_bytes && heap.len > 0) {
        struct hist_prune_item it = hist_heap_pop(&heap);
        struct hist_node *n = &t->pool.v[it.slot];
        uint32_t p_slot = n->parent;
        assert(p_slot != hist_slot_nil);

        struct hist_node *parent = &t->pool.v[p_slot];
        hist_detach_child(parent, it.slot);
        t->total_bytes -= n->mem_bytes;
        hist_free_node_slot(t, it.slot);

        if (parent->children.len == 0 && !bits_has(&prot, p_slot))
            hist_heap_push(&heap, (struct hist_prune_item) { parent->id, p_slot });
    }
}
