/* geom.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "geom.h"

#include <float.h>

#include "geom/util.c"
#include "geom/bvh.c"
#include "geom/mesh.c"
#include "geom/curve.c"
#include "geom/path.c"
#include "geom/path_prep.c"
#include "geom/path_plan.c"
#include "geom/path_join.c"
#include "geom/poly.c"
#include "geom/poly_tri_bridge.c"
#include "geom/poly_tri_ear.c"
#include "geom/poly_tri.c"
#include "geom/bool_quant.c"
#include "geom/bool_node.c"

// Instantiate pool-backed augmented AVL tree for Phase 2 sweep status
// (comparator and augmentation implemented in geom/bool_sweep.c).
struct bool_tree_val
{
    uint32_t seg;
    int32_t da, db;
    struct { int32_t da, db; } sub;
};
struct bool_sweep_ctx
{
    const struct bool_seg *segs;
    int64_t x_s;
};
static int bool_tree_cmp_vals(
        const struct bool_tree_val *a,
        const struct bool_tree_val *b,
        const struct bool_sweep_ctx *ctx);
static void bool_tree_aug_vals(
        struct bool_tree_val *v,
        const struct bool_tree_val *l,
        const struct bool_tree_val *r);

#define avlx_name bool_tree
#define avlx_type struct bool_tree_val
#define avlx_ctx  const struct bool_sweep_ctx *
#define avlx_cmp(a, b, ctx) bool_tree_cmp_vals((a), (b), (ctx))
#define avlx_aug(n, l, r) \
    bool_tree_aug_vals(&(n)->val, (l) ? &(l)->val : nullptr, (r) ? &(r)->val : nullptr)
#include "utils/avlx.h"

#include "geom/bool_sweep.c"
#include "geom/bool_chain.c"
#include "geom/bool.c"
#include "geom/poly_sweep.c"

// Instantiate pool-backed AVL tree for 2D visibility sweep active wall status
// (comparator implemented in geom/vis.c).
struct vis_seg_w
{
    struct pt a, b;
    bool a_is_zero;
    bool b_is_2pi;
    bool end_at_umin;
    uint32_t node;
};

struct vis_sweep_ctx
{
    const struct vis_seg_w *segs;
    struct pt u;
    bool at_umin;
};

static int vis_tree_cmp_vals(
        const uint32_t *a,
        const uint32_t *b,
        const struct vis_sweep_ctx *ctx);

#define avlx_name vis_tree
#define avlx_type uint32_t
#define avlx_ctx  const struct vis_sweep_ctx *
#define avlx_cmp(a, b, ctx) vis_tree_cmp_vals((a), (b), (ctx))
#include "utils/avlx.h"

#include "geom/vis_prep.c"
#include "geom/vis_node.c"
#include "geom/vis_sweep.c"
#include "geom/vis.c"
