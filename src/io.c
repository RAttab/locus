/* io.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "io.h"

#include "io/types.c"
#include "io/sexpr_write.c"
#include "io/sexpr_read.c"
#include "io/sexpr_read_entities.c"
#include "io/sexpr_read_area.c"
#include "io/prefab.c"
#include "io/locus_write.c"
#include "io/locus_read.c"
#include "io/locus_read_map.c"
#include "io/dd_util.c"
#include "io/dd_import.c"
#include "io/dd_export.c"
#include "io/print_plan.c"
#include "io/print_render.c"
#include "io/export_preset.c"
