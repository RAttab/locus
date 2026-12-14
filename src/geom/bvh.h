/* bvh.h
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// bvh (dynamic 2D AABB tree)
// -----------------------------------------------------------------------------

typedef uint32_t bvh_node;
constexpr bvh_node bvh_nil = 0;
constexpr double bvh_default_fat_pad = 0.25;

// Internal traversal reads only [0..48) bytes (fits in one 64B cache line);
// leaf tight/val fields [48..88) are touched only on candidate leaf hits.
struct bvh_node_data
{
    struct bbox box;     // Fat AABB (leaf) or union of children (internal)
    uint32_t parent;     // Parent handle (0 = root; freelist next when height < 0)
    uint32_t left;       // Left child handle (0 on leaf)
    uint32_t right;      // Right child handle (0 on leaf)
    int32_t height;      // 0 = leaf, > 0 = internal, -1 = inactive/free
    struct bbox tight;   // Exact user bbox (leaf only)
    uint64_t val;        // User payload, e.g. map_id (leaf only)
};
static_assert(sizeof(struct bvh_node_data) == 88);

struct bvh_opts
{
    double fat_pad;      // <= 0 -> tight AABB (0.0); bvh_init() sets bvh_default_fat_pad
};

// {0} is a valid empty tight-AABB BVH.
struct bvh
{
    arr(struct bvh_node_data) pool;
    bvh_node root;
    bvh_node free_head;
    uint32_t len;
    double fat_pad;
};

// Visitor callback: return true to continue traversal, false to stop early.
typedef bool (*bvh_visit_fn)(bvh_node node, struct bbox box, uint64_t val, void *ctx);


// -----------------------------------------------------------------------------
// lifecycle & mutation
// -----------------------------------------------------------------------------

void bvh_init(struct bvh *);
void bvh_init_opts(struct bvh *, struct bvh_opts);
void bvh_free(struct bvh *);
void bvh_clear(struct bvh *);

[[nodiscard]] inline uint32_t bvh_len(const struct bvh *b) { return b->len; }
[[nodiscard]] inline bool bvh_empty(const struct bvh *b) { return b->len == 0; }
[[nodiscard]] int32_t bvh_height(const struct bvh *);

// Returns bvh_nil if !bbox_valid(box) (accepts degenerate point/segment boxes x0==x1).
[[nodiscard]] bvh_node bvh_insert(struct bvh *, struct bbox box, uint64_t val);

// Updates leaf bbox; returns true if structural reinsert occurred, false on fast
// fat-AABB containment hit or invalid bbox. `node` must be a valid active leaf.
bool bvh_update(struct bvh *, bvh_node node, struct bbox new_box);
void bvh_remove(struct bvh *, bvh_node node);

// Translates all active nodes in-place without rebuilding topology (atomic on
// non-finite overflow).
[[nodiscard]] bool bvh_shift(struct bvh *, double dx, double dy);

[[nodiscard]] bool bvh_valid(const struct bvh *, bvh_node node);
[[nodiscard]] struct bbox bvh_bbox(const struct bvh *, bvh_node node);
[[nodiscard]] uint64_t bvh_val(const struct bvh *, bvh_node node);


// -----------------------------------------------------------------------------
// queries (zero-alloc stack traversal)
// -----------------------------------------------------------------------------

// Returns number of matching leaves visited (cb may be nullptr to count only).
size_t bvh_query_pt(const struct bvh *, struct pt p, bvh_visit_fn cb, void *ctx);
size_t bvh_query_bbox(const struct bvh *, struct bbox area, bvh_visit_fn cb, void *ctx);
size_t bvh_query_radius(
        const struct bvh *, struct pt center, double radius, bvh_visit_fn cb, void *ctx);

// Closest leaf within max_dist (INFINITY / <0 -> unbounded; 0.0 -> containing only).
[[nodiscard]] bool bvh_query_nearest(
        const struct bvh *, struct pt p, double max_dist,
        bvh_node *out_node, struct bbox *out_box, uint64_t *out_val, double *out_dist2);

// Verifies pool freelist, parent links, union boxes, tight containment, and
// height balance (|left.h - right.h| <= 1) across the entire tree.
[[nodiscard]] bool bvh_validate(const struct bvh *);
