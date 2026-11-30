/* save_file.c
   Rémi Attab (remi.attab@gmail.com), 20 Jan 2022
   FreeBSD-style copyright and disclaimer apply
*/

#include "utils/fs.h"

#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>


// -----------------------------------------------------------------------------
// save_file
// -----------------------------------------------------------------------------

enum save_mode : uint8_t
{
    save_mode_nil = 0,
    save_mode_write,
    save_mode_read,
};

struct save_file
{
    int fd;
    enum save_mode mode;
    char dst[PATH_MAX];
    uint8_t version;
};

static struct save_file *save_file_ptr(struct save *save)
{
    return (struct save_file *) (save + 1);
}

static void save_file_grow(struct save *save, size_t len)
{
    struct save_file *file = save_file_ptr(save);
    assert(file->mode == save_mode_write);

    size_t cap = save_cap(save);
    const size_t old = save_len(save);
    size_t need = 0;
    if (ckd_add(&need, old, len))
        failf("save file size overflow: '%zu' + '%zu'", old, len);

    assert(need > cap);
    while (need >= cap) cap += save_chunks;

    if (file->fd >= 0 && ftruncate(file->fd, cap) == -1)
        failf_errno("unable to grow file '%lx'", cap);

    void *base = mremap(save->base, save_cap(save), cap, MREMAP_MAYMOVE);
    if (base == MAP_FAILED) {
        failf_errno("unable to remap '%p' from '%zu' to '%zu'",
                save->base, save_cap(save), cap);
    }

    save->base = base;
    save->it = save->base + old;
    save->end = save->base + cap;
}

struct save *save_file_create(const char *path, uint8_t version)
{
    struct save *save = mem_struct_alloc_t(save, struct save_file, 1);
    struct save_file *file = save_file_ptr(save);

    size_t path_len = strnlen(path, sizeof(file->dst));
    if (path_len + 4 >= sizeof(file->dst)) {
        errf("save path too long: '%s'", path);
        goto fail_create;
    }

    file->mode = save_mode_write;
    file->version = version;
    memcpy(file->dst, path, path_len + 1);
    save->grow = save_file_grow;

    file->fd = file_create_tmp(path, save_chunks);
    if (file->fd < 0) goto fail_create;

    const size_t cap = save_chunks;
    save->base = mmap(nullptr, cap, PROT_READ | PROT_WRITE, MAP_SHARED, file->fd, 0);
    if (save->base == MAP_FAILED) {
        errf_errno("unable to mmap '%s'", path);
        goto fail_mmap;
    }

    save->end = save->base + cap;
    save->it = save->base;

    save_write_value(save, save_magic_top);
    save_write_value(save, (typeof(save_magic_seal)) 0);
    save_write_value(save, file->version);

    return save;

  fail_mmap:
    close(file->fd);
    file_tmp_unlink(path);
  fail_create:
    save_free(save);
    mem_free(save);
    return nullptr;
}

struct save *save_file_load(const char *path)
{
    struct save *save = mem_struct_alloc_t(save, struct save_file, 1);
    struct save_file *file = save_file_ptr(save);

    file->mode = save_mode_read;

    file->fd = open(path, O_RDONLY);
    if (file->fd == -1) {
        errf_errno("unable to open '%s'", path);
        goto fail_open;
    }

    struct stat stat = {0};
    int ret = fstat(file->fd, &stat);
    if (ret == -1) {
        errf_errno("unable to stat '%s'", path);
        goto fail_stat;
    }

    constexpr size_t header_len =
            sizeof(save_magic_top) + sizeof(save_magic_seal) + sizeof(file->version);
    if (stat.st_size < (off_t) header_len) {
        errf("save file '%s' too small: %jd < %zu",
                path, (intmax_t) stat.st_size, header_len);
        goto fail_stat;
    }

    const size_t cap = stat.st_size;
    save->base = mmap(nullptr, cap, PROT_READ, MAP_PRIVATE, file->fd, 0);
    if (save->base == MAP_FAILED) {
        errf_errno("unable to mmap '%s'", path);
        goto fail_mmap;
    }

    save->end = save->base + cap;
    save->it = save->base;

    uint64_t magic = save_read_type(save, typeof(magic));
    if (magic != save_magic_top) {
        errf("invalid magic '%lx' on save '%s'", magic, path);
        goto fail_magic;
    }

    uint64_t seal = save_read_type(save, typeof(seal));
    if (seal != save_magic_seal) {
        errf("invalid seal '%lx' on save '%s'", seal, path);
        goto fail_seal;
    }

    save_read_into(save, &file->version);

    return save;

  fail_seal:
  fail_magic:
    munmap(save->base, save_cap(save));
  fail_mmap:
  fail_stat:
    close(file->fd);
  fail_open:
    save_free(save);
    mem_free(save);
    return nullptr;
}

static void save_file_seal(struct save *save)
{
    struct save_file *file = save_file_ptr(save);
    if (file->mode != save_mode_write) return;

    size_t len = save_len(save);
    if (ftruncate(file->fd, len) == -1)
        failf_errno("unable to truncate '%d' to '%zu'", file->fd, len);

    if (msync(save->base, len, MS_SYNC) == -1)
        failf_errno("unable to msync '%d'", file->fd);

    save->it = save->base + sizeof(save_magic_top);
    save_write_value(save, save_magic_seal);

    if (msync(save->base, save_len(save), MS_SYNC) == -1)
        failf_errno("unable to msync header '%d'", file->fd);

    file_tmp_swap(file->dst);
}

void save_file_close(struct save *save)
{
    if (!save) return;
    save_file_seal(save);
    munmap(save->base, save_cap(save));
    close(save_file_ptr(save)->fd);
    save_free(save);
    mem_free(save);
}

uint8_t save_file_version(struct save *save)
{
    return save_file_ptr(save)->version;
}
