/* preset.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// paper catalog & built-in presets
// -----------------------------------------------------------------------------

static const struct map_paper map_papers[] = {
    { map_paper_a4,      str_lit("a4"),      str_lit("A4 (210 \xc3\x97 297 mm)"),     map_paper_mm, 210.0 / map_mm_per_in, 297.0 / map_mm_per_in },
    { map_paper_a3,      str_lit("a3"),      str_lit("A3 (297 \xc3\x97 420 mm)"),     map_paper_mm, 297.0 / map_mm_per_in, 420.0 / map_mm_per_in },
    { map_paper_a2,      str_lit("a2"),      str_lit("A2 (420 \xc3\x97 594 mm)"),     map_paper_mm, 420.0 / map_mm_per_in, 594.0 / map_mm_per_in },
    { map_paper_a1,      str_lit("a1"),      str_lit("A1 (594 \xc3\x97 841 mm)"),     map_paper_mm, 594.0 / map_mm_per_in, 841.0 / map_mm_per_in },
    { map_paper_letter,  str_lit("letter"),  str_lit("Letter (8.5 \xc3\x97 11 in)"),  map_paper_in,  8.5, 11.0 },
    { map_paper_tabloid, str_lit("tabloid"), str_lit("Tabloid (11 \xc3\x97 17 in)"),  map_paper_in, 11.0, 17.0 },
    { map_paper_ansi_c,  str_lit("ansi_c"),  str_lit("ANSI C (18 \xc3\x97 24 in)"),   map_paper_in, 18.0, 24.0 },
    { map_paper_ansi_d,  str_lit("ansi_d"),  str_lit("ANSI D (24 \xc3\x97 36 in)"),   map_paper_in, 24.0, 36.0 },
    { map_paper_ansi_e,  str_lit("ansi_e"),  str_lit("ANSI E (36 \xc3\x97 48 in)"),   map_paper_in, 36.0, 48.0 },
};
static_assert(array_len(map_papers) == map_paper_len - 1);

static const struct map_preset map_presets[] = {
    { map_preset_a4,          str_lit("a4"),          str_lit("A4 (8x11)"),           map_size_print, map_paper_a4,      0.0,   8, 11, 300 },
    { map_preset_a3,          str_lit("a3"),          str_lit("A3 (11x16)"),          map_size_print, map_paper_a3,      0.0,  11, 16, 300 },
    { map_preset_a2,          str_lit("a2"),          str_lit("A2 (16x23)"),          map_size_print, map_paper_a2,      0.0,  16, 23, 300 },
    { map_preset_a1,          str_lit("a1"),          str_lit("A1 (23x33)"),          map_size_print, map_paper_a1,      0.0,  23, 33, 300 },
    { map_preset_letter,      str_lit("letter"),      str_lit("Letter (8x10)"),       map_size_print, map_paper_letter,  0.25,  8, 10, 300 },
    { map_preset_tabloid,     str_lit("tabloid"),     str_lit("Tabloid (11x17)"),     map_size_print, map_paper_tabloid, 0.0,  11, 17, 300 },
    { map_preset_ansi_c,      str_lit("ansi_c"),      str_lit("ANSI C (18x24)"),      map_size_print, map_paper_ansi_c,  0.0,  18, 24, 300 },
    { map_preset_ansi_d,      str_lit("ansi_d"),      str_lit("ANSI D (24x36)"),      map_size_print, map_paper_ansi_d,  0.0,  24, 36, 300 },
    { map_preset_ansi_e,      str_lit("ansi_e"),      str_lit("ANSI E (36x48)"),      map_size_print, map_paper_ansi_e,  0.0,  36, 48, 300 },
    { map_preset_vtt_small,   str_lit("vtt_small"),   str_lit("VTT Small (20x20)"),   map_size_grid,  map_paper_custom,  0.0,  20, 20,  70 },
    { map_preset_vtt_medium,  str_lit("vtt_medium"),  str_lit("VTT Medium (30x30)"),  map_size_grid,  map_paper_custom,  0.0,  30, 30, 100 },
    { map_preset_vtt_large,   str_lit("vtt_large"),   str_lit("VTT Large (40x40)"),   map_size_grid,  map_paper_custom,  0.0,  40, 40, 140 },
    { map_preset_vtt_dungeon, str_lit("vtt_dungeon"), str_lit("VTT Dungeon (48x32)"), map_size_grid,  map_paper_custom,  0.0,  48, 32, 100 },
};
static_assert(array_len(map_presets) == map_preset_len - 1);

size_t map_paper_count(void)
{
    return array_len(map_papers);
}

const struct map_paper *map_paper_get(enum map_paper_id id)
{
    if (id <= map_paper_custom || id >= map_paper_len) return nullptr;
    return &map_papers[id - 1];
}

const struct map_paper *map_paper_at(size_t ix)
{
    if (ix >= array_len(map_papers)) return nullptr;
    return &map_papers[ix];
}

const struct map_paper *map_paper_find(struct str key)
{
    if (!key.len) return nullptr;
    for (size_t i = 0; i < array_len(map_papers); ++i) {
        if (str_eq_ci(key, map_papers[i].key))
            return &map_papers[i];
    }
    return nullptr;
}

bool map_paper_fit_cells(
        double paper_w_in, double paper_h_in, double margin_in, double cell_in,
        uint32_t *out_w, uint32_t *out_h)
{
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;

    if (!f64_is_pos(paper_w_in) || !f64_is_pos(paper_h_in) ||
        !isfinite(margin_in) || margin_in < 0.0 || !f64_is_pos(cell_in))
    {
        return false;
    }

    double avail_w = paper_w_in - 2.0 * margin_in;
    double avail_h = paper_h_in - 2.0 * margin_in;
    if (!f64_is_pos(avail_w) || !f64_is_pos(avail_h)) return false;

    double dw = floor(avail_w / cell_in + 1e-9);
    double dh = floor(avail_h / cell_in + 1e-9);
    if (!isfinite(dw) || !isfinite(dh) ||
        dw < 1.0 || dh < 1.0 ||
        dw > (double) map_grid_max_dim || dh > (double) map_grid_max_dim)
    {
        return false;
    }

    if (out_w) *out_w = (uint32_t) dw;
    if (out_h) *out_h = (uint32_t) dh;
    return true;
}

size_t map_preset_count(void)
{
    return array_len(map_presets);
}

const struct map_preset *map_preset_get(enum map_preset_id id)
{
    if (id <= map_preset_nil || id >= map_preset_len) return nullptr;
    return &map_presets[id - 1];
}

const struct map_preset *map_preset_at(size_t ix)
{
    if (ix >= array_len(map_presets)) return nullptr;
    return &map_presets[ix];
}

const struct map_preset *map_preset_find(struct str key)
{
    if (!key.len) return nullptr;
    for (size_t i = 0; i < array_len(map_presets); ++i) {
        if (str_eq_ci(key, map_presets[i].key))
            return &map_presets[i];
    }
    return nullptr;
}

const struct map_preset *map_preset_find_any(struct str name_or_key)
{
    if (!name_or_key.len) return nullptr;
    for (size_t i = 0; i < array_len(map_presets); ++i) {
        if (str_eq_ci(name_or_key, map_presets[i].key) ||
            str_eq_ci(name_or_key, map_presets[i].label))
        {
            return &map_presets[i];
        }
    }
    return nullptr;
}

struct map_grid map_grid_from_preset(enum map_preset_id id)
{
    struct map_grid g = map_grid_default();
    const struct map_preset *p = map_preset_get(id);
    if (!p) return g;

    g.w = p->w;
    g.h = p->h;
    g.ppi = p->ppi;
    return g;
}

struct str map_unit_system_str(enum map_unit_system sys)
{
    switch (sys)
    {
    case map_units_imperial: { return str_lit("imperial"); }
    case map_units_metric:   { return str_lit("metric"); }
    default:                 { return str_lit("?"); }
    }
}

enum map_unit_system map_unit_system_parse(struct str s)
{
    if (str_eq_ci(s, str_lit("metric"))) return map_units_metric;
    return map_units_imperial;
}

struct str map_size_mode_str(enum map_size_mode mode)
{
    switch (mode)
    {
    case map_size_grid:  { return str_lit("grid"); }
    case map_size_print: { return str_lit("print"); }
    default:             { return str_lit("?"); }
    }
}

enum map_size_mode map_size_mode_parse(struct str s)
{
    if (str_eq_ci(s, str_lit("print"))) return map_size_print;
    return map_size_grid;
}

struct str map_paper_unit_str(enum map_paper_unit unit)
{
    switch (unit)
    {
    case map_paper_in: { return str_lit("in"); }
    case map_paper_mm: { return str_lit("mm"); }
    default:           { return str_lit("?"); }
    }
}

enum map_paper_unit map_paper_unit_parse(struct str s)
{
    if (str_eq_ci(s, str_lit("mm"))) return map_paper_mm;
    return map_paper_in;
}

struct str map_paper_str(enum map_paper_id id)
{
    if (id == map_paper_custom) return str_lit("custom");
    const struct map_paper *p = map_paper_get(id);
    return p ? p->key : str_lit("?");
}

enum map_paper_id map_paper_parse(struct str s)
{
    if (str_eq_ci(s, str_lit("custom"))) return map_paper_custom;
    const struct map_paper *p = map_paper_find(s);
    return p ? p->id : map_paper_custom;
}


// -----------------------------------------------------------------------------
// user presets lifecycle & helpers
// -----------------------------------------------------------------------------

void map_preset_def_free(struct map_preset_def *def)
{
    if (!def) return;
    strbuf_free(&def->name);
    strbuf_free(&def->export_preset);
    *def = (struct map_preset_def) {0};
}

void map_preset_def_arr_free(map_preset_def_arr *arr)
{
    if (!arr) return;
    for (size_t i = 0; i < arr->len; ++i)
        map_preset_def_free(&arr->v[i]);
    arr_free(arr);
}

struct map_preset_def map_preset_def_clone(const struct map_preset_def *src)
{
    assert(src);
    struct map_preset_def out = *src;
    out.name = strbuf_clone(&src->name);
    out.export_preset = strbuf_clone(&src->export_preset);
    return out;
}

struct map_preset_def map_preset_def_from_builtin(
        enum map_preset_id id, enum map_unit_system units)
{
    const struct map_preset *p = map_preset_get(id);
    if (!p) p = map_preset_get(map_preset_default_for(units));
    assert(p);

    const struct map_paper *paper = (p->mode == map_size_print)
        ? map_paper_get(p->paper) : nullptr;
    double cell_in = (p->mode == map_size_print)
        ? map_unit_system_cell_in(units) : map_grid_default_cell_in;
    return (struct map_preset_def) {
        .name = strbuf_from(p->label),
        .mode = p->mode,
        .w = p->w,
        .h = p->h,
        .paper = {
            .id = paper ? paper->id : map_paper_custom,
            .unit = map_unit_system_paper_unit(units),
            .w_in = paper ? paper->w_in : (double) p->w * cell_in,
            .h_in = paper ? paper->h_in : (double) p->h * cell_in,
            .margin_in = p->margin_in,
        },
        .kind = map_grid_square,
        .unit = map_unit_system_world_unit(units),
        .cell = {
            .in = cell_in,
            .scale = map_unit_system_cell_scale(units),
        },
        .ppi = p->ppi,
        .builtin = true,
    };
}

struct map_preset_def map_preset_def_from_grid(
        struct str name, const struct map_grid *g, enum map_size_mode mode)
{
    assert(g);
    double cell_in = (mode == map_size_grid) ? map_grid_default_cell_in : g->cell.in;
    return (struct map_preset_def) {
        .name = strbuf_from(name),
        .mode = mode,
        .w = g->w,
        .h = g->h,
        .paper = {
            .id = map_paper_custom,
            .unit = map_paper_in,
            .w_in = (double) g->w * cell_in,
            .h_in = (double) g->h * cell_in,
            .margin_in = 0.0,
        },
        .kind = g->kind,
        .unit = g->unit,
        .cell = { .in = cell_in, .scale = g->cell.scale },
        .ppi = g->ppi,
        .builtin = false,
    };
}

bool map_preset_is_builtin_name(struct str name)
{
    return map_preset_find_any(str_trim(name)) != nullptr;
}

bool map_preset_def_valid(
        const struct map_preset_def *def, struct map_grid *grid_out)
{
    if (!def) return false;
    struct str raw_name = strbuf_str(&def->name);
    if (!map_valid_name(raw_name) || !str_trim(raw_name).len) return false;
    if (def->mode >= map_size_mode_len) return false;
    if (def->paper.id >= map_paper_len) return false;
    if (def->paper.unit >= map_paper_unit_len) return false;
    if (def->kind >= map_grid_kind_len) return false;
    if (def->unit >= map_unit_len) return false;
    if (!f64_is_pos(def->cell.scale)) return false;
    if (!f64_is_pos(def->cell.in)) return false;
    if (def->ppi < map_grid_min_ppi || def->ppi > map_grid_max_ppi) return false;
    if (!strbuf_empty(&def->export_preset)) {
        struct str ep = strbuf_str(&def->export_preset);
        if (!map_valid_name(ep) || !str_trim(ep).len) return false;
    }

    uint32_t w = def->w, h = def->h;
    double cell_in = def->cell.in;
    if (def->mode == map_size_print) {
        if (!map_paper_fit_cells(
                def->paper.w_in, def->paper.h_in, def->paper.margin_in, def->cell.in, &w, &h))
        {
            return false;
        }
    }
    else {
        if (w < 1 || w > map_grid_max_dim || h < 1 || h > map_grid_max_dim)
            return false;
        cell_in = map_grid_default_cell_in;
    }

    struct map_grid g = map_grid_default();
    g.kind = def->kind;
    g.unit = def->unit;
    g.w = w;
    g.h = h;
    g.ppi = def->ppi;
    g.cell.scale = def->cell.scale;
    g.cell.in = cell_in;

    uint32_t px_w = 0, px_h = 0;
    if (!map_grid_valid(&g) || !map_grid_pixel_dim(&g, &px_w, &px_h))
        return false;

    if (grid_out) *grid_out = g;
    return true;
}

bool map_preset_def_eq(
        const struct map_preset_def *a, const struct map_preset_def *b)
{
    if (!a || !b) return false;
    if (a->mode != b->mode || a->kind != b->kind || a->unit != b->unit ||
        a->ppi != b->ppi || !f64_near_rel(a->cell.scale, b->cell.scale, 1e-6) ||
        !str_eq_ci(str_trim(strbuf_str(&a->export_preset)),
                   str_trim(strbuf_str(&b->export_preset))))
    {
        return false;
    }

    if (a->mode == map_size_grid)
        return a->w == b->w && a->h == b->h;

    return a->paper.id == b->paper.id
        && a->paper.unit == b->paper.unit
        && f64_near_rel(a->paper.w_in, b->paper.w_in, 1e-6)
        && f64_near_rel(a->paper.h_in, b->paper.h_in, 1e-6)
        && f64_near_rel(a->paper.margin_in, b->paper.margin_in, 1e-6)
        && f64_near_rel(a->cell.in, b->cell.in, 1e-6);
}

struct map_grid map_grid_from_preset_def(const struct map_preset_def *def)
{
    struct map_grid g = map_grid_default();
    if (map_preset_def_valid(def, &g)) return g;
    return map_grid_from_preset(map_preset_default_id);
}

void map_preset_cfg_free(struct map_preset_cfg *cfg)
{
    if (!cfg) return;
    strbuf_free(&cfg->default_name);
    map_preset_def_arr_free(&cfg->user);
    *cfg = (struct map_preset_cfg) {0};
}

void map_preset_cfg_copy(struct map_preset_cfg *dst, const struct map_preset_cfg *src)
{
    assert(dst && src);
    if (dst == src) return;

    map_preset_cfg_free(dst);
    dst->units = src->units;
    dst->default_name = strbuf_clone(&src->default_name);
    arr_reserve(&dst->user, src->user.len);
    for (size_t i = 0; i < src->user.len; ++i)
        arr_push(&dst->user, map_preset_def_clone(&src->user.v[i]));
}

void map_preset_cfg_default(struct map_preset_cfg *out)
{
    assert(out);
    map_preset_cfg_free(out);
    out->units = map_units_imperial;
}

struct map_preset_def *map_preset_cfg_find_user(
        struct map_preset_cfg *cfg, struct str name)
{
    return (struct map_preset_def *) map_preset_cfg_find_user_c(cfg, name);
}

const struct map_preset_def *map_preset_cfg_find_user_c(
        const struct map_preset_cfg *cfg, struct str name)
{
    if (!cfg || !name.len) return nullptr;
    for (size_t i = 0; i < cfg->user.len; ++i) {
        if (str_eq_ci(strbuf_str(&cfg->user.v[i].name), name))
            return &cfg->user.v[i];
    }
    return nullptr;
}

struct map_preset_def map_preset_cfg_resolve_default(const struct map_preset_cfg *cfg)
{
    enum map_unit_system units = cfg ? cfg->units : map_units_imperial;
    if (cfg && !strbuf_empty(&cfg->default_name)) {
        struct str def_name = strbuf_str(&cfg->default_name);
        const struct map_preset_def *u = map_preset_cfg_find_user_c(cfg, def_name);
        if (u) return map_preset_def_clone(u);

        const struct map_preset *p = map_preset_find_any(def_name);
        if (p) return map_preset_def_from_builtin(p->id, units);
    }
    return map_preset_def_from_builtin(map_preset_default_for(units), units);
}

bool map_preset_cfg_upsert(
        struct map_preset_cfg *cfg, const struct map_preset_def *def)
{
    assert(cfg && def);
    struct map_grid g = {0};
    if (!map_preset_def_valid(def, &g)) return false;

    struct str name = str_trim(strbuf_str(&def->name));
    if (!map_valid_name(name) || map_preset_is_builtin_name(name)) return false;

    struct map_preset_def copy = map_preset_def_clone(def);
    strbuf_set(&copy.name, name);
    strbuf_set(&copy.export_preset, str_trim(strbuf_str(&copy.export_preset)));
    copy.w = g.w;
    copy.h = g.h;
    copy.cell.in = g.cell.in;
    if (copy.paper.margin_in == 0.0) copy.paper.margin_in = 0.0;
    copy.builtin = false;

    struct map_preset_def *existing = map_preset_cfg_find_user(cfg, name);
    if (existing) {
        map_preset_def_free(existing);
        *existing = copy;
        return true;
    }

    if (cfg->user.len >= map_max_user_presets) {
        map_preset_def_free(&copy);
        return false;
    }
    arr_push(&cfg->user, copy);
    return true;
}

bool map_preset_cfg_remove(struct map_preset_cfg *cfg, struct str name)
{
    assert(cfg);
    if (!name.len) return false;

    for (size_t i = 0; i < cfg->user.len; ++i) {
        if (!str_eq_ci(strbuf_str(&cfg->user.v[i].name), name)) continue;
        bool was_default = str_eq_ci(strbuf_str(&cfg->default_name), name);
        map_preset_def_free(&cfg->user.v[i]);
        arr_erase(&cfg->user, i);
        if (was_default) strbuf_clear(&cfg->default_name);
        return true;
    }
    return false;
}

struct str map_light_quality_str(enum map_light_quality q)
{
    switch (q)
    {
    case map_light_quality_auto:   { return str_lit("auto"); }
    case map_light_quality_high:   { return str_lit("high"); }
    case map_light_quality_medium: { return str_lit("medium"); }
    case map_light_quality_low:    { return str_lit("low"); }
    default:                       { return str_lit("?"); }
    }
}

struct str map_light_quality_label(enum map_light_quality q)
{
    switch (q)
    {
    case map_light_quality_auto:   { return str_lit("Auto"); }
    case map_light_quality_high:   { return str_lit("High (1.0x)"); }
    case map_light_quality_medium: { return str_lit("Medium (0.5x)"); }
    case map_light_quality_low:    { return str_lit("Low (0.25x)"); }
    default:                       { return str_lit("?"); }
    }
}

enum map_light_quality map_light_quality_parse(struct str s)
{
    for (enum map_light_quality q = 0; q < map_light_quality_len; ++q) {
        if (str_eq_ci(s, map_light_quality_str(q))) return q;
    }
    return map_light_quality_auto;
}

struct str map_draft_mode_str(enum map_draft_mode m)
{
    switch (m)
    {
    case map_draft_auto: { return str_lit("auto"); }
    case map_draft_on:   { return str_lit("on"); }
    case map_draft_off:  { return str_lit("off"); }
    default:             { return str_lit("?"); }
    }
}

struct str map_draft_mode_label(enum map_draft_mode m)
{
    switch (m)
    {
    case map_draft_auto: { return str_lit("Auto"); }
    case map_draft_on:   { return str_lit("On"); }
    case map_draft_off:  { return str_lit("Off"); }
    default:             { return str_lit("?"); }
    }
}

enum map_draft_mode map_draft_mode_parse(struct str s)
{
    for (enum map_draft_mode m = 0; m < map_draft_mode_len; ++m) {
        if (str_eq_ci(s, map_draft_mode_str(m))) return m;
    }
    return map_draft_auto;
}
