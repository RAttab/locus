/* map_test.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "map.h"

#include <float.h>
#include <math.h>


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
