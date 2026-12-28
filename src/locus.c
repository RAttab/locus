/* locus.c
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2021
   FreeBSD-style copyright and disclaimer apply
*/

#include "locus.h"
#include "session.h"
#include "chrome.h"
#include "panels.h"
#include "editor.h"
#include "engine.h"

static void locus_host_event(void *)
{
    chrome_event();
}

static void locus_host_render(void *)
{
    chrome_render();
}

void locus_chrome_init(struct chrome_opts opts)
{
    chrome_init(opts);
    panels_register();
    editor_register();
    chrome_set_level_renderer(editor_render_level_image, nullptr);
    chrome_reset();
    engine_set_host((struct engine_host) {
        .event = locus_host_event,
        .render = locus_host_render,
        .close_req = chrome_close_req,
    });
}

void locus_chrome_close(void)
{
    engine_set_host((struct engine_host) {0});
    chrome_close();
}
