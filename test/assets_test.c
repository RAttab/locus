/* assets_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "assets.h"

#include <GL/gl.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>


// -----------------------------------------------------------------------------
// shared synthetic PCK helpers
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

static bool assets_test_has_tag(
        const struct assets_catalog *cat, const struct assets_entry_rec *e, struct str tag)
{
    for (uint32_t i = 0; i < e->tags.len; ++i) {
        if (str_eq_ci(assets_catalog_entry_tag(cat, e, i), tag)) return true;
    }
    return false;
}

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
    size_t slen = strnlen(f->path, assets_pck_path_max);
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
        size_t slen = strnlen(files[i].path, assets_pck_path_max);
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

struct pck_test_item
{
    const char *path;
    const void *data;
    size_t size;
};

static void pck_test_write_v1(
        struct test_loc loc, const char *path,
        const struct pck_test_item *items, size_t n)
{
    locus_cleanup(arr_cleanup) arr(struct pck_test_spec) specs = {0};
    arr_reserve(&specs, n);
    for (size_t i = 0; i < n; ++i) {
        arr_push(&specs, (struct pck_test_spec) {
            .path = items[i].path,
            .data = items[i].data,
            .size = (uint64_t) items[i].size,
        });
    }
    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    pck_test_build(&raw, 1U, 0U, 0U, specs.v, specs.len);
    test_write_file(loc, path, raw.str, raw.len);
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "assets/cache_test.c"
#include "assets/cfg_test.c"
#include "assets/index_test.c"
#include "assets/pck_test.c"
#include "assets/prefab_test.c"
#include "assets/query_test.c"
#include "assets/scan_test.c"

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(cache),
        test_suite(cfg),
        test_suite(index),
        test_suite(pck),
        test_suite(prefab),
        test_suite(query),
        test_suite(scan),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
