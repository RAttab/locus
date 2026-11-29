/* locus.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2021
   FreeBSD-style copyright and disclaimer apply
*/

#include "editor.h"
#include "engine.h"
#include "utils/fs.h"
#include "utils/time.h"
#include "utils/symbol.h"
#include "utils/config.h"

#include <unistd.h>

void usage(int code, const char *msg);


