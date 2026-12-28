/* io_test.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "io.h"

#include <float.h>
#include <math.h>


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "io/prefab_test.c"
#include "io/locus_test.c"
#include "io/print_test.c"
#include "io/dd_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(prefab),
        test_suite(locus),
        test_suite(print),
        test_suite(dd),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
