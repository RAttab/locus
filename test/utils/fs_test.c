/* fs_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void fs_check_parent(
        struct test_loc loc,
        const char *in,
        size_t cap,
        const char *exp,
        size_t exp_ret)
{
    test_scope_push(loc, "in=%s cap=%zu", in ? in : "<null>", cap);

    char buf[64] = {0};
    assert(cap <= sizeof(buf));
    memset(buf, 0xAA, sizeof(buf));

    size_t got = path_parent(buf, cap, in);
    expect_eq(got, exp_ret);
    if (cap > 0) expect_str_eq(buf, exp);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_fs_file_stat(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_test_XXXXXX");
    require(dir.ok);

    char file_path[PATH_MAX] = {0};
    char sub_path[PATH_MAX] = {0};
    char link_file[PATH_MAX] = {0};
    char link_dir[PATH_MAX] = {0};
    char link_broken[PATH_MAX] = {0};
    char missing[PATH_MAX] = {0};

    utils_join_path(file_path, sizeof(file_path), dir.path, "data.bin");
    utils_join_path(sub_path, sizeof(sub_path), dir.path, "sub");
    utils_join_path(link_file, sizeof(link_file), dir.path, "link_file");
    utils_join_path(link_dir, sizeof(link_dir), dir.path, "link_dir");
    utils_join_path(link_broken, sizeof(link_broken), dir.path, "link_broken");
    utils_join_path(missing, sizeof(missing), dir.path, "missing");

    static constexpr char payload[] = "hello locus";
    test_write_file(test_loc_here(), file_path, payload, sizeof(payload) - 1);
    require(dir_create(sub_path));
    require(symlink(file_path, link_file) == 0);
    require(symlink(sub_path, link_dir) == 0);
    require(symlink(missing, link_broken) == 0);

    struct file_info fi = {0};

    // Regular file.
    expect(file_stat(file_path, &fi));
    expect(fi.exists);
    expect(!fi.is_dir);
    expect(!fi.is_symlink);
    expect_eq(fi.size, sizeof(payload) - 1);
    expect_gt(fi.mtime, 0);

    // Directory.
    expect(file_stat(sub_path, &fi));
    expect(fi.exists);
    expect(fi.is_dir);
    expect(!fi.is_symlink);

    // Symlink to file.
    expect(file_stat(link_file, &fi));
    expect(fi.exists);
    expect(!fi.is_dir);
    expect(fi.is_symlink);
    expect_eq(fi.size, sizeof(payload) - 1);

    // Symlink to directory.
    expect(file_stat(link_dir, &fi));
    expect(fi.exists);
    expect(fi.is_dir);
    expect(fi.is_symlink);

    // Missing, empty, null, and broken symlink zero out *out and return false.
    const char *const misses[] = { missing, link_broken, "", nullptr };
    for (size_t i = 0; i < array_len(misses); ++i) {
        fi = (struct file_info) {
            .exists = true, .is_dir = true, .is_symlink = true,
            .size = 99, .mtime = 42,
        };
        expect(!file_stat(misses[i], &fi));
        expect(!fi.exists);
        expect(!fi.is_dir);
        expect(!fi.is_symlink);
        expect_eq(fi.size, 0U);
        expect_eq(fi.mtime, 0);
    }
}

static void t_fs_dir_create(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
        test_tmp_dir_open("/tmp/locus_fs_dir_XXXXXX");
    require(dir.ok);

    char sub[PATH_MAX] = {0};
    char nested[PATH_MAX] = {0};
    utils_join_path(sub, sizeof(sub), dir.path, "created");
    utils_join_path(nested, sizeof(nested), dir.path, "missing_parent/child");

    expect(dir_create(sub));
    struct file_info fi = {0};
    expect(file_stat(sub, &fi));
    expect(fi.exists);
    expect(fi.is_dir);

    // Already existing directory returns false.
    expect(!dir_create(sub));
    // Missing parent and invalid inputs return false.
    expect(!dir_create(nested));
    expect(!dir_create(""));
    expect(!dir_create(nullptr));
}

static void t_fs_path_parent(void)
{
    fs_check_parent(test_loc_here(), "/", 64, "/", 1);
    fs_check_parent(test_loc_here(), "///", 64, "/", 1);
    fs_check_parent(test_loc_here(), "/foo", 64, "/", 1);
    fs_check_parent(test_loc_here(), "/foo/", 64, "/", 1);
    fs_check_parent(test_loc_here(), "/foo///", 64, "/", 1);
    fs_check_parent(test_loc_here(), "///foo", 64, "/", 1);
    fs_check_parent(test_loc_here(), "/foo/bar", 64, "/foo", 4);
    fs_check_parent(test_loc_here(), "/foo/bar/", 64, "/foo", 4);
    fs_check_parent(test_loc_here(), "/foo///bar///", 64, "/foo", 4);
    fs_check_parent(test_loc_here(), "/a/b/c", 64, "/a/b", 4);

    fs_check_parent(test_loc_here(), "foo", 64, ".", 1);
    fs_check_parent(test_loc_here(), "foo/", 64, ".", 1);
    fs_check_parent(test_loc_here(), "foo/bar", 64, "foo", 3);
    fs_check_parent(test_loc_here(), "foo/bar/", 64, "foo", 3);
    fs_check_parent(test_loc_here(), "a//b/", 64, "a", 1);
    fs_check_parent(test_loc_here(), ".", 64, ".", 1);
    fs_check_parent(test_loc_here(), "..", 64, ".", 1);
    fs_check_parent(test_loc_here(), "", 64, ".", 1);
    fs_check_parent(test_loc_here(), nullptr, 64, ".", 1);

    // Bounded truncation & zero cap / null dst.
    fs_check_parent(test_loc_here(), "/foo/bar", 3, "/f", 2);
    fs_check_parent(test_loc_here(), "/foo/bar", 1, "", 0);
    fs_check_parent(test_loc_here(), "/foo/bar", 0, "", 0);
    expect_eq(path_parent(nullptr, 16, "/foo/bar"), 0U);

    // In-place update (dst == path).
    char inplace[32] = "/a/b/c/";
    expect_eq(path_parent(inplace, sizeof(inplace), inplace), 4U);
    expect_str_eq(inplace, "/a/b");
    expect_eq(path_parent(inplace, sizeof(inplace), inplace), 2U);
    expect_str_eq(inplace, "/a");
    expect_eq(path_parent(inplace, sizeof(inplace), inplace), 1U);
    expect_str_eq(inplace, "/");
    expect_eq(path_parent(inplace, sizeof(inplace), inplace), 1U);
    expect_str_eq(inplace, "/");
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case fs_tests[] = {
    test_case(fs_file_stat),
    test_case(fs_dir_create),
    test_case(fs_path_parent),
};
