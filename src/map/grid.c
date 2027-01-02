/* grid.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants
// -----------------------------------------------------------------------------

// Flat-to-flat width is 1.0; circumradius R = 1 / sqrt(3). See algos/hex.html.
static constexpr double map_hex_r = 0.577350269189625764509148780501957456;
static constexpr double map_hex_two_inv_sqrt3 = 2.0 * map_hex_r;


// -----------------------------------------------------------------------------
// grid lifecycle & validation
// -----------------------------------------------------------------------------

struct map_grid map_grid_default(void)
{
    return (struct map_grid) {
        .kind = map_grid_square,
        .line = map_grid_line_solid,
        .unit = map_unit_ft,
        .snap = { .div = map_snap_full, .hex = map_hex_snap_all },
        .visible = true,
        .w = 20,
        .h = 20,
        .ppi = map_grid_default_ppi,
        .cell = {
            .in = map_grid_default_cell_in,
            .scale = map_grid_default_cell_scale,
        },
        .color = make_rgba(0xE6, 0xEA, 0xF2, 0x40),
    };
}

bool map_grid_eq(const struct map_grid *a, const struct map_grid *b)
{
    assert(a && b);
    return a->kind == b->kind
        && a->line == b->line
        && a->unit == b->unit
        && a->snap.div == b->snap.div
        && a->snap.hex == b->snap.hex
        && a->visible == b->visible
        && a->w == b->w && a->h == b->h
        && a->ppi == b->ppi
        && a->cell.in == b->cell.in
        && a->cell.scale == b->cell.scale
        && rgba_eq(a->color, b->color);
}

bool map_grid_valid(const struct map_grid *g)
{
    if (!g) return false;
    if (g->kind >= map_grid_kind_len) return false;
    if (g->line >= map_grid_line_len) return false;
    if (g->unit >= map_unit_len) return false;
    if (g->snap.div != map_snap_full &&
        g->snap.div != map_snap_half &&
        g->snap.div != map_snap_quarter)
    {
        return false;
    }
    if ((g->snap.hex & ~map_hex_snap_all) != 0) return false;
    if (g->w < 1 || g->w > map_grid_max_dim) return false;
    if (g->h < 1 || g->h > map_grid_max_dim) return false;
    if (g->ppi < map_grid_min_ppi || g->ppi > map_grid_max_ppi) return false;
    if (!f64_is_pos(g->cell.in)) return false;
    if (!f64_is_pos(g->cell.scale)) return false;
    return true;
}

bool map_grid_pixel_dim(
        const struct map_grid *g, uint32_t *out_w, uint32_t *out_h)
{
    assert(g);
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    if (!g->w || !g->h || !g->ppi || !f64_is_pos(g->cell.in)) return false;

    double dw = round(((double) g->w * (double) g->ppi) * g->cell.in);
    double dh = round(((double) g->h * (double) g->ppi) * g->cell.in);
    if (!isfinite(dw) || !isfinite(dh)) return false;
    if (dw < 1.0 || dh < 1.0 ||
        dw > (double) image_dim_max || dh > (double) image_dim_max)
    {
        return false;
    }

    if (out_w) *out_w = (uint32_t) dw;
    if (out_h) *out_h = (uint32_t) dh;
    return true;
}

struct str map_grid_kind_str(enum map_grid_kind kind)
{
    switch (kind)
    {
    case map_grid_square:     { return str_lit("square"); }
    case map_grid_hex_pointy: { return str_lit("hex_pointy"); }
    case map_grid_hex_flat:   { return str_lit("hex_flat"); }
    default:                  { return str_lit("?"); }
    }
}

enum map_grid_kind map_grid_kind_parse(struct str s)
{
    if (!s.len) return map_grid_square;
    for (enum map_grid_kind k = 0; k < map_grid_kind_len; ++k) {
        if (str_eq_ci(s, map_grid_kind_str(k)))
            return k;
    }
    return map_grid_square;
}

struct str map_grid_line_str(enum map_grid_line line)
{
    switch (line)
    {
    case map_grid_line_solid:     { return str_lit("solid"); }
    case map_grid_line_dashed:    { return str_lit("dashed"); }
    case map_grid_line_crosshair: { return str_lit("crosshair"); }
    case map_grid_line_dots:      { return str_lit("dots"); }
    default:                      { return str_lit("?"); }
    }
}

enum map_grid_line map_grid_line_parse(struct str s)
{
    if (!s.len) return map_grid_line_solid;
    for (enum map_grid_line l = 0; l < map_grid_line_len; ++l) {
        if (str_eq_ci(s, map_grid_line_str(l)))
            return l;
    }
    return map_grid_line_solid;
}

struct str map_unit_str(enum map_unit unit)
{
    switch (unit)
    {
    case map_unit_ft:    { return str_lit("ft"); }
    case map_unit_m:     { return str_lit("m"); }
    case map_unit_mi:    { return str_lit("mi"); }
    case map_unit_km:    { return str_lit("km"); }
    case map_unit_cells: { return str_lit("cells"); }
    default:             { return str_lit("?"); }
    }
}

enum map_unit map_unit_parse(struct str s)
{
    if (!s.len) return map_unit_ft;
    for (enum map_unit u = 0; u < map_unit_len; ++u) {
        if (str_eq_ci(s, map_unit_str(u)))
            return u;
    }
    return map_unit_ft;
}

static double map_unit_meters(enum map_unit unit)
{
    switch (unit)
    {
    case map_unit_ft:    { return 0.3048; }
    case map_unit_m:     { return 1.0; }
    case map_unit_mi:    { return 1609.344; }
    case map_unit_km:    { return 1000.0; }
    case map_unit_cells: { return 0.0; }
    default:             { return 0.0; }
    }
}

double map_unit_convert(double val, enum map_unit from, enum map_unit to)
{
    if (!isfinite(val) || from == to) return val;
    double mf = map_unit_meters(from);
    double mt = map_unit_meters(to);
    if (mf <= 0.0 || mt <= 0.0) return val;
    return val * (mf / mt);
}


// -----------------------------------------------------------------------------
// coordinate transforms & cube rounding
// -----------------------------------------------------------------------------

static int32_t map_grid_clamp_i32_i64(int64_t v)
{
    return (int32_t) locus_bound(v, (int64_t) INT32_MIN, (int64_t) INT32_MAX);
}

static int32_t map_grid_clamp_i32_f64(double v)
{
    if (isnan(v)) return 0;
    return (int32_t) locus_bound(v, (double) INT32_MIN, (double) INT32_MAX);
}

// Cube-coordinate rounding (Amit Patel, Red Blob Games, "Hexagonal Grids"):
// snaps fractional (q, r, s) to nearest integer axial cell by resetting the
// component with the largest rounding residual so q + r + s = 0 holds.
static struct map_axial map_grid_cube_round(double q_f, double r_f)
{
    double s_f = -q_f - r_f;
    if (!f64_all_finite(q_f, r_f, s_f))
        return make_map_axial(map_grid_clamp_i32_f64(q_f), map_grid_clamp_i32_f64(r_f));

    double rq = round(q_f);
    double rr = round(r_f);
    double rs = round(s_f);

    double dq = fabs(rq - q_f);
    double dr = fabs(rr - r_f);
    double ds = fabs(rs - s_f);

    if (dq > dr && dq > ds) rq = -rr - rs;
    else if (dr > ds) rr = -rq - rs;

    return make_map_axial(map_grid_clamp_i32_f64(rq), map_grid_clamp_i32_f64(rr));
}

struct map_cell map_axial_to_cell(enum map_grid_kind kind, struct map_axial ax)
{
    switch (kind)
    {
    case map_grid_square: { return make_map_cell(ax.q, ax.r); }

    // odd-r: use bitwise (r & 1) rather than (r % 2) so negative odd rows shift right.
    case map_grid_hex_pointy: {
        int64_t shift = ((int64_t) ax.r - (ax.r & 1)) / 2;
        return make_map_cell(map_grid_clamp_i32_i64((int64_t) ax.q + shift), ax.r);
    }

    // odd-q: use bitwise (q & 1) rather than (q % 2) so negative odd cols shift down.
    case map_grid_hex_flat: {
        int64_t shift = ((int64_t) ax.q - (ax.q & 1)) / 2;
        return make_map_cell(ax.q, map_grid_clamp_i32_i64((int64_t) ax.r + shift));
    }

    default: { assert(false); return make_map_cell(0, 0); }
    }
}

struct map_axial map_cell_to_axial(enum map_grid_kind kind, struct map_cell cell)
{
    switch (kind)
    {
    case map_grid_square: { return make_map_axial(cell.col, cell.row); }

    case map_grid_hex_pointy: {
        int64_t shift = ((int64_t) cell.row - (cell.row & 1)) / 2;
        return make_map_axial(map_grid_clamp_i32_i64((int64_t) cell.col - shift), cell.row);
    }

    case map_grid_hex_flat: {
        int64_t shift = ((int64_t) cell.col - (cell.col & 1)) / 2;
        return make_map_axial(cell.col, map_grid_clamp_i32_i64((int64_t) cell.row - shift));
    }

    default: { assert(false); return make_map_axial(0, 0); }
    }
}

struct pt map_grid_axial_center(const struct map_grid *g, struct map_axial ax)
{
    assert(g);
    double q = (double) ax.q;
    double r = (double) ax.r;

    switch (g->kind)
    {
    case map_grid_square:     { return make_pt(q + 0.5, r + 0.5); }
    case map_grid_hex_pointy: { return make_pt(0.5 + q + 0.5 * r, map_hex_r + 1.5 * map_hex_r * r); }
    case map_grid_hex_flat:   { return make_pt(map_hex_r + 1.5 * map_hex_r * q, 0.5 + r + 0.5 * q); }
    default:                  { assert(false); return pt_nil(); }
    }
}

struct pt map_grid_cell_center(const struct map_grid *g, struct map_cell cell)
{
    assert(g);
    return map_grid_axial_center(g, map_cell_to_axial(g->kind, cell));
}

struct map_axial map_grid_pt_to_axial(const struct map_grid *g, struct pt world)
{
    assert(g);
    if (!pt_finite(world)) return make_map_axial(0, 0);

    switch (g->kind)
    {
    case map_grid_square: {
        return make_map_axial(
                map_grid_clamp_i32_f64(floor(world.x)),
                map_grid_clamp_i32_f64(floor(world.y)));
    }

    case map_grid_hex_pointy: {
        double px = world.x - 0.5;
        double py = world.y - map_hex_r;
        double r_f = map_hex_two_inv_sqrt3 * py;
        double q_f = px - map_hex_r * py;
        return map_grid_cube_round(q_f, r_f);
    }

    case map_grid_hex_flat: {
        double px = world.x - map_hex_r;
        double py = world.y - 0.5;
        double q_f = map_hex_two_inv_sqrt3 * px;
        double r_f = py - map_hex_r * px;
        return map_grid_cube_round(q_f, r_f);
    }

    default: { assert(false); return make_map_axial(0, 0); }
    }
}

struct map_cell map_grid_pt_to_cell(const struct map_grid *g, struct pt world)
{
    assert(g);
    return map_axial_to_cell(g->kind, map_grid_pt_to_axial(g, world));
}


// -----------------------------------------------------------------------------
// hex geometry, snapping & formatting
// -----------------------------------------------------------------------------

void map_grid_hex_vertices(
        const struct map_grid *g, struct map_cell cell, struct pt out[6])
{
    assert(g && out && (g->kind == map_grid_hex_pointy || g->kind == map_grid_hex_flat));
    struct pt c = map_grid_cell_center(g, cell);

    if (g->kind == map_grid_hex_pointy) {
        double hr = 0.5 * map_hex_r;
        out[0] = make_pt(c.x + 0.5, c.y + hr);
        out[1] = make_pt(c.x,       c.y + map_hex_r);
        out[2] = make_pt(c.x - 0.5, c.y + hr);
        out[3] = make_pt(c.x - 0.5, c.y - hr);
        out[4] = make_pt(c.x,       c.y - map_hex_r);
        out[5] = make_pt(c.x + 0.5, c.y - hr);
        return;
    }

    double hr = 0.5 * map_hex_r;
    out[0] = make_pt(c.x + map_hex_r, c.y);
    out[1] = make_pt(c.x + hr,        c.y + 0.5);
    out[2] = make_pt(c.x - hr,        c.y + 0.5);
    out[3] = make_pt(c.x - map_hex_r, c.y);
    out[4] = make_pt(c.x - hr,        c.y - 0.5);
    out[5] = make_pt(c.x + hr,        c.y - 0.5);
}

void map_grid_hex_edges(
        const struct map_grid *g, struct map_cell cell, struct pt out[6])
{
    assert(g && out && (g->kind == map_grid_hex_pointy || g->kind == map_grid_hex_flat));
    struct pt c = map_grid_cell_center(g, cell);

    if (g->kind == map_grid_hex_pointy) {
        double qr = 0.75 * map_hex_r;
        out[0] = make_pt(c.x + 0.25, c.y + qr);
        out[1] = make_pt(c.x - 0.25, c.y + qr);
        out[2] = make_pt(c.x - 0.5,  c.y);
        out[3] = make_pt(c.x - 0.25, c.y - qr);
        out[4] = make_pt(c.x + 0.25, c.y - qr);
        out[5] = make_pt(c.x + 0.5,  c.y);
        return;
    }

    double qr = 0.75 * map_hex_r;
    out[0] = make_pt(c.x + qr,  c.y + 0.25);
    out[1] = make_pt(c.x,       c.y + 0.5);
    out[2] = make_pt(c.x - qr,  c.y + 0.25);
    out[3] = make_pt(c.x - qr,  c.y - 0.25);
    out[4] = make_pt(c.x,       c.y - 0.5);
    out[5] = make_pt(c.x + qr,  c.y - 0.25);
}

static void map_grid_snap_cand(
        struct pt world, struct pt cand, struct pt *best, double *best_d2, bool *have)
{
    double d2 = pt_dist2(world, cand);
    if (!*have || d2 < *best_d2) {
        *best = cand;
        *best_d2 = d2;
        *have = true;
    }
}

static struct pt map_grid_snap_square(const struct map_grid *g, struct pt world)
{
    double div = (double) (g->snap.div ? g->snap.div : map_snap_full);
    double sx = world.x * div;
    double sy = world.y * div;
    double x = isfinite(sx) ? (round(sx) / div) : world.x;
    double y = isfinite(sy) ? (round(sy) / div) : world.y;
    if (x == 0.0) x = 0.0;
    if (y == 0.0) y = 0.0;
    return make_pt(x, y);
}

// Testing only the containing hex's 13 points (center + 6 vertices + 6 edge
// midpoints) is Voronoi-exact: every point inside a regular hexagon is strictly
// closer to those 13 points than to any center/vertex/edge inside another hex.
struct pt map_grid_snap(const struct map_grid *g, struct pt world)
{
    assert(g);
    if (!pt_finite(world)) return world;
    if (g->kind == map_grid_square) return map_grid_snap_square(g, world);
    if (g->snap.hex == map_hex_snap_nil) return world;

    struct map_cell cell = map_grid_pt_to_cell(g, world);
    struct pt best = world;
    double best_d2 = INFINITY;
    bool have = false;

    if (g->snap.hex & map_hex_snap_center)
        map_grid_snap_cand(world, map_grid_cell_center(g, cell), &best, &best_d2, &have);

    if (g->snap.hex & map_hex_snap_vertex) {
        struct pt verts[6] = {0};
        map_grid_hex_vertices(g, cell, verts);
        for (size_t i = 0; i < array_len(verts); ++i)
            map_grid_snap_cand(world, verts[i], &best, &best_d2, &have);
    }

    if (g->snap.hex & map_hex_snap_edge) {
        struct pt edges[6] = {0};
        map_grid_hex_edges(g, cell, edges);
        for (size_t i = 0; i < array_len(edges); ++i)
            map_grid_snap_cand(world, edges[i], &best, &best_d2, &have);
    }

    return have ? best : world;
}

void map_grid_fmt_cell(struct map_cell cell, struct strbuf *out)
{
    assert(out);
    strbuf_setf(out, "%d, %d", cell.col, cell.row);
}

void map_grid_fmt_pt(
        const struct map_grid *g, struct pt world, struct strbuf *out)
{
    assert(g && out);
    map_grid_fmt_cell(map_grid_pt_to_cell(g, world), out);
}
