/* io.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "io.h"

#include "io/io.c"
#include "io/print/plan.c"
#include "io/print/render.c"
#include "io/print/preset.c"
#include "io/sexpr/write.c"
#include "io/sexpr/read.c"
#include "io/sexpr/read_entities.c"
#include "io/sexpr/read_area.c"
#include "io/sexpr/brush.c"
#include "io/prefab/prefab.c"
#include "io/locus/write.c"
#include "io/locus/read.c"
#include "io/locus/read_map.c"
#include "io/dd/util.c"
#include "io/dd/import_entities.c"
#include "io/dd/import.c"
#include "io/dd/export_entities.c"
#include "io/dd/export.c"
