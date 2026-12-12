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

    // Aliasing both base and sub with dst when equal.
    if (str_eq(base, sub)) {
        strbuf_set(&dst, base);
        path_join(&dst, strbuf_str(&dst), strbuf_str(&dst));
        expect(str_eq(strbuf_str(&dst), exp));
    }
    test_scope_pop();
}

static void fs_check_stem(struct test_loc loc, struct str in, struct str exp)
{
    test_scope_push(loc, "in='%.*s'", str_fmt(in));
    struct str base = path_base(in);
    struct str ext = path_ext(in);
    struct str stem = path_stem(in);
    expect(str_eq(stem, exp));
    expect_eq(stem.len + ext.len, base.len);
    if (base.len) {
        expect(str_starts_with(base, stem));
        expect(str_ends_with(base, ext));
    }
    test_scope_pop();
}

static void fs_check_rel(
        struct test_loc loc, struct str base, struct str path, struct str exp)
{
    test_scope_push(loc, "base='%.*s' path='%.*s'", str_fmt(base), str_fmt(path));
    locus_cleanup(strbuf_free) struct strbuf dst = {0};

    expect(path_rel(&dst, base, path));
    expect(str_eq(strbuf_str(&dst), exp));

    // Self-aliasing dst == base.
    strbuf_set(&dst, base);
    expect(path_rel(&dst, strbuf_str(&dst), path));
    expect(str_eq(strbuf_str(&dst), exp));

    // Self-aliasing dst == path.
    strbuf_set(&dst, path);
    expect(path_rel(&dst, base, strbuf_str(&dst)));
    expect(str_eq(strbuf_str(&dst), exp));
    test_scope_pop();
}

static void fs_check_rel_err(
        struct test_loc loc, struct str base, struct str path, int exp_errno)
{
    test_scope_push(loc, "base_len=%zu path_len=%zu", base.len, path.len);
    locus_cleanup(strbuf_free) struct strbuf dst = strbuf_from(str_lit("stale"));
    errno = 0;
    expect(!path_rel(&dst, base, path));
    expect_eq(errno, exp_errno);
    expect(strbuf_empty(&dst));

    strbuf_set(&dst, base);
    errno = 0;
    expect(!path_rel(&dst, strbuf_str(&dst), path));
    expect_eq(errno, exp_errno);
    expect(strbuf_empty(&dst));

    strbuf_set(&dst, path);
    errno = 0;
    expect(!path_rel(&dst, base, strbuf_str(&dst)));
    expect_eq(errno, exp_errno);
    expect(strbuf_empty(&dst));
    test_scope_pop();
}

struct fs_home_guard
{
    bool had_home;
    struct strbuf saved;
};

