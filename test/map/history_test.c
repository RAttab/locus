/* history_test.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers & mock commands
// -----------------------------------------------------------------------------

static void history_cleanup_tree(struct hist_tree **t)
{
    hist_free(*t);
}

struct history_doc
{
    uint64_t v[4];
    size_t alloc_cmds;
    size_t freed_cmds;
};

enum history_cmd_kind : uint8_t
{
    history_cmd_add = 0,
    history_cmd_mul3, // Odd multiplier mod 2^64 (exact inverse 0xaaaaaaaaaaaaaaabULL)
    history_cmd_xor,
    history_cmd_swap,
};

struct history_cmd
{
    struct history_doc *owner;
    enum history_cmd_kind kind;
    uint8_t slot;
    uint64_t val;
    size_t bytes;
    bool fail_apply;
    bool fail_revert;
    bool allow_coalesce;
};

static struct history_cmd *history_make_cmd(
        struct history_doc *owner, enum history_cmd_kind kind,
        uint8_t slot, int64_t val, size_t bytes)
{
    struct history_cmd *c = mem_alloc_t(c);
    c->owner = owner;
    c->kind = kind;
    c->slot = slot & 3;
    c->val = (uint64_t) val;
    c->bytes = bytes;
    c->allow_coalesce = true;
    owner->alloc_cmds++;
    return c;
}

static bool history_cmd_apply(void *raw, void *doc_ptr)
{
    struct history_cmd *c = raw;
    struct history_doc *d = doc_ptr;
    if (c->fail_apply) return false;

    switch (c->kind)
    {
    case history_cmd_add: { d->v[c->slot] += c->val; break; }
    case history_cmd_mul3: { d->v[c->slot] *= 3ULL; break; }
    case history_cmd_xor: { d->v[c->slot] ^= c->val; break; }
    case history_cmd_swap: {
        uint8_t b = (c->slot + 1) & 3;
        uint64_t tmp = d->v[c->slot];
        d->v[c->slot] = d->v[b];
        d->v[b] = tmp;
        break;
    }
    }
    return true;
}

static bool history_cmd_revert(void *raw, void *doc_ptr)
{
    struct history_cmd *c = raw;
    struct history_doc *d = doc_ptr;
    if (c->fail_revert) return false;

    switch (c->kind)
    {
    case history_cmd_add: { d->v[c->slot] -= c->val; break; }
    case history_cmd_mul3: { d->v[c->slot] *= 0xaaaaaaaaaaaaaaabULL; break; }
    case history_cmd_xor: { d->v[c->slot] ^= c->val; break; }
    case history_cmd_swap: {
        uint8_t b = (c->slot + 1) & 3;
        uint64_t tmp = d->v[c->slot];
        d->v[c->slot] = d->v[b];
        d->v[b] = tmp;
        break;
    }
    }
    return true;
}

static bool history_cmd_coalesce(void *prev_raw, void *next_raw)
{
    struct history_cmd *prev = prev_raw;
    struct history_cmd *next = next_raw;
    if (!prev->allow_coalesce || !next->allow_coalesce) return false;
    if (prev->kind != history_cmd_add || next->kind != history_cmd_add) return false;
    if (prev->slot != next->slot) return false;
    prev->val += next->val;
    prev->bytes += 16;
    return true;
}

static void history_cmd_free(void *raw)
{
    struct history_cmd *c = raw;
    if (!c) return;
    if (c->owner) c->owner->freed_cmds++;
    mem_free(c);
}

static size_t history_cmd_size(const void *raw)
{
    const struct history_cmd *c = raw;
    return c->bytes;
}

static const struct hist_ops history_ops_dyn = {
    .apply = history_cmd_apply,
    .revert = history_cmd_revert,
    .coalesce = history_cmd_coalesce,
    .free = history_cmd_free,
    .size_bytes = history_cmd_size,
};

static const struct hist_ops history_ops_fixed = {
    .apply = history_cmd_apply,
    .revert = history_cmd_revert,
    .coalesce = nullptr,
    .free = history_cmd_free,
    .size_bytes = nullptr,
};


// -----------------------------------------------------------------------------
// deterministic tests
// -----------------------------------------------------------------------------

static void t_history_lifecycle_and_push(void)
{
    struct history_doc doc = {0};
    locus_cleanup(history_cleanup_tree) struct hist_tree *t =
            hist_alloc((struct hist_opts) {0});
    require_not_null(t);

    expect(hist_validate(t));
    hist_id root = hist_root(t);
    expect_ne(root, hist_id_nil);
    expect_eq(hist_current(t), root);
    expect_eq(hist_saved(t), hist_id_nil);
    expect(hist_is_dirty(t));
    expect_eq(hist_count(t), 1UL);
    expect_eq(hist_total_bytes(t), 0UL);
    expect(!hist_can_undo(t));
    expect(!hist_can_redo(t));
    expect(!hist_in_tx(t));

    struct hist_node_info info = {0};
    expect(hist_node_info(t, root, &info));
    expect_str_eq(info.label.str, "Initial");
    expect(info.is.root && info.is.current && !info.is.saved);
    expect_eq(info.parent, hist_id_nil);
    expect_eq(info.children.active, hist_id_nil);
    expect_eq(info.depth, 0U);
    expect(!hist_node_info(t, hist_id_nil, &info));
    expect(!hist_node_info(t, 999999ULL, &info));

    // Failed apply frees cmd and leaves tree untouched.
    struct history_cmd *bad = history_make_cmd(&doc, history_cmd_add, 0, 7, 32);
    bad->fail_apply = true;
    expect_eq(hist_push(t, &doc, &history_ops_fixed, bad, (struct hist_push_opts) {
        .label = str_lit("Fail"),
        .mem_bytes = 32,
    }), hist_id_nil);
    expect_eq(doc.v[0], 0);
    expect_eq(doc.freed_cmds, 1UL);
    expect_eq(hist_count(t), 1UL);

    // Normal push + UTF-8 label truncation.
    char long_lbl[200];
    memset(long_lbl, 'x', sizeof(long_lbl));
    long_lbl[hist_label_max - 1] = (char) 0xC3;
    long_lbl[hist_label_max] = (char) 0xA9; // 2-byte UTF-8 straddling cap

    struct history_cmd *c1 = history_make_cmd(&doc, history_cmd_add, 0, 10, 48);
    hist_id n1 = hist_push(t, &doc, &history_ops_fixed, c1, (struct hist_push_opts) {
        .label = make_str(long_lbl, sizeof(long_lbl)),
        .mem_bytes = 64,
    });
    expect_ne(n1, hist_id_nil);
    expect_eq(doc.v[0], 10);
    expect_eq(hist_current(t), n1);
    expect_eq(hist_count(t), 2UL);
    expect_eq(hist_total_bytes(t), 64UL);
    expect(hist_can_undo(t));
    expect(!hist_can_redo(t));
    expect(hist_node_info(t, n1, &info));
    expect_eq(info.label.len, hist_label_max - 1);
    expect_eq(info.parent, root);
    expect_eq(info.depth, 1U);

    // already_applied skips apply() on push, but undo/redo still revert/apply.
    doc.v[1] += 25;
    struct history_cmd *c2 = history_make_cmd(&doc, history_cmd_add, 1, 25, 40);
    hist_id n2 = hist_push(t, &doc, &history_ops_dyn, c2, (struct hist_push_opts) {
        .label = str_lit("Drag"),
        .already_applied = true,
    });
    expect_ne(n2, hist_id_nil);
    expect_eq(doc.v[1], 25);
    expect_eq(hist_total_bytes(t), 104UL);
    expect(hist_undo(t, &doc));
    expect_eq(doc.v[1], 0);
    expect(hist_redo(t, &doc));
    expect_eq(doc.v[1], 25);
    expect(hist_validate(t));

    // Clear resets tree with fresh non-reused root ID and frees all commands.
    hist_clear(t, str_lit("Reset"));
    expect(hist_validate(t));
    expect_eq(hist_count(t), 1UL);
    expect_eq(hist_total_bytes(t), 0UL);
    expect_gt(hist_root(t), n2);
    expect(!hist_node_info(t, n1, &info));
    expect(!hist_node_info(t, n2, &info));
    expect_eq(doc.freed_cmds, doc.alloc_cmds);
}

static void t_history_coalesce_and_guards(void)
{
    struct history_doc doc = {0};
    locus_cleanup(history_cleanup_tree) struct hist_tree *t =
            hist_alloc((struct hist_opts) { .root_label = str_lit("Start") });
    require_not_null(t);

    // Coalescing is blocked on root; subsequent push with matching key merges and updates size_bytes.
    hist_id n1 = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 5, 100),
            (struct hist_push_opts) { .label = str_lit("Move"), .coalesce_key = 42 });
    expect_ne(n1, hist_root(t));
    hist_id n1_b = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 7, 100),
            (struct hist_push_opts) { .label = str_lit("Move"), .coalesce_key = 42 });
    expect_eq(n1_b, n1);
    expect_eq(hist_count(t), 2UL);
    expect_eq(hist_total_bytes(t), 116UL);
    expect_eq(doc.v[0], 12);

    // coalesce() returning false blocks merge even with matching key and ops.
    struct history_cmd *no_coal = history_make_cmd(&doc, history_cmd_add, 0, 2, 30);
    no_coal->allow_coalesce = false;
    hist_id n1_c = hist_push(t, &doc, &history_ops_dyn, no_coal,
            (struct hist_push_opts) { .label = str_lit("NoCoal"), .coalesce_key = 42 });
    expect_ne(n1_c, n1);

    // coalesce_key == 0 with dynamic ops never coalesces.
    hist_id k0_a = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 1, 20),
            (struct hist_push_opts) { .label = str_lit("ZeroA"), .coalesce_key = 0 });
    hist_id k0_b = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 1, 20),
            (struct hist_push_opts) { .label = str_lit("ZeroB"), .coalesce_key = 0 });
    expect_ne(k0_b, k0_a);

    // Mismatched key or mismatched ops blocks merge.
    hist_id n2 = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 3, 50),
            (struct hist_push_opts) { .label = str_lit("OtherKey"), .coalesce_key = 99 });
    expect_ne(n2, k0_b);
    expect_eq(hist_count(t), 6UL);

    hist_id n3 = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 0, 1, 20),
            (struct hist_push_opts) { .label = str_lit("FixedOps"), .coalesce_key = 99, .mem_bytes = 20 });
    expect_ne(n3, n2);

    // hist_coalesce_break blocks merge.
    hist_id n4 = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 1, 2, 40),
            (struct hist_push_opts) { .label = str_lit("Stroke"), .coalesce_key = 7 });
    hist_coalesce_break(t);
    hist_id n5 = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 1, 3, 40),
            (struct hist_push_opts) { .label = str_lit("Stroke"), .coalesce_key = 7 });
    expect_ne(n5, n4);

    // Bookmark blocks coalesce.
    expect(hist_bookmark_set(t, n5, str_lit("pin")));
    hist_id n6 = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 1, 4, 40),
            (struct hist_push_opts) { .label = str_lit("AfterBM"), .coalesce_key = 7 });
    expect_ne(n6, n5);

    // Saved node blocks coalesce.
    hist_mark_saved(t);
    hist_id n7 = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 1, 5, 40),
            (struct hist_push_opts) { .label = str_lit("AfterSave"), .coalesce_key = 7 });
    expect_ne(n7, n6);

    // Branched node (has children) blocks coalesce after undo.
    expect(hist_undo(t, &doc)); // back to n6 (which has child n7)
    hist_id n8 = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 1, 6, 40),
            (struct hist_push_opts) { .label = str_lit("Branch"), .coalesce_key = 7 });
    expect_ne(n8, n6);

    // coalesced n1 reverts combined +12 in a single undo.
    expect(hist_jump(t, &doc, hist_root(t)));
    expect_eq(doc.v[0], 0);
    expect_eq(doc.v[1], 0);
    expect(hist_redo(t, &doc));
    expect_eq(doc.v[0], 12);
    expect(hist_validate(t));
}

static void t_history_transactions(void)
{
    struct history_doc doc = { .v = { 3, 0, 0, 0 } };
    locus_cleanup(history_cleanup_tree) struct hist_tree *t =
            hist_alloc((struct hist_opts) {0});
    require_not_null(t);

    // Empty nested tx returns current without adding a node.
    hist_tx_begin(t, str_lit("Empty"));
    expect(hist_in_tx(t));
    hist_tx_begin(t, str_lit("InnerEmpty"));
    expect_eq(hist_tx_end(t, 0), hist_root(t));
    expect(hist_in_tx(t));
    expect_eq(hist_tx_end(t, 0), hist_root(t));
    expect(!hist_in_tx(t));
    expect_eq(hist_count(t), 1UL);

    // Nested tx commits all ops as 1 atomic node; undo reverts in reverse order.
    hist_tx_begin(t, str_lit("Outer"));
    hist_id mid1 = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 10, 30),
            (struct hist_push_opts) { .label = str_lit("Add") });
    expect_eq(mid1, hist_root(t));
    expect(!hist_undo(t, &doc)); // Blocked while in tx.

    hist_tx_begin(t, str_lit("Inner"));
    (void) hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_mul3, 0, 0, 30),
            (struct hist_push_opts) { .label = str_lit("Mul3") });
    (void) hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 5, 30),
            (struct hist_push_opts) { .label = str_lit("Add5") });
    expect_eq(hist_tx_end(t, 0), hist_root(t));
    expect(hist_in_tx(t));

    hist_id tx_node = hist_tx_end(t, 55);
    expect(!hist_in_tx(t));
    expect_ne(tx_node, hist_root(t));
    expect_eq(hist_count(t), 2UL);
    expect_eq(hist_total_bytes(t), 90UL);
    expect_eq(doc.v[0], 44ULL); // ((3 + 10) * 3) + 5

    // Multi-op tx node must NOT coalesce even with matching coalesce_key.
    hist_id after_tx = hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 1, 20),
            (struct hist_push_opts) { .label = str_lit("Single"), .coalesce_key = 55 });
    expect_ne(after_tx, tx_node);
    expect(hist_undo(t, &doc));
    expect_eq(doc.v[0], 44ULL);
    expect(hist_undo(t, &doc));
    expect_eq(doc.v[0], 3ULL);
    expect(hist_redo(t, &doc));
    expect_eq(doc.v[0], 44ULL);

    // Abort rolls back nested tx ops in reverse order and frees them.
    hist_tx_begin(t, str_lit("WillAbort"));
    (void) hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_add, 0, 9, 10),
            (struct hist_push_opts) {0});
    hist_tx_begin(t, str_lit("InnerAbort"));
    (void) hist_push(t, &doc, &history_ops_dyn,
            history_make_cmd(&doc, history_cmd_mul3, 0, 0, 10),
            (struct hist_push_opts) {0});
    expect_eq(doc.v[0], 159ULL); // (44 + 9) * 3
    hist_tx_abort(t, &doc);
    expect(!hist_in_tx(t));
    expect_eq(doc.v[0], 44ULL);
    expect_eq(hist_count(t), 3UL);
    expect(hist_validate(t));

    // Abort when no tx is active is a safe no-op.
    hist_tx_abort(t, &doc);
    expect(!hist_in_tx(t));
    expect_eq(doc.v[0], 44ULL);

    // Abort when a pending command fails revert() still reverts earlier commands and frees all.
    struct history_cmd *ab_ok = history_make_cmd(&doc, history_cmd_add, 2, 11, 10);
    struct history_cmd *ab_fail = history_make_cmd(&doc, history_cmd_add, 2, 22, 10);
    ab_fail->fail_revert = true;
    hist_tx_begin(t, str_lit("FailRevertAbort"));
    (void) hist_push(t, &doc, &history_ops_fixed, ab_ok, (struct hist_push_opts) { .mem_bytes = 10 });
    (void) hist_push(t, &doc, &history_ops_fixed, ab_fail, (struct hist_push_opts) { .mem_bytes = 10 });
    expect_eq(doc.v[2], 33ULL);
    hist_tx_abort(t, &doc);
    expect(!hist_in_tx(t));
    expect_eq(doc.v[2], 22ULL); // ab_ok reverted cleanly while ab_fail's revert failure was tolerated.
    doc.v[2] = 0;
    expect(hist_validate(t));

    // Intra-node multi-cmd rollback in hist_step_up and hist_step_down.
    struct history_cmd *mc0 = history_make_cmd(&doc, history_cmd_add, 1, 10, 10);
    struct history_cmd *mc1 = history_make_cmd(&doc, history_cmd_add, 1, 20, 10);
    struct history_cmd *mc2 = history_make_cmd(&doc, history_cmd_add, 1, 30, 10);
    hist_tx_begin(t, str_lit("Multi"));
    (void) hist_push(t, &doc, &history_ops_fixed, mc0, (struct hist_push_opts) { .mem_bytes = 10 });
    (void) hist_push(t, &doc, &history_ops_fixed, mc1, (struct hist_push_opts) { .mem_bytes = 10 });
    (void) hist_push(t, &doc, &history_ops_fixed, mc2, (struct hist_push_opts) { .mem_bytes = 10 });
    hist_id multi_id = hist_tx_end(t, 0);
    expect_eq(doc.v[1], 60);

    mc1->fail_revert = true;
    expect(!hist_undo(t, &doc));
    expect_eq(hist_current(t), multi_id);
    expect_eq(doc.v[1], 60); // mc2 was re-applied cleanly when mc1 revert failed.
    mc1->fail_revert = false;

    expect(hist_undo(t, &doc));
    expect_eq(doc.v[1], 0);
    mc1->fail_apply = true;
    expect(!hist_redo(t, &doc));
    expect_ne(hist_current(t), multi_id);
    expect_eq(doc.v[1], 0); // mc0 was reverted cleanly when mc1 apply failed.
    mc1->fail_apply = false;

    // hist_clear while tx.depth > 0 discards pending tx cmds cleanly.
    hist_tx_begin(t, str_lit("PendingClear"));
    (void) hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 2, 5, 10),
            (struct hist_push_opts) { .mem_bytes = 10 });
    expect(hist_in_tx(t));
    hist_clear(t, str_lit("Cleared"));
    expect(!hist_in_tx(t));
    expect_eq(hist_count(t), 1UL);
    expect_eq(hist_total_bytes(t), 0UL);
    expect(hist_validate(t));
    expect_eq(doc.freed_cmds, doc.alloc_cmds);
}

static void t_history_branching_and_jump(void)
{
    struct history_doc doc = {0};
    locus_cleanup(history_cleanup_tree) struct hist_tree *t =
            hist_alloc((struct hist_opts) {0});
    require_not_null(t);

    hist_id r = hist_root(t);
    hist_id a = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 0, 1, 10),
            (struct hist_push_opts) { .label = str_lit("A"), .mem_bytes = 10 });
    hist_id b = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 0, 2, 10),
            (struct hist_push_opts) { .label = str_lit("B"), .mem_bytes = 10 });
    hist_id c = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 0, 4, 10),
            (struct hist_push_opts) { .label = str_lit("C"), .mem_bytes = 10 });
    expect_eq(doc.v[0], 7);

    // Branch from A -> D -> E.
    expect(hist_jump(t, &doc, a));
    expect_eq(doc.v[0], 1);
    hist_id d = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 1, 10, 10),
            (struct hist_push_opts) { .label = str_lit("D"), .mem_bytes = 10 });
    hist_id e = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 1, 20, 10),
            (struct hist_push_opts) { .label = str_lit("E"), .mem_bytes = 10 });

    // Branch from D -> F.
    expect(hist_undo(t, &doc));
    hist_id f = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 2, 100, 10),
            (struct hist_push_opts) { .label = str_lit("F"), .mem_bytes = 10 });

    hist_id kids[4] = {0};
    expect_eq(hist_children(t, a, nullptr, 0), 2UL);
    expect_eq(hist_children(t, a, kids, 4), 2UL);
    expect_eq(kids[0], b);
    expect_eq(kids[1], d);

    hist_id trunc_kids[2] = { 0, 999ULL };
    expect_eq(hist_children(t, a, trunc_kids, 1), 2UL);
    expect_eq(trunc_kids[0], b);
    expect_eq(trunc_kids[1], 999ULL);
    expect_eq(hist_children(t, hist_id_nil, trunc_kids, 1), 0UL);

    // Cross-branch LCA jumps & active_child memory.
    expect(hist_jump(t, &doc, c));
    expect_eq(doc.v[0], 7);
    expect_eq(doc.v[1], 0);
    expect_eq(doc.v[2], 0);
    expect(hist_jump(t, &doc, e));
    expect_eq(doc.v[0], 1);
    expect_eq(doc.v[1], 30);
    expect_eq(doc.v[2], 0);
    expect(hist_jump(t, &doc, f));
    expect_eq(doc.v[0], 1);
    expect_eq(doc.v[1], 10);
    expect_eq(doc.v[2], 100);
    expect(hist_jump(t, &doc, f)); // self-jump
    expect(!hist_jump(t, &doc, hist_id_nil));
    expect(!hist_jump(t, &doc, 777777ULL));

    // Jumping to root and redoing follows updated active_child (A -> D -> F).
    expect(hist_jump(t, &doc, r));
    expect_eq(doc.v[0], 0);
    expect(hist_redo(t, &doc));
    expect_eq(hist_current(t), a);
    expect(hist_redo(t, &doc));
    expect_eq(hist_current(t), d);
    expect(hist_redo(t, &doc));
    expect_eq(hist_current(t), f);

    // Mid-jump failure leaves tree & doc cleanly consistent.
    struct history_cmd *bad_apply = history_make_cmd(&doc, history_cmd_add, 3, 50, 10);
    bad_apply->fail_apply = false;
    hist_id g = hist_push(t, &doc, &history_ops_fixed, bad_apply,
            (struct hist_push_opts) { .label = str_lit("G"), .mem_bytes = 10 });
    expect_eq(doc.v[3], 50);
    expect(hist_undo(t, &doc));
    expect_eq(doc.v[3], 0);
    bad_apply->fail_apply = true;
    expect(!hist_jump(t, &doc, g));
    expect_eq(hist_current(t), f);
    expect_eq(doc.v[3], 0);
    bad_apply->fail_apply = false;

    // Mid-upward-revert failure stops cleanly at failing node.
    struct history_cmd *bad_rev = history_make_cmd(&doc, history_cmd_add, 3, 1, 10);
    hist_id h = hist_push(t, &doc, &history_ops_fixed, bad_rev,
            (struct hist_push_opts) { .label = str_lit("H"), .mem_bytes = 10 });
    expect_eq(hist_current(t), h);
    bad_rev->fail_revert = true;
    expect(!hist_jump(t, &doc, r));
    expect_eq(hist_current(t), h);
    expect_eq(doc.v[3], 1);
    bad_rev->fail_revert = false;

    // Multi-step downward failure in hist_jump rolls back doc, current, and active_child links.
    expect(hist_jump(t, &doc, a));
    struct history_cmd *j1 = history_make_cmd(&doc, history_cmd_add, 3, 7, 10);
    struct history_cmd *j2 = history_make_cmd(&doc, history_cmd_add, 3, 11, 10);
    struct history_cmd *j3 = history_make_cmd(&doc, history_cmd_add, 3, 17, 10);
    struct history_cmd *j_alt = history_make_cmd(&doc, history_cmd_add, 3, 13, 10);
    hist_id j1_id = hist_push(t, &doc, &history_ops_fixed, j1, (struct hist_push_opts) { .mem_bytes = 10 });
    hist_id j2_id = hist_push(t, &doc, &history_ops_fixed, j2, (struct hist_push_opts) { .mem_bytes = 10 });
    hist_id j3_id = hist_push(t, &doc, &history_ops_fixed, j3, (struct hist_push_opts) { .mem_bytes = 10 });
    expect(hist_jump(t, &doc, j1_id));
    hist_id j_alt_id = hist_push(t, &doc, &history_ops_fixed, j_alt, (struct hist_push_opts) { .mem_bytes = 10 });
    expect(hist_jump(t, &doc, c));

    struct hist_node_info info = {0};
    expect(hist_node_info(t, a, &info));
    expect_eq(info.children.active, b);
    expect(hist_node_info(t, b, &info));
    expect_eq(info.children.active, c);
    expect(hist_node_info(t, j1_id, &info));
    expect_eq(info.children.active, j_alt_id);
    uint64_t saved_v[4];
    memcpy(saved_v, doc.v, sizeof(saved_v));

    j3->fail_apply = true;
    expect(!hist_jump(t, &doc, j3_id));
    expect_eq(hist_current(t), c);
    expect_mem_eq(doc.v, saved_v, sizeof(saved_v));
    expect(hist_node_info(t, a, &info));
    expect_eq(info.children.active, b);
    expect(hist_node_info(t, b, &info));
    expect_eq(info.children.active, c);
    expect(hist_node_info(t, j1_id, &info));
    expect_eq(info.children.active, j_alt_id);
    j3->fail_apply = false;

    // Multi-step upward failure in hist_jump also rolls back doc, current, and active_child links.
    expect(hist_jump(t, &doc, j3_id));
    memcpy(saved_v, doc.v, sizeof(saved_v));
    j2->fail_revert = true;
    expect(!hist_jump(t, &doc, c));
    expect_eq(hist_current(t), j3_id);
    expect_mem_eq(doc.v, saved_v, sizeof(saved_v));
    expect(hist_node_info(t, a, &info));
    expect_eq(info.children.active, j1_id);
    expect(hist_node_info(t, j1_id, &info));
    expect_eq(info.children.active, j2_id);
    expect(hist_node_info(t, j2_id, &info));
    expect_eq(info.children.active, j3_id);
    j2->fail_revert = false;
    expect(hist_validate(t));
}

static void t_history_dirty_and_bookmarks(void)
{
    struct history_doc doc = {0};
    locus_cleanup(history_cleanup_tree) struct hist_tree *t =
            hist_alloc((struct hist_opts) {0});
    require_not_null(t);

    hist_id n1 = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 0, 1, 10),
            (struct hist_push_opts) { .mem_bytes = 10 });
    hist_mark_saved(t);
    expect(!hist_is_dirty(t));
    expect_eq(hist_saved(t), n1);

    hist_id n2 = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 0, 2, 10),
            (struct hist_push_opts) { .mem_bytes = 10 });
    expect(hist_is_dirty(t));
    expect(hist_undo(t, &doc));
    expect(!hist_is_dirty(t));
    expect(hist_redo(t, &doc));
    expect(hist_is_dirty(t));

    // Bookmarks: set, overwrite, refcounts, del, jump, bounds.
    expect(!hist_bookmark_set(t, hist_id_nil, str_lit("bad")));
    expect(!hist_bookmark_set(t, n1, str_nil()));
    expect(!hist_bookmark_set(t, n1, str_lit("bad\0name")));
    expect(hist_bookmark_set(t, n1, str_lit("alpha")));
    expect(hist_bookmark_set(t, n2, str_lit("beta")));
    expect_eq(hist_bookmark_count(t), 2UL);

    struct hist_node_info info = {0};
    expect(hist_node_info(t, n1, &info));
    expect_eq(info.bookmarks, 1U);
    expect(hist_node_info(t, n2, &info));
    expect_eq(info.bookmarks, 1U);

    // Overwrite "alpha" to point at n2: n1 refs -> 0, n2 refs -> 2.
    expect(hist_bookmark_set(t, n2, str_lit("alpha")));
    expect_eq(hist_bookmark_count(t), 2UL);
    expect(hist_node_info(t, n1, &info));
    expect_eq(info.bookmarks, 0U);
    expect(hist_node_info(t, n2, &info));
    expect_eq(info.bookmarks, 2U);

    struct hist_bookmark bm = {0};
    expect(hist_bookmark_at(t, 0, &bm));
    expect_eq(bm.node_id, n2);
    expect_str_eq(bm.name.str, "alpha");
    expect(!hist_bookmark_at(t, 2, &bm));

    expect(hist_jump(t, &doc, hist_root(t)));
    expect(hist_bookmark_jump(t, &doc, str_lit("beta")));
    expect_eq(hist_current(t), n2);
    expect(!hist_bookmark_jump(t, &doc, str_lit("missing")));

    expect(hist_bookmark_del(t, str_lit("alpha")));
    expect(!hist_bookmark_del(t, str_lit("alpha")));
    expect_eq(hist_bookmark_count(t), 1UL);
    expect(hist_node_info(t, n2, &info));
    expect_eq(info.bookmarks, 1U);

    hist_clear_saved(t);
    expect_eq(hist_saved(t), hist_id_nil);
    expect(hist_is_dirty(t));
    expect(hist_validate(t));
}

static void t_history_pruning(void)
{
    struct history_doc doc = {0};
    locus_cleanup(history_cleanup_tree) struct hist_tree *t =
            hist_alloc((struct hist_opts) { .max_bytes = 250 });
    require_not_null(t);

    // Branch 1 (saved): R -> s1 (100B).
    hist_id s1 = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 0, 1, 100),
            (struct hist_push_opts) { .mem_bytes = 100 });
    hist_mark_saved(t);

    // Branch 2 (unprotected): R -> u1 (100B) -> u2 (100B) [exceeds 250B on u2!].
    expect(hist_jump(t, &doc, hist_root(t)));
    hist_id u1 = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 1, 1, 100),
            (struct hist_push_opts) { .mem_bytes = 100 });
    hist_id u2 = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 1, 2, 100),
            (struct hist_push_opts) { .mem_bytes = 100 });
    // Total is 300B > 250B, but s1 is saved and u2 is current (u1 is u2's parent)!
    // So nothing can be pruned yet!
    expect_eq(hist_total_bytes(t), 300UL);

    // Branch 3 (bookmarked): R -> b1 (100B). Now u2 -> u1 are unprotected!
    expect(hist_jump(t, &doc, hist_root(t)));
    hist_id b1 = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 2, 1, 100),
            (struct hist_push_opts) { .mem_bytes = 100 });
    expect(hist_bookmark_set(t, b1, str_lit("keep")));

    // Adding b1 pushed total to 400B -> peels u2 (leaf), then u1 (cascading parent)
    // to get 200B <= 250B while keeping s1 (saved) and b1 (current + bookmarked)!
    struct hist_node_info info = {0};
    expect(!hist_node_info(t, u2, &info));
    expect(!hist_node_info(t, u1, &info));
    expect(hist_node_info(t, s1, &info));
    expect(hist_node_info(t, b1, &info));
    expect_eq(hist_total_bytes(t), 200UL);

    // Test oldest-leaf-first order: create two unprotected branches from R:
    // old_leaf (earlier ID) and new_leaf (later ID).
    hist_set_max_bytes(t, SIZE_MAX);
    expect(hist_jump(t, &doc, hist_root(t)));
    hist_id old_leaf = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 3, 1, 100),
            (struct hist_push_opts) { .mem_bytes = 100 });
    expect(hist_jump(t, &doc, hist_root(t)));
    hist_id new_leaf = hist_push(t, &doc, &history_ops_fixed,
            history_make_cmd(&doc, history_cmd_add, 3, 2, 100),
            (struct hist_push_opts) { .mem_bytes = 100 });
    expect(hist_jump(t, &doc, hist_root(t)));

    // Lowering max_bytes to 300B peels old_leaf first and preserves new_leaf.
    hist_set_max_bytes(t, 300);
    expect(!hist_node_info(t, old_leaf, &info));
    expect(hist_node_info(t, new_leaf, &info));
    expect_eq(hist_total_bytes(t), 300UL);
    expect(hist_validate(t));

    // Pruning triggered solely by coalesce size growth.
    {
        struct history_doc cdoc = {0};
        locus_cleanup(history_cleanup_tree) struct hist_tree *ct =
                hist_alloc((struct hist_opts) { .max_bytes = 210 });
        require_not_null(ct);

        hist_id unprot = hist_push(ct, &cdoc, &history_ops_fixed,
                history_make_cmd(&cdoc, history_cmd_add, 0, 1, 100),
                (struct hist_push_opts) { .mem_bytes = 100 });
        expect(hist_jump(ct, &cdoc, hist_root(ct)));
        hist_id coal_a = hist_push(ct, &cdoc, &history_ops_dyn,
                history_make_cmd(&cdoc, history_cmd_add, 1, 2, 100),
                (struct hist_push_opts) { .coalesce_key = 77 });
        expect_eq(hist_total_bytes(ct), 200UL);
        expect(hist_node_info(ct, unprot, &info));

        hist_id coal_b = hist_push(ct, &cdoc, &history_ops_dyn,
                history_make_cmd(&cdoc, history_cmd_add, 1, 3, 100),
                (struct hist_push_opts) { .coalesce_key = 77 });
        expect_eq(coal_b, coal_a);
        expect(!hist_node_info(ct, unprot, &info));
        expect(hist_node_info(ct, coal_a, &info));
        expect_eq(info.mem_bytes, 116UL);
        expect_eq(hist_total_bytes(ct), 116UL);
        expect(hist_validate(ct));
    }

    // hist_set_max_bytes(t, 0) restores hist_default_max_bytes.
    {
        struct history_doc zdoc = {0};
        locus_cleanup(history_cleanup_tree) struct hist_tree *zt =
                hist_alloc((struct hist_opts) { .max_bytes = 100 });
        require_not_null(zt);

        hist_set_max_bytes(zt, 0);
        hist_id u_a = hist_push(zt, &zdoc, &history_ops_fixed,
                history_make_cmd(&zdoc, history_cmd_add, 0, 1, 10),
                (struct hist_push_opts) { .mem_bytes = 200 });
        expect(hist_jump(zt, &zdoc, hist_root(zt)));
        hist_id u_b = hist_push(zt, &zdoc, &history_ops_fixed,
                history_make_cmd(&zdoc, history_cmd_add, 0, 2, 10),
                (struct hist_push_opts) { .mem_bytes = 150 });
        expect_eq(hist_total_bytes(zt), 350UL);
        expect(hist_node_info(zt, u_a, &info));

        expect(hist_jump(zt, &zdoc, hist_root(zt)));
        hist_id big = hist_push(zt, &zdoc, &history_ops_fixed,
                history_make_cmd(&zdoc, history_cmd_add, 1, 1, 10),
                (struct hist_push_opts) { .mem_bytes = hist_default_max_bytes });
        expect(!hist_node_info(zt, u_a, &info));
        expect(!hist_node_info(zt, u_b, &info));
        expect(hist_node_info(zt, big, &info));
        expect_eq(hist_total_bytes(zt), hist_default_max_bytes);
        expect(hist_validate(zt));
    }

    // > 64-node tree (heap-backed struct bits in prune + validate) and pruning
    // when parent->active_child is the pruned leaf with a surviving sibling.
    {
        struct history_doc ldoc = {0};
        locus_cleanup(history_cleanup_tree) struct hist_tree *lt =
                hist_alloc((struct hist_opts) { .max_bytes = 20000 });
        require_not_null(lt);

        hist_id parent = hist_push(lt, &ldoc, &history_ops_fixed,
                history_make_cmd(&ldoc, history_cmd_add, 0, 1, 100),
                (struct hist_push_opts) { .mem_bytes = 100 });
        hist_id pruned_active = hist_push(lt, &ldoc, &history_ops_fixed,
                history_make_cmd(&ldoc, history_cmd_add, 0, 2, 100),
                (struct hist_push_opts) { .mem_bytes = 100 });
        expect(hist_undo(lt, &ldoc));
        hist_id survivor = hist_push(lt, &ldoc, &history_ops_fixed,
                history_make_cmd(&ldoc, history_cmd_add, 0, 3, 100),
                (struct hist_push_opts) { .mem_bytes = 100 });
        expect(hist_bookmark_set(lt, survivor, str_lit("surv")));

        // Make pruned_active the active child of parent, then move current to root.
        expect(hist_jump(lt, &ldoc, pruned_active));
        expect(hist_jump(lt, &ldoc, hist_root(lt)));

        // Build an 80-node spine so pool.len > 64 (84 nodes total, 8300B total).
        hist_id spine_last = hist_root(lt);
        for (size_t i = 0; i < 80; ++i) {
            spine_last = hist_push(lt, &ldoc, &history_ops_fixed,
                    history_make_cmd(&ldoc, history_cmd_add, 1, 1, 100),
                    (struct hist_push_opts) { .mem_bytes = 100 });
            expect_ne(spine_last, hist_id_nil);
        }
        expect_eq(hist_count(lt), 84UL);
        expect_eq(hist_total_bytes(lt), 8300UL);

        // Pruning drops pruned_active and retargets parent->active_child to survivor.
        hist_set_max_bytes(lt, 8200);
        expect(!hist_node_info(lt, pruned_active, &info));
        expect(hist_node_info(lt, survivor, &info));
        expect(hist_node_info(lt, parent, &info));
        expect_eq(info.children.count, 1U);
        expect_eq(info.children.active, survivor);
        expect_eq(hist_total_bytes(lt), 8200UL);
        expect(hist_validate(lt));

        // Unprotect survivor/parent by unbookmarking and moving protection onto spine_last.
        expect(hist_bookmark_set(lt, spine_last, str_lit("spine")));
        expect(hist_bookmark_del(lt, str_lit("surv")));
        hist_set_max_bytes(lt, 8000);
        expect(!hist_node_info(lt, survivor, &info));
        expect(!hist_node_info(lt, parent, &info));
        expect_eq(hist_total_bytes(lt), 8000UL);
        expect(hist_validate(lt));
    }
}


// -----------------------------------------------------------------------------
// fuzz test (stateful shadow model)
// -----------------------------------------------------------------------------

struct history_fuzz_ref_node
{
    hist_id id;
    size_t parent;
    size_t active_child;
    arr(size_t) children;
    uint64_t v[4];
    size_t mem_bytes;
    uint64_t coalesce_key;
    uint32_t bookmark_refs;
    bool single_dyn_add;
    uint8_t add_slot;
    bool alive;
};

struct history_fuzz_ref_bm
{
    hist_id node_id;
    char name[160];
};

struct history_fuzz_state
{
    struct hist_tree *hist;
    struct history_doc doc;
    arr(struct history_fuzz_ref_node) nodes;
    arr(struct history_fuzz_ref_bm) bms;
    size_t cur_ix;
    hist_id saved_id;
    size_t max_bytes;
    bool coalesce_broken;

    struct
    {
        uint32_t depth;
        uint64_t saved_v[4];
        struct
        {
            enum history_cmd_kind kind;
            uint8_t slot;
            uint64_t val;
            size_t bytes;
            bool is_dyn_add;
        } ops[64];
        size_t op_len;
    } tx;
};

static size_t history_fuzz_find_node(
        const struct history_fuzz_state *s, hist_id id)
{
    if (id == hist_id_nil) return SIZE_MAX;
    for (size_t i = 0; i < s->nodes.len; ++i) {
        if (s->nodes.v[i].alive && s->nodes.v[i].id == id) return i;
    }
    return SIZE_MAX;
}

static void history_fuzz_ref_prune(struct history_fuzz_state *s)
{
    size_t total = 0;
    for (size_t i = 0; i < s->nodes.len; ++i) {
        if (s->nodes.v[i].alive) total += s->nodes.v[i].mem_bytes;
    }
    if (total <= s->max_bytes) return;

    locus_cleanup(bits_free) struct bits prot = {0};
    bits_init(&prot);

    size_t sp = s->cur_ix;
    while (sp != SIZE_MAX && !bits_has(&prot, sp)) {
        bits_put(&prot, sp);
        sp = s->nodes.v[sp].parent;
    }
    sp = history_fuzz_find_node(s, s->saved_id);
    while (sp != SIZE_MAX && !bits_has(&prot, sp)) {
        bits_put(&prot, sp);
        sp = s->nodes.v[sp].parent;
    }
    for (size_t i = 0; i < s->bms.len; ++i) {
        sp = history_fuzz_find_node(s, s->bms.v[i].node_id);
        while (sp != SIZE_MAX && !bits_has(&prot, sp)) {
            bits_put(&prot, sp);
            sp = s->nodes.v[sp].parent;
        }
    }

    while (total > s->max_bytes) {
        size_t best_ix = SIZE_MAX;
        hist_id best_id = UINT64_MAX;
        for (size_t i = 0; i < s->nodes.len; ++i) {
            const struct history_fuzz_ref_node *n = &s->nodes.v[i];
            if (!n->alive || n->children.len != 0 || bits_has(&prot, i)) continue;
            if (n->id < best_id) {
                best_id = n->id;
                best_ix = i;
            }
        }
        if (best_ix == SIZE_MAX) break;

        struct history_fuzz_ref_node *n = &s->nodes.v[best_ix];
        struct history_fuzz_ref_node *p = &s->nodes.v[n->parent];
        for (size_t j = 0; j < p->children.len; ++j) {
            if (p->children.v[j] == best_ix) {
                arr_erase(&p->children, j);
                break;
            }
        }
        if (p->active_child == best_ix) {
            p->active_child = p->children.len
                    ? p->children.v[p->children.len - 1]
                    : SIZE_MAX;
        }
        total -= n->mem_bytes;
        n->alive = false;
        arr_free(&n->children);
    }
}

static void history_fuzz_check_invariants(
        struct test_loc loc, struct history_fuzz_state *s)
{
    test_scope_push(loc, "cur=%lu count=%zu",
            s->nodes.v[s->cur_ix].id, hist_count(s->hist));

    expect(hist_validate(s->hist));
    expect_eq(hist_in_tx(s->hist), (bool) (s->tx.depth > 0));
    expect_eq(hist_can_undo(s->hist), (bool) (s->tx.depth == 0 && s->cur_ix != 0));
    expect_eq(hist_can_redo(s->hist),
            (bool) (s->tx.depth == 0 && s->nodes.v[s->cur_ix].active_child != SIZE_MAX));
    expect_eq(hist_current(s->hist), s->nodes.v[s->cur_ix].id);
    expect_eq(hist_saved(s->hist), s->saved_id);
    expect_eq(hist_is_dirty(s->hist),
            (bool) (s->nodes.v[s->cur_ix].id != s->saved_id));
    expect_eq(hist_bookmark_count(s->hist), s->bms.len);

    for (size_t i = 0; i < s->bms.len; ++i) {
        struct hist_bookmark bm = {0};
        expect(hist_bookmark_at(s->hist, i, &bm));
        expect_eq(bm.node_id, s->bms.v[i].node_id);
        expect(str_eq(bm.name, make_str_cstr(s->bms.v[i].name)));
    }
    struct hist_bookmark oob = { .node_id = 123, .name = str_lit("x") };
    expect(!hist_bookmark_at(s->hist, s->bms.len, &oob));
    expect_eq(oob.node_id, hist_id_nil);
    expect_eq(oob.name.len, 0UL);

    if (s->tx.depth == 0) {
        expect_mem_eq(s->doc.v, s->nodes.v[s->cur_ix].v, sizeof(s->doc.v));
    }

    size_t live = 0;
    size_t bytes = 0;
    for (size_t i = 0; i < s->nodes.len; ++i) {
        const struct history_fuzz_ref_node *rn = &s->nodes.v[i];
        struct hist_node_info info = {0};
        bool got = hist_node_info(s->hist, rn->id, &info);
        expect_eq(got, rn->alive);
        if (!rn->alive) continue;

        live++;
        bytes += rn->mem_bytes;
        expect_eq(info.mem_bytes, rn->mem_bytes);
        expect_eq(info.children.count, (uint32_t) rn->children.len);
        expect_eq(info.bookmarks, rn->bookmark_refs);

        hist_id exp_ac = rn->active_child == SIZE_MAX
                ? hist_id_nil
                : s->nodes.v[rn->active_child].id;
        expect_eq(info.children.active, exp_ac);
        expect_eq(info.is.root, (bool) (i == 0));
        expect_eq(info.is.current, (bool) (i == s->cur_ix));
        expect_eq(info.is.saved, (bool) (rn->id == s->saved_id));

        hist_id exp_parent = rn->parent == SIZE_MAX ? hist_id_nil : s->nodes.v[rn->parent].id;
        expect_eq(info.parent, exp_parent);

        hist_id kids[16] = {0};
        size_t n_kids = hist_children(s->hist, rn->id, kids, array_len(kids));
        expect_eq(n_kids, rn->children.len);
        size_t check_n = locus_min(n_kids, array_len(kids));
        for (size_t k = 0; k < check_n; ++k)
            expect_eq(kids[k], s->nodes.v[rn->children.v[k]].id);
    }

    expect_eq(hist_count(s->hist), live);
    expect_eq(hist_total_bytes(s->hist), bytes);
    test_scope_pop();
}

static void history_fuzz_push_common(
        struct test_fuzz *fz, struct history_fuzz_state *s,
        uint64_t coal_key, bool allow_dyn_add)
{
    enum history_cmd_kind kind = allow_dyn_add
            ? history_cmd_add
            : (enum history_cmd_kind) test_fuzz_range(fz, 0, 3);
    uint8_t slot = (uint8_t) test_fuzz_range(fz, 0, 3);
    int64_t val = test_fuzz_irange(fz, -50, 50);
    size_t bytes = (size_t) test_fuzz_range(fz, 16, 128);
    bool already_applied = test_fuzz_chance(fz, 1, 6);
    bool fail_apply = !already_applied && test_fuzz_chance(fz, 1, 10);

    struct history_cmd *cmd = history_make_cmd(&s->doc, kind, slot, val, bytes);
    cmd->fail_apply = fail_apply;
    if (already_applied) {
        cmd->fail_apply = false;
        (void) history_cmd_apply(cmd, &s->doc);
    }

    const struct hist_ops *ops = allow_dyn_add ? &history_ops_dyn : &history_ops_fixed;
    hist_id res = hist_push(s->hist, &s->doc, ops, cmd, (struct hist_push_opts) {
        .label = str_lit("Op"),
        .coalesce_key = coal_key,
        .mem_bytes = bytes,
        .already_applied = already_applied,
    });

    if (fail_apply) {
        expect_eq(res, hist_id_nil);
        return;
    }

    if (s->tx.depth > 0) {
        expect_eq(res, s->nodes.v[s->cur_ix].id);
        if (s->tx.op_len < array_len(s->tx.ops)) {
            s->tx.ops[s->tx.op_len++] = (typeof(s->tx.ops[0])) {
                .kind = kind, .slot = slot, .val = val, .bytes = bytes,
                .is_dyn_add = allow_dyn_add,
            };
        }
        return;
    }

    struct history_fuzz_ref_node *cur = &s->nodes.v[s->cur_ix];
    bool can_coal = allow_dyn_add && coal_key != 0 && !s->coalesce_broken &&
                    s->cur_ix != 0 && cur->children.len == 0 &&
                    cur->bookmark_refs == 0 && cur->id != s->saved_id &&
                    cur->single_dyn_add && cur->coalesce_key == coal_key &&
                    cur->add_slot == slot;
    if (can_coal) {
        expect_eq(res, cur->id);
        memcpy(cur->v, s->doc.v, sizeof(cur->v));
        cur->mem_bytes += 16;
        history_fuzz_ref_prune(s);
        return;
    }

    struct history_fuzz_ref_node rn = {
        .id = res,
        .parent = s->cur_ix,
        .active_child = SIZE_MAX,
        .mem_bytes = bytes,
        .coalesce_key = coal_key,
        .single_dyn_add = allow_dyn_add,
        .add_slot = slot,
        .alive = true,
    };
    memcpy(rn.v, s->doc.v, sizeof(rn.v));
    size_t new_ix = s->nodes.len;
    arr_push(&s->nodes, rn);
    cur = &s->nodes.v[s->cur_ix];
    arr_push(&cur->children, new_ix);
    cur->active_child = new_ix;
    s->cur_ix = new_ix;
    s->coalesce_broken = false;
    history_fuzz_ref_prune(s);
}

static void history_fuzz_op_push(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    if (s->tx.depth > 0 && s->tx.op_len >= array_len(s->tx.ops)) return;
    history_fuzz_push_common(fz, s, 0, false);
}

static void history_fuzz_op_coalesce(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    if (s->tx.depth > 0 && s->tx.op_len >= array_len(s->tx.ops)) return;
    if (test_fuzz_chance(fz, 1, 5)) {
        hist_coalesce_break(s->hist);
        s->coalesce_broken = true;
    }
    uint64_t key = test_fuzz_range(fz, 1, 3);
    history_fuzz_push_common(fz, s, key, true);
}

static void history_fuzz_op_tx_begin(struct test_fuzz *, struct history_fuzz_state *s)
{
    if (s->tx.depth >= 4) return;
    if (s->tx.depth == 0) {
        memcpy(s->tx.saved_v, s->doc.v, sizeof(s->doc.v));
        s->tx.op_len = 0;
    }
    s->tx.depth++;
    hist_tx_begin(s->hist, str_lit("Tx"));
}

static void history_fuzz_op_tx_end(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    if (s->tx.depth == 0) return;
    uint64_t key = test_fuzz_chance(fz, 1, 2) ? 0 : test_fuzz_range(fz, 1, 3);
    hist_id res = hist_tx_end(s->hist, key);
    s->tx.depth--;
    if (s->tx.depth > 0) {
        expect_eq(res, s->nodes.v[s->cur_ix].id);
        return;
    }
    if (s->tx.op_len == 0) {
        expect_eq(res, s->nodes.v[s->cur_ix].id);
        return;
    }

    size_t total = 0;
    for (size_t i = 0; i < s->tx.op_len; ++i) total += s->tx.ops[i].bytes;

    struct history_fuzz_ref_node rn = {
        .id = res,
        .parent = s->cur_ix,
        .active_child = SIZE_MAX,
        .mem_bytes = total,
        .coalesce_key = key,
        .single_dyn_add = (s->tx.op_len == 1 && s->tx.ops[0].is_dyn_add),
        .add_slot = s->tx.ops[0].slot,
        .alive = true,
    };
    memcpy(rn.v, s->doc.v, sizeof(rn.v));
    size_t new_ix = s->nodes.len;
    arr_push(&s->nodes, rn);
    struct history_fuzz_ref_node *cur = &s->nodes.v[s->cur_ix];
    arr_push(&cur->children, new_ix);
    cur->active_child = new_ix;
    s->cur_ix = new_ix;
    s->coalesce_broken = false;
    s->tx.op_len = 0;
    history_fuzz_ref_prune(s);
}

static void history_fuzz_op_tx_abort(struct test_fuzz *, struct history_fuzz_state *s)
{
    if (s->tx.depth == 0) return;
    hist_tx_abort(s->hist, &s->doc);
    s->tx.depth = 0;
    s->tx.op_len = 0;
    expect_mem_eq(s->doc.v, s->tx.saved_v, sizeof(s->doc.v));
}

static void history_fuzz_op_undo(struct test_fuzz *, struct history_fuzz_state *s)
{
    bool ok = hist_undo(s->hist, &s->doc);
    bool exp = (s->tx.depth == 0) && (s->cur_ix != 0);
    expect_eq(ok, exp);
    if (ok) {
        size_t p = s->nodes.v[s->cur_ix].parent;
        s->nodes.v[p].active_child = s->cur_ix;
        s->cur_ix = p;
    }
}

static void history_fuzz_op_redo(struct test_fuzz *, struct history_fuzz_state *s)
{
    bool ok = hist_redo(s->hist, &s->doc);
    bool exp = (s->tx.depth == 0) && (s->nodes.v[s->cur_ix].active_child != SIZE_MAX);
    expect_eq(ok, exp);
    if (ok) s->cur_ix = s->nodes.v[s->cur_ix].active_child;
}

static void history_fuzz_jump_to_ix(struct history_fuzz_state *s, size_t target_ix)
{
    size_t a = s->cur_ix;
    size_t b = target_ix;
    locus_cleanup(arr_cleanup) arr(size_t) path_a = {0};
    locus_cleanup(arr_cleanup) arr(size_t) path_b = {0};
    while (a != SIZE_MAX) { arr_push(&path_a, a); a = s->nodes.v[a].parent; }
    while (b != SIZE_MAX) { arr_push(&path_b, b); b = s->nodes.v[b].parent; }

    while (path_a.len > 0 && path_b.len > 0 &&
           path_a.v[path_a.len - 1] == path_b.v[path_b.len - 1])
    {
        path_a.len--;
        path_b.len--;
    }

    for (size_t i = 0; i < path_a.len; ++i) {
        size_t c = path_a.v[i];
        s->nodes.v[s->nodes.v[c].parent].active_child = c;
    }
    for (size_t i = path_b.len; i-- > 0; ) {
        size_t c = path_b.v[i];
        s->nodes.v[s->nodes.v[c].parent].active_child = c;
    }
    s->cur_ix = target_ix;
}

static void history_fuzz_op_jump(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    if (s->nodes.len == 0) return;
    size_t pick_ix = test_fuzz_index(fz, s->nodes.len);
    const struct history_fuzz_ref_node *rn = &s->nodes.v[pick_ix];
    bool ok = hist_jump(s->hist, &s->doc, rn->id);
    bool exp = (s->tx.depth == 0) && rn->alive;
    expect_eq(ok, exp);
    if (ok) history_fuzz_jump_to_ix(s, pick_ix);
}

static const char *const history_fuzz_bm_names[] = {
    "a",
    "é€😀_checkpoint",
    "long_bookmark_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa_é€",
    "d",
};

static void history_fuzz_op_bookmark_set(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    const char *name = history_fuzz_bm_names[test_fuzz_index(fz, array_len(history_fuzz_bm_names))];
    size_t pick_ix = test_fuzz_index(fz, s->nodes.len);
    hist_id target_id = s->nodes.v[pick_ix].id;

    bool ok = hist_bookmark_set(s->hist, target_id, make_str_cstr(name));
    expect_eq(ok, s->nodes.v[pick_ix].alive);
    if (!ok) return;

    for (size_t i = 0; i < s->bms.len; ++i) {
        if (strcmp(s->bms.v[i].name, name) == 0) {
            size_t old_ix = history_fuzz_find_node(s, s->bms.v[i].node_id);
            s->nodes.v[old_ix].bookmark_refs--;
            s->bms.v[i].node_id = target_id;
            s->nodes.v[pick_ix].bookmark_refs++;
            return;
        }
    }

    struct history_fuzz_ref_bm bm = { .node_id = target_id };
    snprintf(bm.name, sizeof(bm.name), "%s", name);
    arr_push(&s->bms, bm);
    s->nodes.v[pick_ix].bookmark_refs++;
}

static void history_fuzz_op_bookmark_del(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    const char *name = history_fuzz_bm_names[test_fuzz_index(fz, array_len(history_fuzz_bm_names))];
    bool ok = hist_bookmark_del(s->hist, make_str_cstr(name));

    for (size_t i = 0; i < s->bms.len; ++i) {
        if (strcmp(s->bms.v[i].name, name) == 0) {
            expect(ok);
            size_t ix = history_fuzz_find_node(s, s->bms.v[i].node_id);
            s->nodes.v[ix].bookmark_refs--;
            arr_erase(&s->bms, i);
            return;
        }
    }
    expect(!ok);
}

static void history_fuzz_op_bookmark_jump(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    const char *name = history_fuzz_bm_names[test_fuzz_index(fz, array_len(history_fuzz_bm_names))];
    bool ok = hist_bookmark_jump(s->hist, &s->doc, make_str_cstr(name));

    for (size_t i = 0; i < s->bms.len; ++i) {
        if (strcmp(s->bms.v[i].name, name) == 0) {
            expect_eq(ok, (bool) (s->tx.depth == 0));
            if (ok) {
                size_t ix = history_fuzz_find_node(s, s->bms.v[i].node_id);
                history_fuzz_jump_to_ix(s, ix);
            }
            return;
        }
    }
    expect(!ok);
}

static void history_fuzz_op_save(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    if (test_fuzz_chance(fz, 1, 3)) {
        hist_clear_saved(s->hist);
        s->saved_id = hist_id_nil;
    }
    else {
        hist_mark_saved(s->hist);
        s->saved_id = s->nodes.v[s->cur_ix].id;
    }
}

static void history_fuzz_op_budget(struct test_fuzz *fz, struct history_fuzz_state *s)
{
    size_t max_b = test_fuzz_chance(fz, 1, 5) ? 1 :
                   (test_fuzz_chance(fz, 1, 3) ? SIZE_MAX :
                   (size_t) test_fuzz_range(fz, 128, 640));
    s->max_bytes = max_b;
    hist_set_max_bytes(s->hist, max_b);
    history_fuzz_ref_prune(s);
}

static void history_fuzz_op_clear(struct test_fuzz *, struct history_fuzz_state *s)
{
    hist_clear(s->hist, str_lit("Cleared"));
    expect_eq(s->doc.freed_cmds, s->doc.alloc_cmds);

    for (size_t i = 0; i < s->nodes.len; ++i)
        arr_free(&s->nodes.v[i].children);
    arr_clear(&s->nodes);
    arr_clear(&s->bms);

    struct history_fuzz_ref_node rn = {
        .id = hist_root(s->hist),
        .parent = SIZE_MAX,
        .active_child = SIZE_MAX,
        .alive = true,
    };
    memcpy(rn.v, s->doc.v, sizeof(rn.v));
    arr_push(&s->nodes, rn);
    s->cur_ix = 0;
    s->saved_id = hist_id_nil;
    s->coalesce_broken = false;
    s->tx.depth = 0;
    s->tx.op_len = 0;
}

static void history_fuzz_op_fail_jump(struct test_fuzz *fz, struct history_fuzz_state *)
{
    struct history_doc doc = {0};
    locus_cleanup(history_cleanup_tree) struct hist_tree *t =
            hist_alloc((struct hist_opts) {0});
    require_not_null(t);

    struct history_cmd *c1 = history_make_cmd(&doc, history_cmd_add, 0, 10, 16);
    struct history_cmd *c2 = history_make_cmd(&doc, history_cmd_add, 0, 20, 16);
    struct history_cmd *c3 = history_make_cmd(&doc, history_cmd_add, 0, 40, 16);
    struct history_cmd *c4 = history_make_cmd(&doc, history_cmd_add, 0, 80, 16);
    (void) hist_push(t, &doc, &history_ops_fixed, c1, (struct hist_push_opts) { .mem_bytes = 16 });
    hist_id n2 = hist_push(t, &doc, &history_ops_fixed, c2, (struct hist_push_opts) { .mem_bytes = 16 });
    expect(hist_jump(t, &doc, hist_root(t)));
    (void) hist_push(t, &doc, &history_ops_fixed, c3, (struct hist_push_opts) { .mem_bytes = 16 });
    hist_id n4 = hist_push(t, &doc, &history_ops_fixed, c4, (struct hist_push_opts) { .mem_bytes = 16 });

    if (test_fuzz_bool(fz)) {
        // Multi-step upward fail_revert: n4 reverts, n3 fails, rolling back to n4.
        c3->fail_revert = true;
        expect(!hist_jump(t, &doc, n2));
        expect_eq(hist_current(t), n4);
        expect_eq(doc.v[0], 120ULL);
        c3->fail_revert = false;
    }
    else {
        // Multi-step downward fail_apply: n4->root->n1 succeeds, n2 fails, rolling back to n4.
        c2->fail_apply = true;
        expect(!hist_jump(t, &doc, n2));
        expect_eq(hist_current(t), n4);
        expect_eq(doc.v[0], 120ULL);
        c2->fail_apply = false;
    }

    expect(hist_validate(t));
}

static void t_history_fuzz(void)
{
    static const test_fuzz_op_t(struct history_fuzz_state) ops[] = {
        { 5, "push",          history_fuzz_op_push },
        { 4, "coalesce",      history_fuzz_op_coalesce },
        { 2, "tx_begin",      history_fuzz_op_tx_begin },
        { 2, "tx_end",        history_fuzz_op_tx_end },
        { 1, "tx_abort",      history_fuzz_op_tx_abort },
        { 3, "undo",          history_fuzz_op_undo },
        { 3, "redo",          history_fuzz_op_redo },
        { 3, "jump",          history_fuzz_op_jump },
        { 2, "bookmark_set",  history_fuzz_op_bookmark_set },
        { 1, "bookmark_del",  history_fuzz_op_bookmark_del },
        { 2, "bookmark_jump", history_fuzz_op_bookmark_jump },
        { 1, "save",          history_fuzz_op_save },
        { 1, "budget",        history_fuzz_op_budget },
        { 1, "clear",         history_fuzz_op_clear },
        { 1, "fail_jump",     history_fuzz_op_fail_jump },
    };

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        size_t init_max = test_fuzz_chance(&fz, 1, 2) ? 320 : hist_default_max_bytes;
        struct history_fuzz_state s = {
            .hist = hist_alloc((struct hist_opts) { .max_bytes = init_max }),
            .max_bytes = init_max,
        };
        require_not_null(s.hist);

        arr_push(&s.nodes, ((struct history_fuzz_ref_node) {
            .id = hist_root(s.hist),
            .parent = SIZE_MAX,
            .active_child = SIZE_MAX,
            .alive = true,
        }));

        test_fuzz_steps(&fz, &s, ops, 24, 96, history_fuzz_check_invariants);

        if (s.tx.depth > 0) hist_tx_abort(s.hist, &s.doc);
        hist_free(s.hist);
        expect_eq(s.doc.freed_cmds, s.doc.alloc_cmds);

        for (size_t i = 0; i < s.nodes.len; ++i)
            arr_free(&s.nodes.v[i].children);
        arr_free(&s.nodes);
        arr_free(&s.bms);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case history_tests[] = {
    test_case(history_lifecycle_and_push),
    test_case(history_coalesce_and_guards),
    test_case(history_transactions),
    test_case(history_branching_and_jump),
    test_case(history_dirty_and_bookmarks),
    test_case(history_pruning),
    test_fuzz_case(history_fuzz),
};
