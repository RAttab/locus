/* mfile.c
   Rémi Attab (remi.attab@gmail.com), 13 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// mfile
// -----------------------------------------------------------------------------

bool mfile_open_opt(struct str path, bool allow_empty, struct mfile *out)
{
    assert(out);
    *out = (struct mfile) {0};

    struct stat st = {0};
    int fd = fs_open_reg(path, &st, nullptr);
    if (fd < 0) return false;

    if (st.st_size <= 0) {
        close(fd);
        if (allow_empty && st.st_size == 0) return true;
        errno = ENODATA;
        return false;
    }

    size_t len = (size_t) st.st_size;
    const uint8_t *ptr = mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
    int saved = errno;
    close(fd);
    if (ptr == MAP_FAILED) {
        errno = saved;
        return false;
    }

    *out = (struct mfile) { .ptr = ptr, .len = len };
    return true;
}

struct mfile mfile_open(struct str path)
{
    struct mfile file = {0};
    if (!mfile_open_opt(path, false, &file)) return (struct mfile) {0};
    return file;
}

void mfile_close(struct mfile *file)
{
    if (!file || !file->ptr) return;
    munmap((void *) file->ptr, file->len);
    file->ptr = nullptr;
    file->len = 0;
}
