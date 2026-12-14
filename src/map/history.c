/* history.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal types & helpers
// -----------------------------------------------------------------------------

constexpr uint32_t hist_slot_nil = 0;

struct hist_cmd
{
    const struct hist_ops *ops;
    void *cmd;
    size_t mem_bytes;
};
typedef arr(struct hist_cmd) hist_cmd_arr;

struct hist_node
{
    hist_id id;
    uint32_t parent;
    uint32_t active_child;
    uint32_t next_free;
    uint32_t depth;
    uint32_t bookmark_refs;
    uint64_t timestamp_ns;
    uint64_t coalesce_key;
    struct strbuf label;
    hist_cmd_arr cmds;
    arr(uint32_t) children;
    size_t mem_bytes;
};

struct hist_bm_entry
{
    hist_id node_id;
    struct strbuf name;
};

struct hist_tree
{
    arr(struct hist_node) pool;
    struct htable id_to_slot;
    uint32_t root_slot;
    uint32_t current_slot;
    uint32_t free_head;
    hist_id next_id;
    hist_id saved_id;
    size_t count;
    size_t total_bytes;
    size_t max_bytes;
    bool coalesce_broken;

    struct
    {
        uint32_t depth;
        struct strbuf label;
        hist_cmd_arr cmds;
    } tx;

    arr(struct hist_bm_entry) bookmarks;
};

static void hist_set_label(struct strbuf *dst, struct str label)
{
    if (!label.len) {
        strbuf_clear(dst);
        return;
    }
    strbuf_set(dst, str_utf8_trunc(label, hist_label_max));
}

static size_t hist_cmd_bytes(
        const struct hist_ops *ops, const void *cmd, size_t fallback)
{
    return ops->size_bytes ? ops->size_bytes(cmd) : fallback;
}

static uint32_t hist_lookup(const struct hist_tree *t, hist_id id)
{
    if (id == hist_id_nil) return hist_slot_nil;
    struct htable_ret r = htable_get(&t->id_to_slot, id);
    if (!r.ok) return hist_slot_nil;

    uint32_t slot = (uint32_t) r.value;
    assert(slot > 0 && slot < t->pool.len);
    assert(t->pool.v[slot].id == id);
    return slot;
}

static void hist_free_cmds(hist_cmd_arr *cmds)
{
    for (size_t i = 0; i < cmds->len; ++i)
        cmds->v[i].ops->free(cmds->v[i].cmd);
    arr_free(cmds);
}

static void hist_free_node_slot(struct hist_tree *t, uint32_t slot)
{
    struct hist_node *n = &t->pool.v[slot];
    assert(n->id != hist_id_nil);
    assert(n->bookmark_refs == 0);

    (void) htable_del(&t->id_to_slot, n->id);
    hist_free_cmds(&n->cmds);
    arr_free(&n->children);
    strbuf_free(&n->label);

    *n = (struct hist_node) { .next_free = t->free_head };
    t->free_head = slot;
    t->count--;
}

static uint32_t hist_alloc_node(
        struct hist_tree *t, uint32_t parent_slot, uint32_t depth, struct str label)
{
    uint32_t slot = hist_slot_nil;
    if (t->free_head != hist_slot_nil) {
        slot = t->free_head;
        t->free_head = t->pool.v[slot].next_free;
    }
    else {
        assert(t->pool.len < UINT32_MAX);
        slot = (uint32_t) t->pool.len;
        (void) arr_add(&t->pool);
    }

    hist_id id = t->next_id++;
    assert(id != hist_id_nil);

    struct hist_node *n = &t->pool.v[slot];
    *n = (struct hist_node) {
        .id = id,
        .parent = parent_slot,
        .depth = depth,
        .timestamp_ns = sys_now(),
    };
    hist_set_label(&n->label, label);

    struct htable_ret r = htable_put(&t->id_to_slot, id, slot);
    assert(r.ok);
    t->count++;
    return slot;
}

static void hist_init_root(struct hist_tree *t, struct str root_label)
{
    if (t->pool.len == 0) (void) arr_add(&t->pool);
    struct str label = root_label.len ? root_label : str_lit("Initial");
    t->root_slot = hist_alloc_node(t, hist_slot_nil, 0, label);
    t->current_slot = t->root_slot;
}


static void hist_prune(struct hist_tree *t);


// -----------------------------------------------------------------------------
// tree lifecycle & commands
// -----------------------------------------------------------------------------

static void hist_release_contents(struct hist_tree *t)
{
    hist_free_cmds(&t->tx.cmds);
    strbuf_free(&t->tx.label);
    t->tx.depth = 0;

    for (size_t i = 0; i < t->bookmarks.len; ++i)
        strbuf_free(&t->bookmarks.v[i].name);
    arr_clear(&t->bookmarks);

    for (size_t s = 1; s < t->pool.len; ++s) {
        struct hist_node *n = &t->pool.v[s];
        if (n->id == hist_id_nil) continue;
        hist_free_cmds(&n->cmds);
        arr_free(&n->children);
        strbuf_free(&n->label);
    }
}

void hist_free(struct hist_tree *t)
{
    if (!t) return;
    hist_release_contents(t);
    arr_free(&t->bookmarks);
    arr_free(&t->pool);
    htable_free(&t->id_to_slot);
    mem_free(t);
}

struct hist_tree *hist_alloc(struct hist_opts opts)
{
    struct hist_tree *t = mem_alloc_t(t);
    t->next_id = 1;
    t->max_bytes = opts.max_bytes ? opts.max_bytes : hist_default_max_bytes;
    hist_init_root(t, opts.root_label);
    return t;
}

void hist_clear(struct hist_tree *t, struct str root_label)
{
    assert(t);
    hist_release_contents(t);
    arr_clear(&t->pool);
    htable_clear(&t->id_to_slot);
    t->root_slot = hist_slot_nil;
    t->current_slot = hist_slot_nil;
    t->free_head = hist_slot_nil;
    t->saved_id = hist_id_nil;
    t->count = 0;
    t->total_bytes = 0;
    t->coalesce_broken = false;

    hist_init_root(t, root_label);
}

void hist_set_max_bytes(struct hist_tree *t, size_t max_bytes)
{
    assert(t);
    t->max_bytes = max_bytes ? max_bytes : hist_default_max_bytes;
    hist_prune(t);
}

static bool hist_try_coalesce(
        struct hist_tree *t, const struct hist_cmd *item, uint64_t coalesce_key)
{
    if (!coalesce_key || t->coalesce_broken) return false;
    if (t->current_slot == t->root_slot) return false;

    struct hist_node *cur = &t->pool.v[t->current_slot];
    if (cur->children.len != 0 || cur->bookmark_refs != 0) return false;
    if (cur->id == t->saved_id || cur->cmds.len != 1) return false;
    if (cur->coalesce_key != coalesce_key || cur->cmds.v[0].ops != item->ops)
        return false;
    if (!item->ops->coalesce || !item->ops->coalesce(cur->cmds.v[0].cmd, item->cmd))
        return false;

    size_t old_bytes = cur->cmds.v[0].mem_bytes;
    size_t new_bytes = hist_cmd_bytes(item->ops, cur->cmds.v[0].cmd, old_bytes);
    assert(cur->mem_bytes == old_bytes);
    assert(t->total_bytes >= old_bytes);
    cur->cmds.v[0].mem_bytes = new_bytes;
    cur->mem_bytes = new_bytes;
    assert(!ckd_add(&t->total_bytes, t->total_bytes - old_bytes, new_bytes));
    cur->timestamp_ns = sys_now();
    return true;
}

static hist_id hist_commit_node(
        struct hist_tree *t, struct str label, uint64_t coalesce_key,
        const struct hist_cmd *cmds, size_t cmds_len)
{
    uint32_t parent_slot = t->current_slot;
    uint32_t depth = t->pool.v[parent_slot].depth + 1;
    uint32_t slot = hist_alloc_node(t, parent_slot, depth, label);
    struct hist_node *n = &t->pool.v[slot];
    n->coalesce_key = coalesce_key;

    arr_reserve(&n->cmds, cmds_len);
    for (size_t i = 0; i < cmds_len; ++i) {
        arr_push(&n->cmds, cmds[i]);
        assert(!ckd_add(&n->mem_bytes, n->mem_bytes, cmds[i].mem_bytes));
    }

    struct hist_node *parent = &t->pool.v[parent_slot];
    arr_push(&parent->children, slot);
    parent->active_child = slot;

    t->current_slot = slot;
    assert(!ckd_add(&t->total_bytes, t->total_bytes, n->mem_bytes));
    t->coalesce_broken = false;

    hist_id id = n->id;
    hist_prune(t);
    return id;
}

hist_id hist_push(
        struct hist_tree *t, void *doc,
        const struct hist_ops *ops, void *cmd, struct hist_push_opts opts)
{
    assert(t && ops && ops->apply && ops->revert && ops->free && cmd);

    if (!opts.already_applied && !ops->apply(cmd, doc)) {
        ops->free(cmd);
        return hist_id_nil;
    }

    struct hist_cmd item = {
        .ops = ops,
        .cmd = cmd,
        .mem_bytes = hist_cmd_bytes(ops, cmd, opts.mem_bytes),
    };

    if (t->tx.depth > 0) {
        arr_push(&t->tx.cmds, item);
        return t->pool.v[t->current_slot].id;
    }

    if (hist_try_coalesce(t, &item, opts.coalesce_key)) {
        ops->free(cmd);
        hist_prune(t);
        return t->pool.v[t->current_slot].id;
    }

    return hist_commit_node(t, opts.label, opts.coalesce_key, &item, 1);
}

void hist_coalesce_break(struct hist_tree *t)
{
    assert(t);
    t->coalesce_broken = true;
}

void hist_tx_begin(struct hist_tree *t, struct str label)
{
    assert(t);
    assert(t->tx.depth < UINT32_MAX);
    if (t->tx.depth == 0) {
        assert(t->tx.cmds.len == 0);
        hist_set_label(&t->tx.label, label);
    }
    t->tx.depth++;
}

hist_id hist_tx_end(struct hist_tree *t, uint64_t coalesce_key)
{
    assert(t && t->tx.depth > 0);
    t->tx.depth--;
    if (t->tx.depth > 0) return t->pool.v[t->current_slot].id;

    if (t->tx.cmds.len == 0) {
        strbuf_clear(&t->tx.label);
        return t->pool.v[t->current_slot].id;
    }

    hist_id id = hist_commit_node(
            t, strbuf_str(&t->tx.label), coalesce_key,
            t->tx.cmds.v, t->tx.cmds.len);
    arr_clear(&t->tx.cmds);
    strbuf_clear(&t->tx.label);
    return id;
}

void hist_tx_abort(struct hist_tree *t, void *doc)
{
    assert(t);
    for (size_t i = t->tx.cmds.len; i-- > 0; ) {
        struct hist_cmd *c = &t->tx.cmds.v[i];
        (void) c->ops->revert(c->cmd, doc);
        c->ops->free(c->cmd);
    }
    arr_clear(&t->tx.cmds);
    strbuf_clear(&t->tx.label);
    t->tx.depth = 0;
}

bool hist_in_tx(const struct hist_tree *t)
{
    assert(t);
    return t->tx.depth > 0;
}


// -----------------------------------------------------------------------------
// navigation, dirty state & bookmarks
// -----------------------------------------------------------------------------

static bool hist_step_up(struct hist_tree *t, void *doc)
{
    uint32_t cur_slot = t->current_slot;
    if (cur_slot == t->root_slot) return false;

    struct hist_node *cur = &t->pool.v[cur_slot];
    for (size_t i = cur->cmds.len; i-- > 0; ) {
        struct hist_cmd *c = &cur->cmds.v[i];
        if (!c->ops->revert(c->cmd, doc)) {
            for (size_t j = i + 1; j < cur->cmds.len; ++j)
                (void) cur->cmds.v[j].ops->apply(cur->cmds.v[j].cmd, doc);
            return false;
        }
    }

    uint32_t parent_slot = cur->parent;
    t->pool.v[parent_slot].active_child = cur_slot;
    t->current_slot = parent_slot;
    return true;
}

static bool hist_step_down(struct hist_tree *t, void *doc, uint32_t child_slot)
{
    struct hist_node *child = &t->pool.v[child_slot];
    for (size_t i = 0; i < child->cmds.len; ++i) {
        struct hist_cmd *c = &child->cmds.v[i];
        if (!c->ops->apply(c->cmd, doc)) {
            for (size_t j = i; j-- > 0; )
                (void) child->cmds.v[j].ops->revert(child->cmds.v[j].cmd, doc);
            return false;
        }
    }

    t->pool.v[t->current_slot].active_child = child_slot;
    t->current_slot = child_slot;
    return true;
}

bool hist_can_undo(const struct hist_tree *t)
{
    assert(t);
    return t->tx.depth == 0 && t->current_slot != t->root_slot;
}

bool hist_can_redo(const struct hist_tree *t)
{
    assert(t);
    return t->tx.depth == 0 && t->pool.v[t->current_slot].active_child != hist_slot_nil;
}

bool hist_undo(struct hist_tree *t, void *doc)
{
    assert(t);
    if (t->tx.depth > 0) return false;
    return hist_step_up(t, doc);
}

bool hist_redo(struct hist_tree *t, void *doc)
{
    assert(t);
    if (t->tx.depth > 0) return false;
    uint32_t child_slot = t->pool.v[t->current_slot].active_child;
    if (child_slot == hist_slot_nil) return false;
    return hist_step_down(t, doc, child_slot);
}

bool hist_jump(struct hist_tree *t, void *doc, hist_id target)
{
    assert(t);
    if (t->tx.depth > 0) return false;

    uint32_t target_slot = hist_lookup(t, target);
    if (target_slot == hist_slot_nil) return false;
    if (target_slot == t->current_slot) return true;

    uint32_t a = t->current_slot;
    uint32_t b = target_slot;
    uint32_t da = t->pool.v[a].depth;
    uint32_t db = t->pool.v[b].depth;

    locus_cleanup(arr_cleanup) arr(uint32_t) down = {0};
    while (da > db) {
        a = t->pool.v[a].parent;
        da--;
    }
    while (db > da) {
        arr_push(&down, b);
        b = t->pool.v[b].parent;
        db--;
    }
    while (a != b) {
        a = t->pool.v[a].parent;
        arr_push(&down, b);
        b = t->pool.v[b].parent;
    }

    while (t->current_slot != a) {
        if (!hist_step_up(t, doc)) return false;
    }
    for (size_t i = down.len; i-- > 0; ) {
        if (!hist_step_down(t, doc, down.v[i])) return false;
    }
    return true;
}

void hist_mark_saved(struct hist_tree *t)
{
    assert(t);
    t->saved_id = t->pool.v[t->current_slot].id;
}

void hist_clear_saved(struct hist_tree *t)
{
    assert(t);
    t->saved_id = hist_id_nil;
}

bool hist_is_dirty(const struct hist_tree *t)
{
    assert(t);
    return t->pool.v[t->current_slot].id != t->saved_id;
}

static size_t hist_find_bookmark(const struct hist_tree *t, struct str name)
{
    for (size_t i = 0; i < t->bookmarks.len; ++i) {
        if (str_eq(strbuf_str(&t->bookmarks.v[i].name), name)) return i;
    }
    return SIZE_MAX;
}

bool hist_bookmark_set(struct hist_tree *t, hist_id node, struct str name)
{
    assert(t);
    if (!name.len || str_has_char(name, '\0')) return false;

    uint32_t new_slot = hist_lookup(t, node);
    if (new_slot == hist_slot_nil) return false;

    size_t ix = hist_find_bookmark(t, name);
    if (ix != SIZE_MAX) {
        uint32_t old_slot = hist_lookup(t, t->bookmarks.v[ix].node_id);
        assert(old_slot != hist_slot_nil && t->pool.v[old_slot].bookmark_refs > 0);
        t->pool.v[old_slot].bookmark_refs--;
        t->bookmarks.v[ix].node_id = node;
        t->pool.v[new_slot].bookmark_refs++;
        return true;
    }

    arr_push(&t->bookmarks, ((struct hist_bm_entry) {
        .node_id = node,
        .name = strbuf_from(name),
    }));
    t->pool.v[new_slot].bookmark_refs++;
    return true;
}

bool hist_bookmark_del(struct hist_tree *t, struct str name)
{
    assert(t);
    size_t ix = hist_find_bookmark(t, name);
    if (ix == SIZE_MAX) return false;

    uint32_t slot = hist_lookup(t, t->bookmarks.v[ix].node_id);
    assert(slot != hist_slot_nil && t->pool.v[slot].bookmark_refs > 0);
    t->pool.v[slot].bookmark_refs--;

    strbuf_free(&t->bookmarks.v[ix].name);
    arr_erase(&t->bookmarks, ix);
    return true;
}

bool hist_bookmark_jump(struct hist_tree *t, void *doc, struct str name)
{
    assert(t);
    size_t ix = hist_find_bookmark(t, name);
    if (ix == SIZE_MAX) return false;
    return hist_jump(t, doc, t->bookmarks.v[ix].node_id);
}

size_t hist_bookmark_count(const struct hist_tree *t)
{
    assert(t);
    return t->bookmarks.len;
}

bool hist_bookmark_at(
        const struct hist_tree *t, size_t ix, struct hist_bookmark *out)
{
    assert(t && out);
    if (ix >= t->bookmarks.len) {
        *out = (struct hist_bookmark) {0};
        return false;
    }

    *out = (struct hist_bookmark) {
        .node_id = t->bookmarks.v[ix].node_id,
        .name = strbuf_str(&t->bookmarks.v[ix].name),
    };
    return true;
}


// -----------------------------------------------------------------------------
// inspection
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
