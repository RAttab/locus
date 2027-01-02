/* assets.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "assets.h"

#include <errno.h>
#include <stdatomic.h>

#include "assets/pck.c"
#include "assets/cfg.c"
#include "assets/cfg_ui.c"
#include "assets/index.c"
#include "assets/scan_link.c"
#include "assets/scan_pack.c"
#include "assets/scan_prefab.c"
#include "assets/scan.c"
#include "assets/query.c"
#include "assets/cache_disk.c"
#include "assets/cache_lru.c"
#include "assets/cache.c"
#include "assets/cache_policy.c"
#include "assets/assets.c"
#include "assets/embed.c"
#include "assets/assets_ops.c"
