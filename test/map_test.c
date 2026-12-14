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

#include "map/doc_test.c"
#include "map/grid_test.c"
#include "map/history_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(doc),
        test_suite(grid),
        test_suite(history),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
