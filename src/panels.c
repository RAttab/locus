/* panels.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "panels.h"
#include "assets.h"

static void panels_map_init(struct ux_view_state *);
static void panels_scene_init(struct ux_view_state *);
static void panels_history_init(struct ux_view_state *);
static void panels_assets_init(struct ux_view_state *);
static void panels_new_map_init(struct ux_view_state *);
static void panels_prefs_init(struct ux_view_state *);
static void panels_showcase_init(struct ux_view_state *);
static void panels_light_init(struct ux_view_state *);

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
#include "panels/prefs/prefs.c"
#include "panels/prefs/presets.c"
#include "panels/prefs/layers.c"
#include "panels/showcase/ui.c"
#include "panels/showcase/showcase.c"
#include "panels/light/scene.c"
#include "panels/light/light.c"

void panels_register(void)
{
    typedef void (*panels_init_fn)(struct ux_view_state *);
    static const panels_init_fn inits[] = {
        panels_map_init,
        panels_scene_init,
        panels_history_init,
        panels_assets_init,
        panels_new_map_init,
        panels_prefs_init,
        panels_showcase_init,
        panels_light_init,
    };

    for (size_t i = 0; i < array_len(inits); ++i) {
        struct ux_view_state vs = {0};
        inits[i](&vs);
        ux_register(&vs);
    }
}
