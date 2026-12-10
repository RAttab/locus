/* fs.c
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// filesystem fixtures
// -----------------------------------------------------------------------------

static void test_rm_tree_at(int parent_fd, const char *name);

static void test_rm_dir_entries(DIR *dir, int dir_fd)
{
    struct dirent *ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;

        struct stat st = {0};
        if (fstatat(dir_fd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
            S_ISDIR(st.st_mode))
        {
            test_rm_tree_at(dir_fd, ent->d_name);
        }
        else {
            (void) unlinkat(dir_fd, ent->d_name, 0);
        }
    }
}

static void test_rm_tree_at(int parent_fd, const char *name)
{
    int dir_fd = openat(parent_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (dir_fd >= 0) {
        DIR *dir = fdopendir(dir_fd);
        if (!dir) {
            close(dir_fd);
            return;
        }

        test_rm_dir_entries(dir, dir_fd);
        closedir(dir);
        (void) unlinkat(parent_fd, name, AT_REMOVEDIR);
        return;
    }

    (void) unlinkat(parent_fd, name, 0);
}

struct test_tmp_dir test_tmp_dir_open(const char *tmpl)
{
    struct test_tmp_dir dir = {0};
    if (!tmpl) return dir;

    int n = snprintf(dir.path, sizeof(dir.path), "%s", tmpl);
    if (n > 0 && (size_t) n < sizeof(dir.path))
        dir.ok = mkdtemp(dir.path) != nullptr;
    return dir;
}

void test_tmp_dir_close(struct test_tmp_dir *dir)
{
    if (!dir || !dir->ok || !dir->path[0]) return;

    DIR *d = opendir(dir->path);
    if (d) {
        test_rm_dir_entries(d, dirfd(d));
        closedir(d);
    }

    (void) rmdir(dir->path);
    dir->ok = false;
}

void test_join_path(char *dst, size_t cap, const char *dir, const char *name)
{
    size_t dlen = strlen(dir);
    while (dlen > 1 && dir[dlen - 1] == '/') --dlen;
    const char *sep = (dlen > 0 && dir[dlen - 1] == '/') ? "" : "/";
    int n = snprintf(dst, cap, "%.*s%s%s", (int) dlen, dir, sep, name);
    require(expect_gt(n, 0));
    require(expect_lt((size_t) n, cap));
}

void test_write_file(
        struct test_loc loc,
        const char *path,
        const void *data,
        size_t len)
{
    test_scope_push(loc, "test_write_file path=%s len=%zu", path, len);
    int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0640);
    if (!expect_ge(fd, 0)) {
        test_scope_pop();
        return;
    }

    const uint8_t *bytes = data;
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, bytes + off, len - off);
        if (!expect_gt(n, 0)) break;
        off += (size_t) n;
    }

    expect_eq(off, len);
    expect_eq(close(fd), 0);
    test_scope_pop();
}
