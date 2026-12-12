/* query.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// query token parser
// -----------------------------------------------------------------------------

enum query_tok_kind : uint8_t
{
    qtok_plain = 0,
    qtok_tag,
    qtok_pack,
};

struct query_tok
{
    enum query_tok_kind kind;
    bool neg;
    struct str val;
};

typedef arr(struct query_tok) query_tok_arr;
typedef arr(uint32_t) query_u32_arr;

struct query_hit
{
    uint32_t ix;
    uint32_t score;
};

struct query_sort_ctx
{
    const struct assets_catalog *cat;
    enum assets_sort sort;
};

static bool query_next_ws_tok(struct str *it, struct str *tok)
{
    *it = str_trim_left(*it);
    if (!it->len) { *tok = str_nil(); return false; }

    size_t n = 0;
    while (n < it->len && !str_is_space(it->str[n])) n++;
    *tok = str_head(*it, n);
    *it = str_drop_head(*it, n);
    return true;
}

static void query_parse_tokens(struct str text, query_tok_arr *out)
{
    struct str it = text, raw = {0};
    while (query_next_ws_tok(&it, &raw)) {
        bool neg = false;
        if (raw.len > 1U && raw.str[0] == '-') {
            neg = true;
            raw = str_drop_head(raw, 1U);
        }
        else if (raw.len == 1U && raw.str[0] == '-') {
            continue;
        }

        enum query_tok_kind kind = qtok_plain;
        if (raw.str[0] == '#') {
            kind = qtok_tag;
            raw = str_drop_head(raw, 1U);
        }
        else if (raw.str[0] == '@') {
            kind = qtok_pack;
            raw = str_drop_head(raw, 1U);
        }

        if (!raw.len) continue;
        arr_push(out, (struct query_tok) { .kind = kind, .neg = neg, .val = raw });
    }
}


// -----------------------------------------------------------------------------
// matching & scoring
// -----------------------------------------------------------------------------

static const struct assets_user_tag_cfg *query_user_tags(
        const struct assets_cfg *cfg, asset_id id)
{
    if (!cfg || !cfg->user_tags.len || id == asset_id_nil) return nullptr;
    struct htable_ret r = htable_get(&cfg->user_tag_map, id);
    if (!r.ok) return nullptr;
    return &cfg->user_tags.v[r.value - 1U];
}

static uint32_t query_score_tags(
        const struct assets_catalog *cat, const struct assets_entry_rec *e,
        const struct assets_user_tag_cfg *utags, struct str needle)
{
    uint32_t best = 0;
    for (uint32_t k = 0; k < e->tag_len; ++k) {
        struct str t = assets_catalog_str(cat, cat->tags[cat->asset_tags[e->tag_off + k]]);
        if (str_eq_ci(t, needle)) return 1200U;
        if (str_contains_ci(t, needle)) best = 800U;
    }

    if (!utags) return best;
    for (size_t k = 0; k < utags->tags.len; ++k) {
        struct str t = strbuf_str(&utags->tags.v[k]);
        if (str_eq_ci(t, needle)) return 1200U;
        if (str_contains_ci(t, needle)) best = 800U;
    }
    return best;
}

static uint32_t query_score_pack(
        const struct assets_catalog *cat, const struct assets_pack_rec *p, struct str needle)
{
    struct str fields[3] = {
        assets_catalog_str(cat, p->pack_id),
        assets_catalog_str(cat, p->name),
        assets_catalog_str(cat, p->author),
    };
    uint32_t best = 0;
    for (size_t i = 0; i < array_len(fields); ++i) {
        if (str_eq_ci(fields[i], needle)) return 600U;
        if (str_contains_ci(fields[i], needle)) best = 400U;
    }
    return best;
}

static uint32_t query_score_plain(
        const struct assets_catalog *cat, const struct assets_entry_rec *e,
        const struct assets_pack_rec *p, const struct assets_user_tag_cfg *utags,
        struct str needle)
{
    struct str name = assets_catalog_str(cat, e->name);
    uint32_t primary = 0;
    if (str_eq_ci(name, needle)) primary = 10000U;
    else if (assets_str_starts_with_ci(name, needle)) primary = 5000U;
    else if (str_contains_ci(name, needle)) primary = 2500U;

    uint32_t tag_score = query_score_tags(cat, e, utags, needle);
    uint32_t pack_score = query_score_pack(cat, p, needle);
    if (pack_score > 400U) pack_score = 400U;
    uint32_t rel_score = str_contains_ci(assets_catalog_str(cat, e->rel_path), needle) ? 200U : 0U;

    primary = locus_max(primary, tag_score);
    primary = locus_max(primary, pack_score);
    primary = locus_max(primary, rel_score);
    if (!primary) return 0U;

    uint32_t tie = (tag_score ? 10U : 0U) + (pack_score ? 5U : 0U) + (rel_score ? 1U : 0U);
    return primary + tie;
}

static uint32_t query_score_token(
        const struct assets_catalog *cat, const struct assets_entry_rec *e,
        const struct assets_pack_rec *p, const struct assets_user_tag_cfg *utags,
        const struct query_tok *tok)
{
    switch (tok->kind)
    {
    case qtok_tag:   { return query_score_tags(cat, e, utags, tok->val); }
    case qtok_pack:  { return query_score_pack(cat, p, tok->val); }
    case qtok_plain: { return query_score_plain(cat, e, p, utags, tok->val); }
    default:         { assert(false); }
    }
}

static bool query_eval_entry(
        const struct assets_catalog *cat, const struct assets_cfg *cfg,
        const struct assets_query_opts *opts, uint32_t filter_pack_ix,
        const struct query_tok *toks, size_t tok_len,
        uint32_t entry_ix, uint32_t *score_out)
{
    const struct assets_entry_rec *e = &cat->entries[entry_ix];
    if (cat->pack_disabled.len > e->pack_ix && cat->pack_disabled.v[e->pack_ix])
        return false;
    if (opts->kind != asset_kind_nil && e->kind != opts->kind) return false;
    if (filter_pack_ix != UINT32_MAX && e->pack_ix != filter_pack_ix) return false;
    if (opts->colorable_only && !(e->flags & asset_flag_colorable)) return false;
    if (opts->favorites_only && (!cfg || !hset_test(cfg->favorites, e->id))) return false;

    if (!tok_len) { *score_out = 1U; return true; }

    const struct assets_pack_rec *p = &cat->packs[e->pack_ix];
    const struct assets_user_tag_cfg *utags = query_user_tags(cfg, e->id);
    uint32_t total = 0;

    for (size_t i = 0; i < tok_len; ++i) {
        uint32_t s = query_score_token(cat, e, p, utags, &toks[i]);
        if (toks[i].neg) {
            if (s > 0U) return false;
        }
        else {
            if (s == 0U) return false;
            total += s;
        }
    }

    *score_out = total ? total : 1U;
    return true;
}


// -----------------------------------------------------------------------------
// sorting & candidate collection
// -----------------------------------------------------------------------------

static int query_u32_cmp(const void *a_raw, const void *b_raw)
{
    uint32_t a = *(const uint32_t *) a_raw;
    uint32_t b = *(const uint32_t *) b_raw;
    return (a > b) - (a < b);
}

static int query_hit_cmp(const void *a_raw, const void *b_raw, void *ctx_raw)
{
    const struct query_hit *a = a_raw;
    const struct query_hit *b = b_raw;
    const struct query_sort_ctx *ctx = ctx_raw;
    const struct assets_catalog *cat = ctx->cat;
    const struct assets_entry_rec *ea = &cat->entries[a->ix];
    const struct assets_entry_rec *eb = &cat->entries[b->ix];

    if (ctx->sort == assets_sort_relevance && a->score != b->score)
        return (a->score < b->score) ? 1 : -1;

    if (ctx->sort == assets_sort_pack) {
        struct str pa = assets_catalog_str(cat, cat->packs[ea->pack_ix].name);
        struct str pb = assets_catalog_str(cat, cat->packs[eb->pack_ix].name);
        int pc = str_cmp_ci(pa, pb);
        if (pc != 0) return pc;
    }

    int nc = str_cmp_ci(assets_catalog_str(cat, ea->name), assets_catalog_str(cat, eb->name));
    if (nc != 0) return nc;

    int uc = str_cmp_ci(assets_catalog_str(cat, ea->uri), assets_catalog_str(cat, eb->uri));
    if (uc != 0) return uc;
    return (a->ix > b->ix) - (a->ix < b->ix);
}

static uint32_t query_count_active(const struct assets_catalog *cat)
{
    uint32_t total = 0;
    uint32_t pack_sum = 0;
    for (uint32_t i = 0; i < cat->packs_len; ++i) {
        uint32_t c = cat->packs[i].entry_count;
        pack_sum += c;
        if (cat->pack_disabled.len <= i || !cat->pack_disabled.v[i])
            total += c;
    }
    if (pack_sum == cat->entries_len) return total;

    total = 0;
    for (uint32_t i = 0; i < cat->entries_len; ++i) {
        uint32_t pix = cat->entries[i].pack_ix;
        if (cat->pack_disabled.len <= pix || !cat->pack_disabled.v[pix])
            total++;
    }
    return total;
}

static void query_collect_tag_candidates(
        const struct assets_catalog *cat, const struct assets_cfg *cfg,
        struct str tag, query_u32_arr *cand)
{
    uint32_t tag_ix = assets_catalog_find_tag(cat, tag);
    if (tag_ix != UINT32_MAX) {
        struct assets_range r = cat->tag_ranges.v[tag_ix];
        arr_append(cand, &cat->tag_postings.v[r.off], r.len);
    }

    if (!cfg || !cfg->user_tags.len) return;

    size_t prev_len = cand->len;
    for (size_t i = 0; i < cfg->user_tags.len; ++i) {
        const struct assets_user_tag_cfg *u = &cfg->user_tags.v[i];
        bool has = false;
        for (size_t k = 0; k < u->tags.len; ++k) {
            if (str_eq_ci(strbuf_str(&u->tags.v[k]), tag)) { has = true; break; }
        }
        if (!has) continue;
        const struct assets_entry_rec *rec = assets_catalog_find(cat, u->id);
        if (rec) arr_push(cand, (uint32_t) (rec - cat->entries));
    }

    if (cand->len > prev_len) {
        arr_sort(cand, query_u32_cmp);
        arr_unique(cand, query_u32_cmp);
    }
}


// -----------------------------------------------------------------------------
// public query API
// -----------------------------------------------------------------------------

void assets_query_res_free(struct assets_query_res *res)
{
    if (!res) return;
    arr_free(&res->indices);
    arr_free(&res->ids);
    htable_free(&res->id_to_pos);
    *res = (struct assets_query_res) {0};
}

void assets_catalog_query(
        const struct assets_catalog *cat,
        const struct assets_cfg *cfg,
        struct assets_query_opts opts,
        struct assets_query_res *out)
{
    assert(out);
    arr_clear(&out->indices);
    arr_clear(&out->ids);
    htable_clear(&out->id_to_pos);
    out->total_active = 0;

    if (!cat || !cat->entries_len) return;
    out->total_active = query_count_active(cat);

    uint32_t filter_pack_ix = UINT32_MAX;
    if (!str_empty(opts.pack_id)) {
        filter_pack_ix = assets_catalog_find_pack(cat, opts.pack_id);
        if (filter_pack_ix == UINT32_MAX) return;
        if (cat->pack_disabled.len > filter_pack_ix && cat->pack_disabled.v[filter_pack_ix])
            return;
    }

    locus_cleanup(arr_cleanup) query_tok_arr toks = {0};
    query_parse_tokens(opts.text, &toks);

    locus_cleanup(arr_cleanup) arr(struct query_hit) hits = {0};
    if (!str_empty(opts.tag)) {
        locus_cleanup(arr_cleanup) query_u32_arr cand = {0};
        query_collect_tag_candidates(cat, cfg, opts.tag, &cand);
        for (size_t i = 0; i < cand.len; ++i) {
            uint32_t score = 0;
            if (query_eval_entry(
                    cat, cfg, &opts, filter_pack_ix, toks.v, toks.len, cand.v[i], &score))
                arr_push(&hits, (struct query_hit) { .ix = cand.v[i], .score = score });
        }
    }
    else {
        for (uint32_t i = 0; i < cat->entries_len; ++i) {
            uint32_t score = 0;
            if (query_eval_entry(
                    cat, cfg, &opts, filter_pack_ix, toks.v, toks.len, i, &score))
                arr_push(&hits, (struct query_hit) { .ix = i, .score = score });
        }
    }

    struct query_sort_ctx sctx = { .cat = cat, .sort = opts.sort };
    arr_sort_r(&hits, query_hit_cmp, &sctx);

    if (!hits.len) return;
    arr_reserve(&out->indices, hits.len);
    arr_reserve(&out->ids, hits.len);
    htable_reserve(&out->id_to_pos, hits.len);

    for (size_t i = 0; i < hits.len; ++i) {
        uint32_t ix = hits.v[i].ix;
        asset_id id = cat->entries[ix].id;
        arr_push(&out->indices, ix);
        arr_push(&out->ids, id);
        (void) htable_put(&out->id_to_pos, id, (uint64_t) i + 1U);
    }
}

size_t assets_db_result_count(const struct assets_query_res *res)
{
    return res ? res->indices.len : 0U;
}

asset_id assets_db_result_id(const struct assets_query_res *res, size_t pos)
{
    if (!res || pos >= res->ids.len) return asset_id_nil;
    return res->ids.v[pos];
}

size_t assets_db_result_pos(const struct assets_query_res *res, asset_id id)
{
    if (!res || id == asset_id_nil) return SIZE_MAX;
    struct htable_ret r = htable_get(&res->id_to_pos, id);
    return r.ok ? (size_t) (r.value - 1U) : SIZE_MAX;
}
