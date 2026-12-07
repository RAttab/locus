/* geom_test.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "geom.h"

#include <float.h>
#include <math.h>


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "geom/types_test.c"
#include "geom/curve_test.c"
#include "geom/path_test.c"
#include "geom/poly_test.c"
#include "geom/tri_test.c"
#include "geom/bool_test.c"
#include "geom/vis_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(types),
        test_suite(curve),
        test_suite(path),
        test_suite(poly),
        test_suite(tri),
        test_suite(bool),
        test_suite(vis),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
