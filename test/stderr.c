/* stderr.c
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// stderr query
// -----------------------------------------------------------------------------

static bool test_fd_rewind(int fd)
{
    if (ftruncate(fd, 0) != 0) return false;
    if (lseek(fd, 0, SEEK_SET) < 0) return false;
    return true;
}

static size_t test_fd_size(int fd)
{
    struct stat st = {0};
    if (fstat(fd, &st) != 0 || st.st_size <= 0) return 0;
    return (size_t) st.st_size;
}

size_t test_stderr_read(char *dst, size_t cap)
{
    flockfile(stderr);
    fflush(stderr);
    if (test_ctx.err.fd < 0) {
        funlockfile(stderr);
        if (dst && cap > 0) dst[0] = '\0';
        return 0;
    }

    size_t total = test_fd_size(test_ctx.err.fd);
    if (!dst || cap == 0) {
        funlockfile(stderr);
        return total;
    }

    size_t want = total < cap - 1 ? total : cap - 1;
    size_t off = 0;
    while (off < want) {
        ssize_t n = pread(test_ctx.err.fd, dst + off, want - off, (off_t) off);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;
        off += (size_t) n;
    }
    dst[off] = '\0';
    funlockfile(stderr);
    return total;
}

void test_stderr_clear(void)
{
    flockfile(stderr);
    fflush(stderr);
    if (test_ctx.err.fd >= 0)
        (void) test_fd_rewind(test_ctx.err.fd);
    funlockfile(stderr);
}


// -----------------------------------------------------------------------------
// capture lifecycle
// -----------------------------------------------------------------------------

struct test_stderr_cap
{
    int orig_fd;
    int cap_fd;
    bool afl;
};

static struct test_stderr_cap test_stderr_init(bool afl)
{
    struct test_stderr_cap cap = { .orig_fd = -1, .cap_fd = -1, .afl = afl };

    cap.orig_fd = dup(STDERR_FILENO);
    if (cap.orig_fd < 0) return cap;

    test_ctx.err.out = fdopen(cap.orig_fd, "w");
    if (!test_ctx.err.out) {
        close(cap.orig_fd);
        cap.orig_fd = -1;
        return cap;
    }
    setvbuf(test_ctx.err.out, nullptr, _IONBF, 0);

    cap.cap_fd = memfd_create("locus_test_stderr", MFD_CLOEXEC);
    if (cap.cap_fd < 0 && afl) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            (void) dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
    }
    return cap;
}

static void test_stderr_free(struct test_stderr_cap *cap)
{
    if (cap->cap_fd >= 0) {
        close(cap->cap_fd);
        cap->cap_fd = -1;
    }
    if (cap->afl && cap->orig_fd >= 0)
        (void) dup2(cap->orig_fd, STDERR_FILENO);
    if (test_ctx.err.out) {
        fclose(test_ctx.err.out);
        test_ctx.err.out = nullptr;
        cap->orig_fd = -1;
    }
    else if (cap->orig_fd >= 0) {
        close(cap->orig_fd);
        cap->orig_fd = -1;
    }
}

static void test_stderr_begin(struct test_stderr_cap *cap)
{
    if (cap->orig_fd < 0 || cap->cap_fd < 0) return;

    fflush(stderr);
    (void) test_fd_rewind(cap->cap_fd);
    if (dup2(cap->cap_fd, STDERR_FILENO) >= 0)
        test_ctx.err.fd = cap->cap_fd;
}

static void test_dump_stderr(int cap_fd)
{
    size_t total = test_fd_size(cap_fd);
    if (total == 0) return;

    FILE *out = test_out();
    fprintf(out, "  [stderr] (%zu bytes):\n", total);

    if (lseek(cap_fd, 0, SEEK_SET) < 0) return;

    char buf[4096];
    char last = '\n';
    while (true) {
        ssize_t n = read(cap_fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) break;

        fwrite(buf, 1, (size_t) n, out);
        last = buf[n - 1];
    }

    if (last != '\n') fputc('\n', out);
}

static void test_stderr_end(struct test_stderr_cap *cap, bool dump)
{
    if (test_ctx.err.fd < 0) return;

    fflush(stderr);
    dup2(cap->orig_fd, STDERR_FILENO);
    test_ctx.err.fd = -1;
    if (dump) test_dump_stderr(cap->cap_fd);
}
