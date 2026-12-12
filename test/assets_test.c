/* assets_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

#include "assets.h"

#include <errno.h>
#include <fcntl.h>


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "assets/pck_test.c"

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(pck),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
