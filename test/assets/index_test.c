/* index_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void index_rehash_blob(struct strbuf *blob)
{
    struct assets_idx_hdr hdr = {0};
    memcpy(&hdr, blob->str, sizeof(hdr));
    hdr.payload_hash = 0;

    hash_val h = hash_bytes(hash_init(), &hdr, sizeof(hdr));
    if (blob->len > sizeof(hdr))
        h = hash_bytes(h, blob->str + sizeof(hdr), blob->len - sizeof(hdr));

    hdr.payload_hash = (uint64_t) h;
    memcpy(blob->str, &hdr, sizeof(hdr));
}

static void index_build_sample(struct assets_catalog_builder *b)
{
    *b = (struct assets_catalog_builder) {0};

    // Packs
    struct assets_pack_rec p0 = {
        .pack_id = assets_builder_add_str(b, str_lit("pack_dungeon")),
        .name = assets_builder_add_str(b, str_lit("Dungeon Essentials")),
        .author = assets_builder_add_str(b, str_lit("Locus")),
        .version = assets_builder_add_str(b, str_lit("1.0")),
        .disk_path = assets_builder_add_str(b, str_lit("/packs/dungeon.dungeondraft_pack")),
        .color = { .min_redness = 0.25f, .red_tolerance = 0.1f, .min_saturation = 0.2f },
        .root_ix = 0,
        .entry_count = 2,
        .has_color = 1,
        .is_pack_file = 1,
    };
    struct assets_pack_rec p1 = {
        .pack_id = assets_builder_add_str(b, str_lit("loose_root")),
        .name = assets_builder_add_str(b, str_lit("Loose Root")),
        .author = assets_builder_add_str(b, str_lit("Local")),
        .version = assets_builder_add_str(b, str_lit("")),
        .disk_path = assets_builder_add_str(b, str_lit("/assets")),
        .root_ix = 1,
        .entry_count = 1,
        .is_pack_file = 0,
    };
    arr_push(&b->packs, p0);
    arr_push(&b->packs, p1);

    // Tags (mixed case + duplicate checks interning)
    uint32_t t_wall = assets_builder_intern_tag(b, str_lit("Wall"));
    uint32_t t_stone = assets_builder_intern_tag(b, str_lit("STONE"));
    uint32_t t_stone2 = assets_builder_intern_tag(b, str_lit("  stone "));
    uint32_t t_wood = assets_builder_intern_tag(b, str_lit("wood"));
    expect_eq(t_stone, t_stone2);
    expect_eq(assets_builder_intern_tag(b, str_lit("   ")), UINT32_MAX);

    // Asset tags: e0=[wall, stone], e1=[wall], e2=[stone, wood]
    arr_push(&b->asset_tags, t_wall);
    arr_push(&b->asset_tags, t_stone);
    arr_push(&b->asset_tags, t_wall);
    arr_push(&b->asset_tags, t_stone);
    arr_push(&b->asset_tags, t_wood);

    // URIs & IDs
    struct str u0 = str_lit("dd:pack_dungeon/textures/walls/stone_wall.png");
    struct str u1 = str_lit("dd:pack_dungeon/textures/walls/stone_wall_end.png");
    struct str u2 = str_lit("fs:loose_root/objects/crate.webp");
    asset_id id0 = assets_uri_id(u0);
    asset_id id1 = assets_uri_id(u1);
    asset_id id2 = assets_uri_id(u2);

    // Links: e0 <-> e1
    arr_push(&b->links, (struct assets_link) { .target = id1, .kind = asset_link_wall_end });
    arr_push(&b->links, (struct assets_link) { .target = id0, .kind = asset_link_wall_end });

    struct assets_entry_rec e0 = {
        .id = id0,
        .uri = assets_builder_add_str(b, u0),
        .name = assets_builder_add_str(b, str_lit("stone_wall")),
        .rel_path = assets_builder_add_str(b, str_lit("textures/walls/stone_wall.png")),
        .disk_path = assets_builder_add_str(b, str_lit("/packs/dungeon.dungeondraft_pack")),
        .pck = { .off = 1024, .size = 4096 },
        .pack_ix = 0,
        .w = 256,
        .h = 64,
        .tags = { .off = 0, .len = 2 },
        .links = { .off = 0, .len = 1 },
        .kind = asset_kind_wall,
        .flags = asset_flag_from_pack | asset_flag_colorable,
    };
    struct assets_entry_rec e1 = {
        .id = id1,
        .uri = assets_builder_add_str(b, u1),
        .name = assets_builder_add_str(b, str_lit("stone_wall_end")),
        .rel_path = assets_builder_add_str(b, str_lit("textures/walls/stone_wall_end.png")),
        .disk_path = assets_builder_add_str(b, str_lit("/packs/dungeon.dungeondraft_pack")),
        .pck = { .off = 5120, .size = 1024 },
        .pack_ix = 0,
        .w = 64,
        .h = 64,
        .tags = { .off = 2, .len = 1 },
        .links = { .off = 1, .len = 1 },
        .kind = asset_kind_wall,
        .flags = asset_flag_from_pack | asset_flag_wall_end,
    };
    struct assets_entry_rec e2 = {
        .id = id2,
        .uri = assets_builder_add_str(b, u2),
        .name = assets_builder_add_str(b, str_lit("crate")),
        .rel_path = assets_builder_add_str(b, str_lit("objects/crate.webp")),
        .disk_path = assets_builder_add_str(b, str_lit("/assets/objects/crate.webp")),
        .pack_ix = 1,
        .w = 128,
        .h = 128,
        .tags = { .off = 3, .len = 2 },
        .kind = asset_kind_object,
        .flags = asset_flag_nil,
    };
    arr_push(&b->entries, e0);
    arr_push(&b->entries, e1);
    arr_push(&b->entries, e2);

    arr_push(&b->sources, (struct assets_source_stamp) {
        .path = assets_builder_add_str(b, str_lit("/packs/dungeon.dungeondraft_pack")),
        .size = 65536,
        .mtime = 1700000000,
        .pack_ix = 0,
        .entries = { .start = 0, .count = 2 },
        .is_pack_file = 1,
    });
    arr_push(&b->sources, (struct assets_source_stamp) {
        .path = assets_builder_add_str(b, str_lit("/assets/objects/crate.webp")),
        .size = 2048,
        .mtime = 1700000123,
        .pack_ix = 1,
        .entries = { .start = 2, .count = 1 },
        .is_pack_file = 0,
    });
}

static void index_check_catalog(struct test_loc loc, const struct assets_catalog *cat)
{
    test_scope_push(loc, "entries=%u", cat->entries.len);

    expect_eq(cat->sources.len, 2U);
    expect_eq(cat->packs.len, 2U);
    expect_eq(cat->entries.len, 3U);
    expect_eq(cat->tags.len, 3U);
    expect_eq(cat->asset_tags.len, 5U);
    expect_eq(cat->links.len, 2U);
    require(cat->sources.len == 2U && cat->packs.len == 2U && cat->entries.len == 3U
         && cat->tags.len == 3U && cat->asset_tags.len == 5U && cat->links.len == 2U);

    struct str u0 = str_lit("dd:pack_dungeon/textures/walls/stone_wall.png");
    const struct assets_entry_rec *found0 = assets_catalog_find(cat, assets_uri_id(u0));
    require_not_null(found0);
    expect(str_eq(assets_catalog_str(cat, found0->name), str_lit("stone_wall")));
    expect(str_eq(assets_catalog_str(cat, found0->uri), u0));
    expect_null(assets_catalog_find(cat, asset_id_nil));
    expect_null(assets_catalog_find(cat, 0xDEADBEEFULL));

    uint32_t p_ix = assets_catalog_find_pack(cat, str_lit("pack_dungeon"));
    expect_eq(p_ix, 0U);
    expect_eq(assets_catalog_find_pack(cat, str_lit("loose_root")), 1U);
    expect_eq(assets_catalog_find_pack(cat, str_lit("missing")), UINT32_MAX);

    uint32_t t_wall = assets_catalog_find_tag(cat, str_lit("WALL"));
    uint32_t t_stone = assets_catalog_find_tag(cat, str_lit("stone"));
    uint32_t t_wood = assets_catalog_find_tag(cat, str_lit("Wood"));
    expect_eq(t_wall, 0U);
    expect_eq(t_stone, 1U);
    expect_eq(t_wood, 2U);
    expect_eq(assets_catalog_find_tag(cat, str_lit("nope")), UINT32_MAX);

    struct assets_range rw = cat->tag_idx.ranges.v[t_wall];
    expect_eq(rw.len, 2U);
    require(rw.len == 2U);
    expect_eq(cat->tag_idx.postings.v[rw.off + 0], 0U);
    expect_eq(cat->tag_idx.postings.v[rw.off + 1], 1U);

    struct assets_range rs = cat->tag_idx.ranges.v[t_stone];
    expect_eq(rs.len, 2U);
    require(rs.len == 2U);
    expect_eq(cat->tag_idx.postings.v[rs.off + 0], 0U);
    expect_eq(cat->tag_idx.postings.v[rs.off + 1], 2U);

    struct assets_range rwd = cat->tag_idx.ranges.v[t_wood];
    expect_eq(rwd.len, 1U);
    require(rwd.len == 1U);
    expect_eq(cat->tag_idx.postings.v[rwd.off], 2U);

    test_scope_pop();
}

static void index_check_invalid_blob(
        struct test_loc loc, const char *label, const void *data, size_t len)
{
    test_scope_push(loc, "case=%s len=%zu", label, len);
    test_stderr_clear();

    struct assets_catalog cat = {0};
    expect(!assets_idx_open_mem(data, len, &cat));
    expect_null(cat.map.ptr);
    expect_null(cat.owned.str);
    expect_null(cat.entries.v);
    expect_eq(cat.entries.len, 0U);
    expect_eq(cat.by_id.len, 0U);

    char err[64] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    assets_catalog_free(&cat);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// tests
// -----------------------------------------------------------------------------

static void t_index_roundtrip_and_mmap(void)
{
    expect_ne(assets_uri_id(str_lit("")), asset_id_nil);
    expect_ne(assets_uri_id(str_lit("dd:a/b.png")), assets_uri_id(str_lit("dd:a/c.png")));

    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    index_build_sample(&b);

    // 1. In-memory encode -> open_mem
    locus_cleanup(strbuf_free) struct strbuf encoded = {0};
    require(assets_idx_encode(&b, &encoded));
    expect_eq(encoded.len % 8U, 0U);

    locus_cleanup(assets_catalog_free) struct assets_catalog mem_cat = {0};
    require(assets_idx_open_mem(encoded.str, encoded.len, &mem_cat));
    expect_null(mem_cat.map.ptr);
    expect_not_null(mem_cat.owned.str);
    index_check_catalog(test_loc_here(), &mem_cat);

    // 2. Disk save (nested dir creation) -> mmap open
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_idx_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf idx_path = {0};
    path_join(&idx_path, make_str_cstr(dir.path), str_lit("cache/sub/assets.idx"));
    require(assets_idx_save(&b, strbuf_str(&idx_path)));

    locus_cleanup(assets_catalog_free) struct assets_catalog map_cat = {0};
    require(assets_idx_open(strbuf_str(&idx_path), &map_cat));
    require_not_null(map_cat.map.ptr);
    expect_null(map_cat.owned.str);

    uintptr_t lo = (uintptr_t) map_cat.map.ptr;
    uintptr_t hi = lo + map_cat.map.len;
    expect((uintptr_t) map_cat.sources.v >= lo && (uintptr_t) map_cat.sources.v < hi);
    expect((uintptr_t) map_cat.packs.v >= lo && (uintptr_t) map_cat.packs.v < hi);
    expect((uintptr_t) map_cat.entries.v >= lo && (uintptr_t) map_cat.entries.v < hi);
    expect((uintptr_t) map_cat.tags.v >= lo && (uintptr_t) map_cat.tags.v < hi);
    expect((uintptr_t) map_cat.asset_tags.v >= lo && (uintptr_t) map_cat.asset_tags.v < hi);
    expect((uintptr_t) map_cat.links.v >= lo && (uintptr_t) map_cat.links.v < hi);
    expect((uintptr_t) map_cat.pool.str >= lo && (uintptr_t) map_cat.pool.str < hi);
    index_check_catalog(test_loc_here(), &map_cat);

    // 3. Apply cfg overlay without touching mmap pages
    locus_cleanup(assets_cfg_free) struct assets_cfg cfg = {0};
    assets_cfg_init(&cfg, str_nil());
    assets_cfg_set_pack_disabled(&cfg, str_lit("pack_dungeon"), true);
    assets_catalog_apply_cfg(&map_cat, &cfg);
    expect(assets_catalog_pack_disabled(&map_cat, 0U));
    expect(!assets_catalog_pack_disabled(&map_cat, 1U));

    assets_cfg_set_pack_disabled(&cfg, str_lit("pack_dungeon"), false);
    assets_catalog_apply_cfg(&map_cat, &cfg);
    expect(!assets_catalog_pack_disabled(&map_cat, 0U));
    expect(!assets_catalog_pack_disabled(&map_cat, 1U));
}

static void t_index_validation_errors(void)
{
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    index_build_sample(&b);

    locus_cleanup(strbuf_free) struct strbuf base = {0};
    require(assets_idx_encode(&b, &base));

    index_check_invalid_blob(test_loc_here(), "null", nullptr, 0);
    index_check_invalid_blob(test_loc_here(), "short", base.str, sizeof(struct assets_idx_hdr) - 1);

    locus_cleanup(strbuf_free) struct strbuf mut = strbuf_clone(&base);
    struct assets_idx_hdr hdr = {0};

    // Magic, version, file_size, & payload_hash failures
    memcpy(&hdr, mut.str, sizeof(hdr));
    hdr.magic = 0x12345678U;
    memcpy(mut.str, &hdr, sizeof(hdr));
    index_check_invalid_blob(test_loc_here(), "bad_magic", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    hdr.version = 2U;
    memcpy(mut.str, &hdr, sizeof(hdr));
    index_check_invalid_blob(test_loc_here(), "bad_version", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    hdr.file_size -= 1U;
    memcpy(mut.str, &hdr, sizeof(hdr));
    index_check_invalid_blob(test_loc_here(), "bad_file_size", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    mut.str[mut.len - 1U] ^= 0x01;
    index_check_invalid_blob(test_loc_here(), "bad_checksum", mut.str, mut.len);

    // Alignment, overlap, & section size overflow (with valid recomputed hash)
    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    hdr.packs.off += 4U;
    memcpy(mut.str, &hdr, sizeof(hdr));
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "unaligned_sec", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    hdr.packs.off = hdr.sources.off;
    memcpy(mut.str, &hdr, sizeof(hdr));
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "overlap_sec", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    hdr.entries.len = UINT32_MAX;
    memcpy(mut.str, &hdr, sizeof(hdr));
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "sec_mul_overflow", mut.str, mut.len);

    // Record-level OOB & invariant checks (with valid recomputed hash)
    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    struct assets_entry_rec *entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    entries[0].id = 0;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "zero_entry_id", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    entries[1].id = entries[0].id;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "dup_entry_id", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    entries[0].name.off = hdr.pool.len;
    entries[0].name.len = 1U;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "str_ref_oob", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    entries[0].pack_ix = hdr.packs.len;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "pack_ix_oob", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    entries[0].kind = asset_kind_len;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "kind_oob", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    struct assets_pack_rec *packs_oob = (struct assets_pack_rec *) (mut.str + hdr.packs.off);
    packs_oob[0].entry_count = hdr.entries.len + 1U;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "pack_entry_count_oob", mut.str, mut.len);

    // Swapped/mismatched pack.entry_count whose sum still equals entries.len must be rejected.
    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    struct assets_pack_rec *packs_swap = (struct assets_pack_rec *) (mut.str + hdr.packs.off);
    packs_swap[0].entry_count = 1U;
    packs_swap[1].entry_count = 2U;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "pack_entry_count_mismatch", mut.str, mut.len);

    // Duplicate tag ID within a single entry's tag range must be rejected.
    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    uint32_t *atags_dup = (uint32_t *) (mut.str + hdr.asset_tags.off);
    entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    require(expect_ge(entries[0].tags.len, 2U));
    atags_dup[entries[0].tags.off + 1U] = atags_dup[entries[0].tags.off];
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "entry_dup_tag", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    entries[0].tags.off = UINT32_MAX;
    entries[0].tags.len = 2U;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "tag_slice_overflow", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    entries[2].tags.off = 0U;
    entries[2].tags.len = hdr.asset_tags.len; // sum(tag_len) > asset_tags.len
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "tag_refs_oom_guard", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    uint32_t *atags = (uint32_t *) (mut.str + hdr.asset_tags.off);
    atags[0] = hdr.tags.len;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "asset_tag_oob", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    struct assets_link *links = (struct assets_link *) (mut.str + hdr.links.off);
    links[0].target = 0;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "link_target_zero", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    links = (struct assets_link *) (mut.str + hdr.links.off);
    links[0].kind = asset_link_len;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "link_kind_oob", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    struct assets_source_stamp *srcs = (struct assets_source_stamp *) (mut.str + hdr.sources.off);
    srcs[0].entries.start = hdr.entries.len;
    srcs[0].entries.count = 1U;
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "source_entries_oob", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    entries = (struct assets_entry_rec *) (mut.str + hdr.entries.off);
    mut.str[hdr.pool.off + entries[0].uri.off] = '\n';
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "entry_uri_ctrl", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&base));
    memcpy(&hdr, mut.str, sizeof(hdr));
    struct assets_pack_rec *packs_ctrl = (struct assets_pack_rec *) (mut.str + hdr.packs.off);
    mut.str[hdr.pool.off + packs_ctrl[0].pack_id.off] = '\x01';
    index_rehash_blob(&mut);
    index_check_invalid_blob(test_loc_here(), "pack_id_ctrl", mut.str, mut.len);

    static const struct { const char *label; float val; size_t field; } bad_floats[] = {
        { "pack_nan_redness",   NAN,       0 },
        { "pack_inf_tolerance", INFINITY,  1 },
        { "pack_ninf_sat",      -INFINITY, 2 },
    };
    for (size_t i = 0; i < array_len(bad_floats); ++i) {
        strbuf_set(&mut, strbuf_str(&base));
        memcpy(&hdr, mut.str, sizeof(hdr));
        struct assets_pack_rec *packs = (struct assets_pack_rec *) (mut.str + hdr.packs.off);
        if (bad_floats[i].field == 0) packs[0].color.min_redness = bad_floats[i].val;
        else if (bad_floats[i].field == 1) packs[0].color.red_tolerance = bad_floats[i].val;
        else packs[0].color.min_saturation = bad_floats[i].val;
        index_rehash_blob(&mut);
        index_check_invalid_blob(test_loc_here(), bad_floats[i].label, mut.str, mut.len);
    }

    // Missing file on disk fails cleanly
    locus_cleanup(assets_catalog_free) struct assets_catalog cat = {0};
    expect(!assets_idx_open(str_lit("/tmp/missing_locus_idx_12345.idx"), &cat));
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void index_fuzz_check_bytes(
        struct test_loc loc, const uint8_t *data, size_t len)
{
    test_scope_push(loc, "len=%zu", len);
    struct assets_catalog cat = {0};

    bool ok = assets_idx_open_mem(data, len, &cat);
    char err[64] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);

    if (!ok) {
        expect_null(cat.map.ptr);
        expect_null(cat.owned.str);
        expect_null(cat.entries.v);
        expect_eq(cat.entries.len, 0U);
        expect_eq(cat.by_id.len, 0U);
        assets_catalog_free(&cat);
        test_scope_pop();
        return;
    }

    for (uint32_t i = 0; i < cat.entries.len; ++i) {
        const struct assets_entry_rec *e = &cat.entries.v[i];
        expect_ne(e->id, asset_id_nil);
        expect_eq(assets_catalog_find(&cat, e->id), e);
        expect_lt(e->pack_ix, cat.packs.len);
        expect_lt(e->kind, asset_kind_len);
        (void) assets_catalog_str(&cat, e->uri);
        (void) assets_catalog_str(&cat, e->name);
    }

    for (uint32_t t = 0; t < cat.tags.len; ++t) {
        struct assets_range r = cat.tag_idx.ranges.v[t];
        expect_le(r.off, cat.tag_idx.postings.len);
        expect_le(r.len, cat.tag_idx.postings.len - r.off);
        for (uint32_t k = 0; k < r.len; ++k)
            expect_lt(cat.tag_idx.postings.v[r.off + k], cat.entries.len);
    }

    locus_cleanup(assets_query_res_free) struct assets_query_res qres = {0};
    assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {0}, &qres);
    expect_eq(qres.ids.len, qres.id_to_pos.len);
    if (cat.tags.len) {
        assets_catalog_query(&cat, nullptr, (struct assets_query_opts) {
            .tag = assets_catalog_str(&cat, cat.tags.v[0]),
        }, &qres);
        expect_eq(qres.ids.len, qres.id_to_pos.len);
    }

    assets_catalog_free(&cat);
    test_scope_pop();
}

static void index_fuzz_synth(struct test_fuzz *fz, struct strbuf *out)
{
    locus_cleanup(assets_catalog_builder_free) struct assets_catalog_builder b = {0};
    size_t n_packs = test_fuzz_range(fz, 0, 3);
    size_t n_tags = test_fuzz_range(fz, 0, 6);
    size_t n_entries = n_packs ? test_fuzz_range(fz, 0, 8) : 0;

    for (size_t i = 0; i < n_packs; ++i) {
        char pid[32] = {0};
        snprintf(pid, sizeof(pid), "pack_%zu", i);
        arr_push(&b.packs, (struct assets_pack_rec) {
            .pack_id = assets_builder_add_str(&b, make_str_cstr(pid)),
            .name = assets_builder_add_str(&b, make_str_cstr(pid)),
            .is_pack_file = (uint8_t) test_fuzz_bool(fz),
        });
    }

    for (size_t i = 0; i < n_tags; ++i) {
        char tag[24] = {0};
        snprintf(tag, sizeof(tag), "Tag_%zu", i);
        (void) assets_builder_intern_tag(&b, make_str_cstr(tag));
    }

    for (size_t i = 0; i < n_entries; ++i) {
        char uri[64] = {0};
        snprintf(uri, sizeof(uri), "dd:pack_%zu/item_%zu.png", i % n_packs, i);
        uint32_t tag_off = (uint32_t) b.asset_tags.len;
        uint32_t tag_len = 0;
        if (b.tags.len && test_fuzz_bool(fz)) {
            arr_push(&b.asset_tags, (uint32_t) test_fuzz_index(fz, b.tags.len));
            tag_len = 1;
        }
        uint32_t link_off = (uint32_t) b.links.len;
        uint32_t link_len = 0;
        if (test_fuzz_bool(fz)) {
            arr_push(&b.links, (struct assets_link) {
                .target = assets_uri_id(make_str_cstr(uri)) ^ 0xFFULL,
                .kind = (uint8_t) test_fuzz_range(fz, 1, asset_link_len - 1U),
            });
            link_len = 1;
        }
        uint32_t pix = (uint32_t) (i % n_packs);
        b.packs.v[pix].entry_count++;
        arr_push(&b.entries, (struct assets_entry_rec) {
            .id = assets_uri_id(make_str_cstr(uri)),
            .uri = assets_builder_add_str(&b, make_str_cstr(uri)),
            .name = assets_builder_add_str(&b, str_lit("item")),
            .pack_ix = pix,
            .tags = { .off = tag_off, .len = tag_len },
            .links = { .off = link_off, .len = link_len },
            .kind = (uint8_t) test_fuzz_range(fz, 0, asset_kind_len - 1U),
        });
    }

    if (n_packs && test_fuzz_bool(fz)) {
        arr_push(&b.sources, (struct assets_source_stamp) {
            .path = assets_builder_add_str(&b, str_lit("/packs/p0.dungeondraft_pack")),
            .pack_ix = 0,
            .entries = { .start = 0, .count = (uint32_t) n_entries },
        });
    }

    expect(assets_idx_encode(&b, out));
}

static void t_assets_idx_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            index_fuzz_check_bytes(test_loc_here(), in, len);
            if (len >= sizeof(struct assets_idx_hdr) && len <= 65536U) {
                locus_cleanup(strbuf_free) struct strbuf mut =
                        strbuf_from(make_str((const char *) in, len));
                struct assets_idx_hdr hdr = {0};
                memcpy(&hdr, mut.str, sizeof(hdr));
                hdr.magic = assets_idx_magic;
                hdr.version = assets_idx_version;
                hdr.file_size = (uint64_t) mut.len;
                memcpy(mut.str, &hdr, sizeof(hdr));
                index_rehash_blob(&mut);
                index_fuzz_check_bytes(
                        test_loc_here(), (const uint8_t *) mut.str, mut.len);
            }
            continue;
        }

        locus_cleanup(strbuf_free) struct strbuf syn = {0};
        index_fuzz_synth(&fz, &syn);
        index_fuzz_check_bytes(test_loc_here(), (const uint8_t *) syn.str, syn.len);

        uint8_t buf[2048] = {0};
        if (test_fuzz_bool(&fz) && syn.len <= sizeof(buf)) {
            memcpy(buf, syn.str, syn.len);
            len = test_fuzz_mutate(&fz, buf, syn.len, sizeof(buf));
            if (test_fuzz_bool(&fz) && len >= sizeof(struct assets_idx_hdr)) {
                struct strbuf mut = strbuf_from(make_str((const char *) buf, len));
                index_rehash_blob(&mut);
                index_fuzz_check_bytes(test_loc_here(), (const uint8_t *) mut.str, mut.len);
                strbuf_free(&mut);
                continue;
            }
        }
        else {
            len = test_fuzz_len(&fz, 0, sizeof(buf));
            test_fuzz_bytes(&fz, buf, len);
        }
        index_fuzz_check_bytes(test_loc_here(), buf, len);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case index_tests[] = {
    test_case(index_roundtrip_and_mmap),
    test_case(index_validation_errors),
    test_fuzz_case(assets_idx_fuzz),
};
