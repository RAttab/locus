/* pck_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static bool pck_test_has_dotdot(struct str s)
{
    size_t i = 0;
    while (i < s.len) {
        size_t start = i;
        while (i < s.len && s.str[i] != '/' && s.str[i] != '\\') i++;
        if (i - start == 2 && s.str[start] == '.' && s.str[start + 1] == '.')
            return true;
        if (i < s.len) i++;
    }
    return false;
}


// -----------------------------------------------------------------------------
// types & enum helpers
// -----------------------------------------------------------------------------

static void pck_check_kind_case(
        struct test_loc loc,
        enum asset_kind kind,
        struct str exp_str,
        struct str exp_label)
{
    test_scope_push(loc, "kind=%u", (unsigned) kind);
    expect(str_eq(asset_kind_str(kind), exp_str));
    expect(str_eq(asset_kind_label(kind), exp_label));
    if (kind > asset_kind_nil && kind < asset_kind_len) {
        expect_eq(asset_kind_parse(exp_str), kind);
        locus_cleanup(strbuf_free) struct strbuf up = strbuf_from(exp_str);
        strbuf_to_upper(&up);
        expect_eq(asset_kind_parse(strbuf_str(&up)), kind);
    }
    test_scope_pop();
}

static void t_pck_types(void)
{
    pck_check_kind_case(test_loc_here(), asset_kind_nil, str_lit("nil"), str_lit("All"));
    pck_check_kind_case(test_loc_here(), asset_kind_object, str_lit("object"), str_lit("Object"));
    pck_check_kind_case(test_loc_here(), asset_kind_floor, str_lit("floor"), str_lit("Floor"));
    pck_check_kind_case(test_loc_here(), asset_kind_path, str_lit("path"), str_lit("Path"));
    pck_check_kind_case(test_loc_here(), asset_kind_wall, str_lit("wall"), str_lit("Wall"));
    pck_check_kind_case(test_loc_here(), asset_kind_portal, str_lit("portal"), str_lit("Portal"));
    pck_check_kind_case(test_loc_here(), asset_kind_light, str_lit("light"), str_lit("Light"));
    pck_check_kind_case(test_loc_here(), asset_kind_prefab, str_lit("prefab"), str_lit("Prefab"));
    pck_check_kind_case(test_loc_here(), asset_kind_len, str_lit("?"), str_lit("?"));

    expect_eq(asset_kind_parse(str_lit("Floor")), asset_kind_floor);
    expect_eq(asset_kind_parse(str_lit("nil")), asset_kind_nil);
    expect_eq(asset_kind_parse(str_lit("")), asset_kind_nil);
    expect_eq(asset_kind_parse(str_lit("unknown")), asset_kind_nil);

    expect(str_eq(asset_link_kind_str(asset_link_nil), str_lit("nil")));
    expect(str_eq(asset_link_kind_str(asset_link_wall_end), str_lit("wall_end")));
    expect(str_eq(asset_link_kind_str(asset_link_cave), str_lit("cave")));
    expect(str_eq(asset_link_kind_str(asset_link_material), str_lit("material")));
    expect(str_eq(asset_link_kind_str(asset_link_len), str_lit("?")));
}


// -----------------------------------------------------------------------------
// valid v1 & v2 readers
// -----------------------------------------------------------------------------

static void t_pck_v1_valid(void)
{
    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    locus_cleanup(assets_pck_close) struct assets_pck pck = {0};

    // Empty v1 table
    pck_test_build(&raw, 1U, 0U, 0U, nullptr, 0);
    require(assets_pck_read_mem(raw.str, raw.len, &pck));
    expect_eq(pck.version, 1U);
    expect_eq(pck.godot.major, 3U);
    expect_eq(pck.godot.minor, 2U);
    expect_eq(pck.godot.patch, 1U);
    expect_eq(pck.file.base, 0ULL);
    expect_eq(pck.file.size, raw.len);
    expect_eq(pck.entries.len, 0U);
    expect_null(assets_pck_find(&pck, str_lit("pack.json")));

    // Multi-file v1 with 4-byte NUL padding, res:// stripping, no-prefix path, & reuse
    static const char json_body[] = "{\"id\":\"test\"}";
    static const uint8_t png_body[] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    const struct pck_test_spec specs[] = {
        { .path = "res://pack.json", .data = json_body, .size = sizeof(json_body) - 1, .md5 = { 1, 2, 3 } },
        { .path = "textures/a..b/wall.png", .data = png_body, .size = sizeof(png_body), .md5 = { 9, 8 } },
        { .path = "res://empty.txt", .data = nullptr, .size = 0 },
    };

    pck_test_build(&raw, 1U, 0U, 0U, specs, array_len(specs));
    require(assets_pck_read_mem(raw.str, raw.len, &pck));
    expect_eq(pck.entries.len, 3U);

    const struct assets_pck_entry *e0 = assets_pck_find(&pck, str_lit("pack.json"));
    require_not_null(e0);
    expect(str_eq(e0->path, str_lit("pack.json")));
    expect_eq(e0->size, sizeof(json_body) - 1);
    expect(str_eq(assets_pck_entry_str(e0), str_lit("{\"id\":\"test\"}")));
    expect_mem_eq(e0->md5, specs[0].md5, 16);
    expect_eq(assets_pck_find(&pck, str_lit("res://pack.json")), e0);

    const struct assets_pck_entry *e1 = assets_pck_find(&pck, str_lit("textures/a..b/wall.png"));
    require_not_null(e1);
    expect_eq(e1->size, sizeof(png_body));
    expect_mem_eq(e1->data, png_body, sizeof(png_body));
    expect_mem_eq(e1->md5, specs[1].md5, 16);

    const struct assets_pck_entry *e2 = assets_pck_find(&pck, str_lit("empty.txt"));
    require_not_null(e2);
    expect_eq(e2->size, 0ULL);
    expect_null(e2->data);
    expect(str_empty(assets_pck_entry_str(e2)));

    expect_null(assets_pck_find(&pck, str_lit("res://")));
    expect_null(assets_pck_find(&pck, str_lit("missing.png")));

    // Repeated res:// prefix normalizes idempotently (AFL++ regression).
    const struct pck_test_spec dbl[] = {
        { .path = "res://res://packs/a/x.png", .data = json_body, .size = 2 },
    };
    locus_cleanup(strbuf_free) struct strbuf raw_dbl = {0};
    pck_test_build(&raw_dbl, 1U, 0U, 0U, dbl, array_len(dbl));
    locus_cleanup(assets_pck_close) struct assets_pck pck_dbl = {0};
    require(assets_pck_read_mem(raw_dbl.str, raw_dbl.len, &pck_dbl));
    require(pck_dbl.entries.len == 1U);
    struct str norm = pck_dbl.entries.v[0].path;
    expect(str_eq(norm, str_lit("packs/a/x.png")));
    expect_not_null(assets_pck_find(&pck_dbl, norm));
    expect_not_null(assets_pck_find(&pck_dbl, str_lit("res://res://packs/a/x.png")));
}

static void t_pck_v2_valid(void)
{
    static const char body[] = "hello v2";
    const struct pck_test_spec specs[] = {
        { .path = "res://data/manifest.json", .data = body, .size = sizeof(body) - 1, .md5 = { 0xAB, 0xCD } },
    };

    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    pck_test_build(&raw, 2U, 2U, 64U, specs, array_len(specs));

    locus_cleanup(assets_pck_close) struct assets_pck pck = {0};
    require(assets_pck_read_mem(raw.str, raw.len, &pck));
    expect_eq(pck.version, 2U);
    expect_eq(pck.godot.major, 4U);
    expect_eq(pck.flags, 2U);
    expect_gt(pck.file.base, 100ULL);
    expect_eq(pck.entries.len, 1U);

    const struct assets_pck_entry *e = assets_pck_find(&pck, str_lit("data/manifest.json"));
    require_not_null(e);
    expect_eq(e->off, pck.file.base);
    expect_eq(e->size, sizeof(body) - 1);
    expect(str_eq(assets_pck_entry_str(e), str_lit("hello v2")));
    expect_eq((const char *) e->data, raw.str + e->off);
}


// -----------------------------------------------------------------------------
// mmap open & zero-copy slices
// -----------------------------------------------------------------------------

static void t_pck_open_and_slices(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_pck_XXXXXX");
    require(dir.ok);

    // Build a large v2 pack (> 64 KiB) on disk and verify zero-copy mmap slices.
    constexpr size_t count = 1600;
    locus_cleanup(strbuf_free) struct strbuf paths_buf = {0};
    arr(struct pck_test_spec) specs = {0};
    arr_reserve(&specs, count);

    static const char payload0[] = "{\"name\":\"large_pack\"}";
    static const char payload_last[] = "tail-bytes";
    for (size_t i = 0; i < count; ++i) {
        char tmp[64] = {0};
        snprintf(tmp, sizeof(tmp), "res://textures/objects/tile_%04zu.png", i);
        strbuf_append_cstr(&paths_buf, tmp);
        strbuf_push(&paths_buf, '\0');
    }

    size_t cursor = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *p = paths_buf.str + cursor;
        cursor += strnlen(p, paths_buf.len - cursor) + 1U;
        struct pck_test_spec s = { .path = p };
        if (i == 0) {
            s.data = payload0;
            s.size = sizeof(payload0) - 1U;
        }
        else if (i == count - 1U) {
            s.data = payload_last;
            s.size = sizeof(payload_last) - 1U;
        }
        arr_push(&specs, s);
    }

    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    pck_test_build(&raw, 2U, 0U, 128U, specs.v, specs.len);
    arr_free(&specs);
    expect_gt(raw.len, (size_t) 64 << 10);

    locus_cleanup(strbuf_free) struct strbuf path = {0};
    path_join(&path, make_str_cstr(dir.path), str_lit("big.pck"));
    test_write_file(test_loc_here(), strbuf_cstr(&path), raw.str, raw.len);

    locus_cleanup(assets_pck_close) struct assets_pck pck = {0};
    require(assets_pck_open(strbuf_str(&path), &pck));
    expect(!mfile_is_nil(pck.map));
    expect_eq(pck.entries.len, count);

    const struct assets_pck_entry *e0 = assets_pck_find(&pck, str_lit("textures/objects/tile_0000.png"));
    const struct assets_pck_entry *e_mid = assets_pck_find(&pck, str_lit("textures/objects/tile_0800.png"));
    const struct assets_pck_entry *e_last = assets_pck_find(&pck, str_lit("textures/objects/tile_1599.png"));
    require_not_null(e0);
    require_not_null(e_mid);
    require_not_null(e_last);

    // Path and payload pointers alias the mapped file directly (zero-copy).
    const uint8_t *lo = pck.map.ptr;
    const uint8_t *hi = pck.map.ptr + pck.map.len;
    expect((uintptr_t) e0->path.str >= (uintptr_t) lo && (uintptr_t) e0->path.str < (uintptr_t) hi);
    expect((uintptr_t) e0->data >= (uintptr_t) lo && (uintptr_t) e0->data < (uintptr_t) hi);
    expect(str_eq(assets_pck_entry_str(e0), str_lit("{\"name\":\"large_pack\"}")));

    expect_null(e_mid->data);
    expect(str_empty(assets_pck_entry_str(e_mid)));

    expect(str_eq(assets_pck_entry_str(e_last), str_lit("tail-bytes")));

    // Missing and malformed files fail cleanly and leave pck closed/zeroed.
    locus_cleanup(strbuf_free) struct strbuf bad_path = {0};
    path_join(&bad_path, make_str_cstr(dir.path), str_lit("bad.pck"));
    test_write_file(test_loc_here(), strbuf_cstr(&bad_path), "NOT_A_PCK", 9);

    expect(!assets_pck_open(strbuf_str(&bad_path), &pck));
    expect(mfile_is_nil(pck.map));
    expect_eq(pck.entries.len, 0U);
    expect(!assets_pck_open(str_lit("/nonexistent/locus_no_such.pck"), &pck));
    expect(mfile_is_nil(pck.map));
}


// -----------------------------------------------------------------------------
// malformed & error paths
// -----------------------------------------------------------------------------

static void pck_check_invalid(struct test_loc loc, const char *label, const void *data, size_t len)
{
    test_scope_push(loc, "case=%s len=%zu", label, len);
    test_stderr_clear();

    struct assets_pck pck = {0};
    expect(!assets_pck_read_mem(data, len, &pck));
    expect_eq(pck.entries.len, 0U);
    expect(mfile_is_nil(pck.map));
    expect_null(pck.entries.v);

    char err[64] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    assets_pck_close(&pck);
    test_scope_pop();
}

static void pck_check_skipped(struct test_loc loc, const char *label, const void *data, size_t len)
{
    test_scope_push(loc, "case=%s len=%zu", label, len);
    test_stderr_clear();

    locus_cleanup(assets_pck_close) struct assets_pck pck = {0};
    expect(assets_pck_read_mem(data, len, &pck));
    expect_eq(pck.entries.len, 0U);
    expect_eq(pck.skipped, 1U);

    char err[64] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    test_scope_pop();
}

static void pck_write_u32_at(struct strbuf *b, size_t off, uint32_t v)
{
    b->str[off + 0] = (char) (v & 0xFFU);
    b->str[off + 1] = (char) ((v >> 8) & 0xFFU);
    b->str[off + 2] = (char) ((v >> 16) & 0xFFU);
    b->str[off + 3] = (char) ((v >> 24) & 0xFFU);
}

static void pck_write_u64_at(struct strbuf *b, size_t off, uint64_t v)
{
    pck_write_u32_at(b, off, (uint32_t) (v & 0xFFFFFFFFU));
    pck_write_u32_at(b, off + 4, (uint32_t) (v >> 32));
}

static void t_pck_errors(void)
{
    pck_check_invalid(test_loc_here(), "null", nullptr, 0);
    pck_check_invalid(test_loc_here(), "short", "GDPC", 4);

    static const char body[] = "abcd";
    const struct pck_test_spec base_spec = {
        .path = "res://a.txt", .data = body, .size = 4,
    };

    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    pck_test_build(&raw, 1U, 0U, 0U, &base_spec, 1);

    // Truncated v1 header & truncated table
    pck_check_invalid(test_loc_here(), "trunc_v1_hdr", raw.str, 87);
    pck_check_invalid(test_loc_here(), "trunc_v1_entry", raw.str, raw.len - 8);

    // Bad magic & bad version
    locus_cleanup(strbuf_free) struct strbuf mut = strbuf_clone(&raw);
    mut.str[0] = 'X';
    pck_check_invalid(test_loc_here(), "bad_magic", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&raw));
    pck_write_u32_at(&mut, 4, 3U);
    pck_check_invalid(test_loc_here(), "bad_ver_3", mut.str, mut.len);

    pck_write_u32_at(&mut, 4, 0U);
    pck_check_invalid(test_loc_here(), "bad_ver_0", mut.str, mut.len);

    // Huge file_count OOM rejection
    strbuf_set(&mut, strbuf_str(&raw));
    pck_write_u32_at(&mut, 84, UINT32_MAX);
    pck_check_invalid(test_loc_here(), "huge_file_count", mut.str, mut.len);

    // Entry offset / size OOB -> entry skipped, pack remains valid
    strbuf_set(&mut, strbuf_str(&raw));
    size_t plen = pck_test_path_disk_len(&base_spec);
    size_t meta_off = 88U + 4U + plen;
    pck_write_u64_at(&mut, meta_off, mut.len + 1U);
    pck_check_skipped(test_loc_here(), "off_oob", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&raw));
    pck_write_u64_at(&mut, meta_off + 8U, UINT64_MAX);
    pck_check_skipped(test_loc_here(), "size_overflow", mut.str, mut.len);

    // v2 encrypted pack header is fatal; per-entry encryption & file_base overflow skip entry
    pck_test_build(&raw, 2U, 1U, 0U, &base_spec, 1);
    pck_check_invalid(test_loc_here(), "v2_pack_encrypted", raw.str, raw.len);
    pck_check_invalid(test_loc_here(), "trunc_v2_hdr", raw.str, 99);

    const struct pck_test_spec enc_entry = {
        .path = "res://a.txt", .data = body, .size = 4, .entry_flags = 1U,
    };
    pck_test_build(&raw, 2U, 0U, 0U, &enc_entry, 1);
    pck_check_skipped(test_loc_here(), "v2_entry_encrypted", raw.str, raw.len);

    pck_test_build(&raw, 2U, 0U, 0U, &base_spec, 1);
    pck_write_u64_at(&raw, 24, UINT64_MAX - 10ULL);
    pck_check_skipped(test_loc_here(), "v2_file_base_overflow", raw.str, raw.len);

    // Path validation errors skip individual entries; framing path_len errors remain fatal
    const char *bad_paths[] = {
        "res://", "..", "res://../x", "a/../b", "a/..", "a\\..\\b",
        "res://a\nb.png", "res://a\tb.png", "a\x01" "b.png",
    };
    for (size_t i = 0; i < array_len(bad_paths); ++i) {
        struct pck_test_spec bad = { .path = bad_paths[i], .data = body, .size = 4 };
        pck_test_build(&raw, 1U, 0U, 0U, &bad, 1);
        pck_check_skipped(test_loc_here(), bad_paths[i], raw.str, raw.len);
    }

    struct pck_test_spec nul_mid = {
        .path = "res://a", .raw_path_len = 12, .data = body, .size = 4,
    };
    pck_test_build(&raw, 1U, 0U, 0U, &nul_mid, 1);
    raw.str[88 + 4 + 8] = 'b'; // Embedded NUL at index 7 before 'b'
    pck_check_skipped(test_loc_here(), "embedded_nul", raw.str, raw.len);

    pck_test_build(&raw, 1U, 0U, 0U, &base_spec, 1);
    pck_write_u32_at(&raw, 88, 0U);
    pck_check_invalid(test_loc_here(), "zero_path_len", raw.str, raw.len);

    pck_test_build(&raw, 1U, 0U, 0U, &base_spec, 1);
    pck_write_u32_at(&raw, 88, (uint32_t) assets_pck_path_max + 1U);
    pck_check_invalid(test_loc_here(), "oversized_path_len", raw.str, raw.len);
}

static void t_pck_skip_bad_entries(void)
{
    // Bad entries interspersed with valid ones are skipped without losing neighbors.
    static const char d0[] = "first";
    static const char d1[] = "secret";
    static const char d2[] = "traversal";
    static const char d3[] = "last";
    const struct pck_test_spec specs[] = {
        { .path = "res://good/first.txt",  .data = d0, .size = sizeof(d0) - 1 },
        { .path = "res://enc/secret.txt",  .data = d1, .size = sizeof(d1) - 1, .entry_flags = 1U },
        { .path = "res://../escape.png",   .data = d2, .size = sizeof(d2) - 1 },
        { .path = "res://good/last.txt",   .data = d3, .size = sizeof(d3) - 1 },
    };

    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    pck_test_build(&raw, 2U, 0U, 16U, specs, array_len(specs));

    locus_cleanup(assets_pck_close) struct assets_pck pck = {0};
    require(assets_pck_read_mem(raw.str, raw.len, &pck));
    expect_eq(pck.entries.len, 2U);
    expect_eq(pck.skipped, 2U);

    const struct assets_pck_entry *e0 = assets_pck_find(&pck, str_lit("good/first.txt"));
    const struct assets_pck_entry *e3 = assets_pck_find(&pck, str_lit("good/last.txt"));
    require_not_null(e0);
    require_not_null(e3);
    expect(str_eq(assets_pck_entry_str(e0), str_lit("first")));
    expect(str_eq(assets_pck_entry_str(e3), str_lit("last")));
    expect_null(assets_pck_find(&pck, str_lit("enc/secret.txt")));
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void pck_fuzz_check_bytes(
        struct test_loc loc, const uint8_t *data, size_t len)
{
    test_scope_push(loc, "len=%zu", len);
    locus_cleanup(assets_pck_close) struct assets_pck pck = {0};

    bool ok = assets_pck_read_mem(data, len, &pck);
    char err[64] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);

    if (!ok) {
        expect_eq(pck.entries.len, 0U);
        expect(mfile_is_nil(pck.map));
        test_scope_pop();
        return;
    }

    expect(pck.version == 1U || pck.version == 2U);
    expect_eq(pck.file.size, len);
    if (pck.version == 2U) expect_eq(pck.flags & 1U, 0U);

    for (size_t i = 0; i < pck.entries.len; ++i) {
        const struct assets_pck_entry *e = &pck.entries.v[i];
        expect_le(e->off, len);
        expect_le(e->size, len - e->off);
        expect_eq(e->data, e->size ? (data + e->off) : nullptr);

        struct str path = e->path;
        expect_gt(path.len, 0U);
        expect_le(path.len, assets_pck_path_max);
        expect(!str_starts_with(path, str_lit("res://")));
        expect(!str_has_char(path, '\0'));
        expect(!pck_test_has_dotdot(path));
        expect_not_null(assets_pck_find(&pck, path));
    }

    test_scope_pop();
}

static void pck_fuzz_synth(struct test_fuzz *fz, struct strbuf *out)
{
    uint32_t version = test_fuzz_bool(fz) ? 2U : 1U;
    uint32_t flags = (version == 2U && test_fuzz_bool(fz)) ? 2U : 0U;
    uint64_t gap = (version == 2U) ? test_fuzz_range(fz, 0, 32) : 0ULL;
    size_t n = test_fuzz_range(fz, 0, 4);

    char paths[4][48] = {0};
    uint8_t payloads[4][32] = {0};
    struct pck_test_spec specs[4] = {0};

    for (size_t i = 0; i < n; ++i) {
        const char *pfx = test_fuzz_bool(fz) ? "res://" : "";
        snprintf(paths[i], sizeof(paths[i]), "%sdir_%zu/asset_%zu.png", pfx, i, i);
        size_t sz = test_fuzz_len(fz, 0, sizeof(payloads[i]));
        test_fuzz_bytes(fz, payloads[i], sz);
        test_fuzz_bytes(fz, specs[i].md5, sizeof(specs[i].md5));
        specs[i].path = paths[i];
        specs[i].data = payloads[i];
        specs[i].size = sz;
    }

    pck_test_build(out, version, flags, gap, specs, n);
}

static void t_assets_pck_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            pck_fuzz_check_bytes(test_loc_here(), in, len);
            continue;
        }

        locus_cleanup(strbuf_free) struct strbuf syn = {0};
        pck_fuzz_synth(&fz, &syn);

        // Valid synthesized PCK must always succeed.
        {
            locus_cleanup(assets_pck_close) struct assets_pck pck = {0};
            expect(assets_pck_read_mem(syn.str, syn.len, &pck));
        }
        pck_fuzz_check_bytes(test_loc_here(), (const uint8_t *) syn.str, syn.len);

        // Mutated or arbitrary bytes.
        uint8_t buf[512] = {0};
        if (test_fuzz_bool(&fz) && syn.len <= sizeof(buf)) {
            memcpy(buf, syn.str, syn.len);
            len = test_fuzz_mutate(&fz, buf, syn.len, sizeof(buf));
        }
        else {
            len = test_fuzz_len(&fz, 0, sizeof(buf));
            test_fuzz_bytes(&fz, buf, len);
        }
        pck_fuzz_check_bytes(test_loc_here(), buf, len);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case pck_tests[] = {
    test_case(pck_types),
    test_case(pck_v1_valid),
    test_case(pck_v2_valid),
    test_case(pck_open_and_slices),
    test_case(pck_errors),
    test_case(pck_skip_bad_entries),
    test_fuzz_case(assets_pck_fuzz),
};
