/* utils_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "utils/bits.h"
#include "utils/color.h"
#include "utils/config.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/heap.h"
#include "utils/hset.h"
#include "utils/htable.h"
#include "utils/ring.h"
#include "utils/rng.h"
#include "utils/save.h"
#include "utils/str.h"
#include "utils/symbol.h"
#include "utils/token.h"
#include "utils/vec.h"

#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void utils_find_colliding_keys(
        uint64_t *out, size_t n, uint64_t mask, uint64_t match, uint64_t seed)
{
    size_t found = 0;
    for (uint64_t k = seed; found < n; ++k) {
        if (!k) continue;
        if ((hash_u64(k) & mask) == match)
            out[found++] = k;
    }
}

struct utils_tmp_dir
{
    char path[PATH_MAX];
    bool ok;
};

static void utils_rm_tree_at(int parent_fd, const char *name)
{
    int dir_fd = openat(parent_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (dir_fd >= 0) {
        DIR *dir = fdopendir(dir_fd);
        if (!dir) {
            close(dir_fd);
            return;
        }

        struct dirent *ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                continue;

            struct stat st = {0};
            if (fstatat(dir_fd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
                S_ISDIR(st.st_mode))
            {
                utils_rm_tree_at(dir_fd, ent->d_name);
            }
            else {
                (void) unlinkat(dir_fd, ent->d_name, 0);
            }
        }
        closedir(dir);
        (void) unlinkat(parent_fd, name, AT_REMOVEDIR);
        return;
    }

    (void) unlinkat(parent_fd, name, 0);
}

static void utils_tmp_dir_cleanup(struct utils_tmp_dir *dir)
{
    if (!dir || !dir->ok || !dir->path[0]) return;

    DIR *d = opendir(dir->path);
    if (d) {
        int dir_fd = dirfd(d);
        struct dirent *ent = nullptr;
        while ((ent = readdir(d)) != nullptr) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                continue;

            struct stat st = {0};
            if (fstatat(dir_fd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
                S_ISDIR(st.st_mode))
            {
                utils_rm_tree_at(dir_fd, ent->d_name);
            }
            else {
                (void) unlinkat(dir_fd, ent->d_name, 0);
            }
        }
        closedir(d);
    }

    (void) rmdir(dir->path);
    dir->ok = false;
}

static struct utils_tmp_dir utils_tmp_dir_make(const char *tmpl)
{
    struct utils_tmp_dir dir = {0};
    int n = snprintf(dir.path, sizeof(dir.path), "%s", tmpl);
    if (n > 0 && (size_t) n < sizeof(dir.path))
        dir.ok = mkdtemp(dir.path) != nullptr;
    return dir;
}

static void utils_join_path(
        char *dst, size_t cap, const char *base, const char *sub)
{
    size_t len = path_concat(dst, cap, base, sub);
    expect_eq(len, strlen(dst) + 1);
}

static void utils_write_raw_file(
        struct test_loc loc,
        const char *path,
        const void *data,
        size_t len)
{
    test_scope_push(loc, "utils_write_raw_file path=%s len=%zu", path, len);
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


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "utils/bits_test.c"
#include "utils/color_test.c"
#include "utils/config_test.c"
#include "utils/heap_test.c"
#include "utils/hset_test.c"
#include "utils/htable_test.c"
#include "utils/ring_test.c"
#include "utils/rng_test.c"
#include "utils/save_test.c"
#include "utils/str_test.c"
#include "utils/symbol_test.c"
#include "utils/token_test.c"
#include "utils/vec_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_case tests[] = {
        // bits
        test_case(bits_bitops),
        test_case(bits_math_helpers),
        test_case(bits_basics),
        test_case(bits_grow_and_put),
        test_case(bits_flip_ops),
        test_case(bits_copy_and_eq),
        test_case(bits_set_ops),
        test_case(bits_hash_and_dump),
        test_case(bits_save_load),
        test_case(bits_load_corruption),

        // color
        test_case(color_rgba),
        test_case(color_hsv_from_rgb),
        test_case(color_hsv_to_rgb),
        test_case(color_hsv_roundtrip),

        // config
        test_case(config_roundtrip_fields_and_nesting),
        test_case(config_writer_growth_and_backup),
        test_case(config_tables_comments_and_skip),
        test_case(config_errors_and_cleanup),

        // heap
        test_case(heap_empty_and_free),
        test_case(heap_size_classes),
        test_case(heap_unaligned_page_classes),
        test_case(heap_mremap_growth),
        test_case(heap_freelist_reuse),
        test_case(heap_save_load_empty),
        test_case(heap_save_load_single_and_multipage),

        // hset
        test_case(hset_nullptr_and_lifecycle),
        test_case(hset_hole_reuse_and_no_duplicate),
        test_case(hset_window_saturation_cascade),
        test_case(hset_sparse_clone),
        test_case(hset_set_algebra),
        test_case(hset_str_fmt),

        // htable
        test_case(htable_empty_and_lifecycle),
        test_case(htable_ops_and_del_value),
        test_case(htable_hole_reuse_and_no_duplicate),
        test_case(htable_window_saturation_cascade),
        test_case(htable_churn_clone_and_eq),
        test_case(htable_save_load),

        // ring
        test_case(ring_basics),
        test_case(ring_cap_reuse),
        test_case(ring_growth),
        test_case(ring_limits),
        test_case(ring_save_50),
        test_case(ring_save_150),
        test_case(ring_save_delta_50),
        test_case(ring_save_delta_150),

        // rng
        test_case(rng_dist_uni),
        test_case(rng_dist_exp),
        test_case(rng_dist_norm),
        test_case(rng_determinism),
        test_case(rng_bounds),
        test_case(rng_prob_rate),

        // save
        test_case(save_mem_primitives),
        test_case(save_mem_growth_and_bounds),
        test_case(save_file_roundtrip_and_swap),
        test_case(save_file_errors),
        test_case(save_prof_ops),
        test_case(save_fs_path_and_dir_it),
        test_case(save_fs_tmp_swap_and_mfile),

        // str
        test_case(str_slices_and_trim),
        test_case(str_cmp_search_and_hash),
        test_case(str_split_and_iter),
        test_case(str_predicates),
        test_case(str_strbuf_ops),
        test_case(str_save_load),
        test_case(str_utoa_utox),
        test_case(str_ato_and_parse),
        test_case(str_scaled_fmt),
        test_case(str_keycode_shift_ops),
        test_case(str_rowcol),

        // symbol
        test_case(symbol_construct_and_normalize),
        test_case(symbol_cmp_eq_and_hash),
        test_case(symbol_save_load),

        // token
        test_case(token_empty_and_comments),
        test_case(token_tokens_and_types),
        test_case(token_exact_eof_edges),
        test_case(token_peek_expect_goto_close),
        test_case(token_rowcol_and_errors),

        // vec
        test_case(vec16_empty_and_zero_cap),
        test_case(vec16_grow_and_append),
        test_case(vec16_copy_and_eq),
        test_case(vec16_sort_ops),
        test_case(vec32_empty_and_zero_cap),
        test_case(vec32_grow_and_append),
        test_case(vec32_copy_and_eq),
        test_case(vec32_sort_ops),
        test_case(vec32_save_load),
        test_case(vec64_empty_and_zero_cap),
        test_case(vec64_grow_and_append),
        test_case(vec64_copy_and_eq),
        test_case(vec64_sort_ops),
        test_case(vec64_save_load),
    };

    return test_main(argc, argv, tests, array_len(tests));
}
