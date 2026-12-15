/* ux.c
   Rémi Attab (remi.attab@gmail.com), 28 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#include "ux.h"
#include "assets.h"

#include <stdarg.h>
#include <unistd.h>

#include "ux/ux_cmd_db.c"
#include "ux/ux.c"
#include "ux/ux_cmd_cfg.c"
#include "ux/ux_shortcuts.c"
#include "ux/ux_rail.c"
#include "ux/status/ui.c"
#include "ux/status/popovers.c"
#include "ux/status/status.c"
#include "ux/ux_tool.c"
#include "ux/editor/editor.c"
#include "ux/editor/hist.c"
#include "ux/editor/hist_layers.c"
#include "ux/editor/canvas.c"
#include "ux/editor/render.c"
#include "ux/editor/new_map.c"
#include "ux/editor/prefs.c"
#include "ux/map/ui.c"
#include "ux/map/map.c"
#include "ux/scene/ui.c"
#include "ux/scene/levels.c"
#include "ux/scene/scene.c"
#include "ux/history/ui.c"
#include "ux/history/graph.c"
#include "ux/history/history.c"
#include "ux/showcase/ui.c"
#include "ux/showcase/showcase.c"
#include "ux/assets/ui.c"
#include "ux/assets/filters.c"
#include "ux/assets/preview.c"
#include "ux/assets/libs.c"
#include "ux/assets/actions.c"
#include "ux/assets/assets.c"
#include "ux/light/scene.c"
#include "ux/light/light.c"
#include "ux/ux_script.c"
