/* render.c
   Rémi Attab (remi.attab@gmail.com), 28 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#include "ux.h"

#include "utils/fs.h"
#include "utils/str.h"
#include "utils/color.h"
#include "utils/htable.h"
#include "utils/vec.h"
#include "utils/hset.h"

#include <stdarg.h>

#include "ux/ux.c"
#include "ux/ux_toolbar.c"
