/* fs.h
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// filesystem fixtures
// -----------------------------------------------------------------------------

struct test_tmp_dir
{
    char path[PATH_MAX];
    bool ok;
};

[[nodiscard]] struct test_tmp_dir test_tmp_dir_open(const char *tmpl);
void test_tmp_dir_close(struct test_tmp_dir *dir);
void test_join_path(char *dst, size_t cap, const char *dir, const char *name);
void test_write_file(
        struct test_loc loc,
        const char *path,
        const void *data,
        size_t len);
