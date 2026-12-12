/* fs_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void fs_check_parent(struct test_loc loc, struct str in, struct str exp)
{
    test_scope_push(loc, "in='%.*s'", str_fmt(in));
    expect(str_eq(path_parent(in), exp));
    test_scope_pop();
}

static void fs_check_norm(struct test_loc loc, struct str in, struct str exp)
{
    test_scope_push(loc, "in='%.*s'", str_fmt(in));
    locus_cleanup(strbuf_free) struct strbuf dst = {0};
    path_normalize(&dst, in);
    expect(str_eq(strbuf_str(&dst), exp));

    // In-place aliasing safety.
    strbuf_set(&dst, in);
    path_normalize(&dst, strbuf_str(&dst));
    expect(str_eq(strbuf_str(&dst), exp));
    test_scope_pop();
}

static void fs_check_join(
        struct test_loc loc, struct str base, struct str sub, struct str exp)
{
    test_scope_push(loc, "base='%.*s' sub='%.*s'", str_fmt(base), str_fmt(sub));
    locus_cleanup(strbuf_free) struct strbuf dst = {0};
    path_join(&dst, base, sub);
    expect(str_eq(strbuf_str(&dst), exp));

    // Aliasing base with dst.
    strbuf_set(&dst, base);
    path_join(&dst, strbuf_str(&dst), sub);
    expect(str_eq(strbuf_str(&dst), exp));

    // Aliasing sub with dst.
    strbuf_set(&dst, sub);
    path_join(&dst, base, strbuf_str(&dst));
    expect(str_eq(strbuf_str(&dst), exp));
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// path cases
// -----------------------------------------------------------------------------

static void t_fs_path_parent_and_base(void)
{
    fs_check_parent(test_loc_here(), str_lit("/"), str_lit("/"));
    fs_check_parent(test_loc_here(), str_lit("///"), str_lit("/"));
    fs_check_parent(test_loc_here(), str_lit("/foo"), str_lit("/"));
    fs_check_parent(test_loc_here(), str_lit("/foo/"), str_lit("/"));
    fs_check_parent(test_loc_here(), str_lit("/foo///"), str_lit("/"));
    fs_check_parent(test_loc_here(), str_lit("///foo"), str_lit("/"));
    fs_check_parent(test_loc_here(), str_lit("/foo/bar"), str_lit("/foo"));
    fs_check_parent(test_loc_here(), str_lit("/foo/bar/"), str_lit("/foo"));
    fs_check_parent(test_loc_here(), str_lit("/foo///bar///"), str_lit("/foo"));
    fs_check_parent(test_loc_here(), str_lit("/a/b/c"), str_lit("/a/b"));

    fs_check_parent(test_loc_here(), str_lit("foo"), str_lit("."));
    fs_check_parent(test_loc_here(), str_lit("foo/"), str_lit("."));
    fs_check_parent(test_loc_here(), str_lit("foo/bar"), str_lit("foo"));
    fs_check_parent(test_loc_here(), str_lit("foo/bar/"), str_lit("foo"));
    fs_check_parent(test_loc_here(), str_lit("a//b/"), str_lit("a"));
    fs_check_parent(test_loc_here(), str_lit("."), str_lit("."));
    fs_check_parent(test_loc_here(), str_lit(".."), str_lit("."));
    fs_check_parent(test_loc_here(), str_nil(), str_lit("."));

    // Chained zero-allocation ascent on a non-NUL-terminated slice.
    struct str p = str_head(str_lit("/a/b/c/ignored"), 7);
    p = path_parent(p);
    expect(str_eq(p, str_lit("/a/b")));
    p = path_parent(p);
    expect(str_eq(p, str_lit("/a")));
    p = path_parent(p);
    expect(str_eq(p, str_lit("/")));
    p = path_parent(p);
    expect(str_eq(p, str_lit("/")));

    expect(str_eq(path_base(str_lit("/a/b/file.txt")), str_lit("file.txt")));
    expect(str_eq(path_base(str_lit("/a/b/dir///")), str_lit("dir")));
    expect(str_eq(path_base(str_lit("solo")), str_lit("solo")));
    expect(str_eq(path_base(str_lit("/")), str_lit("/")));
    expect(str_eq(path_base(str_lit("///")), str_lit("/")));
    expect(str_empty(path_base(str_nil())));
}

static void t_fs_path_normalize_and_join(void)
{
    fs_check_norm(test_loc_here(), str_nil(), str_lit(""));
    fs_check_norm(test_loc_here(), str_lit("/"), str_lit("/"));
    fs_check_norm(test_loc_here(), str_lit("///"), str_lit("/"));
    fs_check_norm(test_loc_here(), str_lit("/foo/bar/"), str_lit("/foo/bar"));
    fs_check_norm(test_loc_here(), str_lit("/foo///bar///"), str_lit("/foo/bar"));
    fs_check_norm(test_loc_here(), str_lit("a//b/c/"), str_lit("a/b/c"));
    fs_check_norm(test_loc_here(), str_lit("solo/"), str_lit("solo"));
    fs_check_norm(test_loc_here(), str_lit("/a/./b/../c/"), str_lit("/a/c"));
    fs_check_norm(test_loc_here(), str_lit("/a/.."), str_lit("/"));
    fs_check_norm(test_loc_here(), str_lit("/../../a"), str_lit("/a"));
    fs_check_norm(test_loc_here(), str_lit("./a/b/.."), str_lit("a"));
    fs_check_norm(test_loc_here(), str_lit("a/.."), str_lit("."));
    fs_check_norm(test_loc_here(), str_lit("a/../../b"), str_lit("../b"));
    fs_check_norm(test_loc_here(), str_lit("../a/.."), str_lit(".."));

    fs_check_join(test_loc_here(), str_lit("/a/b"), str_lit("c"), str_lit("/a/b/c"));
    fs_check_join(test_loc_here(), str_lit("/a/b///"), str_lit("c"), str_lit("/a/b/c"));
    fs_check_join(test_loc_here(), str_lit("/"), str_lit("c"), str_lit("/c"));
    fs_check_join(test_loc_here(), str_lit("///"), str_lit("c"), str_lit("/c"));
    fs_check_join(test_loc_here(), str_lit("/a/b"), str_lit("/abs/x"), str_lit("/abs/x"));
    fs_check_join(test_loc_here(), str_nil(), str_lit("rel"), str_lit("rel"));
    fs_check_join(test_loc_here(), str_lit("/a/b"), str_nil(), str_lit("/a/b"));
    fs_check_join(test_loc_here(), str_lit("a"), str_lit("b"), str_lit("a/b"));
}

static void t_fs_path_ext_and_name(void)
{
    expect(str_eq(path_ext(str_lit("/dir/map.locus")), str_lit(".locus")));
    expect(str_eq(path_ext(str_lit("/dir/.secret.locus")), str_lit(".locus")));
    expect(str_eq(path_ext(str_lit("archive.tar.gz")), str_lit(".gz")));
    expect(str_empty(path_ext(str_lit("/dir/.hidden"))));
    expect(str_empty(path_ext(str_lit("/dir.ext/noext"))));
    expect(str_empty(path_ext(str_lit("trailing."))));
    expect(str_empty(path_ext(str_lit("/"))));
    expect(str_empty(path_ext(str_nil())));

    expect(path_has_ext(str_lit("map.locus"), str_lit(".locus")));
    expect(path_has_ext(str_lit("MAP.LOCUS"), str_lit(".locus")));
    expect(path_has_ext(str_lit("map.locus"), str_lit("locus")));
    expect(path_has_ext(str_lit("map.LOCUS"), str_lit("LoCuS")));
    expect(path_has_ext(str_lit("/a/b/map.locus"), str_lit(".locus")));
    expect(path_has_ext(str_lit("/a/.secret.locus"), str_lit(".locus")));
    expect(path_has_ext(str_lit("anything"), str_nil()));
    // Dotfiles without a stem and lone "." suffix must not match.
    expect(!path_has_ext(str_lit("/dir/.locus"), str_lit(".locus")));
    expect(!path_has_ext(str_lit("/dir/.locus"), str_lit("locus")));
    expect(!path_has_ext(str_lit("foo."), str_lit(".")));
    expect(!path_has_ext(str_lit("/dir/."), str_lit(".")));
    expect(!path_has_ext(str_lit("/dir.locus/plain"), str_lit(".locus")));
    expect(!path_has_ext(str_lit("notlocus"), str_lit("locus")));
    expect(!path_has_ext(str_lit("map.txt"), str_lit(".locus")));

    expect(path_is_valid_name(str_lit("maps")));
    expect(path_is_valid_name(str_lit(".hidden")));
    expect(!path_is_valid_name(str_nil()));
    expect(!path_is_valid_name(str_lit(".")));
    expect(!path_is_valid_name(str_lit("..")));
    expect(!path_is_valid_name(str_lit("a/b")));
    expect(!path_is_valid_name(str_lit("/")));
    static constexpr char with_nul[] = { 'a', '\0', 'b' };
    expect(!path_is_valid_name(make_str(with_nul, sizeof(with_nul))));
}

static void t_fs_file_fmt_size(void)
{
    locus_cleanup(strbuf_free) struct strbuf sb = {0};

    expect_str_eq(file_fmt_size(&sb, 0), "0 B");
    strbuf_clear(&sb);
    expect_str_eq(file_fmt_size(&sb, 1023), "1023 B");
    strbuf_clear(&sb);
    expect_str_eq(file_fmt_size(&sb, 1536), "1.5 KB");
    strbuf_clear(&sb);
    expect_str_eq(file_fmt_size(&sb, 2ULL * 1024ULL * 1024ULL), "2.0 MB");
    strbuf_clear(&sb);
    expect_str_eq(file_fmt_size(&sb, 3ULL * 1024ULL * 1024ULL * 1024ULL), "3.0 GB");

    // Appending onto a non-empty strbuf preserves prefix and returns tail pointer.
    strbuf_set(&sb, str_lit("size="));
    const char *tail = file_fmt_size(&sb, 2048);
    expect_str_eq(tail, "2.0 KB");
    expect_str_eq(strbuf_cstr(&sb), "size=2.0 KB");
}


// -----------------------------------------------------------------------------
// filesystem cases
// -----------------------------------------------------------------------------

static void t_fs_file_stat(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_test_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf file_path = {0};
    locus_cleanup(strbuf_free) struct strbuf sub_path = {0};
    locus_cleanup(strbuf_free) struct strbuf link_file = {0};
    locus_cleanup(strbuf_free) struct strbuf link_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf link_broken = {0};
    locus_cleanup(strbuf_free) struct strbuf missing = {0};

    path_join(&file_path, root, str_lit("data.bin"));
    path_join(&sub_path, root, str_lit("sub"));
    path_join(&link_file, root, str_lit("link_file"));
    path_join(&link_dir, root, str_lit("link_dir"));
    path_join(&link_broken, root, str_lit("link_broken"));
    path_join(&missing, root, str_lit("missing"));

    static constexpr char payload[] = "hello locus";
    test_write_file(test_loc_here(), strbuf_cstr(&file_path), payload, sizeof(payload) - 1);
    require(dir_create(strbuf_str(&sub_path)));
    require(symlink(strbuf_cstr(&file_path), strbuf_cstr(&link_file)) == 0);
    require(symlink(strbuf_cstr(&sub_path), strbuf_cstr(&link_dir)) == 0);
    require(symlink(strbuf_cstr(&missing), strbuf_cstr(&link_broken)) == 0);

    struct file_info fi = {0};
    expect(file_stat(strbuf_str(&file_path), &fi));
    expect(fi.exists && fi.is_file && !fi.is_dir && !fi.is_symlink);
    expect_eq(fi.size, sizeof(payload) - 1);
    expect_gt(fi.mtime, 0);
    expect(path_is_file(strbuf_str(&file_path)));
    expect(!path_is_dir(strbuf_str(&file_path)));

    expect(file_stat(strbuf_str(&sub_path), &fi));
    expect(fi.exists && fi.is_dir && !fi.is_file && !fi.is_symlink);
    expect(path_is_dir(strbuf_str(&sub_path)));
    expect(!path_is_file(strbuf_str(&sub_path)));

    expect(file_stat(strbuf_str(&link_file), &fi));
    expect(fi.exists && fi.is_file && !fi.is_dir && fi.is_symlink);
    expect_eq(fi.size, sizeof(payload) - 1);

    expect(file_stat(strbuf_str(&link_dir), &fi));
    expect(fi.exists && fi.is_dir && !fi.is_file && fi.is_symlink);

    // Non-NUL-terminated slice works across the syscall boundary.
    locus_cleanup(strbuf_free) struct strbuf padded = {0};
    strbuf_set(&padded, strbuf_str(&file_path));
    strbuf_append(&padded, str_lit("_EXTRA"));
    expect(file_stat(str_head(strbuf_str(&padded), file_path.len), &fi));
    expect(fi.exists && fi.is_file);

    static constexpr char embedded_nul[] = "/tmp/\0bad";
    const struct str misses[] = {
        strbuf_str(&missing),
        strbuf_str(&link_broken),
        str_nil(),
        make_str(embedded_nul, sizeof(embedded_nul) - 1),
    };
    for (size_t i = 0; i < array_len(misses); ++i) {
        fi = (struct file_info) {
            .exists = true, .is_dir = true, .is_file = true, .is_symlink = true,
            .size = 99, .mtime = 42,
        };
        expect(!file_stat(misses[i], &fi));
        expect(!fi.exists && !fi.is_dir && !fi.is_file && !fi.is_symlink);
        expect_eq(fi.size, 0U);
        expect_eq(fi.mtime, 0);
        expect(!path_is_dir(misses[i]));
        expect(!path_is_file(misses[i]));
    }
}

static void t_fs_mfile(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_mfile_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf fpath = {0};
    locus_cleanup(strbuf_free) struct strbuf empty_p = {0};
    path_join(&fpath, root, str_lit("doc.txt"));
    path_join(&empty_p, root, str_lit("empty.txt"));

    test_write_file(test_loc_here(), strbuf_cstr(&fpath), "hello locus", 11);
    test_write_file(test_loc_here(), strbuf_cstr(&empty_p), "", 0);

    locus_cleanup(mfile_close) struct mfile mf = mfile_open(strbuf_str(&fpath));
    require(!mfile_is_nil(mf));
    expect(str_eq(mfile_str(mf), str_lit("hello locus")));
    mfile_close(&mf);
    mfile_close(&mf);
    mfile_close(nullptr);
    expect(mfile_is_nil(mf));

    // Empty file rejected by default, accepted when allow_empty = true; errors preserve errno silently.
    test_stderr_clear();
    expect(mfile_open_opt(strbuf_str(&empty_p), true, &mf));
    expect(mfile_is_nil(mf));

    errno = 0;
    expect(!mfile_open_opt(strbuf_str(&empty_p), false, &mf));
    expect_eq(errno, ENODATA);
    errno = 0;
    expect(!mfile_open_opt(root, true, &mf));
    expect_eq(errno, EISDIR);
    errno = 0;
    expect(!mfile_open_opt(str_nil(), true, &mf));
    expect_eq(errno, EINVAL);
    static constexpr char nul_path[] = "/tmp/\0bad";
    errno = 0;
    expect(!mfile_open_opt(make_str(nul_path, sizeof(nul_path) - 1), true, &mf));
    expect_eq(errno, EINVAL);

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}

static void t_fs_dir_create_and_resolve(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_dir_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf sub = {0};
    locus_cleanup(strbuf_free) struct strbuf nested = {0};
    path_join(&sub, root, str_lit("created"));
    path_join(&nested, root, str_lit("missing_parent/child"));

    expect(dir_create(strbuf_str(&sub)));
    expect(path_is_dir(strbuf_str(&sub)));
    expect(!dir_create(strbuf_str(&sub)));
    expect(!dir_create(strbuf_str(&nested)));
    expect(!dir_create(str_nil()));

    locus_cleanup(strbuf_free) struct strbuf cwd = {0};
    require(path_cwd(&cwd));
    expect(path_is_dir(strbuf_str(&cwd)));

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    locus_cleanup(strbuf_free) struct strbuf sub_slash = {0};
    strbuf_set(&sub_slash, strbuf_str(&sub));
    strbuf_append(&sub_slash, str_lit("///"));
    expect(path_resolve_dir(&resolved, strbuf_str(&sub_slash), root));
    expect(str_eq(strbuf_str(&resolved), strbuf_str(&sub)));

    // Relative dir resolves to an absolute normalized path, and aliasing dst works.
    expect(path_resolve_dir(&resolved, str_lit("."), root));
    expect(str_eq(strbuf_str(&resolved), strbuf_str(&cwd)));
    strbuf_set(&resolved, strbuf_str(&sub_slash));
    expect(path_resolve_dir(&resolved, strbuf_str(&resolved), strbuf_str(&resolved)));
    expect(str_eq(strbuf_str(&resolved), strbuf_str(&sub)));

    expect(path_resolve_dir(&resolved, strbuf_str(&nested), root));
    expect(str_eq(strbuf_str(&resolved), root));
    expect(path_resolve_dir(&resolved, strbuf_str(&nested), strbuf_str(&nested)));
    expect(str_eq(strbuf_str(&resolved), strbuf_str(&cwd)));
}

static void t_fs_dir_it_and_list(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_list_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf p = {0};

    path_join(&p, root, str_lit("zeta_dir"));
    require(dir_create(strbuf_str(&p)));
    path_join(&p, root, str_lit("AlphaDir"));
    require(dir_create(strbuf_str(&p)));
    path_join(&p, root, str_lit(".hidden_dir"));
    require(dir_create(strbuf_str(&p)));

    path_join(&p, root, str_lit("Beta.LOCUS"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "1234", 4);
    path_join(&p, root, str_lit("alpha.locus"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "1", 1);
    path_join(&p, root, str_lit("notes.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "abc", 3);
    path_join(&p, root, str_lit(".secret.locus"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "h", 1);
    path_join(&p, root, str_lit(".locus"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "x", 1);

    // Direct dir_it_open_opt edge cases & bounds.
    expect_null(dir_it_open_opt(str_nil(), false));
    expect(str_empty(dir_it_name(nullptr)));
    expect(str_empty(dir_it_path(nullptr)));
    dir_it_close(nullptr);

    struct dir_it *it = dir_it_open_opt(root, false);
    require_not_null(it);
    expect(dir_it_ok(it));
    expect(!dir_it_ok(nullptr));
    expect(str_empty(dir_it_name(it)));
    size_t visible = 0;
    while (dir_it_next(it)) {
        struct str nm = dir_it_name(it);
        expect(nm.len > 0 && nm.str[0] != '.');
        expect(str_ends_with(dir_it_path(it), nm));
        visible++;
    }
    expect(dir_it_ok(it));
    expect_eq(visible, 5U);
    expect(str_empty(dir_it_name(it)));
    dir_it_close(it);

    // Trailing slashes on root are normalized without producing "//" before the entry name.
    locus_cleanup(strbuf_free) struct strbuf slashed = strbuf_from(root);
    strbuf_append(&slashed, str_lit("///"));
    it = dir_it_open(strbuf_str(&slashed));
    require_not_null(it);
    expect(dir_it_next(it));
    expect(!str_contains(str_drop_head(dir_it_path(it), root.len), str_lit("//")));
    expect(dir_it_ok(it));
    dir_it_close(it);

    locus_cleanup(dir_entry_arr_free) dir_entry_arr entries = {0};

    // Filtered by .locus, show_hidden=true: .secret.locus matches, .locus dotfile does not.
    require(dir_list(root, (struct dir_list_opts) {
        .show_hidden = true, .ext = str_lit(".locus"),
    }, &entries));
    require(expect_eq(entries.len, 6U));
    expect(str_eq(strbuf_str(&entries.v[0].name), str_lit(".hidden_dir")));
    expect(str_eq(strbuf_str(&entries.v[1].name), str_lit("AlphaDir")));
    expect(str_eq(strbuf_str(&entries.v[2].name), str_lit("zeta_dir")));
    expect(str_eq(strbuf_str(&entries.v[3].name), str_lit(".secret.locus")));
    expect(str_eq(strbuf_str(&entries.v[4].name), str_lit("alpha.locus")));
    expect(str_eq(strbuf_str(&entries.v[5].name), str_lit("Beta.LOCUS")));

    // Missing directory returns false and clears entries.
    path_join(&p, root, str_lit("nonexistent"));
    expect(!dir_list(strbuf_str(&p), (struct dir_list_opts) {0}, &entries));
    expect_eq(entries.len, 0U);
}


static void t_fs_cwd_large_buf(void)
{
    // path_cwd succeeds even when destination buffer capacity already exceeds 65536.
    locus_cleanup(strbuf_free) struct strbuf normal = {0};
    locus_cleanup(strbuf_free) struct strbuf big = {0};
    require(path_cwd(&normal));
    strbuf_reserve(&big, 70000);
    expect(path_cwd(&big));
    expect(str_eq(strbuf_str(&normal), strbuf_str(&big)));
}

static void t_fs_file_write_atomic(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_atomic_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf p_nobak = {0};
    locus_cleanup(strbuf_free) struct strbuf p_bak = {0};
    locus_cleanup(strbuf_free) struct strbuf bak_file = {0};
    locus_cleanup(strbuf_free) struct strbuf tmp_file = {0};
    locus_cleanup(strbuf_free) struct strbuf missing_dir = {0};
    path_join(&p_nobak, root, str_lit("nobak.txt"));
    path_join(&p_bak, root, str_lit("bak.txt"));
    path_join(&bak_file, root, str_lit("bak.txt.bak"));
    path_join(&tmp_file, root, str_lit("bak.txt.tmp"));
    path_join(&missing_dir, root, str_lit("no_such_dir/out.txt"));

    // New file without backup leaves no .tmp or .bak.
    expect(file_write_atomic(strbuf_str(&p_nobak), "v1", 2, false));
    locus_cleanup(mfile_close) struct mfile mf = mfile_open(strbuf_str(&p_nobak));
    require(!mfile_is_nil(mf));
    expect(str_eq(mfile_str(mf), str_lit("v1")));
    mfile_close(&mf);

    // Overwrite without backup does not create .bak.
    expect(file_write_atomic(strbuf_str(&p_nobak), "v2_longer", 9, false));
    mf = mfile_open(strbuf_str(&p_nobak));
    require(!mfile_is_nil(mf));
    expect(str_eq(mfile_str(mf), str_lit("v2_longer")));
    mfile_close(&mf);

    // New file + overwrite with backup creates .bak holding previous contents.
    expect(file_write_atomic(strbuf_str(&p_bak), "old_data", 8, true));
    expect(!file_exists(strbuf_str(&bak_file)));
    expect(file_write_atomic(strbuf_str(&p_bak), "new", 3, true));
    expect(file_exists(strbuf_str(&bak_file)));
    expect(!file_exists(strbuf_str(&tmp_file)));

    mf = mfile_open(strbuf_str(&p_bak));
    require(!mfile_is_nil(mf));
    expect(str_eq(mfile_str(mf), str_lit("new")));
    mfile_close(&mf);

    mf = mfile_open(strbuf_str(&bak_file));
    require(!mfile_is_nil(mf));
    expect(str_eq(mfile_str(mf), str_lit("old_data")));
    mfile_close(&mf);

    // Empty payload produces a 0-byte file.
    expect(file_write_atomic(strbuf_str(&p_nobak), nullptr, 0, false));
    expect(mfile_open_opt(strbuf_str(&p_nobak), true, &mf));
    expect(mfile_is_nil(mf));

    // Missing parent directory fails cleanly with ENOENT and zero stderr.
    test_stderr_clear();
    errno = 0;
    expect(!file_write_atomic(strbuf_str(&missing_dir), "x", 1, true));
    expect_eq(errno, ENOENT);
    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
    expect(!file_exists(strbuf_str(&missing_dir)));
}

struct fs_walk_collect
{
    size_t count;
    bool saw_deep;
    bool saw_skip_child;
    bool saw_hidden;
    bool saw_link_child;
    bool saw_broken;
    uint32_t max_depth_seen;
    size_t stop_after;
};

static enum dir_walk_ctrl fs_walk_cb(const struct dir_walk_entry *e, void *ctx)
{
    struct fs_walk_collect *c = ctx;
    c->count++;
    if (e->depth > c->max_depth_seen) c->max_depth_seen = e->depth;
    if (c->stop_after && c->count >= c->stop_after) return dir_walk_stop;

    if (str_eq(e->rel_path, str_lit("a/deep/two.txt")) && str_eq(e->name, str_lit("two.txt")))
        c->saw_deep = (e->depth == 2);
    if (str_eq(e->name, str_lit("ignored.txt"))) c->saw_skip_child = true;
    if (str_eq(e->name, str_lit(".hidden.txt"))) c->saw_hidden = true;
    if (str_eq(e->rel_path, str_lit("link_a/one.txt"))) c->saw_link_child = true;
    if (str_eq(e->name, str_lit("link_broken"))) c->saw_broken = true;

    if (str_eq(e->name, str_lit("skip"))) return dir_walk_skip_dir;
    return dir_walk_continue;
}

static void t_fs_dir_create_all_and_walk(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_walk_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf p = {0};

    expect(dir_create_all(str_lit("/")));
    expect(dir_create_all(str_lit(".")));
    errno = 0;
    expect(!dir_create_all(str_nil()));
    expect_eq(errno, EINVAL);

    path_join(&p, root, str_lit("walk/a/deep///"));
    expect(dir_create_all(strbuf_str(&p)));
    expect(dir_create_all(strbuf_str(&p)));

    path_join(&p, root, str_lit("walk/skip"));
    expect(dir_create_all(strbuf_str(&p)));

    path_join(&p, root, str_lit("walk/top.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "1", 1);
    errno = 0;
    expect(!dir_create_all(strbuf_str(&p)));
    expect_eq(errno, EEXIST);

    path_join(&p, root, str_lit("walk/top.txt/child"));
    errno = 0;
    expect(!dir_create_all(strbuf_str(&p)));
    expect_eq(errno, ENOTDIR);

    path_join(&p, root, str_lit("walk/.hidden.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "h", 1);
    path_join(&p, root, str_lit("walk/a/one.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "1", 1);
    path_join(&p, root, str_lit("walk/a/deep/two.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "2", 1);
    path_join(&p, root, str_lit("walk/skip/ignored.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "x", 1);

    locus_cleanup(strbuf_free) struct strbuf walk_root = {0};
    locus_cleanup(strbuf_free) struct strbuf link_target = {0};
    locus_cleanup(strbuf_free) struct strbuf link_path = {0};
    path_join(&walk_root, root, str_lit("walk"));

    path_join(&link_target, strbuf_str(&walk_root), str_lit("a"));
    path_join(&link_path, strbuf_str(&walk_root), str_lit("link_a"));
    require(symlink(strbuf_cstr(&link_target), strbuf_cstr(&link_path)) == 0);

    path_join(&link_path, strbuf_str(&walk_root), str_lit("link_loop"));
    require(symlink(strbuf_cstr(&walk_root), strbuf_cstr(&link_path)) == 0);

    path_join(&link_target, strbuf_str(&walk_root), str_lit("missing"));
    path_join(&link_path, strbuf_str(&walk_root), str_lit("link_broken"));
    require(symlink(strbuf_cstr(&link_target), strbuf_cstr(&link_path)) == 0);
    errno = 0;
    expect(!dir_create_all(strbuf_str(&link_path)));
    expect_eq(errno, EEXIST);

    struct fs_walk_collect c = {0};
    expect(dir_walk(strbuf_str(&walk_root), (struct dir_walk_opts) {0}, fs_walk_cb, &c));
    expect(c.saw_deep && !c.saw_skip_child && !c.saw_hidden && !c.saw_link_child && !c.saw_broken);

    struct fs_walk_collect d1 = {0};
    expect(dir_walk(strbuf_str(&walk_root), (struct dir_walk_opts) { .max_depth = 1 },
            fs_walk_cb, &d1));
    expect_eq(d1.max_depth_seen, 0U);

    struct fs_walk_collect sym = {0};
    expect(dir_walk(strbuf_str(&walk_root),
            (struct dir_walk_opts) { .show_hidden = true, .follow_symlinks = true },
            fs_walk_cb, &sym));
    expect(sym.saw_hidden && sym.saw_link_child && !sym.saw_broken);

    struct fs_walk_collect stop = { .stop_after = 1 };
    expect(dir_walk(strbuf_str(&walk_root), (struct dir_walk_opts) {0}, fs_walk_cb, &stop));
    expect_eq(stop.count, 1U);

    test_stderr_clear();
    errno = 0;
    expect(!dir_walk(strbuf_str(&link_target), (struct dir_walk_opts) {0}, fs_walk_cb, &c));
    expect_eq(errno, ENOENT);
    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case fs_tests[] = {
    test_case(fs_path_parent_and_base),
    test_case(fs_path_normalize_and_join),
    test_case(fs_path_ext_and_name),
    test_case(fs_file_fmt_size),
    test_case(fs_file_stat),
    test_case(fs_mfile),
    test_case(fs_dir_create_and_resolve),
    test_case(fs_dir_it_and_list),
    test_case(fs_cwd_large_buf),
    test_case(fs_file_write_atomic),
    test_case(fs_dir_create_all_and_walk),
};
