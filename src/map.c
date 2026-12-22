/* map.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "map.h"

#include "map/types.c"
#include "map/grid.c"
#include "map/curve.c"
#include "map/curve_query.c"
#include "map/curve_edit.c"
#include "map/path.c"
#include "map/wall.c"
#include "map/portal.c"
#include "map/area.c"
#include "map/area_shapes.c"
#include "map/area_bool.c"
#include "map/area_extrude.c"
#include "map/area_scatter.c"
#include "map/history.c"
#include "map/map.c"
#include "map/map_entities.c"
#include "map/map_areas.c"
#include "map/map_validate.c"
#include "map/map_cfg.c"
#include "map/preset.c"
#include "map/preset_cfg.c"
#include "map/map_resize.c"
