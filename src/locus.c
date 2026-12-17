/* locus.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2021
   FreeBSD-style copyright and disclaimer apply
*/

#include "locus.h"
#include "session.h"
#include "ux.h"
#include "panels.h"
#include "editor.h"
#include "engine.h"

static void locus_host_event(void *)
{
    ux_event();
}

static void locus_host_render(void *)
{
    ux_render();
}

void locus_ux_init(bool user_cfg)
{
    ux_init((struct ux_opts) { .user_cfg = user_cfg });
    panels_register();
    editor_register();
    ux_reset();
    engine_set_host((struct engine_host) {
        .event = locus_host_event,
        .render = locus_host_render,
    });
}

void locus_ux_close(void)
{
    engine_set_host((struct engine_host) {0});
    ux_close();
}
