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
    uint64_t mask;
};

typedef arr(struct query_tok) query_tok_arr;
typedef arr(uint32_t) query_u32_arr;

struct query_hit
{
    uint32_t ix;
    uint32_t score;
};

typedef arr(struct query_hit) query_hit_arr;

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
        arr_push(out, (struct query_tok) {
            .kind = kind,
            .neg = neg,
            .val = raw,
            .mask = str_alnum_mask_ci(raw),
        });
    }
}


// -----------------------------------------------------------------------------
// matching & scoring
// -----------------------------------------------------------------------------

static const struct assets_user_tag_cfg *query_user_tags(
        const struct assets_cfg *cfg, asset_id id)
{
    if (!cfg || !cfg->user_tags.list.len || id == asset_id_nil) return nullptr;
    struct htable_ret r = htable_get(&cfg->user_tags.map, id);
    if (!r.ok) return nullptr;
    return &cfg->user_tags.list.v[r.value - 1U];
}

static uint32_t query_score_tag_one(struct str tag, struct str needle, uint32_t best)
{
    if (str_eq_ci(tag, needle)) return 1200U;
    return str_contains_ci(tag, needle) ? locus_max(best, 800U) : best;
}

static uint32_t query_score_tags(
        const struct assets_catalog *cat, const struct assets_entry_rec *e,
        const struct assets_user_tag_cfg *utags, struct str needle)
{
    uint32_t best = 0;
    for (uint32_t k = 0; k < e->tags.len && best < 1200U; ++k)
        best = query_score_tag_one(assets_catalog_entry_tag(cat, e, k), needle, best);

    if (!utags || best >= 1200U) return best;
    for (size_t k = 0; k < utags->tags.len && best < 1200U; ++k)
        best = query_score_tag_one(strbuf_str(&utags->tags.v[k]), needle, best);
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

static float query_fuzzy_threshold(float raw)
{
    return locus_bound(f32_pos_or(raw, assets_fuzzy_default), assets_fuzzy_min, 1.0f);
}

static bool query_next_word(struct str *it, struct str *word)
{
    size_t i = 0;
    while (i < it->len && !str_is_alnum(it->str[i])) i++;
    *it = str_drop_head(*it, i);
    if (!it->len) { *word = str_nil(); return false; }

    size_t n = 0;
    while (n < it->len && str_is_alnum(it->str[n])) n++;
    *word = str_head(*it, n);
    *it = str_drop_head(*it, n);
    return true;
}

// Word-level bounded OSA similarity in [threshold, 1.0] (0 when below threshold).
// Converts threshold T into an edit budget `max_dist = floor((1 - T) * max_len)`
// and rejects candidates early via length difference and 36-bit character mask
// popcount before calling str_osa_dist_ci().
// See algos/search.html (Length & 36-Bit Mask Prefilters).
static float query_word_osa_sim(
        struct str text, struct str needle, uint64_t q_mask, float threshold)
{
    if (threshold >= 1.0f || !needle.len || !text.len) return 0.0f;

    float best = 0.0f;
    struct str it = text, word = {0};
    while (query_next_word(&it, &word)) {
        size_t max_len = locus_max(word.len, needle.len);
        size_t max_dist = (size_t) floorf((1.0f - threshold) * (float) max_len + 1e-5f);
        if (!max_dist) continue;

        size_t diff = (word.len > needle.len) ? (word.len - needle.len) : (needle.len - word.len);
        if (diff > max_dist) continue;
        if (u64_pop(q_mask & ~str_alnum_mask_ci(word)) > max_dist) continue;

        size_t d = str_osa_dist_ci(needle, word, max_dist);
        if (d > max_dist) continue;

        float sim = 1.0f - (float) d / (float) max_len;
        if (sim >= threshold && sim > best) best = sim;
    }
    return best;
}

static float query_best_tag_osa_sim(
        const struct assets_catalog *cat, const struct assets_entry_rec *e,
        const struct assets_user_tag_cfg *utags,
        const struct query_tok *tok, float threshold)
{
    float best = 0.0f;
    for (uint32_t k = 0; k < e->tags.len; ++k) {
        float s = query_word_osa_sim(
                assets_catalog_entry_tag(cat, e, k), tok->val, tok->mask, threshold);
        if (s > best) best = s;
    }
    if (!utags) return best;
    for (size_t k = 0; k < utags->tags.len; ++k) {
        float s = query_word_osa_sim(
                strbuf_str(&utags->tags.v[k]), tok->val, tok->mask, threshold);
        if (s > best) best = s;
    }
    return best;
}

static uint32_t query_score_fuzzy(
        const struct assets_catalog *cat, const struct assets_entry_rec *e,
        const struct assets_pack_rec *p, const struct assets_user_tag_cfg *utags,
        const struct query_tok *tok, float threshold)
{
    if (threshold >= 1.0f) return 0U;

    uint32_t best = 0U;
    float name_sim = query_word_osa_sim(
            assets_catalog_str(cat, e->name), tok->val, tok->mask, threshold);
    if (name_sim > 0.0f)
        best = 100U + (uint32_t) lroundf(name_sim * 90.0f);

    float tag_sim = query_best_tag_osa_sim(cat, e, utags, tok, threshold);
    if (tag_sim > 0.0f)
        best = locus_max(best, 40U + (uint32_t) lroundf(tag_sim * 50.0f));

    struct str pfields[3] = {
        assets_catalog_str(cat, p->pack_id),
        assets_catalog_str(cat, p->name),
        assets_catalog_str(cat, p->author),
    };
    float pack_sim = 0.0f;
    for (size_t i = 0; i < array_len(pfields); ++i) {
        float s = query_word_osa_sim(pfields[i], tok->val, tok->mask, threshold);
        if (s > pack_sim) pack_sim = s;
    }
    if (pack_sim > 0.0f)
        best = locus_max(best, 10U + (uint32_t) lroundf(pack_sim * 25.0f));

    return best;
}

static uint32_t query_score_plain(
        const struct assets_catalog *cat, const struct assets_entry_rec *e,
        const struct assets_pack_rec *p, const struct assets_user_tag_cfg *utags,
        const struct query_tok *tok, float threshold)
{
    struct str needle = tok->val;
    struct str name = assets_catalog_str(cat, e->name);
    uint32_t primary = 0;
    if (str_eq_ci(name, needle)) primary = 10000U;
    else if (str_starts_with_ci(name, needle)) primary = 5000U;
    else if (str_contains_ci(name, needle)) primary = 2500U;

    uint32_t tag_score = query_score_tags(cat, e, utags, needle);
    uint32_t pack_score = query_score_pack(cat, p, needle);
    if (pack_score > 400U) pack_score = 400U;
    uint32_t rel_score = str_contains_ci(assets_catalog_str(cat, e->rel_path), needle) ? 200U : 0U;

    primary = locus_max(primary, tag_score);
    primary = locus_max(primary, pack_score);
    primary = locus_max(primary, rel_score);
    if (!primary) return query_score_fuzzy(cat, e, p, utags, tok, threshold);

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
    case qtok_plain: { return query_score_plain(cat, e, p, utags, tok, 1.0f); }
    default:         { assert(false); }
    }
}

