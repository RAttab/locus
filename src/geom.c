/* geom.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "geom.h"

#include "geom/util.c"
#include "geom/mesh.c"
#include "geom/curve.c"
#include "geom/path.c"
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
    int32_t sub_da, sub_db;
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
