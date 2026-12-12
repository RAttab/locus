/* pck_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// synthetic PCK builder
// -----------------------------------------------------------------------------

struct pck_test_spec
{
    const char *path;
    uint32_t raw_path_len; // 0 -> auto 4-byte NUL-padded
    const void *data;
    uint64_t size;
    uint8_t md5[16];
    uint32_t entry_flags;
};

static void pck_test_push_u32(struct strbuf *b, uint32_t v)
{
    uint8_t raw[4] = {
        (uint8_t) (v & 0xFFU),
        (uint8_t) ((v >> 8) & 0xFFU),
        (uint8_t) ((v >> 16) & 0xFFU),
        (uint8_t) ((v >> 24) & 0xFFU),
    };
    strbuf_append(b, make_str((const char *) raw, sizeof(raw)));
}

static void pck_test_push_u64(struct strbuf *b, uint64_t v)
{
    pck_test_push_u32(b, (uint32_t) (v & 0xFFFFFFFFU));
    pck_test_push_u32(b, (uint32_t) (v >> 32));
}

static uint32_t pck_test_path_disk_len(const struct pck_test_spec *f)
{
    if (f->raw_path_len) return f->raw_path_len;
    size_t slen = strlen(f->path);
    size_t rem = slen % 4U;
    return (uint32_t) (slen + (rem ? (4U - rem) : 0U));
}

static void pck_test_build(
        struct strbuf *out,
        uint32_t version,
        uint32_t flags,
        uint64_t extra_gap,
        const struct pck_test_spec *files,
        size_t n)
{
    strbuf_clear(out);
    pck_test_push_u32(out, 0x43504447U); // "GDPC"
    pck_test_push_u32(out, version);
    pck_test_push_u32(out, version == 2U ? 4U : 3U);
    pck_test_push_u32(out, 2U);
    pck_test_push_u32(out, 1U);

    size_t head_len = (version == 2U) ? 100U : 88U;
    size_t table_len = 0;
    for (size_t i = 0; i < n; ++i)
        table_len += 4U + pck_test_path_disk_len(&files[i]) + (version == 2U ? 36U : 32U);

    uint64_t file_base = (version == 2U) ? (uint64_t) (head_len + table_len + extra_gap) : 0ULL;
    if (version == 2U) {
        pck_test_push_u32(out, flags);
        pck_test_push_u64(out, file_base);
    }
    for (size_t i = 0; i < 16; ++i) pck_test_push_u32(out, 0);
    pck_test_push_u32(out, (uint32_t) n);

    uint64_t data_cursor = (version == 2U) ? 0ULL : (uint64_t) (head_len + table_len + extra_gap);
    for (size_t i = 0; i < n; ++i) {
        uint32_t plen = pck_test_path_disk_len(&files[i]);
        size_t slen = strlen(files[i].path);
        pck_test_push_u32(out, plen);
        strbuf_append(out, make_str(files[i].path, locus_min(slen, (size_t) plen)));
        if (plen > slen) strbuf_append_n(out, '\0', plen - slen);

        pck_test_push_u64(out, data_cursor);
        pck_test_push_u64(out, files[i].size);
        strbuf_append(out, make_str((const char *) files[i].md5, 16));
        if (version == 2U) pck_test_push_u32(out, files[i].entry_flags);
        data_cursor += files[i].size;
    }

    if (extra_gap) strbuf_append_n(out, 0xAA, extra_gap);
    for (size_t i = 0; i < n; ++i) {
        if (files[i].size && files[i].data)
            strbuf_append(out, make_str(files[i].data, (size_t) files[i].size));
    }
}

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
        const char *exp_str,
        const char *exp_label)
{
    test_scope_push(loc, "kind=%u", (unsigned) kind);
    expect_str_eq(asset_kind_str(kind), exp_str);
    expect_str_eq(asset_kind_label(kind), exp_label);
    if (kind > asset_kind_nil && kind < asset_kind_len) {
        expect_eq(asset_kind_parse(make_str_cstr(exp_str)), kind);
        locus_cleanup(strbuf_free) struct strbuf up = strbuf_from(make_str_cstr(exp_str));
        strbuf_to_upper(&up);
        expect_eq(asset_kind_parse(strbuf_str(&up)), kind);
    }
    test_scope_pop();
}

static void t_pck_types(void)
{
    pck_check_kind_case(test_loc_here(), asset_kind_nil, "nil", "All");
    pck_check_kind_case(test_loc_here(), asset_kind_object, "object", "Object");
    pck_check_kind_case(test_loc_here(), asset_kind_floor, "floor", "Floor");
    pck_check_kind_case(test_loc_here(), asset_kind_path, "path", "Path");
    pck_check_kind_case(test_loc_here(), asset_kind_wall, "wall", "Wall");
    pck_check_kind_case(test_loc_here(), asset_kind_portal, "portal", "Portal");
    pck_check_kind_case(test_loc_here(), asset_kind_light, "light", "Light");
    pck_check_kind_case(test_loc_here(), asset_kind_len, "?", "?");

    expect_eq(asset_kind_parse(str_lit("Floor")), asset_kind_floor);
    expect_eq(asset_kind_parse(str_lit("nil")), asset_kind_nil);
    expect_eq(asset_kind_parse(str_lit("")), asset_kind_nil);
    expect_eq(asset_kind_parse(str_lit("unknown")), asset_kind_nil);

    expect_str_eq(asset_link_kind_str(asset_link_nil), "nil");
    expect_str_eq(asset_link_kind_str(asset_link_wall_end), "wall_end");
    expect_str_eq(asset_link_kind_str(asset_link_cave), "cave");
    expect_str_eq(asset_link_kind_str(asset_link_material), "material");
    expect_str_eq(asset_link_kind_str(asset_link_len), "?");
}


// -----------------------------------------------------------------------------
// valid v1 & v2 readers
// -----------------------------------------------------------------------------

static void t_pck_v1_valid(void)
{
    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    locus_cleanup(assets_pck_free) struct assets_pck pck = {0};

    // Empty v1 table
    pck_test_build(&raw, 1U, 0U, 0U, nullptr, 0);
    require(assets_pck_read_mem(raw.str, raw.len, &pck));
    expect_eq(pck.version, 1U);
    expect_eq(pck.godot_major, 3U);
    expect_eq(pck.godot_minor, 2U);
    expect_eq(pck.godot_patch, 1U);
    expect_eq(pck.file_base, 0ULL);
    expect_eq(pck.file_size, raw.len);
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
    expect(str_eq(assets_pck_entry_path(&pck, e0), str_lit("pack.json")));
    expect_eq(e0->size, sizeof(json_body) - 1);
    expect_mem_eq(e0->md5, specs[0].md5, 16);
    expect_eq(assets_pck_find(&pck, str_lit("res://pack.json")), e0);

    const struct assets_pck_entry *e1 = assets_pck_find(&pck, str_lit("textures/a..b/wall.png"));
    require_not_null(e1);
    expect_eq(e1->size, sizeof(png_body));
    expect_mem_eq(e1->md5, specs[1].md5, 16);

    const struct assets_pck_entry *e2 = assets_pck_find(&pck, str_lit("empty.txt"));
    require_not_null(e2);
    expect_eq(e2->size, 0ULL);

    expect_null(assets_pck_find(&pck, str_lit("res://")));
    expect_null(assets_pck_find(&pck, str_lit("missing.png")));

    // Repeated res:// prefix normalizes idempotently (AFL++ regression).
    const struct pck_test_spec dbl[] = {
        { .path = "res://res://packs/a/x.png", .data = json_body, .size = 2 },
    };
    locus_cleanup(strbuf_free) struct strbuf raw_dbl = {0};
    pck_test_build(&raw_dbl, 1U, 0U, 0U, dbl, array_len(dbl));
    locus_cleanup(assets_pck_free) struct assets_pck pck_dbl = {0};
    require(assets_pck_read_mem(raw_dbl.str, raw_dbl.len, &pck_dbl));
    require(pck_dbl.entries.len == 1U);
    struct str norm = assets_pck_entry_path(&pck_dbl, &pck_dbl.entries.v[0]);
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

    locus_cleanup(assets_pck_free) struct assets_pck pck = {0};
    require(assets_pck_read_mem(raw.str, raw.len, &pck));
    expect_eq(pck.version, 2U);
    expect_eq(pck.godot_major, 4U);
    expect_eq(pck.flags, 2U);
    expect_gt(pck.file_base, 100ULL);
    expect_eq(pck.entries.len, 1U);

    const struct assets_pck_entry *e = assets_pck_find(&pck, str_lit("data/manifest.json"));
    require_not_null(e);
    expect_eq(e->off, pck.file_base);
    expect_eq(e->size, sizeof(body) - 1);
    expect_mem_eq(raw.str + e->off, body, sizeof(body) - 1);
}


// -----------------------------------------------------------------------------
// fd stream & extract
// -----------------------------------------------------------------------------

static void t_pck_fd_and_extract(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_pck_XXXXXX");
    require(dir.ok);

    // Build a v2 pack exceeding the 64 KiB reader buffer to test multi-chunk refill.
    constexpr size_t count = 1600;
    locus_cleanup(strbuf_free) struct strbuf paths_buf = {0};
    arr(struct pck_test_spec) specs = {0};
    arr_reserve(&specs, count);

    static const char payload0[] = "{\"name\":\"large_pack\"}";
    static const char payload_last[] = "tail-bytes";
    for (size_t i = 0; i < count; ++i) {
        char tmp[64] = {0};
        snprintf(tmp, sizeof(tmp), "res://textures/objects/tile_%04zu.png", i);
        size_t off = paths_buf.len;
        strbuf_append_cstr(&paths_buf, tmp);
        strbuf_push(&paths_buf, '\0');
        (void) off;
    }

    size_t cursor = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *p = paths_buf.str + cursor;
        cursor += strlen(p) + 1U;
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

    struct file_info info = {0};
    int fd = file_open_read(strbuf_str(&path), &info);
    require(fd >= 0);

    locus_cleanup(assets_pck_free) struct assets_pck pck = {0};
    expect(assets_pck_read_fd(fd, info.size, &pck));
    expect_eq(pck.entries.len, count);

    const struct assets_pck_entry *e0 = assets_pck_find(&pck, str_lit("textures/objects/tile_0000.png"));
    const struct assets_pck_entry *e_mid = assets_pck_find(&pck, str_lit("textures/objects/tile_0800.png"));
    const struct assets_pck_entry *e_last = assets_pck_find(&pck, str_lit("textures/objects/tile_1599.png"));
    require_not_null(e0);
    require_not_null(e_mid);
    require_not_null(e_last);

    locus_cleanup(strbuf_free) struct strbuf ext = {0};
    expect(assets_pck_extract_fd(fd, e0, 64U, &ext));
    expect(str_eq(strbuf_str(&ext), str_lit("{\"name\":\"large_pack\"}")));

    expect(assets_pck_extract_fd(fd, e_mid, 64U, &ext));
    expect_eq(ext.len, 0U);

    expect(assets_pck_extract_fd(fd, e_last, e_last->size, &ext));
    expect(str_eq(strbuf_str(&ext), str_lit("tail-bytes")));

    // max_bytes limit rejects oversized entry cleanly
    expect(!assets_pck_extract_fd(fd, e_last, e_last->size - 1U, &ext));
    expect_eq(ext.len, 0U);
    expect(!assets_pck_extract_fd(-1, e0, 64U, &ext));

    file_close(fd);
    expect(!assets_pck_read_fd(-1, 100U, &pck));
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
    expect_eq(pck.pool.len, 0U);
    expect_null(pck.entries.v);
    expect_null(pck.pool.str);

    char err[64] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    assets_pck_free(&pck);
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

    // Entry offset / size OOB
    strbuf_set(&mut, strbuf_str(&raw));
    size_t plen = pck_test_path_disk_len(&base_spec);
    size_t meta_off = 88U + 4U + plen;
    pck_write_u64_at(&mut, meta_off, mut.len + 1U);
    pck_check_invalid(test_loc_here(), "off_oob", mut.str, mut.len);

    strbuf_set(&mut, strbuf_str(&raw));
    pck_write_u64_at(&mut, meta_off + 8U, UINT64_MAX);
    pck_check_invalid(test_loc_here(), "size_overflow", mut.str, mut.len);

    // v2 encrypted pack & encrypted entry & file_base overflow
    pck_test_build(&raw, 2U, 1U, 0U, &base_spec, 1);
    pck_check_invalid(test_loc_here(), "v2_pack_encrypted", raw.str, raw.len);
    pck_check_invalid(test_loc_here(), "trunc_v2_hdr", raw.str, 99);

    const struct pck_test_spec enc_entry = {
        .path = "res://a.txt", .data = body, .size = 4, .entry_flags = 1U,
    };
    pck_test_build(&raw, 2U, 0U, 0U, &enc_entry, 1);
    pck_check_invalid(test_loc_here(), "v2_entry_encrypted", raw.str, raw.len);

    pck_test_build(&raw, 2U, 0U, 0U, &base_spec, 1);
    pck_write_u64_at(&raw, 24, UINT64_MAX - 10ULL);
    pck_check_invalid(test_loc_here(), "v2_file_base_overflow", raw.str, raw.len);

    // Path validation errors: path_len == 0, > max, embedded NUL, empty after res://, .. traversal
    const char *bad_paths[] = { "res://", "..", "res://../x", "a/../b", "a/..", "a\\..\\b" };
    for (size_t i = 0; i < array_len(bad_paths); ++i) {
        struct pck_test_spec bad = { .path = bad_paths[i], .data = body, .size = 4 };
        pck_test_build(&raw, 1U, 0U, 0U, &bad, 1);
        pck_check_invalid(test_loc_here(), bad_paths[i], raw.str, raw.len);
    }

    struct pck_test_spec nul_mid = {
        .path = "res://a", .raw_path_len = 12, .data = body, .size = 4,
    };
    pck_test_build(&raw, 1U, 0U, 0U, &nul_mid, 1);
    raw.str[88 + 4 + 8] = 'b'; // Embedded NUL at index 7 before 'b'
    pck_check_invalid(test_loc_here(), "embedded_nul", raw.str, raw.len);

    pck_test_build(&raw, 1U, 0U, 0U, &base_spec, 1);
    pck_write_u32_at(&raw, 88, 0U);
    pck_check_invalid(test_loc_here(), "zero_path_len", raw.str, raw.len);

    pck_test_build(&raw, 1U, 0U, 0U, &base_spec, 1);
    pck_write_u32_at(&raw, 88, (uint32_t) assets_pck_path_max + 1U);
    pck_check_invalid(test_loc_here(), "oversized_path_len", raw.str, raw.len);
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void pck_fuzz_check_bytes(
        struct test_loc loc, const uint8_t *data, size_t len)
{
    test_scope_push(loc, "len=%zu", len);
    locus_cleanup(assets_pck_free) struct assets_pck pck = {0};

    bool ok = assets_pck_read_mem(data, len, &pck);
    char err[64] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);

    if (!ok) {
        expect_eq(pck.entries.len, 0U);
        expect_eq(pck.pool.len, 0U);
        test_scope_pop();
        return;
    }

    expect(pck.version == 1U || pck.version == 2U);
    expect_eq(pck.file_size, len);
    if (pck.version == 2U) expect_eq(pck.flags & 1U, 0U);

    for (size_t i = 0; i < pck.entries.len; ++i) {
        const struct assets_pck_entry *e = &pck.entries.v[i];
        expect_le(e->off, len);
        expect_le(e->size, len - e->off);

        struct str path = assets_pck_entry_path(&pck, e);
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
            locus_cleanup(assets_pck_free) struct assets_pck pck = {0};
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
    test_case(pck_fd_and_extract),
    test_case(pck_errors),
    test_fuzz_case(assets_pck_fuzz),
};
