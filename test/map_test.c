/* map_test.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "map.h"

#include <float.h>
#include <math.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void map_test_check_pt_near(
        struct test_loc loc, struct pt got, struct pt exp, double eps)
{
    test_scope_push(loc, "got=(%.12g,%.12g) exp=(%.12g,%.12g)",
            got.x, got.y, exp.x, exp.y);
    expect_near(got.x, exp.x, eps);
    expect_near(got.y, exp.y, eps);
    test_scope_pop();
}

static void map_test_check_mesh_finite(struct test_loc loc, const struct mesh *m)
{
    test_scope_push(loc, "verts=%zu elems=%zu", m->verts.len, m->elems.len);
    expect(m->elems.len % 3 == 0);
    for (size_t i = 0; i < m->verts.len; ++i) {
        expect(isfinite(m->verts.v[i].x) && isfinite(m->verts.v[i].y));
        expect(isfinite(m->verts.v[i].u) && isfinite(m->verts.v[i].v));
    }
    for (size_t i = 0; i < m->elems.len; ++i)
        expect_lt(m->elems.v[i], (uint32_t) m->verts.len);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "map/area_test.c"
#include "map/brush_test.c"
#include "map/curve_test.c"
#include "map/entities_test.c"
#include "map/grid_test.c"
#include "map/history_test.c"
#include "map/light_test.c"
#include "map/map_test.c"
#include "map/objects_test.c"
#include "map/prefab_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(area),
        test_suite(brush),
        test_suite(curve),
        test_suite(entities),
        test_suite(grid),
        test_suite(history),
        test_suite(light),
        test_suite(map),
        test_suite(objects),
        test_suite(prefab),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
