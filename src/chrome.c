/* chrome.c
   Rémi Attab (remi.attab@gmail.com), 28 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#include "chrome.h"
#include "assets.h"

#include <stdarg.h>
#include <unistd.h>

#include "chrome/style.h"
#include "chrome/style.c"
#include "chrome/cmd_db.c"

static void chrome_perf_hud_init(struct chrome_view_state *);
static void chrome_perf_hud_toggle_pause(void);
static void chrome_perf_hud_toggle_record(void);

#include "chrome/chrome.c"
#include "chrome/debug_dump.c"
#include "chrome/autosave.c"
#include "chrome/file_ops.c"
#include "chrome/session_cfg.c"
#include "chrome/workspace.c"
#include "chrome/cmd_cfg.c"
#include "chrome/shortcuts.c"
#include "chrome/rail.c"
#include "chrome/perf_hud.c"
#include "chrome/perf_hud_render.c"
#include "chrome/status/ui.c"
#include "chrome/status/popovers.c"
#include "chrome/status/hints.c"
#include "chrome/status/status.c"
#include "chrome/asset_slot.c"
#include "chrome/script.c"
