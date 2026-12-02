/* save_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// constants & helpers
// -----------------------------------------------------------------------------

constexpr size_t save_test_chunk_bytes = 10 * sys_page_len;
constexpr uint64_t save_expected_magic_top = 0xFF2E5355434F4CFF;
constexpr uint64_t save_expected_magic_seal = 0xFF4C4F4355532EFF;

static void save_read_raw_file(
        struct test_loc loc,
        const char *path,
        void *dst,
        size_t cap,
        size_t *out_len)
{
    test_scope_push(loc, "read_raw_file path=%s", path);
    int fd = open(path, O_RDONLY);
    if (!expect_ge(fd, 0)) {
        *out_len = 0;
        test_scope_pop();
        return;
    }

    size_t total = 0;
    uint8_t *bytes = dst;
    while (total < cap) {
        ssize_t n = read(fd, bytes + total, cap - total);
        if (n == 0) break;
        if (!expect_gt(n, 0)) break;
        total += (size_t) n;
    }

    expect_eq(close(fd), 0);
    *out_len = total;
    test_scope_pop();
}

static void save_check_file_fail_case(
        struct test_loc loc,
        const char *label,
        const char *path,
        const char *exp_err)
{
    test_scope_push(loc, "case=%s path=%s", label, path);
    test_stderr_clear();

    struct save *s = save_file_load(path);
    expect_null(s);
    if (s) save_file_close(s);

    char err_buf[512] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
    expect_gt(err_len, 0);
    if (exp_err) expect_not_null(strstr(err_buf, exp_err));

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// save_mem tests
// -----------------------------------------------------------------------------

static void t_save_mem_write_read(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    expect_eq(save_cap(save), save_test_chunk_bytes);
    expect_eq(save_len(save), 0);
    expect(!save_eof(save));
    expect_not_null(save_bytes(save));

    uint8_t u8 = 0x5A;
    uint32_t u32 = 0xDEADBEEFU;
    uint64_t u64 = 0x0123456789ABCDEFULL;
    struct { uint32_t a; uint64_t b; } pod = { 42, 999999999ULL };
    static const uint8_t blob[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };

    save_write_value(save, u8);
    save_write_value(save, u32);
    save_write_value(save, u64);
    save_write_from(save, &pod);
    expect_eq(save_write(save, blob, sizeof(blob)), sizeof(blob));

    // Zero-length write/read with nullptr should be a safe no-op.
    expect_eq(save_write(save, nullptr, 0), 0);

    const size_t expected_len =
            sizeof(u8) + sizeof(u32) + sizeof(u64) + sizeof(pod) + sizeof(blob);
    expect_eq(save_len(save), expected_len);

    save_mem_reset(save);
    expect_eq(save_len(save), 0);
    expect_eq(save_cap(save), save_test_chunk_bytes);

    expect_eq(save_read_type(save, uint8_t), u8);
    expect_eq(save_read_type(save, uint32_t), u32);
    expect_eq(save_read_type(save, uint64_t), u64);

    typeof(pod) pod_out = {0};
    save_read_into(save, &pod_out);
    expect_eq(pod_out.a, pod.a);
    expect_eq(pod_out.b, pod.b);

    uint8_t blob_out[sizeof(blob)] = {0};
    expect_eq(save_read(save, blob_out, sizeof(blob_out)), sizeof(blob_out));
    expect_mem_eq(blob_out, blob, sizeof(blob));

    expect_eq(save_read(save, nullptr, 0), 0);
    expect_eq(save_len(save), expected_len);

    save_mem_free(save);
    save_mem_free(nullptr);
}

static void t_save_mem_magic(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    save_write_magic(save, save_magic_str);
    expect_eq(save_len(save), 1U);

    save_mem_reset(save);
    expect(save_read_magic(save, save_magic_str));
    expect_eq(save_len(save), 1U);

    // Mismatch magic triggers stderr diagnostic and returns false.
    save_mem_reset(save);
    test_stderr_clear();
    expect(!save_read_magic(save, save_magic_vec32));
    char err_buf[256] = {0};
    size_t err_len = test_stderr_read(err_buf, sizeof(err_buf));
    expect_gt(err_len, 0);
    expect_not_null(strstr(err_buf, "invalid magic"));

    save_mem_free(save);
}

static void t_save_mem_growth(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    // Grow across multiple 40 KB chunks (total > 120 KB).
    constexpr size_t block_words = 1024;
    constexpr size_t block_count = 16;
    uint64_t block[block_words] = {0};

    for (size_t b = 0; b < block_count; ++b) {
        for (size_t i = 0; i < block_words; ++i)
            block[i] = (b << 32) | (i * 2654435761ULL);

        expect_eq(save_write(save, block, sizeof(block)), sizeof(block));
    }

    const size_t total = block_count * sizeof(block);
    expect_eq(save_len(save), total);
    expect_gt(save_cap(save), total);
    expect_ge(save_cap(save), 3 * save_test_chunk_bytes);

    save_mem_reset(save);
    for (size_t b = 0; b < block_count; ++b) {
        uint64_t got[block_words] = {0};
        expect_eq(save_read(save, got, sizeof(got)), sizeof(got));
        for (size_t i = 0; i < block_words; ++i) {
            uint64_t exp = (b << 32) | (i * 2654435761ULL);
            if (!expect_eq_f(got[i], exp, "block=%zu idx=%zu", b, i)) break;
        }
    }
    expect_eq(save_len(save), total);

    save_mem_free(save);
}

static void t_save_mem_copy_eof(void)
{
    struct save *save = save_mem_alloc();
    struct save *src = save_mem_alloc();
    require_not_null(save);
    require_not_null(src);

    static const uint8_t tail_bytes[5] = { 10, 20, 30, 40, 50 };
    save_write(src, tail_bytes, sizeof(tail_bytes));
    save_mem_reset(src);

    // Skip to near capacity to verify save_copy clamps at src->end and doesn't OOB read.
    save_read_skip(src, save_cap(src) - 3);
    expect_eq(save_copy(save, src, 100), 3);
    expect(save_eof(src));

    uint64_t scratch[2] = {0};
    expect_eq(save_read(src, scratch, sizeof(scratch)), 0);
    expect_eq(save_read_skip(src, 16), 0);

    // Magic read at EOF must fail even when expecting save_magic_nil.
    test_stderr_clear();
    expect(!save_read_magic(src, save_magic_nil));
    char err_buf[256] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0);

    // Short save_read_type at near-EOF must zero-pad upper bytes.
    save_mem_reset(src);
    save_read_skip(src, save_cap(src) - 2);
    uint64_t short_val = save_read_type(src, uint64_t);
    expect_eq(short_val, 0);
    expect(save_eof(src));

    save_mem_free(src);
    save_mem_free(save);
}


// -----------------------------------------------------------------------------
// save_file tests
// -----------------------------------------------------------------------------

static void t_save_file_roundtrip(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    char tmp_path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "world.save");
    utils_join_path(tmp_path, sizeof(tmp_path), dir.path, "world.save.tmp");
    utils_join_path(bak_path, sizeof(bak_path), dir.path, "world.save.bak");

    // Create and write > 2 chunks (96 KB) to trigger save_file_grow().
    constexpr uint8_t version_v1 = 42;
    struct save *w = save_file_create(path, version_v1);
    require_not_null(w);
    expect_eq(save_file_version(w), version_v1);
    expect(file_exists(tmp_path));
    expect(!file_exists(path));

    constexpr size_t payload_words = 12 * 1024;
    for (size_t i = 0; i < payload_words; ++i)
        save_write_value(w, (uint64_t) (i * 1315423911ULL + 7));

    const size_t expected_total = save_len(w);
    expect_gt(expected_total, 2 * save_test_chunk_bytes);
    expect_ge(save_cap(w), expected_total);

    save_file_close(w);

    // Verify atomic swap: target exists with exact length, .tmp gone, no .bak yet.
    expect(file_exists(path));
    expect(!file_exists(tmp_path));
    expect(!file_exists(bak_path));
    expect_eq(file_len_p(path), expected_total);

    // Inspect raw header on disk for magic + seal + version.
    struct mfile raw = mfile_open(path);
    require_not_null(raw.ptr);
    expect_eq(raw.len, expected_total);
    uint64_t raw_top = 0;
    uint64_t raw_seal = 0;
    uint8_t raw_ver = 0;
    memcpy(&raw_top, raw.ptr, sizeof(raw_top));
    memcpy(&raw_seal, raw.ptr + sizeof(raw_top), sizeof(raw_seal));
    memcpy(&raw_ver, raw.ptr + sizeof(raw_top) + sizeof(raw_seal), sizeof(raw_ver));
    expect_eq(raw_top, save_expected_magic_top);
    expect_eq(raw_seal, save_expected_magic_seal);
    expect_eq(raw_ver, version_v1);
    mfile_close(&raw);

    // Load and verify full round-trip + EOF + non-growing read-only behavior.
    struct save *r = save_file_load(path);
    require_not_null(r);
    expect_eq(save_file_version(r), version_v1);
    expect_eq(save_cap(r), expected_total);

    for (size_t i = 0; i < payload_words; ++i) {
        uint64_t got = save_read_type(r, uint64_t);
        uint64_t exp = (uint64_t) (i * 1315423911ULL + 7);
        if (!expect_eq_f(got, exp, "word=%zu", i)) break;
    }
    expect(save_eof(r));

    // Read-only loaded save must leave save->grow = nullptr and return 0 at EOF.
    uint64_t extra = 0xCAFEBABEULL;
    expect_eq(save_write(r, &extra, sizeof(extra)), 0);
    expect_eq(save_cap(r), expected_total);
    save_file_close(r);
    save_file_close(nullptr);
}

static void t_save_file_backup_swap(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    char path[PATH_MAX] = {0};
    char tmp_path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    utils_join_path(path, sizeof(path), dir.path, "world.save");
    utils_join_path(tmp_path, sizeof(tmp_path), dir.path, "world.save.tmp");
    utils_join_path(bak_path, sizeof(bak_path), dir.path, "world.save.bak");

    constexpr uint8_t version_v1 = 42;
    struct save *w1 = save_file_create(path, version_v1);
    require_not_null(w1);
    save_write_value(w1, (uint64_t) 7ULL);
    size_t v1_total = save_len(w1);
    save_file_close(w1);
    expect(!file_exists(bak_path));

    // Overwrite existing target: verify .bak holds v1 and target holds v2.
    constexpr uint8_t version_v2 = 99;
    struct save *w2 = save_file_create(path, version_v2);
    require_not_null(w2);
    save_write_value(w2, (uint64_t) 0x1122334455667788ULL);
    save_file_close(w2);

    expect(file_exists(path));
    expect(!file_exists(tmp_path));
    expect(file_exists(bak_path));

    struct save *r2 = save_file_load(path);
    require_not_null(r2);
    expect_eq(save_file_version(r2), version_v2);
    expect_eq(save_read_type(r2, uint64_t), 0x1122334455667788ULL);
    expect(save_eof(r2));
    save_file_close(r2);

    struct save *rbak = save_file_load(bak_path);
    require_not_null(rbak);
    expect_eq(save_file_version(rbak), version_v1);
    expect_eq(save_cap(rbak), v1_total);
    expect_eq(save_read_type(rbak, uint64_t), 7ULL);
    expect(save_eof(rbak));
    save_file_close(rbak);
}

static void t_save_file_create_errors(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    // Nonexistent parent directory.
    char bad_parent[PATH_MAX] = {0};
    utils_join_path(bad_parent, sizeof(bad_parent), dir.path, "no_such_dir/out.save");
    test_stderr_clear();
    struct save *bad_create = save_file_create(bad_parent, 1);
    expect_null(bad_create);
    if (bad_create) save_file_close(bad_create);
    char err_buf[512] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0);

    // Overlong path boundary (path_len + 4 >= PATH_MAX).
    char long_save[PATH_MAX + 8] = {0};
    memset(long_save, 'x', PATH_MAX - 5);
    test_stderr_clear();
    struct save *max_ok_len = save_file_create(long_save, 1);
    expect_null(max_ok_len);
    if (max_ok_len) save_file_close(max_ok_len);
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0);
    expect_null(strstr(err_buf, "save path too long"));

    long_save[PATH_MAX - 5] = 'x';
    long_save[PATH_MAX - 4] = '\0';
    test_stderr_clear();
    struct save *overlong = save_file_create(long_save, 1);
    expect_null(overlong);
    if (overlong) save_file_close(overlong);
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0);
    expect_not_null(strstr(err_buf, "save path too long"));
}

static void t_save_file_load_errors(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    // 1. Nonexistent file.
    char missing_path[PATH_MAX] = {0};
    utils_join_path(missing_path, sizeof(missing_path), dir.path, "missing.save");
    save_check_file_fail_case(
            test_loc_here(), "missing", missing_path, "unable to open");

    // 2. Empty file (0 bytes).
    char empty_path[PATH_MAX] = {0};
    utils_join_path(empty_path, sizeof(empty_path), dir.path, "empty.save");
    test_write_file(test_loc_here(), empty_path, "", 0);
    save_check_file_fail_case(
            test_loc_here(), "empty", empty_path, "too small");

    // 3. Too-small file (16 bytes: has magic + seal, missing version byte).
    char small_path[PATH_MAX] = {0};
    utils_join_path(small_path, sizeof(small_path), dir.path, "small.save");
    uint64_t hdr16[2] = { save_expected_magic_top, save_expected_magic_seal };
    test_write_file(test_loc_here(), small_path, hdr16, sizeof(hdr16));
    save_check_file_fail_case(
            test_loc_here(), "too_small_16", small_path, "too small");

    // 4. Create a valid baseline file, then test corrupt header & seal copies.
    char valid_path[PATH_MAX] = {0};
    utils_join_path(valid_path, sizeof(valid_path), dir.path, "valid.save");
    struct save *w = save_file_create(valid_path, 7);
    require_not_null(w);
    save_write_value(w, (uint32_t) 12345);
    save_file_close(w);

    uint8_t buf[64] = {0};
    size_t raw_len = 0;
    save_read_raw_file(test_loc_here(), valid_path, buf, sizeof(buf), &raw_len);
    if (!expect_eq(raw_len, 21)) return;

    char bad_magic_path[PATH_MAX] = {0};
    utils_join_path(bad_magic_path, sizeof(bad_magic_path), dir.path, "bad_magic.save");
    uint8_t bad_magic_buf[64] = {0};
    memcpy(bad_magic_buf, buf, raw_len);
    bad_magic_buf[0] ^= 0xFF;
    test_write_file(test_loc_here(), bad_magic_path, bad_magic_buf, raw_len);
    save_check_file_fail_case(
            test_loc_here(), "bad_magic", bad_magic_path, "invalid magic");

    char bad_seal_path[PATH_MAX] = {0};
    utils_join_path(bad_seal_path, sizeof(bad_seal_path), dir.path, "bad_seal.save");
    uint8_t bad_seal_buf[64] = {0};
    memcpy(bad_seal_buf, buf, raw_len);
    bad_seal_buf[8] ^= 0xFF;
    test_write_file(test_loc_here(), bad_seal_path, bad_seal_buf, raw_len);
    save_check_file_fail_case(
            test_loc_here(), "bad_seal", bad_seal_path, "invalid seal");

    // 5. Version inspection (caller detects version mismatch cleanly).
    struct save *vchk = save_file_load(valid_path);
    require_not_null(vchk);
    expect_ne(save_file_version(vchk), 1);
    expect_eq(save_file_version(vchk), 7);
    save_file_close(vchk);
}


// -----------------------------------------------------------------------------
// save_prof tests
// -----------------------------------------------------------------------------

static void t_save_prof_ops(void)
{
    struct save *save = save_mem_alloc();
    require_not_null(save);

    // Dump without enabling prof must be a silent no-op.
    test_stderr_clear();
    save_prof_dump(save);
    char out[1024] = {0};
    expect_eq(test_stderr_read(out, sizeof(out)), 0);

    // Enable, write something, then re-enable to verify reset.
    save_prof(save);
    save_write_magic(save, save_magic_vec32);
    save_write_value(save, (uint32_t) 1);
    save_write_magic(save, save_magic_vec32);

    save_mem_reset(save);
    save_prof(save);

    struct vec32 *v32 = vec32_append(nullptr, 10);
    struct vec64 *v64 = vec64_append(nullptr, 20);
    struct htable ht = {0};
    htable_put(&ht, 1, 100);

    save_write_vec32(save, v32);
    save_write_vec64(save, v64);
    save_write_htable(save, &ht);

    static const enum save_magic extra_magics[] = {
        save_magic_ring16,
        save_magic_ring32,
        save_magic_ring64,
        save_magic_heap,
        save_magic_bits,
        save_magic_str,
    };

    for (size_t i = 0; i < array_len(extra_magics); ++i) {
        save_write_magic(save, extra_magics[i]);
        save_write_value(save, (uint64_t) (i + 1));
        save_write_magic(save, extra_magics[i]);
    }

    test_stderr_clear();
    save_prof_dump(save);
    size_t n = test_stderr_read(out, sizeof(out));
    expect_gt(n, 0);

    static const char *const expected_tags[] = {
        "save: {total:",
        "{vc3:",
        "{vec:",
        "{rg1:",
        "{rg3:",
        "{rg6:",
        "{ ht:",
        "{ hp:",
        "{bit:",
        "{str:",
    };
    for (size_t i = 0; i < array_len(expected_tags); ++i)
        expect_not_null(strstr(out, expected_tags[i]));

    // Second dump after save_prof_dump() freed prof must be a silent no-op.
    test_stderr_clear();
    save_prof_dump(save);
    expect_eq(test_stderr_read(out, sizeof(out)), 0);

    // Enabling prof without dumping must still free prof in save_mem_free().
    save_prof(save);
    save_write_magic(save, save_magic_bits);
    save_write_magic(save, save_magic_bits);

    htable_free(&ht);
    vec32_free(v32);
    vec64_free(v64);
    save_mem_free(save);
}


// -----------------------------------------------------------------------------
// fs tests
// -----------------------------------------------------------------------------

static void t_save_fs_path_queries(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    expect(path_is_dir(dir.path));
    expect(!path_is_file(dir.path));

    char sub_dir[PATH_MAX] = {0};
    utils_join_path(sub_dir, sizeof(sub_dir), dir.path, "sub");
    expect_eq(mkdir(sub_dir, 0750), 0);
    expect(path_is_dir(sub_dir));

    char alpha_path[PATH_MAX] = {0};
    utils_join_path(alpha_path, sizeof(alpha_path), dir.path, "alpha.txt");
    test_write_file(test_loc_here(), alpha_path, "hello", 5);

    expect(path_is_file(alpha_path));
    expect(!path_is_dir(alpha_path));
    expect(file_exists(alpha_path));
    expect_eq(file_len_p(alpha_path), 5);

    char missing[PATH_MAX] = {0};
    utils_join_path(missing, sizeof(missing), dir.path, "does_not_exist");
    expect(!file_exists(missing));
}

static void t_save_fs_dir_it(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    char sub_dir[PATH_MAX] = {0};
    utils_join_path(sub_dir, sizeof(sub_dir), dir.path, "sub");
    expect_eq(mkdir(sub_dir, 0750), 0);

    static const char *const hidden_names[] = { ".hidden", ".dotfile" };
    for (size_t i = 0; i < array_len(hidden_names); ++i) {
        char p[PATH_MAX] = {0};
        utils_join_path(p, sizeof(p), dir.path, hidden_names[i]);
        test_write_file(test_loc_here(), p, "dot", 3);
    }

    char alpha_path[PATH_MAX] = {0};
    char beta_path[PATH_MAX] = {0};
    utils_join_path(alpha_path, sizeof(alpha_path), dir.path, "alpha.txt");
    utils_join_path(beta_path, sizeof(beta_path), dir.path, "beta.bin");
    test_write_file(test_loc_here(), alpha_path, "hello", 5);
    test_write_file(test_loc_here(), beta_path, "world!", 6);

    struct dir_it *it = dir_it_open(dir.path);
    require_not_null(it);

    bool seen_alpha = false;
    bool seen_beta = false;
    bool seen_sub = false;
    size_t count = 0;

    while (dir_it_next(it)) {
        const char *name = dir_it_name(it);
        const char *full = dir_it_path(it);
        expect_ne(name[0], '.');

        char exp_full[PATH_MAX] = {0};
        utils_join_path(exp_full, sizeof(exp_full), dir.path, name);
        expect_str_eq(full, exp_full);

        if (strcmp(name, "alpha.txt") == 0) {
            expect(!seen_alpha);
            seen_alpha = true;
        }
        else if (strcmp(name, "beta.bin") == 0) {
            expect(!seen_beta);
            seen_beta = true;
        }
        else if (strcmp(name, "sub") == 0) {
            expect(!seen_sub);
            seen_sub = true;
        }
        else {
            expect_fail("unexpected dir_it entry: %s", name);
        }
        count++;
    }

    expect_eq(count, 3);
    expect(seen_alpha);
    expect(seen_beta);
    expect(seen_sub);

    dir_it_close(it);
    dir_it_close(nullptr);
}

static void t_save_fs_file_tmp_swap(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    // Missing parent dir error path in file_create_tmp().
    char bad_tmp[PATH_MAX] = {0};
    utils_join_path(bad_tmp, sizeof(bad_tmp), dir.path, "no_dir/file.dat");
    test_stderr_clear();
    expect_eq(file_create_tmp(bad_tmp, 64), -1);
    char err_buf[256] = {0};
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0);

    // file_create_tmp + file_tmp_swap + file_len + file_tmp_unlink + file_truncate.
    char target[PATH_MAX] = {0};
    char tmp_path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    utils_join_path(target, sizeof(target), dir.path, "data.bin");
    utils_join_path(tmp_path, sizeof(tmp_path), dir.path, "data.bin.tmp");
    utils_join_path(bak_path, sizeof(bak_path), dir.path, "data.bin.bak");

    static const char v1[] = "first_version_payload";
    int fd1 = file_create_tmp(target, sizeof(v1) - 1);
    if (!expect_ge(fd1, 0)) return;
    expect_eq(file_len(fd1), sizeof(v1) - 1);
    expect_eq(write(fd1, v1, sizeof(v1) - 1), (ssize_t) (sizeof(v1) - 1));
    expect_eq(close(fd1), 0);

    file_tmp_swap(target);
    expect(file_exists(target));
    expect(!file_exists(tmp_path));
    expect(!file_exists(bak_path));

    int fd_rm = file_create_tmp(target, 16);
    if (expect_ge(fd_rm, 0)) expect_eq(close(fd_rm), 0);
    expect(file_exists(tmp_path));
    file_tmp_unlink(target);
    expect(!file_exists(tmp_path));

    // Overwrite swap creates .bak with v1.
    static const char v2[] = "second_version";
    int fd2 = file_create_tmp(target, sizeof(v2) - 1);
    if (!expect_ge(fd2, 0)) return;
    expect_eq(write(fd2, v2, sizeof(v2) - 1), (ssize_t) (sizeof(v2) - 1));
    expect_eq(close(fd2), 0);

    file_tmp_swap(target);
    expect(file_exists(target));
    expect(!file_exists(tmp_path));
    expect(file_exists(bak_path));
    expect_eq(file_len_p(target), sizeof(v2) - 1);
    expect_eq(file_len_p(bak_path), sizeof(v1) - 1);

    // Truncate check.
    file_truncate(target, 6);
    expect_eq(file_len_p(target), 6);

    // file_tmp_commit returns false on missing .tmp or bad dir while keeping target & .bak intact.
    test_stderr_clear();
    expect(!file_tmp_commit(target));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0);
    expect(file_exists(target));
    expect_eq(file_len_p(target), 6);
    expect(file_exists(bak_path));
    expect_eq(file_len_p(bak_path), sizeof(v1) - 1);

    test_stderr_clear();
    expect(!file_tmp_commit(bad_tmp));
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0);

    // Invalid paths: nullptr, "", trailing '/', '.', '..'.
    static const char *const bad_commit_paths[] = {
        nullptr, "", "/dir/", "/", ".", "..", "/dir/.", "/dir/..",
    };
    for (size_t i = 0; i < array_len(bad_commit_paths); ++i) {
        test_scope("bad_commit[%zu]", i) {
            test_stderr_clear();
            expect(!file_tmp_commit(bad_commit_paths[i]));
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0);
        }
    }

    // Bare relative filename in current working directory.
    char old_cwd[PATH_MAX] = {0};
    require_not_null(getcwd(old_cwd, sizeof(old_cwd)));
    require(expect_eq(chdir(dir.path), 0));
    int fd_bare = file_create_tmp("bare.dat", 4);
    if (expect_ge(fd_bare, 0)) {
        expect_eq(write(fd_bare, "bare", 4), 4);
        expect_eq(close(fd_bare), 0);
        expect(file_tmp_commit("bare.dat"));
        expect(file_exists("bare.dat"));
        expect(!file_exists("bare.dat.tmp"));
        expect_eq(file_len_p("bare.dat"), 4U);
    }
    expect_eq(chdir(old_cwd), 0);
}

static void t_save_fs_mfile(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    char target[PATH_MAX] = {0};
    char tmp_path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};
    utils_join_path(target, sizeof(target), dir.path, "data.bin");
    utils_join_path(tmp_path, sizeof(tmp_path), dir.path, "data.bin.tmp");
    utils_join_path(bak_path, sizeof(bak_path), dir.path, "data.bin.bak");

    static const char v1[] = "first_version_payload";
    struct mfilew mfw1 = mfilew_create_tmp(target, sizeof(v1) - 1);
    require_not_null(mfw1.ptr);
    memcpy(mfw1.ptr, v1, sizeof(v1) - 1);
    mfilew_close(&mfw1);
    expect_null(mfw1.ptr);

    file_tmp_swap(target);
    struct mfile mf1 = mfile_open(target);
    require_not_null(mf1.ptr);
    expect_eq(mf1.len, sizeof(v1) - 1);
    expect_mem_eq(mf1.ptr, v1, sizeof(v1) - 1);
    mfile_close(&mf1);
    expect_null(mf1.ptr);

    static const char v2[] = "second_version";
    struct mfilew mfw2 = mfilew_create_tmp(target, sizeof(v2) - 1);
    require_not_null(mfw2.ptr);
    memcpy(mfw2.ptr, v2, sizeof(v2) - 1);
    mfilew_close(&mfw2);
    expect_null(mfw2.ptr);

    file_tmp_swap(target);
    expect(!file_exists(tmp_path));
    expect(file_exists(bak_path));

    struct mfile mf2 = mfile_open(target);
    require_not_null(mf2.ptr);
    expect_eq(mf2.len, sizeof(v2) - 1);
    expect_mem_eq(mf2.ptr, v2, sizeof(v2) - 1);
    mfile_close(&mf2);

    struct mfile mfbak = mfile_open(bak_path);
    require_not_null(mfbak.ptr);
    expect_eq(mfbak.len, sizeof(v1) - 1);
    expect_mem_eq(mfbak.ptr, v1, sizeof(v1) - 1);
    mfile_close(&mfbak);

    // mfile_open failure cases: nullptr, "", missing, directory, 0-byte file.
    char missing_path[PATH_MAX] = {0};
    char empty_path[PATH_MAX] = {0};
    utils_join_path(missing_path, sizeof(missing_path), dir.path, "missing.bin");
    utils_join_path(empty_path, sizeof(empty_path), dir.path, "empty.bin");
    test_write_file(test_loc_here(), empty_path, "", 0);

    static const char *const exp_errs[] = {
        "invalid file path",
        "invalid file path",
        "unable to open",
        "not a regular file",
        "unable to mmap empty file",
    };
    const char *bad_mfile_paths[] = {
        nullptr, "", missing_path, dir.path, empty_path,
    };
    for (size_t i = 0; i < array_len(bad_mfile_paths); ++i) {
        test_scope("mfile_fail[%zu]", i) {
            test_stderr_clear();
            struct mfile bad = mfile_open(bad_mfile_paths[i]);
            expect(mfile_is_nil(bad));
            expect_null(bad.ptr);
            expect_eq(bad.len, 0U);
            char err_buf[256] = {0};
            expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
            expect_not_null(strstr(err_buf, exp_errs[i]));
        }
    }
}

static void t_save_fs_mfile_writer(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_save_test_XXXXXX");
    require(dir.ok);

    // mfile_writer round-trip including mfile_writer_reset().
    char text_path[PATH_MAX] = {0};
    utils_join_path(text_path, sizeof(text_path), dir.path, "out.txt");

    struct mfile_writer writer = {0};
    mfile_writer_close(&writer);
    mfile_writer_open(&writer, text_path, 256);
    mfile_write(&writer, "discarded");
    expect_eq(mfile_writer_reset(&writer), &writer);
    mfile_write(&writer, "alpha=");
    mfile_writef(&writer, "%d:%s", 42, "ok");
    mfile_writer_close(&writer);
    expect_null(writer.mfile.ptr);
    expect_null(writer.it);
    expect_null(writer.end);
    expect_eq(writer.path[0], '\0');
    mfile_writer_close(&writer);

    struct mfile mftxt = mfile_open(text_path);
    require_not_null(mftxt.ptr);
    static const char exp_txt[] = "alpha=42:ok";
    expect_eq(mftxt.len, sizeof(exp_txt) - 1);
    expect_mem_eq(mftxt.ptr, exp_txt, sizeof(exp_txt) - 1);
    mfile_close(&mftxt);

    // 0-byte mfile_writer round-trip.
    char empty_txt_path[PATH_MAX] = {0};
    utils_join_path(empty_txt_path, sizeof(empty_txt_path), dir.path, "empty.txt");
    mfile_writer_open(&writer, empty_txt_path, 64);
    mfile_writer_close(&writer);
    expect(file_exists(empty_txt_path));
    expect_eq(file_len_p(empty_txt_path), 0U);
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void save_fuzz_mem_free(struct save **save)
{
    if (save && *save) {
        save_mem_free(*save);
        *save = nullptr;
    }
}

static void save_fuzz_file_free(struct save **save)
{
    if (save && *save) {
        save_file_close(*save);
        *save = nullptr;
    }
}

static void save_fuzz_bytes_free(uint8_t **ptr)
{
    if (ptr && *ptr) {
        mem_free(*ptr);
        *ptr = nullptr;
    }
}

static void save_fuzz_vec32_free(struct vec32 **v)
{
    if (v && *v) {
        vec32_free(*v);
        *v = nullptr;
    }
}

static void save_fuzz_vec64_free(struct vec64 **v)
{
    if (v && *v) {
        vec64_free(*v);
        *v = nullptr;
    }
}

static void save_fuzz_decode_at(struct save *save, size_t skip)
{
    test_stderr_clear();
    save_mem_reset(save);
    if (skip) expect_eq(save_read_skip(save, skip), skip);
    struct htable ht = {0};
    (void) save_read_htable(save, &ht);
    htable_free(&ht);

    test_stderr_clear();
    save_mem_reset(save);
    if (skip) expect_eq(save_read_skip(save, skip), skip);
    locus_cleanup(save_fuzz_vec32_free) struct vec32 *v32 = nullptr;
    (void) save_read_vec32(save, &v32);

    test_stderr_clear();
    save_mem_reset(save);
    if (skip) expect_eq(save_read_skip(save, skip), skip);
    locus_cleanup(save_fuzz_vec64_free) struct vec64 *v64 = nullptr;
    (void) save_read_vec64(save, &v64);

    test_stderr_clear();
    save_mem_reset(save);
    if (skip) expect_eq(save_read_skip(save, skip), skip);
    struct bits b = {0};
    bits_init(&b);
    (void) bits_load(&b, save);
    bits_free(&b);

    test_stderr_clear();
    save_mem_reset(save);
    if (skip) expect_eq(save_read_skip(save, skip), skip);
    struct heap hp = {0};
    heap_init(&hp);
    (void) heap_load(&hp, save);
    heap_free(&hp);

    test_stderr_clear();
    save_mem_reset(save);
    if (skip) expect_eq(save_read_skip(save, skip), skip);
    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    if (strbuf_load(&sb, save))
        expect_eq(strbuf_cstr(&sb)[sb.len], '\0');
}

static void save_fuzz_decode_blob(const uint8_t *data, size_t len)
{
    locus_cleanup(save_fuzz_mem_free) struct save *save = save_mem_alloc();
    require_not_null(save);

    if (len && data)
        expect_eq(save_write(save, data, len), len);

    save_fuzz_decode_at(save, 0);

    size_t cap = save_cap(save);
    if (len <= cap) {
        size_t pad = cap - len;
        if (len && pad)
            memmove((uint8_t *) save_bytes(save) + pad, save_bytes(save), len);
        if (pad)
            memset(save_bytes(save), 0, pad);
        save_fuzz_decode_at(save, pad);
    }
}

static void save_fuzz_mutate_and_decode(struct test_fuzz *fz, struct save *ser)
{
    size_t slen = save_len(ser);
    size_t cap = slen + 64;
    locus_cleanup(save_fuzz_bytes_free) uint8_t *buf = mem_alloc(cap);
    require_not_null(buf);
    if (slen) memcpy(buf, save_bytes(ser), slen);

    size_t mlen = test_fuzz_mutate(fz, buf, slen, cap);
    save_fuzz_decode_blob(buf, mlen);
}

enum save_fuzz_op_kind : uint8_t
{
    save_fuzz_op_u8 = 0,
    save_fuzz_op_u32,
    save_fuzz_op_u64,
    save_fuzz_op_pod,
    save_fuzz_op_magic,
    save_fuzz_op_blob,
    save_fuzz_op_skip,
    save_fuzz_op_copy,
    save_fuzz_op_big,
};

struct save_fuzz_pod
{
    uint32_t a;
    uint64_t b;
};

struct save_fuzz_op
{
    enum save_fuzz_op_kind kind;
    union
    {
        uint8_t u8;
        uint32_t u32;
        uint64_t u64;
        struct save_fuzz_pod pod;
        enum save_magic magic;
        struct { uint8_t data[64]; size_t len; } blob;
    };
};

static void save_fuzz_mem_stream(struct test_fuzz *fz)
{
    locus_cleanup(save_fuzz_mem_free) struct save *save = save_mem_alloc();
    require_not_null(save);

    struct save_fuzz_op ops[24] = {0};
    size_t n_ops = (size_t) test_fuzz_range(fz, 1, array_len(ops));
    bool did_big = false;
    size_t big_len = 0;
    locus_cleanup(save_fuzz_bytes_free) uint8_t *big_buf = nullptr;
    size_t total = 0;

    for (size_t i = 0; i < n_ops; ++i) {
        struct save_fuzz_op *op = &ops[i];
        if (!did_big && i == n_ops - 1 && test_fuzz_chance(fz, 1, 8)) {
            op->kind = save_fuzz_op_big;
            did_big = true;
            big_len = (size_t) test_fuzz_range(fz, save_test_chunk_bytes + 128,
                                               save_test_chunk_bytes + 8192);
            big_buf = mem_alloc(big_len);
            require_not_null(big_buf);
            test_fuzz_bytes(fz, big_buf, big_len);
            expect_eq(save_write(save, big_buf, big_len), big_len);
            total += big_len;
            continue;
        }

        op->kind = (enum save_fuzz_op_kind) test_fuzz_range(fz, 0, save_fuzz_op_copy);
        switch (op->kind)
        {
        case save_fuzz_op_u8:
        {
            op->u8 = (uint8_t) test_fuzz_u32(fz);
            save_write_value(save, op->u8);
            total += sizeof(op->u8);
            break;
        }
        case save_fuzz_op_u32:
        {
            op->u32 = test_fuzz_u32(fz);
            save_write_value(save, op->u32);
            total += sizeof(op->u32);
            break;
        }
        case save_fuzz_op_u64:
        {
            op->u64 = test_fuzz_edge_u64(fz);
            save_write_value(save, op->u64);
            total += sizeof(op->u64);
            break;
        }
        case save_fuzz_op_pod:
        {
            op->pod.a = test_fuzz_u32(fz);
            op->pod.b = test_fuzz_edge_u64(fz);
            save_write_from(save, &op->pod);
            total += sizeof(op->pod);
            break;
        }
        case save_fuzz_op_magic:
        {
            op->magic = (enum save_magic) test_fuzz_range(fz, 1, save_magic_len - 1);
            save_write_magic(save, op->magic);
            total += sizeof(uint8_t);
            break;
        }
        case save_fuzz_op_blob:
        case save_fuzz_op_skip:
        case save_fuzz_op_copy:
        {
            op->blob.len = test_fuzz_len(fz, 1, sizeof(op->blob.data));
            test_fuzz_bytes(fz, op->blob.data, op->blob.len);
            expect_eq(save_write(save, op->blob.data, op->blob.len), op->blob.len);
            total += op->blob.len;
            break;
        }
        default: { break; }
        }
    }

    expect_eq(save_len(save), total);
    if (did_big) expect_gt(save_cap(save), save_test_chunk_bytes);

    save_mem_reset(save);
    for (size_t i = 0; i < n_ops; ++i) {
        const struct save_fuzz_op *op = &ops[i];
        switch (op->kind)
        {
        case save_fuzz_op_u8:  { expect_eq(save_read_type(save, uint8_t), op->u8); break; }
        case save_fuzz_op_u32: { expect_eq(save_read_type(save, uint32_t), op->u32); break; }
        case save_fuzz_op_u64: { expect_eq(save_read_type(save, uint64_t), op->u64); break; }
        case save_fuzz_op_pod:
        {
            struct save_fuzz_pod got = {0};
            save_read_into(save, &got);
            expect_eq(got.a, op->pod.a);
            expect_eq(got.b, op->pod.b);
            break;
        }
        case save_fuzz_op_magic: { expect(save_read_magic(save, op->magic)); break; }
        case save_fuzz_op_blob:
        {
            uint8_t got[64] = {0};
            expect_eq(save_read(save, got, op->blob.len), op->blob.len);
            expect_mem_eq(got, op->blob.data, op->blob.len);
            break;
        }
        case save_fuzz_op_skip:
        {
            expect_eq(save_read_skip(save, op->blob.len), op->blob.len);
            break;
        }
        case save_fuzz_op_copy:
        {
            locus_cleanup(save_fuzz_mem_free) struct save *dst = save_mem_alloc();
            require_not_null(dst);
            expect_eq(save_copy(dst, save, op->blob.len), op->blob.len);
            expect_eq(save_len(dst), op->blob.len);
            expect_mem_eq(save_bytes(dst), op->blob.data, op->blob.len);
            break;
        }
        case save_fuzz_op_big:
        {
            locus_cleanup(save_fuzz_bytes_free) uint8_t *got = mem_alloc(big_len);
            require_not_null(got);
            expect_eq(save_read(save, got, big_len), big_len);
            expect_mem_eq(got, big_buf, big_len);
            break;
        }
        }
    }
    expect_eq(save_len(save), total);
}

static void save_fuzz_mem_mutated_blobs(struct test_fuzz *fz)
{
    locus_cleanup(save_fuzz_mem_free) struct save *ser = save_mem_alloc();
    require_not_null(ser);

    struct htable ht = {0};
    size_t ht_n = (size_t) test_fuzz_range(fz, 0, 8);
    for (size_t i = 0; i < ht_n; ++i) {
        uint64_t k = test_fuzz_u64(fz);
        if (!k) k = 1;
        (void) htable_put(&ht, k, test_fuzz_edge_u64(fz));
    }
    save_write_htable(ser, &ht);
    htable_free(&ht);
    save_fuzz_mutate_and_decode(fz, ser);

    save_mem_reset(ser);
    locus_cleanup(save_fuzz_vec32_free) struct vec32 *v32 = nullptr;
    size_t v32_n = (size_t) test_fuzz_range(fz, 0, 12);
    for (size_t i = 0; i < v32_n; ++i)
        v32 = vec32_append(v32, test_fuzz_u32(fz));
    save_write_vec32(ser, v32);
    save_fuzz_mutate_and_decode(fz, ser);

    save_mem_reset(ser);
    struct bits bits = {0};
    bits_init(&bits);
    size_t bit_n = (size_t) test_fuzz_range(fz, 0, 160);
    for (size_t i = 0; i < bit_n; ++i)
        if (test_fuzz_bool(fz)) bits_put(&bits, i);
    bits_save(&bits, ser);
    bits_free(&bits);
    save_fuzz_mutate_and_decode(fz, ser);

    save_mem_reset(ser);
    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    char sb_tmp[64] = {0};
    size_t sb_len = test_fuzz_len(fz, 0, sizeof(sb_tmp));
    test_fuzz_bytes(fz, sb_tmp, sb_len);
    strbuf_set(&sb, make_str(sb_tmp, sb_len));
    strbuf_save(&sb, ser);
    save_fuzz_mutate_and_decode(fz, ser);
}

static void t_save_mem_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(128);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            save_fuzz_decode_blob(in, len);
            continue;
        }

        // 1. Random write/read/skip/copy sequence (with occasional >40 KB chunk growth).
        save_fuzz_mem_stream(&fz);

        // 2. Mutated valid serialized blobs (htable, vec32, bits, strbuf).
        save_fuzz_mem_mutated_blobs(&fz);

        // 3. Pure random bytes into all decoders.
        uint8_t rand_buf[256] = {0};
        size_t rand_len = test_fuzz_len(&fz, 0, sizeof(rand_buf));
        test_fuzz_bytes(&fz, rand_buf, rand_len);
        save_fuzz_decode_blob(rand_buf, rand_len);
    }
}

static void save_fuzz_file_roundtrip(
        struct test_fuzz *fz, const char *rt_path, const char *bak_path)
{
    // 1. Random-size save_file_create -> write -> close -> load round-trip.
    uint8_t ver1 = (uint8_t) test_fuzz_u32(fz);
    size_t plen = test_fuzz_len(fz, 0, 64 * 1024);
    locus_cleanup(save_fuzz_bytes_free) uint8_t *payload = mem_alloc(plen ? plen : 1);
    locus_cleanup(save_fuzz_bytes_free) uint8_t *got = mem_alloc(plen ? plen : 1);
    require_not_null(payload);
    require_not_null(got);
    test_fuzz_bytes(fz, payload, plen);

    struct save *w1 = save_file_create(rt_path, ver1);
    require_not_null(w1);
    expect_eq(save_file_version(w1), ver1);
    expect_eq(save_write(w1, payload, plen), plen);
    save_file_close(w1);

    {
        locus_cleanup(save_fuzz_file_free) struct save *r1 = save_file_load(rt_path);
        require_not_null(r1);
        expect_eq(save_file_version(r1), ver1);
        expect_eq(save_cap(r1), 17U + plen);
        if (plen) {
            expect_eq(save_read(r1, got, plen), plen);
            expect_mem_eq(got, payload, plen);
        }
        expect(save_eof(r1));
    }

    // 2. Overwrite to exercise .bak swap and verify both generations.
    uint8_t ver2 = (uint8_t) (ver1 ^ 0x5AU);
    uint64_t marker = test_fuzz_u64(fz);
    struct save *w2 = save_file_create(rt_path, ver2);
    require_not_null(w2);
    save_write_value(w2, marker);
    save_file_close(w2);
    expect(file_exists(bak_path));

    {
        locus_cleanup(save_fuzz_file_free) struct save *r2 = save_file_load(rt_path);
        require_not_null(r2);
        expect_eq(save_file_version(r2), ver2);
        expect_eq(save_read_type(r2, uint64_t), marker);
        expect(save_eof(r2));
    }
    {
        locus_cleanup(save_fuzz_file_free) struct save *rbak = save_file_load(bak_path);
        require_not_null(rbak);
        expect_eq(save_file_version(rbak), ver1);
        expect_eq(save_cap(rbak), 17U + plen);
        if (plen) {
            memset(got, 0, plen);
            expect_eq(save_read(rbak, got, plen), plen);
            expect_mem_eq(got, payload, plen);
        }
        expect(save_eof(rbak));
    }
}

static void save_fuzz_file_corrupt(
        struct test_fuzz *fz, const char *rt_path, const char *fuzz_path)
{
    uint8_t mbuf[128] = {0};
    size_t raw_len = 0;
    save_read_raw_file(test_loc_here(), rt_path, mbuf, sizeof(mbuf), &raw_len);
    if (!expect_eq(raw_len, 25U)) return;

    size_t mlen = raw_len;
    if (test_fuzz_bool(fz)) {
        mlen = (size_t) test_fuzz_range(fz, 0, 16);
    }
    else {
        mlen = test_fuzz_mutate(fz, mbuf, raw_len, sizeof(mbuf));
        if (mlen >= 17) {
            size_t hdr_idx = test_fuzz_index(fz, 16);
            uint64_t exp_hdr = hdr_idx < 8 ? save_expected_magic_top : save_expected_magic_seal;
            uint8_t exp_byte = (uint8_t) (exp_hdr >> ((hdr_idx % 8) * 8));
            if (mbuf[hdr_idx] == exp_byte)
                mbuf[hdr_idx] ^= (uint8_t) test_fuzz_range(fz, 1, 255);
        }
    }

    test_write_file(test_loc_here(), fuzz_path, mbuf, mlen);
    test_stderr_clear();
    struct save *bad = save_file_load(fuzz_path);
    expect_null(bad);
    if (bad) save_file_close(bad);
}

static void t_save_file_fuzz(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir = {0};
    char fuzz_path[PATH_MAX] = {0};
    char rt_path[PATH_MAX] = {0};
    char bak_path[PATH_MAX] = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(16);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        if (!dir.ok) {
            dir = test_tmp_dir_open("/tmp/locus_save_fuzz_XXXXXX");
            require(dir.ok);
            utils_join_path(fuzz_path, sizeof(fuzz_path), dir.path, "fuzz.save");
            utils_join_path(rt_path, sizeof(rt_path), dir.path, "roundtrip.save");
            utils_join_path(bak_path, sizeof(bak_path), dir.path, "roundtrip.save.bak");
        }

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            test_write_file(test_loc_here(), fuzz_path, in, len);
            locus_cleanup(save_fuzz_file_free) struct save *s = save_file_load(fuzz_path);
            if (s) {
                (void) save_file_version(s);
                uint8_t tmp[64] = {0};
                (void) save_read(s, tmp, sizeof(tmp));
            }
            continue;
        }

        save_fuzz_file_roundtrip(&fz, rt_path, bak_path);
        save_fuzz_file_corrupt(&fz, rt_path, fuzz_path);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case save_tests[] = {
    test_case(save_mem_write_read),
    test_case(save_mem_magic),
    test_case(save_mem_growth),
    test_case(save_mem_copy_eof),
    test_case(save_file_roundtrip),
    test_case(save_file_backup_swap),
    test_case(save_file_create_errors),
    test_case(save_file_load_errors),
    test_case(save_prof_ops),
    test_case(save_fs_path_queries),
    test_case(save_fs_dir_it),
    test_case(save_fs_file_tmp_swap),
    test_case(save_fs_mfile),
    test_case(save_fs_mfile_writer),
    test_fuzz_case(save_mem_fuzz),
    test_fuzz_case(save_file_fuzz),
};
