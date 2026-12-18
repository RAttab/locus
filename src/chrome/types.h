/* types.h
   Rémi Attab (remi.attab@gmail.com), 27 Oct 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// status
// -----------------------------------------------------------------------------

enum status_type : uint8_t
{
    st_info = 0,
    st_warn = 1,
    st_error = 2,
};
static_assert(sizeof(enum status_type) == 1);


// -----------------------------------------------------------------------------
// chrome opts
// -----------------------------------------------------------------------------

struct chrome_opts
{
    bool user_cfg;
};
