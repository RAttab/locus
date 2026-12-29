/* stderr.h
   Rémi Attab (remi.attab@gmail.com), 01 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// stderr capture
// -----------------------------------------------------------------------------

struct test_stderr_state
{
    FILE *out;
    int fd;
};

size_t test_stderr_read(char *dst, size_t cap);
void test_stderr_clear(void);
void test_stderr_check_gl(struct test_loc loc, bool ok, bool allow_inf_wrn);
