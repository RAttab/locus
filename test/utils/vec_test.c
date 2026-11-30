/* vec_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct vec_sort_ctx
{
    uint64_t xor_mask;
    bool desc;
    size_t calls;
};


// -----------------------------------------------------------------------------
// typed suites
// -----------------------------------------------------------------------------

#define vecx_name vec16
#define vecx_type uint16_t
#define vecx_max  UINT16_MAX
#include "vecx_test.h"

#define vecx_name vec32
#define vecx_type uint32_t
#define vecx_max  UINT32_MAX
#define vecx_save
#include "vecx_test.h"

#define vecx_name vec64
#define vecx_type uint64_t
#define vecx_max  UINT64_MAX
#define vecx_save
#include "vecx_test.h"
