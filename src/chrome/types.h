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
    bool mount_user_assets; // Read-only mount ~/.locus assets.cfg & assets.idx when !user_cfg
    struct str assets_dir;  // Optional isolated assets root (skips ~/.locus assets/cache)
};

struct chrome_script_opts
{
    uint32_t default_dpi;
    struct str shot_dir; // Optional base directory for relative (shot ...) paths
    bool disable_io;     // Reject (load ...) and (save ...) commands
};
