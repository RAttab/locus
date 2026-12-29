/* perf_hud.h
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// chrome perf hud (module-internal hooks)
// -----------------------------------------------------------------------------

void chrome_perf_hud_event(void);
void chrome_perf_hud_render(struct rect canvas_r, unit right_w);
bool chrome_perf_hud_hits_point(struct pos p);
