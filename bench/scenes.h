/* scenes.h
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

#include "common.h"
#include "utils.h"
#include "geom.h"
#include "map.h"
#include "assets.h"


// -----------------------------------------------------------------------------
// synthetic map & asset generators
// -----------------------------------------------------------------------------

[[nodiscard]] struct map *bench_scene_small_lit(uint64_t seed);
[[nodiscard]] struct map *bench_scene_medium_cows(uint64_t seed);
[[nodiscard]] struct map *bench_scene_large_dungeon(uint64_t seed);
[[nodiscard]] struct map *bench_scene_brush_heavy(uint64_t seed);

[[nodiscard]] bool bench_load_map_or_dump(struct str path, struct strbuf *out_sexp);
[[nodiscard]] bool bench_build_synthetic_assets_idx(
        uint64_t seed, size_t count, struct strbuf *out_idx);