static void fs_home_guard_restore(struct fs_home_guard *g)
{
    if (g->had_home) setenv("HOME", strbuf_cstr(&g->saved), 1);
    else unsetenv("HOME");
    strbuf_free(&g->saved);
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

static void t_fs_path_stem_and_predicates(void)
{
    expect(path_is_abs(str_lit("/")));
    expect(path_is_abs(str_lit("/a/b")));
    expect(!path_is_abs(str_lit("a/b")));
    expect(!path_is_abs(str_lit(".")));
    expect(!path_is_abs(str_lit("")));
    expect(!path_is_abs(str_nil()));

    static constexpr char with_nul[] = { 'a', '/', '\0', 'b' };
    expect(path_is_valid(str_lit("a")));
    expect(path_is_valid(str_lit("/a/b")));
    expect(!path_is_valid(str_nil()));
    expect(!path_is_valid(str_lit("")));
    expect(!path_is_valid(make_str(with_nul, sizeof(with_nul))));

    fs_check_stem(test_loc_here(), str_lit("archive.tar.gz"), str_lit("archive.tar"));
    fs_check_stem(test_loc_here(), str_lit("/dir/map.locus"), str_lit("map"));
    fs_check_stem(test_loc_here(), str_lit(".bashrc"), str_lit(".bashrc"));
    fs_check_stem(test_loc_here(), str_lit("/dir/.secret.locus"), str_lit(".secret"));
    fs_check_stem(test_loc_here(), str_lit("foo."), str_lit("foo."));
    fs_check_stem(test_loc_here(), str_lit("noext"), str_lit("noext"));
    fs_check_stem(test_loc_here(), str_lit("/dir.ext/noext"), str_lit("noext"));
    fs_check_stem(test_loc_here(), str_lit("/"), str_lit("/"));
    fs_check_stem(test_loc_here(), str_lit("///"), str_lit("/"));
    fs_check_stem(test_loc_here(), str_lit("/dir/file.txt///"), str_lit("file"));
    fs_check_stem(test_loc_here(), str_lit("/dir/sub///"), str_lit("sub"));
    fs_check_stem(test_loc_here(), str_lit(""), str_lit(""));
    fs_check_stem(test_loc_here(), str_nil(), str_nil());
}

static void t_fs_path_expand_home(void)
{
    test_stderr_clear();
    const char *orig = getenv("HOME");
    locus_cleanup(fs_home_guard_restore) struct fs_home_guard guard = {
        .had_home = (orig != nullptr),
        .saved = orig ? strbuf_from(make_str_cstr(orig)) : (struct strbuf) {0},
    };

    require(setenv("HOME", "/home/tester", 1) == 0);
    expect(str_eq(path_home(), str_lit("/home/tester")));

    locus_cleanup(strbuf_free) struct strbuf dst = {0};
    expect(path_expand_home(&dst, str_lit("~")));
    expect(str_eq(strbuf_str(&dst), str_lit("/home/tester")));

    expect(path_expand_home(&dst, str_lit("~/sub")));
    expect(str_eq(strbuf_str(&dst), str_lit("/home/tester/sub")));

    expect(path_expand_home(&dst, str_lit("~/")));
    expect(str_eq(strbuf_str(&dst), str_lit("/home/tester")));

    expect(path_expand_home(&dst, str_lit("~///sub/file")));
    expect(str_eq(strbuf_str(&dst), str_lit("/home/tester/sub/file")));

    expect(path_expand_home(&dst, str_lit("~other")));
    expect(str_eq(strbuf_str(&dst), str_lit("~other")));

    expect(path_expand_home(&dst, str_lit("~other/sub")));
    expect(str_eq(strbuf_str(&dst), str_lit("~other/sub")));

    expect(path_expand_home(&dst, str_lit("/abs/path")));
    expect(str_eq(strbuf_str(&dst), str_lit("/abs/path")));

    // Self-aliasing dst == path.
    strbuf_set(&dst, str_lit("~/sub"));
    expect(path_expand_home(&dst, strbuf_str(&dst)));
    expect(str_eq(strbuf_str(&dst), str_lit("/home/tester/sub")));

    strbuf_set(&dst, str_lit("~other"));
    expect(path_expand_home(&dst, strbuf_str(&dst)));
    expect(str_eq(strbuf_str(&dst), str_lit("~other")));

    // Embedded NUL and empty inputs fail with EINVAL and clear dst.
    static constexpr char nul_home[] = { '~', '/', 'a', '\0', 'b' };
    strbuf_set(&dst, str_lit("stale"));
    errno = 0;
    expect(!path_expand_home(&dst, make_str(nul_home, sizeof(nul_home))));
    expect_eq(errno, EINVAL);
    expect(strbuf_empty(&dst));

    strbuf_set(&dst, str_lit("stale"));
    errno = 0;
    expect(!path_expand_home(&dst, str_nil()));
    expect_eq(errno, EINVAL);
    expect(strbuf_empty(&dst));

    // Unset HOME -> false + ENOENT + cleared dst for "~" and "~/sub"; "~other" succeeds.
    require(unsetenv("HOME") == 0);
    expect(str_empty(path_home()));

    strbuf_set(&dst, str_lit("stale"));
    errno = 0;
    expect(!path_expand_home(&dst, str_lit("~")));
    expect_eq(errno, ENOENT);
    expect(strbuf_empty(&dst));

    strbuf_set(&dst, str_lit("~/sub"));
    errno = 0;
    expect(!path_expand_home(&dst, strbuf_str(&dst)));
    expect_eq(errno, ENOENT);
    expect(strbuf_empty(&dst));

    expect(path_expand_home(&dst, str_lit("~other")));
    expect(str_eq(strbuf_str(&dst), str_lit("~other")));

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}

static void t_fs_path_rel(void)
{
    test_stderr_clear();

    fs_check_rel(test_loc_here(), str_lit("/a/b"), str_lit("/a/b"), str_lit("."));
    fs_check_rel(test_loc_here(), str_lit("/a/b///"), str_lit("/a/b/."), str_lit("."));
    fs_check_rel(test_loc_here(), str_lit("/"), str_lit("/"), str_lit("."));
    fs_check_rel(test_loc_here(), str_lit("a/b"), str_lit("a/b"), str_lit("."));
    fs_check_rel(test_loc_here(), str_lit("."), str_lit("."), str_lit("."));

    fs_check_rel(test_loc_here(), str_lit("/a/b"), str_lit("/a/b/c/d"), str_lit("c/d"));
    fs_check_rel(test_loc_here(), str_lit("/"), str_lit("/a/b"), str_lit("a/b"));
    fs_check_rel(test_loc_here(), str_lit("."), str_lit("a/b"), str_lit("a/b"));
    fs_check_rel(test_loc_here(), str_lit("a"), str_lit("a/b/c"), str_lit("b/c"));

    fs_check_rel(test_loc_here(), str_lit("/a/b"), str_lit("/a/c"), str_lit("../c"));
    fs_check_rel(test_loc_here(), str_lit("a/b"), str_lit("a/c/d"), str_lit("../c/d"));

    fs_check_rel(test_loc_here(), str_lit("/a/b/c"), str_lit("/a"), str_lit("../.."));
    fs_check_rel(test_loc_here(), str_lit("/a/b"), str_lit("/"), str_lit("../.."));
    fs_check_rel(test_loc_here(), str_lit("a/b"), str_lit("."), str_lit("../.."));

    // dst == base == path.
    locus_cleanup(strbuf_free) struct strbuf same = strbuf_from(str_lit("/a/b/c"));
    expect(path_rel(&same, strbuf_str(&same), strbuf_str(&same)));
    expect(str_eq(strbuf_str(&same), str_lit(".")));

    static constexpr char nul_a[] = { '/', 'a', '\0', 'b' };
    struct str nul = make_str(nul_a, sizeof(nul_a));
    fs_check_rel_err(test_loc_here(), str_lit("/a/b"), str_lit("a/b"), EINVAL);
    fs_check_rel_err(test_loc_here(), str_lit("a/b"), str_lit("/a/b"), EINVAL);
    fs_check_rel_err(test_loc_here(), str_lit(".."), str_lit("a"), EINVAL);
    fs_check_rel_err(test_loc_here(), str_lit("../a"), str_lit("b"), EINVAL);
    fs_check_rel_err(test_loc_here(), str_lit("a/../../b"), str_lit("c"), EINVAL);
    fs_check_rel_err(test_loc_here(), nul, str_lit("/a"), EINVAL);
    fs_check_rel_err(test_loc_here(), str_lit("/a"), nul, EINVAL);
    fs_check_rel_err(test_loc_here(), str_nil(), str_lit("/a"), EINVAL);
    fs_check_rel_err(test_loc_here(), str_lit("/a"), str_lit(""), EINVAL);

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}

static void t_fs_path_realpath(void)
{
    test_stderr_clear();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_rp_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf sub = {0};
    locus_cleanup(strbuf_free) struct strbuf file = {0};
    locus_cleanup(strbuf_free) struct strbuf link_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf link_file = {0};
    locus_cleanup(strbuf_free) struct strbuf link_broken = {0};
    locus_cleanup(strbuf_free) struct strbuf missing = {0};

    path_join(&sub, root, str_lit("sub"));
    path_join(&file, strbuf_str(&sub), str_lit("target.txt"));
    path_join(&link_dir, root, str_lit("link_dir"));
    path_join(&link_file, root, str_lit("link_file"));
    path_join(&link_broken, root, str_lit("link_broken"));
    path_join(&missing, root, str_lit("missing"));

    require(dir_create(strbuf_str(&sub)));
    test_write_file(test_loc_here(), strbuf_cstr(&file), "rp", 2);
    require(symlink(strbuf_cstr(&sub), strbuf_cstr(&link_dir)) == 0);
    require(symlink(strbuf_cstr(&file), strbuf_cstr(&link_file)) == 0);
    require(symlink(strbuf_cstr(&missing), strbuf_cstr(&link_broken)) == 0);

    locus_cleanup(strbuf_free) struct strbuf root_rp = {0};
    locus_cleanup(strbuf_free) struct strbuf exp_file = {0};
    locus_cleanup(strbuf_free) struct strbuf exp_sub = {0};
    require(path_realpath(&root_rp, root));
    path_join(&exp_sub, strbuf_str(&root_rp), str_lit("sub"));
    path_join(&exp_file, strbuf_str(&exp_sub), str_lit("target.txt"));

    locus_cleanup(strbuf_free) struct strbuf got = {0};
    locus_cleanup(strbuf_free) struct strbuf dotdot = {0};
    path_join(&dotdot, strbuf_str(&link_dir), str_lit("../sub/./target.txt"));
    expect(path_realpath(&got, strbuf_str(&dotdot)));
    expect(str_eq(strbuf_str(&got), strbuf_str(&exp_file)));

    expect(path_realpath(&got, strbuf_str(&link_file)));
    expect(str_eq(strbuf_str(&got), strbuf_str(&exp_file)));

    // Self-aliasing on valid path.
    strbuf_set(&got, strbuf_str(&link_dir));
    expect(path_realpath(&got, strbuf_str(&got)));
    expect(str_eq(strbuf_str(&got), strbuf_str(&exp_sub)));

    // Error paths clear dst and preserve errno.
    strbuf_set(&got, str_lit("stale"));
    errno = 0;
    expect(!path_realpath(&got, strbuf_str(&missing)));
    expect_eq(errno, ENOENT);
    expect(strbuf_empty(&got));

    strbuf_set(&got, strbuf_str(&link_broken));
    errno = 0;
    expect(!path_realpath(&got, strbuf_str(&got)));
    expect_eq(errno, ENOENT);
    expect(strbuf_empty(&got));

    static constexpr char nul_p[] = { '/', 't', 'm', 'p', '\0', 'x' };
    strbuf_set(&got, str_lit("stale"));
    errno = 0;
    expect(!path_realpath(&got, make_str(nul_p, sizeof(nul_p))));
    expect_eq(errno, EINVAL);
    expect(strbuf_empty(&got));

    strbuf_set(&got, str_lit("stale"));
    errno = 0;
    expect(!path_realpath(&got, str_nil()));
    expect_eq(errno, EINVAL);
    expect(strbuf_empty(&got));

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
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
    const struct {
        struct str path;
        int exp_errno;
    } misses[] = {
        { strbuf_str(&missing), ENOENT },
        { strbuf_str(&link_broken), ENOENT },
        { str_nil(), EINVAL },
        { make_str(embedded_nul, sizeof(embedded_nul) - 1), EINVAL },
    };
    for (size_t i = 0; i < array_len(misses); ++i) {
        fi = (struct file_info) {
            .exists = true, .is_dir = true, .is_file = true, .is_symlink = true,
            .size = 99, .mtime = 42,
        };
        errno = 0;
        expect(!file_stat(misses[i].path, &fi));
        expect_eq(errno, misses[i].exp_errno);
        expect(!fi.exists && !fi.is_dir && !fi.is_file && !fi.is_symlink);
        expect_eq(fi.size, 0U);
        expect_eq(fi.mtime, 0);
        expect(!path_is_dir(misses[i].path));
        expect(!path_is_file(misses[i].path));
    }

    // file_exists: regular, dir, valid symlink -> true; broken symlink / ENOTDIR / NUL / empty -> false.
    test_stderr_clear();
    expect(file_exists(strbuf_str(&file_path)));
    expect(file_exists(strbuf_str(&sub_path)));
    expect(file_exists(strbuf_str(&link_file)));
    expect(!file_exists(strbuf_str(&link_broken)));
    expect(!file_exists(strbuf_str(&missing)));
    expect(!file_exists(str_nil()));
    expect(!file_exists(make_str(embedded_nul, sizeof(embedded_nul) - 1)));

    locus_cleanup(strbuf_free) struct strbuf enotdir = {0};
    path_join(&enotdir, strbuf_str(&file_path), str_lit("child"));
    expect(!file_exists(strbuf_str(&enotdir)));

    // file_remove: symlink (preserves target), broken symlink, regular file, dir -> EISDIR, missing -> ENOENT.
    expect(file_remove(strbuf_str(&link_file)));
    expect(!file_exists(strbuf_str(&link_file)));
    expect(file_exists(strbuf_str(&file_path)));

    expect(file_remove(strbuf_str(&link_broken)));
    struct file_info bfi = {0};
    expect(!file_stat(strbuf_str(&link_broken), &bfi));

    expect(file_remove(strbuf_str(&file_path)));
    expect(!file_exists(strbuf_str(&file_path)));

    errno = 0;
    expect(!file_remove(strbuf_str(&file_path)));
    expect_eq(errno, ENOENT);

    errno = 0;
    expect(!file_remove(strbuf_str(&sub_path)));
    expect_eq(errno, EISDIR);

    errno = 0;
    expect(!file_remove(make_str(embedded_nul, sizeof(embedded_nul) - 1)));
    expect_eq(errno, EINVAL);

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}

static void t_fs_file_read_all_and_fd(void)
{
    test_stderr_clear();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_read_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf empty_p = {0};
    locus_cleanup(strbuf_free) struct strbuf data_p = {0};
    locus_cleanup(strbuf_free) struct strbuf link_p = {0};
    locus_cleanup(strbuf_free) struct strbuf sub_p = {0};
    locus_cleanup(strbuf_free) struct strbuf missing_p = {0};

    path_join(&empty_p, root, str_lit("empty.bin"));
    path_join(&data_p, root, str_lit("data.bin"));
    path_join(&link_p, root, str_lit("link.bin"));
    path_join(&sub_p, root, str_lit("sub"));
    path_join(&missing_p, root, str_lit("missing.bin"));

    static constexpr char payload[] = "0123456789abcdef";
    test_write_file(test_loc_here(), strbuf_cstr(&empty_p), "", 0);
    test_write_file(test_loc_here(), strbuf_cstr(&data_p), payload, sizeof(payload) - 1);
    require(symlink(strbuf_cstr(&data_p), strbuf_cstr(&link_p)) == 0);
    require(dir_create(strbuf_str(&sub_p)));

    // file_open_read + file_close.
    file_close(-1);

    struct file_info fi = {0};
    int fd = file_open_read(strbuf_str(&data_p), &fi);
    require(expect_ge(fd, 0));
    expect(fi.exists && fi.is_file && !fi.is_symlink && fi.size == 16U);
    file_close(fd);

    fd = file_open_read(strbuf_str(&link_p), &fi);
    require(expect_ge(fd, 0));
    expect(fi.exists && fi.is_file && fi.is_symlink && fi.size == 16U);
    file_close(fd);

    errno = 0;
    expect_eq(file_open_read(strbuf_str(&sub_p), &fi), -1);
    expect_eq(errno, EISDIR);

    errno = 0;
    expect_eq(file_open_read(strbuf_str(&missing_p), &fi), -1);
    expect_eq(errno, ENOENT);

    static constexpr char nul_p[] = "/tmp/\0bad";
    errno = 0;
    expect_eq(file_open_read(make_str(nul_p, sizeof(nul_p) - 1), nullptr), -1);
    expect_eq(errno, EINVAL);

    // file_read_all: 0-byte, exact max_bytes, max_bytes + 1 -> EFBIG + cleared out, dir, missing.
    locus_cleanup(strbuf_free) struct strbuf out = {0};
    expect(file_read_all(strbuf_str(&empty_p), 0, &out));
    expect_eq(out.len, 0U);
    expect_str_eq(strbuf_cstr(&out), "");

    expect(file_read_all(strbuf_str(&empty_p), 64, &out));
    expect_eq(out.len, 0U);

    expect(file_read_all(strbuf_str(&data_p), 16, &out));
    expect(str_eq(strbuf_str(&out), str_lit("0123456789abcdef")));

    strbuf_set(&out, str_lit("junk"));
    errno = 0;
    expect(!file_read_all(strbuf_str(&data_p), 15, &out));
    expect_eq(errno, EFBIG);
    expect(strbuf_empty(&out));

    strbuf_set(&out, str_lit("junk"));
    errno = 0;
    expect(!file_read_all(strbuf_str(&sub_p), 64, &out));
    expect_eq(errno, EISDIR);
    expect(strbuf_empty(&out));

    errno = 0;
    expect(!file_read_all(strbuf_str(&missing_p), 64, &out));
    expect_eq(errno, ENOENT);
    expect(strbuf_empty(&out));

    errno = 0;
    expect(!file_read_all(make_str(nul_p, sizeof(nul_p) - 1), 64, &out));
    expect_eq(errno, EINVAL);

    // file_read_fd over pipe(): empty, exact cap, cap + 1 -> EFBIG + cleared out, multi-chunk.
    int pfd[2] = { -1, -1 };
    require(pipe(pfd) == 0);
    close(pfd[1]);
    expect(file_read_fd(pfd[0], 16, &out));
    expect_eq(out.len, 0U);
    close(pfd[0]);

    char pipe_buf[4200];
    for (size_t i = 0; i < sizeof(pipe_buf); ++i)
        pipe_buf[i] = (char) ('a' + (i % 26));

    require(pipe(pfd) == 0);
    require(write(pfd[1], pipe_buf, sizeof(pipe_buf)) == (ssize_t) sizeof(pipe_buf));
    close(pfd[1]);
    expect(file_read_fd(pfd[0], sizeof(pipe_buf), &out));
    expect_eq(out.len, sizeof(pipe_buf));
    expect_mem_eq(out.str, pipe_buf, sizeof(pipe_buf));
    close(pfd[0]);

    require(pipe(pfd) == 0);
    require(write(pfd[1], pipe_buf, 65) == 65);
    close(pfd[1]);
    strbuf_set(&out, str_lit("junk"));
    errno = 0;
    expect(!file_read_fd(pfd[0], 64, &out));
    expect_eq(errno, EFBIG);
    expect(strbuf_empty(&out));
    close(pfd[0]);

    int dir_fd = open(strbuf_cstr(&sub_p), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    require(expect_ge(dir_fd, 0));
    errno = 0;
    expect(!file_read_fd(dir_fd, 64, &out));
    expect_eq(errno, EISDIR);
    close(dir_fd);

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}

static void t_fs_file_read_range(void)
{
    test_stderr_clear();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_range_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf data_p = {0};
    locus_cleanup(strbuf_free) struct strbuf empty_p = {0};
    locus_cleanup(strbuf_free) struct strbuf sub_p = {0};
    path_join(&data_p, root, str_lit("data.bin"));
    path_join(&empty_p, root, str_lit("empty.bin"));
    path_join(&sub_p, root, str_lit("sub"));

    static constexpr char payload[] = "0123456789abcdef";
    test_write_file(test_loc_here(), strbuf_cstr(&data_p), payload, sizeof(payload) - 1);
    test_write_file(test_loc_here(), strbuf_cstr(&empty_p), "", 0);
    require(dir_create(strbuf_str(&sub_p)));

    char buf[16] = {0};
    expect(file_read_range(strbuf_str(&data_p), 0, buf, 4));
    expect_mem_eq(buf, "0123", 4);

    expect(file_read_range(strbuf_str(&data_p), 5, buf, 6));
    expect_mem_eq(buf, "56789a", 6);

    expect(file_read_range(strbuf_str(&data_p), 12, buf, 4));
    expect_mem_eq(buf, "cdef", 4);

    expect(file_read_range(strbuf_str(&data_p), 16, nullptr, 0));
    expect(file_read_range(strbuf_str(&empty_p), 0, buf, 0));

    // Premature EOF -> ENODATA.
    errno = 0;
    expect(!file_read_range(strbuf_str(&data_p), 12, buf, 5));
    expect_eq(errno, ENODATA);

    errno = 0;
    expect(!file_read_range(strbuf_str(&data_p), 16, buf, 1));
    expect_eq(errno, ENODATA);

    errno = 0;
    expect(!file_read_range(strbuf_str(&empty_p), 0, buf, 1));
    expect_eq(errno, ENODATA);

    // Offset / length overflows -> EOVERFLOW.
    errno = 0;
    expect(!file_read_range(strbuf_str(&data_p), (uint64_t) INT64_MAX + 1ULL, buf, 0));
    expect_eq(errno, EOVERFLOW);

    errno = 0;
    expect(!file_read_range(strbuf_str(&data_p), (uint64_t) INT64_MAX, buf, 1));
    expect_eq(errno, EOVERFLOW);

    errno = 0;
    expect(!file_read_range(strbuf_str(&data_p), UINT64_MAX - 2ULL, buf, 8));
    expect_eq(errno, EOVERFLOW);

    // Directory / missing / NUL.
    errno = 0;
    expect(!file_read_range(strbuf_str(&sub_p), 0, buf, 1));
    expect_eq(errno, EISDIR);

    static constexpr char nul_p[] = "/tmp/\0bad";
    errno = 0;
    expect(!file_read_range(make_str(nul_p, sizeof(nul_p) - 1), 0, buf, 1));
    expect_eq(errno, EINVAL);

    // Direct fd reads via file_read_range_fd (stateless pread).
    int fd = file_open_read(strbuf_str(&data_p), nullptr);
    require(expect_ge(fd, 0));
    expect(file_read_range_fd(fd, 2, buf, 5));
    expect_mem_eq(buf, "23456", 5);
    expect(file_read_range_fd(fd, 2, buf, 5));
    expect_mem_eq(buf, "23456", 5);
    errno = 0;
    expect(!file_read_range_fd(fd, 14, buf, 3));
    expect_eq(errno, ENODATA);
    errno = 0;
    expect(!file_read_range_fd(fd, (uint64_t) INT64_MAX + 1ULL, buf, 1));
    expect_eq(errno, EOVERFLOW);
    file_close(fd);

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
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
    expect(!file_exists(strbuf_str(&missing_dir)));

    // Existing directory target fails with EISDIR without destroying .bak or leaving .tmp.*.
    locus_cleanup(strbuf_free) struct strbuf dir_target = {0};
    locus_cleanup(strbuf_free) struct strbuf dir_bak = {0};
    path_join(&dir_target, root, str_lit("target_dir"));
    path_join(&dir_bak, root, str_lit("target_dir.bak"));
    require(dir_create(strbuf_str(&dir_target)));
    test_write_file(test_loc_here(), strbuf_cstr(&dir_bak), "keep_bak", 8);

    errno = 0;
    expect(!file_write_atomic(strbuf_str(&dir_target), "x", 1, true));
    expect_eq(errno, EISDIR);
    expect(path_is_dir(strbuf_str(&dir_target)));
    locus_cleanup(strbuf_free) struct strbuf bak_read = {0};
    expect(file_read_all(strbuf_str(&dir_bak), 64, &bak_read));
    expect(str_eq(strbuf_str(&bak_read), str_lit("keep_bak")));

    locus_cleanup(dir_entry_arr_free) dir_entry_arr entries = {0};
    require(dir_list(root, (struct dir_list_opts) { .show_hidden = true }, &entries));
    for (size_t i = 0; i < entries.len; ++i)
        expect(!str_starts_with(strbuf_str(&entries.v[i].name), str_lit(".tmp.")));

    // Trailing slash, ".", "..", empty, embedded NUL -> EINVAL.
    locus_cleanup(strbuf_free) struct strbuf trailing = {0};
    path_join(&trailing, root, str_lit("foo/"));
    static constexpr char nul_p[] = "/tmp/\0bad";
    const struct str bad_paths[] = {
        strbuf_str(&trailing),
        str_lit("."),
        str_lit(".."),
        str_nil(),
        make_str(nul_p, sizeof(nul_p) - 1),
    };
    for (size_t i = 0; i < array_len(bad_paths); ++i) {
        errno = 0;
        expect(!file_write_atomic(bad_paths[i], "x", 1, false));
        expect_eq(errno, EINVAL);
    }

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}

struct fs_atomic_worker_arg
{
    struct str path;
    uint32_t tid;
    size_t iters;
    size_t failures;
    int first_errno;
};

static void *fs_atomic_worker(void *raw)
{
    struct fs_atomic_worker_arg *arg = raw;
    char buf[4096];

    for (size_t iter = 0; iter < arg->iters; ++iter) {
        size_t fill_len = 16 + ((arg->tid * 97 + iter * 73) % 3500);
        char fill = (char) ('A' + ((arg->tid * 7 + iter) % 26));
        int hdr_len = snprintf(buf, sizeof(buf), "T%u:I%zu:F%zu:",
                arg->tid, iter, fill_len);
        if (hdr_len <= 0 || (size_t) hdr_len + fill_len + 5 > sizeof(buf)) {
            arg->failures++;
            continue;
        }
        memset(buf + hdr_len, fill, fill_len);
        memcpy(buf + hdr_len + fill_len, ":END", 4);
        size_t total = (size_t) hdr_len + fill_len + 4;

        if (!file_write_atomic(arg->path, buf, total, false)) {
            if (!arg->failures) arg->first_errno = errno;
            arg->failures++;
        }
    }
    return nullptr;
}

static void t_fs_file_write_atomic_concurrent(void)
{
    test_stderr_clear();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_conc_XXXXXX");
    require(dir.ok);

    struct str root = make_str_cstr(dir.path);
    locus_cleanup(strbuf_free) struct strbuf target = {0};
    path_join(&target, root, str_lit("shared.dat"));

    constexpr size_t n_threads = 4;
    constexpr size_t n_iters = 50;
    pthread_t tids[n_threads] = {0};
    struct fs_atomic_worker_arg args[n_threads] = {0};

    for (uint32_t i = 0; i < n_threads; ++i) {
        args[i] = (struct fs_atomic_worker_arg) {
            .path = strbuf_str(&target),
            .tid = i,
            .iters = n_iters,
        };
        require(pthread_create(&tids[i], nullptr, fs_atomic_worker, &args[i]) == 0);
    }
    for (size_t i = 0; i < n_threads; ++i)
        pthread_join(tids[i], nullptr);

    for (size_t i = 0; i < n_threads; ++i)
        expect_eq_f(args[i].failures, 0U, "tid=%zu errno=%d", i, args[i].first_errno);

    // Zero leftover .tmp.* files in directory.
    locus_cleanup(dir_entry_arr_free) dir_entry_arr entries = {0};
    require(dir_list(root, (struct dir_list_opts) { .show_hidden = true }, &entries));
    require(expect_eq(entries.len, 1U));
    expect(str_eq(strbuf_str(&entries.v[0].name), str_lit("shared.dat")));

    // Final file is a complete untorn payload from one worker iteration.
    locus_cleanup(strbuf_free) struct strbuf final = {0};
    require(file_read_all(strbuf_str(&target), 8192, &final));
    struct str s = strbuf_str(&final);
    expect(str_starts_with(s, str_lit("T")));
    expect(str_ends_with(s, str_lit(":END")));

    uint64_t tid = 0, iter = 0, fill_len = 0;
    struct str rest = str_drop_head(s, 1);
    struct str_split c1 = str_cut_str(rest, str_lit(":I"));
    require(c1.ok && str_parse_u64(c1.head, &tid));
    struct str_split c2 = str_cut_str(c1.tail, str_lit(":F"));
    require(c2.ok && str_parse_u64(c2.head, &iter));
    struct str_split c3 = str_cut_char(c2.tail, ':');
    require(c3.ok && str_parse_u64(c3.head, &fill_len));
    expect_lt(tid, n_threads);
    expect_lt(iter, n_iters);

    struct str body = str_drop_tail(c3.tail, 4);
    expect_eq(body.len, (size_t) fill_len);
    char exp_fill = (char) ('A' + ((tid * 7 + iter) % 26));
    for (size_t i = 0; i < body.len; ++i)
        expect_eq(body.str[i], exp_fill);

    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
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

    struct fs_walk_collect d2 = {0};
    expect(dir_walk(strbuf_str(&walk_root), (struct dir_walk_opts) { .max_depth = 2 },
            fs_walk_cb, &d2));
    expect_eq(d2.max_depth_seen, 1U);
    expect(!d2.saw_deep);

    struct fs_walk_collect sym = {0};
    expect(dir_walk(strbuf_str(&walk_root),
            (struct dir_walk_opts) { .show_hidden = true, .follow_symlinks = true },
            fs_walk_cb, &sym));
    expect(sym.saw_hidden && sym.saw_link_child && !sym.saw_broken);

    struct fs_walk_collect stop = { .stop_after = 1 };
    expect(dir_walk(strbuf_str(&walk_root), (struct dir_walk_opts) {0}, fs_walk_cb, &stop));
    expect_eq(stop.count, 1U);

    // Deep nesting + max_depth == 0 caps at dir_walk_depth_max (depths 0..63).
    locus_cleanup(strbuf_free) struct strbuf deep_root = {0};
    locus_cleanup(strbuf_free) struct strbuf deep_leaf = {0};
    path_join(&deep_root, root, str_lit("deep"));
    strbuf_set(&deep_leaf, strbuf_str(&deep_root));
    for (uint32_t i = 0; i < dir_walk_depth_max + 2; ++i)
        strbuf_append(&deep_leaf, str_lit("/d"));
    expect(dir_create_all(strbuf_str(&deep_leaf)));
    path_join(&p, strbuf_str(&deep_leaf), str_lit("leaf.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "z", 1);

    struct fs_walk_collect capped = {0};
    expect(dir_walk(strbuf_str(&deep_root), (struct dir_walk_opts) { .max_depth = 0 },
            fs_walk_cb, &capped));
    expect_eq(capped.max_depth_seen, dir_walk_depth_max - 1);

    // Indirect A -> B -> A symlink cycle terminates cleanly when follow_symlinks = true.
    locus_cleanup(strbuf_free) struct strbuf cyc_root = {0};
    locus_cleanup(strbuf_free) struct strbuf cyc_a = {0};
    locus_cleanup(strbuf_free) struct strbuf cyc_b = {0};
    path_join(&cyc_root, root, str_lit("cyc"));
    path_join(&cyc_a, strbuf_str(&cyc_root), str_lit("A"));
    path_join(&cyc_b, strbuf_str(&cyc_root), str_lit("B"));
    require(dir_create_all(strbuf_str(&cyc_a)));
    require(dir_create_all(strbuf_str(&cyc_b)));
    path_join(&p, strbuf_str(&cyc_a), str_lit("a.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "a", 1);
    path_join(&p, strbuf_str(&cyc_b), str_lit("b.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "b", 1);
    path_join(&p, strbuf_str(&cyc_a), str_lit("to_b"));
    require(symlink("../B", strbuf_cstr(&p)) == 0);
    path_join(&p, strbuf_str(&cyc_b), str_lit("to_a"));
    require(symlink("../A", strbuf_cstr(&p)) == 0);

    struct fs_walk_collect cyc_col = {0};
    expect(dir_walk(strbuf_str(&cyc_root), (struct dir_walk_opts) { .follow_symlinks = true },
            fs_walk_cb, &cyc_col));
    expect_ge(cyc_col.count, 4U);
    expect_le(cyc_col.count, 16U);

    // Symlinked file vs symlinked dir with follow_symlinks = false vs true.
    locus_cleanup(strbuf_free) struct strbuf symf_root = {0};
    path_join(&symf_root, root, str_lit("symf"));
    require(dir_create(strbuf_str(&symf_root)));
    path_join(&p, strbuf_str(&symf_root), str_lit("real.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&p), "r", 1);
    path_join(&link_path, strbuf_str(&symf_root), str_lit("link.txt"));
    require(symlink(strbuf_cstr(&p), strbuf_cstr(&link_path)) == 0);

    struct fs_walk_collect sf_off = {0};
    expect(dir_walk(strbuf_str(&symf_root), (struct dir_walk_opts) { .follow_symlinks = false },
            fs_walk_cb, &sf_off));
    expect_eq(sf_off.count, 2U);

    struct fs_walk_collect sf_on = {0};
    expect(dir_walk(strbuf_str(&symf_root), (struct dir_walk_opts) { .follow_symlinks = true },
            fs_walk_cb, &sf_on));
    expect_eq(sf_on.count, 2U);

    // Unreadable child directory is skipped cleanly when non-root.
    if (geteuid() != 0) {
        locus_cleanup(strbuf_free) struct strbuf perm_root = {0};
        locus_cleanup(strbuf_free) struct strbuf locked = {0};
        path_join(&perm_root, root, str_lit("perm"));
        path_join(&locked, strbuf_str(&perm_root), str_lit("locked"));
        require(dir_create_all(strbuf_str(&locked)));
        path_join(&p, strbuf_str(&locked), str_lit("secret.txt"));
        test_write_file(test_loc_here(), strbuf_cstr(&p), "s", 1);
        path_join(&p, strbuf_str(&perm_root), str_lit("ok.txt"));
        test_write_file(test_loc_here(), strbuf_cstr(&p), "o", 1);
        require(chmod(strbuf_cstr(&locked), 0000) == 0);

        struct fs_walk_collect perm_col = {0};
        expect(dir_walk(strbuf_str(&perm_root), (struct dir_walk_opts) {0},
                fs_walk_cb, &perm_col));
        expect_eq(perm_col.count, 2U);

        require(chmod(strbuf_cstr(&locked), 0755) == 0);
    }

    test_stderr_clear();
    errno = 0;
    expect(!dir_walk(strbuf_str(&link_target), (struct dir_walk_opts) {0}, fs_walk_cb, &c));
    expect_eq(errno, ENOENT);
    char err[256] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct fs_exact_buf
{
    char *ptr;
    size_t len;
};

static struct fs_exact_buf fs_exact_buf_make(const void *src, size_t len)
{
    if (!len) return (struct fs_exact_buf) {0};
    char *ptr = mem_alloc(len);
    if (!ptr) return (struct fs_exact_buf) {0};
    memcpy(ptr, src, len);
    return (struct fs_exact_buf) { .ptr = ptr, .len = len };
}

static void fs_exact_buf_free(struct fs_exact_buf *buf)
{
    mem_free(buf->ptr);
    *buf = (struct fs_exact_buf) {0};
}

static enum dir_walk_ctrl fs_fuzz_walk_noop(const struct dir_walk_entry *, void *)
{
    return dir_walk_continue;
}

struct fs_fuzz_walk_find
{
    struct str target_name;
    bool found;
};

static enum dir_walk_ctrl fs_fuzz_walk_find_cb(const struct dir_walk_entry *e, void *ctx)
{
    struct fs_fuzz_walk_find *st = ctx;
    if (str_eq(e->name, st->target_name)) st->found = true;
    return dir_walk_continue;
}

static size_t fs_fuzz_gen_path(struct test_fuzz *fz, char *buf, size_t cap)
{
    static const char *const tokens[] = {
        "/", "//", "///", ".", "..", "~", "~/", "~other", "a", "dir",
        ".hidden", ".a.b", "file.txt", "archive.tar.gz", "foo.", "MAP.LOCUS",
    };

    size_t len = 0;
    if (test_fuzz_chance(fz, 1, 5)) {
        len = test_fuzz_len(fz, 0, cap);
        test_fuzz_bytes(fz, buf, len);
        return len;
    }

    if (test_fuzz_bool(fz) && len < cap) buf[len++] = '/';
    else if (test_fuzz_chance(fz, 1, 4) && len + 2 <= cap) {
        buf[len++] = '~';
        if (test_fuzz_bool(fz)) buf[len++] = '/';
    }

    size_t segs = (size_t) test_fuzz_range(fz, 0, 8);
    for (size_t i = 0; i < segs && len < cap; ++i) {
        const char *tok = tokens[test_fuzz_index(fz, array_len(tokens))];
        size_t tlen = strlen(tok);
        if (len && buf[len - 1] != '/' && test_fuzz_chance(fz, 3, 4) && len < cap)
            buf[len++] = '/';
        size_t take = locus_min(tlen, cap - len);
        memcpy(buf + len, tok, take);
        len += take;
        if (test_fuzz_chance(fz, 1, 8) && len < cap)
            buf[len++] = '\0';
    }
    if (test_fuzz_chance(fz, 1, 3) && len < cap)
        buf[len++] = '/';
    return len;
}

static void fs_fuzz_check_path_algebra(struct str base, struct str sub)
{
    locus_cleanup(strbuf_free) struct strbuf norm_b = {0};
    locus_cleanup(strbuf_free) struct strbuf norm_b2 = {0};
    locus_cleanup(strbuf_free) struct strbuf alias = {0};

    // path_normalize: idempotence, aliasing, no "//", no trailing '/' except "/".
    path_normalize(&norm_b, base);
    path_normalize(&norm_b2, strbuf_str(&norm_b));
    expect(str_eq(strbuf_str(&norm_b), strbuf_str(&norm_b2)));

    strbuf_set(&alias, base);
    path_normalize(&alias, strbuf_str(&alias));
    expect(str_eq(strbuf_str(&alias), strbuf_str(&norm_b)));

    struct str nb = strbuf_str(&norm_b);
    expect(!str_contains(nb, str_lit("//")));
    if (nb.len > 1) expect_ne(nb.str[nb.len - 1], '/');

    // path_join: aliasing base, sub, and base == sub.
    locus_cleanup(strbuf_free) struct strbuf joined = {0};
    path_join(&joined, base, sub);
    if (path_is_abs(sub)) expect(str_eq(strbuf_str(&joined), sub));

    strbuf_set(&alias, base);
    path_join(&alias, strbuf_str(&alias), sub);
    expect(str_eq(strbuf_str(&alias), strbuf_str(&joined)));

    strbuf_set(&alias, sub);
    path_join(&alias, base, strbuf_str(&alias));
    expect(str_eq(strbuf_str(&alias), strbuf_str(&joined)));

    strbuf_set(&alias, base);
    locus_cleanup(strbuf_free) struct strbuf joined_self = {0};
    path_join(&joined_self, base, base);
    path_join(&alias, strbuf_str(&alias), strbuf_str(&alias));
    expect(str_eq(strbuf_str(&alias), strbuf_str(&joined_self)));

    // path_stem + path_ext == path_base & path_has_ext case-invariance.
    const struct str pair[2] = { base, sub };
    for (size_t i = 0; i < 2; ++i) {
        struct str p = pair[i];
        struct str pbase = path_base(p);
        struct str pext = path_ext(p);
        struct str pstem = path_stem(p);
        expect_eq(pstem.len + pext.len, pbase.len);
        if (pbase.len) {
            expect(str_starts_with(pbase, pstem));
            expect(str_ends_with(pbase, pext));
        }

        if (pext.len > 1 && !str_has_char(pext, '\0')) {
            expect(path_has_ext(p, pext));
            expect(path_has_ext(p, str_drop_head(pext, 1)));
            locus_cleanup(strbuf_free) struct strbuf up = strbuf_from(pext);
            locus_cleanup(strbuf_free) struct strbuf lo = strbuf_from(pext);
            strbuf_to_upper(&up);
            strbuf_to_lower(&lo);
            expect(path_has_ext(p, strbuf_str(&up)));
            expect(path_has_ext(p, strbuf_str(&lo)));
        }
    }

    // path_rel invariants & self-aliasing.
    locus_cleanup(strbuf_free) struct strbuf rel = {0};
    errno = 0;
    bool ok = path_rel(&rel, base, sub);
    int rel_errno = errno;

    if (!path_is_valid(base) || !path_is_valid(sub) ||
        path_is_abs(base) != path_is_abs(sub)) {
        expect(!ok);
        expect_eq(rel_errno, EINVAL);
        expect(strbuf_empty(&rel));
    }
    if (ok) {
        locus_cleanup(strbuf_free) struct strbuf rt_join = {0};
        locus_cleanup(strbuf_free) struct strbuf rt_norm = {0};
        locus_cleanup(strbuf_free) struct strbuf sub_norm = {0};
        path_join(&rt_join, base, strbuf_str(&rel));
        path_normalize(&rt_norm, strbuf_str(&rt_join));
        path_normalize(&sub_norm, sub);
        expect(str_eq(strbuf_str(&rt_norm), strbuf_str(&sub_norm)));
    }

    strbuf_set(&alias, base);
    expect_eq(path_rel(&alias, strbuf_str(&alias), sub), ok);
    expect(str_eq(strbuf_str(&alias), strbuf_str(&rel)));

    strbuf_set(&alias, sub);
    expect_eq(path_rel(&alias, base, strbuf_str(&alias)), ok);
    expect(str_eq(strbuf_str(&alias), strbuf_str(&rel)));

    strbuf_set(&alias, base);
    locus_cleanup(strbuf_free) struct strbuf rel_self = {0};
    bool ok_self = path_rel(&rel_self, base, base);
    expect_eq(path_rel(&alias, strbuf_str(&alias), strbuf_str(&alias)), ok_self);
    expect(str_eq(strbuf_str(&alias), strbuf_str(&rel_self)));
}

static void fs_fuzz_check_nul_isolation(
        const struct str sibling, const struct str sub_dir, struct str tail)
{
    locus_cleanup(strbuf_free) struct strbuf evil_file = strbuf_from(sibling);
    strbuf_push(&evil_file, '\0');
    strbuf_append(&evil_file, tail.len ? tail : str_lit("/junk"));

    locus_cleanup(strbuf_free) struct strbuf evil_dir = strbuf_from(sub_dir);
    strbuf_push(&evil_dir, '\0');
    strbuf_append(&evil_dir, str_lit("/junk"));

    struct str ef = strbuf_str(&evil_file);
    struct str ed = strbuf_str(&evil_dir);
    struct file_info fi = { .exists = true };
    locus_cleanup(strbuf_free) struct strbuf out = strbuf_from(str_lit("stale"));
    struct mfile mf = {0};
    char rbuf[8] = {0};

    errno = 0; expect(!file_stat(ef, &fi)); expect_eq(errno, EINVAL); expect(!fi.exists);
    errno = 0; expect(!file_exists(ef)); expect_eq(errno, EINVAL);
    errno = 0; expect(!file_remove(ef)); expect_eq(errno, EINVAL);
    errno = 0; expect_eq(file_open_read(ef, &fi), -1); expect_eq(errno, EINVAL);
    errno = 0; expect(!file_read_all(ef, 1024, &out)); expect_eq(errno, EINVAL);
    expect(strbuf_empty(&out));
    errno = 0; expect(!file_read_range(ef, 0, rbuf, 4)); expect_eq(errno, EINVAL);
    errno = 0; expect(!file_write_atomic(ef, "EVIL", 4, true)); expect_eq(errno, EINVAL);
    errno = 0; expect(!dir_create(ed)); expect_eq(errno, EINVAL);
    errno = 0; expect(!dir_create_all(ed)); expect_eq(errno, EINVAL);
    errno = 0;
    expect(!dir_walk(ed, (struct dir_walk_opts) {0}, fs_fuzz_walk_noop, nullptr));
    expect_eq(errno, EINVAL);
    errno = 0; expect(!mfile_open_opt(ef, true, &mf)); expect_eq(errno, EINVAL);
    expect(mfile_is_nil(mf));
    strbuf_set(&out, str_lit("stale"));
    errno = 0; expect(!path_realpath(&out, ef)); expect_eq(errno, EINVAL);
    expect(strbuf_empty(&out));
    errno = 0; expect(!path_is_file(ef)); expect_eq(errno, EINVAL);
    errno = 0; expect(!path_is_dir(ed)); expect_eq(errno, EINVAL);

    // Real sibling file must remain intact and untouched.
    expect(file_read_all(sibling, 1024, &out));
    expect(str_eq(strbuf_str(&out), str_lit("SAFE_SIBLING_DATA")));
}

struct fs_fuzz_dir_stack
{
    struct strbuf items[3];
};

static void fs_fuzz_dir_stack_free(struct fs_fuzz_dir_stack *st)
{
    for (size_t i = 0; i < array_len(st->items); ++i)
        strbuf_free(&st->items[i]);
}

static void fs_fuzz_disk_roundtrip(struct test_fuzz *fz, struct str rt_root)
{
    locus_cleanup(strbuf_free) struct strbuf sub = strbuf_from(rt_root);
    locus_cleanup(fs_fuzz_dir_stack_free) struct fs_fuzz_dir_stack dirs = {0};
    size_t depth = (size_t) test_fuzz_range(fz, 1, array_len(dirs.items));

    for (size_t i = 0; i < depth; ++i) {
        char seg[24] = {0};
        snprintf(seg, sizeof(seg), "d%zu_%04x", i, (unsigned) (test_fuzz_u32(fz) & 0xFFFFU));
        path_join(&sub, strbuf_str(&sub), make_str_cstr(seg));
        strbuf_set(&dirs.items[i], strbuf_str(&sub));
    }
    require(dir_create_all(strbuf_str(&sub)));

    char fname[32] = {0};
    snprintf(fname, sizeof(fname), "f_%04x.dat", (unsigned) (test_fuzz_u32(fz) & 0xFFFFU));
    locus_cleanup(strbuf_free) struct strbuf fpath = {0};
    path_join(&fpath, strbuf_str(&sub), make_str_cstr(fname));

    uint8_t payload[512] = {0};
    size_t plen = test_fuzz_len(fz, 0, sizeof(payload));
    test_fuzz_bytes(fz, payload, plen);
    bool use_bak = test_fuzz_bool(fz);

    expect(file_write_atomic(strbuf_str(&fpath), payload, plen, use_bak));

    struct file_info fi = {0};
    expect(file_stat(strbuf_str(&fpath), &fi));
    expect(fi.exists && fi.is_file && fi.size == plen);

    locus_cleanup(strbuf_free) struct strbuf readback = {0};
    expect(file_read_all(strbuf_str(&fpath), plen + 1, &readback));
    expect_eq(readback.len, plen);
    if (plen) expect_mem_eq(readback.str, payload, plen);

    if (plen) {
        size_t off = test_fuzz_index(fz, plen);
        size_t rlen = test_fuzz_len(fz, 0, plen - off);
        uint8_t slice[512] = {0};
        expect(file_read_range(strbuf_str(&fpath), off, slice, rlen));
        if (rlen) expect_mem_eq(slice, payload + off, rlen);
    }

    struct fs_fuzz_walk_find find = { .target_name = make_str_cstr(fname) };
    expect(dir_walk(rt_root, (struct dir_walk_opts) {0}, fs_fuzz_walk_find_cb, &find));
    expect(find.found);

    expect(file_remove(strbuf_str(&fpath)));
    expect(!file_exists(strbuf_str(&fpath)));

    for (size_t i = depth; i-- > 0;)
        expect_eq(rmdir(strbuf_cstr(&dirs.items[i])), 0);
}

static void t_fs_fuzz(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir = {0};
    locus_cleanup(strbuf_free) struct strbuf sibling = {0};
    locus_cleanup(strbuf_free) struct strbuf sub_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf rt_root = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();

        if (!dir.ok) {
            dir = test_tmp_dir_open("/tmp/locus_fs_fuzz_XXXXXX");
            require(dir.ok);
            struct str root = make_str_cstr(dir.path);
            path_join(&sibling, root, str_lit("sibling.txt"));
            path_join(&sub_dir, root, str_lit("sub"));
            path_join(&rt_root, root, str_lit("rt"));
            test_write_file(test_loc_here(), strbuf_cstr(&sibling), "SAFE_SIBLING_DATA", 17);
            require(dir_create(strbuf_str(&sub_dir)));
            require(dir_create(strbuf_str(&rt_root)));
        }

        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            size_t split = len ? (in[0] % (len + 1)) : 0;
            locus_cleanup(fs_exact_buf_free) struct fs_exact_buf eb =
                fs_exact_buf_make(in, split);
            locus_cleanup(fs_exact_buf_free) struct fs_exact_buf es =
                fs_exact_buf_make(in + split, len - split);
            struct str base = make_str(eb.ptr, eb.len);
            struct str sub = make_str(es.ptr, es.len);

            fs_fuzz_check_path_algebra(base, sub);
            fs_fuzz_check_nul_isolation(strbuf_str(&sibling), strbuf_str(&sub_dir), sub);

            char err_buf[256] = {0};
            expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
            continue;
        }

        char b_buf[192] = {0};
        char s_buf[192] = {0};
        size_t b_len = fs_fuzz_gen_path(&fz, b_buf, sizeof(b_buf));
        size_t s_len = fs_fuzz_gen_path(&fz, s_buf, sizeof(s_buf));
        locus_cleanup(fs_exact_buf_free) struct fs_exact_buf eb =
            fs_exact_buf_make(b_buf, b_len);
        locus_cleanup(fs_exact_buf_free) struct fs_exact_buf es =
            fs_exact_buf_make(s_buf, s_len);
        struct str base = make_str(eb.ptr, eb.len);
        struct str sub = make_str(es.ptr, es.len);

        fs_fuzz_check_path_algebra(base, sub);
        fs_fuzz_check_nul_isolation(strbuf_str(&sibling), strbuf_str(&sub_dir), sub);

        if (test_fuzz_chance(&fz, 1, 8))
            fs_fuzz_disk_roundtrip(&fz, strbuf_str(&rt_root));

        char err_buf[256] = {0};
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case fs_tests[] = {
    test_case(fs_path_parent_and_base),
    test_case(fs_path_normalize_and_join),
    test_case(fs_path_ext_and_name),
    test_case(fs_path_stem_and_predicates),
    test_case(fs_path_expand_home),
    test_case(fs_path_rel),
    test_case(fs_path_realpath),
    test_case(fs_file_fmt_size),
    test_case(fs_file_stat),
    test_case(fs_file_read_all_and_fd),
    test_case(fs_file_read_range),
    test_case(fs_mfile),
    test_case(fs_dir_create_and_resolve),
    test_case(fs_dir_it_and_list),
    test_case(fs_cwd_large_buf),
    test_case(fs_file_write_atomic),
    test_case(fs_file_write_atomic_concurrent),
    test_case(fs_dir_create_all_and_walk),
    test_fuzz_case(fs_fuzz),
};
