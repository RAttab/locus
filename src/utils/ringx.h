/* ringx.h
   Rémi Attab (remi.attab@gmail.com), 26 Nov 2021
   FreeBSD-style copyright and disclaimer apply
*/

#ifndef ringx_type
# error "ringx_type must be declared when including ringx.h"
#endif

#ifndef ringx_name
# error "ringx_name must be declared when including ringx.h"
#endif

#define ringx_concat_(prefix, suffix) prefix ## _ ## suffix
#define ringx_concat(prefix, suffix) ringx_concat_(prefix, suffix)

#define ringx_fn(name) ringx_concat(ringx_name, name)





// -----------------------------------------------------------------------------
// ringx
// -----------------------------------------------------------------------------

struct ringx_name
{
    ring_it head, tail;
    ring_it cap; locus_pad(4);
    ringx_type vals[];
};


[[gnu::always_inline]] static inline
void ringx_fn(free) (struct ringx_name *ring) { mem_free(ring); }

[[gnu::always_inline]] static inline
size_t ringx_fn(cap) (const struct ringx_name *ring)
{
    return ring ? ring->cap : 0;
}

[[gnu::always_inline]] static inline
bool ringx_fn(empty) (const struct ringx_name *ring)
{
    return ring->head == ring->tail;
}

[[gnu::always_inline]] static inline
size_t ringx_fn(len) (const struct ringx_name *ring)
{
    return ring ? ring_delta(ring->tail, ring->head) : 0;
}

// -----------------------------------------------------------------------------
// ops
// -----------------------------------------------------------------------------

[[nodiscard, gnu::malloc, gnu::always_inline]] static inline
struct ringx_name *ringx_fn(alloc) (size_t size)
{
    size_t cap = 1;
    while (cap < size) cap *= 2;
    assert(cap <= ring_cap);

    struct ringx_name *ring = mem_struct_alloc_t(ring, ring->vals[0], cap);
    ring->cap = cap;
    return ring;
}

[[gnu::always_inline]] static inline
ringx_type ringx_fn(peek) (const struct ringx_name *ring)
{
    if (ringx_fn(empty)(ring)) return 0;
    return ring->vals[ring->tail % ring->cap];
}

[[gnu::always_inline]] static inline
ringx_type ringx_fn(pop) (struct ringx_name *ring)
{
    if (ringx_fn(empty)(ring)) return 0;
    ringx_type val = locus_xchg(ring->vals + (ring->tail % ring->cap), (ringx_type) 0);
    ring->tail++;
    return val;
}

[[nodiscard, maybe_unused]] static
struct ringx_name *ringx_fn(grow) (struct ringx_name *old, size_t size)
{
    if (likely(old && size <= old->cap)) return old;

    struct ringx_name *new = ringx_fn(alloc)(size);
    if (!old) return new;

    new->head = old->head;
    new->tail = old->tail;

    size_t len = ringx_fn(len)(old);
    for (size_t i = 0; i < len; ++i) {
        new->vals[(new->tail + i) % new->cap] =
            old->vals[(old->tail + i) % old->cap];
    }

    ringx_fn(free)(old);
    return new;
}

[[nodiscard, maybe_unused]] static
struct ringx_name *ringx_fn(push) (struct ringx_name *ring, ringx_type val)
{
    if (unlikely(ringx_fn(len)(ring) == ring->cap))
        ring = ringx_fn(grow)(ring, ring->cap + 1);

    ring->vals[ring->head % ring->cap] = val;
    ring->head++;
    return ring;
}


// -----------------------------------------------------------------------------
// footer
// -----------------------------------------------------------------------------

#undef ringx_concat_
#undef ringx_concat
#undef ringx_fn

#undef ringx_type
#undef ringx_name
