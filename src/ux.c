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
#include "ux/ux_workspace.c"
#include "ux/ux_cmd_cfg.c"
#include "ux/ux_shortcuts.c"
#include "ux/ux_rail.c"
#include "ux/status/ui.c"
#include "ux/status/popovers.c"
#include "ux/status/hints.c"
#include "ux/status/status.c"
#include "ux/ux_grid_form.c"
#include "ux/ux_grid_form_event.c"
#include "ux/ux_asset_slot.c"
#include "ux/ux_script.c"