// Evaluates hard filters (-exclude, #tag, @pack as strict AND, never fuzzed)
// and positive plain tokens as OR with coverage-dominant relevance scoring
// (`plain_matched * 20000 + plain_sum`), so matching more query words always
// outranks matching fewer even when fuzzy matches are involved.
// See algos/search.html (Multi-Word OR & Coverage-Dominant Relevance Ranking).
static bool query_eval_entry(
        const struct assets_catalog *cat, const struct assets_cfg *cfg,
        const struct assets_query_opts *opts, const struct bits *pack_mask,
        const struct query_tok *toks, size_t tok_len,
        uint32_t entry_ix, uint32_t *score_out)
{
    const struct assets_entry_rec *e = &cat->entries.v[entry_ix];
    if (assets_catalog_pack_disabled(cat, e->pack_ix)) return false;
    if (!opts->include_wall_ends && (e->flags & asset_flag_wall_end)) return false;
    if (opts->kind != asset_kind_nil && e->kind != opts->kind) return false;
    if (opts->kind_mask && !(opts->kind_mask & asset_kind_bit(e->kind))) return false;
    if (pack_mask && !bits_test(pack_mask, e->pack_ix)) return false;
    if (opts->colorable_only && !(e->flags & asset_flag_colorable)) return false;
    if (opts->favorites_only && (!cfg || !hset_test(cfg->fav.set, e->id))) return false;

    if (!tok_len) { *score_out = 1U; return true; }

    const struct assets_pack_rec *p = &cat->packs.v[e->pack_ix];
    const struct assets_user_tag_cfg *utags = query_user_tags(cfg, e->id);
    float threshold = query_fuzzy_threshold(opts->fuzzy_threshold);
    uint32_t total = 0;
    uint32_t plain_total = 0;
    uint32_t plain_matched = 0;
    uint32_t plain_sum = 0;

    for (size_t i = 0; i < tok_len; ++i) {
        if (toks[i].neg) {
            if (query_score_token(cat, e, p, utags, &toks[i]) > 0U) return false;
            continue;
        }
        if (toks[i].kind != qtok_plain) {
            uint32_t s = query_score_token(cat, e, p, utags, &toks[i]);
            if (!s) return false;
            total = u32_saturate_add(total, s);
            continue;
        }

        plain_total++;
        uint32_t s = query_score_plain(cat, e, p, utags, &toks[i], threshold);
        if (s > 0U) {
            plain_matched++;
            plain_sum = u32_saturate_add(plain_sum, s);
        }
    }

    if (plain_total > 0U) {
        if (!plain_matched) return false;
        total = u32_saturate_add(total, (uint64_t) plain_matched * 20000ULL);
        total = u32_saturate_add(total, plain_sum);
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
    const struct assets_entry_rec *ea = &cat->entries.v[a->ix];
    const struct assets_entry_rec *eb = &cat->entries.v[b->ix];

    if (ctx->sort == assets_sort_relevance && a->score != b->score)
        return (a->score < b->score) ? 1 : -1;

    if (ctx->sort == assets_sort_pack) {
        struct str pa = assets_catalog_str(cat, cat->packs.v[ea->pack_ix].name);
        struct str pb = assets_catalog_str(cat, cat->packs.v[eb->pack_ix].name);
        int pc = str_cmp_ci(pa, pb);
        if (pc != 0) return pc;
    }

    int nc = str_cmp_ci(assets_catalog_str(cat, ea->name), assets_catalog_str(cat, eb->name));
    if (nc != 0) return nc;

    int uc = str_cmp_ci(assets_catalog_str(cat, ea->uri), assets_catalog_str(cat, eb->uri));
    if (uc != 0) return uc;
    return (a->ix > b->ix) - (a->ix < b->ix);
}

static uint32_t query_count_active(const struct assets_catalog *cat, bool include_wall_ends)
{
    uint32_t active = 0;
    for (uint32_t i = 0; i < cat->entries.len; ++i) {
        const struct assets_entry_rec *e = &cat->entries.v[i];
        if (assets_catalog_pack_disabled(cat, e->pack_ix)) continue;
        if (!include_wall_ends && (e->flags & asset_flag_wall_end)) continue;
        active++;
    }
    return active;
}

static bool query_collect_tag_candidates(
        const struct assets_catalog *cat, const struct assets_cfg *cfg,
        struct str tag, query_u32_arr *cand)
{
    uint32_t tag_ix = assets_catalog_find_tag(cat, tag);
    if (tag_ix != UINT32_MAX) {
        struct assets_range r = cat->tag_idx.ranges.v[tag_ix];
        if (r.len) arr_append(cand, &cat->tag_idx.postings.v[r.off], r.len);
    }

    if (!cfg || !cfg->user_tags.list.len) return false;

    size_t prev_len = cand->len;
    for (size_t i = 0; i < cfg->user_tags.list.len; ++i) {
        const struct assets_user_tag_cfg *u = &cfg->user_tags.list.v[i];
        if (strbuf_arr_find(&u->tags, tag, true) == SIZE_MAX) continue;
        const struct assets_entry_rec *rec = assets_catalog_find(cat, u->id);
        if (rec) arr_push(cand, (uint32_t) (rec - cat->entries.v));
    }
    return cand->len > prev_len;
}

static bool query_collect_union_tags(
        const struct assets_catalog *cat, const struct assets_cfg *cfg,
        const struct assets_query_opts *opts, query_u32_arr *cand)
{
    size_t n_tags = 0;
    bool user_added = false;

    if (!str_empty(opts->tag)) {
        user_added |= query_collect_tag_candidates(cat, cfg, opts->tag, cand);
        n_tags++;
    }
    for (size_t i = 0; i < opts->tags_len; ++i) {
        if (str_empty(opts->tags[i])) continue;
        user_added |= query_collect_tag_candidates(cat, cfg, opts->tags[i], cand);
        n_tags++;
    }

    if (cand->len > 1U && (n_tags > 1U || user_added)) {
        arr_sort(cand, query_u32_cmp);
        arr_unique(cand, query_u32_cmp);
    }
    return n_tags > 0U;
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

static bool query_add_pack_bit(
        const struct assets_catalog *cat, struct str pack_id, struct bits *mask)
{
    if (str_empty(pack_id)) return false;
    if (cat->pack_idx.has_dups) {
        for (uint32_t i = 0; i < cat->packs.len; ++i) {
            if (str_eq(assets_catalog_str(cat, cat->packs.v[i].pack_id), pack_id)
             && !assets_catalog_pack_disabled(cat, i))
                bits_set(mask, i);
        }
        return true;
    }
    uint32_t pix = assets_catalog_find_pack(cat, pack_id);
    if (pix != UINT32_MAX && !assets_catalog_pack_disabled(cat, pix))
        bits_set(mask, pix);
    return true;
}

static bool query_build_pack_mask(
        const struct assets_catalog *cat, const struct assets_query_opts *opts,
        struct bits *mask, bool *empty_out)
{
    *empty_out = false;
    if (!cat->packs.len) {
        bool has = !str_empty(opts->pack_id);
        for (size_t i = 0; !has && i < opts->packs_len; ++i)
            has = !str_empty(opts->packs[i]);
        *empty_out = has;
        return false;
    }

    bits_grow(mask, cat->packs.len);
    bool has_filter = query_add_pack_bit(cat, opts->pack_id, mask);
    for (size_t i = 0; i < opts->packs_len; ++i)
        has_filter |= query_add_pack_bit(cat, opts->packs[i], mask);

    if (!has_filter) return false;
    if (bits_count(mask) == 0) *empty_out = true;
    return true;
}

static void query_collect_hits(
        const struct assets_catalog *cat, const struct assets_cfg *cfg,
        const struct assets_query_opts *opts, const struct bits *pack_mask,
        const struct query_tok *toks, size_t tok_len, query_hit_arr *hits)
{
    locus_cleanup(arr_cleanup) query_u32_arr cand = {0};
    bool has_tag = query_collect_union_tags(cat, cfg, opts, &cand);

    size_t n = has_tag ? cand.len : cat->entries.len;
    for (size_t i = 0; i < n; ++i) {
        uint32_t ix = has_tag ? cand.v[i] : (uint32_t) i;
        uint32_t score = 0;
        if (query_eval_entry(cat, cfg, opts, pack_mask, toks, tok_len, ix, &score))
            arr_push(hits, (struct query_hit) { .ix = ix, .score = score });
    }
}

static bool query_run_pipeline(
        const struct assets_catalog *cat, const struct assets_cfg *cfg,
        const struct assets_query_opts *opts, query_hit_arr *hits)
{
    assert(!opts->packs_len || opts->packs);
    assert(!opts->tags_len || opts->tags);
    if (!cat || !cat->entries.len) return false;

    locus_cleanup(bits_free) struct bits pack_mask = {0};
    bool pack_empty = false;
    bool has_pack = query_build_pack_mask(cat, opts, &pack_mask, &pack_empty);
    if (pack_empty) return false;

    locus_cleanup(arr_cleanup) query_tok_arr toks = {0};
    query_parse_tokens(opts->text, &toks);
    query_collect_hits(cat, cfg, opts, has_pack ? &pack_mask : nullptr, toks.v, toks.len, hits);
    return hits->len > 0U;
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
    out->total_active = (cat && cat->entries.len)
        ? query_count_active(cat, opts.include_wall_ends) : 0U;

    locus_cleanup(arr_cleanup) query_hit_arr hits = {0};
    if (!query_run_pipeline(cat, cfg, &opts, &hits)) return;

    struct query_sort_ctx sctx = { .cat = cat, .sort = opts.sort };
    arr_sort_r(&hits, query_hit_cmp, &sctx);

    arr_reserve(&out->indices, hits.len);
    arr_reserve(&out->ids, hits.len);
    htable_reserve(&out->id_to_pos, hits.len);

    for (size_t i = 0; i < hits.len; ++i) {
        uint32_t ix = hits.v[i].ix;
        asset_id id = cat->entries.v[ix].id;
        arr_push(&out->indices, ix);
        arr_push(&out->ids, id);
        (void) htable_put(&out->id_to_pos, id, (uint64_t) i + 1U);
    }
}

void assets_catalog_matching_packs(
        const struct assets_catalog *cat,
        const struct assets_cfg *cfg,
        struct assets_query_opts opts,
        strbuf_arr *out)
{
    assert(out);
    strbuf_arr_clear(out);

    locus_cleanup(arr_cleanup) query_hit_arr hits = {0};
    if (!query_run_pipeline(cat, cfg, &opts, &hits) || !cat->packs.len) return;

    locus_cleanup(bits_free) struct bits seen = {0};
    bits_grow(&seen, cat->packs.len);
    for (size_t i = 0; i < hits.len; ++i)
        bits_set(&seen, cat->entries.v[hits.v[i].ix].pack_ix);

    for (size_t ix = bits_next(&seen, 0); ix < cat->packs.len; ix = bits_next(&seen, ix + 1U)) {
        struct str pid = assets_catalog_str(cat, cat->packs.v[ix].pack_id);
        if (cat->pack_idx.has_dups) (void) strbuf_arr_push_unique(out, pid, false);
        else arr_push(out, strbuf_from(pid));
    }
}

void assets_catalog_matching_tags(
        const struct assets_catalog *cat,
        const struct assets_cfg *cfg,
        struct assets_query_opts opts,
        strbuf_arr *out)
{
    assert(out);
    strbuf_arr_clear(out);

    locus_cleanup(arr_cleanup) query_hit_arr hits = {0};
    if (!query_run_pipeline(cat, cfg, &opts, &hits)) return;

    locus_cleanup(bits_free) struct bits seen = {0};
    if (cat->tags.len) bits_grow(&seen, cat->tags.len);
    locus_cleanup(arr_cleanup) str_arr extra = {0};

    for (size_t i = 0; i < hits.len; ++i) {
        const struct assets_entry_rec *e = &cat->entries.v[hits.v[i].ix];
        for (uint32_t k = 0; k < e->tags.len; ++k)
            bits_set(&seen, cat->asset_tags.v[e->tags.off + k]);

        const struct assets_user_tag_cfg *utags = query_user_tags(cfg, e->id);
        if (!utags) continue;
        for (size_t k = 0; k < utags->tags.len; ++k) {
            struct str t = strbuf_str(&utags->tags.v[k]);
            uint32_t cix = assets_catalog_find_tag(cat, t);
            if (cix != UINT32_MAX) bits_set(&seen, cix);
            else if (!str_empty(t)) (void) str_arr_push_unique(&extra, t, true);
        }
    }

    if (cat->tags.len) {
        for (size_t ix = bits_next(&seen, 0); ix < cat->tags.len; ix = bits_next(&seen, ix + 1U))
            arr_push(out, strbuf_from(assets_catalog_str(cat, cat->tags.v[ix])));
    }
    for (size_t i = 0; i < extra.len; ++i)
        arr_push(out, strbuf_from(extra.v[i]));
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
