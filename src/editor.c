/* editor.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "editor.h"
#include "assets.h"

#include "editor/internal.h"
#include "editor/style.h"
#include "editor/style.c"
#include "editor/editor.c"
#include "editor/canvas.c"
#include "editor/curve_edit.c"
#include "editor/curve_target.c"
#include "editor/curve_render.c"
#include "editor/render.c"
#include "editor/render_entities.c"
#include "editor/render_areas.c"
#include "editor/render_objects.c"
#include "editor/tool_panel.c"
#include "editor/tools/stub.c"
#include "editor/tools/path.c"
#include "editor/tools/wall.c"
#include "editor/tools/portal.c"
#include "editor/tools/object.c"
#include "editor/tools/area.c"
#include "editor/tools/area_ops.c"
#include "editor/tools/area_ui.c"
#include "editor/tools/area_canvas.c"
#include "editor/tools/select_tree.c"
#include "editor/tools/select_pick.c"
#include "editor/tools/select.c"
