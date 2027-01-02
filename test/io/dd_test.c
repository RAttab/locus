/* dd_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// mock resolver & helpers
// -----------------------------------------------------------------------------

struct dd_test_resolver
{
    uint32_t resolve_calls;
    uint32_t pack_meta_calls;
};

static bool dd_test_resolve_dd(
        void *ctx_raw, struct str pack_id, struct str rel_path,
        struct io_dd_asset_match *out)
{
    struct dd_test_resolver *ctx = ctx_raw;
    ctx->resolve_calls++;

    if (str_eq_ci(pack_id, str_lit("p1")) &&
        str_eq_ci(rel_path, str_lit("textures/objects/chair.png")))
    {
        strbuf_set_cstr(out->uri, "dd:p1/textures/objects/chair.png");
        out->w = 128;
        out->h = 128;
        return true;
    }
    if (str_eq_ci(pack_id, str_lit("p1")) &&
        str_eq_ci(rel_path, str_lit("textures/portals/door.png")))
    {
        strbuf_set_cstr(out->uri, "dd:p1/textures/portals/door.png");
        out->w = 256;
        out->h = 64;
        return true;
    }
    if (str_eq_ci(pack_id, str_lit("p1")) &&
        str_eq_ci(rel_path, str_lit("textures/paths/road.png")))
    {
        strbuf_set_cstr(out->uri, "dd:p1/textures/paths/road.png");
        out->w = 512;
        out->h = 128;
        return true;
    }
    return false;
}

static bool dd_test_pack_meta(
        void *ctx_raw, struct str pack_id, struct io_asset_pack_meta *out)
{
    struct dd_test_resolver *ctx = ctx_raw;
    ctx->pack_meta_calls++;
    if (str_eq_ci(pack_id, str_lit("p1"))) {
        *out = (struct io_asset_pack_meta) {
            .id = str_lit("p1"),
            .name = str_lit("Pack One"),
            .author = str_lit("Tester"),
            .version = str_lit("2.1"),
            .color_override = {
                .enabled = true,
                .min_redness = 0.25f,
                .red_tolerance = 0.05f,
                .min_saturation = 0.1f,
            },
        };
        return true;
    }
    return false;
}

static struct io_asset_resolver dd_test_make_res(struct dd_test_resolver *r)
{
    return (struct io_asset_resolver) {
        .ctx = r,
        .resolve_dd = dd_test_resolve_dd,
        .pack_meta = dd_test_pack_meta,
    };
}


// -----------------------------------------------------------------------------
// import tests
// -----------------------------------------------------------------------------

static void t_dd_import_entities_and_layers(void)
{
    static const char dd_src[] =
        "{\n"
        "  \"header\": {\"creation_build\": \"1.1.0.6\", \"asset_manifest\": []},\n"
        "  \"world\": {\n"
        "    \"format\": 3,\n"
        "    \"width\": 16,\n"
        "    \"height\": 12,\n"
        "    \"grid\": {\"color\": \"80112233\", \"texture\": \"res://textures/grid/line.png\"},\n"
        "    \"levels\": {\n"
        "      \"1\": {\n"
        "        \"label\": \"Upper Loft\",\n"
        "        \"environment\": {\"baked_lighting\": true, \"ambient_light\": \"ff408040\"},\n"
        "        \"layers\": {\"-400\": \"Below Ground\", \"100\": \"User Layer 1\"},\n"
        "        \"patterns\": [], \"walls\": [], \"portals\": [],\n"
        "        \"paths\": [], \"objects\": [], \"lights\": [], \"texts\": []\n"
        "      },\n"
        "      \"0\": {\n"
        "        \"label\": \"Ground Floor\",\n"
        "        \"environment\": {\"baked_lighting\": true, \"ambient_light\": \"ff804020\"},\n"
        "        \"layers\": {\n"
        "          \"-400\": \"Below Ground\",\n"
        "          \"100\": \"User Layer 1\",\n"
        "          \"200\": \"User Layer 2\",\n"
        "          \"300\": \"User Layer 3\",\n"
        "          \"700\": \"Above Walls\"\n"
        "        },\n"
        "        \"patterns\": [\n"
        "          {\n"
        "            \"position\": \"Vector2( 256, 256 )\",\n"
        "            \"shape_rotation\": 0,\n"
        "            \"scale\": \"Vector2( 2, 1 )\",\n"
        "            \"points\": \"PoolVector2Array( 0, 0, 256, 0, 256, 256, 0, 256 )\",\n"
        "            \"layer\": -400,\n"
        "            \"color\": \"cc445566\",\n"
        "            \"outline\": true,\n"
        "            \"texture\": \"res://textures/tilesets/simple/tileset_cobble.png\",\n"
        "            \"rotation\": 0.5\n"
        "          }\n"
        "        ],\n"
        "        \"walls\": [\n"
        "          {\n"
        "            \"points\": \"PoolVector2Array( 0, 0, 512, 0, 512, 512 )\",\n"
        "            \"texture\": \"res://packs/p1/textures/walls/stone_wall.png\",\n"
        "            \"color\": \"ff112233\",\n"
        "            \"loop\": false,\n"
        "            \"joint\": 2,\n"
        "            \"shadow\": true,\n"
        "            \"portals\": [\n"
        "              {\n"
        "                \"position\": \"Vector2( 256, 0 )\",\n"
        "                \"rotation\": 0,\n"
        "                \"texture\": \"res://packs/p1/textures/portals/door.png\",\n"
        "                \"radius\": 64,\n"
        "                \"point_index\": 0,\n"
        "                \"wall_distance\": 0.5,\n"
        "                \"closed\": true\n"
        "              },\n"
        "              {\n"
        "                \"position\": \"Vector2( 512, 256 )\",\n"
        "                \"rotation\": 0,\n"
        "                \"texture\": \"res://textures/portals/door_01.png\",\n"
        "                \"radius\": 128,\n"
        "                \"point_index\": 99,\n"
        "                \"wall_distance\": 99.5,\n"
        "                \"closed\": false\n"
        "              }\n"
        "            ]\n"
        "          }\n"
        "        ],\n"
        "        \"portals\": [\n"
        "          {\n"
        "            \"position\": \"Vector2( 768, 512 )\",\n"
        "            \"rotation\": 1.570796,\n"
        "            \"texture\": \"res://textures/portals/door_02.png\",\n"
        "            \"radius\": 128,\n"
        "            \"wall_id\": \"ffffffff\",\n"
        "            \"closed\": false\n"
        "          }\n"
        "        ],\n"
        "        \"paths\": [\n"
        "          {\n"
        "            \"position\": \"Vector2( 256, 512 )\",\n"
        "            \"rotation\": 0,\n"
        "            \"scale\": \"Vector2( 1, 1 )\",\n"
        "            \"edit_points\": \"PoolVector2Array( 0, 0, 512, 0 )\",\n"
        "            \"smoothness\": 1,\n"
        "            \"texture\": \"res://packs/p1/textures/paths/road.png\",\n"
        "            \"width\": 256,\n"
        "            \"layer\": 200,\n"
        "            \"fade_in\": true,\n"
        "            \"fade_out\": false,\n"
        "            \"grow\": false,\n"
        "            \"shrink\": true,\n"
        "            \"loop\": false\n"
        "          }\n"
        "        ],\n"
        "        \"objects\": [\n"
        "          {\n"
        "            \"position\": \"Vector2( 512, 256 )\",\n"
        "            \"rotation\": 0.25,\n"
        "            \"scale\": \"Vector2( -1.5, 1.5 )\",\n"
        "            \"mirror\": false,\n"
        "            \"texture\": \"res://packs/p1/textures/objects/chair.png\",\n"
        "            \"custom_color\": \"ffaabbcc\",\n"
        "            \"layer\": 100\n"
        "          },\n"
        "          {\n"
        "            \"position\": \"Vector2( 1024, 512 )\",\n"
        "            \"rotation\": 0,\n"
        "            \"scale\": \"Vector2( 1, 1 )\",\n"
        "            \"mirror\": true,\n"
        "            \"texture\": \"res://packs/p2/textures/objects/crate.png\",\n"
        "            \"layer\": 700\n"
        "          }\n"
        "        ],\n"
        "        \"lights\": [\n"
        "          {\n"
        "            \"position\": \"Vector2( 512, 512 )\",\n"
        "            \"rotation\": 0.75,\n"
        "            \"range\": 6.5,\n"
        "            \"intensity\": 1.75,\n"
        "            \"color\": \"ffffaa55\",\n"
        "            \"texture\": \"res://textures/lights/fragments.png\",\n"
        "            \"shadows\": false\n"
        "          }\n"
        "        ],\n"
        "        \"texts\": [\n"
        "          {\n"
        "            \"text\": \"Vault\",\n"
        "            \"position\": \"Vector2( 1280, 768 )\",\n"
        "            \"font_name\": \"IBM Plex Mono\",\n"
        "            \"font_size\": 64,\n"
        "            \"font_color\": \"ffeeddcc\",\n"
        "            \"box_shape\": 2,\n"
        "            \"box_border_width\": 8,\n"
        "            \"box_background_color\": \"ee102030\",\n"
        "            \"box_border_color\": \"ff405060\"\n"
        "          }\n"
        "        ]\n"
        "      }\n"
        "    }\n"
        "  }\n"
        "}\n";

    struct dd_test_resolver res_ctx = {0};
    struct io_asset_resolver res = dd_test_make_res(&res_ctx);
    locus_cleanup(io_report_free) struct io_report rep = {0};
    struct map *m = nullptr;

    require(io_dd_import_mem(
            str_lit("/tmp/tavern_keep.dungeondraft_map"),
            make_str_cstr(dd_src), &res, &m, &rep));
    require_not_null(m);
    expect(map_validate(m));
    expect_gt(res_ctx.resolve_calls, 0U);

    expect_str_eq(strbuf_cstr(&m->name), "tavern_keep");
    expect_eq(m->grid.w, 16U);
    expect_eq(m->grid.h, 12U);
    expect_eq(m->grid.ppi, 256U);
    expect_eq(m->grid.kind, map_grid_square);
    expect_eq(m->grid.line, map_grid_line_solid);
    expect(rgba_eq(m->grid.color, make_rgba(0x11, 0x22, 0x33, 0x80)));

    // Levels sorted ascending ("0" before "1").
    require(expect_eq(m->levels.len, 2U));
    const struct map_level *lvl0 = &m->levels.v[0];
    const struct map_level *lvl1 = &m->levels.v[1];
    expect_str_eq(strbuf_cstr(&lvl0->name), "Ground Floor");
    expect_str_eq(strbuf_cstr(&lvl1->name), "Upper Loft");

    // Ambient light sRGB->linear normalization: 0x80, 0x40, 0x20.
    expect(lvl0->lighting.ambient.out.enabled);
    float amb_lin_r = srgb_u8_to_linear(0x80);
    float amb_lin_g = srgb_u8_to_linear(0x40);
    expect_near(lvl0->lighting.ambient.out.intensity, amb_lin_r, 1e-4);
    expect_eq(lvl0->lighting.ambient.out.color.r, 255U);
    expect_eq(lvl0->lighting.ambient.out.color.g, linear_to_srgb_u8(amb_lin_g / amb_lin_r));
    expect_near(lvl0->lighting.ao.strength, 0.25, 1e-4);

    // Distinct used layers preserved in Z-order: Below Ground (-400), User Layer 1 (100),
    // User Layer 2 (200), Walls (500), Above Walls (700), Labels (1000).
    require(expect_eq(lvl0->layers.len, 6U));
    expect_str_eq(strbuf_cstr(&lvl0->layers.v[0].name), "Below Ground");
    expect_near(lvl0->layers.v[0].shadow_h, 0.0, 1e-6);
    expect_str_eq(strbuf_cstr(&lvl0->layers.v[1].name), "User Layer 1");
    expect_near(lvl0->layers.v[1].shadow_h, 0.0, 1e-6);
    expect_str_eq(strbuf_cstr(&lvl0->layers.v[2].name), "User Layer 2");
    expect_near(lvl0->layers.v[2].shadow_h, 1.0, 1e-6);
    expect_str_eq(strbuf_cstr(&lvl0->layers.v[3].name), "Walls");
    expect(isinf(lvl0->layers.v[3].shadow_h));
    expect_str_eq(strbuf_cstr(&lvl0->layers.v[4].name), "Above Walls");
    expect_near(lvl0->layers.v[4].shadow_h, 4.0, 1e-6);
    expect_str_eq(strbuf_cstr(&lvl0->layers.v[5].name), "Labels");

    // Pattern -> Area floor
    require(expect_eq(lvl0->areas.len, 1U));
    const struct map_area *area = &lvl0->areas.v[0];
    require(expect_eq(area->rings.len, 1U));
    expect_near(area->rings.v[0].curve.pts.v[0].pos.x, 1.0, 1e-6);
    expect_near(area->rings.v[0].curve.pts.v[1].pos.x, 3.0, 1e-6);
    require(expect_eq(area->ops.len, 1U));
    expect_eq(area->ops.v[0].kind, map_area_op_floor);
    expect_eq(area->ops.v[0].layer_id, lvl0->layers.v[0].id);
    expect(rgba_eq(area->ops.v[0].floor.tint, make_rgba(0x44, 0x55, 0x66, 0xCC)));
    expect(area->ops.v[0].floor.border.enabled);
    expect_near(area->ops.v[0].floor.rotation, 0.5, 1e-6);

    // Wall + hosted portals (point_index + wall_distance AND fallback closest) + freestanding portal
    require(expect_eq(lvl0->walls.len, 1U));
    const struct map_wall *wall = &lvl0->walls.v[0];
    expect_eq(wall->style.join, path_join_round);
    expect_eq(wall->style.light.mode, map_wall_light_opaque);
    expect(rgba_eq(wall->style.tint, make_rgba(0x11, 0x22, 0x33, 0xFF)));
    expect_str_eq(strbuf_cstr(&wall->style.asset.uri), "dd:p1/textures/walls/stone_wall.png");

    require(expect_eq(lvl0->portals.len, 3U));
    expect_eq(lvl0->portals.v[0].host.id, wall->id);
    expect_eq(lvl0->portals.v[0].host.seg.ix, 0U);
    expect_near(lvl0->portals.v[0].host.seg.t, 0.5, 1e-6);
    expect_near(lvl0->portals.v[0].scale, 0.5, 1e-6); // 2*64 / 256
    expect_eq(lvl0->portals.v[0].light.state, map_portal_closed);

    expect_eq(lvl0->portals.v[1].host.id, wall->id);
    expect_eq(lvl0->portals.v[1].host.seg.ix, 1U);
    expect_near(lvl0->portals.v[1].host.seg.t, 0.5, 1e-6);
    expect_eq(lvl0->portals.v[1].light.state, map_portal_open);

    expect_eq(lvl0->portals.v[2].host.id, map_id_nil);
    expect_near(lvl0->portals.v[2].pos.x, 3.0, 1e-6);
    expect_near(lvl0->portals.v[2].pos.y, 2.0, 1e-6);
    expect_near(lvl0->portals.v[2].angle, 1.570796, 1e-6);

    // Path
    require(expect_eq(lvl0->paths.len, 1U));
    const struct map_path *path = &lvl0->paths.v[0];
    expect_eq(path->layer_id, lvl0->layers.v[2].id);
    expect(path->curve.catmull_rom);
    expect(!path->curve.closed);
    expect_near(path->curve.pts.v[0].pos.x, 1.0, 1e-6);
    expect_near(path->curve.pts.v[1].pos.x, 3.0, 1e-6);
    expect_eq(path->style.ends.start.style, path_end_fade);
    expect_eq(path->style.ends.end.style, path_end_triangle);
    expect_near(path->style.scale, 2.0, 1e-6); // 256 / 128

    // Objects (resolved + canonical fallback)
    require(expect_eq(lvl0->objects.len, 2U));
    expect_eq(lvl0->objects.v[0].layer_id, lvl0->layers.v[1].id);
    expect_str_eq(strbuf_cstr(&lvl0->objects.v[0].asset.uri), "dd:p1/textures/objects/chair.png");
    expect_eq(lvl0->objects.v[0].asset.w, 128U);
    expect(lvl0->objects.v[0].flip.x);
    expect(!lvl0->objects.v[0].flip.y);
    expect_near(lvl0->objects.v[0].scale, 1.5, 1e-6);
    expect(rgba_eq(lvl0->objects.v[0].custom_color, make_rgba(0xAA, 0xBB, 0xCC, 0xFF)));

    expect_eq(lvl0->objects.v[1].layer_id, lvl0->layers.v[4].id);
    expect_str_eq(strbuf_cstr(&lvl0->objects.v[1].asset.uri), "dd:p2/textures/objects/crate.png");
    expect(lvl0->objects.v[1].flip.x);

    // Light + shadows:false warning (stock fragments.png skipped; calibrated intensity & rotation).
    require(expect_eq(lvl0->lights.len, 1U));
    expect_near(lvl0->lights.v[0].radius.outer, 6.5, 1e-5);
    expect_near(lvl0->lights.v[0].radius.core, 6.5 * 0.25, 1e-5);
    expect_near(lvl0->lights.v[0].z, 2.5, 1e-5);
    expect_near(lvl0->lights.v[0].angle, 0.75, 1e-5);
    expect_near(lvl0->lights.v[0].intensity, 1.75 * 1.6, 1e-4);
    expect(strbuf_empty(&lvl0->lights.v[0].cookie.uri));
    expect_eq(rep.warns.len, 1U);
    expect_eq(rep.warns.v[0].kind, io_warn_unsupported_feature);

    // Text
    require(expect_eq(lvl0->texts.len, 1U));
    expect_str_eq(strbuf_cstr(&lvl0->texts.v[0].text), "Vault");
    expect_str_eq(strbuf_cstr(&lvl0->texts.v[0].font.family), "IBM Plex Mono");
    expect_near(lvl0->texts.v[0].font.size, 1.0, 1e-6);
    expect(lvl0->texts.v[0].box.enabled);
    expect_near(lvl0->texts.v[0].box.radius, 0.45, 1e-6);
    expect_near(lvl0->texts.v[0].box.border_w, 8.0 / 64.0, 1e-6);
    expect(rgba_eq(lvl0->texts.v[0].box.fill, make_rgba(0x10, 0x20, 0x30, 0xEE)));

    map_free(m);
}

static void t_dd_import_hex_and_unsupported(void)
{
    static const char src[] =
        "{\n"
        "  \"world\": {\n"
        "    \"format\": 3, \"width\": 10, \"height\": 8,\n"
        "    \"grid\": {\"color\": \"7f000000\", \"texture\": \"res://textures/grid/dotted_line.png\"},\n"
        "    \"levels\": {\n"
        "      \"0\": {\n"
        "        \"label\": \"Cave\",\n"
        "        \"terrain\": {\"enabled\": true},\n"
        "        \"water\": {\"polygons\": [[0, 0, 10, 0, 10, 10]]},\n"
        "        \"cave\": {\"bitmap\": \"PoolByteArray( 0, 0, 1, 0 )\"},\n"
        "        \"roofs\": {\"roofs\": [{\"x\": 1}]},\n"
        "        \"materials\": {\"1\": {\"texture\": \"x\"}},\n"
        "        \"tiles\": {\"cells\": \"PoolIntArray( -1, -1, 3, -1 )\"}\n"
        "      }\n"
        "    }\n"
        "  },\n"
        "  \"mod\": {\"snappy_mod\": {\"custom_grid_enabled\": true, \"custom_preset\": {\"active_geometry\": 2}}}\n"
        "}\n";

    locus_cleanup(io_report_free) struct io_report rep = {0};
    struct map *m = nullptr;
    require(io_dd_import_mem(str_lit("hex.dungeondraft_map"), make_str_cstr(src), nullptr, &m, &rep));
    require_not_null(m);
    expect(map_validate(m));
    expect_eq(m->grid.kind, map_grid_hex_pointy);
    expect_eq(m->grid.line, map_grid_line_dashed);
    expect_eq(io_report_warn_count(&rep), 6U);
    for (size_t i = 0; i < rep.warns.len; ++i)
        expect_eq(rep.warns.v[i].kind, io_warn_unsupported_feature);
    map_free(m);

    // Geometry 1 -> hex_flat
    static const char src_flat[] =
        "{\"world\":{\"format\":3,\"width\":8,\"height\":8,\"levels\":{\"0\":{\"label\":\"L\"}}},"
        "\"mod\":{\"snappy_mod\":{\"custom_grid_enabled\":true,\"custom_preset\":{\"active_geometry\":1}}}}";
    struct map *mf = nullptr;
    require(io_dd_import_mem(str_lit("flat.dungeondraft_map"), make_str_cstr(src_flat), nullptr, &mf, nullptr));
    expect_eq(mf->grid.kind, map_grid_hex_flat);
    map_free(mf);
}

static void t_dd_export_and_roundtrip(void)
{
    struct map_grid g = map_grid_default();
    g.w = 20;
    g.h = 16;
    g.kind = map_grid_hex_pointy;
    g.line = map_grid_line_dashed;
    g.color = make_rgba(0x10, 0x20, 0x30, 0x99);

    struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Export Keep"),
        .grid = g,
    });
    require_not_null(m);
    map_id lvl_id = m->levels.v[0].id;
    map_id floor_lyr = m->levels.v[0].layers.v[1].id;
    map_id obj_lyr = m->levels.v[0].layers.v[4].id;
    map_id wall_lyr = m->levels.v[0].layers.v[6].id;

    // Area with Floor + Wall + Path + Scatter
    struct map_area area = map_area_default();
    struct map_curve rect = { .closed = true };
    map_curve_push(&rect, make_pt(2.0, 2.0));
    map_curve_push(&rect, make_pt(8.0, 2.0));
    map_curve_push(&rect, make_pt(8.0, 6.0));
    map_curve_push(&rect, make_pt(2.0, 6.0));
    require(expect_ne(map_area_add_ring(&area, &rect), map_area_ring_nil));
    map_curve_free(&rect);

    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.layer_id = floor_lyr;
    map_asset_ref_set(&fop.floor.asset, str_lit("dd:p1/textures/floors/stone.png"), 256, 256);
    arr_push(&area.ops, fop);

    struct map_area_op wop = map_area_op_default(map_area_op_wall);
    wop.layer_id = wall_lyr;
    map_asset_ref_set(&wop.wall.asset, str_lit("dd:p1/textures/walls/stone_wall.png"), 256, 64);
    arr_push(&area.ops, wop);

    struct map_area_op pop = map_area_op_default(map_area_op_path);
    pop.layer_id = obj_lyr;
    map_asset_ref_set(&pop.path.asset, str_lit("dd:p1/textures/paths/road.png"), 512, 128);
    arr_push(&area.ops, pop);

    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    sop.layer_id = obj_lyr;
    sop.scatter.density = 0.5;
    struct map_scatter_entry se = { .weight = 1.0 };
    map_asset_ref_set(&se.asset, str_lit("dd:p1/textures/objects/chair.png"), 128, 128);
    arr_push(&sop.scatter.palette, se);
    arr_push(&area.ops, sop);

    map_id aid = map_add_area(m, lvl_id, &area);
    map_area_free(&area);
    require(expect_ne(aid, map_id_nil));

    // Standalone wall + hosted portal + freestanding portal
    struct map_wall sw = map_wall_default();
    map_curve_push(&sw.curve, make_pt(10.0, 2.0));
    map_curve_push(&sw.curve, make_pt(14.0, 2.0));
    map_asset_ref_set(&sw.style.asset, str_lit("res://textures/walls/brick.png"), 256, 64);
    map_id wid = map_add_wall(m, wall_lyr, &sw);
    map_wall_free(&sw);
    require(expect_ne(wid, map_id_nil));

    struct map_portal ptl_h = map_portal_default();
    ptl_h.host.id = wid;
    ptl_h.host.seg = (struct map_seg_pos) { .ix = 0, .t = 0.4 };
    map_asset_ref_set(&ptl_h.asset, str_lit("dd:p1/textures/portals/door.png"), 256, 64);
    map_id pid_h = map_add_portal(m, wall_lyr, &ptl_h);
    map_portal_free(&ptl_h);
    require(expect_ne(pid_h, map_id_nil));

    struct map_portal ptl_f = map_portal_default();
    ptl_f.pos = make_pt(12.0, 8.0);
    ptl_f.angle = 0.5;
    map_id pid_f = map_add_portal(m, wall_lyr, &ptl_f);
    map_portal_free(&ptl_f);
    require(expect_ne(pid_f, map_id_nil));

    // Object (loose URI -> lossy warning), Cone light (lossy), Text (rot + halo -> lossy), Group (lossy)
    struct map_object obj = map_object_default();
    obj.pos = make_pt(11.0, 5.0);
    obj.custom_color = make_rgba(0xAA, 0x33, 0x44, 0xFF);
    map_asset_ref_set(&obj.asset, str_lit("fs:root1/custom_table.png"), 256, 256);
    map_id oid = map_add_object(m, obj_lyr, &obj);
    map_object_free(&obj);
    require(expect_ne(oid, map_id_nil));

    map_id grp_members[2] = { wid, oid };
    require(expect_ne(map_add_group(m, lvl_id, str_lit("Grp"), map_id_nil, grp_members, 2), map_id_nil));

    struct map_light l = map_light_default(map_light_cone);
    l.pos = make_pt(6.0, 4.0);
    l.z = 4.0f;
    map_asset_ref_set(&l.cookie, str_lit("dd:p1/textures/lights/star.png"), 256, 256);
    require(expect_ne(map_add_light(m, lvl_id, &l), map_id_nil));
    map_light_free(&l);

    struct map_text tx = map_text_default();
    tx.pos = make_pt(4.0, 10.0);
    tx.angle = 0.25;
    tx.halo.enabled = true;
    strbuf_set_cstr(&tx.text, "Keep");
    require(expect_ne(map_add_text(m, obj_lyr, &tx), map_id_nil));
    map_text_free(&tx);

    struct dd_test_resolver res_ctx = {0};
    struct io_asset_resolver res = dd_test_make_res(&res_ctx);
    locus_cleanup(strbuf_free) struct strbuf out = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};

    require(io_dd_export_mem(m, &res, &out, &rep));
    expect_gt(res_ctx.pack_meta_calls, 0U);
    expect_ge(rep.warns.len, 5U);
    for (size_t i = 0; i < rep.warns.len; ++i)
        expect_eq(rep.warns.v[i].kind, io_warn_lossy_export);

    // Inspect exported JSON manifest & round-trip via io_dd_import_mem.
    locus_cleanup(json_free) struct json_doc doc = {0};
    require(json_parse_opts(str_lit("exp.json"), strbuf_str(&out),
            (struct json_opts) { .strict = true, .quiet = false }, &doc));
    json_node_t manifest = json_obj_get(
            &doc, json_obj_get(&doc, json_root(&doc), str_lit("header")),
            str_lit("asset_manifest"));
    require(expect_eq(json_len(&doc, manifest), 1U));
    struct str pname = {0};
    expect(json_get_str(&doc, json_arr_at(&doc, manifest, 0), str_lit("name"), &pname));
    expect(str_eq(pname, str_lit("Pack One")));

    struct map *rt = nullptr;
    require(io_dd_import_mem(
            str_lit("roundtrip.dungeondraft_map"), strbuf_str(&out), &res, &rt, nullptr));
    require_not_null(rt);
    expect(map_validate(rt));

    const struct map_level *rl = &rt->levels.v[0];
    expect_eq(rl->areas.len, 1U);
    expect_eq(rl->walls.len, 2U); // standalone wall + baked area wall
    expect_eq(rl->portals.len, 2U);
    expect_eq(rl->paths.len, 1U);
    expect_ge(rl->objects.len, 1U);
    expect_eq(rl->lights.len, 1U);
    expect_near(rl->lights.v[0].intensity, m->levels.v[0].lights.v[0].intensity, 1e-3);
    expect_eq(rl->texts.len, 1U);

    map_free(rt);
    map_free(m);
}

static void t_dd_errors_and_fuzz(void)
{
    static const char *const bad_inputs[] = {
        "",
        "{",
        "[]",
        "{\"world\":{\"format\":2,\"width\":10,\"height\":10,\"levels\":{\"0\":{}}}}",
        "{\"world\":{\"format\":3,\"width\":0,\"height\":10,\"levels\":{\"0\":{}}}}",
        "{\"world\":{\"format\":3,\"width\":5000,\"height\":10,\"levels\":{\"0\":{}}}}",
        "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":[]}}",
        "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":{}}}",
        "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":{\"abc\":{}}}}",
        "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":{\"0\":{\"label\":\"A\"},\"00\":{\"label\":\"B\"}}}}",
    };

    for (size_t i = 0; i < array_len(bad_inputs); ++i) {
        locus_cleanup(io_report_free) struct io_report rep = {0};
        struct map *m = nullptr;
        expect(!io_dd_import_mem(
                str_lit("bad.dungeondraft_map"), make_str_cstr(bad_inputs[i]),
                nullptr, &m, &rep));
        expect_null(m);
        expect_gt(rep.err.len, 0U);
    }

    // Also verify invalid/odd PoolVector2Array is safely skipped without crash.
    static const char bad_vec_src[] =
        "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":{\"0\":{"
        "\"walls\":[{\"points\":\"PoolVector2Array( 1, 2, 3 )\"}],"
        "\"objects\":[{\"position\":\"Vector2( 1 )\"}]"
        "}}}}";
    struct map *m_skip = nullptr;
    require(io_dd_import_mem(
            str_lit("skip.dungeondraft_map"), make_str_cstr(bad_vec_src),
            nullptr, &m_skip, nullptr));
    expect(map_validate(m_skip));
    expect_eq(m_skip->levels.v[0].walls.len, 0U);
    expect_eq(m_skip->levels.v[0].objects.len, 0U);
    map_free(m_skip);

    // Portal with valid point_index=1 but out-of-range wall_distance=500.0 falls back to position.
    static const char ptl_fallback_src[] =
        "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":{\"0\":{"
        "\"walls\":[{\"points\":\"PoolVector2Array( 0, 0, 512, 0, 512, 512 )\","
        "\"portals\":[{\"position\":\"Vector2( 256, 0 )\",\"radius\":64,"
        "\"point_index\":1,\"wall_distance\":500.0,\"closed\":true}]}]}}}}";
    struct map *m_ptl = nullptr;
    require(io_dd_import_mem(
            str_lit("ptl.dungeondraft_map"), make_str_cstr(ptl_fallback_src),
            nullptr, &m_ptl, nullptr));
    require(expect_eq(m_ptl->levels.v[0].portals.len, 1U));
    expect_eq(m_ptl->levels.v[0].portals.v[0].host.seg.ix, 0U);
    expect_near(m_ptl->levels.v[0].portals.v[0].host.seg.t, 0.5, 1e-6);
    map_free(m_ptl);

    // Text box_border_width bounded on import and clamped before llround on export.
    static const char text_bw_src[] =
        "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":{\"0\":{"
        "\"texts\":[{\"text\":\"Hi\",\"position\":\"Vector2( 256, 256 )\","
        "\"box_shape\":1,\"box_border_width\":1e20}]}}}}";
    struct map *m_tb = nullptr;
    require(io_dd_import_mem(
            str_lit("tb.dungeondraft_map"), make_str_cstr(text_bw_src),
            nullptr, &m_tb, nullptr));
    require(expect_eq(m_tb->levels.v[0].texts.len, 1U));
    expect_le(m_tb->levels.v[0].texts.v[0].box.border_w, 1024.0);
    m_tb->levels.v[0].texts.v[0].box.border_w = 1e300;
    locus_cleanup(strbuf_free) struct strbuf tb_exp = {0};
    expect(io_dd_export_mem(m_tb, nullptr, &tb_exp, nullptr));
    map_free(m_tb);

    // 60-layer import + layer 500/1000 deduplication + >64 layers preserving Walls & Labels.
    {
        locus_cleanup(strbuf_free) struct strbuf j60 = {0};
        strbuf_append_cstr(&j60,
                "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":{\"0\":{"
                "\"walls\":[{\"points\":\"PoolVector2Array( 0, 0, 256, 0 )\"}],"
                "\"texts\":[{\"text\":\"T\",\"position\":\"Vector2( 256, 256 )\"}],"
                "\"objects\":[");
        for (int i = 0; i < 58; ++i) {
            strbuf_fmt(&j60, "%s{\"position\":\"Vector2( 256, 256 )\",\"layer\":%d}",
                    i ? "," : "", i + 1);
        }
        strbuf_append_cstr(&j60, "]}}}}");
        struct map *m60 = nullptr;
        require(io_dd_import_mem(
                str_lit("60.dungeondraft_map"), strbuf_str(&j60), nullptr, &m60, nullptr));
        expect(map_validate(m60));
        expect_eq(m60->levels.v[0].layers.len, 60U);
        map_free(m60);
    }
    {
        locus_cleanup(strbuf_free) struct strbuf jcol = {0};
        strbuf_append_cstr(&jcol,
                "{\"world\":{\"format\":3,\"width\":10,\"height\":10,\"levels\":{\"0\":{"
                "\"walls\":[{\"points\":\"PoolVector2Array( 0, 0, 256, 0 )\"}],"
                "\"texts\":[{\"text\":\"T\",\"position\":\"Vector2( 256, 256 )\"}],"
                "\"objects\":[");
        for (int i = 0; i < 66; ++i) {
            int z = (i == 64) ? 500 : ((i == 65) ? 1000 : (i + 1));
            strbuf_fmt(&jcol, "%s{\"position\":\"Vector2( 256, 256 )\",\"layer\":%d}",
                    i ? "," : "", z);
        }
        strbuf_append_cstr(&jcol, "]}}}}");
        struct map *m64 = nullptr;
        require(io_dd_import_mem(
                str_lit("64.dungeondraft_map"), strbuf_str(&jcol), nullptr, &m64, nullptr));
        expect(map_validate(m64));
        const struct map_level *lvl = &m64->levels.v[0];
        expect_eq(lvl->layers.len, map_max_layers);
        expect_ne(lvl->walls.v[0].layer_id, lvl->layers.v[0].id);
        expect_ne(lvl->texts.v[0].layer_id, lvl->layers.v[0].id);
        expect_ne(lvl->walls.v[0].layer_id, lvl->texts.v[0].layer_id);
        // Objects on layer 500 and 1000 share the deduplicated Walls/Labels layers.
        expect_eq(lvl->objects.v[64].layer_id, lvl->walls.v[0].layer_id);
        expect_eq(lvl->objects.v[65].layer_id, lvl->texts.v[0].layer_id);
        map_free(m64);
    }

    // Export overflow guard: valid map with obj.pos = (1e307, 0) fails cleanly with error.
    struct map *m_ovf = map_alloc((struct map_opts) { .name = str_lit("Overflow") });
    require_not_null(m_ovf);
    struct map_object ovf_obj = map_object_default();
    ovf_obj.pos = make_pt(1e307, 0.0);
    expect_ne(map_add_object(m_ovf, m_ovf->levels.v[0].layers.v[0].id, &ovf_obj), map_id_nil);
    map_object_free(&ovf_obj);
    expect(map_validate(m_ovf));

    locus_cleanup(strbuf_free) struct strbuf ovf_out = {0};
    locus_cleanup(io_report_free) struct io_report ovf_rep = {0};
    expect(!io_dd_export_mem(m_ovf, nullptr, &ovf_out, &ovf_rep));
    expect(!strbuf_empty(&ovf_rep.err));
    map_free(m_ovf);
}

static void t_io_dd_fuzz(void)
{
    static const char seed_json[] =
        "{\"header\":{\"asset_manifest\":[]},\"world\":{\"format\":3,\"width\":12,"
        "\"height\":10,\"grid\":{\"color\":\"7f000000\",\"texture\":\"line.png\"},"
        "\"levels\":{\"0\":{\"label\":\"G\",\"walls\":[{\"points\":\"PoolVector2Array( 0, 0, 256, 0 )\",\"portals\":[{\"position\":\"Vector2( 128, 0 )\",\"radius\":64,\"point_index\":0,\"wall_distance\":0.5,\"closed\":true}]}],"
        "\"objects\":[{\"position\":\"Vector2( 256, 256 )\",\"scale\":\"Vector2( 1, 1 )\",\"texture\":\"res://textures/objects/a.png\"}]}}}}";

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        const uint8_t *in = nullptr;
        size_t len = 0;
        uint8_t buf[1024] = {0};

        if (test_fuzz_input(&fz, &in, &len)) {
            struct map *m = nullptr;
            locus_cleanup(io_report_free) struct io_report rep = {0};
            if (io_dd_import_mem(str_lit("fuzz.dungeondraft_map"),
                    make_str((const char *) in, len), nullptr, &m, &rep))
            {
                expect(map_validate(m));
                locus_cleanup(strbuf_free) struct strbuf out = {0};
                expect(io_dd_export_mem(m, nullptr, &out, nullptr));
                map_free(m);
            }
            continue;
        }

        if (test_fuzz_bool(&fz) && sizeof(seed_json) - 1 < sizeof(buf)) {
            memcpy(buf, seed_json, sizeof(seed_json) - 1);
            len = test_fuzz_mutate(&fz, buf, sizeof(seed_json) - 1, sizeof(buf));
        }
        else {
            len = test_fuzz_len(&fz, 0, sizeof(buf));
            test_fuzz_bytes(&fz, buf, len);
        }

        struct map *m = nullptr;
        locus_cleanup(io_report_free) struct io_report rep = {0};
        if (io_dd_import_mem(str_lit("fuzz.dungeondraft_map"),
                make_str((const char *) buf, len), nullptr, &m, &rep))
        {
            expect(map_validate(m));
            locus_cleanup(strbuf_free) struct strbuf out = {0};
            expect(io_dd_export_mem(m, nullptr, &out, nullptr));
            map_free(m);
        }
    }
}


static bool dd_test_any_area_contains(const struct map_level *lvl, struct pt p)
{
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        locus_cleanup(map_area_geom_free) struct map_area_geom g = {0};
        if (!map_area_eval_geom(&lvl->areas.v[i], 0.0, &g)) continue;
        if (poly_contains(&g.poly, p)) return true;
    }
    return false;
}

static double dd_test_total_area(const struct map_level *lvl)
{
    double sum = 0.0;
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        locus_cleanup(map_area_geom_free) struct map_area_geom g = {0};
        if (map_area_eval_geom(&lvl->areas.v[i], 0.0, &g))
            sum += poly_area(&g.poly);
    }
    return sum;
}

static void t_dd_export_area_holes(void)
{
    // 1. Donut area (outer 10x10 minus 4x4 hole = 84) with border off -> split into >= 2 hole-free DD patterns, 0 warnings.
    struct map *m = map_alloc((struct map_opts) { .name = str_lit("Holes") });
    const struct map_level *lvl = map_active_level_c(m);
    map_id floor_lid = lvl->layers.v[0].id;

    locus_cleanup(map_area_free) struct map_area donut = map_area_default();
    locus_cleanup(map_curve_free) struct map_curve c = {0};
    expect(map_area_shape_rect(make_pt(0.0, 0.0), make_pt(10.0, 10.0), &c));
    require(expect_ne(map_area_add_ring(&donut, &c), map_area_ring_nil));
    expect(map_area_shape_rect(make_pt(3.0, 3.0), make_pt(7.0, 7.0), &c));
    require(expect_ne(map_area_add_ring(&donut, &c), map_area_ring_nil));
    map_id aid = map_add_area(m, lvl->id, &donut);
    require(expect_ne(aid, map_id_nil));

    locus_cleanup(map_area_op_free) struct map_area_op op = map_area_op_default(map_area_op_floor);
    map_asset_ref_set(&op.floor.asset, str_lit("dd:default/textures/patterns/stone.png"), 256, 256);
    op.floor.border.enabled = false;
    require(expect_ne(map_add_area_op(m, aid, floor_lid, &op), map_id_nil));

    locus_cleanup(strbuf_free) struct strbuf json = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};
    expect(io_dd_export_mem(m, nullptr, &json, &rep));
    expect_eq(rep.warns.len, 0U);

    struct map *rt = nullptr;
    expect(io_dd_import_mem(str_lit("holes.dungeondraft_map"), strbuf_str(&json), nullptr, &rt, nullptr));
    const struct map_level *rlvl = map_active_level_c(rt);
    require_not_null(rlvl);
    expect_ge(rlvl->areas.len, 2U);
    expect_near(dd_test_total_area(rlvl), 84.0, 1e-2);
    expect(!dd_test_any_area_contains(rlvl, make_pt(5.0, 5.0)));
    expect(dd_test_any_area_contains(rlvl, make_pt(1.5, 5.0)));
    expect(dd_test_any_area_contains(rlvl, make_pt(8.5, 5.0)));
    expect(dd_test_any_area_contains(rlvl, make_pt(5.0, 1.5)));
    expect(dd_test_any_area_contains(rlvl, make_pt(5.0, 8.5)));
    map_free(rt);
    map_free(m);

    // 2. Multi-hole + island-in-hole (12x12 - 4x8 - 2x8 + 2x4 = 104) with border enabled -> splits + outline warning.
    m = map_alloc((struct map_opts) { .name = str_lit("MultiHole") });
    lvl = map_active_level_c(m);
    floor_lid = lvl->layers.v[0].id;

    locus_cleanup(map_area_free) struct map_area mh = map_area_default();
    expect(map_area_shape_rect(make_pt(0.0, 0.0), make_pt(12.0, 12.0), &c));
    require(expect_ne(map_area_add_ring(&mh, &c), map_area_ring_nil));
    expect(map_area_shape_rect(make_pt(2.0, 2.0), make_pt(6.0, 10.0), &c));
    require(expect_ne(map_area_add_ring(&mh, &c), map_area_ring_nil));
    expect(map_area_shape_rect(make_pt(8.0, 2.0), make_pt(10.0, 10.0), &c));
    require(expect_ne(map_area_add_ring(&mh, &c), map_area_ring_nil));
    expect(map_area_shape_rect(make_pt(3.0, 4.0), make_pt(5.0, 8.0), &c));
    require(expect_ne(map_area_add_ring(&mh, &c), map_area_ring_nil));
    aid = map_add_area(m, lvl->id, &mh);
    require(expect_ne(aid, map_id_nil));

    op.floor.border.enabled = true;
    require(expect_ne(map_add_area_op(m, aid, floor_lid, &op), map_id_nil));

    io_report_free(&rep);
    expect(io_dd_export_mem(m, nullptr, &json, &rep));
    expect_gt(rep.warns.len, 0U);

    rt = nullptr;
    expect(io_dd_import_mem(str_lit("mhole.dungeondraft_map"), strbuf_str(&json), nullptr, &rt, nullptr));
    rlvl = map_active_level_c(rt);
    require_not_null(rlvl);
    expect_ge(rlvl->areas.len, 3U);
    expect_near(dd_test_total_area(rlvl), 104.0, 1e-2);
    expect(!dd_test_any_area_contains(rlvl, make_pt(2.5, 5.0)));
    expect(!dd_test_any_area_contains(rlvl, make_pt(9.0, 5.0)));
    expect(dd_test_any_area_contains(rlvl, make_pt(4.0, 6.0)));
    expect(dd_test_any_area_contains(rlvl, make_pt(1.0, 6.0)));
    map_free(rt);
    map_free(m);
}

static bool dd_test_bad_resolve_dd(
        void *, struct str pack_id, struct str rel_path,
        struct io_dd_asset_match *out)
{
    if (str_eq(pack_id, str_lit("p1")))
        strbuf_set_cstr(out->uri, "dd:p1/textures/objects/bad\n.png");
    else if (str_empty(pack_id) && str_eq(rel_path, str_lit("textures/objects/chair.png")))
        strbuf_set_cstr(out->uri, "dd:stock/textures/objects/bad\t.png");
    else
        return false;
    out->w = 64;
    out->h = 64;
    return true;
}

static void t_dd_review_regressions(void)
{
    // 1. Layer 900 imports with shadow_h == 0.0 and round-trips to 900; extreme light rotation
    //    stays finite; ASCII control chars in DD asset URI are rejected before saving .locus.
    static constexpr char j1[] =
        "{"
        "  \"header\": {\"version\": 3},"
        "  \"world\": {"
        "    \"format\": 3, \"width\": 10, \"height\": 10,"
        "    \"levels\": {"
        "      \"0\": {"
        "        \"label\": \"L0\","
        "        \"layers\": {\"900\": \"Above Roofs\"},"
        "        \"objects\": ["
        "          {\"position\": \"Vector2(512, 512)\", \"layer\": 900, \"texture\": \"res://textures/objects/a\\nb.png\"}"
        "        ],"
        "        \"lights\": ["
        "          {\"position\": \"Vector2(512, 512)\", \"range\": 4.0, \"intensity\": 1.0, \"rotation\": 1e300, \"color\": \"ffffffff\"}"
        "        ]"
        "      }"
        "    }"
        "  }"
        "}";

    struct map *m = nullptr;
    locus_cleanup(io_report_free) struct io_report rep = {0};
    require(io_dd_import_mem(
            str_lit("rev.dungeondraft_map"), make_str(j1, sizeof(j1) - 1), nullptr, &m, &rep));
    const struct map_level *lvl = map_active_level_c(m);
    require_not_null(lvl);

    const struct map_layer *l900 = nullptr;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (str_eq(strbuf_str(&lvl->layers.v[i].name), str_lit("Above Roofs"))) {
            l900 = &lvl->layers.v[i];
            break;
        }
    }
    require_not_null(l900);
    expect_near(l900->shadow_h, 0.0, 1e-9);
    require(expect_eq(lvl->objects.len, 1U));
    expect_eq(lvl->objects.v[0].asset.uri.len, 0U);
    require(expect_eq(lvl->lights.len, 1U));
    expect(isfinite(lvl->lights.v[0].angle));

    locus_cleanup(strbuf_free) struct strbuf saved_locus = {0};
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {0}, &saved_locus, nullptr));
    struct io_locus_load_out rt_out = {0};
    expect(io_locus_load_mem(str_lit("rev.locus"), strbuf_str(&saved_locus), &rt_out, nullptr));
    map_free(rt_out.map);

    locus_cleanup(strbuf_free) struct strbuf exp_dd = {0};
    expect(io_dd_export_mem(m, nullptr, &exp_dd, nullptr));
    expect_not_null(strstr(strbuf_cstr(&exp_dd), "\"900\""));
    map_free(m);

    // 2. > 64 active DD layers fall back to nearest layer with warning instead of dropping entities.
    locus_cleanup(strbuf_free) struct strbuf j2 = {0};
    strbuf_append_cstr(&j2,
            "{\"header\":{\"version\":3},\"world\":{\"format\":3,\"width\":8,\"height\":8,"
            "\"levels\":{\"0\":{\"label\":\"Many\",\"layers\":{");
    for (int z = 0; z < 66; ++z) {
        if (z > 0) strbuf_push(&j2, ',');
        strbuf_fmt(&j2, "\"%d\":\"L%d\"", z * 10, z);
    }
    strbuf_append_cstr(&j2, "},\"objects\":[");
    for (int z = 0; z < 66; ++z) {
        if (z > 0) strbuf_push(&j2, ',');
        strbuf_fmt(&j2,
                "{\"position\":\"Vector2(256, 256)\",\"layer\":%d,"
                "\"texture\":\"res://textures/objects/crate.png\"}", z * 10);
    }
    strbuf_append_cstr(&j2, "]}}}}");

    io_report_free(&rep);
    m = nullptr;
    require(io_dd_import_mem(str_lit("many.dungeondraft_map"), strbuf_str(&j2), nullptr, &m, &rep));
    lvl = map_active_level_c(m);
    require_not_null(lvl);
    expect_eq(lvl->layers.len, map_max_layers);
    expect_eq(lvl->objects.len, 66U);
    expect_gt(rep.warns.len, 0U);
    map_free(m);

    // 3. Path with extreme coordinates (-1e308, 0) and (+1e308, 0) re-exports cleanly
    //    by falling back to origin (0, 0) instead of failing on pt_sub overflow.
    static constexpr char j_ext_path[] =
        "{\"header\":{\"version\":3},\"world\":{\"format\":3,\"width\":10,\"height\":10,"
        "\"levels\":{\"0\":{\"label\":\"L0\",\"paths\":[{"
        "\"position\":\"Vector2( 0, 0 )\",\"rotation\":0,\"scale\":\"Vector2( 1, 1 )\","
        "\"edit_points\":\"PoolVector2Array( -1e308, 0, 1e308, 0 )\","
        "\"smoothness\":0,\"width\":128,\"layer\":100}]}}}}";
    io_report_free(&rep);
    m = nullptr;
    require(io_dd_import_mem(
            str_lit("ext_path.dungeondraft_map"),
            make_str(j_ext_path, sizeof(j_ext_path) - 1), nullptr, &m, &rep));
    require(expect_eq(m->levels.v[0].paths.len, 1U));
    locus_cleanup(strbuf_free) struct strbuf ext_exp = {0};
    expect(io_dd_export_mem(m, nullptr, &ext_exp, &rep));
    expect(strbuf_empty(&rep.err));

    locus_cleanup(json_free) struct json_doc ext_doc = {0};
    require(json_parse_opts(str_lit("ext_exp.json"), strbuf_str(&ext_exp),
            (struct json_opts) { .strict = true, .quiet = false }, &ext_doc));
    json_node_t ext_lvl0 = json_obj_get(&ext_doc,
            json_obj_get(&ext_doc, json_obj_get(&ext_doc, json_root(&ext_doc), str_lit("world")),
                    str_lit("levels")),
            str_lit("0"));
    json_node_t ext_paths = json_obj_get(&ext_doc, ext_lvl0, str_lit("paths"));
    require(expect_eq(json_len(&ext_doc, ext_paths), 1U));
    struct str ext_pos = {0};
    expect(json_get_str(&ext_doc, json_arr_at(&ext_doc, ext_paths, 0), str_lit("position"), &ext_pos));
    expect(str_eq(ext_pos, str_lit("Vector2( 0, 0 )")));
    map_free(m);

    // 4. Resolver returning control bytes (< 0x20) in match.uri is rejected so .locus save succeeds.
    static constexpr char j_bad_res[] =
        "{\"header\":{\"version\":3},\"world\":{\"format\":3,\"width\":10,\"height\":10,"
        "\"levels\":{\"0\":{\"label\":\"L0\",\"objects\":["
        "{\"position\":\"Vector2(256, 256)\",\"texture\":\"res://packs/p1/textures/objects/chair.png\"},"
        "{\"position\":\"Vector2(512, 256)\",\"texture\":\"res://textures/objects/chair.png\"}"
        "]}}}}";
    struct io_asset_resolver bad_res = { .resolve_dd = dd_test_bad_resolve_dd };
    io_report_free(&rep);
    m = nullptr;
    require(io_dd_import_mem(
            str_lit("bad_res.dungeondraft_map"),
            make_str(j_bad_res, sizeof(j_bad_res) - 1), &bad_res, &m, &rep));
    require(expect_eq(m->levels.v[0].objects.len, 2U));
    expect_str_eq(strbuf_cstr(&m->levels.v[0].objects.v[0].asset.uri),
            "dd:p1/textures/objects/chair.png");
    expect_str_eq(strbuf_cstr(&m->levels.v[0].objects.v[1].asset.uri),
            "res://textures/objects/chair.png");
    locus_cleanup(strbuf_free) struct strbuf bad_res_locus = {0};
    expect(io_locus_save_mem(m, (struct io_locus_save_opts) {0}, &bad_res_locus, &rep));
    map_free(m);
}

static void t_dd_export_brush_warning(void)
{
    struct map *m = map_alloc((struct map_opts) { .name = str_lit("BrushDD") });
    require_not_null(m);

    map_id lvl2 = map_add_level(m, str_lit("Upper"), 1);
    require(expect_ne(lvl2, map_id_nil));

    for (size_t i = 0; i < m->levels.len; ++i) {
        map_id lyr = m->levels.v[i].layers.v[0].id;
        locus_cleanup(map_brush_free) struct map_brush br = map_brush_default();
        map_asset_ref_set(&br.asset, str_lit("dd:p_brush/textures/floors/mud.png"), 256, 256);
        struct map_brush_chunk *c = map_brush_chunk_ensure(&br, 0, 0);
        require_not_null(c);
        c->px[0] = 180;
        (void) map_brush_chunk_recount(c);
        expect_ne(map_add_brush(m, lyr, &br), map_id_nil);
    }

    locus_cleanup(strbuf_free) struct strbuf out = {0};
    locus_cleanup(io_report_free) struct io_report rep = {0};
    require(io_dd_export_mem(m, nullptr, &out, &rep));

    // Emitted once per export across both levels, and brush pack is omitted from asset_manifest.
    require(expect_eq(rep.warns.len, 1U));
    expect_eq(rep.warns.v[0].kind, io_warn_unsupported_feature);
    expect_eq(rep.warns.v[0].count, 1U);

    locus_cleanup(json_free) struct json_doc doc = {0};
    require(json_parse_opts(str_lit("brush_dd.json"), strbuf_str(&out),
            (struct json_opts) { .strict = true, .quiet = false }, &doc));
    json_node_t manifest = json_obj_get(
            &doc, json_obj_get(&doc, json_root(&doc), str_lit("header")),
            str_lit("asset_manifest"));
    expect_eq(json_len(&doc, manifest), 0U);
    map_free(m);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case dd_tests[] = {
    test_case(dd_import_entities_and_layers),
    test_case(dd_import_hex_and_unsupported),
    test_case(dd_export_and_roundtrip),
    test_case(dd_export_area_holes),
    test_case(dd_review_regressions),
    test_case(dd_errors_and_fuzz),
    test_case(dd_export_brush_warning),
    test_fuzz_case(io_dd_fuzz),
};
