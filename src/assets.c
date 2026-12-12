/* assets.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "assets.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>

#include "assets/types.c"
#include "assets/pck.c"
#include "assets/cfg.c"
#include "assets/index.c"
#include "assets/scan_link.c"
#include "assets/scan_pack.c"
#include "assets/scan.c"
#include "assets/query.c"
#include "assets/cache.c"
#include "assets/assets.c"
