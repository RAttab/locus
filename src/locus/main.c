/* main.c
   Rémi Attab (remi.attab@gmail.com), 04 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#include "editor.h"
#include "engine.h"

#include "utils/str.h"

#include <getopt.h>


// -----------------------------------------------------------------------------
// args
// -----------------------------------------------------------------------------

struct args {};

// -----------------------------------------------------------------------------
// usage
// -----------------------------------------------------------------------------

void usage(int code, const char *msg)
{
    if (msg) fprintf(stderr, "%s\n\n", msg);

    static const char usage[] =
        "locus --help\n"
        "\n"
        "Commands:\n"
        "  -h --help    Prints this message\n"
        "\n"
        "Arguments:\n"
        "";
    fprintf(stderr, usage);
    exit(code);
}


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char *const argv[])
{
    const char *optstring = "+hTN:LS:C:D:E:f:c:p:s:n:a:m:";
    struct option longopts[] = {
        { .val = 'h', .name = "help",    .has_arg = no_argument },
        {0},
    };

    bool done = false;
    while (!done) {
        switch (getopt_long(argc, argv, optstring, longopts, NULL))
        {
        case -1: { done = true; break; }
        case 'h': { usage(0, NULL); }
        case '?':
        default: { usage(1, NULL); }
        }
    }

    if (optind != argc) usage(1, "unexpected arguments");

    engine_populate();
    threads_init(threads_profile_local);
    engine_init();
    engine_loop();
    engine_close();

    return true;
}
