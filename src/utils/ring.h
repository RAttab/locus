/* ring.h
   Rémi Attab (remi.attab@gmail.com), 01 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types
// -----------------------------------------------------------------------------

// Important that ring_cap be much smaller then ring_it_t so that we can
// properly set an ordering between ring_it_t values by comparing their deltas
// against ring_cap.
typedef uint32_t ring_it;
constexpr size_t ring_cap = UINT16_MAX;

static inline size_t ring_delta(ring_it first, ring_it last)
{
    if (first == last) return 0;
    if (first < last) return last - first;
    return (last + 1) + (UINT32_MAX - first);
}


// -----------------------------------------------------------------------------
// ring16
// -----------------------------------------------------------------------------

#define ringx_type uint16_t
#define ringx_name ring16
#include "utils/ringx.h"


// -----------------------------------------------------------------------------
// ring32
// -----------------------------------------------------------------------------

#define ringx_type uint32_t
#define ringx_name ring32
#include "utils/ringx.h"


// -----------------------------------------------------------------------------
// ring64
// -----------------------------------------------------------------------------

#define ringx_type uint64_t
#define ringx_name ring64
#include "utils/ringx.h"
