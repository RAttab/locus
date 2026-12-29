/* panels.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "panels.h"
#include "assets.h"

#include "panels/style.h"
#include "panels/style.c"
#include "panels/grid_form.h"
#include "panels/grid_form.c"
#include "panels/print_form.h"
#include "panels/print_form.c"
#include "panels/palette_grid.h"
#include "panels/palette_grid.c"
#include "panels/map/ui.c"
#include "panels/map/map.c"
#include "panels/scene/ui.c"
#include "panels/scene/levels.c"
#include "panels/scene/scene.c"
#include "panels/history/ui.c"
#include "panels/history/graph.c"
#include "panels/history/history.c"
#include "panels/assets/ui.c"
#include "panels/assets/filters.c"
#include "panels/assets/preview.c"
#include "panels/assets/libs.c"
#include "panels/assets/actions.c"
#include "panels/assets/assets.c"
#include "panels/new_map/new_map.c"
#include "panels/prefs/ui.c"
#include "panels/prefs/presets.c"
#include "panels/prefs/layers.c"
#include "panels/prefs/lights.c"
#include "panels/prefs/export.c"
#include "panels/prefs/palettes.c"
#include "panels/prefs/prefs.c"
#include "panels/export/ui.c"
#include "panels/export/preview.c"
#include "panels/export/plan.c"
#include "panels/export/jobs.c"
#include "panels/export/export.c"
#include "panels/showcase/ui.c"
#include "panels/showcase/showcase.c"
#include "panels/light/scene.c"
#include "panels/light/light.c"

void panels_register(void)
{
    panels_style_init();

    typedef void (*panels_init_fn)(struct chrome_view_state *);
    static const panels_init_fn inits[] = {
        panels_map_init,
        panels_scene_init,
        panels_history_init,
        panels_assets_init,
        panels_new_map_init,
        panels_prefs_init,
        panels_export_init,
        panels_showcase_init,
        panels_light_init,
    };

    for (size_t i = 0; i < array_len(inits); ++i) {
        struct chrome_view_state vs = {0};
        inits[i](&vs);
        chrome_register(&vs);
    }
}
