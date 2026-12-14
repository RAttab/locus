/* doc_cfg.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared validation & layer template helpers
// -----------------------------------------------------------------------------

static bool map_valid_name(struct str name)
{
    return name.len > 0 && name.len <= map_name_max && !str_has_char(name, '\0');
}

static bool map_valid_height(double shadow_h)
{
    return !isnan(shadow_h) && shadow_h >= 0.0;
}

static uint8_t map_claim_slot(uint32_t *used_slots, uint8_t slot)
{
    if (!slot) return 0;
    uint32_t bit = 1U << slot;
    if (*used_slots & bit) return 0;
    *used_slots |= bit;
    return slot;
}

static struct map_layer_def map_layer_def_copy(
        const struct map_layer_def *src, uint8_t slot)
{
    return (struct map_layer_def) {
        .name = strbuf_clone(&src->name),
        .shadow_h = src->shadow_h,
        .slot = slot,
        .visible = src->visible,
        .locked = src->locked,
        .printable = src->printable,
    };
}


// -----------------------------------------------------------------------------
// layer template lifecycle & defaults
// -----------------------------------------------------------------------------

void map_layer_def_free(struct map_layer_def *def)
{
    if (!def) return;
    strbuf_free(&def->name);
    *def = (struct map_layer_def) {0};
}

void map_layer_def_arr_free(map_layer_def_arr *arr)
{
    if (!arr) return;
    for (size_t i = 0; i < arr->len; ++i)
        map_layer_def_free(&arr->v[i]);
    arr_free(arr);
}

void map_layer_def_arr_copy(
        map_layer_def_arr *dst, const map_layer_def_arr *src)
{
    assert(dst && src);
    if (dst == src) return;

    map_layer_def_arr_free(dst);
    arr_reserve(dst, src->len);
    for (size_t i = 0; i < src->len; ++i)
        arr_push(dst, map_layer_def_copy(&src->v[i], src->v[i].slot));
}

void map_layer_cfg_default(map_layer_def_arr *out)
{
    assert(out);
    map_layer_def_arr_free(out);

    static const struct
    {
        struct str name;
        double shadow_h;
        uint8_t slot;
        bool printable;
    } defaults[] = {
        { str_lit("Underfloor"), 0.0,      1,  true  },
        { str_lit("Floor"),      0.0,      2,  true  },
        { str_lit("Ground"),     0.0,      3,  true  },
        { str_lit("Low Props"),  0.5,      4,  true  },
        { str_lit("Mid Props"),  1.0,      5,  true  },
        { str_lit("Tall Props"), 2.5,      6,  true  },
        { str_lit("Walls"),      INFINITY, 7,  true  },
        { str_lit("Canopy"),     3.5,      8,  true  },
        { str_lit("Labels"),     0.0,      9,  true  },
        { str_lit("GM Notes"),   0.0,      10, false },
    };

    arr_reserve(out, array_len(defaults));
    for (size_t i = 0; i < array_len(defaults); ++i) {
        arr_push(out, ((struct map_layer_def) {
            .name = strbuf_from(defaults[i].name),
            .shadow_h = defaults[i].shadow_h,
            .slot = defaults[i].slot,
            .visible = true,
            .locked = false,
            .printable = defaults[i].printable,
        }));
    }
}


// -----------------------------------------------------------------------------
// config path & validation helpers
// -----------------------------------------------------------------------------

bool map_config_path(struct strbuf *out)
{
    assert(out);
    strbuf_clear(out);

    struct str home = path_home();
    if (str_empty(home)) return false;

    path_join(out, home, str_lit(".locus/locus.cfg"));
    return true;
}

static bool map_cfg_resolve_path(struct str *path_io, struct strbuf *resolved)
{
    if (str_is_nil(*path_io)) {
        if (!map_config_path(resolved)) return false;
        *path_io = strbuf_str(resolved);
    }
    if (!path_is_valid(*path_io)) {
        err("invalid config path");
        return false;
    }
    return true;
}


// -----------------------------------------------------------------------------
// (default-layers ...) codec
// -----------------------------------------------------------------------------

static bool map_cfg_read_shadow_h(struct reader *in, double *out_h)
{
    if (reader_peek(in) == token_symbol) {
        struct str sym = {0};
        if (!reader_sym(in, &sym)) return false;
        if (!str_eq_ci(sym, str_lit("inf"))) {
            reader_errf(in, "invalid shadow-h symbol '%.*s'", str_fmt_n(sym, 64));
            return false;
        }
        *out_h = INFINITY;
        return reader_close(in);
    }

    double val = 0.0;
    if (!reader_f64(in, &val) || !reader_close(in)) return false;
    if (!map_valid_height(val)) {
        reader_errf(in, "shadow-h out of range: %g", val);
        return false;
    }

    *out_h = val;
    return true;
}

static bool map_cfg_read_layer(
        struct reader *in, struct map_layer_def *out, uint32_t *used_slots)
{
    *out = (struct map_layer_def) { .visible = true, .printable = true };
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("name"))) {
            struct str s = {0};
            if (!reader_str_view(in, &s, &scratch) || !reader_close(in)) return false;
            if (!s.len || str_has_char(s, '\0')) {
                reader_err(in, "invalid layer name");
                return false;
            }
            strbuf_set(&out->name, str_utf8_trunc(s, map_name_max));
        }
        else if (str_eq(key, str_lit("shadow-h"))) {
            if (!map_cfg_read_shadow_h(in, &out->shadow_h)) return false;
        }
        else if (str_eq(key, str_lit("slot"))) {
            uint64_t slot = 0;
            if (!reader_u64(in, &slot) || !reader_close(in)) return false;
            if (slot > map_layer_slots) {
                reader_errf(in, "layer slot out of range: %lu", slot);
                return false;
            }
            out->slot = (uint8_t) slot;
        }
        else if (str_eq(key, str_lit("visible"))) {
            if (!reader_bool(in, &out->visible) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("locked"))) {
            if (!reader_bool(in, &out->locked) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("printable"))) {
            if (!reader_bool(in, &out->printable) || !reader_close(in)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (strbuf_empty(&out->name)) {
        reader_err(in, "layer missing non-empty name");
        return false;
    }

    out->slot = map_claim_slot(used_slots, out->slot);
    return true;
}

static bool map_cfg_read_layers_form(
        struct reader *in, map_layer_def_arr *out)
{
    map_layer_def_arr_free(out);
    uint32_t used_slots = 0;
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("layer"))) {
            if (out->len >= map_max_layers) {
                reader_errf(in, "too many default layers (max %zu)", map_max_layers);
                return false;
            }
            locus_cleanup(map_layer_def_free) struct map_layer_def def = {0};
            if (!map_cfg_read_layer(in, &def, &used_slots)) return false;
            arr_push(out, def);
            def = (struct map_layer_def) {0};
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (!out->len) {
        reader_err(in, "default-layers form has no layers");
        return false;
    }
    return true;
}

static bool map_cfg_load_reader(struct reader *in, map_layer_def_arr *out)
{
    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr parsed = {0};
    bool found = false;
    struct str form = {0};

    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("default-layers"))) {
            if (!map_cfg_read_layers_form(in, &parsed)) return false;
            found = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    if (!found) {
        map_layer_cfg_default(out);
        return true;
    }

    map_layer_def_arr_free(out);
    *out = parsed;
    parsed = (map_layer_def_arr) {0};
    return true;
}

bool map_layer_cfg_load_mem(
        map_layer_def_arr *out, struct str name, struct str src)
{
    assert(out);
    if (!src.len) {
        map_layer_cfg_default(out);
        return true;
    }
    assert(src.str);

    locus_cleanup(strbuf_free) struct strbuf name_buf = {0};
    if (name.len) strbuf_set(&name_buf, name);

    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read_mem(
            &cfg, name_buf.len ? strbuf_cstr(&name_buf) : "<mem>", src.str, src.len);
    if (!in || !map_cfg_load_reader(in, out)) {
        map_layer_cfg_default(out);
        return false;
    }
    return true;
}

bool map_layer_cfg_load(map_layer_def_arr *out, struct str path)
{
    assert(out);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!map_cfg_resolve_path(&path, &resolved)) {
        map_layer_cfg_default(out);
        return false;
    }

    bool exists = false;
    if (!file_stat_regular(path, &exists)) {
        map_layer_cfg_default(out);
        return false;
    }
    if (!exists) {
        map_layer_cfg_default(out);
        return true;
    }

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, strbuf_cstr(&cpath));
    if (!in || !map_cfg_load_reader(in, out)) {
        map_layer_cfg_default(out);
        return false;
    }
    return true;
}

static bool map_cfg_validate_defs(const map_layer_def_arr *defs)
{
    if (!defs->len || defs->len > map_max_layers) {
        errf("invalid default-layers count: %zu", defs->len);
        return false;
    }

    uint32_t used_slots = 0;
    for (size_t i = 0; i < defs->len; ++i) {
        const struct map_layer_def *d = &defs->v[i];
        if (!map_valid_name(strbuf_str(&d->name))) {
            errf("invalid layer name at index %zu", i);
            return false;
        }
        if (!map_valid_height(d->shadow_h)) {
            errf("invalid shadow-h at index %zu: %g", i, d->shadow_h);
            return false;
        }
        if (d->slot > map_layer_slots) {
            errf("invalid slot at index %zu: %u", i, d->slot);
            return false;
        }
        if (d->slot > 0 && !map_claim_slot(&used_slots, d->slot)) {
            errf("duplicate slot %u in default layers", d->slot);
            return false;
        }
    }
    return true;
}

bool map_layer_cfg_save_mem(const map_layer_def_arr *defs, struct strbuf *out)
{
    assert(defs && out);
    strbuf_clear(out);
    if (!map_cfg_validate_defs(defs)) return false;

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = config_write_mem(&cfg, out);
    if (!w) return false;

    writer_open_form(w, "default-layers");
    for (size_t i = 0; i < defs->len; ++i) {
        const struct map_layer_def *d = &defs->v[i];
        writer_open_nl(w);
        writer_sym_cstr(w, "layer");
        writer_field_str(w, "name", strbuf_str(&d->name));

        if (isinf(d->shadow_h) && d->shadow_h > 0.0)
            writer_field_sym(w, "shadow-h", str_lit("inf"));
        else
            writer_field_f64(w, "shadow-h", d->shadow_h);

        writer_field_u64(w, "slot", d->slot);
        writer_field_bool(w, "visible", d->visible);
        writer_field_bool(w, "locked", d->locked);
        writer_field_bool(w, "printable", d->printable);
        writer_close(w);
    }
    writer_close(w);
    return config_commit(&cfg);
}

bool map_layer_cfg_save(const map_layer_def_arr *defs, struct str path)
{
    assert(defs);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!map_cfg_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form_buf = {0};
    if (!map_layer_cfg_save_mem(defs, &form_buf)) return false;

    return config_splice_form(path, str_lit("default-layers"), strbuf_str(&form_buf));
}
