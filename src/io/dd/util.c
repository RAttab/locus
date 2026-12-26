/* util.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// standard Dungeondraft layer definitions
// -----------------------------------------------------------------------------

struct io_dd_std_layer
{
    int64_t z;
    const char *key;
    const char *name;
};

static const struct io_dd_std_layer io_dd_std_layers[] = {
    { -400, "-400", "Below Ground" },
    { -100, "-100", "Below Water" },
    {  100,  "100", "User Layer 1" },
    {  200,  "200", "User Layer 2" },
    {  300,  "300", "User Layer 3" },
    {  400,  "400", "User Layer 4" },
    {  700,  "700", "Above Walls" },
    {  900,  "900", "Above Roofs" },
};

static double io_dd_layer_shadow_h(int64_t z)
{
    if (z <= 100)  return 0.0;
    if (z <= 200)  return 1.0;
    if (z < 400)   return 2.0;
    if (z == 500)  return INFINITY;
    if (z < 700)   return 3.0;
    if (z >= 900)  return 0.0;
    return 4.0;
}

static int64_t io_dd_export_layer_z(const struct map_level *lvl, map_id layer_id)
{
    size_t ix = map_layer_index(lvl, layer_id);
    if (ix >= lvl->layers.len) return 100;

    size_t wall_ix = SIZE_MAX;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].shadow_h >= 2.5) wall_ix = i;
    }

    const struct map_layer *l = &lvl->layers.v[ix];
    double h = l->shadow_h;
    if (isinf(h)) return 500;
    if (h <= 0.0) {
        if (wall_ix != SIZE_MAX && ix > wall_ix) return 900;
        if (ix == 0 && lvl->layers.len > 1 && lvl->layers.v[1].shadow_h <= 0.0)
            return -400;
        return -100;
    }
    if (h <= 0.75) return 100;
    if (h <= 1.5)  return 200;
    if (h < 3.0)   return 300;
    if (h <= 3.25) return 400;
    return 700;
}


// -----------------------------------------------------------------------------
// ARGB hex colors ("aarrggbb" / "rrggbb")
// -----------------------------------------------------------------------------

// Empirically calibrated multiplier translating DD's sRGB additive Light2D
// energy into Locus's linear HDR lightmap (paired with smooth radial falloff).
constexpr float io_dd_light_intensity_scale = 1.6f;

static double io_dd_light_gain(struct rgba c)
{
    uint8_t cmax = locus_max(c.r, locus_max(c.g, c.b));
    double boost = 1.0;
    if (cmax > 0 && cmax < 255) {
        double srgb_pk = (double) cmax / 255.0;
        double lin_pk = (double) srgb_u8_to_linear(cmax);
        if (lin_pk > 1e-4)
            boost = locus_min(srgb_pk / lin_pk, 2.0);
    }
    return (double) io_dd_light_intensity_scale * boost;
}

static bool io_dd_parse_argb(struct str s, struct rgba *out)
{
    assert(out);
    s = str_trim(s);
    if ((s.len != 6 && s.len != 8) || s.str[0] == '#') return false;

    struct rgba c = {0};
    if (!rgba_parse_hex(s, &c)) return false;
    *out = (s.len == 8) ? make_rgba(c.g, c.b, c.a, c.r) : c;
    return true;
}

static struct rgba io_dd_get_argb(
        const struct json_doc *doc, json_node_t obj, struct str key, struct rgba def)
{
    struct str s = {0};
    struct rgba c = def;
    if (json_get_str(doc, obj, key, &s) && io_dd_parse_argb(s, &c))
        return c;
    return def;
}

static void io_dd_fmt_hex_byte(uint8_t v, char out[2])
{
    static constexpr char hex[] = "0123456789abcdef";
    out[0] = hex[v >> 4];
    out[1] = hex[v & 0xF];
}

static void io_dd_w_argb(struct json_writer *w, const char *key, struct rgba c)
{
    char buf[8] = {0};
    io_dd_fmt_hex_byte(c.a, buf + 0);
    io_dd_fmt_hex_byte(c.r, buf + 2);
    io_dd_fmt_hex_byte(c.g, buf + 4);
    io_dd_fmt_hex_byte(c.b, buf + 6);
    json_w_field_str(w, key, make_str(buf, sizeof(buf)));
}


// -----------------------------------------------------------------------------
// Godot Vector2 & PoolVector2Array
// -----------------------------------------------------------------------------

static bool io_dd_parse_vec2(struct str s, struct pt *out)
{
    assert(out);
    s = str_trim(s);
    if (!str_starts_with(s, str_lit("Vector2(")) || !str_ends_with(s, str_lit(")")))
        return false;

    struct str inner = str_slice(s, 8, s.len - 1);
    struct str_split cut = str_cut_char(inner, ',');
    if (!cut.ok) return false;

    double x = 0.0, y = 0.0;
    if (!str_parse_f64(str_trim(cut.head), &x) ||
        !str_parse_f64(str_trim(cut.tail), &y))
        return false;
    if (!f64_all_finite(x, y)) return false;

    *out = make_pt(x, y);
    return true;
}

static bool io_dd_parse_vec2_arr(struct str s, pt_arr *out)
{
    assert(out);
    arr_clear(out);
    s = str_trim(s);
    if (!str_starts_with(s, str_lit("PoolVector2Array(")) ||
        !str_ends_with(s, str_lit(")")))
        return false;

    struct str it = str_trim(str_slice(s, 17, s.len - 1));
    if (str_empty(it)) return true;

    bool have_x = false;
    double x = 0.0;
    while (it.len > 0) {
        struct str_split cut = str_cut_char(it, ',');
        struct str tok = str_trim(cut.ok ? cut.head : it);
        double v = 0.0;
        if (!str_parse_f64(tok, &v) || !isfinite(v)) {
            arr_clear(out);
            return false;
        }
        if (!have_x) {
            x = v;
            have_x = true;
        }
        else {
            arr_push(out, make_pt(x, v));
            have_x = false;
        }
        if (!cut.ok) break;
        it = str_trim(cut.tail);
        if (str_empty(it)) break;
    }
    if (have_x) {
        arr_clear(out);
        return false;
    }
    return true;
}

static void io_dd_push_f64(struct strbuf *out, double v)
{
    assert(isfinite(v));
    if (v == 0.0) v = 0.0;
    (void) strbuf_f64(out, v);
}

static void io_dd_w_vec2(struct json_writer *w, const char *key, struct pt p)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_append(&buf, str_lit("Vector2( "));
    io_dd_push_f64(&buf, p.x);
    strbuf_append(&buf, str_lit(", "));
    io_dd_push_f64(&buf, p.y);
    strbuf_append(&buf, str_lit(" )"));
    json_w_field_str(w, key, strbuf_str(&buf));
}

static void io_dd_w_vec2_arr(
        struct json_writer *w, const char *key, const struct pt *pts, size_t len)
{
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    strbuf_append(&buf, str_lit("PoolVector2Array( "));
    for (size_t i = 0; i < len; ++i) {
        if (i > 0) strbuf_append(&buf, str_lit(", "));
        io_dd_push_f64(&buf, pts[i].x);
        strbuf_append(&buf, str_lit(", "));
        io_dd_push_f64(&buf, pts[i].y);
    }
    if (len > 0) strbuf_push(&buf, ' ');
    strbuf_push(&buf, ')');
    json_w_field_str(w, key, strbuf_str(&buf));
}


// -----------------------------------------------------------------------------
// asset URI conversion (res:// <-> dd:<pack_id>/<rel>)
// -----------------------------------------------------------------------------

static bool io_dd_uri_has_ctrl(struct str s)
{
    for (size_t i = 0; i < s.len; ++i) {
        if ((uint8_t) s.str[i] < 0x20U) return true;
    }
    return false;
}

static void io_dd_import_uri(
        struct str raw, const struct io_asset_resolver *opt_res,
        struct map_asset_ref *out)
{
    raw = str_trim(raw);
    if (str_empty(raw) || io_dd_uri_has_ctrl(raw)) {
        map_asset_ref_clear(out);
        return;
    }

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    struct io_dd_asset_match match = { .uri = &buf };

    if (str_starts_with(raw, str_lit("res://packs/"))) {
        struct str rest = str_drop_head(raw, 12);
        struct str_split cut = str_cut_char(rest, '/');
        if (cut.ok && !str_empty(cut.head) && !str_empty(cut.tail)) {
            if (opt_res && opt_res->resolve_dd &&
                opt_res->resolve_dd(opt_res->ctx, cut.head, cut.tail, &match) &&
                !strbuf_empty(&buf))
            {
                map_asset_ref_set(out, strbuf_str(&buf), match.w, match.h);
                return;
            }
            strbuf_set(&buf, str_lit("dd:"));
            strbuf_append(&buf, cut.head);
            strbuf_push(&buf, '/');
            strbuf_append(&buf, cut.tail);
            map_asset_ref_set(out, strbuf_str(&buf), 0, 0);
            return;
        }
    }

    if (str_starts_with(raw, str_lit("res://textures/"))) {
        struct str rel = str_drop_head(raw, 6);
        if (opt_res && opt_res->resolve_dd &&
            opt_res->resolve_dd(opt_res->ctx, str_nil(), rel, &match) &&
            !strbuf_empty(&buf))
        {
            map_asset_ref_set(out, strbuf_str(&buf), match.w, match.h);
            return;
        }
    }

    map_asset_ref_set(out, raw, 0, 0);
}

struct io_dd_uri_out
{
    struct strbuf uri;
    struct strbuf pack_id;
    bool lossy;
};

static void io_dd_uri_out_free(struct io_dd_uri_out *u)
{
    if (!u) return;
    strbuf_free(&u->uri);
    strbuf_free(&u->pack_id);
    *u = (struct io_dd_uri_out) {0};
}

static void io_dd_export_uri(struct str uri, struct io_dd_uri_out *out)
{
    strbuf_clear(&out->uri);
    strbuf_clear(&out->pack_id);
    out->lossy = false;
    if (str_empty(uri)) return;

    if (str_starts_with(uri, str_lit("dd:"))) {
        struct str rest = str_drop_head(uri, 3);
        struct str_split cut = str_cut_char(rest, '/');
        if (!cut.ok) cut = str_cut_char(rest, ':');
        if (cut.ok && !str_empty(cut.head) && !str_empty(cut.tail)) {
            strbuf_set(&out->pack_id, cut.head);
            strbuf_set(&out->uri, str_lit("res://packs/"));
            strbuf_append(&out->uri, cut.head);
            strbuf_push(&out->uri, '/');
            strbuf_append(&out->uri, cut.tail);
            return;
        }
    }

    strbuf_set(&out->uri, uri);
    if (!str_starts_with(uri, str_lit("res://")))
        out->lossy = true;
}

static void io_dd_sanitize_name(
        struct str raw, const char *fallback, struct strbuf *out)
{
    strbuf_clear(out);
    for (size_t i = 0; i < raw.len; ++i) {
        if (raw.str[i] != '\0') strbuf_push(out, raw.str[i]);
    }
    struct str trimmed = str_trim(strbuf_str(out));
    if (str_empty(trimmed)) {
        strbuf_set_cstr(out, fallback);
        return;
    }
    struct str trunc = str_utf8_trunc(trimmed, map_name_max);
    locus_cleanup(strbuf_free) struct strbuf tmp = strbuf_from(trunc);
    strbuf_set(out, strbuf_str(&tmp));
}
