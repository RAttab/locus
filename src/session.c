/* session.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "session.h"
#include "assets/cfg.h"
#include "assets/index.h"
#include "assets/assets.h"

#include "session/session.c"
#include "session/select.c"
#include "session/assets.c"
#include "session/hist.c"
#include "session/map.c"
#include "session/layers.c"
#include "session/entities.c"
#include "session/entities_del.c"
#include "session/entity_props.c"
#include "session/text.c"
#include "session/lights.c"
#include "session/objects.c"
#include "session/groups.c"
#include "session/clipboard.c"
#include "session/curves.c"
#include "session/brushes.c"
#include "session/areas.c"
#include "session/area_ops.c"
#include "session/assets_pick.c"
#include "session/io.c"
