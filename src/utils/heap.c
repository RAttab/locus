/* heap.c
   Rémi Attab (remi.attab@gmail.com), 17 Aug 2021
   FreeBSD-style copyright and disclaimer apply
*/



// -----------------------------------------------------------------------------
// heap
// -----------------------------------------------------------------------------

static constexpr heap_ix heap_nil = UINT32_MAX;

void heap_init(struct heap *heap)
{
    *heap = (struct heap) {0};

    for (size_t i = 0; i < array_len(heap->free); i++)
        heap->free[i] = heap_nil;
}

void heap_free(struct heap *heap)
{
    if (heap->data && heap->cap) munmap(heap->data, heap->cap);
    heap_init(heap);
}

void *heap_ptr(struct heap *heap, heap_ix index)
{
    assert(index < heap->len);
    return heap->data + index;
}

heap_ix heap_index(struct heap *heap, const void *ptr)
{
    assert(ptr >= heap->data && ptr < heap->data + heap->len);
    return ptr - heap->data;
}

static size_t heap_class(struct heap *heap, size_t size)
{
    assert(size);
    size_t class = u64_ceil_div(size, 8) - 1;
    assert(class < array_len(heap->free));
    return class;
}

static size_t heap_class_len(struct heap *heap, size_t class)
{
    assert(class < array_len(heap->free));
    return (class + 1) * 8;
}

static void heap_grow(struct heap *heap, size_t class)
{
    if (likely(heap->free[class] != heap_nil)) return;

    if (heap->len == heap->cap) {
        size_t old_cap = heap->cap;
        assert((size_t) heap->cap + sys_page_len * 8 < heap_nil);
        heap->cap += sys_page_len * 8;

        if (old_cap)
            heap->data = mremap(heap->data, old_cap, heap->cap, MREMAP_MAYMOVE);
        else {
            int prot = PROT_READ | PROT_WRITE;
            int flags = MAP_PRIVATE | MAP_ANONYMOUS;
            heap->data = mmap(0, heap->cap, prot, flags, -1, 0);
        }

        if (heap->data == MAP_FAILED) {
            failf_errno("unable to grow the heap '%p' to '%u'",
                    heap->data, heap->cap);
        }
    }

    size_t size = heap_class_len(heap, class);

    void *it = heap->data + heap->len;
    heap->len += sys_page_len;
    const void *end = heap->data + heap->len;

    heap->free[class] = heap_index(heap, it);
    while (it + size <= end) {
        void *next = it + size;
        *((heap_ix *) it) = (next + size) <= end ?
            heap_index(heap, next) : heap_nil;
        it = next;
    }
}

heap_ix heap_new(struct heap *heap, size_t size)
{
    const size_t class = heap_class(heap, size);

    heap_grow(heap, class);
    heap_ix index = heap->free[class];

    void *ptr = heap_ptr(heap, index);
    heap->free[class] = *((heap_ix *) ptr);
    memset(ptr, 0, size);

    assert(index < heap->len);
    assert(index % 8 == 0);
    return index;
}

void heap_del(struct heap *heap, heap_ix index, size_t size)
{
    assert(index % 8 == 0);
    assert(index < heap->len);
    const size_t class = heap_class(heap, size);

    void *ptr = heap_ptr(heap, index);
    *((heap_ix *) ptr) = heap->free[class];
    heap->free[class] = index;
}
