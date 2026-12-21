/* cfg_ui.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lifecycle & copy
// -----------------------------------------------------------------------------

static void assets_filter_sec_cfg_free(struct assets_filter_sec_cfg *sec)
{
    if (!sec) return;
    strbuf_free(&sec->search);
    strbuf_arr_free(&sec->active);
    *sec = (struct assets_filter_sec_cfg) {0};
}

static void assets_filter_sec_cfg_copy(
        struct assets_filter_sec_cfg *dst, const struct assets_filter_sec_cfg *src)
{
    if (dst == src) return;
    assets_filter_sec_cfg_free(dst);
    dst->open = src->open;
    dst->list_h = src->list_h;
    dst->fav_only = src->fav_only;
    dst->selected_only = src->selected_only;
    dst->relevant_only = src->relevant_only;
    strbuf_set(&dst->search, strbuf_str(&src->search));
    strbuf_arr_copy(&dst->active, &src->active);
}

void assets_ui_cfg_free(struct assets_ui_cfg *ui)
{
    if (!ui) return;
    strbuf_free(&ui->search);
    assets_filter_sec_cfg_free(&ui->tags);
    assets_filter_sec_cfg_free(&ui->packs);
    *ui = (struct assets_ui_cfg) {0};
}

static void assets_ui_profile_free(struct assets_ui_profile *p)
{
    if (!p) return;
    strbuf_free(&p->context);
    assets_ui_cfg_free(&p->ui);
    *p = (struct assets_ui_profile) {0};
}

void assets_ui_cfg_copy(struct assets_ui_cfg *dst, const struct assets_ui_cfg *src)
{
    assert(dst && src);
    if (dst == src) return;
    assets_ui_cfg_free(dst);
    dst->kind = src->kind;
    dst->favorites_only = src->favorites_only;
    dst->colorable_only = src->colorable_only;
    dst->wide_tiles = src->wide_tiles;
    dst->fuzzy_threshold = src->fuzzy_threshold;
    strbuf_set(&dst->search, strbuf_str(&src->search));
    assets_filter_sec_cfg_copy(&dst->tags, &src->tags);
    assets_filter_sec_cfg_copy(&dst->packs, &src->packs);
}


// -----------------------------------------------------------------------------
// reader
// -----------------------------------------------------------------------------

static bool assets_cfg_read_ui_sec_key(
        struct reader *in, struct str key, struct assets_filter_sec_cfg *sec, bool ci)
{
    if (str_eq(key, str_lit("open")))
        return reader_bool(in, &sec->open) && reader_close(in);
    if (str_eq(key, str_lit("fav_only")))
        return reader_bool(in, &sec->fav_only) && reader_close(in);
    if (str_eq(key, str_lit("selected_only")))
        return reader_bool(in, &sec->selected_only) && reader_close(in);
    if (str_eq(key, str_lit("relevant_only")))
        return reader_bool(in, &sec->relevant_only) && reader_close(in);
    if (str_eq(key, str_lit("search")))
        return reader_str(in, &sec->search) && reader_close(in);
    if (str_eq(key, str_lit("active")))
        return assets_cfg_read_str_list(in, &sec->active, ci);

    if (str_eq(key, str_lit("height"))) {
        int64_t h = 0;
        if (!reader_i64(in, &h) || !reader_close(in)) return false;
        if (h < 0 || h > INT32_MAX) {
            reader_errf(in, "invalid ui section height %ld", h);
            return false;
        }
        sec->list_h = (unit) h;
        return true;
    }

    return reader_skip_rest(in) && reader_close(in);
}

static bool assets_cfg_read_ui_sec(
        struct reader *in, struct assets_filter_sec_cfg *sec, bool ci)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!assets_cfg_read_ui_sec_key(in, key, sec, ci)) return false;
    }
    return reader_ok(in) && reader_close(in);
}

static bool assets_cfg_read_ui_key(
        struct reader *in, struct str key, struct assets_ui_cfg *ui)
{
    if (str_eq(key, str_lit("kind")))
        return assets_cfg_read_kind(in, "ui", &ui->kind);
    if (str_eq(key, str_lit("favorites_only")))
        return reader_bool(in, &ui->favorites_only) && reader_close(in);
    if (str_eq(key, str_lit("colorable_only")))
        return reader_bool(in, &ui->colorable_only) && reader_close(in);
    if (str_eq(key, str_lit("wide_tiles")))
        return reader_bool(in, &ui->wide_tiles) && reader_close(in);
    if (str_eq(key, str_lit("fuzzy"))) {
        double v = 0.0;
        if (!reader_f64(in, &v) || !reader_close(in)) return false;
        if (!isfinite(v) || v < (double) assets_fuzzy_min || v > 1.0) {
            reader_errf(in, "invalid ui fuzzy threshold %.3f", v);
            return false;
        }
        ui->fuzzy_threshold = (float) v;
        return true;
    }
    if (str_eq(key, str_lit("search")))
        return reader_str(in, &ui->search) && reader_close(in);
    if (str_eq(key, str_lit("tags")))
        return assets_cfg_read_ui_sec(in, &ui->tags, true);
    if (str_eq(key, str_lit("packs")))
        return assets_cfg_read_ui_sec(in, &ui->packs, false);

    return reader_skip_rest(in) && reader_close(in);
}

static bool assets_cfg_read_ui(struct reader *in, struct assets_ui_cfg *ui)
{
    assets_ui_cfg_free(ui);

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (!assets_cfg_read_ui_key(in, key, ui)) return false;
    }
    return reader_ok(in) && reader_close(in);
}

static bool assets_cfg_read_ui_profile(struct reader *in, struct assets_cfg *cfg)
{
    if (!reader_more(in)) {
        reader_err(in, "expected context string in (profile ...)");
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf ctx = {0};
    if (!reader_str(in, &ctx)) return false;
    if (strbuf_empty(&ctx) || str_has_char(strbuf_str(&ctx), '\0')) {
        reader_err(in, "invalid empty context in (profile ...)");
        return false;
    }

    locus_cleanup(assets_ui_cfg_free) struct assets_ui_cfg ui = {0};
    if (!assets_cfg_read_ui(in, &ui)) return false;

    assets_cfg_set_ui_for(cfg, strbuf_str(&ctx), &ui);
    return true;
}

static bool assets_cfg_read_ui_profiles(struct reader *in, struct assets_cfg *cfg)
{
    for (size_t i = 0; i < cfg->ui_profiles.len; ++i)
        assets_ui_profile_free(&cfg->ui_profiles.v[i]);
    arr_clear(&cfg->ui_profiles);

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("profile"))) {
            if (!assets_cfg_read_ui_profile(in, cfg)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}


// -----------------------------------------------------------------------------
// writer
// -----------------------------------------------------------------------------

static bool assets_filter_sec_cfg_is_default(const struct assets_filter_sec_cfg *sec)
{
    return !sec->open && sec->list_h == 0
        && !sec->fav_only && !sec->selected_only && !sec->relevant_only
        && strbuf_empty(&sec->search)
        && sec->active.len == 0;
}

static bool assets_ui_fuzzy_is_default(float v)
{
    return !f32_is_pos(v) || fabsf(v - assets_fuzzy_default) <= 1e-4f;
}

static bool assets_ui_cfg_is_default(const struct assets_ui_cfg *ui)
{
    return ui->kind == asset_kind_nil
        && !ui->favorites_only && !ui->colorable_only && !ui->wide_tiles
        && assets_ui_fuzzy_is_default(ui->fuzzy_threshold)
        && strbuf_empty(&ui->search)
        && assets_filter_sec_cfg_is_default(&ui->tags)
        && assets_filter_sec_cfg_is_default(&ui->packs);
}

static void assets_cfg_write_ui_sec(
        struct writer *w, const char *name, const struct assets_filter_sec_cfg *sec)
{
    if (assets_filter_sec_cfg_is_default(sec)) return;

    writer_open_nl(w);
    writer_sym_cstr(w, name);
    if (sec->open) writer_field_bool(w, "open", true);
    if (sec->list_h > 0) writer_field_i64(w, "height", sec->list_h);
    if (sec->fav_only) writer_field_bool(w, "fav_only", true);
    if (sec->selected_only) writer_field_bool(w, "selected_only", true);
    if (sec->relevant_only) writer_field_bool(w, "relevant_only", true);
    if (!strbuf_empty(&sec->search)) writer_field_str(w, "search", strbuf_str(&sec->search));
    assets_cfg_write_str_list(w, "active", &sec->active);
    writer_close_nl(w);
}

static void assets_cfg_write_ui_fields(
        struct writer *w, const struct assets_ui_cfg *ui)
{
    if (ui->kind != asset_kind_nil)
        writer_field_sym(w, "kind", asset_kind_str(ui->kind));
    if (ui->favorites_only) writer_field_bool(w, "favorites_only", true);
    if (ui->colorable_only) writer_field_bool(w, "colorable_only", true);
    if (ui->wide_tiles) writer_field_bool(w, "wide_tiles", true);
    if (!assets_ui_fuzzy_is_default(ui->fuzzy_threshold))
        writer_field_f64(w, "fuzzy", (double) ui->fuzzy_threshold);
    if (!strbuf_empty(&ui->search)) writer_field_str(w, "search", strbuf_str(&ui->search));
    assets_cfg_write_ui_sec(w, "tags", &ui->tags);
    assets_cfg_write_ui_sec(w, "packs", &ui->packs);
}

static void assets_cfg_write_ui(struct writer *w, const struct assets_ui_cfg *ui)
{
    if (assets_ui_cfg_is_default(ui)) return;

    writer_open_nl(w);
    writer_sym_cstr(w, "ui");
    assets_cfg_write_ui_fields(w, ui);
    writer_close_nl(w);
}

static void assets_cfg_write_ui_profiles(
        struct writer *w, const struct assets_cfg *cfg)
{
    if (!cfg->ui_profiles.len) return;

    writer_open_nl(w);
    writer_sym_cstr(w, "ui-profiles");
    for (size_t i = 0; i < cfg->ui_profiles.len; ++i) {
        const struct assets_ui_profile *p = &cfg->ui_profiles.v[i];
        writer_open_nl(w);
        writer_sym_cstr(w, "profile");
        writer_str(w, strbuf_str(&p->context));
        assets_cfg_write_ui_fields(w, &p->ui);
        writer_close_nl(w);
    }
    writer_close_nl(w);
}
